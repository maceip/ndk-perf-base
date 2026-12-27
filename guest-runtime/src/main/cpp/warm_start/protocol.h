// What warm_start.c and preload.c send each other.
#pragma once

#include <stdint.h>

// The environment variable that has the number of the preload's socket.
#define WARM_START_SOCKET "GUEST_RUNTIME_WARM_START"

// The stopped process keeps this much room for arguments and environment
// variables. Longer ones don't fit, as with execve(), which allows more.
#define WARM_START_MAX_STRINGS 8192
#define WARM_START_MAX_BYTES (1024 * 1024)

// What the stopped process sends once at first.
#define WARM_START_READY 0
#define WARM_START_HAS_THREADS 1

// The request has three file descriptors: standard input, output and error. It
// comes through a socket of its own. The strings that follow are the working
// directory, the arguments and the environment variables. The directory isn't a
// descriptor, because SELinux doesn't let apps receive one for "/", where they
// start.
struct warm_start_request {
  uint32_t argument_count;
  uint32_t environment_count;
  uint32_t bytes;  // Of the strings, each with a 0 at its end.
};

// The replies to a request: first the process ID, then the status when it ended.
struct warm_start_reply {
  int32_t value;
};
