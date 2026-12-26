#define _GNU_SOURCE
#include "guest_runtime/core_share.h"

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

// A thread whose calls are further apart than this doesn't make a lot of them.
#define COMPUTING_NS 1000000

// How long a thread has to go without calls before it may leave the core. If
// this is short, threads also leave when another app used the core for a moment.
// The core then lowers its clock speed, and takes about 200 ms to raise it again.
#define LET_GO_NS 5000000
#define LET_GO_CHECK_NS 10000000

// How many calls in quick succession a thread has to make before it's moved.
#define CALLS_BEFORE_MOVE 4

// How long to try each placement, and how much of that isn't measured because
// the core is still raising its clock speed. This and the times below only count
// time in which the guest makes calls.
#define WARM_UP_NS 30000000
#define TRIAL_NS 40000000

// How long to use the best placement before trying all of them again. This
// doubles each time the best one stays the same.
#define MIN_USE_NS 1000000000
#define MAX_USE_NS 16000000000

// Guest threads that make calls at the same time. If there are more, the ones
// that made a call the longest time ago are forgotten.
#define MAX_THREADS 64

// Which guest threads are kept on the supervisor's core. What's best depends on
// how much they compute between calls and on the phone, so it's measured.
enum placement {
  NO_THREADS,
  BUSIEST_THREAD,  // The one that computes the least between calls.
  ALL_THREADS,     // All that make a lot of calls.
};

struct guest_thread {
  pid_t id;  // 0 if this entry isn't used.
  bool is_near;
  bool is_waiting;
  int calls;  // In quick succession, up to CALLS_BEFORE_MOVE.
  uint64_t last_reply;
  uint64_t gap;  // The average time between a reply and the next call.
};

struct core_share {
  int core;  // -1 if there wasn't one left.
  pid_t supervisor;
  cpu_set_t supervisor_cores;  // Where the supervisor could run before.

  pthread_t releaser;
  pthread_mutex_t mutex;
  pthread_cond_t changed;
  // The rest is guarded by mutex.
  bool stopping;
  int near_count;
  struct guest_thread threads[MAX_THREADS];

  enum placement placement;
  bool is_trying;
  enum placement best;
  enum placement leader;  // The best one in the trials so far.
  double leader_rate;     // In calls per nanosecond.
  uint64_t use_ns;
  // Since the current placement was chosen:
  uint64_t last_call;
  uint64_t busy_ns;
  uint64_t measured_calls;
};

static _Atomic uint64_t used_cores;

static uint64_t now_ns(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return (uint64_t)time.tv_sec * 1000000000 + (uint64_t)time.tv_nsec;
}

static long read_number(const char *format, int core) {
  char path[80];
  snprintf(path, sizeof(path), format, core);
  FILE *file = fopen(path, "re");
  if (file == NULL) return 0;
  long number = 0;
  if (fscanf(file, "%ld", &number) != 1) number = 0;
  fclose(file);
  return number;
}

static long core_speed(int core) {
  const long capacity =
      read_number("/sys/devices/system/cpu/cpu%d/cpu_capacity", core);
  if (capacity > 0) return capacity;
  return read_number("/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq",
                     core);
}

// Takes the slowest core that is still at least 3/4 as fast as the fastest one,
// because threads that only compute need the fastest one more. Returns -1 if
// there is no core left.
static int take_core(const cpu_set_t *allowed) {
  long speeds[64] = {0};
  long fastest = 0;
  for (int core = 0; core < 64; ++core) {
    if (!CPU_ISSET(core, allowed)) continue;
    speeds[core] = core_speed(core);
    if (speeds[core] > fastest) fastest = speeds[core];
  }
  for (;;) {
    int best = -1;
    const uint64_t used = atomic_load(&used_cores);
    for (int core = 0; core < 64; ++core) {
      if (!CPU_ISSET(core, allowed) || (used & (UINT64_C(1) << core))) continue;
      if (speeds[core] * 4 < fastest * 3) continue;
      if (best < 0 || speeds[core] < speeds[best]) best = core;
    }
    if (best < 0) return -1;
    const uint64_t bit = UINT64_C(1) << best;
    if (!(atomic_fetch_or(&used_cores, bit) & bit)) return best;
  }
}

static void move_near(core_share *share, struct guest_thread *thread) {
  cpu_set_t core;
  CPU_ZERO(&core);
  CPU_SET(share->core, &core);
  if (sched_setaffinity(thread->id, sizeof(core), &core) != 0) return;
  thread->is_near = true;
  if (share->near_count++ == 0) {
    sched_setaffinity(share->supervisor, sizeof(core), &core);
    pthread_cond_signal(&share->changed);
  }
}

static void let_go(core_share *share, struct guest_thread *thread) {
  // This fails if the thread is gone, which is fine.
  sched_setaffinity(thread->id, sizeof(share->supervisor_cores),
                    &share->supervisor_cores);
  thread->is_near = false;
  if (--share->near_count == 0) {
    sched_setaffinity(share->supervisor, sizeof(share->supervisor_cores),
                      &share->supervisor_cores);
  }
}

// Lets go of threads that stopped making calls. The supervisor can't do this,
// because it sleeps until there is a call.
static void *release_computing_threads(void *argument) {
  core_share *share = argument;
  pthread_setname_np(pthread_self(), "core_share");
  pthread_mutex_lock(&share->mutex);
  while (!share->stopping) {
    if (share->near_count == 0) {
      pthread_cond_wait(&share->changed, &share->mutex);
      continue;
    }
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_nsec += LET_GO_CHECK_NS;
    if (until.tv_nsec >= 1000000000) {
      until.tv_nsec -= 1000000000;
      ++until.tv_sec;
    }
    while (!share->stopping && pthread_cond_timedwait(&share->changed,
                                                      &share->mutex,
                                                      &until) == 0) {
    }
    const uint64_t now = now_ns();
    for (int i = 0; i < MAX_THREADS; ++i) {
      struct guest_thread *thread = &share->threads[i];
      if (thread->is_near && !thread->is_waiting &&
          now > thread->last_reply + LET_GO_NS) {
        let_go(share, thread);
        thread->calls = 0;
      }
    }
  }
  pthread_mutex_unlock(&share->mutex);
  return NULL;
}

core_share *core_share_create(void) {
  core_share *share = calloc(1, sizeof(*share));
  if (share == NULL) return NULL;
  sched_getaffinity(0, sizeof(share->supervisor_cores),
                    &share->supervisor_cores);
  pthread_mutex_init(&share->mutex, NULL);
  pthread_condattr_t attributes;
  pthread_condattr_init(&attributes);
  pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
  pthread_cond_init(&share->changed, &attributes);
  pthread_condattr_destroy(&attributes);
  share->supervisor = gettid();
  share->is_trying = true;
  share->use_ns = MIN_USE_NS;
  share->core = take_core(&share->supervisor_cores);
  const int error = pthread_create(&share->releaser, NULL,
                                   release_computing_threads, share);
  if (error != 0) {
    if (share->core >= 0) {
      atomic_fetch_and(&used_cores, ~(UINT64_C(1) << share->core));
    }
    free(share);
    errno = error;
    return NULL;
  }
  return share;
}

void core_share_destroy(core_share *share) {
  if (share == NULL) return;
  pthread_mutex_lock(&share->mutex);
  share->stopping = true;
  for (int i = 0; i < MAX_THREADS; ++i) {
    if (share->threads[i].is_near) let_go(share, &share->threads[i]);
  }
  pthread_cond_signal(&share->changed);
  pthread_mutex_unlock(&share->mutex);
  pthread_join(share->releaser, NULL);
  if (share->core >= 0) {
    atomic_fetch_and(&used_cores, ~(UINT64_C(1) << share->core));
  }
  pthread_cond_destroy(&share->changed);
  pthread_mutex_destroy(&share->mutex);
  free(share);
}

static struct guest_thread *find_thread(core_share *share, pid_t id) {
  struct guest_thread *oldest = &share->threads[0];
  for (int i = 0; i < MAX_THREADS; ++i) {
    struct guest_thread *thread = &share->threads[i];
    if (thread->id == id) return thread;
    if (thread->last_reply < oldest->last_reply) oldest = thread;
  }
  if (oldest->is_near) let_go(share, oldest);
  *oldest = (struct guest_thread){.id = id};
  return oldest;
}

static void use(core_share *share, enum placement placement) {
  // The threads that belong on the core move there when they make a call.
  if (placement < share->placement) {
    for (int i = 0; i < MAX_THREADS; ++i) {
      if (share->threads[i].is_near) let_go(share, &share->threads[i]);
    }
  }
  share->placement = placement;
  share->busy_ns = 0;
  share->measured_calls = 0;
}

static bool has_several_callers(const core_share *share, uint64_t now) {
  int callers = 0;
  for (int i = 0; i < MAX_THREADS; ++i) {
    const struct guest_thread *thread = &share->threads[i];
    if (thread->calls == CALLS_BEFORE_MOVE &&
        now < thread->last_reply + COMPUTING_NS) {
      ++callers;
    }
  }
  return callers > 1;
}

static void choose_placement(core_share *share, uint64_t now) {
  const uint64_t since_last = now - share->last_call;
  share->last_call = now;
  if (since_last > COMPUTING_NS) return;
  share->busy_ns += since_last;
  if (!share->is_trying) {
    if (share->busy_ns < share->use_ns) return;
    share->is_trying = true;
    use(share, NO_THREADS);
    return;
  }
  if (share->busy_ns < WARM_UP_NS) return;
  ++share->measured_calls;
  if (share->busy_ns < TRIAL_NS) return;

  const double rate = (double)share->measured_calls /
                      (double)(share->busy_ns - WARM_UP_NS);
  // Moving threads has to be clearly better than leaving them alone.
  if (share->placement == NO_THREADS || rate > share->leader_rate * 1.1) {
    share->leader = share->placement;
    share->leader_rate = rate;
  }
  if (share->placement == NO_THREADS) {
    use(share, has_several_callers(share, now) ? BUSIEST_THREAD : ALL_THREADS);
    return;
  }
  if (share->placement == BUSIEST_THREAD) {
    use(share, ALL_THREADS);
    return;
  }
  share->is_trying = false;
  if (share->leader != share->best) {
    share->best = share->leader;
    share->use_ns = MIN_USE_NS;
  } else if (share->use_ns < MAX_USE_NS) {
    share->use_ns *= 2;
  }
  use(share, share->best);
}

void core_share_call(core_share *share, pid_t id) {
  if (share->core < 0) return;
  const uint64_t now = now_ns();
  pthread_mutex_lock(&share->mutex);
  choose_placement(share, now);

  struct guest_thread *thread = find_thread(share, id);
  thread->is_waiting = true;
  const uint64_t gap = now - thread->last_reply;
  if (gap > COMPUTING_NS) {
    thread->calls = 0;
  } else {
    thread->gap = thread->calls == 0 ? gap : (thread->gap * 7 + gap) / 8;
    if (thread->calls < CALLS_BEFORE_MOVE) ++thread->calls;
  }

  if (!thread->is_near && thread->calls == CALLS_BEFORE_MOVE &&
      share->placement != NO_THREADS) {
    if (share->placement == BUSIEST_THREAD && share->near_count > 0) {
      struct guest_thread *other = share->threads;
      while (!other->is_near) ++other;
      if (thread->gap < other->gap / 2) {
        let_go(share, other);
        move_near(share, thread);
      }
    } else {
      move_near(share, thread);
    }
  }
  pthread_mutex_unlock(&share->mutex);
}

void core_share_reply(core_share *share, pid_t id) {
  if (share->core < 0) return;
  pthread_mutex_lock(&share->mutex);
  struct guest_thread *thread = find_thread(share, id);
  thread->is_waiting = false;
  thread->last_reply = now_ns();
  pthread_mutex_unlock(&share->mutex);
}
