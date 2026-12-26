#pragma once

// Replaces what the calling thread does with a program, like execve(), but
// keeps the process and its other threads. This has to be the main thread,
// because C libraries expect to start on it. When the program ends, the process
// does too. Returns -1 and sets errno if the program can't be loaded.
int run_in_process(const char *const arguments[],
                   const char *const environment[]);
