// A library that already starts a thread while it's loaded.
#include <pthread.h>
#include <unistd.h>

static void *wait_forever(void *unused) {
  pause();
  return unused;
}

__attribute__((constructor)) static void start(void) {
  pthread_t thread;
  pthread_create(&thread, NULL, wait_forever, NULL);
}
