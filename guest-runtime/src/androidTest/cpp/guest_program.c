// A program that prints what it was started with.
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <unistd.h>

extern char **environ;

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
  char directory[512];
  printf("directory %s\n", getcwd(directory, sizeof(directory)));
  printf("page size %lu\n", getauxval(AT_PAGESZ));
  for (int i = 0; i < argc; ++i) printf("argument %s\n", argv[i]);
  for (char **variable = environ; *variable; ++variable) printf("variable %s\n", *variable);
  fprintf(stderr, "an error\n");
  return argc;
}
