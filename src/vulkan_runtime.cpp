#include "ov/vulkan_runtime.h"

#include "vulkan_runtime_internal.h"

#include <algorithm>
#include <exception>
#include <new>
#include <tuple>
#include <utility>

namespace ov {
namespace {

int deviceTypeRank(VulkanDeviceType type) noexcept {
  switch (type) {
  case VulkanDeviceType::DiscreteGpu: return 0;
  case VulkanDeviceType::IntegratedGpu: return 1;
  case VulkanDeviceType::VirtualGpu: return 2;
  case VulkanDeviceType::Cpu: return 3;
  case VulkanDeviceType::Other: return 4;
  case VulkanDeviceType::Unknown: return 5;
  }
  return 6;
}

bool featureRequirementsMet(const VulkanDeviceInfo &device,
                            const VulkanRuntimeOptions &options,
                            std::string &reason) {
  if (options.requireGeometryShader && !device.features.geometryShader) {
    reason = "required feature geometryShader is not supported";
    return false;
  }
  if (options.requireTessellationShader && !device.features.tessellationShader) {
    reason = "required feature tessellationShader is not supported";
    return false;
  }
  if (options.requireSamplerAnisotropy && !device.features.samplerAnisotropy) {
    reason = "required feature samplerAnisotropy is not supported";
    return false;
  }
  if (options.requireIndependentBlend && !device.features.independentBlend) {
    reason = "required feature independentBlend is not supported";
    return false;
  }
  return true;
}

} // namespace

bool vulkanVersionAtLeast(const VulkanVersion &version,
                          const VulkanVersion &minimum) noexcept {
  return std::tie(version.major, version.minor, version.patch) >=
         std::tie(minimum.major, minimum.minor, minimum.patch);
}

std::string vulkanVersionString(const VulkanVersion &version) {
  return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
         std::to_string(version.patch);
}

const char *vulkanRuntimeStatusName(VulkanRuntimeStatus status) noexcept {
  switch (status) {
  case VulkanRuntimeStatus::NotInitialized: return "NotInitialized";
  case VulkanRuntimeStatus::Disabled: return "Disabled";
  case VulkanRuntimeStatus::LoaderMissing: return "LoaderMissing";
  case VulkanRuntimeStatus::LoaderInitializationFailed: return "LoaderInitializationFailed";
  case VulkanRuntimeStatus::IncompatibleImplementation: return "IncompatibleImplementation";
  case VulkanRuntimeStatus::InstanceCreationFailed: return "InstanceCreationFailed";
  case VulkanRuntimeStatus::DeviceEnumerationFailed: return "DeviceEnumerationFailed";
  case VulkanRuntimeStatus::NoPhysicalDevices: return "NoPhysicalDevices";
  case VulkanRuntimeStatus::NoSuitableDevice: return "NoSuitableDevice";
  case VulkanRuntimeStatus::OutOfMemory: return "OutOfMemory";
  case VulkanRuntimeStatus::Ok: return "Ok";
  }
  return "Unknown";
}

const char *vulkanDeviceTypeName(VulkanDeviceType type) noexcept {
  switch (type) {
  case VulkanDeviceType::Other: return "Other";
  case VulkanDeviceType::IntegratedGpu: return "Integrated GPU";
  case VulkanDeviceType::DiscreteGpu: return "Discrete GPU";
  case VulkanDeviceType::VirtualGpu: return "Virtual GPU";
  case VulkanDeviceType::Cpu: return "CPU";
  case VulkanDeviceType::Unknown: return "Unknown";
  }
  return "Unknown";
}

namespace detail {

void cleanupVulkanProvider(VulkanProvider &provider, VulkanRuntimeInfo &info,
                           bool loaderLoadAttempted) noexcept {
  if (info.instanceCreated) {
    provider.destroyInstance();
    info.instanceCreated = false;
  }
  // A failed load can still own a partially opened module or resolved symbols.
  if (loaderLoadAttempted || info.loaderLoaded)
    provider.unload();
  info.loaderLoaded = false;
}

void selectVulkanDevice(VulkanRuntimeInfo &info, const VulkanRuntimeOptions &options) {
  for (auto &device : info.devices) {
    device.suitable = false;
    device.rejectionReason.clear();

    if (!vulkanVersionAtLeast(device.apiVersion, options.minimumApiVersion)) {
      device.rejectionReason = "Vulkan API " + vulkanVersionString(device.apiVersion) +
                               " is below required " +
                               vulkanVersionString(options.minimumApiVersion);
      continue;
    }
    if (!device.hasGraphicsQueue) {
      device.rejectionReason = "no graphics-capable queue family with a non-zero queue count";
      continue;
    }
    if (!featureRequirementsMet(device, options, device.rejectionReason))
      continue;

    device.suitable = true;
  }

  // Log every detected device before sorting. Device type comes from the
  // Vulkan properties structure, not from the marketing name.
  for (const auto &device : info.devices) {
    std::string line = "Device: " + device.name + ", vendor=0x";
    static constexpr char kHex[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4)
      line.push_back(kHex[(device.vendorId >> shift) & 0xf]);
    line += ", device=0x";
    for (int shift = 28; shift >= 0; shift -= 4)
      line.push_back(kHex[(device.deviceId >> shift) & 0xf]);
    line += ", type=";
    line += vulkanDeviceTypeName(device.type);
    line += ", API=" + vulkanVersionString(device.apiVersion);
    line += ", graphics queue=";
    line += device.hasGraphicsQueue ? "yes" : "no";
    line += ", extensions=" + std::to_string(device.extensions.size());
    info.diagnostics.push_back(std::move(line));
  }

  // Sort independently of driver enumeration order. Device type is only a
  // preference; it is never inferred from the product name or used to claim
  // that an implementation is hardware accelerated.
  for (auto &device : info.devices)
    std::sort(device.extensions.begin(), device.extensions.end());

  std::sort(info.devices.begin(), info.devices.end(),
            [](const VulkanDeviceInfo &left, const VulkanDeviceInfo &right) {
    const auto leftIdentity =
        std::make_tuple(deviceTypeRank(left.type), left.vendorId, left.deviceId, left.name);
    const auto rightIdentity =
        std::make_tuple(deviceTypeRank(right.type), right.vendorId, right.deviceId, right.name);
    if (leftIdentity != rightIdentity)
      return leftIdentity < rightIdentity;

    // Prefer the newer API revision when otherwise-identical adapters are
    // exposed by multiple ICDs. Remaining fields form a deterministic tie-break.
    if (left.apiVersion.major != right.apiVersion.major)
      return left.apiVersion.major > right.apiVersion.major;
    if (left.apiVersion.minor != right.apiVersion.minor)
      return left.apiVersion.minor > right.apiVersion.minor;
    if (left.apiVersion.patch != right.apiVersion.patch)
      return left.apiVersion.patch > right.apiVersion.patch;

    const auto leftCapabilities = std::make_tuple(
        left.suitable, left.hasGraphicsQueue, left.swapchainExtension,
        left.features.geometryShader, left.features.tessellationShader,
        left.features.samplerAnisotropy, left.features.independentBlend,
        left.features.fillModeNonSolid, left.features.shaderInt64,
        left.driverVersion, left.graphicsQueueFamilyIndex);
    const auto rightCapabilities = std::make_tuple(
        right.suitable, right.hasGraphicsQueue, right.swapchainExtension,
        right.features.geometryShader, right.features.tessellationShader,
        right.features.samplerAnisotropy, right.features.independentBlend,
        right.features.fillModeNonSolid, right.features.shaderInt64,
        right.driverVersion, right.graphicsQueueFamilyIndex);
    if (leftCapabilities != rightCapabilities)
      return leftCapabilities > rightCapabilities;
    return left.extensions < right.extensions;
  });

  info.selectedDeviceIndex.reset();
  for (std::size_t i = 0; i < info.devices.size(); ++i) {
    if (info.devices[i].suitable) {
      info.selectedDeviceIndex = i;
      info.diagnostics.push_back("Selected physical device: " + info.devices[i].name +
                                 " (" + vulkanDeviceTypeName(info.devices[i].type) +
                                 "), graphics queue family " +
                                 std::to_string(info.devices[i].graphicsQueueFamilyIndex));
      return;
    }
  }
  info.status = VulkanRuntimeStatus::NoSuitableDevice;
  info.error = "Vulkan devices were detected, but none satisfy the discovery requirements";
  for (const auto &device : info.devices) {
    if (!device.rejectionReason.empty())
      info.diagnostics.push_back("Rejected " + device.name + ": " + device.rejectionReason);
  }
  info.diagnostics.push_back(info.error);
}

VulkanRuntimeInfo discoverVulkan(VulkanProvider &provider,
                                 const VulkanRuntimeOptions &options) {
  VulkanRuntimeInfo info;
  bool loaderLoadAttempted = false;
  try {
    loaderLoadAttempted = true;
    const VulkanRuntimeStatus loadStatus =
        provider.load(info.loaderName, info.loaderApiVersion, info.error);
    if (loadStatus != VulkanRuntimeStatus::Ok) {
      info.status = loadStatus;
      if (info.error.empty())
        info.error = "Vulkan loader initialization failed";
      info.diagnostics.push_back("Loader initialization failed: " + info.error);
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    info.loaderLoaded = true;
    info.diagnostics.push_back("Loaded Vulkan loader: " + info.loaderName);
    info.diagnostics.push_back("Loader API version: " +
                               vulkanVersionString(info.loaderApiVersion));

    if (!vulkanVersionAtLeast(info.loaderApiVersion, options.minimumApiVersion)) {
      info.status = VulkanRuntimeStatus::IncompatibleImplementation;
      info.error = "Vulkan loader API " + vulkanVersionString(info.loaderApiVersion) +
                   " is below required " + vulkanVersionString(options.minimumApiVersion);
      info.diagnostics.push_back(info.error);
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    const VulkanRuntimeStatus instanceStatus =
        provider.createInstance(info.loaderApiVersion, info.error);
    if (instanceStatus != VulkanRuntimeStatus::Ok) {
      info.status = instanceStatus;
      if (info.error.empty())
        info.error = "Vulkan instance creation failed";
      info.diagnostics.push_back("Instance creation failed: " + info.error);
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    info.instanceCreated = true;
    info.diagnostics.push_back("Vulkan instance created for device discovery");

    const VulkanRuntimeStatus enumerationStatus =
        provider.enumerateDevices(info.devices, info.error);
    if (enumerationStatus != VulkanRuntimeStatus::Ok) {
      info.status = enumerationStatus;
      if (info.error.empty())
        info.error = "Physical-device enumeration failed";
      info.diagnostics.push_back("Device enumeration failed: " + info.error);
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    if (info.devices.empty()) {
      info.status = VulkanRuntimeStatus::NoPhysicalDevices;
      info.error = "The Vulkan implementation reported no physical devices";
      info.diagnostics.push_back(info.error);
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    info.diagnostics.push_back("Enumerated " + std::to_string(info.devices.size()) +
                               " Vulkan physical device(s)");
    selectVulkanDevice(info, options);
    if (!info.selectedDeviceIndex) {
      cleanupVulkanProvider(provider, info, loaderLoadAttempted);
      return info;
    }

    info.status = VulkanRuntimeStatus::Ok;
    info.rendererAvailable = false;
    info.diagnostics.push_back(
        "Discovery succeeded; native Vulkan rendering and presentation are not implemented");
    return info;
  } catch (const std::bad_alloc &) {
    info.status = VulkanRuntimeStatus::OutOfMemory;
    info.error = "Out of memory while initializing Vulkan discovery";
    try {
      info.diagnostics.push_back(info.error);
    } catch (...) {
    }
    cleanupVulkanProvider(provider, info, loaderLoadAttempted);
    return info;
  } catch (const std::exception &exception) {
    info.status = VulkanRuntimeStatus::LoaderInitializationFailed;
    try {
      info.error = std::string("Unexpected Vulkan discovery error: ") + exception.what();
      info.diagnostics.push_back(info.error);
    } catch (...) {
    }
    cleanupVulkanProvider(provider, info, loaderLoadAttempted);
    return info;
  } catch (...) {
    info.status = VulkanRuntimeStatus::LoaderInitializationFailed;
    info.error = "Unknown exception during Vulkan discovery";
    cleanupVulkanProvider(provider, info, loaderLoadAttempted);
    return info;
  }
}

} // namespace detail

struct VulkanRuntime::Impl {
  std::unique_ptr<detail::VulkanProvider> provider;
  VulkanRuntimeInfo info;
};

VulkanRuntime::VulkanRuntime() : impl_(new (std::nothrow) Impl()) {
  if (!impl_) {
    // info() remains valid and reports allocation failure via an immutable
    // fallback object when the owning state itself could not be allocated.
  }
}

VulkanRuntime::~VulkanRuntime() { shutdown(); }

VulkanRuntime::VulkanRuntime(VulkanRuntime &&other) noexcept = default;
VulkanRuntime &VulkanRuntime::operator=(VulkanRuntime &&other) noexcept {
  if (this != &other) {
    shutdown();
    impl_ = std::move(other.impl_);
  }
  return *this;
}

VulkanRuntimeStatus VulkanRuntime::initialize(const VulkanRuntimeOptions &options) {
  shutdown();
  if (!impl_)
    return VulkanRuntimeStatus::OutOfMemory;

  try {
    impl_->provider = detail::createNativeVulkanProvider();
    if (!impl_->provider) {
      impl_->info = {};
      impl_->info.status = VulkanRuntimeStatus::OutOfMemory;
      impl_->info.error = "Could not allocate Vulkan provider";
      impl_->info.diagnostics.push_back(impl_->info.error);
      return impl_->info.status;
    }
    impl_->info = detail::discoverVulkan(*impl_->provider, options);
    if (impl_->info.status != VulkanRuntimeStatus::Ok)
      impl_->provider.reset();
    return impl_->info.status;
  } catch (const std::bad_alloc &) {
    if (impl_->provider) {
      detail::cleanupVulkanProvider(*impl_->provider, impl_->info);
      impl_->provider.reset();
    }
    impl_->info = {};
    impl_->info.status = VulkanRuntimeStatus::OutOfMemory;
    impl_->info.error = "Out of memory while creating Vulkan runtime";
    return impl_->info.status;
  }
}

void VulkanRuntime::shutdown() noexcept {
  if (!impl_)
    return;
  if (impl_->provider) {
    detail::cleanupVulkanProvider(*impl_->provider, impl_->info);
    impl_->provider.reset();
  }
  impl_->info = {};
}

bool VulkanRuntime::discoveryAvailable() const noexcept {
  return impl_ && impl_->info.status == VulkanRuntimeStatus::Ok &&
         impl_->info.selectedDeviceIndex.has_value();
}

const VulkanRuntimeInfo &VulkanRuntime::info() const noexcept {
  static const VulkanRuntimeInfo allocationFailure = [] {
    VulkanRuntimeInfo value;
    value.status = VulkanRuntimeStatus::OutOfMemory;
    value.error = "Could not allocate Vulkan runtime state";
    return value;
  }();
  return impl_ ? impl_->info : allocationFailure;
}

} // namespace ov
