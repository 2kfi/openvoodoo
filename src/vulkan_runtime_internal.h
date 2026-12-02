#pragma once

#include "ov/vulkan_runtime.h"

#include <memory>
#include <string>
#include <vector>

namespace ov::detail {

// The small provider interface keeps discovery/selection tests independent of
// Vulkan headers, a driver installation, and physical GPU availability.
class VulkanProvider {
public:
  virtual ~VulkanProvider() = default;

  virtual VulkanRuntimeStatus load(std::string &loaderName, VulkanVersion &loaderApiVersion,
                                   std::string &error) = 0;
  virtual VulkanRuntimeStatus createInstance(const VulkanVersion &requestedApi,
                                             std::string &error) = 0;
  virtual VulkanRuntimeStatus enumerateDevices(std::vector<VulkanDeviceInfo> &devices,
                                               std::string &error) = 0;
  virtual void destroyInstance() noexcept = 0;
  virtual void unload() noexcept = 0;
};

std::unique_ptr<VulkanProvider> createNativeVulkanProvider();

VulkanRuntimeInfo discoverVulkan(VulkanProvider &provider,
                                 const VulkanRuntimeOptions &options);
void cleanupVulkanProvider(VulkanProvider &provider, VulkanRuntimeInfo &info,
                           bool loaderLoadAttempted = false) noexcept;
void selectVulkanDevice(VulkanRuntimeInfo &info, const VulkanRuntimeOptions &options);

} // namespace ov::detail
