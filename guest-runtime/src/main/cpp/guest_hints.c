#include "guest_runtime/guest_hints.h"

#include <android/performance_hint.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_THREADS 256
#define HINTED_THREADS 8

// How often to look for threads that do more work than the current ones.
#define SEARCH_INTERVAL_NS 1000000000

// Threads that used less than this part of the busiest thread's time, 1/16, don't
// hold up frames.
#define MIN_PART 16

struct thread_time {
  pid_t id;
  uint64_t total;   // Nanoseconds on a core since it started.
  uint64_t recent;  // Since the last search.
};

struct guest_hints {
  pid_t process;
  int64_t target_ns;
  APerformanceHintSession *session;
  int64_t last_search;
  struct thread_time times[MAX_THREADS];
  int time_count;
  pid_t hinted[HINTED_THREADS];
  int hinted_count;
};

static int64_t now_ns(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return (int64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}

static int by_recent(const void *a, const void *b) {
  const uint64_t x = ((const struct thread_time *)a)->recent;
  const uint64_t y = ((const struct thread_time *)b)->recent;
  return (x < y) - (x > y);
}

static int by_id(const void *a, const void *b) {
  return *(const pid_t *)a - *(const pid_t *)b;
}

// Puts the threads that worked the most since the last search first.
static void read_times(guest_hints *hints) {
  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/task", hints->process);
  struct thread_time times[MAX_THREADS];
  int count = 0;
  DIR *directory = opendir(path);
  if (directory != NULL) {
    const struct dirent *entry;
    while (count < MAX_THREADS && (entry = readdir(directory)) != NULL) {
      if (!isdigit((unsigned char)entry->d_name[0])) continue;
      const pid_t id = (pid_t)strtol(entry->d_name, NULL, 10);
      snprintf(path, sizeof(path), "/proc/%d/task/%d/schedstat", hints->process,
               id);
      FILE *file = fopen(path, "re");
      if (file == NULL) continue;
      unsigned long long total = 0;
      const int fields = fscanf(file, "%llu", &total);
      fclose(file);
      if (fields != 1) continue;
      uint64_t before = 0;
      for (int i = 0; i < hints->time_count; ++i) {
        if (hints->times[i].id == id) before = hints->times[i].total;
      }
      times[count++] = (struct thread_time){
          id, total, total > before ? total - before : 0};
    }
    closedir(directory);
  }
  qsort(times, (size_t)count, sizeof(times[0]), by_recent);
  memcpy(hints->times, times, (size_t)count * sizeof(times[0]));
  hints->time_count = count;
}

static bool choose_threads(guest_hints *hints) {
  if (__builtin_available(android 33, *)) {
    read_times(hints);
    pid_t chosen[HINTED_THREADS];
    int count = 0;
    while (count < HINTED_THREADS && count < hints->time_count &&
           (count == 0 || hints->times[count].recent >
                              hints->times[0].recent / MIN_PART)) {
      chosen[count] = hints->times[count].id;
      ++count;
    }
    if (count == 0) {
      errno = ESRCH;
      return false;
    }
    qsort(chosen, (size_t)count, sizeof(chosen[0]), by_id);
    if (hints->session != NULL && count == hints->hinted_count &&
        memcmp(chosen, hints->hinted, (size_t)count * sizeof(chosen[0])) == 0) {
      return true;
    }
    if (hints->session != NULL) {
      if (__builtin_available(android 34, *)) {
        if (APerformanceHint_setThreads(hints->session, chosen,
                                        (size_t)count) == 0) {
          memcpy(hints->hinted, chosen, sizeof(chosen));
          hints->hinted_count = count;
          return true;
        }
      }
    }
    // Either there is no session yet, or it can't change its threads.
    APerformanceHintManager *manager = APerformanceHint_getManager();
    APerformanceHintSession *session =
        manager == NULL ? NULL
                        : APerformanceHint_createSession(
                              manager, chosen, (size_t)count, hints->target_ns);
    if (session == NULL) {
      errno = ENOTSUP;
      return hints->session != NULL;
    }
    if (hints->session != NULL) APerformanceHint_closeSession(hints->session);
    hints->session = session;
    memcpy(hints->hinted, chosen, sizeof(chosen));
    hints->hinted_count = count;
    return true;
  }
  errno = ENOTSUP;
  return false;
}

guest_hints *guest_hints_create(pid_t process, int64_t target_ns) {
  guest_hints *hints = calloc(1, sizeof(*hints));
  if (hints == NULL) return NULL;
  hints->process = process;
  hints->target_ns = target_ns;
  hints->last_search = now_ns();
  if (!choose_threads(hints)) {
    const int error = errno;
    free(hints);
    errno = error;
    return NULL;
  }
  return hints;
}

bool guest_hints_report(guest_hints *hints, int64_t actual_ns) {
  if (__builtin_available(android 33, *)) {
    const int64_t now = now_ns();
    if (now - hints->last_search > SEARCH_INTERVAL_NS) {
      hints->last_search = now;
      if (!choose_threads(hints)) return false;
    }
    return actual_ns > 0 && APerformanceHint_reportActualWorkDuration(
                                hints->session, actual_ns) == 0;
  }
  return false;
}

int guest_hints_threads(const guest_hints *hints, pid_t *threads, int size) {
  for (int i = 0; i < size && i < hints->hinted_count; ++i) {
    threads[i] = hints->hinted[i];
  }
  return hints->hinted_count;
}

void guest_hints_destroy(guest_hints *hints) {
  if (hints == NULL) return;
  if (__builtin_available(android 33, *)) {
    APerformanceHint_closeSession(hints->session);
  }
  free(hints);
}
