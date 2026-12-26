#define VK_USE_PLATFORM_ANDROID_KHR
#include "renderer.h"

#include <android/log.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace {

constexpr VkFormat kFormat = VK_FORMAT_R8G8B8A8_UNORM;

alignas(uint32_t) constexpr unsigned char kVertexShader[] = {
#embed "shaders/ink.vert.spv"
};
alignas(uint32_t) constexpr unsigned char kFragmentShader[] = {
#embed "shaders/ink.frag.spv"
};

// Matches the push constants in the shaders.
struct FrameConstants {
  float to_clip[2][2];  // Two columns.
  Color ink;
  float radius;
};

// For errors that can't be recovered from, such as running out of memory.
void check(VkResult result, const char* what) {
  if (result != VK_SUCCESS) {
    __android_log_assert(nullptr, "app", "%s failed: %d", what, result);
  }
}
#define CHECK_VK(call) check(call, #call)

bool has_swapchain_extension(VkPhysicalDevice device) {
  uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> extensions(count);
  vkEnumerateDeviceExtensionProperties(device, nullptr, &count,
                                       extensions.data());
  return std::ranges::any_of(extensions, [](const auto& extension) {
    return strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) ==
           0;
  });
}

// The validation layer finds mistakes in how Vulkan is used and writes them to
// the log. It only runs in debug builds, and only if it's in the APK.
std::vector<const char*> layers() {
#if !defined(NDEBUG)
  static constexpr const char* kValidation = "VK_LAYER_KHRONOS_validation";
  uint32_t count = 0;
  vkEnumerateInstanceLayerProperties(&count, nullptr);
  std::vector<VkLayerProperties> available(count);
  vkEnumerateInstanceLayerProperties(&count, available.data());
  if (std::ranges::any_of(available, [](const auto& layer) {
        return strcmp(layer.layerName, kValidation) == 0;
      })) {
    __android_log_print(ANDROID_LOG_INFO, "app", "Using %s", kValidation);
    return {kValidation};
  }
#endif
  return {};
}

VkSemaphore create_semaphore(VkDevice device) {
  const VkSemaphoreCreateInfo info = {
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkSemaphore semaphore;
  CHECK_VK(vkCreateSemaphore(device, &info, nullptr, &semaphore));
  return semaphore;
}

VkShaderModule create_shader(VkDevice device,
                             std::span<const unsigned char> code) {
  const VkShaderModuleCreateInfo info = {
      .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
      .codeSize = code.size(),
      .pCode = reinterpret_cast<const uint32_t*>(code.data())};
  VkShaderModule shader;
  CHECK_VK(vkCreateShaderModule(device, &info, nullptr, &shader));
  return shader;
}

}  // namespace

std::unique_ptr<Renderer> Renderer::create() {
  std::unique_ptr<Renderer> renderer(new Renderer);
  if (!renderer->create_device()) return nullptr;
  renderer->create_pipeline();
  return renderer;
}

Renderer::~Renderer() {
  if (device_ != VK_NULL_HANDLE) {
    destroy_surface();
    destroy_vertices();
    vkDestroySemaphore(device_, acquired_, nullptr);
    vkDestroyFence(device_, frame_done_, nullptr);
    vkDestroyCommandPool(device_, command_pool_, nullptr);
    vkDestroyPipeline(device_, pipeline_, nullptr);
    vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
    vkDestroyDevice(device_, nullptr);
  }
  if (instance_ != VK_NULL_HANDLE) vkDestroyInstance(instance_, nullptr);
}

bool Renderer::create_device() {
  const VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                 .apiVersion = VK_API_VERSION_1_3};
  const char* const instance_extensions[] = {
      VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
  const std::vector<const char*> enabled_layers = layers();
  const VkInstanceCreateInfo instance_info = {
      .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
      .pApplicationInfo = &app,
      .enabledLayerCount = static_cast<uint32_t>(enabled_layers.size()),
      .ppEnabledLayerNames = enabled_layers.data(),
      .enabledExtensionCount = std::size(instance_extensions),
      .ppEnabledExtensionNames = instance_extensions};
  if (vkCreateInstance(&instance_info, nullptr, &instance_) != VK_SUCCESS) {
    return false;
  }

  uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(instance_, &count, devices.data());
  for (const VkPhysicalDevice device : devices) {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(device, &properties);
    if (properties.apiVersion < VK_API_VERSION_1_3) continue;
    if (!has_swapchain_extension(device)) continue;

    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count,
                                             families.data());
    // On Android, every queue family can draw to every window.
    const auto family = std::ranges::find_if(families, [](const auto& f) {
      return (f.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
    });
    if (family == families.end()) continue;
    physical_device_ = device;
    queue_family_ = static_cast<uint32_t>(family - families.begin());
    break;
  }
  if (physical_device_ == VK_NULL_HANDLE) return false;

  const float priority = 1.0f;
  const VkDeviceQueueCreateInfo queue_info = {
      .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
      .queueFamilyIndex = queue_family_,
      .queueCount = 1,
      .pQueuePriorities = &priority};
  // Every Vulkan 1.3 device has this feature.
  VkPhysicalDeviceVulkan13Features features = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
      .dynamicRendering = VK_TRUE};
  const char* const device_extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  const VkDeviceCreateInfo device_info = {
      .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
      .pNext = &features,
      .queueCreateInfoCount = 1,
      .pQueueCreateInfos = &queue_info,
      .enabledExtensionCount = std::size(device_extensions),
      .ppEnabledExtensionNames = device_extensions};
  if (vkCreateDevice(physical_device_, &device_info, nullptr, &device_) !=
      VK_SUCCESS) {
    return false;
  }
  vkGetDeviceQueue(device_, queue_family_, 0, &queue_);

  // libvulkan.so only exports these from Android 13.
  begin_rendering_ = reinterpret_cast<PFN_vkCmdBeginRendering>(
      vkGetDeviceProcAddr(device_, "vkCmdBeginRendering"));
  end_rendering_ = reinterpret_cast<PFN_vkCmdEndRendering>(
      vkGetDeviceProcAddr(device_, "vkCmdEndRendering"));

  const VkCommandPoolCreateInfo pool_info = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
      .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
      .queueFamilyIndex = queue_family_};
  CHECK_VK(vkCreateCommandPool(device_, &pool_info, nullptr, &command_pool_));
  const VkCommandBufferAllocateInfo commands_info = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
      .commandPool = command_pool_,
      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
      .commandBufferCount = 1};
  CHECK_VK(vkAllocateCommandBuffers(device_, &commands_info, &commands_));
  const VkFenceCreateInfo fence_info = {
      .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
      .flags = VK_FENCE_CREATE_SIGNALED_BIT};
  CHECK_VK(vkCreateFence(device_, &fence_info, nullptr, &frame_done_));
  acquired_ = create_semaphore(device_);
  return true;
}

void Renderer::create_pipeline() {
  const VkPushConstantRange constants = {
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
      .size = sizeof(FrameConstants)};
  const VkPipelineLayoutCreateInfo layout_info = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .pushConstantRangeCount = 1,
      .pPushConstantRanges = &constants};
  CHECK_VK(vkCreatePipelineLayout(device_, &layout_info, nullptr,
                                  &pipeline_layout_));

  const VkShaderModule vertex = create_shader(device_, kVertexShader);
  const VkShaderModule fragment = create_shader(device_, kFragmentShader);
  const VkPipelineShaderStageCreateInfo stages[] = {
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_VERTEX_BIT,
       .module = vertex,
       .pName = "main"},
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
       .module = fragment,
       .pName = "main"}};

  // One segment per instance. The vertex shader makes up the four corners.
  const VkVertexInputBindingDescription binding = {
      .stride = sizeof(Segment), .inputRate = VK_VERTEX_INPUT_RATE_INSTANCE};
  const VkVertexInputAttributeDescription attribute = {
      .format = VK_FORMAT_R32G32B32A32_SFLOAT};
  const VkPipelineVertexInputStateCreateInfo vertex_input = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
      .vertexBindingDescriptionCount = 1,
      .pVertexBindingDescriptions = &binding,
      .vertexAttributeDescriptionCount = 1,
      .pVertexAttributeDescriptions = &attribute};
  const VkPipelineInputAssemblyStateCreateInfo assembly = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP};
  const VkPipelineViewportStateCreateInfo viewport = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1,
      .scissorCount = 1};
  const VkPipelineRasterizationStateCreateInfo rasterization = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .lineWidth = 1.0f};
  const VkPipelineMultisampleStateCreateInfo multisample = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
  const VkPipelineColorBlendAttachmentState blend_attachment = {
      .blendEnable = VK_TRUE,
      .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
      .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
      .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
  const VkPipelineColorBlendStateCreateInfo blend = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      .attachmentCount = 1,
      .pAttachments = &blend_attachment};
  const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                           VK_DYNAMIC_STATE_SCISSOR};
  const VkPipelineDynamicStateCreateInfo dynamic = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
      .dynamicStateCount = std::size(dynamic_states),
      .pDynamicStates = dynamic_states};
  const VkPipelineRenderingCreateInfo rendering = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
      .colorAttachmentCount = 1,
      .pColorAttachmentFormats = &kFormat};
  const VkGraphicsPipelineCreateInfo info = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
      .pNext = &rendering,
      .stageCount = std::size(stages),
      .pStages = stages,
      .pVertexInputState = &vertex_input,
      .pInputAssemblyState = &assembly,
      .pViewportState = &viewport,
      .pRasterizationState = &rasterization,
      .pMultisampleState = &multisample,
      .pColorBlendState = &blend,
      .pDynamicState = &dynamic,
      .layout = pipeline_layout_};
  CHECK_VK(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr,
                                     &pipeline_));
  vkDestroyShaderModule(device_, vertex, nullptr);
  vkDestroyShaderModule(device_, fragment, nullptr);
}

void Renderer::set_window(ANativeWindow* window) {
  destroy_surface();
  if (window == nullptr) return;
  const VkAndroidSurfaceCreateInfoKHR info = {
      .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
      .window = window};
  if (vkCreateAndroidSurfaceKHR(instance_, &info, nullptr, &surface_) !=
      VK_SUCCESS) {
    surface_ = VK_NULL_HANDLE;
    return;
  }
  create_swapchain();
}

// Leaves swapchain_ null if the window can't be drawn to, which happens if it's
// already gone.
void Renderer::create_swapchain() {
  vkDeviceWaitIdle(device_);
  destroy_images();
  const VkSwapchainKHR old = swapchain_;
  swapchain_ = VK_NULL_HANDLE;

  VkSurfaceCapabilitiesKHR surface;
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_,
                                                &surface) == VK_SUCCESS &&
      surface.currentExtent.width > 0 && surface.currentExtent.height > 0) {
    // When the screen is turned on its side, draw sideways instead of making
    // the system rotate every frame.
    extent_ = surface.currentExtent;
    transform_ = surface.currentTransform;
    if ((transform_ & (VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR |
                       VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR)) != 0) {
      std::swap(extent_.width, extent_.height);
    }
    uint32_t image_count = std::max(surface.minImageCount, 3u);
    if (surface.maxImageCount > 0) {
      image_count = std::min(image_count, surface.maxImageCount);
    }
    const bool opaque = (surface.supportedCompositeAlpha &
                         VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0;
    const VkSwapchainCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surface_,
        .minImageCount = image_count,
        .imageFormat = kFormat,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = extent_,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = transform_,
        .compositeAlpha = opaque ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                 : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
        .oldSwapchain = old};
    if (vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_) !=
        VK_SUCCESS) {
      swapchain_ = VK_NULL_HANDLE;
    }
  }
  vkDestroySwapchainKHR(device_, old, nullptr);
  if (swapchain_ == VK_NULL_HANDLE) return;

  uint32_t count = 0;
  CHECK_VK(vkGetSwapchainImagesKHR(device_, swapchain_, &count, nullptr));
  std::vector<VkImage> images(count);
  CHECK_VK(vkGetSwapchainImagesKHR(device_, swapchain_, &count, images.data()));
  for (const VkImage image : images) {
    const VkImageViewCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = kFormat,
        .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                             .levelCount = 1,
                             .layerCount = 1}};
    VkImageView view;
    CHECK_VK(vkCreateImageView(device_, &info, nullptr, &view));
    images_.push_back({image, view, create_semaphore(device_)});
  }
}

void Renderer::destroy_images() {
  for (const Image& image : images_) {
    vkDestroyImageView(device_, image.view, nullptr);
    vkDestroySemaphore(device_, image.rendered, nullptr);
  }
  images_.clear();
}

void Renderer::destroy_surface() {
  vkDeviceWaitIdle(device_);
  destroy_images();
  vkDestroySwapchainKHR(device_, swapchain_, nullptr);
  swapchain_ = VK_NULL_HANDLE;
  vkDestroySurfaceKHR(instance_, surface_, nullptr);
  surface_ = VK_NULL_HANDLE;
}

bool Renderer::begin_frame() {
  CHECK_VK(vkWaitForFences(device_, 1, &frame_done_, VK_TRUE, UINT64_MAX));
  while (swapchain_ != VK_NULL_HANDLE) {
    const VkResult result =
        vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, acquired_,
                              VK_NULL_HANDLE, &image_index_);
    if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) return true;
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
      create_swapchain();
    } else if (result == VK_ERROR_SURFACE_LOST_KHR) {
      destroy_surface();
    } else {
      check(result, "vkAcquireNextImageKHR");
    }
  }
  return false;
}

void Renderer::draw_frame(std::span<const Segment> strokes, float radius,
                          const Color& background, const Color& ink) {
  upload(strokes);
  const Image& image = images_[image_index_];

  CHECK_VK(vkResetCommandPool(device_, command_pool_, 0));
  const VkCommandBufferBeginInfo begin = {
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
  CHECK_VK(vkBeginCommandBuffer(commands_, &begin));

  VkImageMemoryBarrier barrier = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                       VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
      .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = image.image,
      .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                           .levelCount = 1,
                           .layerCount = 1}};
  vkCmdPipelineBarrier(commands_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0,
                       nullptr, 0, nullptr, 1, &barrier);

  const VkRenderingAttachmentInfo attachment = {
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = image.view,
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
      .clearValue = {.color = {.float32 = {background[0], background[1],
                                           background[2], background[3]}}}};
  const VkRenderingInfo rendering = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                                     .renderArea = {.extent = extent_},
                                     .layerCount = 1,
                                     .colorAttachmentCount = 1,
                                     .pColorAttachments = &attachment};
  begin_rendering_(commands_, &rendering);

  if (!strokes.empty()) {
    const auto width = static_cast<float>(extent_.width);
    const auto height = static_cast<float>(extent_.height);
    const float x = 2.0f / width;
    const float y = 2.0f / height;
    FrameConstants constants = {
        .to_clip = {{x, 0.0f}, {0.0f, y}}, .ink = ink, .radius = radius};
    if (transform_ == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR) {
      constants.to_clip[0][0] = 0.0f;
      constants.to_clip[0][1] = y;
      constants.to_clip[1][0] = -x;
      constants.to_clip[1][1] = 0.0f;
    } else if (transform_ == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR) {
      constants.to_clip[0][0] = -x;
      constants.to_clip[1][1] = -y;
    } else if (transform_ == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) {
      constants.to_clip[0][0] = 0.0f;
      constants.to_clip[0][1] = -y;
      constants.to_clip[1][0] = x;
      constants.to_clip[1][1] = 0.0f;
    }

    const VkViewport viewport = {
        .width = width, .height = height, .maxDepth = 1.0f};
    const VkRect2D scissor = {.extent = extent_};
    const VkDeviceSize offset = 0;
    vkCmdBindPipeline(commands_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdSetViewport(commands_, 0, 1, &viewport);
    vkCmdSetScissor(commands_, 0, 1, &scissor);
    vkCmdPushConstants(
        commands_, pipeline_layout_,
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
        sizeof(constants), &constants);
    vkCmdBindVertexBuffers(commands_, 0, 1, &vertices_, &offset);
    vkCmdDraw(commands_, 4, static_cast<uint32_t>(strokes.size()), 0, 0);
  }

  end_rendering_(commands_);
  barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  barrier.dstAccessMask = 0;
  barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  vkCmdPipelineBarrier(commands_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);
  CHECK_VK(vkEndCommandBuffer(commands_));

  const VkPipelineStageFlags wait_stage =
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  const VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                               .waitSemaphoreCount = 1,
                               .pWaitSemaphores = &acquired_,
                               .pWaitDstStageMask = &wait_stage,
                               .commandBufferCount = 1,
                               .pCommandBuffers = &commands_,
                               .signalSemaphoreCount = 1,
                               .pSignalSemaphores = &image.rendered};
  CHECK_VK(vkResetFences(device_, 1, &frame_done_));
  CHECK_VK(vkQueueSubmit(queue_, 1, &submit, frame_done_));

  const VkPresentInfoKHR present = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                                    .waitSemaphoreCount = 1,
                                    .pWaitSemaphores = &image.rendered,
                                    .swapchainCount = 1,
                                    .pSwapchains = &swapchain_,
                                    .pImageIndices = &image_index_};
  const VkResult result = vkQueuePresentKHR(queue_, &present);
  if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR) {
    create_swapchain();
  } else if (result == VK_ERROR_SURFACE_LOST_KHR) {
    destroy_surface();
  } else {
    check(result, "vkQueuePresentKHR");
  }
}

// begin_frame() has waited for the previous frame, so nothing is reading this.
void Renderer::upload(std::span<const Segment> strokes) {
  if (strokes.size() > vertices_capacity_) {
    destroy_vertices();
    vertices_capacity_ = std::max<size_t>(strokes.size() * 2, 1024);
    const VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = vertices_capacity_ * sizeof(Segment),
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    CHECK_VK(vkCreateBuffer(device_, &info, nullptr, &vertices_));

    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device_, vertices_, &requirements);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical_device_, &memory);
    // Vulkan guarantees that there is a type with both of these.
    constexpr VkMemoryPropertyFlags kNeeded =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t type = 0;
    while ((requirements.memoryTypeBits & (1u << type)) == 0 ||
           (memory.memoryTypes[type].propertyFlags & kNeeded) != kNeeded) {
      ++type;
    }
    const VkMemoryAllocateInfo allocation = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size,
        .memoryTypeIndex = type};
    CHECK_VK(
        vkAllocateMemory(device_, &allocation, nullptr, &vertices_memory_));
    CHECK_VK(vkBindBufferMemory(device_, vertices_, vertices_memory_, 0));
    void* mapped;
    CHECK_VK(
        vkMapMemory(device_, vertices_memory_, 0, VK_WHOLE_SIZE, 0, &mapped));
    mapped_vertices_ = static_cast<Segment*>(mapped);
  }
  std::ranges::copy(strokes, mapped_vertices_);
}

void Renderer::destroy_vertices() {
  vkDestroyBuffer(device_, vertices_, nullptr);
  vkFreeMemory(device_, vertices_memory_, nullptr);
  vertices_ = VK_NULL_HANDLE;
  vertices_memory_ = VK_NULL_HANDLE;
  vertices_capacity_ = 0;
}
