#include "ov/backend.h"

namespace ov {

std::unique_ptr<Backend> createSoftwareBackend(); // defined in backend_software.cpp

std::unique_ptr<Backend> createBackend(BackendKind kind) {
  switch (kind) {
  case BackendKind::Software:
    return createSoftwareBackend();
  case BackendKind::Vulkan:
    // Device discovery is provided by VulkanRuntime; no Vulkan rendering backend is implemented.
    return nullptr;
  }
  return nullptr;
}

std::unique_ptr<Backend> createBestBackend(BackendKind *selected, const char **reason) {
  if (selected)
    *selected = BackendKind::Software;
  if (reason) {
    static const char *const explanation =
        "Vulkan backend: native device discovery is optional, but no Vulkan renderer "
        "is available yet. DXVK prebuilt DLLs are user-supplied (OV_DXVK_DIR or "
        "[dxvk] directory), remain a separate Direct3D translation system, and are "
        "never loaded by OpenVoodoo; using the Software reference backend.";
    *reason = explanation;
  }
  return createBackend(BackendKind::Software);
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
