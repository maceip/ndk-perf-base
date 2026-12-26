// Tells Android how fast a guest program has to be.
//
// Android picks CPU clocks and cores for an app's threads from how long the app
// says its frames take. Guest programs can't say that, because they don't know
// that they run on Android. This does it for them, in the app: it finds the
// threads that do the guest's work, and reports how long each frame took.
//
//   guest_hints *hints = guest_hints_create(process, 16666667);
//   // After telling the guest to draw, for example with a Wayland frame
//   // callback, and getting its next frame:
//   guest_hints_report(hints, frame_received - frame_requested);
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct guest_hints guest_hints;

// The process has to be started by this app, and target_ns is how long a frame
// may take. Returns NULL and sets errno if there isn't enough memory or the
// device doesn't support this, as before Android 13. Use it on one thread.
guest_hints *guest_hints_create(pid_t process, int64_t target_ns);

// Returns whether Android accepted it.
bool guest_hints_report(guest_hints *hints, int64_t actual_ns);

// The threads that Android currently knows about, for tests and debugging.
int guest_hints_threads(const guest_hints *hints, pid_t *threads, int size);

void guest_hints_destroy(guest_hints *hints);

#ifdef __cplusplus
}
#endif
