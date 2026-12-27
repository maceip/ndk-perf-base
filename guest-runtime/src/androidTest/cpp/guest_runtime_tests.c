// Lets GuestRuntimeTest.kt call the C functions.
#define _GNU_SOURCE
#include <android/native_window_jni.h>
#include <errno.h>
#include <jni.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "guest_runtime/frame_queue.h"
#include "guest_runtime/guest_hints.h"
#include "guest_runtime/warm_start.h"

#define TEST(result, name) \
  JNIEXPORT result JNICALL Java_io_github_maceip_guestruntime_Native_##name

static const char **strings_of(JNIEnv *env, jobjectArray strings) {
  const jsize count = (*env)->GetArrayLength(env, strings);
  const char **copies = calloc((size_t)count + 1, sizeof(char *));
  for (jsize i = 0; i < count; ++i) {
    const jstring string = (*env)->GetObjectArrayElement(env, strings, i);
    const char *characters = (*env)->GetStringUTFChars(env, string, NULL);
    copies[i] = strdup(characters);
    (*env)->ReleaseStringUTFChars(env, string, characters);
    (*env)->DeleteLocalRef(env, string);
  }
  return copies;
}

static void free_strings(const char **strings) {
  for (size_t i = 0; strings[i] != NULL; ++i) free((char *)strings[i]);
  free(strings);
}

static void throw_error(JNIEnv *env, const char *what) {
  char message[256];
  snprintf(message, sizeof(message), "%s: %s", what, strerror(errno));
  (*env)->ThrowNew(env, (*env)->FindClass(env, "java/io/IOException"), message);
}

TEST(jlong, warmCreate)(JNIEnv *env, jclass c, jobjectArray command, jobjectArray environment, jstring preload) {
  (void)c;
  const char **arguments = strings_of(env, command);
  const char **variables = strings_of(env, environment);
  const char *path = (*env)->GetStringUTFChars(env, preload, NULL);
  warm_program *program = warm_program_create(arguments, variables, path);
  if (program == NULL) throw_error(env, "warm_program_create");
  (*env)->ReleaseStringUTFChars(env, preload, path);
  free_strings(arguments);
  free_strings(variables);
  return (jlong)program;
}

// Returns the descriptor for warmWait and the process ID.
TEST(jintArray, warmStart)(JNIEnv *env, jclass c, jlong program, jobjectArray command, jobjectArray environment, jint in, jint out, jint err) {
  (void)c;
  const char **arguments = strings_of(env, command);
  const char **variables = strings_of(env, environment);
  const int descriptors[] = {in, out, err};
  jint result[2] = {-1, 0};
  result[0] = warm_program_start((warm_program *)program, arguments, variables, descriptors, &result[1]);
  if (result[0] < 0) throw_error(env, "warm_program_start");
  free_strings(arguments);
  free_strings(variables);
  if (result[0] < 0) return NULL;
  const jintArray array = (*env)->NewIntArray(env, 2);
  if (array != NULL) (*env)->SetIntArrayRegion(env, array, 0, 2, result);
  return array;
}

TEST(jint, warmWait)(JNIEnv *env, jclass c, jint started) {
  (void)env, (void)c;
  return warm_program_wait(started);
}

TEST(void, warmDestroy)(JNIEnv *env, jclass c, jlong program) {
  (void)env, (void)c;
  warm_program_destroy((warm_program *)program);
}

TEST(jlong, hintsCreate)(JNIEnv *env, jclass c, jint process, jlong target) {
  (void)c;
  guest_hints *hints = guest_hints_create(process, target);
  if (hints == NULL) throw_error(env, "guest_hints_create");
  return (jlong)hints;
}

TEST(jboolean, hintsReport)(JNIEnv *env, jclass c, jlong hints, jlong actual) {
  (void)env, (void)c;
  return guest_hints_report((guest_hints *)hints, actual);
}

TEST(jintArray, hintsThreads)(JNIEnv *env, jclass c, jlong hints) {
  (void)c;
  pid_t threads[16];
  const int count = guest_hints_threads((guest_hints *)hints, threads, 16);
  const jintArray array = (*env)->NewIntArray(env, count);
  (*env)->SetIntArrayRegion(env, array, 0, count, threads);
  return array;
}

TEST(void, hintsDestroy)(JNIEnv *env, jclass c, jlong hints) {
  (void)env, (void)c;
  guest_hints_destroy((guest_hints *)hints);
}

TEST(jlong, framesCreate)(JNIEnv *env, jclass c, jobject surface, jint width, jint height, jint count) {
  (void)c;
  ANativeWindow *window = ANativeWindow_fromSurface(env, surface);
  frame_queue *queue = frame_queue_create(window, (uint32_t)width, (uint32_t)height, count);
  if (queue == NULL) throw_error(env, "frame_queue_create");
  ANativeWindow_release(window);
  return (jlong)queue;
}

// Starts a program that has the frames as descriptors 3, 4 and so on.
TEST(jint, framesStartGuest)(JNIEnv *env, jclass c, jlong handle, jint count, jobjectArray command, jint in, jint out) {
  (void)c;
  const frame_queue *queue = (frame_queue *)handle;
  const char **arguments = strings_of(env, command);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  // First to numbers that none of them has yet.
  posix_spawn_file_actions_adddup2(&actions, in, 500);
  posix_spawn_file_actions_adddup2(&actions, out, 501);
  for (int i = 0; i < count; ++i) posix_spawn_file_actions_adddup2(&actions, frame_queue_descriptor(queue, i), 502 + i);
  posix_spawn_file_actions_adddup2(&actions, 500, 0);
  posix_spawn_file_actions_adddup2(&actions, 501, 1);
  for (int i = 0; i < count; ++i) posix_spawn_file_actions_adddup2(&actions, 502 + i, 3 + i);
  pid_t process;
  const int error = posix_spawn(&process, arguments[0], &actions, NULL, (char *const *)arguments, NULL);
  posix_spawn_file_actions_destroy(&actions);
  free_strings(arguments);
  if (error != 0) {
    errno = error;
    throw_error(env, "posix_spawn");
  }
  return process;
}

TEST(jint, framesStride)(JNIEnv *env, jclass c, jlong queue) {
  (void)env, (void)c;
  return (jint)frame_queue_stride((frame_queue *)queue);
}

TEST(jint, framesAcquire)(JNIEnv *env, jclass c, jlong queue, jint timeout) {
  (void)env, (void)c;
  return frame_queue_acquire((frame_queue *)queue, timeout);
}

TEST(void, framesShow)(JNIEnv *env, jclass c, jlong queue, jint frame) {
  (void)env, (void)c;
  frame_queue_show((frame_queue *)queue, frame);
}

TEST(void, framesDestroy)(JNIEnv *env, jclass c, jlong queue) {
  (void)env, (void)c;
  frame_queue_destroy((frame_queue *)queue);
}

TEST(jint, waitFor)(JNIEnv *env, jclass c, jint process) {
  (void)env, (void)c;
  int status = -1;
  TEMP_FAILURE_RETRY(waitpid(process, &status, 0));
  return status;
}
