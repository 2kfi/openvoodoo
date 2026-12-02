#pragma once

#include "rasterizer.h"
#include "surface.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace ov {

// Vulkan is kept as a legacy source/ABI value so parallel branches still compile.
// No in-tree Vulkan implementation is built or selected; user-supplied DXVK
// prebuilt DLLs are inspected by "ov/dxvk.h", never loaded or launched here.
enum class BackendKind { Software, Vulkan };

enum class Status {
  Ok = 0,
  Unsupported,
  NoDevice,
  InvalidArgument,
  OutOfMemory,
  RuntimeError
};

enum class BackendPrimitive {
  PointList,
  LineList,
  TriangleList,
  TriangleStrip,
  TriangleFan
};

struct BackendDesc {
  int width = 0;
  int height = 0;
  PixelFormat format = PixelFormat::ARGB8888;
};

struct BackendState {
  Mat4 world = Mat4::identity();
  Mat4 view = Mat4::identity();
  Mat4 projection = Mat4::identity();
  Rect viewport{0, 0, 0, 0};
  Rect scissor{0, 0, 0, 0};
  CullMode cull = CullMode::None;
  BlendMode blend = BlendMode::None;
  TextureFilter filter = TextureFilter::Nearest;
  WrapMode wrap = WrapMode::Clamp;
  bool depthTest = false;
  bool depthWrite = false;
  u8 alphaTest = 0;
  bool fogEnabled = false;
  Color fogColor{0, 0, 0, 255};
  float fogStart = 0;
  float fogEnd = 1;
  Material material{};
  Color ambient{0, 0, 0, 255};
  std::array<Light, 8> lights{};
  std::array<bool, 8> lightEnabled{};
  u64 texture = 0;
};

struct BackendVertex {
  Vec4 position{0, 0, 0, 1};
  Vec4 normal{0, 0, 1, 0};
  Color diffuse{255, 255, 255, 255};
  float u = 0;
  float v = 0;
};

// Backend features are opt-in. A zero maximum means the backend does not
// publish a fixed limit; allocation may still fail because of resource limits.
struct BackendCapabilities {
  bool hardwareAcceleration = false;
  bool windowPresentation = false;
  bool offscreenRendering = false;
  bool depthBuffer = false;
  bool stencilBuffer = false;
  bool textureSampling = false;
  bool renderTargets = false;
  bool readback = false;
  uint32_t maxTextureWidth = 0;
  uint32_t maxTextureHeight = 0;
  uint32_t maxSamples = 0;
};

// Opaque, platform-neutral native handles. Convert OS-specific handles to
// uintptr_t at the platform boundary; do not include platform headers here.
// BackendDesc remains the render-target description. Window dimensions describe
// the native client area and may be zero when the platform has not reported it.
struct BackendWindowDesc {
  std::uintptr_t nativeWindowHandle = 0;
  std::uintptr_t nativeInstanceHandle = 0;
  int width = 0;
  int height = 0;
  bool visible = true;
};

struct BackendPresentationConfig {
  bool vsync = true;
  bool allowTearing = false;
  // Zero asks the backend to choose its normal swapchain image count.
  uint32_t preferredSwapchainImageCount = 0;
};

// Reads the most recently presented color surface. Rect right/bottom edges are
// exclusive; output rows are tightly packed in the requested Surface pixel layout.
struct BackendReadbackDesc {
  Rect rect{0, 0, 0, 0};
  PixelFormat format = PixelFormat::ARGB8888;
  void *destination = nullptr;
  size_t destinationSize = 0;
};

class Backend {
public:
  virtual ~Backend() = default;

  virtual BackendKind kind() const = 0;
  virtual Status initialize(const BackendDesc &desc) = 0;
  virtual bool available() const = 0;
  virtual const char *unavailableReason() const = 0;

  virtual Status createTexture(int width, int height, PixelFormat format,
                               const void *data, u64 *handle) = 0;
  virtual Status updateTexture(u64 handle, int width, int height, const void *data) = 0;
  virtual Status createBuffer(const void *data, size_t bytes, u64 *handle) = 0;
  virtual Status updateBuffer(u64 handle, const void *data, size_t bytes) = 0;
  virtual Status destroyResource(u64 handle) = 0;

  virtual Status saveState(BackendState *state) const = 0;
  virtual Status restoreState(const BackendState &state) = 0;

  virtual Status clear(const Color &color, float depth) = 0;
  virtual Status draw(BackendPrimitive primitive, const BackendVertex *vertices,
                      size_t count, u64 vertexBuffer = 0, const u32 *indices = nullptr,
                      size_t indexCount = 0) = 0;
  virtual Status present() = 0;

  // CPU mirror used by legacy surface APIs. Hardware backends may return null.
  virtual Surface *frontSurface() = 0;

  // Optional contract extensions. Defaults preserve source compatibility with
  // existing backend implementations and test doubles.
  virtual BackendCapabilities capabilities() const { return {}; }

  // The default path accepts headless/offscreen initialization only. Backends
  // which implement native presentation override this overload.
  virtual Status initialize(const BackendDesc &desc, const BackendWindowDesc &window,
                            const BackendPresentationConfig &) {
    if (window.nativeWindowHandle != 0 || window.nativeInstanceHandle != 0)
      return Status::Unsupported;
    return initialize(desc);
  }

  // Resizes the active color/depth targets. Unsupported unless implemented.
  virtual Status resize(int width, int height) {
    (void)width;
    (void)height;
    return Status::Unsupported;
  }

  // Optional synchronous readback of the most recently presented color surface.
  virtual Status readback(const BackendReadbackDesc &) const { return Status::Unsupported; }
};

std::unique_ptr<Backend> createBackend(BackendKind kind);
std::unique_ptr<Backend> createBestBackend(BackendKind *selected, const char **reason);
const char *backendKindName(BackendKind kind);

} // namespace ov
