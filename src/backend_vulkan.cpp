#include "ov/backend_vulkan.h"

#include "ov/backend_vulkan_abi.h"
#include "ov/surface.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "backend_vulkan_shaders.inc"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ov {
namespace {

constexpr uint64_t kNoTimeout = ~uint64_t(0);
constexpr u32 kNoMemoryType = ~u32(0);
constexpr u32 kVulkanApiVersion1_0 = 1u << 22;

struct LightGPU {
  float position[4];
  float direction[4];
  float diffuse[4];
  float specular[4];
  float params[4];
  float params2[4];
};

// std140 layout expected by the GLSL Globals block: 336 bytes of scalars,
// followed by eight 96-byte Light structs (1104 bytes total).
struct Uniforms {
  float world[16];
  float view[16];
  float projection[16];
  float matAmbient[4];
  float matDiffuse[4];
  float matSpecular[4];
  float matEmissive[4];
  float ambient[4];
  float fogColor[4];
  float fogParams[4];
  float misc[4];
  float cameraPosition[4];
  LightGPU lights[8];
};

static_assert(sizeof(Uniforms) == 1104, "SPIR-V uniform block layout mismatch");
static_assert(sizeof(LightGPU) == 96, "SPIR-V light stride mismatch");

void copyMatrix(float dst[16], const Mat4 &src) { std::memcpy(dst, src.m, sizeof(src.m)); }

void copyColor(float dst[4], const Color &src) {
  dst[0] = static_cast<float>(src.r) / 255.0f;
  dst[1] = static_cast<float>(src.g) / 255.0f;
  dst[2] = static_cast<float>(src.b) / 255.0f;
  dst[3] = static_cast<float>(src.a) / 255.0f;
}

VkClearValue colorClear(const Color &color) {
  VkClearValue value{};
  value.color.float32[0] = static_cast<float>(color.r) / 255.0f;
  value.color.float32[1] = static_cast<float>(color.g) / 255.0f;
  value.color.float32[2] = static_cast<float>(color.b) / 255.0f;
  value.color.float32[3] = static_cast<float>(color.a) / 255.0f;
  return value;
}

struct DeviceFunctions {
  PFN_vkDestroyDevice destroyDevice = nullptr;
  PFN_vkCreateBuffer createBuffer = nullptr;
  PFN_vkDestroyBuffer destroyBuffer = nullptr;
  PFN_vkGetBufferMemoryRequirements getBufferMemoryRequirements = nullptr;
  PFN_vkBindBufferMemory bindBufferMemory = nullptr;
  PFN_vkCreateImage createImage = nullptr;
  PFN_vkDestroyImage destroyImage = nullptr;
  PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
  PFN_vkBindImageMemory bindImageMemory = nullptr;
  PFN_vkCreateImageView createImageView = nullptr;
  PFN_vkDestroyImageView destroyImageView = nullptr;
  PFN_vkAllocateMemory allocateMemory = nullptr;
  PFN_vkFreeMemory freeMemory = nullptr;
  PFN_vkMapMemory mapMemory = nullptr;
  PFN_vkUnmapMemory unmapMemory = nullptr;
  PFN_vkFlushMappedMemoryRanges flushMappedMemoryRanges = nullptr;
  PFN_vkCreateFence createFence = nullptr;
  PFN_vkDestroyFence destroyFence = nullptr;
  PFN_vkResetFences resetFences = nullptr;
  PFN_vkWaitForFences waitForFences = nullptr;
  PFN_vkCreateCommandPool createCommandPool = nullptr;
  PFN_vkDestroyCommandPool destroyCommandPool = nullptr;
  PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
  PFN_vkFreeCommandBuffers freeCommandBuffers = nullptr;
  PFN_vkBeginCommandBuffer beginCommandBuffer = nullptr;
  PFN_vkEndCommandBuffer endCommandBuffer = nullptr;
  PFN_vkQueueSubmit queueSubmit = nullptr;
  PFN_vkQueueWaitIdle queueWaitIdle = nullptr;
  PFN_vkDeviceWaitIdle deviceWaitIdle = nullptr;
  PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
  PFN_vkCreateDescriptorSetLayout createDescriptorSetLayout = nullptr;
  PFN_vkDestroyDescriptorSetLayout destroyDescriptorSetLayout = nullptr;
  PFN_vkCreateDescriptorPool createDescriptorPool = nullptr;
  PFN_vkDestroyDescriptorPool destroyDescriptorPool = nullptr;
  PFN_vkAllocateDescriptorSets allocateDescriptorSets = nullptr;
  PFN_vkUpdateDescriptorSets updateDescriptorSets = nullptr;
  PFN_vkCreatePipelineLayout createPipelineLayout = nullptr;
  PFN_vkDestroyPipelineLayout destroyPipelineLayout = nullptr;
  PFN_vkCreateShaderModule createShaderModule = nullptr;
  PFN_vkDestroyShaderModule destroyShaderModule = nullptr;
  PFN_vkCreateGraphicsPipelines createGraphicsPipelines = nullptr;
  PFN_vkDestroyPipeline destroyPipeline = nullptr;
  PFN_vkCreateSampler createSampler = nullptr;
  PFN_vkDestroySampler destroySampler = nullptr;
  PFN_vkCreateRenderPass createRenderPass = nullptr;
  PFN_vkDestroyRenderPass destroyRenderPass = nullptr;
  PFN_vkCreateFramebuffer createFramebuffer = nullptr;
  PFN_vkDestroyFramebuffer destroyFramebuffer = nullptr;
  PFN_vkCmdBeginRenderPass cmdBeginRenderPass = nullptr;
  PFN_vkCmdEndRenderPass cmdEndRenderPass = nullptr;
  PFN_vkCmdSetViewport cmdSetViewport = nullptr;
  PFN_vkCmdSetScissor cmdSetScissor = nullptr;
  PFN_vkCmdBindPipeline cmdBindPipeline = nullptr;
  PFN_vkCmdBindDescriptorSets cmdBindDescriptorSets = nullptr;
  PFN_vkCmdBindVertexBuffers cmdBindVertexBuffers = nullptr;
  PFN_vkCmdBindIndexBuffer cmdBindIndexBuffer = nullptr;
  PFN_vkCmdDraw cmdDraw = nullptr;
  PFN_vkCmdDrawIndexed cmdDrawIndexed = nullptr;
  PFN_vkCmdClearAttachments cmdClearAttachments = nullptr;
  PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
  PFN_vkCmdCopyBuffer cmdCopyBuffer = nullptr;
  PFN_vkCmdCopyBufferToImage cmdCopyBufferToImage = nullptr;
  PFN_vkCmdCopyImage cmdCopyImage = nullptr;
  PFN_vkCmdCopyImageToBuffer cmdCopyImageToBuffer = nullptr;

  bool load(PFN_vkGetDeviceProcAddr getProcAddr, VkDevice device, std::string *missing) {
#define OV_VK_LOAD(member, entry)                                                  \
  member = reinterpret_cast<PFN_vk##entry>(getProcAddr(device, "vk" #entry));      \
  if (!member) {                                                                   \
    *missing = #entry;                                                             \
    return false;                                                                  \
  }
    OV_VK_LOAD(destroyDevice, DestroyDevice)
    OV_VK_LOAD(createBuffer, CreateBuffer)
    OV_VK_LOAD(destroyBuffer, DestroyBuffer)
    OV_VK_LOAD(getBufferMemoryRequirements, GetBufferMemoryRequirements)
    OV_VK_LOAD(bindBufferMemory, BindBufferMemory)
    OV_VK_LOAD(createImage, CreateImage)
    OV_VK_LOAD(destroyImage, DestroyImage)
    OV_VK_LOAD(getImageMemoryRequirements, GetImageMemoryRequirements)
    OV_VK_LOAD(bindImageMemory, BindImageMemory)
    OV_VK_LOAD(createImageView, CreateImageView)
    OV_VK_LOAD(destroyImageView, DestroyImageView)
    OV_VK_LOAD(allocateMemory, AllocateMemory)
    OV_VK_LOAD(freeMemory, FreeMemory)
    OV_VK_LOAD(mapMemory, MapMemory)
    OV_VK_LOAD(unmapMemory, UnmapMemory)
    OV_VK_LOAD(flushMappedMemoryRanges, FlushMappedMemoryRanges)
    OV_VK_LOAD(createFence, CreateFence)
    OV_VK_LOAD(destroyFence, DestroyFence)
    OV_VK_LOAD(resetFences, ResetFences)
    OV_VK_LOAD(waitForFences, WaitForFences)
    OV_VK_LOAD(createCommandPool, CreateCommandPool)
    OV_VK_LOAD(destroyCommandPool, DestroyCommandPool)
    OV_VK_LOAD(allocateCommandBuffers, AllocateCommandBuffers)
    OV_VK_LOAD(freeCommandBuffers, FreeCommandBuffers)
    OV_VK_LOAD(beginCommandBuffer, BeginCommandBuffer)
    OV_VK_LOAD(endCommandBuffer, EndCommandBuffer)
    OV_VK_LOAD(queueSubmit, QueueSubmit)
    OV_VK_LOAD(queueWaitIdle, QueueWaitIdle)
    OV_VK_LOAD(deviceWaitIdle, DeviceWaitIdle)
    OV_VK_LOAD(getDeviceQueue, GetDeviceQueue)
    OV_VK_LOAD(createDescriptorSetLayout, CreateDescriptorSetLayout)
    OV_VK_LOAD(destroyDescriptorSetLayout, DestroyDescriptorSetLayout)
    OV_VK_LOAD(createDescriptorPool, CreateDescriptorPool)
    OV_VK_LOAD(destroyDescriptorPool, DestroyDescriptorPool)
    OV_VK_LOAD(allocateDescriptorSets, AllocateDescriptorSets)
    OV_VK_LOAD(updateDescriptorSets, UpdateDescriptorSets)
    OV_VK_LOAD(createPipelineLayout, CreatePipelineLayout)
    OV_VK_LOAD(destroyPipelineLayout, DestroyPipelineLayout)
    OV_VK_LOAD(createShaderModule, CreateShaderModule)
    OV_VK_LOAD(destroyShaderModule, DestroyShaderModule)
    OV_VK_LOAD(createGraphicsPipelines, CreateGraphicsPipelines)
    OV_VK_LOAD(destroyPipeline, DestroyPipeline)
    OV_VK_LOAD(createSampler, CreateSampler)
    OV_VK_LOAD(destroySampler, DestroySampler)
    OV_VK_LOAD(createRenderPass, CreateRenderPass)
    OV_VK_LOAD(destroyRenderPass, DestroyRenderPass)
    OV_VK_LOAD(createFramebuffer, CreateFramebuffer)
    OV_VK_LOAD(destroyFramebuffer, DestroyFramebuffer)
    OV_VK_LOAD(cmdBeginRenderPass, CmdBeginRenderPass)
    OV_VK_LOAD(cmdEndRenderPass, CmdEndRenderPass)
    OV_VK_LOAD(cmdSetViewport, CmdSetViewport)
    OV_VK_LOAD(cmdSetScissor, CmdSetScissor)
    OV_VK_LOAD(cmdBindPipeline, CmdBindPipeline)
    OV_VK_LOAD(cmdBindDescriptorSets, CmdBindDescriptorSets)
    OV_VK_LOAD(cmdBindVertexBuffers, CmdBindVertexBuffers)
    OV_VK_LOAD(cmdBindIndexBuffer, CmdBindIndexBuffer)
    OV_VK_LOAD(cmdDraw, CmdDraw)
    OV_VK_LOAD(cmdDrawIndexed, CmdDrawIndexed)
    OV_VK_LOAD(cmdClearAttachments, CmdClearAttachments)
    OV_VK_LOAD(cmdPipelineBarrier, CmdPipelineBarrier)
    OV_VK_LOAD(cmdCopyBuffer, CmdCopyBuffer)
    OV_VK_LOAD(cmdCopyBufferToImage, CmdCopyBufferToImage)
    OV_VK_LOAD(cmdCopyImage, CmdCopyImage)
    OV_VK_LOAD(cmdCopyImageToBuffer, CmdCopyImageToBuffer)
#undef OV_VK_LOAD
    return true;
  }
};

struct HostBuffer {
  VkBuffer buffer = 0;
  VkDeviceMemory memory = 0;
  VkDeviceSize capacity = 0;
};

struct Resource {
  enum class Type { Buffer, Texture } type = Type::Buffer;
  VkBuffer buffer = 0;
  VkDeviceMemory memory = 0;
  VkImage image = 0;
  VkImageView view = 0;
  VkDeviceSize size = 0;
  int width = 0;
  int height = 0;
  PixelFormat format = PixelFormat::ARGB8888;
};

struct PipelineKey {
  VkPrimitiveTopology topology;
  VkCullModeFlags cull;
  VkFrontFace frontFace;
  BlendMode blend;
  bool depthTest;
  bool depthWrite;

  bool operator<(const PipelineKey &other) const {
    return std::tie(topology, cull, frontFace, blend, depthTest, depthWrite) <
           std::tie(other.topology, other.cull, other.frontFace, other.blend,
                    other.depthTest, other.depthWrite);
  }
};

} // namespace

// Pimpl keeps the Vulkan ABI declarations out of the shared backend contract.
struct VulkanBackend::Impl {
  std::string reason = "Vulkan backend is not initialized";
  bool initialized = false;
  bool probeAvailable = false;
  BackendState state;

#if defined(_WIN32)
  HMODULE module = nullptr;
#else
  void *module = nullptr;
#endif
  PFN_vkGetInstanceProcAddr getProcAddr = nullptr;
  PFN_vkCreateInstance createInstance = nullptr;
  PFN_vkDestroyInstance destroyInstance = nullptr;
  PFN_vkCreateDevice createDevice = nullptr;
  PFN_vkEnumeratePhysicalDevices enumeratePhysicalDevices = nullptr;
  PFN_vkGetPhysicalDeviceQueueFamilyProperties getQueueFamilyProperties = nullptr;
  PFN_vkGetPhysicalDeviceMemoryProperties getMemoryProperties = nullptr;
  PFN_vkGetDeviceProcAddr getDeviceProcAddr = nullptr;
  DeviceFunctions fn;

  VkInstance instance = nullptr;
  VkPhysicalDevice physicalDevice = nullptr;
  VkDevice device = nullptr;
  VkQueue queue = nullptr;
  VkPhysicalDeviceMemoryProperties memoryProperties{};
  u32 queueFamilyIndex = 0;

  VkCommandPool commandPool = 0;
  VkFence uploadFence = 0;
  VkFence presentFence = 0;
  HostBuffer vertexStage;
  HostBuffer indexStage;
  HostBuffer transferStage;
  HostBuffer readback;
  HostBuffer uniform;
  bool uniformCoherent = false;

  VkImage colorImage = 0;
  VkDeviceMemory colorMemory = 0;
  VkImageView colorView = 0;
  VkImage depthImage = 0;
  VkDeviceMemory depthMemory = 0;
  VkImageView depthView = 0;
  VkImage presentImage = 0;
  VkDeviceMemory presentMemory = 0;
  VkImageView presentView = 0;
  int width = 0;
  int height = 0;
  bool presentLayoutKnown = false;

  VkImage whiteImage = 0;
  VkDeviceMemory whiteMemory = 0;
  VkImageView whiteView = 0;
  VkSampler samplers[4] = {0, 0, 0, 0};

  VkShaderModule vertexShader = 0;
  VkShaderModule fragmentShader = 0;
  VkDescriptorSetLayout descriptorLayout = 0;
  VkDescriptorPool descriptorPool = 0;
  VkDescriptorSet descriptorSet = 0;
  VkPipelineLayout pipelineLayout = 0;
  VkRenderPass renderPass = 0;
  VkFramebuffer framebuffer = 0;
  std::map<PipelineKey, VkPipeline> pipelines;

  u64 nextHandle = 1;
  std::unordered_map<u64, Resource> resources;

  VkCommandBuffer frameCommand = nullptr;
  bool frameRecording = false;
  bool renderPassActive = false;
  std::vector<u8> pixelScratch;

  void fail(const std::string &message) { reason = message; }

  Status failWith(const std::string &message, Status status = Status::RuntimeError) {
    reason = message;
    return status;
  }

  Status check(VkResult result, const char *operation) {
    if (result == VK_SUCCESS)
      return Status::Ok;
    return failWith(std::string(operation) + " failed: VkResult " + std::to_string(result));
  }

  bool loadLoader() {
    if (module && getProcAddr)
      return true;
#if defined(_WIN32)
    module = LoadLibraryA("vulkan-1.dll");
    if (!module) {
      fail("Vulkan loader not found: LoadLibraryA(\"vulkan-1.dll\") failed");
      return false;
    }
    getProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        GetProcAddress(module, "vkGetInstanceProcAddr"));
#else
    module = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!module) {
      const char *error = dlerror();
      fail(std::string("Vulkan loader not found: dlopen(\"libvulkan.so.1\") failed") +
           (error ? std::string(": ") + error : std::string()));
      return false;
    }
    getProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(module, "vkGetInstanceProcAddr"));
#endif
    if (!getProcAddr) {
      fail("Vulkan loader is missing vkGetInstanceProcAddr");
      return false;
    }
    return true;
  }

  template <typename Fn> Fn resolve(const char *name) {
    return reinterpret_cast<Fn>(getProcAddr(instance, name));
  }

  bool loadGlobalFunctions() {
    createInstance = resolve<PFN_vkCreateInstance>("vkCreateInstance");
    if (!createInstance) {
      fail("Vulkan loader is missing vkCreateInstance");
      return false;
    }
    return true;
  }

  bool loadInstanceFunctions() {
    destroyInstance = resolve<PFN_vkDestroyInstance>("vkDestroyInstance");
    createDevice = resolve<PFN_vkCreateDevice>("vkCreateDevice");
    enumeratePhysicalDevices = resolve<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
    getQueueFamilyProperties =
        resolve<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
    getMemoryProperties =
        resolve<PFN_vkGetPhysicalDeviceMemoryProperties>("vkGetPhysicalDeviceMemoryProperties");
    getDeviceProcAddr = resolve<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr");
    if (!destroyInstance || !createDevice || !enumeratePhysicalDevices ||
        !getQueueFamilyProperties || !getMemoryProperties || !getDeviceProcAddr) {
      fail("Vulkan loader is missing a required core instance entry point");
      return false;
    }
    return true;
  }

  // createBestBackend has no dimensions to initialize with, so probe the
  // loader and a temporary instance without allocating render targets.
  void probe() {
    if (!loadLoader() || !loadGlobalFunctions())
      return;
    VkResult result = createInstanceObject();
    if (result != VK_SUCCESS) {
      fail(std::string("No Vulkan instance is available (vkCreateInstance failed: VkResult ") +
           std::to_string(result) + ")");
      return;
    }
    if (!loadInstanceFunctions()) {
      if (destroyInstance)
        destroyInstance(instance, nullptr);
      instance = nullptr;
      return;
    }
    if (selectPhysicalDevice()) {
      probeAvailable = true;
      reason = "Vulkan device detected; initialize() required before drawing";
    }
    destroyInstance(instance, nullptr);
    instance = nullptr;
    physicalDevice = nullptr;
  }

  VkResult createInstanceObject() {
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "openvoodoo";
    app.applicationVersion = 0x00010000;
    app.pEngineName = "openvoodoo-vulkan";
    app.engineVersion = 0x00010000;
    app.apiVersion = kVulkanApiVersion1_0;

    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    return createInstance(&info, nullptr, &instance);
  }

  bool selectPhysicalDevice() {
    u32 count = 0;
    VkResult result = enumeratePhysicalDevices(instance, &count, nullptr);
    if (result != VK_SUCCESS) {
      fail(std::string("vkEnumeratePhysicalDevices failed: VkResult ") + std::to_string(result));
      return false;
    }
    if (count == 0) {
      fail("No Vulkan physical device is available (vkEnumeratePhysicalDevices returned 0)");
      return false;
    }

    std::vector<VkPhysicalDevice> devices(count);
    result = enumeratePhysicalDevices(instance, &count, devices.data());
    if (result != VK_SUCCESS) {
      fail(std::string("vkEnumeratePhysicalDevices failed: VkResult ") + std::to_string(result));
      return false;
    }

    for (VkPhysicalDevice candidate : devices) {
      u32 families = 0;
      getQueueFamilyProperties(candidate, &families, nullptr);
      if (families == 0)
        continue;
      std::vector<VkQueueFamilyProperties> properties(families);
      getQueueFamilyProperties(candidate, &families, properties.data());
      for (u32 i = 0; i < families; ++i) {
        if ((properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && properties[i].queueCount > 0) {
          physicalDevice = candidate;
          queueFamilyIndex = i;
          return true;
        }
      }
    }
    fail("No Vulkan physical device exposes a graphics queue family");
    return false;
  }

  Status createDeviceObject() {
    if (!loadGlobalFunctions())
      return Status::NoDevice;
    VkResult result = createInstanceObject();
    if (result != VK_SUCCESS)
      return failWith(std::string("No Vulkan instance is available (vkCreateInstance failed: VkResult ") +
                          std::to_string(result) + ")",
                      Status::NoDevice);
    if (!loadInstanceFunctions())
      return Status::NoDevice;
    if (!selectPhysicalDevice())
      return Status::NoDevice;

    getMemoryProperties(physicalDevice, &memoryProperties);

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = queueFamilyIndex;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkDeviceCreateInfo deviceInfo{};
    deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    result = createDevice(physicalDevice, &deviceInfo, nullptr, &device);
    if (result != VK_SUCCESS)
      return failWith(std::string("vkCreateDevice failed: VkResult ") + std::to_string(result),
                      Status::NoDevice);

    std::string missing;
    if (!fn.load(getDeviceProcAddr, device, &missing))
      return failWith("Vulkan driver is missing device entry point " + missing, Status::NoDevice);
    fn.getDeviceQueue(device, queueFamilyIndex, 0, &queue);
    return Status::Ok;
  }

  u32 findMemoryType(u32 typeBits, VkMemoryPropertyFlags required) const {
    for (u32 i = 0; i < memoryProperties.memoryTypeCount && i < 32; ++i)
      if ((typeBits & (u32(1) << i)) != 0 &&
          (memoryProperties.memoryTypes[i].propertyFlags & required) == required)
        return i;
    return kNoMemoryType;
  }

  VkResult allocateFor(VkMemoryRequirements requirements, VkMemoryPropertyFlags preferred,
                       VkMemoryPropertyFlags fallback, VkDeviceMemory *memory) {
    u32 type = findMemoryType(requirements.memoryTypeBits, preferred);
    if (type == kNoMemoryType)
      type = findMemoryType(requirements.memoryTypeBits, fallback);
    if (type == kNoMemoryType)
      return VK_ERROR_FEATURE_NOT_PRESENT;
    VkMemoryAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = requirements.size;
    info.memoryTypeIndex = type;
    return fn.allocateMemory(device, &info, nullptr, memory);
  }

  Status makeHostBuffer(HostBuffer &host, VkDeviceSize size, VkBufferUsageFlags usage) {
    if (host.capacity >= size && host.buffer != 0)
      return Status::Ok;
    destroyHostBuffer(host);

    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = fn.createBuffer(device, &info, nullptr, &host.buffer);
    if (result != VK_SUCCESS)
      return failWith(std::string("vkCreateBuffer (host staging) failed: VkResult ") +
                      std::to_string(result));

    VkMemoryRequirements requirements{};
    fn.getBufferMemoryRequirements(device, host.buffer, &requirements);
    result = allocateFor(requirements,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, &host.memory);
    if (result != VK_SUCCESS) {
      fn.destroyBuffer(device, host.buffer, nullptr);
      host.buffer = 0;
      return failWith(std::string("vkAllocateMemory (host staging) failed: VkResult ") +
                      std::to_string(result));
    }
    result = fn.bindBufferMemory(device, host.buffer, host.memory, 0);
    if (result != VK_SUCCESS) {
      fn.freeMemory(device, host.memory, nullptr);
      fn.destroyBuffer(device, host.buffer, nullptr);
      host.buffer = 0;
      host.memory = 0;
      return failWith(std::string("vkBindBufferMemory (host staging) failed: VkResult ") +
                      std::to_string(result));
    }
    host.capacity = size;
    return Status::Ok;
  }

  void destroyHostBuffer(HostBuffer &host) {
    if (device) {
      if (host.buffer)
        fn.destroyBuffer(device, host.buffer, nullptr);
      if (host.memory)
        fn.freeMemory(device, host.memory, nullptr);
    }
    host.buffer = 0;
    host.memory = 0;
    host.capacity = 0;
  }

  Status writeHostBuffer(HostBuffer &host, const void *data, size_t bytes) {
    if (bytes == 0)
      return Status::Ok;
    void *mapped = nullptr;
    VkResult result = fn.mapMemory(device, host.memory, 0, VK_WHOLE_SIZE, 0, &mapped);
    if (result != VK_SUCCESS)
      return check(result, "vkMapMemory");
    std::memcpy(mapped, data, bytes);
    VkMappedMemoryRange range{};
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = host.memory;
    // Non-coherent flushes must cover whole atom multiples; the whole allocation is safe.
    range.size = VK_WHOLE_SIZE;
    result = fn.flushMappedMemoryRanges(device, 1, &range);
    fn.unmapMemory(device, host.memory);
    return check(result, "vkFlushMappedMemoryRanges");
  }

  VkCommandBuffer beginOneShot() {
    VkCommandBufferAllocateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    info.commandPool = commandPool;
    info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    info.commandBufferCount = 1;
    VkCommandBuffer command = nullptr;
    if (fn.allocateCommandBuffers(device, &info, &command) != VK_SUCCESS)
      return nullptr;
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (fn.beginCommandBuffer(command, &begin) != VK_SUCCESS) {
      fn.freeCommandBuffers(device, commandPool, 1, &command);
      return nullptr;
    }
    return command;
  }

  Status submitOneShot(VkCommandBuffer command, VkFence fence) {
    VkResult result = fn.endCommandBuffer(command);
    if (result != VK_SUCCESS) {
      fn.freeCommandBuffers(device, commandPool, 1, &command);
      return check(result, "vkEndCommandBuffer");
    }
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command;
    result = fn.queueSubmit(queue, 1, &submit, fence);
    if (result == VK_SUCCESS)
      result = fn.waitForFences(device, 1, &fence, VK_TRUE, kNoTimeout);
    if (result == VK_SUCCESS)
      result = fn.resetFences(device, 1, &fence);
    fn.freeCommandBuffers(device, commandPool, 1, &command);
    return check(result, "vkQueueSubmit / vkWaitForFences");
  }

  Status uploadBuffer(VkBuffer destination, const void *data, size_t bytes) {
    Status status = makeHostBuffer(transferStage, static_cast<VkDeviceSize>(bytes), 0);
    if (status != Status::Ok)
      return status;
    status = writeHostBuffer(transferStage, data, bytes);
    if (status != Status::Ok)
      return status;
    VkCommandBuffer command = beginOneShot();
    if (!command)
      return failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed during buffer upload");
    VkBufferCopy region{};
    region.size = bytes;
    fn.cmdCopyBuffer(command, transferStage.buffer, destination, 1, &region);
    return submitOneShot(command, uploadFence);
  }

  Status makeDeviceBuffer(VkBuffer *buffer, VkDeviceMemory *memory, VkDeviceSize size,
                          VkBufferUsageFlags usage) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = fn.createBuffer(device, &info, nullptr, buffer);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateBuffer");
    VkMemoryRequirements requirements{};
    fn.getBufferMemoryRequirements(device, *buffer, &requirements);
    result = allocateFor(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, memory);
    if (result != VK_SUCCESS) {
      fn.destroyBuffer(device, *buffer, nullptr);
      *buffer = 0;
      return check(result, "vkAllocateMemory");
    }
    result = fn.bindBufferMemory(device, *buffer, *memory, 0);
    if (result != VK_SUCCESS) {
      fn.freeMemory(device, *memory, nullptr);
      fn.destroyBuffer(device, *buffer, nullptr);
      *buffer = 0;
      *memory = 0;
      return check(result, "vkBindBufferMemory");
    }
    return Status::Ok;
  }

  Status makeDeviceImage(VkImage *image, VkDeviceMemory *memory, int imageWidth, int imageHeight,
                         VkFormat format, VkImageUsageFlags usage, VkImageLayout initialLayout) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {static_cast<u32>(imageWidth), static_cast<u32>(imageHeight), 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = initialLayout;
    VkResult result = fn.createImage(device, &info, nullptr, image);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateImage");
    VkMemoryRequirements requirements{};
    fn.getImageMemoryRequirements(device, *image, &requirements);
    result = allocateFor(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, memory);
    if (result != VK_SUCCESS) {
      fn.destroyImage(device, *image, nullptr);
      *image = 0;
      return check(result, "vkAllocateMemory (image)");
    }
    result = fn.bindImageMemory(device, *image, *memory, 0);
    if (result != VK_SUCCESS) {
      fn.freeMemory(device, *memory, nullptr);
      fn.destroyImage(device, *image, nullptr);
      *image = 0;
      *memory = 0;
      return check(result, "vkBindImageMemory");
    }
    return Status::Ok;
  }

  VkImageView makeImageView(VkImage image, VkFormat format, VkImageAspectFlags aspect) {
    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
    info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
    info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
    info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
    info.subresourceRange = {aspect, 0, 1, 0, 1};
    VkImageView view = 0;
    if (fn.createImageView(device, &info, nullptr, &view) != VK_SUCCESS)
      return 0;
    return view;
  }

  std::vector<u8> convertTexture(int imageWidth, int imageHeight, PixelFormat format,
                                 const void *data) {
    const size_t bytesPerSourcePixel = bytesPerPixel(format);
    pixelScratch.assign(static_cast<size_t>(imageWidth) * static_cast<size_t>(imageHeight) * 4, 0);
    if (!data || bytesPerSourcePixel == 0)
      return pixelScratch;
    const u8 *source = static_cast<const u8 *>(data);
    for (int y = 0; y < imageHeight; ++y) {
      for (int x = 0; x < imageWidth; ++x) {
        const size_t offset = static_cast<size_t>(y) * static_cast<size_t>(imageWidth) +
                              static_cast<size_t>(x);
        u32 raw = 0;
        std::memcpy(&raw, source + offset * bytesPerSourcePixel, bytesPerSourcePixel);
        Color color = unmapColor(format, raw, nullptr);
        pixelScratch[offset * 4 + 0] = color.r;
        pixelScratch[offset * 4 + 1] = color.g;
        pixelScratch[offset * 4 + 2] = color.b;
        pixelScratch[offset * 4 + 3] = color.a;
      }
    }
    return pixelScratch;
  }

  Status uploadTextureImage(VkImage image, int imageWidth, int imageHeight, const void *rgba) {
    const size_t bytes = static_cast<size_t>(imageWidth) * static_cast<size_t>(imageHeight) * 4;
    Status status = makeHostBuffer(transferStage, static_cast<VkDeviceSize>(bytes), 0);
    if (status != Status::Ok)
      return status;
    status = writeHostBuffer(transferStage, rgba, bytes);
    if (status != Status::Ok)
      return status;

    VkCommandBuffer command = beginOneShot();
    if (!command)
      return failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed during texture upload");

    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.image = image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                          &toTransfer);

    VkBufferImageCopy copy{};
    copy.bufferRowLength = static_cast<u32>(imageWidth);
    copy.bufferImageHeight = static_cast<u32>(imageHeight);
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {static_cast<u32>(imageWidth), static_cast<u32>(imageHeight), 1};
    fn.cmdCopyBufferToImage(command, transferStage.buffer, image,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    VkImageMemoryBarrier toSampled = toTransfer;
    toSampled.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toSampled.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toSampled.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSampled.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toSampled.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                          &toSampled);
    return submitOneShot(command, uploadFence);
  }

  Status uploadTextureRegion(Resource &resource, int regionWidth, int regionHeight,
                             const void *rgba) {
    const size_t sourceRowBytes = static_cast<size_t>(regionWidth) * 4;
    const size_t targetRowBytes = static_cast<size_t>(resource.width) * 4;
    pixelScratch.assign(targetRowBytes * static_cast<size_t>(regionHeight), 0);
    const u8 *source = static_cast<const u8 *>(rgba);
    for (int y = 0; y < regionHeight; ++y)
      std::memcpy(pixelScratch.data() + static_cast<size_t>(y) * targetRowBytes,
                  source + static_cast<size_t>(y) * sourceRowBytes, sourceRowBytes);

    Status status = makeHostBuffer(
        transferStage, static_cast<VkDeviceSize>(pixelScratch.size()), 0);
    if (status != Status::Ok)
      return status;
    status = writeHostBuffer(transferStage, pixelScratch.data(), pixelScratch.size());
    if (status != Status::Ok)
      return status;

    VkCommandBuffer command = beginOneShot();
    if (!command)
      return failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed during texture update");
    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.image = resource.image;
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                          &toTransfer);

    VkBufferImageCopy copy{};
    copy.bufferRowLength = static_cast<u32>(resource.width);
    copy.bufferImageHeight = static_cast<u32>(regionHeight);
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {static_cast<u32>(regionWidth), static_cast<u32>(regionHeight), 1};
    fn.cmdCopyBufferToImage(command, transferStage.buffer, resource.image,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    VkImageMemoryBarrier toSampled = toTransfer;
    toSampled.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toSampled.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toSampled.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toSampled.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toSampled.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                          &toSampled);
    return submitOneShot(command, uploadFence);
  }

  VkSampler samplerFor(TextureFilter filter, WrapMode wrap) const {
    const int filterIndex = filter == TextureFilter::Bilinear ? 1 : 0;
    const int wrapIndex = wrap == WrapMode::Repeat ? 2 : 0;
    return samplers[filterIndex + wrapIndex];
  }

  Status createSamplers() {
    for (int i = 0; i < 4; ++i) {
      const bool bilinear = (i & 1) != 0;
      const bool repeat = (i & 2) != 0;
      VkSamplerCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
      info.magFilter = bilinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
      info.minFilter = info.magFilter;
      info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
      info.addressModeU = repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      info.addressModeV = info.addressModeU;
      info.addressModeW = info.addressModeU;
      info.maxAnisotropy = 1.0f;
      info.compareOp = VK_COMPARE_OP_ALWAYS;
      info.maxLod = 0.0f;
      info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
      VkResult result = fn.createSampler(device, &info, nullptr, &samplers[i]);
      if (result != VK_SUCCESS)
        return check(result, "vkCreateSampler");
    }
    return Status::Ok;
  }

  Status createWhiteTexture() {
    Status status = makeDeviceImage(&whiteImage, &whiteMemory, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                                    VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                    VK_IMAGE_LAYOUT_UNDEFINED);
    if (status != Status::Ok)
      return status;
    const u8 white[4] = {255, 255, 255, 255};
    status = uploadTextureImage(whiteImage, 1, 1, white);
    if (status != Status::Ok)
      return status;
    whiteView = makeImageView(whiteImage, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT);
    return whiteView ? Status::Ok
                     : failWith("vkCreateImageView failed for the fallback white texture");
  }

  Status createShadersAndDescriptors() {
    VkShaderModuleCreateInfo shaderInfo{};
    shaderInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    shaderInfo.codeSize = kVertexSpirvWords * sizeof(uint32_t);
    shaderInfo.pCode = kVertexSpirv;
    VkResult result = fn.createShaderModule(device, &shaderInfo, nullptr, &vertexShader);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateShaderModule (vertex)");
    shaderInfo.codeSize = kFragmentSpirvWords * sizeof(uint32_t);
    shaderInfo.pCode = kFragmentSpirv;
    result = fn.createShaderModule(device, &shaderInfo, nullptr, &fragmentShader);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateShaderModule (fragment)");

    VkDescriptorSetLayoutBinding bindings[2] = {};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 2;
    layoutInfo.pBindings = bindings;
    result = fn.createDescriptorSetLayout(device, &layoutInfo, nullptr, &descriptorLayout);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateDescriptorSetLayout");

    VkDescriptorPoolSize sizes[2] = {};
    sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    sizes[0].descriptorCount = 1;
    sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    sizes[1].descriptorCount = 1;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = sizes;
    result = fn.createDescriptorPool(device, &poolInfo, nullptr, &descriptorPool);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateDescriptorPool");

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = descriptorPool;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &descriptorLayout;
    result = fn.allocateDescriptorSets(device, &allocateInfo, &descriptorSet);
    if (result != VK_SUCCESS)
      return check(result, "vkAllocateDescriptorSets");

    VkPipelineLayoutCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineInfo.setLayoutCount = 1;
    pipelineInfo.pSetLayouts = &descriptorLayout;
    result = fn.createPipelineLayout(device, &pipelineInfo, nullptr, &pipelineLayout);
    return result == VK_SUCCESS ? Status::Ok : check(result, "vkCreatePipelineLayout");
  }

  Status createTargets() {
    Status status = makeDeviceImage(&colorImage, &colorMemory, width, height,
                                    VK_FORMAT_B8G8R8A8_UNORM,
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                    VK_IMAGE_LAYOUT_UNDEFINED);
    if (status != Status::Ok)
      return status;
    status = makeDeviceImage(&depthImage, &depthMemory, width, height, VK_FORMAT_D16_UNORM,
                             VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                             VK_IMAGE_LAYOUT_UNDEFINED);
    if (status != Status::Ok)
      return status;
    status = makeDeviceImage(&presentImage, &presentMemory, width, height,
                             VK_FORMAT_B8G8R8A8_UNORM,
                             VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                 VK_IMAGE_USAGE_SAMPLED_BIT,
                             VK_IMAGE_LAYOUT_UNDEFINED);
    if (status != Status::Ok)
      return status;

    colorView = makeImageView(colorImage, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT);
    depthView = makeImageView(depthImage, VK_FORMAT_D16_UNORM, VK_IMAGE_ASPECT_DEPTH_BIT);
    presentView = makeImageView(presentImage, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT);
    if (!colorView || !depthView || !presentView)
      return failWith("vkCreateImageView failed for a render/present target");

    VkCommandBuffer command = beginOneShot();
    if (!command)
      return failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed during target setup");
    VkImageMemoryBarrier barriers[2] = {};
    barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barriers[0].srcAccessMask = 0;
    barriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barriers[0].image = colorImage;
    barriers[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barriers[1].srcAccessMask = 0;
    barriers[1].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    barriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    barriers[1].image = depthImage;
    barriers[1].subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 2,
                          barriers);
    Status status2 = submitOneShot(command, uploadFence);
    if (status2 != Status::Ok)
      return status2;

    VkAttachmentDescription attachments[2] = {};
    attachments[0].format = VK_FORMAT_B8G8R8A8_UNORM;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1].format = VK_FORMAT_D16_UNORM;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    VkRenderPassCreateInfo renderInfo{};
    renderInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderInfo.attachmentCount = 2;
    renderInfo.pAttachments = attachments;
    renderInfo.subpassCount = 1;
    renderInfo.pSubpasses = &subpass;
    VkResult result = fn.createRenderPass(device, &renderInfo, nullptr, &renderPass);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateRenderPass");

    VkImageView framebufferViews[2] = {colorView, depthView};
    VkFramebufferCreateInfo frameInfo{};
    frameInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    frameInfo.renderPass = renderPass;
    frameInfo.attachmentCount = 2;
    frameInfo.pAttachments = framebufferViews;
    frameInfo.width = static_cast<u32>(width);
    frameInfo.height = static_cast<u32>(height);
    frameInfo.layers = 1;
    result = fn.createFramebuffer(device, &frameInfo, nullptr, &framebuffer);
    return result == VK_SUCCESS ? Status::Ok : check(result, "vkCreateFramebuffer");
  }

  void destroyPipelines() {
    for (auto &entry : pipelines)
      fn.destroyPipeline(device, entry.second, nullptr);
    pipelines.clear();
  }

  void cleanup() {
    if (device) {
      if (fn.deviceWaitIdle)
        fn.deviceWaitIdle(device);
      if (frameRecording && frameCommand)
        fn.freeCommandBuffers(device, commandPool, 1, &frameCommand);
      frameCommand = nullptr;
      frameRecording = false;
      renderPassActive = false;

      destroyPipelines();
      destroyHostBuffer(vertexStage);
      destroyHostBuffer(indexStage);
      destroyHostBuffer(transferStage);
      destroyHostBuffer(readback);
      destroyHostBuffer(uniform);
      for (auto &entry : resources) {
        Resource &resource = entry.second;
        if (resource.view)
          fn.destroyImageView(device, resource.view, nullptr);
        if (resource.image)
          fn.destroyImage(device, resource.image, nullptr);
        if (resource.buffer)
          fn.destroyBuffer(device, resource.buffer, nullptr);
        if (resource.memory)
          fn.freeMemory(device, resource.memory, nullptr);
      }
      resources.clear();
      if (whiteView)
        fn.destroyImageView(device, whiteView, nullptr);
      if (whiteImage)
        fn.destroyImage(device, whiteImage, nullptr);
      if (whiteMemory)
        fn.freeMemory(device, whiteMemory, nullptr);
      for (VkSampler sampler : samplers)
        if (sampler)
          fn.destroySampler(device, sampler, nullptr);
      if (framebuffer)
        fn.destroyFramebuffer(device, framebuffer, nullptr);
      if (renderPass)
        fn.destroyRenderPass(device, renderPass, nullptr);
      if (pipelineLayout)
        fn.destroyPipelineLayout(device, pipelineLayout, nullptr);
      if (descriptorPool)
        fn.destroyDescriptorPool(device, descriptorPool, nullptr);
      if (descriptorLayout)
        fn.destroyDescriptorSetLayout(device, descriptorLayout, nullptr);
      if (vertexShader)
        fn.destroyShaderModule(device, vertexShader, nullptr);
      if (fragmentShader)
        fn.destroyShaderModule(device, fragmentShader, nullptr);
      if (colorView)
        fn.destroyImageView(device, colorView, nullptr);
      if (colorImage)
        fn.destroyImage(device, colorImage, nullptr);
      if (colorMemory)
        fn.freeMemory(device, colorMemory, nullptr);
      if (depthView)
        fn.destroyImageView(device, depthView, nullptr);
      if (depthImage)
        fn.destroyImage(device, depthImage, nullptr);
      if (depthMemory)
        fn.freeMemory(device, depthMemory, nullptr);
      if (presentView)
        fn.destroyImageView(device, presentView, nullptr);
      if (presentImage)
        fn.destroyImage(device, presentImage, nullptr);
      if (presentMemory)
        fn.freeMemory(device, presentMemory, nullptr);
      if (uploadFence)
        fn.destroyFence(device, uploadFence, nullptr);
      if (presentFence)
        fn.destroyFence(device, presentFence, nullptr);
      if (commandPool)
        fn.destroyCommandPool(device, commandPool, nullptr);
      if (fn.destroyDevice)
        fn.destroyDevice(device, nullptr);
      device = nullptr;
    }
    if (instance && destroyInstance)
      destroyInstance(instance, nullptr);
    instance = nullptr;
    physicalDevice = nullptr;
    queue = nullptr;
    if (module) {
#if defined(_WIN32)
      FreeLibrary(module);
#else
      dlclose(module);
#endif
      module = nullptr;
    }
    getProcAddr = nullptr;
    createInstance = nullptr;
    destroyInstance = nullptr;
    createDevice = nullptr;
    enumeratePhysicalDevices = nullptr;
    getQueueFamilyProperties = nullptr;
    getMemoryProperties = nullptr;
    getDeviceProcAddr = nullptr;
    fn = DeviceFunctions{};
    initialized = false;
    probeAvailable = false;
  }

  Status initialize(const BackendDesc &desc) {
    if (initialized)
      return Status::Ok;
    if (desc.width <= 0 || desc.height <= 0)
      return failWith("Vulkan backend requires a positive width and height",
                      Status::InvalidArgument);
    if (!loadLoader())
      return Status::NoDevice;

    Status status = createDeviceObject();
    if (status != Status::Ok) {
      cleanup();
      return status;
    }

    width = desc.width;
    height = desc.height;
    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.queueFamilyIndex = queueFamilyIndex;
    VkResult result = fn.createCommandPool(device, &poolInfo, nullptr, &commandPool);
    if (result != VK_SUCCESS) {
      status = check(result, "vkCreateCommandPool");
      cleanup();
      return status;
    }
    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    result = fn.createFence(device, &fenceInfo, nullptr, &uploadFence);
    if (result == VK_SUCCESS)
      result = fn.createFence(device, &fenceInfo, nullptr, &presentFence);
    if (result != VK_SUCCESS) {
      status = check(result, "vkCreateFence");
      cleanup();
      return status;
    }

    status = makeHostBuffer(uniform, sizeof(Uniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    if (status == Status::Ok)
      status = createSamplers();
    if (status == Status::Ok)
      status = createWhiteTexture();
    if (status == Status::Ok)
      status = createShadersAndDescriptors();
    if (status == Status::Ok)
      status = createTargets();
    if (status != Status::Ok) {
      cleanup();
      return status;
    }

    VkDescriptorBufferInfo bufferInfo{uniform.buffer, 0, sizeof(Uniforms)};
    VkDescriptorImageInfo imageInfo{samplers[0], whiteView,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[2] = {};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = descriptorSet;
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[0].pBufferInfo = &bufferInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = descriptorSet;
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = &imageInfo;
    fn.updateDescriptorSets(device, 2, writes, 0, nullptr);

    initialized = true;
    reason = "Vulkan backend initialized (offscreen present: no WSI surface is exposed by ov::Backend)";
    return Status::Ok;
  }

  Status makeTexture(int texWidth, int texHeight, PixelFormat format, const void *data,
                     Resource *resource) {
    if (bytesPerPixel(format) == 0)
      return failWith("Vulkan texture format is not supported by ov::PixelFormat",
                      Status::Unsupported);
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent = {static_cast<u32>(texWidth), static_cast<u32>(texHeight), 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = fn.createImage(device, &imageInfo, nullptr, &resource->image);
    if (result != VK_SUCCESS)
      return check(result, "vkCreateImage (texture)");
    VkMemoryRequirements requirements{};
    fn.getImageMemoryRequirements(device, resource->image, &requirements);
    result = allocateFor(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, &resource->memory);
    if (result != VK_SUCCESS) {
      fn.destroyImage(device, resource->image, nullptr);
      resource->image = 0;
      return check(result, "vkAllocateMemory (texture)");
    }
    result = fn.bindImageMemory(device, resource->image, resource->memory, 0);
    if (result != VK_SUCCESS) {
      fn.freeMemory(device, resource->memory, nullptr);
      fn.destroyImage(device, resource->image, nullptr);
      resource->image = resource->memory = 0;
      return check(result, "vkBindImageMemory (texture)");
    }
    resource->view = makeImageView(resource->image, VK_FORMAT_R8G8B8A8_UNORM,
                                   VK_IMAGE_ASPECT_COLOR_BIT);
    if (!resource->view)
      return failWith("vkCreateImageView failed for a texture");
    Status status = uploadTextureImage(resource->image, texWidth, texHeight,
                                       convertTexture(texWidth, texHeight, format, data).data());
    if (status != Status::Ok)
      return status;
    resource->width = texWidth;
    resource->height = texHeight;
    resource->format = format;
    return Status::Ok;
  }

  void destroyResourceObject(Resource &resource) {
    if (resource.view)
      fn.destroyImageView(device, resource.view, nullptr);
    if (resource.image)
      fn.destroyImage(device, resource.image, nullptr);
    if (resource.buffer)
      fn.destroyBuffer(device, resource.buffer, nullptr);
    if (resource.memory)
      fn.freeMemory(device, resource.memory, nullptr);
    resource = Resource{};
  }

  Status flushActiveFrame() {
    if (!frameRecording || !frameCommand)
      return Status::Ok;
    if (renderPassActive) {
      fn.cmdEndRenderPass(frameCommand);
      renderPassActive = false;
    }
    VkCommandBuffer command = frameCommand;
    frameCommand = nullptr;
    frameRecording = false;
    return submitOneShot(command, presentFence);
  }

  Status ensureRecording() {
    if (frameRecording)
      return Status::Ok;
    frameCommand = beginOneShot();
    if (!frameCommand)
      return failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed for a draw frame");
    frameRecording = true;
    renderPassActive = false;
    return Status::Ok;
  }

  Status ensureRenderPass() {
    if (renderPassActive)
      return Status::Ok;
    VkRenderPassBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin.renderPass = renderPass;
    begin.framebuffer = framebuffer;
    begin.renderArea.extent = {static_cast<u32>(width), static_cast<u32>(height)};
    fn.cmdBeginRenderPass(frameCommand, &begin, VK_SUBPASS_CONTENTS_INLINE);
    renderPassActive = true;
    return Status::Ok;
  }

  void setDynamicState() {
    VkViewport viewport{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                        0.0f, 1.0f};
    VkRect2D scissor{{0, 0}, {static_cast<u32>(width), static_cast<u32>(height)}};
    const Rect &view = state.viewport;
    if (view.right > view.left && view.bottom > view.top) {
      viewport.x = static_cast<float>(view.left);
      viewport.y = static_cast<float>(view.top);
      viewport.width = static_cast<float>(view.right - view.left);
      viewport.height = static_cast<float>(view.bottom - view.top);
    }
    const Rect &clip = state.scissor;
    if (clip.right > clip.left && clip.bottom > clip.top) {
      scissor.offset = {clip.left, clip.top};
      scissor.extent = {static_cast<u32>(clip.right - clip.left),
                        static_cast<u32>(clip.bottom - clip.top)};
    }
    fn.cmdSetViewport(frameCommand, 0, 1, &viewport);
    fn.cmdSetScissor(frameCommand, 0, 1, &scissor);
  }

  VkPipeline getPipeline(VkPrimitiveTopology topology) {
    PipelineKey key{topology, VK_CULL_MODE_NONE, VK_FRONT_FACE_COUNTER_CLOCKWISE, state.blend,
                    state.depthTest, state.depthWrite};
    if (state.cull == CullMode::Clockwise) {
      key.cull = VK_CULL_MODE_BACK_BIT;
      key.frontFace = VK_FRONT_FACE_CLOCKWISE;
    } else if (state.cull == CullMode::CounterClockwise) {
      key.cull = VK_CULL_MODE_BACK_BIT;
      key.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    }
    auto found = pipelines.find(key);
    if (found != pipelines.end())
      return found->second;

    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{0, static_cast<u32>(sizeof(BackendVertex)),
                                            VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[4] = {};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                     static_cast<u32>(offsetof(BackendVertex, position))};
    attributes[1] = {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                     static_cast<u32>(offsetof(BackendVertex, normal))};
    attributes[2] = {2, 0, VK_FORMAT_R8G8B8A8_UNORM,
                     static_cast<u32>(offsetof(BackendVertex, diffuse))};
    attributes[3] = {3, 0, VK_FORMAT_R32G32_SFLOAT,
                     static_cast<u32>(offsetof(BackendVertex, u))};
    VkPipelineVertexInputStateCreateInfo vertexInfo{};
    vertexInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInfo.vertexBindingDescriptionCount = 1;
    vertexInfo.pVertexBindingDescriptions = &binding;
    vertexInfo.vertexAttributeDescriptionCount = 4;
    vertexInfo.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = topology;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = key.cull;
    raster.frontFace = key.frontFace;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    multisample.minSampleShading = 1.0f;

    VkStencilOpState stencil{VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP,
                             VK_COMPARE_OP_ALWAYS, 0, 0, 0};
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = key.depthTest;
    depth.depthWriteEnable = key.depthWrite;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;
    depth.front = stencil;
    depth.back = stencil;

    VkPipelineColorBlendAttachmentState attachment{};
    attachment.blendEnable = VK_TRUE;
    attachment.colorBlendOp = VK_BLEND_OP_ADD;
    attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    switch (key.blend) {
    case BlendMode::None:
      attachment.blendEnable = VK_FALSE;
      break;
    case BlendMode::Alpha:
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      break;
    case BlendMode::Additive:
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      break;
    case BlendMode::Multiply:
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
      break;
    }
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.logicOp = VK_LOGIC_OP_COPY;
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInfo;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout;
    info.renderPass = renderPass;
    info.subpass = 0;

    VkPipeline pipeline = 0;
    if (fn.createGraphicsPipelines(device, 0, 1, &info, nullptr, &pipeline) != VK_SUCCESS) {
      failWith("vkCreateGraphicsPipelines failed");
      return 0;
    }
    pipelines.emplace(key, pipeline);
    return pipeline;
  }

  Status updateUniforms(const Resource *texture) {
    Uniforms uniforms{};
    copyMatrix(uniforms.world, state.world);
    copyMatrix(uniforms.view, state.view);
    copyMatrix(uniforms.projection, state.projection);
    copyColor(uniforms.matAmbient, state.material.ambient);
    copyColor(uniforms.matDiffuse, state.material.diffuse);
    copyColor(uniforms.matSpecular, state.material.specular);
    copyColor(uniforms.matEmissive, state.material.emissive);
    copyColor(uniforms.ambient, state.ambient);
    copyColor(uniforms.fogColor, state.fogColor);
    uniforms.fogParams[0] = state.fogStart;
    uniforms.fogParams[1] = state.fogEnd;
    uniforms.fogParams[2] = static_cast<float>(state.alphaTest) / 255.0f;
    uniforms.fogParams[3] = state.material.power;
    uniforms.misc[0] = state.fogEnabled ? 1.0f : 0.0f;
    uniforms.misc[2] = texture ? 1.0f : 0.0f;
    // BackendState has no camera position; specular uses the view-space origin.
    uniforms.cameraPosition[3] = 1.0f;

    u32 lightIndex = 0;
    for (u32 i = 0; i < state.lightEnabled.size(); ++i) {
      if (!state.lightEnabled[i])
        continue;
      const Light &light = state.lights[i];
      LightGPU &gpu = uniforms.lights[lightIndex++];
      copyColor(gpu.diffuse, light.diffuse);
      copyColor(gpu.specular, light.specular);
      gpu.position[0] = light.position.x;
      gpu.position[1] = light.position.y;
      gpu.position[2] = light.position.z;
      gpu.position[3] = light.position.w;
      gpu.direction[0] = light.direction.x;
      gpu.direction[1] = light.direction.y;
      gpu.direction[2] = light.direction.z;
      gpu.direction[3] = light.direction.w;
      gpu.params[0] = light.type == LightType::Point ? 1.0f : 0.0f;
      gpu.params[1] = light.range;
      gpu.params[2] = light.attenuation0;
      gpu.params[3] = light.attenuation1;
      gpu.params2[0] = light.attenuation2;
    }
    uniforms.misc[1] = static_cast<float>(lightIndex);
    Status status = writeHostBuffer(uniform, &uniforms, sizeof(uniforms));
    if (status != Status::Ok)
      return status;

    VkDescriptorBufferInfo bufferInfo{uniform.buffer, 0, sizeof(Uniforms)};
    VkDescriptorImageInfo imageInfo{samplerFor(state.filter, state.wrap),
                                    texture ? texture->view : whiteView,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[2] = {};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = descriptorSet;
    writes[0].dstBinding = 0;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    writes[0].pBufferInfo = &bufferInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = descriptorSet;
    writes[1].dstBinding = 1;
    writes[1].descriptorCount = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].pImageInfo = &imageInfo;
    fn.updateDescriptorSets(device, 2, writes, 0, nullptr);
    return Status::Ok;
  }
};

VulkanBackend::VulkanBackend() : impl_(new Impl()) { impl_->probe(); }

VulkanBackend::~VulkanBackend() {
  impl_->cleanup();
  delete impl_;
}

BackendKind VulkanBackend::kind() const { return BackendKind::Vulkan; }

Status VulkanBackend::initialize(const BackendDesc &desc) { return impl_->initialize(desc); }

bool VulkanBackend::available() const { return impl_->initialized || impl_->probeAvailable; }

const char *VulkanBackend::unavailableReason() const { return impl_->reason.c_str(); }

Status VulkanBackend::createTexture(int width, int height, PixelFormat format, const void *data,
                                    u64 *handle) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (!handle || width <= 0 || height <= 0)
    return impl_->failWith("Invalid texture dimensions or handle", Status::InvalidArgument);
  Resource resource;
  resource.type = Resource::Type::Texture;
  Status status = impl_->makeTexture(width, height, format, data, &resource);
  if (status != Status::Ok) {
    impl_->destroyResourceObject(resource);
    return status;
  }
  const u64 id = impl_->nextHandle++;
  impl_->resources.emplace(id, std::move(resource));
  *handle = id;
  return Status::Ok;
}

Status VulkanBackend::updateTexture(u64 handle, int width, int height, const void *data) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  auto found = impl_->resources.find(handle);
  if (found == impl_->resources.end())
    return impl_->failWith("Unknown Vulkan texture handle", Status::InvalidArgument);
  Resource &resource = found->second;
  if (resource.type != Resource::Type::Texture)
    return impl_->failWith("Handle is a Vulkan buffer, not a texture", Status::Unsupported);
  if (!data || width <= 0 || height <= 0 || width > resource.width || height > resource.height)
    return impl_->failWith("Invalid texture update dimensions", Status::InvalidArgument);

  Status status = impl_->flushActiveFrame();
  if (status != Status::Ok)
    return status;
  const std::vector<u8> rgba = impl_->convertTexture(width, height, resource.format, data);
  return impl_->uploadTextureRegion(resource, width, height, rgba.data());
}

Status VulkanBackend::createBuffer(const void *data, size_t bytes, u64 *handle) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (!handle || bytes == 0)
    return impl_->failWith("Invalid buffer size or handle", Status::InvalidArgument);
  Resource resource;
  Status status = impl_->makeDeviceBuffer(
      &resource.buffer, &resource.memory, static_cast<VkDeviceSize>(bytes),
      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
  if (status != Status::Ok)
    return status;
  resource.size = bytes;
  const std::vector<u8> zeroData(data ? 0 : bytes, 0);
  status = impl_->uploadBuffer(resource.buffer, data ? data : zeroData.data(), bytes);
  if (status != Status::Ok) {
    impl_->destroyResourceObject(resource);
    return status;
  }
  const u64 id = impl_->nextHandle++;
  impl_->resources.emplace(id, std::move(resource));
  *handle = id;
  return Status::Ok;
}

Status VulkanBackend::updateBuffer(u64 handle, const void *data, size_t bytes) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  auto found = impl_->resources.find(handle);
  if (found == impl_->resources.end())
    return impl_->failWith("Unknown Vulkan buffer handle", Status::InvalidArgument);
  Resource &resource = found->second;
  if (resource.type != Resource::Type::Buffer)
    return impl_->failWith("Handle is a Vulkan texture, not a buffer", Status::Unsupported);
  if (!data || bytes == 0 || bytes > resource.size)
    return impl_->failWith("Invalid buffer update size", Status::InvalidArgument);
  Status status = impl_->flushActiveFrame();
  if (status != Status::Ok)
    return status;
  return impl_->uploadBuffer(resource.buffer, data, bytes);
}

Status VulkanBackend::destroyResource(u64 handle) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  auto found = impl_->resources.find(handle);
  if (found == impl_->resources.end())
    return impl_->failWith("Unknown Vulkan resource handle", Status::InvalidArgument);
  Status status = impl_->flushActiveFrame();
  if (status != Status::Ok)
    return status;
  impl_->fn.deviceWaitIdle(impl_->device);
  impl_->destroyResourceObject(found->second);
  impl_->resources.erase(found);
  if (impl_->state.texture == handle)
    impl_->state.texture = 0;
  return Status::Ok;
}

Status VulkanBackend::saveState(BackendState *state) const {
  if (!state)
    return impl_->failWith("Cannot save into a null state", Status::InvalidArgument);
  *state = impl_->state;
  return Status::Ok;
}

Status VulkanBackend::restoreState(const BackendState &state) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (state.texture != 0) {
    auto found = impl_->resources.find(state.texture);
    if (found == impl_->resources.end() || found->second.type != Resource::Type::Texture)
      return impl_->failWith("Invalid Vulkan texture handle in state", Status::InvalidArgument);
  }
  impl_->state = state;
  return Status::Ok;
}

Status VulkanBackend::clear(const Color &color, float depth) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  Status status = impl_->ensureRecording();
  if (status != Status::Ok)
    return status;
  status = impl_->ensureRenderPass();
  if (status != Status::Ok)
    return status;

  VkClearAttachment attachments[2] = {};
  attachments[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  attachments[0].colorAttachment = 0;
  attachments[0].clearValue = colorClear(color);
  attachments[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
  attachments[1].colorAttachment = 0;
  attachments[1].clearValue.depthStencil.depth = depth;
  VkClearRect rect{{{0, 0}, {static_cast<u32>(impl_->width), static_cast<u32>(impl_->height)}},
                   0, 1};
  impl_->fn.cmdClearAttachments(impl_->frameCommand, 2, attachments, 1, &rect);
  return Status::Ok;
}

Status VulkanBackend::draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
                           u64 vertexBuffer, const u32 *indices, size_t indexCount) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (count == 0 && indexCount == 0)
    return impl_->failWith("Draw requires vertices or indices", Status::InvalidArgument);
  if (!vertices && vertexBuffer == 0)
    return impl_->failWith("Draw requires a vertex array or a vertex buffer",
                           Status::InvalidArgument);
  if (indices && indexCount == 0)
    return impl_->failWith("Index array requires a nonzero index count", Status::InvalidArgument);
  if (!indices && indexCount != 0)
    return impl_->failWith("Index count requires an index array", Status::InvalidArgument);
  if (indices) {
    for (size_t i = 0; i < indexCount; ++i)
      if (indices[i] >= count)
        return impl_->failWith("Index is outside the vertex range", Status::InvalidArgument);
  }

  bool validPrimitive = true;
  VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  switch (primitive) {
  case BackendPrimitive::PointList:
    topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    break;
  case BackendPrimitive::LineList:
    topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    break;
  case BackendPrimitive::TriangleList:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    break;
  case BackendPrimitive::TriangleStrip:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    break;
  case BackendPrimitive::TriangleFan:
    topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    break;
  default:
    validPrimitive = false;
    break;
  }
  if (!validPrimitive)
    return impl_->failWith("Unsupported Vulkan primitive", Status::Unsupported);

  // Vertex, index and uniform staging cannot be reused until the prior frame's fence completes.
  Status status = impl_->flushActiveFrame();
  if (status != Status::Ok)
    return status;

  VkBuffer vertexHandle = 0;
  if (vertexBuffer != 0) {
    auto found = impl_->resources.find(vertexBuffer);
    if (found == impl_->resources.end())
      return impl_->failWith("Unknown Vulkan vertex buffer handle", Status::InvalidArgument);
    if (found->second.type != Resource::Type::Buffer)
      return impl_->failWith("Vertex handle is a texture, not a buffer", Status::Unsupported);
    vertexHandle = found->second.buffer;
  } else {
    Status status = impl_->makeHostBuffer(impl_->vertexStage,
                                          static_cast<VkDeviceSize>(sizeof(BackendVertex) * count),
                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if (status != Status::Ok)
      return status;
    status = impl_->writeHostBuffer(impl_->vertexStage, vertices, sizeof(BackendVertex) * count);
    if (status != Status::Ok)
      return status;
    vertexHandle = impl_->vertexStage.buffer;
  }

  VkBuffer indexHandle = 0;
  if (indices && indexCount > 0) {
    Status status = impl_->makeHostBuffer(impl_->indexStage,
                                          static_cast<VkDeviceSize>(sizeof(u32) * indexCount),
                                          VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if (status != Status::Ok)
      return status;
    status = impl_->writeHostBuffer(impl_->indexStage, indices, sizeof(u32) * indexCount);
    if (status != Status::Ok)
      return status;
    indexHandle = impl_->indexStage.buffer;
  }

  const Resource *texture = nullptr;
  if (impl_->state.texture != 0) {
    auto found = impl_->resources.find(impl_->state.texture);
    if (found == impl_->resources.end())
      return impl_->failWith("Unknown Vulkan texture handle", Status::InvalidArgument);
    if (found->second.type != Resource::Type::Texture)
      return impl_->failWith("Texture handle is a buffer, not a texture", Status::Unsupported);
    texture = &found->second;
  }

  status = impl_->ensureRecording();
  if (status != Status::Ok)
    return status;
  status = impl_->ensureRenderPass();
  if (status != Status::Ok)
    return status;
  status = impl_->updateUniforms(texture);
  if (status != Status::Ok)
    return status;

  VkPipeline pipeline = impl_->getPipeline(topology);
  if (!pipeline)
    return impl_->failWith("Could not create a Vulkan graphics pipeline");
  impl_->setDynamicState();
  impl_->fn.cmdBindPipeline(impl_->frameCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
  impl_->fn.cmdBindDescriptorSets(impl_->frameCommand, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  impl_->pipelineLayout, 0, 1, &impl_->descriptorSet, 0, nullptr);
  const VkDeviceSize offset = 0;
  impl_->fn.cmdBindVertexBuffers(impl_->frameCommand, 0, 1, &vertexHandle, &offset);
  if (indexHandle) {
    impl_->fn.cmdBindIndexBuffer(impl_->frameCommand, indexHandle, 0, VK_INDEX_TYPE_UINT32);
    impl_->fn.cmdDrawIndexed(impl_->frameCommand, static_cast<u32>(indexCount), 1, 0, 0, 0);
  } else {
    impl_->fn.cmdDraw(impl_->frameCommand, static_cast<u32>(count), 1, 0, 0);
  }
  return Status::Ok;
}

Status VulkanBackend::present() {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (!impl_->frameRecording) {
    Status status = impl_->ensureRecording();
    if (status != Status::Ok)
      return status;
  }
  if (impl_->renderPassActive) {
    impl_->fn.cmdEndRenderPass(impl_->frameCommand);
    impl_->renderPassActive = false;
  }

  const VkImageAspectFlags colorAspect = VK_IMAGE_ASPECT_COLOR_BIT;
  VkImageMemoryBarrier barriers[2] = {};
  barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barriers[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  barriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barriers[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  barriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barriers[0].image = impl_->colorImage;
  barriers[0].subresourceRange = {colorAspect, 0, 1, 0, 1};

  barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barriers[1].srcAccessMask = impl_->presentLayoutKnown ? VK_ACCESS_SHADER_READ_BIT : 0;
  barriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barriers[1].oldLayout =
      impl_->presentLayoutKnown ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
  barriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barriers[1].image = impl_->presentImage;
  barriers[1].subresourceRange = {colorAspect, 0, 1, 0, 1};
  impl_->fn.cmdPipelineBarrier(impl_->frameCommand, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2,
                               barriers);

  VkImageCopy copy{};
  copy.srcSubresource = {colorAspect, 0, 0, 1};
  copy.dstSubresource = {colorAspect, 0, 0, 1};
  copy.extent = {static_cast<u32>(impl_->width), static_cast<u32>(impl_->height), 1};
  impl_->fn.cmdCopyImage(impl_->frameCommand, impl_->colorImage,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, impl_->presentImage,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

  barriers[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barriers[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  barriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barriers[0].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  barriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  barriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  barriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  barriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  impl_->fn.cmdPipelineBarrier(impl_->frameCommand, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 2,
                               barriers);

  Status status = impl_->submitOneShot(impl_->frameCommand, impl_->presentFence);
  impl_->frameCommand = nullptr;
  impl_->frameRecording = false;
  impl_->presentLayoutKnown = true;
  return status;
}

Surface *VulkanBackend::frontSurface() { return nullptr; }

Status VulkanBackend::readPresentImage(void *dst, size_t bytes) {
  if (!impl_->initialized)
    return impl_->failWith("Vulkan backend is not initialized", Status::NoDevice);
  if (!dst)
    return impl_->failWith("Readback destination is null", Status::InvalidArgument);
  if (!impl_->presentLayoutKnown)
    return impl_->failWith("No Vulkan present image has been produced yet", Status::Unsupported);
  const size_t required = static_cast<size_t>(impl_->width) * static_cast<size_t>(impl_->height) * 4;
  if (bytes < required)
    return impl_->failWith("Readback buffer is too small", Status::InvalidArgument);

  Status status = impl_->makeHostBuffer(impl_->readback, static_cast<VkDeviceSize>(required),
                                        VK_BUFFER_USAGE_TRANSFER_DST_BIT);
  if (status != Status::Ok)
    return status;
  VkCommandBuffer command = impl_->beginOneShot();
  if (!command)
    return impl_->failWith("vkAllocateCommandBuffers / vkBeginCommandBuffer failed during readback");

  VkImageMemoryBarrier barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.image = impl_->presentImage;
  barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  impl_->fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                               &barrier);
  VkBufferImageCopy copy{};
  copy.bufferRowLength = static_cast<u32>(impl_->width);
  copy.bufferImageHeight = static_cast<u32>(impl_->height);
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageExtent = {static_cast<u32>(impl_->width), static_cast<u32>(impl_->height), 1};
  impl_->fn.cmdCopyImageToBuffer(command, impl_->presentImage,
                                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, impl_->readback.buffer, 1,
                                 &copy);
  barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  impl_->fn.cmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                               &barrier);
  status = impl_->submitOneShot(command, impl_->uploadFence);
  if (status != Status::Ok)
    return status;

  void *mapped = nullptr;
  VkResult result = impl_->fn.mapMemory(impl_->device, impl_->readback.memory, 0, required, 0,
                                        &mapped);
  if (result != VK_SUCCESS)
    return impl_->check(result, "vkMapMemory (readback)");
  std::memcpy(dst, mapped, required);
  impl_->fn.unmapMemory(impl_->device, impl_->readback.memory);
  for (size_t i = 0; i < required; i += 4)
    std::swap(static_cast<u8 *>(dst)[i], static_cast<u8 *>(dst)[i + 2]);
  return Status::Ok;
}

std::unique_ptr<Backend> createVulkanBackend() {
  return std::unique_ptr<Backend>(new VulkanBackend());
}

} // namespace ov
