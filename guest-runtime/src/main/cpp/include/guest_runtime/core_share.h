// Makes system calls that another process answers cheaper.
//
// When a supervisor answers a guest's system calls, through seccomp user
// notifications or ptrace, every call wakes the supervisor and then the guest.
// If they are on different cores, both wake-ups have to get a sleeping core
// going, which takes much longer than the call itself. This keeps a guest thread
// on the supervisor's core while it makes a lot of calls, and lets it go when it
// computes instead, so that programs with several threads still use every core.
//
//   core_share *share = core_share_create();       // On the supervisor's thread.
//   for (;;) {
//     ioctl(listener, SECCOMP_IOCTL_NOTIF_RECV, &request);
//     core_share_call(share, request.pid);
//     ...
//     core_share_reply(share, request.pid);
//     ioctl(listener, SECCOMP_IOCTL_NOTIF_SEND, &response);
//   }
#pragma once

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct core_share core_share;

// Reserves a core for the calling thread and the guest threads that it answers.
// Nothing moves until a guest thread makes several calls in quick succession.
// Every core_share in a process uses a different core, and does nothing if there
// is none left. Returns NULL and sets errno if there isn't enough memory.
// Use it only on this thread.
core_share *core_share_create(void);

// Lets go of all threads.
void core_share_destroy(core_share *share);

// A guest thread made a call, and is waiting for the reply.
void core_share_call(core_share *share, pid_t thread);

// The guest thread is about to continue.
void core_share_reply(core_share *share, pid_t thread);

#ifdef __cplusplus
}
#endif
