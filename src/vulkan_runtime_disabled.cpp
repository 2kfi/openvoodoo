#include "vulkan_runtime_internal.h"

namespace ov::detail {

namespace {
class DisabledVulkanProvider final : public VulkanProvider {
public:
  VulkanRuntimeStatus load(std::string &, VulkanVersion &, std::string &error) override {
    error = "OpenVoodoo was built with OV_ENABLE_VULKAN=OFF";
    return VulkanRuntimeStatus::Disabled;
  }
  VulkanRuntimeStatus createInstance(const VulkanVersion &, std::string &) override {
    return VulkanRuntimeStatus::Disabled;
  }
  VulkanRuntimeStatus enumerateDevices(std::vector<VulkanDeviceInfo> &, std::string &) override {
    return VulkanRuntimeStatus::Disabled;
  }
  void destroyInstance() noexcept override {}
  void unload() noexcept override {}
};
} // namespace

std::unique_ptr<VulkanProvider> createNativeVulkanProvider() {
  return std::unique_ptr<VulkanProvider>(new DisabledVulkanProvider());
}

} // namespace ov::detail
