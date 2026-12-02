#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "vulkan_runtime_internal.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ov::detail {
namespace {

std::string resultName(VkResult result) {
  switch (result) {
  case VK_SUCCESS: return "VK_SUCCESS";
  case VK_INCOMPLETE: return "VK_INCOMPLETE";
  case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
  case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
  case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
  case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
  case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
  case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
  default: return "VkResult(" + std::to_string(static_cast<int>(result)) + ")";
  }
}

VulkanRuntimeStatus statusForResult(VkResult result, VulkanRuntimeStatus fallback) {
  if (result == VK_ERROR_OUT_OF_HOST_MEMORY || result == VK_ERROR_OUT_OF_DEVICE_MEMORY)
    return VulkanRuntimeStatus::OutOfMemory;
  if (result == VK_ERROR_INCOMPATIBLE_DRIVER)
    return VulkanRuntimeStatus::IncompatibleImplementation;
  return fallback;
}

VulkanVersion fromApiVersion(std::uint32_t version) {
  VulkanVersion result;
  result.major = VK_API_VERSION_MAJOR(version);
  result.minor = VK_API_VERSION_MINOR(version);
  result.patch = VK_API_VERSION_PATCH(version);
  return result;
}

VulkanDeviceType fromDeviceType(VkPhysicalDeviceType type) {
  switch (type) {
  case VK_PHYSICAL_DEVICE_TYPE_OTHER: return VulkanDeviceType::Other;
  case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return VulkanDeviceType::IntegratedGpu;
  case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return VulkanDeviceType::DiscreteGpu;
  case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return VulkanDeviceType::VirtualGpu;
  case VK_PHYSICAL_DEVICE_TYPE_CPU: return VulkanDeviceType::Cpu;
  default: return VulkanDeviceType::Unknown;
  }
}

class NativeVulkanProvider final : public VulkanProvider {
public:
  ~NativeVulkanProvider() override {
    destroyInstance();
    unload();
  }

  VulkanRuntimeStatus load(std::string &loaderName, VulkanVersion &loaderApiVersion,
                           std::string &error) override {
#if defined(_WIN32)
    // Resolve the loader from the system directory explicitly. Loading only by
    // basename lets the normal DLL search order pick up an application-local
    // vulkan-1.dll before the system Vulkan loader.
    loaderName = "vulkan-1.dll (Windows system directory)";
    std::vector<wchar_t> systemDirectory(MAX_PATH);
    UINT systemDirectoryLength =
        GetSystemDirectoryW(systemDirectory.data(), static_cast<UINT>(systemDirectory.size()));
    if (systemDirectoryLength == 0) {
      error = "GetSystemDirectoryW failed while resolving the Vulkan loader (Win32 error " +
              std::to_string(GetLastError()) + ")";
      return VulkanRuntimeStatus::LoaderMissing;
    }
    if (systemDirectoryLength >= systemDirectory.size()) {
      // GetSystemDirectoryW returns the required buffer length when the
      // supplied buffer is too small. Resize and retry rather than truncating.
      systemDirectory.resize(static_cast<std::size_t>(systemDirectoryLength) + 1);
      systemDirectoryLength =
          GetSystemDirectoryW(systemDirectory.data(), static_cast<UINT>(systemDirectory.size()));
      if (systemDirectoryLength == 0 || systemDirectoryLength >= systemDirectory.size()) {
        error = "Could not resolve the Windows system directory for the Vulkan loader (Win32 error " +
                std::to_string(GetLastError()) + ")";
        return VulkanRuntimeStatus::LoaderMissing;
      }
    }

    std::wstring loaderPath(systemDirectory.data(), systemDirectoryLength);
    if (!loaderPath.empty() && loaderPath.back() != L'\\' && loaderPath.back() != L'/')
      loaderPath.push_back(L'\\');
    loaderPath += L"vulkan-1.dll";
    module_ = LoadLibraryW(loaderPath.c_str());
    if (!module_) {
      error = "Could not load vulkan-1.dll from the Windows system directory (Win32 error " +
              std::to_string(GetLastError()) + ")";
      return VulkanRuntimeStatus::LoaderMissing;
    }
#elif defined(__APPLE__)
    static constexpr const char *kLoaderNames[] = {"libvulkan.1.dylib", "libvulkan.dylib"};
    for (const char *candidate : kLoaderNames) {
      loaderName = candidate;
      module_ = dlopen(candidate, RTLD_NOW | RTLD_LOCAL);
      if (module_)
        break;
    }
    if (!module_) {
      const char *detail = dlerror();
      error = std::string("Could not load the Vulkan loader (libvulkan.1.dylib): ") +
              (detail ? detail : "loader not found");
      return VulkanRuntimeStatus::LoaderMissing;
    }
#else
    static constexpr const char *kLoaderNames[] = {"libvulkan.so.1", "libvulkan.so"};
    for (const char *candidate : kLoaderNames) {
      loaderName = candidate;
      module_ = dlopen(candidate, RTLD_NOW | RTLD_LOCAL);
      if (module_)
        break;
    }
    if (!module_) {
      const char *detail = dlerror();
      error = std::string("Could not load the Vulkan loader (libvulkan.so.1): ") +
              (detail ? detail : "loader not found");
      return VulkanRuntimeStatus::LoaderMissing;
    }
#endif

#if defined(_WIN32)
    getInstanceProcAddr_ = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        module_ ? GetProcAddress(module_, "vkGetInstanceProcAddr") : nullptr);
#else
    getInstanceProcAddr_ = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        module_ ? dlsym(module_, "vkGetInstanceProcAddr") : nullptr);
#endif
    if (!getInstanceProcAddr_) {
      error = "Vulkan loader is missing vkGetInstanceProcAddr";
      unload();
      return VulkanRuntimeStatus::LoaderInitializationFailed;
    }

    createInstance_ = reinterpret_cast<PFN_vkCreateInstance>(
        getInstanceProcAddr_(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!createInstance_) {
      error = "Vulkan loader did not resolve vkCreateInstance";
      unload();
      return VulkanRuntimeStatus::LoaderInitializationFailed;
    }

    enumerateInstanceVersion_ = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        getInstanceProcAddr_(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    std::uint32_t apiVersion = VK_API_VERSION_1_0;
    if (enumerateInstanceVersion_) {
      const VkResult result = enumerateInstanceVersion_(&apiVersion);
      if (result != VK_SUCCESS) {
        error = "vkEnumerateInstanceVersion failed: " + resultName(result);
        unload();
        return statusForResult(result, VulkanRuntimeStatus::LoaderInitializationFailed);
      }
    }

    loaderApiVersion = fromApiVersion(apiVersion);
    return VulkanRuntimeStatus::Ok;
  }

  VulkanRuntimeStatus createInstance(const VulkanVersion &requestedApi,
                                     std::string &error) override {
    if (!createInstance_ || !getInstanceProcAddr_) {
      error = "Vulkan loader entry points are not initialized";
      return VulkanRuntimeStatus::LoaderInitializationFailed;
    }

    const VkApplicationInfo applicationInfo{
        VK_STRUCTURE_TYPE_APPLICATION_INFO,
        nullptr,
        "OpenVoodoo",
        VK_MAKE_API_VERSION(0, 0, 1, 0),
        "OpenVoodoo Vulkan Runtime",
        VK_MAKE_API_VERSION(0, 0, 1, 0),
        VK_MAKE_API_VERSION(0, requestedApi.major, requestedApi.minor, requestedApi.patch)};

    const VkInstanceCreateInfo createInfo{
        VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        nullptr,
        0,
        &applicationInfo,
        0,
        nullptr,
        0,
        nullptr};

    const VkResult result = createInstance_(&createInfo, nullptr, &instance_);
    if (result != VK_SUCCESS) {
      instance_ = VK_NULL_HANDLE;
      error = "vkCreateInstance failed: " + resultName(result);
      return statusForResult(result, VulkanRuntimeStatus::InstanceCreationFailed);
    }

    destroyInstance_ = resolveInstance<PFN_vkDestroyInstance>("vkDestroyInstance");
    enumeratePhysicalDevices_ =
        resolveInstance<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
    getPhysicalDeviceProperties_ =
        resolveInstance<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
    getPhysicalDeviceQueueFamilyProperties_ =
        resolveInstance<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
            "vkGetPhysicalDeviceQueueFamilyProperties");
    enumerateDeviceExtensionProperties_ =
        resolveInstance<PFN_vkEnumerateDeviceExtensionProperties>(
            "vkEnumerateDeviceExtensionProperties");
    getPhysicalDeviceFeatures_ =
        resolveInstance<PFN_vkGetPhysicalDeviceFeatures>("vkGetPhysicalDeviceFeatures");

    if (!destroyInstance_ || !enumeratePhysicalDevices_ ||
        !getPhysicalDeviceProperties_ || !getPhysicalDeviceQueueFamilyProperties_ ||
        !enumerateDeviceExtensionProperties_ || !getPhysicalDeviceFeatures_) {
      error = "Vulkan instance is missing one or more required discovery entry points";
      destroyInstance();
      return VulkanRuntimeStatus::LoaderInitializationFailed;
    }
    return VulkanRuntimeStatus::Ok;
  }

  VulkanRuntimeStatus enumerateDevices(std::vector<VulkanDeviceInfo> &devices,
                                       std::string &error) override {
    if (!instance_ || !enumeratePhysicalDevices_) {
      error = "Vulkan instance is not initialized";
      return VulkanRuntimeStatus::DeviceEnumerationFailed;
    }

    std::uint32_t count = 0;
    VkResult result = enumeratePhysicalDevices_(instance_, &count, nullptr);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
      error = "vkEnumeratePhysicalDevices(count) failed: " + resultName(result);
      return statusForResult(result, VulkanRuntimeStatus::DeviceEnumerationFailed);
    }
    if (count == 0)
      return VulkanRuntimeStatus::Ok;

    std::vector<VkPhysicalDevice> physicalDevices;
    for (unsigned int attempt = 0; attempt != 4; ++attempt) {
      physicalDevices.resize(count);
      std::uint32_t written = count;
      result = enumeratePhysicalDevices_(instance_, &written, physicalDevices.data());
      if (result == VK_SUCCESS) {
        physicalDevices.resize(written);
        break;
      }
      if (result != VK_INCOMPLETE) {
        error = "vkEnumeratePhysicalDevices(list) failed: " + resultName(result);
        return statusForResult(result, VulkanRuntimeStatus::DeviceEnumerationFailed);
      }
      if (attempt == 3 || count > std::numeric_limits<std::uint32_t>::max() / 2) {
        error = "vkEnumeratePhysicalDevices remained VK_INCOMPLETE after retries";
        return VulkanRuntimeStatus::DeviceEnumerationFailed;
      }
      count = written > count ? written : count * 2;
    }

    devices.clear();
    devices.reserve(physicalDevices.size());
    for (VkPhysicalDevice physicalDevice : physicalDevices) {
      VkPhysicalDeviceProperties properties{};
      getPhysicalDeviceProperties_(physicalDevice, &properties);

      VulkanDeviceInfo info;
      info.name = properties.deviceName;
      info.vendorId = properties.vendorID;
      info.deviceId = properties.deviceID;
      info.type = fromDeviceType(properties.deviceType);
      info.apiVersion = fromApiVersion(properties.apiVersion);
      info.driverVersion = properties.driverVersion;

      std::uint32_t queueCount = 0;
      getPhysicalDeviceQueueFamilyProperties_(physicalDevice, &queueCount, nullptr);
      std::vector<VkQueueFamilyProperties> queues(queueCount);
      if (queueCount != 0)
        getPhysicalDeviceQueueFamilyProperties_(physicalDevice, &queueCount, queues.data());
      const std::size_t actualQueueCount =
          std::min<std::size_t>(queues.size(), static_cast<std::size_t>(queueCount));
      for (std::size_t i = 0; i < actualQueueCount; ++i) {
        if (queues[i].queueCount != 0 &&
            (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
          info.hasGraphicsQueue = true;
          info.graphicsQueueFamilyIndex = static_cast<std::uint32_t>(i);
          break;
        }
      }

      std::uint32_t extensionCount = 0;
      result = enumerateDeviceExtensionProperties_(physicalDevice, nullptr, &extensionCount, nullptr);
      if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
        error = "vkEnumerateDeviceExtensionProperties(count) failed for " + info.name +
                ": " + resultName(result);
        return statusForResult(result, VulkanRuntimeStatus::DeviceEnumerationFailed);
      }
      std::vector<VkExtensionProperties> extensionProperties;
      if (extensionCount != 0) {
        for (unsigned int attempt = 0; attempt != 4; ++attempt) {
          extensionProperties.resize(extensionCount);
          std::uint32_t written = extensionCount;
          result = enumerateDeviceExtensionProperties_(physicalDevice, nullptr, &written,
                                                       extensionProperties.data());
          if (result == VK_SUCCESS) {
            extensionProperties.resize(written);
            break;
          }
          if (result != VK_INCOMPLETE || attempt == 3 ||
              extensionCount > std::numeric_limits<std::uint32_t>::max() / 2) {
            error = "vkEnumerateDeviceExtensionProperties(list) failed for " + info.name +
                    ": " + resultName(result);
            return statusForResult(result, VulkanRuntimeStatus::DeviceEnumerationFailed);
          }
          extensionCount = written > extensionCount ? written : extensionCount * 2;
        }
      }
      info.extensions.reserve(extensionProperties.size());
      for (const auto &extension : extensionProperties) {
        info.extensions.emplace_back(extension.extensionName);
        if (std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0)
          info.swapchainExtension = true;
      }

      VkPhysicalDeviceFeatures features{};
      getPhysicalDeviceFeatures_(physicalDevice, &features);
      info.features.geometryShader = features.geometryShader == VK_TRUE;
      info.features.tessellationShader = features.tessellationShader == VK_TRUE;
      info.features.samplerAnisotropy = features.samplerAnisotropy == VK_TRUE;
      info.features.independentBlend = features.independentBlend == VK_TRUE;
      info.features.fillModeNonSolid = features.fillModeNonSolid == VK_TRUE;
      info.features.shaderInt64 = features.shaderInt64 == VK_TRUE;

      devices.emplace_back(std::move(info));
    }
    return VulkanRuntimeStatus::Ok;
  }

  void destroyInstance() noexcept override {
    if (instance_ && destroyInstance_)
      destroyInstance_(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
    destroyInstance_ = nullptr;
    enumeratePhysicalDevices_ = nullptr;
    getPhysicalDeviceProperties_ = nullptr;
    getPhysicalDeviceQueueFamilyProperties_ = nullptr;
    enumerateDeviceExtensionProperties_ = nullptr;
    getPhysicalDeviceFeatures_ = nullptr;
    createInstance_ = nullptr;
  }

  void unload() noexcept override {
    destroyInstance();
    if (module_) {
#if defined(_WIN32)
      FreeLibrary(module_);
#else
      dlclose(module_);
#endif
      module_ = nullptr;
    }
    getInstanceProcAddr_ = nullptr;
    enumerateInstanceVersion_ = nullptr;
  }

private:
  template <typename T> T resolveInstance(const char *name) const noexcept {
    return instance_ && getInstanceProcAddr_
               ? reinterpret_cast<T>(getInstanceProcAddr_(instance_, name))
               : nullptr;
  }

#if defined(_WIN32)
  HMODULE module_ = nullptr;
#else
  void *module_ = nullptr;
#endif
  PFN_vkGetInstanceProcAddr getInstanceProcAddr_ = nullptr;
  PFN_vkEnumerateInstanceVersion enumerateInstanceVersion_ = nullptr;
  PFN_vkCreateInstance createInstance_ = nullptr;
  PFN_vkDestroyInstance destroyInstance_ = nullptr;
  PFN_vkEnumeratePhysicalDevices enumeratePhysicalDevices_ = nullptr;
  PFN_vkGetPhysicalDeviceProperties getPhysicalDeviceProperties_ = nullptr;
  PFN_vkGetPhysicalDeviceQueueFamilyProperties getPhysicalDeviceQueueFamilyProperties_ = nullptr;
  PFN_vkEnumerateDeviceExtensionProperties enumerateDeviceExtensionProperties_ = nullptr;
  PFN_vkGetPhysicalDeviceFeatures getPhysicalDeviceFeatures_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
};

} // namespace

std::unique_ptr<VulkanProvider> createNativeVulkanProvider() {
  return std::unique_ptr<VulkanProvider>(new NativeVulkanProvider());
}

} // namespace ov::detail
