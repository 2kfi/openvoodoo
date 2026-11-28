#include "ov/backend.h"

namespace ov {

std::unique_ptr<Backend> createSoftwareBackend(); // defined in backend_software.cpp

namespace {

// shortcut: Vulkan is not linked in this build; T4 replaces this placeholder with the real backend.
class UnavailableVulkanBackend final : public Backend {
public:
  BackendKind kind() const override { return BackendKind::Vulkan; }
  Status initialize(const BackendDesc &) override { return Status::Unsupported; }
  bool available() const override { return false; }
  const char *unavailableReason() const override { return "Vulkan backend is not linked in this build"; }

  Status createTexture(int, int, PixelFormat, const void *, u64 *) override {
    return Status::Unsupported;
  }
  Status updateTexture(u64, int, int, const void *) override { return Status::Unsupported; }
  Status createBuffer(const void *, size_t, u64 *) override { return Status::Unsupported; }
  Status updateBuffer(u64, const void *, size_t) override { return Status::Unsupported; }
  Status destroyResource(u64) override { return Status::Unsupported; }

  Status saveState(BackendState *) const override { return Status::Unsupported; }
  Status restoreState(const BackendState &) override { return Status::Unsupported; }

  Status clear(const Color &, float) override { return Status::Unsupported; }
  Status draw(BackendPrimitive, const BackendVertex *, size_t, u64, const u32 *, size_t) override {
    return Status::Unsupported;
  }
  Status present() override { return Status::Unsupported; }
  Surface *frontSurface() override { return nullptr; }
};

} // namespace

std::unique_ptr<Backend> createBackend(BackendKind kind) {
  switch (kind) {
  case BackendKind::Software:
    return createSoftwareBackend();
  case BackendKind::Vulkan:
    return std::make_unique<UnavailableVulkanBackend>();
  }
  return nullptr;
}

std::unique_ptr<Backend> createBestBackend(BackendKind *selected, const char **reason) {
  auto preferred = createBackend(BackendKind::Vulkan);
  const char *rejection = preferred && !preferred->available() ? preferred->unavailableReason() : nullptr;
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
  if (reason)
    *reason = rejection ? rejection : "Vulkan backend is not available in this build";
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
