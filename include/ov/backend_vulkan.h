#pragma once

#include "backend.h"
#include <memory>

namespace ov {

// Hardware backend. Present targets an offscreen Vulkan image: ov::Backend
// exposes no WSI surface to attach to, so no swapchain is created. CPU readback
// is an explicit helper and is deliberately not part of present().
class VulkanBackend final : public Backend {
public:
  VulkanBackend();
  ~VulkanBackend() override;

  BackendKind kind() const override;
  Status initialize(const BackendDesc &desc) override;
  bool available() const override;
  const char *unavailableReason() const override;

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override;
  Status updateTexture(u64 handle, int width, int height, const void *data) override;
  Status createBuffer(const void *data, size_t bytes, u64 *handle) override;
  Status updateBuffer(u64 handle, const void *data, size_t bytes) override;
  Status destroyResource(u64 handle) override;

  Status saveState(BackendState *state) const override;
  Status restoreState(const BackendState &state) override;

  Status clear(const Color &color, float depth) override;
  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer = 0, const u32 *indices = nullptr,
              size_t indexCount = 0) override;
  Status present() override;
  Surface *frontSurface() override;

  // Copies width*height*4 RGBA bytes from the offscreen present image.
  Status readPresentImage(void *dst, size_t bytes);

private:
  struct Impl;
  Impl *impl_;
};

std::unique_ptr<Backend> createVulkanBackend();

} // namespace ov
