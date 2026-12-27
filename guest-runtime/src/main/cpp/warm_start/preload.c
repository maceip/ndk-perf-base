// Loaded into a program through LD_PRELOAD. Stops it before main(), and copies
// it for each request. See warm_start.h.
//
// This has to work with Android's C library and with glibc, whose headers and
// error numbers are different. So it only uses fork() and environ from the C
// library, and otherwise talks to the kernel directly.
#include <linux/prctl.h>
#include <linux/signal.h>
#include <linux/wait.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <asm/unistd.h>

#include "protocol.h"

extern char **environ;
extern int fork(void);
extern void *dlsym(void *library, const char *name);
#define NEXT_LIBRARY ((void *)-1L)

// The program's name, which C libraries read before the program is stopped.
// Android's has the first one, and glibc has all of them.
extern char *__progname __attribute__((weak));
extern char *__progname_full __attribute__((weak));

static long call6(long number, long a, long b, long c, long d, long e, long f) {
#if defined(__aarch64__)
  register long x8 __asm__("x8") = number;
  register long x0 __asm__("x0") = a;
  register long x1 __asm__("x1") = b;
  register long x2 __asm__("x2") = c;
  register long x3 __asm__("x3") = d;
  register long x4 __asm__("x4") = e;
  register long x5 __asm__("x5") = f;
  __asm__ volatile("svc #0"
                   : "+r"(x0)
                   : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                   : "memory", "cc");
  return x0;
#elif defined(__x86_64__)
  register long r10 __asm__("r10") = d;
  register long r8 __asm__("r8") = e;
  register long r9 __asm__("r9") = f;
  long result = number;
  __asm__ volatile("syscall"
                   : "+a"(result)
                   : "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                   : "memory", "cc", "rcx", "r11");
  return result;
#else
#error "Only arm64-v8a and x86_64 are supported"
#endif
}
#define CALL(name, a, b, c, d, e) \
  call6(__NR_##name, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), 0)

#define INTERRUPTED (-4)
#define PAGE_READ_WRITE 3
#define MAP_PRIVATE_ANONYMOUS 0x22
#define SOCKET_LEVEL 1
#define SEND_DESCRIPTORS 1
#define RECEIVE_CLOSE_ON_EXEC 0x40000000
#define SEND_NO_SIGNAL 0x4000
#define POLL_IN 1
#define MASK_BLOCK 0
#define MASK_SET 2
#if defined(__aarch64__)
#define OPEN_DIRECTORY_CLOSE_ON_EXEC 02040000
#else
#define OPEN_DIRECTORY_CLOSE_ON_EXEC 02200000
#endif

struct io_vector {
  void *data;
  size_t size;
};
struct message {
  void *name;
  uint32_t name_size;
  struct io_vector *vectors;
  size_t vector_count;
  void *control;
  size_t control_size;
  int flags;
};
struct control {
  size_t size;
  int level;
  int type;
  int descriptors[4];
};
struct poll_entry {
  int descriptor;
  short events;
  short results;
};

_Noreturn static void quit(int status) {
  for (;;) CALL(exit_group, status, 0, 0, 0, 0);
}

static bool send_reply(int socket, int32_t value) {
  struct warm_start_reply reply = {value};
  return CALL(sendto, socket, &reply, sizeof(reply), SEND_NO_SIGNAL, 0) ==
         sizeof(reply);
}

static bool read_all(int socket, void *data, size_t size) {
  char *position = data;
  while (size > 0) {
    const long count = CALL(read, socket, position, size, 0, 0);
    if (count == INTERRUPTED) continue;
    if (count <= 0) return false;
    position += count;
    size -= (size_t)count;
  }
  return true;
}

// Reads exactly size bytes that come with count file descriptors. Returns 0 at
// the end, and a negative number if there is an error.
static long receive(int socket, void *data, size_t size, int *descriptors,
                    int count) {
  struct io_vector vector = {data, size};
  struct control control = {0};
  struct message message = {.vectors = &vector,
                            .vector_count = 1,
                            .control = &control,
                            .control_size = sizeof(control)};
  long received;
  do {
    received = CALL(recvmsg, socket, &message, RECEIVE_CLOSE_ON_EXEC, 0, 0);
  } while (received == INTERRUPTED);
  if (received <= 0) return received;
  if ((size_t)received != size || control.level != SOCKET_LEVEL ||
      control.type != SEND_DESCRIPTORS ||
      control.size !=
          offsetof(struct control, descriptors) + (size_t)count * sizeof(int)) {
    return -1;
  }
  for (int i = 0; i < count; ++i) descriptors[i] = control.descriptors[i];
  return received;
}

// Where the kernel put the arguments, the environment and the auxiliary vector.
struct start_block {
  uintptr_t *argument_count;
  int loader_arguments;
  uintptr_t *arguments;
  size_t capacity;  // In words, from arguments to the auxiliary vector.
  uintptr_t *auxiliary;
  size_t auxiliary_size;
};

static bool find_start_block(int argc, char **argv, char **envp,
                             struct start_block *block) {
  uintptr_t *before = (uintptr_t *)argv - 1;
  block->loader_arguments = 0;
  if (*before != (uintptr_t)argc) {
    // Android's loader leaves its own path in front of the program's.
    --before;
    if (*before != (uintptr_t)argc + 1) return false;
    block->loader_arguments = 1;
  }
  block->argument_count = before;
  block->arguments = (uintptr_t *)argv;
  uintptr_t *end = (uintptr_t *)envp;
  while (*end != 0) ++end;
  block->auxiliary = ++end;
  block->capacity = (size_t)(end - block->arguments);
  while (end[0] != 0) end += 2;
  block->auxiliary_size = (size_t)(end + 2 - block->auxiliary);
  return true;
}

// Makes this copy what the request asks for. The program continues when the
// constructor returns, and then finds its arguments where the kernel would have
// put them.
static void become(int socket, const struct start_block *block) {
  struct warm_start_request request;
  int descriptors[3];
  if (receive(socket, &request, sizeof(request), descriptors, 3) <= 0) {
    quit(127);
  }
  const size_t words = (size_t)request.argument_count +
                       request.environment_count + 2 + block->auxiliary_size;
  if (words > block->capacity || request.bytes > WARM_START_MAX_BYTES) {
    quit(127);
  }
  char *strings = (char *)call6(__NR_mmap, 0, request.bytes + 1,
                                PAGE_READ_WRITE, MAP_PRIVATE_ANONYMOUS, -1, 0);
  if ((long)strings < 0 && (long)strings > -4096) quit(127);
  if (!read_all(socket, strings, request.bytes)) quit(127);
  CALL(close, socket, 0, 0, 0, 0);

  if (CALL(chdir, strings, 0, 0, 0, 0) != 0) quit(127);
  const char *const end = strings + request.bytes;
  uintptr_t *word = block->arguments;
  *block->argument_count =
      request.argument_count + (uintptr_t)block->loader_arguments;
  char *string = strings;
  while (*string != 0) ++string;
  char *const program = ++string;
  for (uint32_t i = 0; i < request.argument_count + request.environment_count;
       ++i) {
    if (i == request.argument_count) {
      *word++ = 0;
      environ = (char **)word;
    }
    if (string >= end) quit(127);
    *word++ = (uintptr_t)string;
    while (*string != 0) ++string;
    ++string;
  }
  if (request.environment_count == 0) {
    *word++ = 0;
    environ = (char **)word;
  }
  *word++ = 0;
  // C libraries may keep a pointer to the original, so that has to stay.
  for (size_t i = 0; i < block->auxiliary_size; ++i) {
    word[i] = block->auxiliary[i];
  }

  for (int i = 0; i < 3; ++i) CALL(dup3, descriptors[i], i, 0, 0, 0);
  for (int i = 0; i < 3; ++i) {
    if (descriptors[i] > 2) CALL(close, descriptors[i], 0, 0, 0, 0);
  }

  char *name = program;
  for (char *c = program; *c != 0; ++c) {
    if (*c == '/') name = c + 1;
  }
  if (&__progname != NULL) __progname = name;
  if (&__progname_full != NULL) __progname_full = program;
  CALL(prctl, PR_SET_NAME, name, 0, 0, 0);
}

// fork() only copies the calling thread, so the copies of a program whose
// libraries have started others wouldn't work.
static bool has_other_threads(void) {
  char entries[1024];
  const int directory = (int)CALL(openat, -100, "/proc/self/task",
                                  OPEN_DIRECTORY_CLOSE_ON_EXEC, 0, 0);
  if (directory < 0) return false;
  int count = 0;
  long size;
  while ((size = CALL(getdents64, directory, entries, sizeof(entries), 0, 0)) >
         0) {
    // Each entry has its size after two 8 byte numbers, and then its type and
    // its name.
    for (long i = 0; i < size; i += *(uint16_t *)(entries + i + 16)) {
      if (entries[i + 19] != '.') ++count;
    }
  }
  CALL(close, directory, 0, 0, 0, 0);
  return count > 1;
}

struct copy {
  int process;  // 0 if this entry isn't used.
  int socket;
};

static int control = -1;
static struct start_block block;

__attribute__((constructor)) static void find_socket(int argc, char **argv,
                                                     char **envp) {
  static const char prefix[] = WARM_START_SOCKET "=";
  for (char **variable = envp; *variable != NULL; ++variable) {
    size_t i = 0;
    while (prefix[i] != 0 && (*variable)[i] == prefix[i]) ++i;
    if (prefix[i] != 0) continue;
    control = 0;
    for (const char *c = *variable + i; *c != 0; ++c) {
      control = control * 10 + (*c - '0');
    }
  }
  if (control >= 0 && !find_start_block(argc, argv, envp, &block)) quit(127);
}

// Returns in each of the copies. This has to run after the constructors of all
// libraries: until then the thread that loads them has the loader's lock, and a
// copy, whose thread has another ID, could never get it.
static void stop(void) {
  if (control < 0) return;
  if (has_other_threads()) {
    send_reply(control, WARM_START_HAS_THREADS);
    quit(127);
  }

  const uint64_t child_ended = UINT64_C(1) << (SIGCHLD - 1);
  uint64_t old_signals;
  CALL(rt_sigprocmask, MASK_BLOCK, &child_ended, &old_signals, 8, 0);
  const int signals = (int)CALL(signalfd4, -1, &child_ended, 8, 02000000, 0);
  if (signals < 0 || !send_reply(control, WARM_START_READY)) quit(127);

  static struct copy copies[512];
  const int copy_limit = sizeof(copies) / sizeof(copies[0]);
  int count = 0;
  for (;;) {
    struct poll_entry entries[2] = {
        {signals, POLL_IN, 0},
        {count < copy_limit ? control : -1, POLL_IN, 0},
    };
    if (CALL(ppoll, entries, 2, 0, 0, 0) < 0) continue;

    if (entries[0].results != 0) {
      char information[128];
      CALL(read, signals, information, sizeof(information), 0, 0);
      int status;
      int process;
      while ((process = (int)CALL(wait4, -1, &status, WNOHANG, 0, 0)) > 0) {
        for (int i = 0; i < copy_limit; ++i) {
          if (copies[i].process != process) continue;
          send_reply(copies[i].socket, status);
          CALL(close, copies[i].socket, 0, 0, 0, 0);
          copies[i].process = 0;
          --count;
          break;
        }
      }
    }

    if (entries[1].results != 0) {
      char byte;
      int socket;
      const long received = receive(control, &byte, 1, &socket, 1);
      if (received == 0) quit(0);  // Nobody can ask for copies any more.
      if (received < 0) continue;
      const int process = fork();
      if (process == 0) {
        // Otherwise callers wouldn't notice if the stopped process is gone.
        for (int i = 0; i < copy_limit; ++i) {
          if (copies[i].process != 0) {
            CALL(close, copies[i].socket, 0, 0, 0, 0);
          }
        }
        CALL(close, signals, 0, 0, 0, 0);
        CALL(close, control, 0, 0, 0, 0);
        CALL(rt_sigprocmask, MASK_SET, &old_signals, 0, 8, 0);
        become(socket, &block);
        return;
      }
      if (process < 0) {
        CALL(close, socket, 0, 0, 0, 0);
        continue;
      }
      send_reply(socket, process);
      for (int i = 0; i < copy_limit; ++i) {
        if (copies[i].process == 0) {
          copies[i] = (struct copy){process, socket};
          ++count;
          break;
        }
      }
    }
  }
}

// The program's first code calls one of these after the loader is done. Which
// one depends on its C library.
#if !defined(WARM_START_GLIBC)
__attribute__((visibility("default"))) _Noreturn void __libc_init(
    void *raw_arguments, void (*on_exit)(void),
    int (*main)(int, char **, char **), const void *structors) {
  void (*next)(void *, void (*)(void), int (*)(int, char **, char **),
               const void *) = dlsym(NEXT_LIBRARY, "__libc_init");
  if (next == NULL) quit(127);
  stop();
  next(raw_arguments, on_exit, main, structors);
  quit(127);
}
#else
__attribute__((visibility("default"))) int __libc_start_main(
    int (*main)(int, char **, char **), int argc, char **argv,
    int (*start)(int, char **, char **), void (*finish)(void),
    void (*loader_finish)(void), void *stack_end) {
  int (*next)(int (*)(int, char **, char **), int, char **,
              int (*)(int, char **, char **), void (*)(void), void (*)(void),
              void *) = dlsym(NEXT_LIBRARY, "__libc_start_main");
  if (next == NULL) quit(127);
  if (control >= 0) {
    stop();
    argc = (int)*block.argument_count - block.loader_arguments;
    argv = (char **)block.arguments;
  }
  return next(main, argc, argv, start, finish, loader_finish, stack_end);
}
#endif
