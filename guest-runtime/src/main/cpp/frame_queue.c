#include "guest_runtime/frame_queue.h"

#include <android/hardware_buffer.h>
#include <android/surface_control.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "guest_runtime/guest_frame.h"

enum frame_state { FREE, DRAWING, SHOWN };

struct frame {
  AHardwareBuffer *buffer;
  int descriptor;  // Belongs to the buffer.
  enum frame_state state;
  int fence;  // Signalled when the display is done with it, or -1.
};

struct frame_queue {
  ASurfaceControl *surface;
  uint32_t stride;
  uint32_t size;
  int count;
  struct frame frames[FRAME_QUEUE_MAX_FRAMES];

  pthread_mutex_t mutex;
  pthread_cond_t changed;
  // The rest, and the frames' states and fences, are guarded by mutex.
  int shown;    // The last one that was shown, or -1.
  int pending;  // Transactions that haven't completed.
};

// What a transaction replaces.
struct transaction {
  frame_queue *queue;
  int previous;
};

// From the platform's native_handle.h.
struct native_handle {
  int version;
  int descriptor_count;
  int integer_count;
  int data[];
};

// The NDK's headers leave this function out, although apps can call it. What a
// handle contains is up to the device, so check that it's the frame's memory.
static int find_descriptor(AHardwareBuffer *buffer, uint32_t size) {
  typedef const struct native_handle *(*get_handle)(const AHardwareBuffer *);
  const get_handle get =
      (get_handle)dlsym(RTLD_DEFAULT, "AHardwareBuffer_getNativeHandle");
  const struct native_handle *handle = get == NULL ? NULL : get(buffer);
  if (handle == NULL) return -1;
  for (int i = 0; i < handle->descriptor_count; ++i) {
    const int descriptor = handle->data[i];
    if (lseek(descriptor, 0, SEEK_END) < (off_t)size) continue;
    unsigned char *shared = guest_frame_map(descriptor, size);
    if (shared == MAP_FAILED) continue;
    bool matches = guest_frame_begin(descriptor) == 0;
    if (matches) {
      for (uint32_t j = 0; j < size; j += 4093) shared[j] = (unsigned char)(j >> 4);
      matches = guest_frame_end(descriptor) == 0;
    }
    void *locked;
    if (matches && AHardwareBuffer_lock(buffer,
                                        AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
                                            AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN,
                                        -1, NULL, &locked) == 0) {
      unsigned char *pixels = locked;
      for (uint32_t j = 0; j < size; j += 4093) {
        if (pixels[j] != (unsigned char)(j >> 4)) matches = false;
      }
      memset(pixels, 0, size);
      AHardwareBuffer_unlock(buffer, NULL);
    } else {
      matches = false;
    }
    munmap(shared, size);
    if (matches) return descriptor;
  }
  return -1;
}

frame_queue *frame_queue_create(ANativeWindow *window, uint32_t width,
                                uint32_t height, int count) {
  if (count < 2 || count > FRAME_QUEUE_MAX_FRAMES || width == 0 ||
      height == 0) {
    errno = EINVAL;
    return NULL;
  }
  frame_queue *queue = calloc(1, sizeof(*queue));
  if (queue == NULL) return NULL;
  queue->shown = -1;
  pthread_mutex_init(&queue->mutex, NULL);
  pthread_condattr_t attributes;
  pthread_condattr_init(&attributes);
  pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
  pthread_cond_init(&queue->changed, &attributes);
  pthread_condattr_destroy(&attributes);

  int error = 0;
  for (int i = 0; i < count && error == 0; ++i) {
    struct frame *frame = &queue->frames[i];
    frame->fence = -1;
    AHardwareBuffer_Desc description = {
        .width = width,
        .height = height,
        .layers = 1,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM,
        .usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
                 AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
                 AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                 AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY,
    };
    if (AHardwareBuffer_allocate(&description, &frame->buffer) != 0) {
      error = ENOMEM;
      break;
    }
    queue->count = i + 1;
    AHardwareBuffer_describe(frame->buffer, &description);
    queue->stride = description.stride * 4;
    queue->size = queue->stride * height;
    frame->descriptor = find_descriptor(frame->buffer, queue->size);
    if (frame->descriptor < 0) error = ENOTSUP;
  }
  if (error == 0) {
    queue->surface = ASurfaceControl_createFromWindow(window, "frame_queue");
    if (queue->surface == NULL) error = EINVAL;
  }
  if (error != 0) {
    frame_queue_destroy(queue);
    errno = error;
    return NULL;
  }

  const ARect source = {0, 0, (int32_t)width, (int32_t)height};
  const ARect destination = {0, 0, ANativeWindow_getWidth(window),
                             ANativeWindow_getHeight(window)};
  ASurfaceTransaction *transaction = ASurfaceTransaction_create();
  ASurfaceTransaction_setGeometry(transaction, queue->surface, &source,
                                  &destination,
                                  ANATIVEWINDOW_TRANSFORM_IDENTITY);
  ASurfaceTransaction_setBufferTransparency(
      transaction, queue->surface, ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE);
  ASurfaceTransaction_setVisibility(transaction, queue->surface,
                                    ASURFACE_TRANSACTION_VISIBILITY_SHOW);
  ASurfaceTransaction_apply(transaction);
  ASurfaceTransaction_delete(transaction);
  return queue;
}

int frame_queue_descriptor(const frame_queue *queue, int frame) {
  return queue->frames[frame].descriptor;
}

uint32_t frame_queue_stride(const frame_queue *queue) { return queue->stride; }

uint32_t frame_queue_size(const frame_queue *queue) { return queue->size; }

int frame_queue_acquire(frame_queue *queue, int timeout_ms) {
  struct timespec until;
  clock_gettime(CLOCK_MONOTONIC, &until);
  until.tv_sec += timeout_ms / 1000;
  until.tv_nsec += (long)(timeout_ms % 1000) * 1000000;
  if (until.tv_nsec >= 1000000000) {
    until.tv_nsec -= 1000000000;
    ++until.tv_sec;
  }
  int found = -1;
  int fence = -1;
  pthread_mutex_lock(&queue->mutex);
  for (;;) {
    for (int i = 0; i < queue->count && found < 0; ++i) {
      if (queue->frames[i].state == FREE) found = i;
    }
    if (found >= 0) break;
    if (pthread_cond_timedwait(&queue->changed, &queue->mutex, &until) != 0) {
      break;
    }
  }
  if (found >= 0) {
    queue->frames[found].state = DRAWING;
    fence = queue->frames[found].fence;
    queue->frames[found].fence = -1;
  }
  pthread_mutex_unlock(&queue->mutex);
  if (fence >= 0) {
    struct pollfd entry = {.fd = fence, .events = POLLIN};
    const int ready = TEMP_FAILURE_RETRY(poll(&entry, 1, timeout_ms));
    if (ready <= 0) {
      pthread_mutex_lock(&queue->mutex);
      queue->frames[found].state = FREE;
      queue->frames[found].fence = fence;
      pthread_mutex_unlock(&queue->mutex);
      return -1;
    }
    close(fence);
  }
  return found;
}

static void on_complete(void *context, ASurfaceTransactionStats *statistics) {
  struct transaction *transaction = context;
  frame_queue *queue = transaction->queue;
  int fence = -1;
  if (transaction->previous >= 0) {
    fence = ASurfaceTransactionStats_getPreviousReleaseFenceFd(statistics,
                                                               queue->surface);
  }
  pthread_mutex_lock(&queue->mutex);
  if (transaction->previous >= 0) {
    queue->frames[transaction->previous].state = FREE;
    queue->frames[transaction->previous].fence = fence;
  }
  --queue->pending;
  pthread_cond_broadcast(&queue->changed);
  pthread_mutex_unlock(&queue->mutex);
  free(transaction);
}

static void apply(frame_queue *queue, AHardwareBuffer *buffer, int previous) {
  struct transaction *context = malloc(sizeof(*context));
  if (context == NULL) abort();
  *context = (struct transaction){queue, previous};
  ASurfaceTransaction *transaction = ASurfaceTransaction_create();
  ASurfaceTransaction_setBuffer(transaction, queue->surface, buffer, -1);
  ASurfaceTransaction_setOnComplete(transaction, context, on_complete);
  ASurfaceTransaction_apply(transaction);
  ASurfaceTransaction_delete(transaction);
}

void frame_queue_show(frame_queue *queue, int frame) {
  pthread_mutex_lock(&queue->mutex);
  const int previous = queue->shown;
  queue->shown = frame;
  queue->frames[frame].state = SHOWN;
  ++queue->pending;
  pthread_mutex_unlock(&queue->mutex);
  apply(queue, queue->frames[frame].buffer, previous);
}

void frame_queue_destroy(frame_queue *queue) {
  if (queue == NULL) return;
  if (queue->surface != NULL) {
    ASurfaceTransaction *transaction = ASurfaceTransaction_create();
    ASurfaceTransaction_reparent(transaction, queue->surface, NULL);
    ASurfaceTransaction_apply(transaction);
    ASurfaceTransaction_delete(transaction);
    pthread_mutex_lock(&queue->mutex);
    while (queue->pending > 0) {
      pthread_cond_wait(&queue->changed, &queue->mutex);
    }
    pthread_mutex_unlock(&queue->mutex);
    ASurfaceControl_release(queue->surface);
  }
  for (int i = 0; i < queue->count; ++i) {
    if (queue->frames[i].fence >= 0) close(queue->frames[i].fence);
    AHardwareBuffer_release(queue->frames[i].buffer);
  }
  pthread_cond_destroy(&queue->changed);
  pthread_mutex_destroy(&queue->mutex);
  free(queue);
}
