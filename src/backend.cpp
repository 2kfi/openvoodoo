#include "ov/backend.h"
#include "ov/backend_vulkan.h"

#include <deque>
#include <string>

namespace ov {

std::unique_ptr<Backend> createSoftwareBackend(); // defined in backend_software.cpp

std::unique_ptr<Backend> createBackend(BackendKind kind) {
  switch (kind) {
  case BackendKind::Software:
    return createSoftwareBackend();
  case BackendKind::Vulkan:
    return createVulkanBackend();
  }
  return nullptr;
}

std::unique_ptr<Backend> createBestBackend(BackendKind *selected, const char **reason) {
  auto preferred = createBackend(BackendKind::Vulkan);
  if (preferred && preferred->available()) {
    if (selected)
      *selected = BackendKind::Vulkan;
    if (reason)
      *reason = nullptr;
    return preferred;
  }

  auto fallback = createBackend(BackendKind::Software);
  if (selected)
    *selected = BackendKind::Software;
  if (reason) {
    // The rejected backend is destroyed before returning; deque entries keep
    // earlier reason pointers stable across later createBestBackend calls.
    static thread_local std::deque<std::string> rejections;
    const char *why = preferred ? preferred->unavailableReason() : nullptr;
    rejections.push_back(std::string("Vulkan backend: ") + (why ? why : "unavailable"));
    *reason = rejections.back().c_str();
  }
  return fallback;
}

const char *backendKindName(BackendKind kind) {
  switch (kind) {
  case BackendKind::Software:
    return "Software";
  case BackendKind::Vulkan:
    return "Vulkan";
  }
  return "Unknown";
}

} // namespace ov
