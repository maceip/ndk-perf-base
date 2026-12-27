// Starts a program without loading and linking it again each time.
//
// Most of the time that a small program takes is spent on finding, mapping and
// relocating its libraries. This does it once: the program is started ahead of
// time with libwarm_start.so in LD_PRELOAD, which stops it right before its own
// code runs. Every start then copies that process with fork(), like Android
// does with the zygote. The program doesn't need any changes, and may use
// Android's C library or another one, such as glibc.
//
// Differences from starting it normally:
//   - It's a child of the stopped process, not of the caller. warm_program_wait()
//     passes on the exit status, and signals can be sent to the process ID.
//   - The constructors of its libraries only run once, with the arguments and
//     the environment that warm_program_create() gets.
//   - All copies have the same memory layout, as apps have too. Don't use this
//     where programs have to be protected from each other.
//   - Changes to the program's file only count after making a new warm_program.
#pragma once

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct warm_program warm_program;

// Starts arguments[0], which has to be a path, and stops it before main().
// The arguments are what has to be executed to run the program, so they can
// begin with a loader such as /system/bin/linker64. preload is the path of
// libwarm_start.so. The environment is used for loading the program. Returns
// NULL and sets errno if that fails, to ENOTSUP if one of the program's libraries
// starts a thread while it's loaded: copies wouldn't have that thread.
warm_program *warm_program_create(const char *const arguments[],
                                  const char *const environment[],
                                  const char *preload);

// Starts a copy. arguments[0] is the program's name, without a loader. Its
// standard input, output and error are the given file descriptors. The working
// directory is the caller's. Returns a file descriptor for
// warm_program_wait(), or -1 and sets errno. Different threads can do this at
// the same time.
int warm_program_start(warm_program *program, const char *const arguments[],
                       const char *const environment[],
                       const int descriptors[3], pid_t *process);

// Waits until the copy ends, closes started, and returns its status in the same
// form as waitpid(). Status 127 can also mean that the copy couldn't use the
// working directory or a file descriptor. Returns -1 if the stopped process is
// gone.
int warm_program_wait(int started);

// Ends the stopped process. Copies that are still running continue.
void warm_program_destroy(warm_program *program);

#ifdef __cplusplus
}
#endif
