#include "ov/backend.h"

namespace ov {

std::unique_ptr<Backend> createSoftwareBackend(); // defined in backend_software.cpp

std::unique_ptr<Backend> createBackend(BackendKind kind) {
  switch (kind) {
  case BackendKind::Software:
    return createSoftwareBackend();
  case BackendKind::Vulkan:
    // Legacy enum value: the in-tree Vulkan runtime is no longer built.
    return nullptr;
  }
  return nullptr;
}

std::unique_ptr<Backend> createBestBackend(BackendKind *selected, const char **reason) {
  if (selected)
    *selected = BackendKind::Software;
  if (reason) {
    static const char *const explanation =
        "Vulkan backend: removed from this build; no in-tree Vulkan runtime. "
        "DXVK prebuilt DLLs are user-supplied (OV_DXVK_DIR or [dxvk] directory), "
        "launched explicitly and never loaded here; using Software reference backend.";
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
