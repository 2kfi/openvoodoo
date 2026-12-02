#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ov {

struct VulkanVersion {
  std::uint32_t major = 1;
  std::uint32_t minor = 0;
  std::uint32_t patch = 0;
};

bool vulkanVersionAtLeast(const VulkanVersion &version, const VulkanVersion &minimum) noexcept;
std::string vulkanVersionString(const VulkanVersion &version);

enum class VulkanRuntimeStatus {
  NotInitialized,
  Disabled,
  LoaderMissing,
  LoaderInitializationFailed,
  IncompatibleImplementation,
  InstanceCreationFailed,
  DeviceEnumerationFailed,
  NoPhysicalDevices,
  NoSuitableDevice,
  OutOfMemory,
  Ok
};

const char *vulkanRuntimeStatusName(VulkanRuntimeStatus status) noexcept;

enum class VulkanDeviceType {
  Other,
  IntegratedGpu,
  DiscreteGpu,
  VirtualGpu,
  Cpu,
  Unknown
};

const char *vulkanDeviceTypeName(VulkanDeviceType type) noexcept;

struct VulkanDeviceFeatures {
  bool geometryShader = false;
  bool tessellationShader = false;
  bool samplerAnisotropy = false;
  bool independentBlend = false;
  bool fillModeNonSolid = false;
  bool shaderInt64 = false;
};

struct VulkanDeviceInfo {
  std::string name;
  std::uint32_t vendorId = 0;
  std::uint32_t deviceId = 0;
  VulkanDeviceType type = VulkanDeviceType::Unknown;
  VulkanVersion apiVersion{};
  std::uint32_t driverVersion = 0;
  bool hasGraphicsQueue = false;
  std::uint32_t graphicsQueueFamilyIndex = UINT32_MAX;
  // Extension presence only; this does not prove that a window surface can be presented.
  bool swapchainExtension = false;
  VulkanDeviceFeatures features{};
  std::vector<std::string> extensions;
  bool suitable = false;
  std::string rejectionReason;
};

struct VulkanRuntimeOptions {
  VulkanVersion minimumApiVersion{1, 0, 0};
  bool requireGeometryShader = false;
  bool requireTessellationShader = false;
  bool requireSamplerAnisotropy = false;
  bool requireIndependentBlend = false;
};

struct VulkanRuntimeInfo {
  VulkanRuntimeStatus status = VulkanRuntimeStatus::NotInitialized;
  std::string loaderName;
  VulkanVersion loaderApiVersion{};
  bool loaderLoaded = false;
  bool instanceCreated = false;
  // Discovery is deliberately not a renderer and never creates a VkDevice.
  bool rendererAvailable = false;
  std::vector<VulkanDeviceInfo> devices;
  std::optional<std::size_t> selectedDeviceIndex;
  std::vector<std::string> diagnostics;
  std::string error;
};

class VulkanRuntime final {
public:
  VulkanRuntime();
  ~VulkanRuntime();

  VulkanRuntime(const VulkanRuntime &) = delete;
  VulkanRuntime &operator=(const VulkanRuntime &) = delete;
  VulkanRuntime(VulkanRuntime &&) noexcept;
  VulkanRuntime &operator=(VulkanRuntime &&) noexcept;

  // Loads the system Vulkan loader, creates an instance, and discovers devices.
  // A successful result means discovery succeeded, not that rendering works.
  VulkanRuntimeStatus initialize(const VulkanRuntimeOptions &options = {});
  void shutdown() noexcept;

  bool discoveryAvailable() const noexcept;
  const VulkanRuntimeInfo &info() const noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace ov
