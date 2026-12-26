#include <errno.h>
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "run_in_process.h"

// The result is never freed, because the program uses it until the process ends.
static const char **copy_strings(JNIEnv *env, jobjectArray strings) {
  const jsize count = (*env)->GetArrayLength(env, strings);
  const char **copies = calloc((size_t)count + 1, sizeof(char *));
  if (copies == NULL) abort();
  for (jsize i = 0; i < count; ++i) {
    const jbyteArray string = (*env)->GetObjectArrayElement(env, strings, i);
    const jsize size = (*env)->GetArrayLength(env, string);
    char *copy = calloc((size_t)size + 1, 1);
    if (copy == NULL) abort();
    (*env)->GetByteArrayRegion(env, string, 0, size, (jbyte *)copy);
    (*env)->DeleteLocalRef(env, string);
    copies[i] = copy;
  }
  return copies;
}

// Only returns if the program can't be started.
JNIEXPORT void JNICALL
Java_io_github_maceip_guestruntime_GuestService_runInProcess(
    JNIEnv *env, jclass class, jobjectArray command, jobjectArray environment,
    jbyteArray directory, jint input, jint output, jint error) {
  (void)class;
  const char **arguments = copy_strings(env, command);
  const char **variables = copy_strings(env, environment);
  char path[4096] = {0};
  const jsize size = (*env)->GetArrayLength(env, directory);
  if (size >= (jsize)sizeof(path)) return;
  (*env)->GetByteArrayRegion(env, directory, 0, size, (jbyte *)path);
  if (chdir(path) != 0) return;
  const int descriptors[] = {input, output, error};
  for (int i = 0; i < 3; ++i) {
    dup2(descriptors[i], i);
    if (descriptors[i] > 2) close(descriptors[i]);
  }
  run_in_process(arguments, variables);
  dprintf(2, "%s: %s\n", arguments[0], strerror(errno));
}
