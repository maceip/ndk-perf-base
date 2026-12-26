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

// What a call costs a guest thread when it's on the supervisor's core and when
// it isn't, measured in an app on a Pixel 11.
#define NEAR_CALL_NS 7000
#define FAR_CALL_NS 55000

// A thread that hasn't made a call for this long is computing.
#define COMPUTING_NS 1000000

// How many calls in a row a thread has to make before it's worth moving.
#define CALLS_BEFORE_MOVE 4

// Guest threads that make calls at the same time. If there are more, the ones
// that made a call the longest time ago are forgotten.
#define MAX_THREADS 64

struct guest_thread {
  pid_t id;  // 0 if this entry isn't used.
  bool is_near;
  bool is_waiting;
  int calls;
  uint64_t last_reply;
  // How long it runs between a reply and its next call, on average.
  uint64_t gap;
};

struct core_share {
  int core;
  cpu_set_t supervisor_cores;  // Where the supervisor could run before.

  pthread_t releaser;
  pthread_mutex_t mutex;
  pthread_cond_t changed;
  // The rest is guarded by mutex.
  bool stopping;
  int near_count;
  struct guest_thread threads[MAX_THREADS];
};

static _Atomic uint64_t used_cores;

static uint64_t now_ns(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return (uint64_t)time.tv_sec * 1000000000 + (uint64_t)time.tv_nsec;
}

static long max_frequency(int core) {
  char path[80];
  snprintf(path, sizeof(path),
           "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", core);
  FILE *file = fopen(path, "re");
  if (file == NULL) return 0;
  long frequency = 0;
  if (fscanf(file, "%ld", &frequency) != 1) frequency = 0;
  fclose(file);
  return frequency;
}

// Returns -1 if all of them are taken.
static int take_fast_core(const cpu_set_t *allowed) {
  int best = -1;
  long best_frequency = -1;
  for (int core = 0; core < 64; ++core) {
    if (!CPU_ISSET(core, allowed)) continue;
    if (atomic_load(&used_cores) & (UINT64_C(1) << core)) continue;
    const long frequency = max_frequency(core);
    if (frequency > best_frequency) {
      best = core;
      best_frequency = frequency;
    }
  }
  if (best < 0) return -1;
  const uint64_t bit = UINT64_C(1) << best;
  if (atomic_fetch_or(&used_cores, bit) & bit) return take_fast_core(allowed);
  return best;
}

static void move_near(core_share *share, struct guest_thread *thread) {
  cpu_set_t core;
  CPU_ZERO(&core);
  CPU_SET(share->core, &core);
  if (sched_setaffinity(thread->id, sizeof(core), &core) != 0) return;
  thread->is_near = true;
  if (share->near_count++ == 0) pthread_cond_signal(&share->changed);
}

static void let_go(core_share *share, struct guest_thread *thread) {
  // This fails if the thread is gone, which is fine.
  sched_setaffinity(thread->id, sizeof(share->supervisor_cores),
                    &share->supervisor_cores);
  thread->is_near = false;
  thread->calls = 0;
  --share->near_count;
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
    until.tv_nsec += 2 * COMPUTING_NS;
    if (until.tv_nsec >= 1000000000) {
      until.tv_nsec -= 1000000000;
      ++until.tv_sec;
    }
    while (!share->stopping && pthread_cond_timedwait(&share->changed, &share->mutex, &until) == 0) {
    }
    const uint64_t now = now_ns();
    for (int i = 0; i < MAX_THREADS; ++i) {
      struct guest_thread *thread = &share->threads[i];
      if (thread->is_near && !thread->is_waiting &&
          now - thread->last_reply > COMPUTING_NS) {
        let_go(share, thread);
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
  const int error = pthread_create(&share->releaser, NULL,
                                   release_computing_threads, share);
  if (error != 0) {
    free(share);
    errno = error;
    return NULL;
  }

  // Without a core of its own, this does nothing.
  share->core = take_fast_core(&share->supervisor_cores);
  if (share->core >= 0) {
    cpu_set_t core;
    CPU_ZERO(&core);
    CPU_SET(share->core, &core);
    if (sched_setaffinity(0, sizeof(core), &core) != 0) {
      atomic_fetch_and(&used_cores, ~(UINT64_C(1) << share->core));
      share->core = -1;
    }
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
    sched_setaffinity(0, sizeof(share->supervisor_cores),
                      &share->supervisor_cores);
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

// Threads that share the core take turns, so a round takes as long as all of
// them together. That's only better for a thread if it's still shorter than
// being elsewhere, where calls take longer but it doesn't have to wait.
static bool fits(const core_share *share, const struct guest_thread *added,
                 const struct guest_thread *removed) {
  uint64_t round = added->gap + NEAR_CALL_NS;
  uint64_t shortest_gap = added->gap;
  for (int i = 0; i < MAX_THREADS; ++i) {
    const struct guest_thread *thread = &share->threads[i];
    if (!thread->is_near || thread == removed) continue;
    round += thread->gap + NEAR_CALL_NS;
    if (thread->gap < shortest_gap) shortest_gap = thread->gap;
  }
  return round <= shortest_gap + FAR_CALL_NS;
}

void core_share_call(core_share *share, pid_t id) {
  if (share->core < 0) return;
  const uint64_t now = now_ns();
  pthread_mutex_lock(&share->mutex);
  struct guest_thread *thread = find_thread(share, id);
  thread->is_waiting = true;
  const uint64_t gap = now - thread->last_reply;
  if (thread->last_reply == 0 || gap > COMPUTING_NS) {
    thread->calls = 0;
  } else {
    thread->gap = thread->calls == 0 ? gap : (thread->gap * 7 + gap) / 8;
    if (thread->calls < CALLS_BEFORE_MOVE) ++thread->calls;
  }

  if (!thread->is_near && thread->calls == CALLS_BEFORE_MOVE) {
    if (share->near_count == 0 || fits(share, thread, NULL)) {
      move_near(share, thread);
    } else {
      // It may be a better use of the core than the thread that calls the least.
      struct guest_thread *slowest = NULL;
      for (int i = 0; i < MAX_THREADS; ++i) {
        struct guest_thread *other = &share->threads[i];
        if (other->is_near && (slowest == NULL || other->gap > slowest->gap)) {
          slowest = other;
        }
      }
      if (slowest->gap > 2 * thread->gap && fits(share, thread, slowest)) {
        let_go(share, slowest);
        move_near(share, thread);
      }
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
