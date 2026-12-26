// Runs guests with different mixes of computing and calls that a supervisor
// answers, and prints how much each gets done per second.
#define _GNU_SOURCE
#include <errno.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "guest_runtime/core_share.h"

#define MAX_GUEST_THREADS 6
enum placement { SCHEDULER, SCHEDULER_AGAIN, ONE_CORE, CORE_SHARE, PLACEMENTS };

struct load {
  int compute_us;  // Between two calls.
  int calls;       // If 0, only compute.
};
struct mix {
  const char *name;
  int threads;
  struct load loads[MAX_GUEST_THREADS];
};

static const struct mix mixes[] = {
    {"1 thread, only calls", 1, {{0, 1}}},
    {"1 thread, call every 100 us", 1, {{100, 1}}},
    {"4 threads, only computing", 4, {{100, 0}, {100, 0}, {100, 0}, {100, 0}}},
    {"4 threads, call every 5 ms", 4, {{5000, 1}, {5000, 1}, {5000, 1}, {5000, 1}}},
    {"4 threads, call every 100 us", 4, {{100, 1}, {100, 1}, {100, 1}, {100, 1}}},
    {"4 threads, only calls", 4, {{0, 1}, {0, 1}, {0, 1}, {0, 1}}},
    {"1 only calls, 3 only computing", 4, {{0, 1}, {100, 0}, {100, 0}, {100, 0}}},
};

struct shared {
  _Atomic int stop;
  _Atomic uint64_t rounds[MAX_GUEST_THREADS];
  uint64_t spins_per_us;
};
static struct shared *shared;
static int one_core;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void spin(uint64_t count) {
  for (uint64_t i = 0; i < count; ++i) __asm__ volatile("");
}

struct guest {
  int index;
  struct load load;
};
static void *run_guest(void *argument) {
  const struct guest *guest = argument;
  while (!atomic_load_explicit(&shared->stop, memory_order_relaxed)) {
    spin(shared->spins_per_us * (uint64_t)guest->load.compute_us);
    if (guest->load.calls && syscall(__NR_getppid) != 42) abort();
    atomic_fetch_add_explicit(&shared->rounds[guest->index], 1, memory_order_relaxed);
  }
  return NULL;
}

static int install_filter(void) {
  struct sock_filter code[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_getppid, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_USER_NOTIF),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
  const struct sock_fprog program = {4, code};
  prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  return (int)syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER,
                      SECCOMP_FILTER_FLAG_NEW_LISTENER, &program);
}

static void pin(pid_t id, int core) {
  cpu_set_t set;
  CPU_ZERO(&set);
  CPU_SET(core, &set);
  sched_setaffinity(id, sizeof(set), &set);
}

static void *stop_later(void *seconds) {
  usleep((useconds_t)(*(const double *)seconds * 1e6));
  atomic_store(&shared->stop, 1);
  return NULL;
}

// Returns how many rounds each thread did per second.
static void measure(const struct mix *mix, enum placement placement, double seconds, double *rates) {
  memset(shared->rounds, 0, sizeof(shared->rounds));
  atomic_store(&shared->stop, 0);
  int sockets[2];
  socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets);
  const pid_t child = fork();
  char control[CMSG_SPACE(sizeof(int))] = {0};
  char byte = 0;
  struct iovec data = {&byte, 1};
  struct msghdr message = {.msg_iov = &data, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof(control)};
  if (child == 0) {
    const int listener = install_filter();
    if (listener < 0) _exit(errno);
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    *header = (struct cmsghdr){.cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS, .cmsg_len = CMSG_LEN(sizeof(int))};
    memcpy(CMSG_DATA(header), &listener, sizeof(int));
    sendmsg(sockets[1], &message, 0);
    close(listener);
    read(sockets[1], &byte, 1);
    if (placement == ONE_CORE) pin(0, one_core);
    pthread_t threads[MAX_GUEST_THREADS];
    struct guest guests[MAX_GUEST_THREADS];
    for (int i = 0; i < mix->threads; ++i) {
      guests[i] = (struct guest){i, mix->loads[i]};
      pthread_create(&threads[i], NULL, run_guest, &guests[i]);
    }
    for (int i = 0; i < mix->threads; ++i) pthread_join(threads[i], NULL);
    _exit(0);
  }
  close(sockets[1]);
  if (recvmsg(sockets[0], &message, 0) != 1) {
    int status;
    waitpid(child, &status, 0);
    printf("No user notifications: %s\n", strerror(WEXITSTATUS(status)));
    exit(1);
  }
  int listener;
  memcpy(&listener, CMSG_DATA(CMSG_FIRSTHDR(&message)), sizeof(int));
  cpu_set_t before;
  sched_getaffinity(0, sizeof(before), &before);
  pthread_t timer;
  pthread_create(&timer, NULL, stop_later, &seconds);
  if (placement == ONE_CORE) pin(0, one_core);
  core_share *share = placement == CORE_SHARE ? core_share_create() : NULL;
  const double start = now();
  write(sockets[0], &byte, 1);
  for (;;) {
    struct seccomp_notif request;
    memset(&request, 0, sizeof(request));
    if (ioctl(listener, SECCOMP_IOCTL_NOTIF_RECV, &request) != 0) {
      if (errno == EINTR) continue;
      break;  // The guest is gone.
    }
    if (share) core_share_call(share, (pid_t)request.pid);
    struct seccomp_notif_resp response = {.id = request.id, .val = 42};
    if (share) core_share_reply(share, (pid_t)request.pid);
    ioctl(listener, SECCOMP_IOCTL_NOTIF_SEND, &response);
  }
  const double elapsed = now() - start;
  core_share_destroy(share);
  sched_setaffinity(0, sizeof(before), &before);
  pthread_join(timer, NULL);
  close(listener);
  close(sockets[0]);
  int status;
  waitpid(child, &status, 0);
  if (status != 0) printf("The guest failed: %x\n", status);
  for (int i = 0; i < mix->threads; ++i) rates[i] = (double)atomic_load(&shared->rounds[i]) / elapsed;
}

static int compare(const void *a, const void *b) {
  const double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

int main(int argc, char **argv) {
  const double seconds = argc > 1 ? atof(argv[1]) : 0.2;
  const int repeats = argc > 2 ? atoi(argv[2]) : 7;
  one_core = argc > 3 ? atoi(argv[3]) : 0;
  const char *only = argc > 4 ? argv[4] : "0123456789";
  setvbuf(stdout, NULL, _IOLBF, 0);
  shared = mmap(NULL, sizeof(*shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  double best = 1e9;
  for (int i = 0; i < 20; ++i) {
    const double start = now();
    spin(1000000);
    const double time = now() - start;
    if (time < best) best = time;
  }
  shared->spins_per_us = (uint64_t)(1000000 / (best * 1e6));
  printf("%-32s %10s %10s %10s %10s\n", "rounds per second", "scheduler", "again", "one core", "core_share");
  for (size_t m = 0; m < sizeof(mixes) / sizeof(mixes[0]); ++m) {
    if (!strchr(only, (int)('0' + m))) continue;
    double samples[PLACEMENTS][MAX_GUEST_THREADS + 1][32];
    for (int r = 0; r < repeats; ++r) {
      for (int p = 0; p < PLACEMENTS; ++p) {
        double rates[MAX_GUEST_THREADS] = {0};
        measure(&mixes[m], (enum placement)((p + r) % PLACEMENTS), seconds, rates);
        double sum = 0;
        for (int i = 0; i < mixes[m].threads; ++i) {
          samples[(p + r) % PLACEMENTS][i][r] = rates[i];
          sum += rates[i];
        }
        samples[(p + r) % PLACEMENTS][MAX_GUEST_THREADS][r] = sum;
      }
    }
    const int split = mixes[m].loads[0].calls != mixes[m].loads[mixes[m].threads - 1].calls;
    for (int part = split ? 0 : -1; part < (split ? 2 : 0); ++part) {
      const int index = part < 0 ? MAX_GUEST_THREADS : part;
      double medians[PLACEMENTS];
      for (int p = 0; p < PLACEMENTS; ++p) {
        qsort(samples[p][index], (size_t)repeats, sizeof(double), compare);
        medians[p] = samples[p][index][repeats / 2];
      }
      printf("%-32s %10.0f %10.0f %10.0f %10.0f%s\n", mixes[m].name, medians[0], medians[1], medians[2], medians[3],
             part < 0 ? "" : part == 0 ? "  (the calls)" : "  (each computing thread)");
    }
  }
  return 0;
}
