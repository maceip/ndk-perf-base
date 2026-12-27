// The guest in the device tests. Without a known argument, it prints what it was
// started with.
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <time.h>
#include <unistd.h>

#include "guest_runtime/guest_frame.h"

extern char **environ;

static void *compute(void *unused) {
  for (volatile unsigned i = 0;; ++i) {
  }
  return unused;
}

// One thread computes and another only waits. Prints the ID of the first.
static int spin(void) {
  pthread_t thread;
  pthread_create(&thread, NULL, compute, NULL);
  printf("%d\n", pthread_gettid_np(thread));
  fflush(stdout);
  pause();
  return 0;
}

// Prints its ID, and then uses a few percent of a core.
static int blink(void) {
  printf("%d\n", gettid());
  fflush(stdout);
  for (;;) {
    for (volatile unsigned i = 0; i < 1000000; ++i) {
    }
    usleep(50000);
  }
}

// Fills a frame with a color each time it reads "frame color". The frames are
// descriptors 3, 4 and so on. Prints how many microseconds that took.
static int draw(char **argv) {
  const size_t size = strtoul(argv[2], NULL, 10);
  int frame;
  unsigned color;
  while (scanf("%d %x", &frame, &color) == 2) {
    unsigned *pixels = guest_frame_map(3 + frame, size);
    if (pixels == MAP_FAILED) return 1;
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    if (guest_frame_begin(3 + frame) != 0) return 2;
    for (size_t i = 0; i < size / 4; ++i) pixels[i] = color;
    if (guest_frame_end(3 + frame) != 0) return 3;
    clock_gettime(CLOCK_MONOTONIC, &end);
    munmap(pixels, size);
    printf("%ld\n", (end.tv_sec - start.tv_sec) * 1000000 + (end.tv_nsec - start.tv_nsec) / 1000);
    fflush(stdout);
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 1 && strcmp(argv[1], "quiet") == 0) return 0;
  if (argc > 1 && strcmp(argv[1], "crash") == 0) raise(SIGKILL);
  if (argc > 1 && strcmp(argv[1], "wait") == 0) pause();
  if (argc > 1 && strcmp(argv[1], "copy") == 0) {
    char data[4096];
    ssize_t size;
    while ((size = read(0, data, sizeof(data))) > 0) write(1, data, (size_t)size);
    return 0;
  }
  if (argc > 1 && strcmp(argv[1], "load") == 0) {
    void *library = dlopen("libandroid.so", RTLD_NOW);
    return library != NULL && dlsym(library, "ALooper_prepare") != NULL ? 0 : 1;
  }
  if (argc > 1 && strcmp(argv[1], "name") == 0) {
    puts(getprogname());
    return 0;
  }
  if (argc > 1 && strcmp(argv[1], "spin") == 0) return spin();
  if (argc > 1 && strcmp(argv[1], "blink") == 0) return blink();
  if (argc > 1 && strcmp(argv[1], "draw") == 0) return draw(argv);
  char directory[512];
  printf("directory %s\n", getcwd(directory, sizeof(directory)));
  printf("page size %lu\n", getauxval(AT_PAGESZ));
  for (int i = 0; i < argc; ++i) printf("argument %s\n", argv[i]);
  for (char **variable = environ; *variable; ++variable) printf("variable %s\n", *variable);
  fprintf(stderr, "an error\n");
  return argc;
}
