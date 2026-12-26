// The guest's side of frame_queue.h. It only needs the kernel's headers, so it
// works with any C library.
#pragma once

#include <linux/dma-buf.h>
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

// Returns MAP_FAILED and sets errno if that fails.
static inline void *guest_frame_map(int descriptor, size_t size) {
  return mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
}

// Call these before and after drawing, so that the display sees everything that
// was drawn. They return 0, or -1 and set errno.
static inline int guest_frame_begin(int descriptor) {
  struct dma_buf_sync sync = {DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW};
  return ioctl(descriptor, DMA_BUF_IOCTL_SYNC, &sync);
}
static inline int guest_frame_end(int descriptor) {
  struct dma_buf_sync sync = {DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW};
  return ioctl(descriptor, DMA_BUF_IOCTL_SYNC, &sync);
}
