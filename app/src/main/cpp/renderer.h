#pragma once

#include <android/native_window.h>
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "digit_image.h"

// Red, green, blue and alpha from 0 to 1, in sRGB.
using Color = std::array<float, 4>;

// Draws strokes to a window with Vulkan. Only one frame is ever in progress, so
// what's on the screen is as recent as possible. Use it from a single thread.
class Renderer {
 public:
  // Returns nullptr if the device doesn't have Vulkan 1.3.
  static std::unique_ptr<Renderer> create();
  ~Renderer();

  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // Draws to window from now on. Call this again when its size changes. With
  // nullptr, stops using the current window before returning.
  void set_window(ANativeWindow* window);

  // Waits for the previous frame and for an image to draw the next one to.
  // Returns false if there is nothing to draw to. If it returns true, call
  // draw_frame() next.
  bool begin_frame();

  // The strokes are in pixels from the middle of the window.
  void draw_frame(std::span<const Segment> strokes, float radius,
                  const Color& background, const Color& ink);

 private:
  struct Image {
    VkImage image;
    VkImageView view;
    VkSemaphore rendered;
  };

  Renderer() = default;
  bool create_device();
  void create_pipeline();
  void create_swapchain();
  void destroy_images();
  void destroy_surface();
  void upload(std::span<const Segment> strokes);
  void destroy_vertices();

  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  uint32_t queue_family_ = 0;
  VkQueue queue_ = VK_NULL_HANDLE;
  PFN_vkCmdBeginRendering begin_rendering_ = nullptr;
  PFN_vkCmdEndRendering end_rendering_ = nullptr;

  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  VkCommandBuffer commands_ = VK_NULL_HANDLE;
  VkFence frame_done_ = VK_NULL_HANDLE;
  VkSemaphore acquired_ = VK_NULL_HANDLE;

  VkBuffer vertices_ = VK_NULL_HANDLE;
  VkDeviceMemory vertices_memory_ = VK_NULL_HANDLE;
  Segment* mapped_vertices_ = nullptr;
  size_t vertices_capacity_ = 0;

  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkExtent2D extent_ = {};
  VkSurfaceTransformFlagBitsKHR transform_ =
      VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
  std::vector<Image> images_;
  uint32_t image_index_ = 0;
};
