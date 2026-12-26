// Shows frames that a guest program draws with the CPU, without copying them.
//
// The guest draws straight into memory that the display hardware can read. The
// usual way, copying each frame into a texture and drawing that, takes several
// milliseconds of CPU time for each frame of a full screen.
//
// The app creates the queue and passes the file descriptors to the guest, which
// uses guest_frame.h. The guest has to let you choose its memory: that works for
// your own compositor's clients that take dma-buf buffers, or for a framebuffer
// that you provide. It doesn't for memory that the guest allocated itself.
#pragma once

#include <android/native_window.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct frame_queue frame_queue;

#define FRAME_QUEUE_MAX_FRAMES 8

// Makes count frames with 4 bytes per pixel: red, green, blue and one that is
// ignored. They're scaled to fill the window. Returns NULL and sets errno if
// that fails. ENOTSUP means that this device can't share such memory with other
// programs, so frames have to be copied. This is checked, not assumed.
frame_queue *frame_queue_create(ANativeWindow *window, uint32_t width,
                                uint32_t height, int count);

// The frame's memory. It belongs to the queue.
int frame_queue_descriptor(const frame_queue *queue, int frame);

// The size of a row in bytes, and of a frame.
uint32_t frame_queue_stride(const frame_queue *queue);
uint32_t frame_queue_size(const frame_queue *queue);

// Waits until a frame isn't on the screen any more, and returns it. The guest
// may then draw into it. Returns -1 if that takes longer than the timeout.
int frame_queue_acquire(frame_queue *queue, int timeout_ms);

// Shows a frame after the guest finished drawing it.
void frame_queue_show(frame_queue *queue, int frame);

// The window has to exist until this returns.
void frame_queue_destroy(frame_queue *queue);

#ifdef __cplusplus
}
#endif
