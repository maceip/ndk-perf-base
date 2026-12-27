#define _GNU_SOURCE
#include "run_in_process.h"

#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#if defined(__aarch64__)
#define MACHINE EM_AARCH64
#elif defined(__x86_64__)
#define MACHINE EM_X86_64
#else
#error "Only arm64-v8a and x86_64 are supported"
#endif

#define MAX_HEADERS 64
#define MAX_THREADS 256

// Nothing in an app uses it, and it does nothing by default.
#define STOP_SIGNAL SIGURG

struct image {
  uintptr_t entry;
  uintptr_t headers;
  size_t header_count;
  char interpreter[256];  // Empty if the program doesn't need one.
};

static bool read_at(int file, void *data, size_t size, off_t offset) {
  const ssize_t count = TEMP_FAILURE_RETRY(pread(file, data, size, offset));
  if (count >= 0 && (size_t)count != size) errno = ENOEXEC;
  return count == (ssize_t)size;
}

static bool map_segments(int file, const Elf64_Ehdr *header,
                         const Elf64_Phdr *headers, struct image *image) {
  const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
  uintptr_t start = UINTPTR_MAX;
  uintptr_t end = 0;
  uintptr_t alignment = page;
  for (int i = 0; i < header->e_phnum; ++i) {
    if (headers[i].p_type != PT_LOAD) continue;
    if (headers[i].p_vaddr < start) start = headers[i].p_vaddr;
    if (headers[i].p_vaddr + headers[i].p_memsz > end) {
      end = headers[i].p_vaddr + headers[i].p_memsz;
    }
    if (headers[i].p_align > alignment) alignment = headers[i].p_align;
  }
  if (start >= end) {
    errno = ENOEXEC;
    return false;
  }
  start &= -page;
  end = (end + page - 1) & -page;

  // Reserve the whole range first, so that nothing else ends up in it.
  uintptr_t bias = 0;
  if (header->e_type == ET_DYN) {
    char *reserved = mmap(NULL, end - start + alignment, PROT_NONE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (reserved == MAP_FAILED) return false;
    bias = (((uintptr_t)reserved + alignment - 1) & -alignment) -
           (start & -alignment);
  } else {
    void *reserved = mmap((void *)start, end - start, PROT_NONE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE |
                              MAP_FIXED_NOREPLACE,
                          -1, 0);
    if (reserved == MAP_FAILED) return false;
  }

  for (int i = 0; i < header->e_phnum; ++i) {
    const Elf64_Phdr *segment = &headers[i];
    if (segment->p_type != PT_LOAD || segment->p_memsz == 0) continue;
    const int protection = (segment->p_flags & PF_R ? PROT_READ : 0) |
                           (segment->p_flags & PF_W ? PROT_WRITE : 0) |
                           (segment->p_flags & PF_X ? PROT_EXEC : 0);
    const uintptr_t address = bias + segment->p_vaddr;
    const uintptr_t first_page = address & -page;
    const uintptr_t file_end = address + segment->p_filesz;
    const uintptr_t file_end_page = (file_end + page - 1) & -page;
    const uintptr_t memory_end = address + segment->p_memsz;
    if (segment->p_filesz > 0 &&
        mmap((void *)first_page, file_end - first_page, protection,
             MAP_PRIVATE | MAP_FIXED, file,
             (off_t)(segment->p_offset - (address - first_page))) ==
            MAP_FAILED) {
      return false;
    }
    if (memory_end > file_end && (protection & PROT_WRITE) &&
        segment->p_filesz > 0) {
      const uintptr_t zero_end =
          memory_end < file_end_page ? memory_end : file_end_page;
      memset((void *)file_end, 0, zero_end - file_end);
    }
    const uintptr_t zero_page = segment->p_filesz > 0 ? file_end_page : first_page;
    if (memory_end > zero_page &&
        mmap((void *)zero_page, memory_end - zero_page, protection,
             MAP_PRIVATE | MAP_FIXED | MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
      return false;
    }
    if (header->e_phoff >= segment->p_offset &&
        header->e_phoff < segment->p_offset + segment->p_filesz) {
      image->headers = address + (header->e_phoff - segment->p_offset);
    }
  }
  image->entry = bias + header->e_entry;
  image->header_count = header->e_phnum;
  return true;
}

static bool load(const char *path, struct image *image) {
  memset(image, 0, sizeof(*image));
  const int file = open(path, O_RDONLY | O_CLOEXEC);
  if (file < 0) return false;
  bool loaded = false;
  Elf64_Ehdr header;
  Elf64_Phdr headers[MAX_HEADERS];
  if (!read_at(file, &header, sizeof(header), 0)) goto done;
  if (memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
      header.e_ident[EI_CLASS] != ELFCLASS64 || header.e_machine != MACHINE ||
      (header.e_type != ET_DYN && header.e_type != ET_EXEC) ||
      header.e_phentsize != sizeof(Elf64_Phdr) ||
      header.e_phnum > MAX_HEADERS) {
    errno = ENOEXEC;
    goto done;
  }
  if (!read_at(file, headers, header.e_phnum * sizeof(headers[0]),
               (off_t)header.e_phoff)) {
    goto done;
  }
  for (int i = 0; i < header.e_phnum; ++i) {
    if (headers[i].p_type != PT_INTERP) continue;
    if (headers[i].p_filesz >= sizeof(image->interpreter)) {
      errno = ENOEXEC;
      goto done;
    }
    loaded = read_at(file, image->interpreter, headers[i].p_filesz,
                     (off_t)headers[i].p_offset);
    goto done;
  }
  loaded = map_segments(file, &header, headers, image);

done:;
  const int error = errno;
  close(file);
  errno = error;
  return loaded;
}

_Noreturn static void jump(uintptr_t entry, uintptr_t *stack) {
#if defined(__aarch64__)
  __asm__ volatile(
      "mov sp, %1\n"
      "mov x0, xzr\n"
      "mov x29, xzr\n"
      "mov x30, xzr\n"
      "br %0\n"
      :
      : "r"(entry), "r"(stack)
      : "x0", "memory");
#else
  __asm__ volatile(
      "mov %1, %%rsp\n"
      "xor %%edx, %%edx\n"
      "xor %%ebp, %%ebp\n"
      "jmp *%0\n"
      :
      : "r"(entry), "r"(stack)
      : "rdx", "memory");
#endif
  __builtin_unreachable();
}

static atomic_int stopped_count;
static _Atomic pid_t stopped_threads[MAX_THREADS];

static void stop_thread(int signal) {
  (void)signal;
  const uint64_t all = UINT64_MAX;
  syscall(__NR_rt_sigprocmask, SIG_SETMASK, &all, NULL, sizeof(all));
  const int index = atomic_fetch_add(&stopped_count, 1);
  if (index < MAX_THREADS) {
    atomic_store(&stopped_threads[index], (pid_t)syscall(__NR_gettid));
  }
  for (;;) syscall(__NR_ppoll, NULL, 0, NULL, NULL, 0);
}

static bool is_stopped(pid_t thread) {
  for (int i = 0; i < MAX_THREADS; ++i) {
    if (atomic_load(&stopped_threads[i]) == thread) return true;
  }
  return false;
}

// Android's runtime can't go on without its signal handlers. Its garbage
// collector, for example, needs the one for SIGBUS, and crashed programs after
// 20 seconds. Its threads also mustn't get the program's signals. The threads
// may stop while they have locks, so from here on this can only use system
// calls.
static bool stop_other_threads(void) {
  const struct sigaction action = {.sa_handler = stop_thread};
  const int directory =
      open("/proc/self/task", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (directory < 0 || sigaction(STOP_SIGNAL, &action, NULL) != 0) return false;
  const pid_t process = getpid();
  // A thread can start another one before it stops, so look twice.
  int complete = 0;
  for (int round = 0; round < 2000 && complete < 2; ++round) {
    bool all_stopped = true;
    lseek(directory, 0, SEEK_SET);
    _Alignas(uint64_t) char entries[1024];
    long size;
    while ((size = syscall(__NR_getdents64, directory, entries,
                           sizeof(entries))) > 0) {
      // Each entry has its size after two 8 byte numbers, and then its type and
      // its name.
      for (long i = 0; i < size; i += *(uint16_t *)(entries + i + 16)) {
        pid_t thread = 0;
        for (const char *c = entries + i + 19; *c >= '0' && *c <= '9'; ++c) {
          thread = thread * 10 + (*c - '0');
        }
        if (thread == 0 || thread == process || is_stopped(thread)) continue;
        all_stopped = false;
        syscall(__NR_tgkill, process, thread, STOP_SIGNAL);
      }
    }
    complete = all_stopped ? complete + 1 : 0;
    if (!all_stopped) {
      const struct timespec pause = {.tv_nsec = 1000000};
      syscall(__NR_nanosleep, &pause, NULL);
    }
  }
  close(directory);
  return complete == 2;
}

// What execve() resets. The C library's functions would only change what it
// remembers, because Android's runtime puts itself in between.
static void reset_signals(void) {
  struct {
    uintptr_t handler;
    unsigned long flags;
    uintptr_t restorer;
    uint64_t mask;
  } action = {0};
  for (int signal = 1; signal <= 64; ++signal) {
    syscall(__NR_rt_sigaction, signal, &action, NULL, sizeof(uint64_t));
  }
  const uint64_t none = 0;
  syscall(__NR_rt_sigprocmask, SIG_SETMASK, &none, NULL, sizeof(none));
  const stack_t no_stack = {.ss_flags = SS_DISABLE};
  sigaltstack(&no_stack, NULL);
}

int run_in_process(const char *const arguments[],
                   const char *const environment[]) {
  if (gettid() != getpid()) {
    errno = EINVAL;
    return -1;
  }
  struct image image;
  if (arguments[0] == NULL || !load(arguments[0], &image)) return -1;
  // Its loader can load the program itself, if it's the first argument.
  char interpreter[sizeof(image.interpreter)];
  const bool has_interpreter = image.interpreter[0] != 0;
  memcpy(interpreter, image.interpreter, sizeof(interpreter));
  if (has_interpreter && !load(interpreter, &image)) return -1;

  size_t argument_count = 0;
  while (arguments[argument_count] != NULL) ++argument_count;
  size_t variable_count = 0;
  while (environment[variable_count] != NULL) ++variable_count;

  static const unsigned long copied[] = {
      AT_SYSINFO_EHDR, AT_HWCAP, AT_HWCAP2, AT_PAGESZ, AT_CLKTCK,
      AT_UID,          AT_EUID,  AT_GID,    AT_EGID,   AT_PLATFORM,
      AT_MINSIGSTKSZ};
  const size_t copied_count = sizeof(copied) / sizeof(copied[0]);
  const size_t words = 1 + 1 + argument_count + 1 + variable_count + 1 +
                       2 * (copied_count + 8);
  // The strings stay where they are, because this function never returns.
  uintptr_t *stack = alloca(words * sizeof(uintptr_t) + 16);
  stack = (uintptr_t *)(((uintptr_t)stack + 15) & ~(uintptr_t)15);
  uintptr_t *word = stack;
  *word++ = argument_count + (has_interpreter ? 1 : 0);
  if (has_interpreter) *word++ = (uintptr_t)interpreter;
  for (size_t i = 0; i < argument_count; ++i) *word++ = (uintptr_t)arguments[i];
  *word++ = 0;
  for (size_t i = 0; i < variable_count; ++i) {
    *word++ = (uintptr_t)environment[i];
  }
  *word++ = 0;
  static uint8_t random[16];
  arc4random_buf(random, sizeof(random));
#define ADD(type, value) (*word++ = (type), *word++ = (uintptr_t)(value))
  for (size_t i = 0; i < copied_count; ++i) {
    const unsigned long value = getauxval(copied[i]);
    if (value != 0) ADD(copied[i], value);
  }
  ADD(AT_PHDR, image.headers);
  ADD(AT_PHENT, sizeof(Elf64_Phdr));
  ADD(AT_PHNUM, image.header_count);
  ADD(AT_BASE, 0);
  ADD(AT_ENTRY, image.entry);
  ADD(AT_SECURE, 0);
  ADD(AT_RANDOM, random);
  ADD(AT_NULL, 0);
#undef ADD
  if (!stop_other_threads()) {
    static const char message[] = "The app's threads didn't stop\n";
    write(2, message, sizeof(message) - 1);
    syscall(__NR_exit_group, 127);
  }
  reset_signals();
  jump(image.entry, stack);
}
