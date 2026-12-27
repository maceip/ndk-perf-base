#pragma once

// Replaces what the calling thread does with a program, like execve(), but
// keeps the process. This has to be the main thread, because C libraries expect
// to start on it. The other threads stay, but never run again. So whoever waits
// for one of them, such as for the reply to a binder call, waits until the
// process ends, which it does with the program. Returns -1 and sets errno if
// the program can't be loaded.
int run_in_process(const char *const arguments[],
                   const char *const environment[]);
