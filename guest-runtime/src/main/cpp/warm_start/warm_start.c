#define _GNU_SOURCE
#include "guest_runtime/warm_start.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "protocol.h"

struct warm_program {
  pid_t process;
  int control;
};

static size_t count_strings(const char *const strings[]) {
  size_t count = 0;
  while (strings[count] != NULL) ++count;
  return count;
}

static bool send_descriptors(int socket, const void *data, size_t size,
                             const int *descriptors, int count) {
  _Alignas(struct cmsghdr) char control[CMSG_SPACE(4 * sizeof(int))] = {0};
  struct iovec vector = {(void *)data, size};
  struct msghdr message = {.msg_iov = &vector,
                           .msg_iovlen = 1,
                           .msg_control = control,
                           .msg_controllen =
                               CMSG_SPACE((size_t)count * sizeof(int))};
  struct cmsghdr *header = CMSG_FIRSTHDR(&message);
  header->cmsg_level = SOL_SOCKET;
  header->cmsg_type = SCM_RIGHTS;
  header->cmsg_len = CMSG_LEN((size_t)count * sizeof(int));
  memcpy(CMSG_DATA(header), descriptors, (size_t)count * sizeof(int));
  return TEMP_FAILURE_RETRY(sendmsg(socket, &message, MSG_NOSIGNAL)) ==
         (ssize_t)size;
}

static bool send_all(int socket, const char *data, size_t size) {
  while (size > 0) {
    const ssize_t count =
        TEMP_FAILURE_RETRY(send(socket, data, size, MSG_NOSIGNAL));
    if (count < 0) return false;
    data += count;
    size -= (size_t)count;
  }
  return true;
}

static bool receive_reply(int socket, int32_t *value) {
  struct warm_start_reply reply;
  const ssize_t size =
      TEMP_FAILURE_RETRY(recv(socket, &reply, sizeof(reply), MSG_WAITALL));
  if (size != sizeof(reply)) {
    if (size >= 0) errno = ECONNRESET;
    return false;
  }
  *value = reply.value;
  return true;
}

warm_program *warm_program_create(const char *const arguments[],
                                  const char *const environment[],
                                  const char *preload) {
  // The empty variables at the end reserve the room that the arguments and
  // variables of the copies need.
  const size_t variables = count_strings(environment);
  const size_t reserved = WARM_START_MAX_STRINGS + 128;
  const char **padded = calloc(variables + 2 + reserved + 1, sizeof(char *));
  warm_program *program = calloc(1, sizeof(*program));
  char *preload_variable = NULL;
  char socket_variable[sizeof(WARM_START_SOCKET) + 16];
  int sockets[2] = {-1, -1};
  if (padded == NULL || program == NULL ||
      socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sockets) != 0) {
    goto failed;
  }
  const char *other_preloads = "";
  size_t count = 0;
  for (size_t i = 0; i < variables; ++i) {
    if (strncmp(environment[i], "LD_PRELOAD=", 11) == 0) {
      other_preloads = environment[i] + 11;
    } else {
      padded[count++] = environment[i];
    }
  }
  if (asprintf(&preload_variable, "LD_PRELOAD=%s%s%s", preload,
               *other_preloads ? ":" : "", other_preloads) < 0) {
    preload_variable = NULL;
    goto failed;
  }
  snprintf(socket_variable, sizeof(socket_variable), WARM_START_SOCKET "=%d",
           sockets[1]);
  padded[count++] = preload_variable;
  padded[count++] = socket_variable;
  for (size_t i = 0; i < reserved; ++i) padded[count++] = "";

  // Copying a whole app with fork() would take long. Until execve(), this only
  // makes calls that don't change anything in the app.
  program->process = vfork();
  if (program->process == 0) {
    fcntl(sockets[1], F_SETFD, 0);
    execve(arguments[0], (char *const *)arguments, (char *const *)padded);
    _exit(127);
  }
  if (program->process < 0) goto failed;
  close(sockets[1]);
  sockets[1] = -1;
  program->control = sockets[0];
  int32_t ready;
  const bool replied = receive_reply(program->control, &ready);
  if (!replied || ready != WARM_START_READY) {
    kill(program->process, SIGKILL);
    TEMP_FAILURE_RETRY(waitpid(program->process, NULL, 0));
    errno = replied ? ENOTSUP : ENOEXEC;
    goto failed;
  }
  free(preload_variable);
  free(padded);
  return program;

failed:;
  const int error = errno;
  if (sockets[0] >= 0) close(sockets[0]);
  if (sockets[1] >= 0) close(sockets[1]);
  free(preload_variable);
  free(padded);
  free(program);
  errno = error;
  return NULL;
}

int warm_program_start(warm_program *program, const char *const arguments[],
                       const char *const environment[],
                       const int descriptors[3], pid_t *process) {
  struct warm_start_request request = {
      .argument_count = (uint32_t)count_strings(arguments),
      .environment_count = (uint32_t)count_strings(environment),
  };
  if (request.argument_count == 0) {
    errno = EINVAL;
    return -1;
  }
  char *directory = getcwd(NULL, 0);
  if (directory == NULL) return -1;
  const char *const directories[] = {directory, NULL};
  const char *const *const lists[] = {directories, arguments, environment};
  const int list_count = sizeof(lists) / sizeof(lists[0]);
  size_t bytes = 0;
  for (int list = 0; list < list_count; ++list) {
    for (const char *const *string = lists[list]; *string != NULL; ++string) {
      bytes += strlen(*string) + 1;
    }
  }
  if (bytes > WARM_START_MAX_BYTES ||
      request.argument_count + request.environment_count >
          WARM_START_MAX_STRINGS) {
    free(directory);
    errno = E2BIG;
    return -1;
  }
  request.bytes = (uint32_t)bytes;
  char *data = malloc(bytes);
  if (data == NULL) {
    free(directory);
    errno = ENOMEM;
    return -1;
  }
  char *end = data;
  for (int list = 0; list < list_count; ++list) {
    for (const char *const *string = lists[list]; *string != NULL; ++string) {
      const size_t size = strlen(*string) + 1;
      memcpy(end, *string, size);
      end += size;
    }
  }
  free(directory);

  int sockets[2] = {-1, -1};
  int result = -1;
  int32_t id;
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) {
    goto done;
  }
  if (!send_descriptors(program->control, "", 1, &sockets[1], 1)) goto done;
  close(sockets[1]);
  sockets[1] = -1;
  if (!send_descriptors(sockets[0], &request, sizeof(request), descriptors, 3) ||
      !send_all(sockets[0], data, bytes) || !receive_reply(sockets[0], &id)) {
    goto done;
  }
  if (process != NULL) *process = id;
  result = sockets[0];

done:;
  const int error = errno;
  if (result < 0 && sockets[0] >= 0) close(sockets[0]);
  if (sockets[1] >= 0) close(sockets[1]);
  free(data);
  errno = error;
  return result;
}

int warm_program_wait(int started) {
  int32_t status;
  const bool received = receive_reply(started, &status);
  const int error = errno;
  close(started);
  errno = error;
  return received ? status : -1;
}

void warm_program_destroy(warm_program *program) {
  if (program == NULL) return;
  close(program->control);
  TEMP_FAILURE_RETRY(waitpid(program->process, NULL, 0));
  free(program);
}
