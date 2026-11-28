#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/rasterizer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>

#ifndef SUCCEEDED
#define SUCCEEDED(hr) ((hr) >= 0)
#define FAILED(hr) ((hr) < 0)
#endif

namespace ov {

namespace d3d7 {
struct BackendInfo {
  BackendKind kind = BackendKind::Software;
  bool vulkanDeviceDetected = false;
  const char *reason = nullptr;
};

// Test-only injection point; production selection always uses createBestBackend.
using BackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **, void *);
static BackendFactory testFactory = nullptr;
static void *testContext = nullptr;
void setBackendFactoryForTests(BackendFactory factory, void *context);
} // namespace d3d7

namespace d3d {

using Vtbl = compat::Vtbl<128>;
using compat::fillStubs;
using compat::Fn;
using compat::set;

// D3D7 render/texture state values. The shared ABI header only declares the
// subset used by the D3D8/9 shims; D3D7 uses the D3DRENDERSTATE_* numbering.
namespace d7state {
constexpr DWORD AlphaRef = 24; // legacy D3D6 apps also send 16 (LASTPIXEL slot)
constexpr DWORD AlphaBlendEnable = 27;
constexpr DWORD FogEnable = 28;
constexpr DWORD FogColor = 34;
constexpr DWORD FogStart = 36;
constexpr DWORD FogEnd = 37;
constexpr DWORD TextureAddressU = 44;
constexpr DWORD TextureAddressV = 45;
constexpr DWORD Lighting = 137;
constexpr DWORD Ambient = 139;

constexpr DWORD TextureAddress = 12;
constexpr DWORD MagFilter = 16;
constexpr DWORD MinFilter = 17;

constexpr DWORD TextureWrap = 1;
constexpr DWORD TextureClamp = 3;
constexpr DWORD TexturePoint = 1;

constexpr DWORD LightPoint = 1;
constexpr DWORD LightDirectional = 3;
constexpr DWORD LightParallelPoint = 4;

constexpr DWORD VisIntersectLeft = 1u << 2;
constexpr DWORD VisIntersectRight = 1u << 4;
constexpr DWORD VisIntersectTop = 1u << 6;
constexpr DWORD VisIntersectBottom = 1u << 8;
constexpr DWORD VisIntersectNear = 1u << 10;
constexpr DWORD VisIntersectFar = 1u << 12;
constexpr DWORD VisOutsideLeft = 2u << 2;
constexpr DWORD VisOutsideRight = 2u << 4;
constexpr DWORD VisOutsideTop = 2u << 6;
constexpr DWORD VisOutsideBottom = 2u << 8;
constexpr DWORD VisOutsideNear = 2u << 10;
constexpr DWORD VisOutsideFar = 2u << 12;
} // namespace d7state

// The published backend contract (include/ov/backend.h) has no compiled
// implementation in this tree. This adapter implements it in terms of the
// existing CPU rasterizer so the D3D7 surface is genuinely backend-driven
// without touching files owned by the backend/D3D8/D3D9 workers.
class D3D7Backend final : public Backend {
public:
  explicit D3D7Backend(Surface &target) : target_(target), raster_(target) {}

  BackendKind kind() const override { return BackendKind::Software; }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  Status initialize(const BackendDesc &desc) override {
    if (desc.width <= 0 || desc.height <= 0 ||
        !target_.create(desc.width, desc.height, desc.format))
      return Status::InvalidArgument;
    raster_.resize();
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    return Status::Ok;
  }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    if (!handle || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    *handle = 0;
    auto surface = std::make_shared<Surface>();
    if (!surface->create(width, height, format))
      return Status::OutOfMemory;
    if (data && !uploadPixels(*surface, data, width, height, format))
      return Status::InvalidArgument;
    const u64 id = nextHandle_++;
    textures_[id] = std::move(surface);
    *handle = id;
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    const auto it = textures_.find(handle);
    if (it == textures_.end() || !data || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    Surface &surface = *it->second;
    if (surface.width() != width || surface.height() != height) {
      auto replacement = std::make_shared<Surface>();
      if (!replacement->create(width, height, surface.format()))
        return Status::OutOfMemory;
      if (!uploadPixels(*replacement, data, width, height, replacement->format()))
        return Status::InvalidArgument;
      it->second = std::move(replacement);
      if (state_.texture == handle)
        raster_.setTexture(it->second.get());
      return Status::Ok;
    }
    if (!uploadPixels(surface, data, width, height, surface.format()))
      return Status::InvalidArgument;
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    if (!handle)
      return Status::InvalidArgument;
    *handle = 0;
    auto bytesCopy = std::make_shared<std::vector<u8>>();
    if (bytes)
      bytesCopy->assign(static_cast<const u8 *>(data), static_cast<const u8 *>(data) + bytes);
    const u64 id = nextHandle_++;
    buffers_[id] = std::move(bytesCopy);
    *handle = id;
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    const auto it = buffers_.find(handle);
    if (it == buffers_.end() || (!data && bytes))
      return Status::InvalidArgument;
    it->second->assign(static_cast<const u8 *>(data), static_cast<const u8 *>(data) + bytes);
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    const bool texture = textures_.erase(handle) != 0;
    const bool buffer = buffers_.erase(handle) != 0;
    if (texture && state_.texture == handle) {
      state_.texture = 0;
      raster_.setTexture(nullptr);
    }
    return texture || buffer ? Status::Ok : Status::InvalidArgument;
  }

  Status saveState(BackendState *state) const override {
    if (!state)
      return Status::InvalidArgument;
    *state = state_;
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    state_ = state;
    raster_.setTransform(TransformState::World, state.world);
    raster_.setTransform(TransformState::View, state.view);
    raster_.setTransform(TransformState::Projection, state.projection);
    raster_.setViewport(state.viewport);
    raster_.setScissor(state.scissor);
    raster_.setCullMode(state.cull);
    raster_.setBlendMode(state.blend);
    raster_.setTextureFilter(state.filter);
    raster_.setWrapMode(state.wrap);
    raster_.setDepthTest(state.depthTest);
    raster_.setDepthWrite(state.depthWrite);
    raster_.setAlphaTest(state.alphaTest);
    raster_.setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
    raster_.setMaterial(state.material);
    raster_.setAmbientLight(state.ambient);
    for (size_t i = 0; i < state.lights.size(); ++i) {
      if (state.lightEnabled[i])
        raster_.setLight(static_cast<int>(i), state.lights[i]);
      else
        raster_.disableLight(static_cast<int>(i));
    }
    const auto texture = textures_.find(state.texture);
    raster_.setTexture(texture == textures_.end() ? nullptr : texture->second.get());
    return Status::Ok;
  }

  Status clear(const Color &color, float depth) override {
    const Rect area = clampRect(state_.scissor);
    if (area.left < area.right && area.top < area.bottom)
      target_.fill(area, color);
    // The rasterizer owns the depth buffer and only resets it in resize().
    if (depth < 1.0f)
      raster_.resize();
    return Status::Ok;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer = 0, const u32 *indices = nullptr,
              size_t indexCount = 0) override {
    std::vector<BackendVertex> owned;
    if (vertexBuffer) {
      const auto it = buffers_.find(vertexBuffer);
      if (it == buffers_.end())
        return Status::InvalidArgument;
      const auto &bytes = *it->second;
      if (bytes.size() % sizeof(BackendVertex))
        return Status::InvalidArgument;
      const auto *stored = reinterpret_cast<const BackendVertex *>(bytes.data());
      count = bytes.size() / sizeof(BackendVertex);
      if (indices && indexCount) {
        owned.reserve(indexCount);
        for (size_t i = 0; i < indexCount; ++i) {
          if (indices[i] >= count)
            return Status::InvalidArgument;
          owned.push_back(stored[indices[i]]);
        }
        vertices = owned.data();
        count = owned.size();
        indices = nullptr;
        indexCount = 0;
      } else {
        vertices = stored;
      }
    } else if (indices && indexCount) {
      if (!vertices)
        return Status::InvalidArgument;
      owned.reserve(indexCount);
      for (size_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= count)
          return Status::InvalidArgument;
        owned.push_back(vertices[indices[i]]);
      }
      vertices = owned.data();
      count = owned.size();
    }
    if (!vertices || !count)
      return Status::InvalidArgument;

    std::vector<Vertex> decoded;
    decoded.reserve(count + 2);
    for (size_t i = 0; i < count; ++i)
      decoded.push_back(toVertex(vertices[i]));
    switch (primitive) {
    case BackendPrimitive::PointList:
      raster_.drawPoints(decoded.data(), decoded.size());
      break;
    case BackendPrimitive::LineList:
      raster_.drawLines(decoded.data(), decoded.size());
      break;
    case BackendPrimitive::TriangleList:
      raster_.drawTriangles(decoded.data(), decoded.size());
      break;
    case BackendPrimitive::TriangleStrip: {
      std::vector<Vertex> triangles;
      for (size_t i = 2; i < decoded.size(); ++i) {
        triangles.push_back(decoded[i - 2]);
        triangles.push_back(decoded[i - 1]);
        triangles.push_back(decoded[i]);
      }
      raster_.drawTriangles(triangles.data(), triangles.size());
      break;
    }
    case BackendPrimitive::TriangleFan: {
      std::vector<Vertex> triangles;
      for (size_t i = 2; i < decoded.size(); ++i) {
        triangles.push_back(decoded[0]);
        triangles.push_back(decoded[i - 1]);
        triangles.push_back(decoded[i]);
      }
      raster_.drawTriangles(triangles.data(), triangles.size());
      break;
    }
    }
    return Status::Ok;
  }

  Status present() override { return Status::Ok; }
  Surface *frontSurface() override { return &target_; }

  const std::unordered_map<u64, std::shared_ptr<Surface>> &textures() const { return textures_; }

private:
  static Vertex toVertex(const BackendVertex &v) {
    return {v.position, v.normal, v.diffuse, v.u, v.v};
  }

  static bool uploadPixels(Surface &surface, const void *data, int width, int height,
                           PixelFormat format) {
    if (!(format == PixelFormat::ARGB8888 || format == PixelFormat::RGB565))
      return false;
    const auto *src = static_cast<const u8 *>(data);
    const size_t bytes = bytesPerPixel(format);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const u8 *pixel = src + (static_cast<size_t>(y) * width + x) * bytes;
        u32 value = 0;
        std::memcpy(&value, pixel, bytes);
        if (format == PixelFormat::RGB565) {
          const u32 r = (value >> 11) & 31;
          const u32 g = (value >> 5) & 63;
          const u32 b = value & 31;
          surface.set(x, y, {static_cast<u8>(r * 255 / 31), static_cast<u8>(g * 255 / 63),
                             static_cast<u8>(b * 255 / 31), 255});
        } else {
          surface.set(x, y, makeColor(value));
        }
      }
    }
    return true;
  }

  Rect clampRect(const Rect &rect) const {
    const int left = std::max(0, std::min(rect.left, target_.width()));
    const int top = std::max(0, std::min(rect.top, target_.height()));
    return {left, top, std::max(left, std::min(rect.right, target_.width())),
            std::max(top, std::min(rect.bottom, target_.height()))};
  }

  Surface &target_;
  Rasterizer raster_;
  BackendState state_{};
  u64 nextHandle_ = 1;
  std::unordered_map<u64, std::shared_ptr<Surface>> textures_;
  std::unordered_map<u64, std::shared_ptr<std::vector<u8>>> buffers_;
};

struct D7Data {
  explicit D7Data(Surface &target) : backend(std::make_unique<D3D7Backend>(target)) {}

  std::unique_ptr<Backend> backend;
  BackendKind selectedKind = BackendKind::Software;
  BackendState state{};
  std::array<bool, 8> lightEnabled{};
  std::array<Vec4, 6> clipPlanes{};
  std::array<bool, 6> clipPlaneEnabled{};
  abi::D3DClipStatus clipStatus{};
  void *boundSurface = nullptr;
  void *renderTarget = nullptr;
  void *internalTarget = nullptr;
  std::string backendReason;
  bool vulkanDeviceDetected = false;
};

struct Face {
  const Vtbl *vtbl;
  void *object;
};

struct TextureObject;

struct SurfaceFace {
  const Vtbl *vtbl;
  TextureObject *object;
};

struct D3DObject;
struct DeviceObject;

struct TextureObject {
  static Vtbl vtbl8;
  static Vtbl vtbl9;
  static Vtbl surfaceVtbl8;
  static Vtbl surfaceVtbl9;
  Face face;
  SurfaceFace surfaceFace8;
  SurfaceFace surfaceFace9;
  ULONG refs = 1;
  int version = 0;
  Surface surface;
  std::shared_ptr<TextureObject> keeper;
};

struct BufferObject {
  static Vtbl vtbl7;
  static Vtbl vtbl89;
  Face face;
  ULONG refs = 1;
  DWORD fvf = 0;
  std::vector<u8> bytes;
  u64 backendHandle7 = 0;
  Backend *backend7 = nullptr;
  std::shared_ptr<BufferObject> keeper;
};

struct SavedState7 {
  BackendState backend{};
  Rect viewport{};
  Rect scissor{};
  std::array<Vec4, 6> clipPlanes{};
  std::array<bool, 6> clipPlaneEnabled{};
  abi::D3DClipStatus clipStatus{};
  void *textureSurface = nullptr;
  UINT stride = 0;
};

struct SavedState {
  DWORD states[512];
  DWORD stageStates[16][33];
  DWORD fvf;
  SavedState7 d7;
};

struct DeviceObject {
  static Vtbl vtbl7;
  static Vtbl vtbl8;
  static Vtbl vtbl9;
  Face face;
  ULONG refs = 1;
  int version = 0;
  D3DObject *d3d = nullptr;
  Surface target;
  Rasterizer raster;
  std::shared_ptr<TextureObject> texture;
  std::shared_ptr<BufferObject> stream;
  DWORD states[512] = {};
  DWORD stageStates[16][33] = {};
  DWORD fvf = 0;
  UINT stride = 0;
  Material material;
  abi::D3DLight7 lights[8]{};
  abi::D3DClipStatus clipStatus{};
  std::unordered_map<DWORD, SavedState> stateBlocks;
  DWORD nextStateBlock = 1;
  bool recording = false;
  std::unique_ptr<D7Data> d7;
  DeviceObject() : target(640, 480, PixelFormat::ARGB8888), raster(target) {}
};

struct D3DObject {
  static Vtbl vtbl7;
  static Vtbl vtbl8;
  static Vtbl vtbl9;
  Face face;
  ULONG refs = 1;
  int version = 0;
};

struct StateBlockObject {
  static Vtbl vtbl9;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  SavedState saved{};
};

struct QueryObject {
  static Vtbl vtbl9;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  DWORD type = 0;
  bool issued = false;
};

namespace {

D3DObject *asD3D(void *face) { return static_cast<D3DObject *>(static_cast<Face *>(face)->object); }
DeviceObject *asDevice(void *face) {
  return static_cast<DeviceObject *>(static_cast<Face *>(face)->object);
}
TextureObject *asTexture(void *face) {
  return static_cast<TextureObject *>(static_cast<Face *>(face)->object);
}
TextureObject *asSurface(void *face) {
  return static_cast<SurfaceFace *>(face)->object;
}
BufferObject *asBuffer(void *face) {
  return static_cast<BufferObject *>(static_cast<Face *>(face)->object);
}

StateBlockObject *asStateBlock(void *face) {
  auto *f = static_cast<Face *>(face);
  if (!f || f->vtbl != &StateBlockObject::vtbl9)
    return nullptr;
  return static_cast<StateBlockObject *>(f->object);
}

QueryObject *asQuery(void *face) {
  auto *f = static_cast<Face *>(face);
  if (!f || f->vtbl != &QueryObject::vtbl9)
    return nullptr;
  return static_cast<QueryObject *>(f->object);
}

void captureState(const DeviceObject *device, SavedState &out);
void applyState(DeviceObject *device, const SavedState &in);
void addRefSurfaceFace7(void *face);
void releaseSurfaceFace7(void *face);
void releaseD3D7Resources7(DeviceObject *device);

struct VulkanProbe {
  bool loader = false;
  bool device = false;
  std::string reason;
};

VulkanProbe probeVulkan() {
  VulkanProbe result;
  void *library = dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (!library) {
    result.reason = "Vulkan loader library is not installed";
    return result;
  }
  result.loader = true;
  using CreateInstanceFn = int (*)(const void *, const void *, void **);
  using EnumerateFn = int (*)(void *, u32 *, void **);
  using DestroyInstanceFn = void (*)(void *, void *);
  auto create = reinterpret_cast<CreateInstanceFn>(dlsym(library, "vkCreateInstance"));
  auto enumerate = reinterpret_cast<EnumerateFn>(dlsym(library, "vkEnumeratePhysicalDevices"));
  auto destroy = reinterpret_cast<DestroyInstanceFn>(dlsym(library, "vkDestroyInstance"));
  if (!create || !enumerate || !destroy) {
    result.reason = "Vulkan loader is missing required core entry points";
    dlclose(library);
    return result;
  }
  // Minimal Vulkan 1.0 structs; no Vulkan headers are installed here.
  struct ApplicationInfo {
    u32 sType;
    const void *next;
    const char *applicationName;
    u32 applicationVersion;
    const char *engineName;
    u32 engineVersion;
    u32 apiVersion;
  };
  struct InstanceCreateInfo {
    u32 sType;
    const void *next;
    u32 flags;
    const ApplicationInfo *applicationInfo;
    u32 layerCount;
    const char *const *layers;
    u32 extensionCount;
    const char *const *extensions;
  };
  ApplicationInfo applicationInfo{};
  applicationInfo.apiVersion = 0x400000; // VK_API_VERSION_1_0 (VK_MAKE_VERSION(1,0,0))
  InstanceCreateInfo createInfo{};
  createInfo.sType = 1; // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
  createInfo.applicationInfo = &applicationInfo;
  void *instance = nullptr;
  if (create(&createInfo, nullptr, &instance) != 0 || !instance) {
    result.reason = "vkCreateInstance failed: no compatible Vulkan driver";
    dlclose(library);
    return result;
  }
  u32 count = 0;
  const int status = enumerate(instance, &count, nullptr);
  if (status != 0)
    result.reason = "vkEnumeratePhysicalDevices failed";
  else if (count == 0)
    result.reason = "no Vulkan physical devices are available";
  else {
    result.device = true;
    // Selection and its fallback reason belong to ov::createBestBackend.
    result.reason = nullptr;
  }
  destroy(instance, nullptr);
  dlclose(library);
  return result;
}

void copySurfacePixels(Surface &source, Surface &destination) {
  const int width = std::min(source.width(), destination.width());
  const int height = std::min(source.height(), destination.height());
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      destination.set(x, y, source.get(x, y));
}

void initD3D7(DeviceObject *device) {
  device->d7 = std::make_unique<D7Data>(device->target);
  const VulkanProbe probe = probeVulkan();
  device->d7->vulkanDeviceDetected = probe.device;
  BackendDesc desc{device->target.width(), device->target.height(), device->target.format()};

  BackendKind selected = BackendKind::Software;
  const char *reason = nullptr;
  std::unique_ptr<Backend> chosen = d3d7::testFactory
                                        ? d3d7::testFactory(&selected, &reason, d3d7::testContext)
                                        : createBestBackend(&selected, &reason);
  if (chosen && chosen->initialize(desc) == Status::Ok && chosen->available()) {
    device->d7->backend = std::move(chosen);
    device->d7->selectedKind = selected;
    device->d7->backendReason = reason ? reason : "";
  } else {
    const char *fallback = chosen && chosen->unavailableReason() ? chosen->unavailableReason()
                                                                : "backend factory returned null";
    device->d7->backend = std::make_unique<D3D7Backend>(device->target);
    device->d7->backend->initialize(desc);
    device->d7->selectedKind = BackendKind::Software;
    device->d7->backendReason = *fallback ? fallback
                                          : "selected backend could not initialize; using the "
                                            "local software rasterizer";
  }

  device->d7->state = {};
  device->d7->state.viewport = {0, 0, device->target.width(), device->target.height()};
  device->d7->state.scissor = device->d7->state.viewport;
  // The rasterizer defaults to depth test/write on; mirror that in the backend.
  device->d7->state.depthTest = true;
  device->d7->state.depthWrite = true;
  device->d7->state.filter = TextureFilter::Bilinear;
  device->d7->state.wrap = WrapMode::Repeat;
  device->d7->backend->restoreState(device->d7->state);
}

void pushState7(DeviceObject *device) {
  if (device->d7)
    device->d7->backend->restoreState(device->d7->state);
}

void syncRenderState7(DeviceObject *device, DWORD state, DWORD value) {
  if (!device->d7)
    return;
  BackendState &out = device->d7->state;
  const DWORD *all = device->states;
  switch (state) {
  case abi::D3DRS_ZENABLE:
    out.depthTest = value != 0;
    break;
  case abi::D3DRS_ZWRITEENABLE:
    out.depthWrite = value != 0;
    break;
  case abi::D3DRS_ALPHATESTENABLE:
  case d7state::AlphaRef:
  case 16:
    out.alphaTest = all[abi::D3DRS_ALPHATESTENABLE]
                        ? static_cast<u8>(all[d7state::AlphaRef] ? all[d7state::AlphaRef]
                                                                 : all[16])
                        : 0;
    break;
  case d7state::AlphaBlendEnable:
  case abi::D3DRS_SRCBLEND:
  case abi::D3DRS_DESTBLEND: {
    if (!all[d7state::AlphaBlendEnable]) {
      out.blend = BlendMode::None;
      break;
    }
    const DWORD src = all[abi::D3DRS_SRCBLEND];
    const DWORD dst = all[abi::D3DRS_DESTBLEND];
    out.blend = src == 2 && dst == 1   ? BlendMode::Alpha
                : src == 1 && dst == 1 ? BlendMode::Additive
                : src == 0 && dst == 0 ? BlendMode::None
                                       : BlendMode::Multiply;
    break;
  }
  case abi::D3DRS_CULLMODE:
    out.cull = value == 1   ? CullMode::Clockwise
               : value == 2 ? CullMode::CounterClockwise
                            : CullMode::None;
    break;
  case d7state::FogEnable:
    out.fogEnabled = value != 0;
    break;
  case d7state::FogColor:
    out.fogColor = makeColor(value);
    break;
  case d7state::FogStart:
    std::memcpy(&out.fogStart, &value, sizeof(out.fogStart));
    break;
  case d7state::FogEnd:
    std::memcpy(&out.fogEnd, &value, sizeof(out.fogEnd));
    break;
  case d7state::Ambient:
    out.ambient = makeColor(value);
    break;
  case d7state::Lighting:
    for (size_t i = 0; i < out.lightEnabled.size(); ++i)
      out.lightEnabled[i] = value && device->d7->lightEnabled[i];
    break;
  case 17:
  case 18:
    out.filter = value == d7state::TexturePoint ? TextureFilter::Nearest : TextureFilter::Bilinear;
    break;
  case d7state::TextureAddressU:
    if (value == d7state::TextureWrap)
      out.wrap = WrapMode::Repeat;
    break;
  case d7state::TextureAddressV:
    if (value == d7state::TextureClamp)
      out.wrap = WrapMode::Clamp;
    break;
  default:
    break;
  }
}

void captureState7(const DeviceObject *device, SavedState &out) {
  if (!device->d7)
    return;
  out.d7.backend = device->d7->state;
  out.d7.viewport = device->raster.viewport();
  out.d7.scissor = device->d7->state.scissor;
  out.d7.clipPlanes = device->d7->clipPlanes;
  out.d7.clipPlaneEnabled = device->d7->clipPlaneEnabled;
  out.d7.clipStatus = device->d7->clipStatus;
  out.d7.textureSurface = device->d7->boundSurface;
  out.d7.stride = device->stride;
}

void applyState7(DeviceObject *device, const SavedState &in) {
  if (!device->d7)
    return;
  // D3D7 state blocks restore render state; transforms and lights stay current.
  const BackendState current = device->d7->state;
  device->d7->state = in.d7.backend;
  device->d7->state.world = current.world;
  device->d7->state.view = current.view;
  device->d7->state.projection = current.projection;
  device->d7->state.lights = current.lights;
  device->d7->state.lightEnabled = current.lightEnabled;
  device->raster.setViewport(in.d7.viewport);
  device->raster.setScissor(in.d7.scissor);
  device->d7->clipPlanes = in.d7.clipPlanes;
  device->d7->clipPlaneEnabled = in.d7.clipPlaneEnabled;
  device->d7->clipStatus = in.d7.clipStatus;
  device->stride = in.d7.stride;
  addRefSurfaceFace7(in.d7.textureSurface);
  releaseSurfaceFace7(device->d7->boundSurface);
  device->d7->boundSurface = in.d7.textureSurface;
  pushState7(device);
}

const Guid &d3dIid(int version) {
  return version == 7 ? abi::IID_IDirect3D7 : version == 8 ? abi::IID_IDirect3D8 : abi::IID_IDirect3D9;
}

const Guid &deviceIid(int version) {
  return version == 7 ? IID_IDirect3DDevice7
                      : version == 8 ? abi::IID_IDirect3DDevice8 : abi::IID_IDirect3DDevice9;
}

const Vtbl *textureVtbl(int version) {
  return version == 8 ? &TextureObject::vtbl8 : &TextureObject::vtbl9;
}

ULONG OV_STDCALL d3dAddRef(void *face);
ULONG OV_STDCALL textureAddRef(void *face);
ULONG OV_STDCALL textureRelease(void *face);
ULONG OV_STDCALL stateBlockAddRef(void *face);
ULONG OV_STDCALL queryAddRef(void *face);

HRESULT OV_STDCALL d3dQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  D3DObject *d3d = asD3D(face);
  if (iid == IID_IUnknown || iid == d3dIid(d3d->version))
    *result = &d3d->face;
  if (*result)
    d3dAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL d3dAddRef(void *face) { return ++asD3D(face)->refs; }

ULONG OV_STDCALL d3dRelease(void *face) {
  D3DObject *d3d = asD3D(face);
  const ULONG refs = --d3d->refs;
  if (refs == 0)
    delete d3d;
  return refs;
}

UINT OV_STDCALL d3dAdapterCount(void *) { return 1; }

HRESULT OV_STDCALL d3dDisplayMode(void *, UINT, abi::D3DDisplayMode *mode) {
  if (!mode)
    return E_INVALIDARG;
  *mode = {640, 480, 60, abi::D3DFMT_A8R8G8B8};
  return S_OK;
}

HRESULT OV_STDCALL d3dCheck(void *, UINT, UINT, UINT, UINT, int) { return S_OK; }
HRESULT OV_STDCALL d3dCheckFormat(void *, UINT, UINT, UINT, DWORD, UINT, DWORD) { return S_OK; }

HRESULT OV_STDCALL zeroCaps(void *caps) {
  if (!caps)
    return E_INVALIDARG;
  u32 *size = static_cast<u32 *>(caps);
  const u32 bytes = std::min(*size, 1024u);
  std::memset(caps, 0, bytes);
  *size = bytes;
  return S_OK;
}

HRESULT OV_STDCALL d3dGetCaps(void *, void *, void *, void *caps) { return zeroCaps(caps); }
HRESULT OV_STDCALL deviceGetCaps(void *, void *caps) { return zeroCaps(caps); }

HRESULT OV_STDCALL deviceDisplayMode(void *, abi::D3DDisplayMode *mode) {
  if (!mode)
    return E_INVALIDARG;
  *mode = {640, 480, 60, abi::D3DFMT_A8R8G8B8};
  return S_OK;
}

DeviceObject *makeDevice(int version, D3DObject *d3d, const Vtbl *vtbl) {
  auto *device = new DeviceObject();
  device->version = version;
  device->d3d = d3d;
  device->face = {vtbl, device};
  if (version == 7)
    initD3D7(device);
  d3dAddRef(&d3d->face);
  return device;
}

void releaseDeviceTexture(DeviceObject *device) {
  if (!device->texture)
    return;
  textureRelease(&device->texture->face);
  device->texture.reset();
  device->raster.setTexture(nullptr);
}

HRESULT OV_STDCALL d3dCreateDevice7(void *face, void *, void *, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = &makeDevice(7, asD3D(face), &DeviceObject::vtbl7)->face;
  return S_OK;
}

HRESULT OV_STDCALL d3dCreateDevice89(void *face, UINT, UINT, void *, DWORD,
                                     abi::D3DPresentParameters *pp, void **result) {
  if (!result)
    return E_INVALIDARG;
  D3DObject *d3d = asD3D(face);
  auto *device = makeDevice(d3d->version, d3d,
                            d3d->version == 8 ? &DeviceObject::vtbl8 : &DeviceObject::vtbl9);
  if (pp && pp->backBufferWidth && pp->backBufferHeight) {
    device->target.create(static_cast<int>(pp->backBufferWidth),
                          static_cast<int>(pp->backBufferHeight), PixelFormat::ARGB8888);
    device->raster.resize();
  }
  *result = &device->face;
  return S_OK;
}

ULONG OV_STDCALL deviceAddRef(void *face);

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (iid == IID_IUnknown || iid == deviceIid(device->version))
    *result = &device->face;
  if (*result)
    deviceAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL deviceAddRef(void *face) { return ++asDevice(face)->refs; }

ULONG OV_STDCALL deviceRelease(void *face) {
  DeviceObject *device = asDevice(face);
  const ULONG refs = --device->refs;
  if (refs == 0) {
    D3DObject *d3d = device->d3d;
    releaseDeviceTexture(device);
    releaseD3D7Resources7(device);
    delete device;
    d3dRelease(&d3d->face);
  }
  return refs;
}

HRESULT OV_STDCALL deviceGetD3D(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *result = &device->d3d->face;
  d3dAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL deviceBegin(void *) { return S_OK; }
HRESULT OV_STDCALL deviceEnd(void *) { return S_OK; }

HRESULT OV_STDCALL deviceClear(void *face, DWORD, Rect *, DWORD, DWORD color, float depth, DWORD) {
  asDevice(face)->raster.clear(makeColor(color), depth);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetClipStatus(void *face, const abi::D3DClipStatus *status) {
  if (!status)
    return E_INVALIDARG;
  asDevice(face)->clipStatus = *status;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetClipStatus(void *face, abi::D3DClipStatus *status) {
  if (!status)
    return E_INVALIDARG;
  *status = asDevice(face)->clipStatus;
  return S_OK;
}

TransformState transformState(DWORD state) {
  if (state == abi::D3DTS_VIEW)
    return TransformState::View;
  if (state == abi::D3DTS_PROJECTION)
    return TransformState::Projection;
  return TransformState::World;
}

Color fromColorValue(const abi::D3DColorValue &value) {
  auto channel = [](float component) {
    const float clamped = std::min(1.0f, std::max(0.0f, component));
    return static_cast<u8>(std::lround(clamped * 255.0f));
  };
  return {channel(value.r), channel(value.g), channel(value.b), channel(value.a)};
}

abi::D3DColorValue toColorValue(const Color &color) {
  return {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
}

HRESULT OV_STDCALL deviceSetTransform(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  if (!matrix)
    return E_INVALIDARG;
  Mat4 value{};
  std::memcpy(value.m, matrix->m, sizeof(value.m));
  asDevice(face)->raster.setTransform(transformState(state), value);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetTransform(void *face, DWORD state, abi::D3DMatrix *matrix) {
  if (!matrix)
    return E_INVALIDARG;
  const Mat4 &value = asDevice(face)->raster.transform(transformState(state));
  std::memcpy(matrix->m, value.m, sizeof(value.m));
  return S_OK;
}

HRESULT OV_STDCALL deviceMultiplyTransform(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  if (!matrix)
    return E_INVALIDARG;
  Mat4 value{};
  std::memcpy(value.m, matrix->m, sizeof(value.m));
  DeviceObject *device = asDevice(face);
  const TransformState target = transformState(state);
  // D3D7 multiplies the argument by the current state matrix.
  device->raster.setTransform(target, Mat4::multiply(value, device->raster.transform(target)));
  return S_OK;
}

HRESULT OV_STDCALL deviceSetMaterial(void *face, const abi::D3DMaterial7 *material) {
  if (!material)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  device->material = {fromColorValue(material->ambient), fromColorValue(material->diffuse),
                      fromColorValue(material->specular), fromColorValue(material->emissive),
                      material->power};
  device->raster.setMaterial(device->material);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetMaterial(void *face, abi::D3DMaterial7 *material) {
  if (!material)
    return E_INVALIDARG;
  const Material &value = asDevice(face)->material;
  *material = {toColorValue(value.diffuse), toColorValue(value.ambient),
               toColorValue(value.specular), toColorValue(value.emissive), value.power};
  return S_OK;
}

[[maybe_unused]] HRESULT OV_STDCALL deviceSetLight(void *face, DWORD index,
                                                  const abi::D3DLight7 *light) {
  if (!light)
    return E_INVALIDARG;
  if (index >= 8 || (light->type != abi::D3DLIGHT_POINT &&
                     light->type != abi::D3DLIGHT_DIRECTIONAL))
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  device->lights[index] = *light;
  Light value;
  value.type = light->type == abi::D3DLIGHT_POINT ? LightType::Point : LightType::Directional;
  value.position = {light->position.x, light->position.y, light->position.z, 1};
  value.direction = {light->direction.x, light->direction.y, light->direction.z, 0};
  value.diffuse = fromColorValue(light->diffuse);
  value.specular = fromColorValue(light->specular);
  value.range = light->range;
  value.attenuation0 = light->attenuation0;
  value.attenuation1 = light->attenuation1;
  value.attenuation2 = light->attenuation2;
  device->raster.setLight(static_cast<int>(index), value);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetLight(void *face, DWORD index, abi::D3DLight7 *light) {
  if (!light)
    return E_INVALIDARG;
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  *light = asDevice(face)->lights[index];
  return S_OK;
}

HRESULT OV_STDCALL deviceSetViewport(void *face, const abi::D3DViewport *viewport) {
  if (!viewport)
    return E_INVALIDARG;
  const Rect rect{static_cast<int>(viewport->x), static_cast<int>(viewport->y),
                  static_cast<int>(viewport->x + viewport->width),
                  static_cast<int>(viewport->y + viewport->height)};
  DeviceObject *device = asDevice(face);
  device->raster.setViewport(rect);
  device->raster.setScissor(rect);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetViewport(void *face, abi::D3DViewport *viewport) {
  if (!viewport)
    return E_INVALIDARG;
  const Rect rect = asDevice(face)->raster.viewport();
  *viewport = {static_cast<u32>(rect.left), static_cast<u32>(rect.top),
               static_cast<u32>(rect.right - rect.left), static_cast<u32>(rect.bottom - rect.top),
               0, 1};
  return S_OK;
}

void applyRenderState(DeviceObject *device, DWORD state, DWORD value) {
  switch (state) {
  case abi::D3DRS_ZENABLE:
    device->raster.setDepthTest(value != 0);
    break;
  case abi::D3DRS_ZWRITEENABLE:
    device->raster.setDepthWrite(value != 0);
    break;
  case abi::D3DRS_ALPHATESTENABLE:
    device->raster.setAlphaTest(value ? static_cast<u8>(device->states[abi::D3DRS_ALPHAREF]) : 0);
    break;
  case abi::D3DRS_ALPHAREF:
    if (device->states[abi::D3DRS_ALPHATESTENABLE])
      device->raster.setAlphaTest(static_cast<u8>(value));
    break;
  case abi::D3DRS_CULLMODE:
    device->raster.setCullMode(value == 1 ? CullMode::Clockwise
                               : value == 2 ? CullMode::CounterClockwise
                                            : CullMode::None);
    break;
  case abi::D3DRS_SRCBLEND:
  case abi::D3DRS_DESTBLEND: {
    const DWORD src = device->states[abi::D3DRS_SRCBLEND];
    const DWORD dst = device->states[abi::D3DRS_DESTBLEND];
    if (src == 2 && dst == 1)
      device->raster.setBlendMode(BlendMode::Alpha);
    else if (src == 1 && dst == 1)
      device->raster.setBlendMode(BlendMode::Additive);
    else if (src == 0 && dst == 0)
      device->raster.setBlendMode(BlendMode::None);
    else
      device->raster.setBlendMode(BlendMode::Multiply);
    break;
  }
  default:
    break;
  }
}

HRESULT OV_STDCALL deviceSetRenderState(void *face, DWORD state, DWORD value) {
  DeviceObject *device = asDevice(face);
  if (state < 512)
    device->states[state] = value;
  applyRenderState(device, state, value);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetRenderState(void *face, DWORD state, DWORD *value) {
  if (!value)
    return E_INVALIDARG;
  *value = state < 512 ? asDevice(face)->states[state] : 0;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetTexture(void *face, DWORD stage, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (stage != 0)
    return E_FAIL;
  DeviceObject *device = asDevice(face);
  if (!device->texture)
    return E_FAIL;
  *result = &device->texture->face;
  textureAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTexture(void *face, DWORD stage, void *texture) {
  if (stage != 0)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  if (device->version == 7)
    return S_OK;
  std::shared_ptr<TextureObject> next;
  if (texture) {
    next = std::static_pointer_cast<TextureObject>(asTexture(texture)->keeper);
    textureAddRef(texture);
  }
  releaseDeviceTexture(device);
  if (next) {
    device->texture = std::move(next);
    device->raster.setTexture(&device->texture->surface);
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetFVF(void *face, DWORD fvf) {
  asDevice(face)->fvf = fvf;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetFVF(void *face, DWORD *fvf) {
  if (!fvf)
    return E_INVALIDARG;
  *fvf = asDevice(face)->fvf;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTextureStageState(void *face, DWORD stage, DWORD state, DWORD value) {
  DeviceObject *device = asDevice(face);
  if (stage < 16 && state <= (device->version == 9 ? abi::D3DTSS_CONSTANT : 31u))
    device->stageStates[stage][state] = value;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetTextureStageState(void *face, DWORD stage, DWORD state, DWORD *value) {
  if (!value)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *value = stage < 16 && state <= (device->version == 9 ? abi::D3DTSS_CONSTANT : 31u)
               ? device->stageStates[stage][state]
               : 0;
  return S_OK;
}

// ---------------------------------------------------------------------------
// IDirect3DDevice7 surface. Every state setter mirrors the D3D7 value into a
// BackendState and re-applies it; every draw goes through Backend::draw.
// ---------------------------------------------------------------------------

struct SurfaceView7 {
  int width = 0;
  int height = 0;
  int pitch = 0;
  const u8 *bits = nullptr;
  PixelFormat format = PixelFormat::ARGB8888;
};

bool describeSurface7(void *face, SurfaceView7 &out) {
  if (!face)
    return false;
  using GetDesc = HRESULT (*)(void *, abi::SurfaceDesc2 *);
  auto **table = reinterpret_cast<Fn **>(face);
  const auto getDesc = reinterpret_cast<GetDesc>((*table)[22]);
  abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  if (!getDesc || getDesc(face, &desc) != S_OK || !desc.width || !desc.height || !desc.surface ||
      desc.pitch <= 0)
    return false;
  out.width = static_cast<int>(desc.width);
  out.height = static_cast<int>(desc.height);
  out.pitch = static_cast<int>(desc.pitch);
  out.bits = static_cast<const u8 *>(desc.surface);
  if (desc.pixelFormat.bitCount == 32)
    out.format = PixelFormat::ARGB8888;
  else if (desc.pixelFormat.bitCount == 16 && desc.pixelFormat.rMask == 0xf800)
    out.format = PixelFormat::RGB565;
  else
    return false;
  return true;
}

void releaseSurfaceFace7(void *face) {
  if (!face)
    return;
  using Release = ULONG (*)(void *);
  auto **table = reinterpret_cast<Fn **>(face);
  const auto release = reinterpret_cast<Release>((*table)[2]);
  if (release)
    release(face);
}

void addRefSurfaceFace7(void *face) {
  if (!face)
    return;
  using AddRef = ULONG (*)(void *);
  auto **table = reinterpret_cast<Fn **>(face);
  const auto addRef = reinterpret_cast<AddRef>((*table)[1]);
  if (addRef)
    addRef(face);
}

void releaseD3D7Resources7(DeviceObject *device) {
  if (!device->d7)
    return;
  if (device->d7->renderTarget != device->d7->internalTarget)
    releaseSurfaceFace7(device->d7->renderTarget);
  releaseSurfaceFace7(device->d7->internalTarget);
  releaseSurfaceFace7(device->d7->boundSurface);
  device->d7->renderTarget = nullptr;
  device->d7->internalTarget = nullptr;
  device->d7->boundSurface = nullptr;
}

void combineAmbient7(DeviceObject *device) {
  const Color base = makeColor(device->states[d7state::Ambient]);
  int r = base.r;
  int g = base.g;
  int b = base.b;
  for (size_t i = 0; i < 8; ++i) {
    if (!device->d7->lightEnabled[i])
      continue;
    const Color light = fromColorValue(device->lights[i].ambient);
    r += light.r;
    g += light.g;
    b += light.b;
  }
  device->d7->state.ambient = {static_cast<u8>(std::min(255, r)),
                               static_cast<u8>(std::min(255, g)),
                               static_cast<u8>(std::min(255, b)), 255};
}

HRESULT OV_STDCALL deviceClear7(void *face, DWORD count, Rect *rects, DWORD flags, DWORD color,
                                float depth, DWORD) {
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return deviceClear(face, count, rects, flags, color, depth, 0);
  if (count && !rects)
    return E_INVALIDARG;
  const Rect saved = device->d7->state.scissor;
  if (flags & 1) {
    const DWORD areas = count ? count : 1;
    for (DWORD i = 0; i < areas; ++i) {
      const Rect rect = count ? rects[i]
                              : Rect{0, 0, device->target.width(), device->target.height()};
      device->d7->state.scissor = rect;
      pushState7(device);
      device->d7->backend->clear(makeColor(color), 2.0f);
    }
  }
  if (flags & 2) {
    device->raster.resize();
    pushState7(device);
  }
  device->d7->state.scissor = saved;
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTransform7(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  const HRESULT hr = deviceSetTransform(face, state, matrix);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return hr;
  const TransformState target = transformState(state);
  device->d7->state.world = device->raster.transform(TransformState::World);
  device->d7->state.view = device->raster.transform(TransformState::View);
  device->d7->state.projection = device->raster.transform(TransformState::Projection);
  (void)target;
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceMultiplyTransform7(void *face, DWORD state,
                                             const abi::D3DMatrix *matrix) {
  const HRESULT hr = deviceMultiplyTransform(face, state, matrix);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return hr;
  device->d7->state.world = device->raster.transform(TransformState::World);
  device->d7->state.view = device->raster.transform(TransformState::View);
  device->d7->state.projection = device->raster.transform(TransformState::Projection);
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetViewport7(void *face, const abi::D3DViewport *viewport) {
  const HRESULT hr = deviceSetViewport(face, viewport);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return hr;
  const Rect rect = device->raster.viewport();
  device->d7->state.viewport = rect;
  device->d7->state.scissor = rect;
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetMaterial7(void *face, const abi::D3DMaterial7 *material) {
  const HRESULT hr = deviceSetMaterial(face, material);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  if (device->d7) {
    device->d7->state.material = device->material;
    pushState7(device);
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetLight7(void *face, DWORD index, const abi::D3DLight7 *light) {
  if (!light)
    return E_INVALIDARG;
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  const u32 type = light->type;
  if (type != d7state::LightPoint && type != d7state::LightDirectional &&
      type != d7state::LightParallelPoint)
    return abi::D3DERR_INVALIDCALL; // spot lights: see FEATURE_MATRIX_D3D7.md
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return E_NOTIMPL;
  device->lights[index] = *light;
  device->d7->lightEnabled[index] = true;
  Light value;
  value.type = type == d7state::LightPoint ? LightType::Point : LightType::Directional;
  value.position = {light->position.x, light->position.y, light->position.z, 1};
  value.direction = {light->direction.x, light->direction.y, light->direction.z, 0};
  value.diffuse = fromColorValue(light->diffuse);
  value.specular = fromColorValue(light->specular);
  value.range = light->range;
  value.attenuation0 = light->attenuation0;
  value.attenuation1 = light->attenuation1;
  value.attenuation2 = light->attenuation2;
  device->d7->state.lights[index] = value;
  const bool lighting = device->states[d7state::Lighting] != 0;
  device->d7->state.lightEnabled[index] = lighting;
  combineAmbient7(device);
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceLightEnable7(void *face, DWORD index, BOOL enable) {
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return E_NOTIMPL;
  device->d7->lightEnabled[index] = enable != 0;
  device->d7->state.lightEnabled[index] =
      enable && device->states[d7state::Lighting] != 0;
  combineAmbient7(device);
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetLightEnable7(void *face, DWORD index, BOOL *enable) {
  if (!enable)
    return E_INVALIDARG;
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  *enable = asDevice(face)->d7->lightEnabled[index] ? 1 : 0;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetRenderState7(void *face, DWORD state, DWORD value) {
  const HRESULT hr = deviceSetRenderState(face, state, value);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  syncRenderState7(device, state, value);
  if (device->d7) {
    combineAmbient7(device);
    pushState7(device);
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTextureStageState7(void *face, DWORD stage, DWORD state, DWORD value) {
  const HRESULT hr = deviceSetTextureStageState(face, stage, state, value);
  if (FAILED(hr))
    return hr;
  DeviceObject *device = asDevice(face);
  if (!device->d7 || stage != 0)
    return hr;
  switch (state) {
  case d7state::TextureAddress:
    device->d7->state.wrap =
        value == d7state::TextureWrap ? WrapMode::Repeat : WrapMode::Clamp;
    break;
  case d7state::TextureAddressU:
    if (value == d7state::TextureWrap)
      device->d7->state.wrap = WrapMode::Repeat;
    break;
  case d7state::TextureAddressV:
    if (value == d7state::TextureClamp)
      device->d7->state.wrap = WrapMode::Clamp;
    break;
  case d7state::MagFilter:
  case d7state::MinFilter:
    device->d7->state.filter =
        value == d7state::TexturePoint ? TextureFilter::Nearest : TextureFilter::Bilinear;
    break;
  default:
    break;
  }
  pushState7(device);
  return S_OK;
}

std::vector<u8> readSurfacePixels7(const SurfaceView7 &view) {
  std::vector<u8> pixels(static_cast<size_t>(view.width) * view.height * 4);
  for (int y = 0; y < view.height; ++y) {
    const u8 *row = view.bits + static_cast<size_t>(y) * view.pitch;
    if (view.format == PixelFormat::ARGB8888) {
      std::memcpy(pixels.data() + static_cast<size_t>(y) * view.width * 4, row,
                  static_cast<size_t>(view.width) * 4);
    } else {
      for (int x = 0; x < view.width; ++x) {
        u16 value = 0;
        std::memcpy(&value, row + x * 2, sizeof(value));
        const u32 argb = 0xff000000u | ((value & 0xf800u) << 8) | ((value & 0x07e0u) << 5) |
                         ((value & 0x001fu) << 3);
        std::memcpy(pixels.data() + (static_cast<size_t>(y) * view.width + x) * 4, &argb,
                    sizeof(argb));
      }
    }
  }
  return pixels;
}

HRESULT OV_STDCALL deviceSetTexture7(void *face, DWORD stage, void *texture) {
  if (stage != 0)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return deviceSetTexture(face, stage, texture);
  SurfaceView7 view{};
  if (texture && !describeSurface7(texture, view))
    return abi::D3DERR_INVALIDCALL;
  BackendState &state = device->d7->state;
  if (texture) {
    const std::vector<u8> pixels = readSurfacePixels7(view);
    if (state.texture &&
        device->d7->backend->updateTexture(state.texture, view.width, view.height,
                                           pixels.data()) != Status::Ok) {
      state.texture = 0;
    }
    if (!state.texture) {
      device->d7->backend->createTexture(view.width, view.height, PixelFormat::ARGB8888,
                                         pixels.data(), &state.texture);
    }
    addRefSurfaceFace7(texture);
  } else {
    state.texture = 0;
  }
  releaseSurfaceFace7(device->d7->boundSurface);
  device->d7->boundSurface = texture;
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetTexture7(void *face, DWORD stage, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (stage != 0 || !device->d7 || !device->d7->boundSurface)
    return E_FAIL;
  *result = device->d7->boundSurface;
  addRefSurfaceFace7(*result);
  return S_OK;
}

HRESULT OV_STDCALL deviceComputeSphereVisibility7(void *face, void *centers, void *radii,
                                                  DWORD count, DWORD flags, DWORD *results) {
  if (!centers || !radii || !count || !results || (flags & ~3u))
    return E_NOTIMPL; // see FEATURE_MATRIX_D3D7.md for the supported subset
  DeviceObject *device = asDevice(face);
  const Mat4 matrix = device->raster.combinedTransform();
  const auto *points = static_cast<const abi::D3DVector *>(centers);
  const auto *radius = static_cast<const float *>(radii);
  for (DWORD i = 0; i < count; ++i) {
    const Vec4 c = matrix.transform({points[i].x, points[i].y, points[i].z, 1});
    const float r = std::max(0.0f, radius[i]);
    DWORD value = 0;
    auto plane = [&](float coordinate, float w, DWORD intersect, DWORD outside, bool upper) {
      if (w <= 0)
        value |= outside;
      else if (upper ? coordinate - r > w : coordinate + r < -w)
        value |= outside;
      else if (upper ? coordinate + r > w : coordinate - r < -w)
        value |= intersect;
    };
    plane(c.x, c.w, d7state::VisIntersectRight, d7state::VisOutsideRight, true);
    plane(-c.x, c.w, d7state::VisIntersectLeft, d7state::VisOutsideLeft, true);
    plane(c.y, c.w, d7state::VisIntersectTop, d7state::VisOutsideTop, true);
    plane(-c.y, c.w, d7state::VisIntersectBottom, d7state::VisOutsideBottom, true);
    plane(c.z, c.w, d7state::VisIntersectFar, d7state::VisOutsideFar, true);
    plane(-c.z, c.w, d7state::VisIntersectNear, d7state::VisOutsideNear, true);
    results[i] = value;
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetClipPlane7(void *face, DWORD index, float *equation) {
  if (!equation || index >= 6)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  Vec4 &plane = device->d7->clipPlanes[index];
  float *components = &plane.x;
  for (int i = 0; i < 4; ++i)
    components[i] = equation[i];
  return S_OK;
}

HRESULT OV_STDCALL deviceGetClipPlane7(void *face, DWORD index, float *equation) {
  if (!equation || index >= 6)
    return abi::D3DERR_INVALIDCALL;
  const Vec4 &plane = asDevice(face)->d7->clipPlanes[index];
  const float *components = &plane.x;
  for (int i = 0; i < 4; ++i)
    equation[i] = components[i];
  return S_OK;
}

HRESULT OV_STDCALL deviceValidateDevice7(void *face, DWORD *passes) {
  (void)face;
  if (!passes)
    return E_INVALIDARG;
  *passes = 1;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetInfo7(void *face, DWORD id, void *info, DWORD size) {
  (void)face;
  if (!info || size < sizeof(DWORD))
    return E_INVALIDARG;
  DWORD value = 0;
  switch (id) {
  case 0: // D3DINFO_MAXTEXTUREFORMATS
    value = 2;
    break;
  case 1: // D3DINFO_MAXTEXTURESTAGES
    value = 1;
    break;
  default:
    return E_NOTIMPL;
  }
  std::memcpy(info, &value, sizeof(value));
  return S_OK;
}

HRESULT OV_STDCALL deviceBeginStateBlock(void *face);
HRESULT OV_STDCALL deviceEndStateBlock(void *face, DWORD *handle);
HRESULT OV_STDCALL deviceCreateStateBlock(void *face, DWORD type, DWORD *handle);
HRESULT OV_STDCALL deviceApplyStateBlock(void *face, DWORD handle);
HRESULT OV_STDCALL deviceCaptureStateBlock(void *face, DWORD handle);

HRESULT OV_STDCALL deviceBeginStateBlock7(void *face) { return deviceBeginStateBlock(face); }

HRESULT OV_STDCALL deviceEndStateBlock7(void *face, DWORD *handle) {
  const HRESULT hr = deviceEndStateBlock(face, handle);
  if (SUCCEEDED(hr) && handle && *handle) {
    DeviceObject *device = asDevice(face);
    captureState7(device, device->stateBlocks[*handle]);
  }
  return hr;
}

HRESULT OV_STDCALL deviceCreateStateBlock7(void *face, DWORD type, DWORD *handle) {
  const HRESULT hr = deviceCreateStateBlock(face, type, handle);
  if (SUCCEEDED(hr) && handle && *handle) {
    DeviceObject *device = asDevice(face);
    captureState7(device, device->stateBlocks[*handle]);
  }
  return hr;
}

HRESULT OV_STDCALL deviceApplyStateBlock7(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  const auto it = device->stateBlocks.find(handle);
  if (it == device->stateBlocks.end())
    return deviceApplyStateBlock(face, handle);
  const HRESULT hr = deviceApplyStateBlock(face, handle);
  if (FAILED(hr))
    return hr;
  applyState7(device, it->second);
  return S_OK;
}

HRESULT OV_STDCALL deviceCaptureStateBlock7(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  const auto it = device->stateBlocks.find(handle);
  if (it == device->stateBlocks.end())
    return deviceCaptureStateBlock(face, handle);
  const HRESULT hr = deviceCaptureStateBlock(face, handle);
  if (FAILED(hr))
    return hr;
  captureState7(device, it->second);
  return S_OK;
}

void captureState(const DeviceObject *device, SavedState &out) {
  std::memcpy(out.states, device->states, sizeof(out.states));
  std::memcpy(out.stageStates, device->stageStates, sizeof(out.stageStates));
  out.fvf = device->fvf;
}

void applyState(DeviceObject *device, const SavedState &in) {
  std::memcpy(device->states, in.states, sizeof(device->states));
  std::memcpy(device->stageStates, in.stageStates, sizeof(device->stageStates));
  device->fvf = in.fvf;
}

HRESULT stateBlockArgError(const DeviceObject *device, HRESULT d3d7Error) {
  return device->version == 8 ? abi::D3DERR_INVALIDCALL : d3d7Error;
}

HRESULT OV_STDCALL deviceBeginStateBlock(void *face) {
  DeviceObject *device = asDevice(face);
  if (device->version == 8 && device->recording)
    return abi::D3DERR_INVALIDCALL;
  device->recording = true;
  return S_OK;
}

HRESULT OV_STDCALL deviceEndStateBlock(void *face, DWORD *handle) {
  DeviceObject *device = asDevice(face);
  if (!handle)
    return stateBlockArgError(device, E_INVALIDARG);
  *handle = 0;
  if (!device->recording)
    return stateBlockArgError(device, E_FAIL);
  const DWORD id = device->nextStateBlock++;
  captureState(device, device->stateBlocks[id]);
  device->recording = false;
  *handle = id;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateStateBlock(void *face, DWORD type, DWORD *handle) {
  DeviceObject *device = asDevice(face);
  if (!handle)
    return stateBlockArgError(device, E_INVALIDARG);
  if (device->version == 8 &&
      (type != abi::D3DSBT_ALL && type != abi::D3DSBT_PIXELSTATE &&
       type != abi::D3DSBT_VERTEXSTATE))
    return abi::D3DERR_INVALIDCALL;
  if (device->version == 8 && device->recording)
    return abi::D3DERR_INVALIDCALL;
  const DWORD id = device->nextStateBlock++;
  captureState(device, device->stateBlocks[id]);
  *handle = id;
  return S_OK;
}

HRESULT OV_STDCALL deviceApplyStateBlock(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  if (device->version == 8 && handle == 0)
    return S_OK;
  if (device->version == 8 && device->recording)
    return abi::D3DERR_INVALIDCALL;
  const auto it = device->stateBlocks.find(handle);
  if (it == device->stateBlocks.end())
    return stateBlockArgError(device, E_INVALIDARG);
  applyState(device, it->second);
  return S_OK;
}

HRESULT OV_STDCALL deviceCaptureStateBlock(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  if (device->version == 8 && device->recording)
    return abi::D3DERR_INVALIDCALL;
  const auto it = device->stateBlocks.find(handle);
  if (it == device->stateBlocks.end())
    return stateBlockArgError(device, E_INVALIDARG);
  captureState(device, it->second);
  return S_OK;
}

HRESULT OV_STDCALL deviceDeleteStateBlock(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  return device->stateBlocks.erase(handle) ? S_OK : stateBlockArgError(device, E_INVALIDARG);
}

StateBlockObject *makeStateBlock(DeviceObject *device) {
  auto *block = new StateBlockObject();
  block->device = device;
  deviceAddRef(&device->face);
  captureState(device, block->saved);
  block->face = {&StateBlockObject::vtbl9, block};
  return block;
}

HRESULT OV_STDCALL deviceCreateStateBlock9(void *face, DWORD, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = &makeStateBlock(asDevice(face))->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceBeginStateBlock9(void *face) { return deviceBeginStateBlock(face); }

HRESULT OV_STDCALL deviceEndStateBlock9(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (!device->recording)
    return abi::D3DERR_INVALIDCALL;
  device->recording = false;
  *result = &makeStateBlock(device)->face;
  return S_OK;
}

HRESULT OV_STDCALL stateBlockQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return E_INVALIDARG;
  if (iid == IID_IUnknown || iid == abi::IID_IDirect3DStateBlock9)
    *result = &block->face;
  if (*result)
    stateBlockAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL stateBlockAddRef(void *face) {
  StateBlockObject *block = asStateBlock(face);
  return block ? ++block->refs : 0;
}

ULONG OV_STDCALL stateBlockRelease(void *face) {
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return 0;
  const ULONG refs = --block->refs;
  if (refs == 0) {
    DeviceObject *device = block->device;
    delete block;
    deviceRelease(&device->face);
  }
  return refs;
}

HRESULT OV_STDCALL stateBlockGetDevice(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return E_INVALIDARG;
  *result = &block->device->face;
  deviceAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL stateBlockCapture(void *face) {
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return E_INVALIDARG;
  captureState(block->device, block->saved);
  return S_OK;
}

HRESULT OV_STDCALL stateBlockApply(void *face) {
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return E_INVALIDARG;
  applyState(block->device, block->saved);
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateQuery9(void *face, DWORD type, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  auto *query = new QueryObject();
  query->device = device;
  query->type = type;
  deviceAddRef(&device->face);
  query->face = {&QueryObject::vtbl9, query};
  *result = &query->face;
  return S_OK;
}

HRESULT OV_STDCALL queryQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  QueryObject *query = asQuery(face);
  if (!query)
    return E_INVALIDARG;
  if (iid == IID_IUnknown || iid == abi::IID_IDirect3DQuery9)
    *result = &query->face;
  if (*result)
    queryAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL queryAddRef(void *face) {
  QueryObject *query = asQuery(face);
  return query ? ++query->refs : 0;
}

ULONG OV_STDCALL queryRelease(void *face) {
  QueryObject *query = asQuery(face);
  if (!query)
    return 0;
  const ULONG refs = --query->refs;
  if (refs == 0) {
    DeviceObject *device = query->device;
    delete query;
    deviceRelease(&device->face);
  }
  return refs;
}

HRESULT OV_STDCALL queryGetDevice(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  QueryObject *query = asQuery(face);
  if (!query)
    return E_INVALIDARG;
  *result = &query->device->face;
  deviceAddRef(*result);
  return S_OK;
}

DWORD OV_STDCALL queryGetType(void *face) {
  QueryObject *query = asQuery(face);
  return query ? query->type : 0;
}

DWORD OV_STDCALL queryGetDataSize(void *face) {
  QueryObject *query = asQuery(face);
  return query ? sizeof(DWORD) : 0;
}

HRESULT OV_STDCALL queryIssue(void *face, DWORD) {
  QueryObject *query = asQuery(face);
  if (!query)
    return E_INVALIDARG;
  query->issued = true;
  return S_OK;
}

HRESULT OV_STDCALL queryGetData(void *face, void *data, DWORD size, DWORD) {
  QueryObject *query = asQuery(face);
  if (!query || !data || size < sizeof(DWORD))
    return E_INVALIDARG;
  if (!query->issued)
    return S_FALSE;
  std::memset(data, 0, sizeof(DWORD));
  return S_OK;
}

HRESULT setStreamSource(void *face, void *stream, UINT stride) {
  DeviceObject *device = asDevice(face);
  device->stream.reset();
  device->stride = stride;
  if (stream) {
    device->stream = std::static_pointer_cast<BufferObject>(asBuffer(stream)->keeper);
    device->fvf = device->stream->fvf;
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetStreamSource(void *face, UINT, void *stream, UINT stride) {
  return setStreamSource(face, stream, stride);
}

HRESULT OV_STDCALL deviceSetStreamSource9(void *face, UINT, void *stream, UINT, UINT stride) {
  return setStreamSource(face, stream, stride);
}

size_t fvfStride(DWORD fvf);

bool vertexRangeValid(const u8 *data, size_t stride, size_t count, DWORD fvf, size_t available) {
  if (!data || count == 0)
    return false;
  const size_t required = fvfStride(fvf);
  if (required == 0)
    return false;
  const size_t step = stride ? stride : required;
  if (step < required || count > std::numeric_limits<size_t>::max() / step)
    return false;
  return count * step <= available;
}

size_t fvfStride(DWORD fvf) {
  size_t stride = 0;
  if (fvf & (abi::D3DFVF_XYZ | abi::D3DFVF_XYZRHW))
    stride += 12;
  if (fvf & abi::D3DFVF_XYZRHW)
    stride += 4;
  if (fvf & abi::D3DFVF_NORMAL)
    stride += 12;
  if (fvf & abi::D3DFVF_DIFFUSE)
    stride += 4;
  if (fvf & abi::D3DFVF_SPECULAR)
    stride += 4;
  return stride + ((fvf >> 8) & 7) * 8;
}

Vertex decodeFvfVertex(const u8 *p, DWORD fvf) {
  Vertex v;
  size_t offset = 0;
  auto load = [&](float &dst) {
    std::memcpy(&dst, p + offset, sizeof(dst));
    offset += sizeof(dst);
  };
  if (fvf & (abi::D3DFVF_XYZ | abi::D3DFVF_XYZRHW)) {
    load(v.position.x);
    load(v.position.y);
    load(v.position.z);
  }
  if (fvf & abi::D3DFVF_XYZRHW)
    load(v.position.w);
  if (fvf & abi::D3DFVF_NORMAL) {
    load(v.normal.x);
    load(v.normal.y);
    load(v.normal.z);
  }
  if (fvf & abi::D3DFVF_DIFFUSE) {
    u32 color = 0;
    std::memcpy(&color, p + offset, sizeof(color));
    offset += sizeof(color);
    v.diffuse = makeColor(color);
  }
  if (fvf & abi::D3DFVF_SPECULAR)
    offset += 4;
  if ((fvf >> 8) & 7) {
    std::memcpy(&v.u, p + offset, sizeof(v.u));
    offset += sizeof(v.u);
    std::memcpy(&v.v, p + offset, sizeof(v.v));
  }
  return v;
}

BackendVertex toBackendVertex(const Vertex &v) {
  return {v.position, v.normal, v.diffuse, v.u, v.v};
}

bool backendPrimitive(DWORD type, BackendPrimitive &out) {
  switch (type) {
  case abi::D3DPT_POINTLIST:
    out = BackendPrimitive::PointList;
    return true;
  case abi::D3DPT_LINELIST:
    out = BackendPrimitive::LineList;
    return true;
  case abi::D3DPT_LINESTRIP:
    // The backend has no strip primitive; drawBackend7 expands it into pairs.
    out = BackendPrimitive::LineList;
    return true;
  case abi::D3DPT_TRIANGLELIST:
    out = BackendPrimitive::TriangleList;
    return true;
  case abi::D3DPT_TRIANGLESTRIP:
    out = BackendPrimitive::TriangleStrip;
    return true;
  case abi::D3DPT_TRIANGLEFAN:
    out = BackendPrimitive::TriangleFan;
    return true;
  default:
    return false;
  }
}

// The backend enum has no line-strip, so expand it into LineList pairs.
bool drawBackend7(Backend *backend, DWORD primitiveType, const BackendVertex *vertices,
                  size_t count, u64 buffer, const u32 *indices, size_t indexCount) {
  BackendPrimitive primitive;
  if (!backendPrimitive(primitiveType, primitive) || !backend)
    return false;
  if (primitiveType != abi::D3DPT_LINESTRIP)
    return backend->draw(primitive, vertices, count, buffer, indices, indexCount) == Status::Ok;
  std::vector<u32> pairs;
  if (indices && indexCount) {
    pairs.reserve((indexCount - 1) * 2);
    for (size_t i = 1; i < indexCount; ++i) {
      pairs.push_back(indices[i - 1]);
      pairs.push_back(indices[i]);
    }
  } else if (buffer && count > 1) {
    pairs.reserve((count - 1) * 2);
    for (size_t i = 1; i < count; ++i) {
      pairs.push_back(static_cast<u32>(i - 1));
      pairs.push_back(static_cast<u32>(i));
    }
  }
  if (!pairs.empty())
    return backend->draw(primitive, vertices, count, buffer, pairs.data(), pairs.size()) ==
           Status::Ok;
  if (buffer || !vertices || count < 2)
    return true;
  std::vector<BackendVertex> expanded;
  expanded.reserve((count - 1) * 2);
  for (size_t i = 1; i < count; ++i) {
    expanded.push_back(vertices[i - 1]);
    expanded.push_back(vertices[i]);
  }
  return backend->draw(primitive, expanded.data(), expanded.size(), 0, nullptr, 0) == Status::Ok;
}

std::vector<BackendVertex> decodeFvfBackend(const u8 *data, size_t stride, DWORD fvf,
                                             size_t count) {
  const size_t step = stride ? stride : fvfStride(fvf);
  std::vector<BackendVertex> vertices;
  vertices.reserve(count);
  for (size_t i = 0; i < count; ++i)
    vertices.push_back(toBackendVertex(decodeFvfVertex(data + i * step, fvf)));
  return vertices;
}

bool drawVertices7(DeviceObject *device, const u8 *data, size_t stride, DWORD primitiveType,
                   size_t count, DWORD fvf, size_t available, const u32 *indices = nullptr,
                   size_t indexCount = 0) {
  if (!device || !device->d7 || !vertexRangeValid(data, stride, count, fvf, available))
    return false;
  const auto vertices = decodeFvfBackend(data, stride, fvf, count);
  return drawBackend7(device->d7->backend.get(), primitiveType, vertices.data(), vertices.size(),
                      0, indices, indexCount);
}

u64 ensureBackendBuffer7(DeviceObject *device, BufferObject *buffer) {
  if (!device->d7 || !buffer)
    return 0;
  const size_t stride = fvfStride(buffer->fvf);
  if (!stride || buffer->bytes.size() % stride)
    return 0;
  const auto decoded =
      decodeFvfBackend(buffer->bytes.data(), stride, buffer->fvf, buffer->bytes.size() / stride);
  if (decoded.empty())
    return 0;
  const size_t bytes = decoded.size() * sizeof(BackendVertex);
  if (!buffer->backendHandle7 || buffer->backend7 != device->d7->backend.get()) {
    if (buffer->backendHandle7 && buffer->backend7)
      buffer->backend7->destroyResource(buffer->backendHandle7);
    buffer->backendHandle7 = 0;
    buffer->backend7 = device->d7->backend.get();
    if (device->d7->backend->createBuffer(nullptr, bytes, &buffer->backendHandle7) != Status::Ok)
      return 0;
  }
  if (device->d7->backend->updateBuffer(buffer->backendHandle7, decoded.data(), bytes) !=
      Status::Ok)
    return 0;
  return buffer->backendHandle7;
}

bool drawVerticesFromBuffer7(DeviceObject *device, DWORD primitiveType, BufferObject *buffer,
                             const u16 *indices, DWORD indexCount, DWORD startVertex) {
  BackendPrimitive primitive;
  if (!backendPrimitive(primitiveType, primitive) || !device || !device->d7)
    return false;
  const u64 handle = ensureBackendBuffer7(device, buffer);
  if (!handle)
    return false;
  std::vector<u32> wide;
  const u32 *wideIndices = nullptr;
  if (indices && indexCount) {
    wide.reserve(indexCount);
    for (DWORD i = 0; i < indexCount; ++i)
      wide.push_back(indices[i] + startVertex);
    wideIndices = wide.data();
  }
  const size_t vertexCount = buffer->bytes.size() / fvfStride(buffer->fvf);
  return drawBackend7(device->d7->backend.get(), primitiveType, nullptr, vertexCount, handle,
                      wideIndices, indexCount);
}

bool drawVertices(DeviceObject *device, const u8 *data, size_t stride, DWORD primitiveType,
                   size_t count, DWORD fvf, size_t available) {
  if (!vertexRangeValid(data, stride, count, fvf, available))
    return false;
  const size_t step = stride ? stride : fvfStride(fvf);
  std::vector<Vertex> vertices;
  vertices.reserve(count);
  for (size_t i = 0; i < count; ++i)
    vertices.push_back(decodeFvfVertex(data + i * step, fvf));
  if (primitiveType == abi::D3DPT_POINTLIST || primitiveType == abi::D3DPT_LINELIST ||
      primitiveType == abi::D3DPT_LINESTRIP)
    device->raster.drawLines(vertices.data(), vertices.size());
  else
    device->raster.drawTriangles(vertices.data(), vertices.size());
  return true;
}

HRESULT OV_STDCALL deviceDrawPrimitive7(void *face, DWORD primitiveType, DWORD fvf, void *vertices,
                                         DWORD count, DWORD) {
  DeviceObject *device = asDevice(face);
  if (!vertices || !count || fvfStride(fvf) == 0)
    return abi::D3DERR_INVALIDCALL;
  const u8 *data = static_cast<const u8 *>(vertices);
  size_t available = std::numeric_limits<size_t>::max();
  if (device->stream) {
    const auto address = reinterpret_cast<uintptr_t>(vertices);
    if (address >= device->stream->bytes.size())
      return abi::D3DERR_INVALIDCALL;
    data = device->stream->bytes.data() + address;
    available = device->stream->bytes.size() - address;
  }
  return drawVertices7(device, data, 0, primitiveType, count, fvf, available)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitive7(void *face, DWORD primitiveType, DWORD fvf,
                                               void *vertices, DWORD count, u16 *indices,
                                               DWORD indexCount, DWORD) {
  DeviceObject *device = asDevice(face);
  if (!vertices || !indices || !indexCount || fvfStride(fvf) == 0)
    return abi::D3DERR_INVALIDCALL;
  const u8 *data = static_cast<const u8 *>(vertices);
  size_t available = std::numeric_limits<size_t>::max();
  if (device->stream) {
    const auto address = reinterpret_cast<uintptr_t>(vertices);
    if (address >= device->stream->bytes.size())
      return abi::D3DERR_INVALIDCALL;
    data = device->stream->bytes.data() + address;
    available = device->stream->bytes.size() - address;
  }
  std::vector<u32> wide;
  wide.reserve(indexCount);
  for (DWORD i = 0; i < indexCount; ++i) {
    if (indices[i] >= count)
      return abi::D3DERR_INVALIDCALL;
    wide.push_back(indices[i]);
  }
  return drawVertices7(device, data, 0, primitiveType, count, fvf, available, wide.data(),
                       indexCount)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawPrimitiveVB(void *face, DWORD primitiveType, void *vbFace,
                                         DWORD startVertex, DWORD count, DWORD) {
  if (!vbFace || !count)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  BufferObject *buffer = asBuffer(vbFace);
  const size_t stride = fvfStride(buffer->fvf);
  if (stride == 0 || startVertex > buffer->bytes.size() / stride)
    return abi::D3DERR_INVALIDCALL;
  const size_t offset = static_cast<size_t>(startVertex) * stride;
  return drawVertices7(device, buffer->bytes.data() + offset, stride, primitiveType, count,
                       buffer->fvf, buffer->bytes.size() - offset)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitiveVB(void *face, DWORD primitiveType, void *vbFace,
                                                DWORD startVertex, DWORD count, u16 *indices,
                                                DWORD indexCount, DWORD) {
  if (!vbFace || !indices || !indexCount)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  BufferObject *buffer = asBuffer(vbFace);
  const size_t stride = fvfStride(buffer->fvf);
  if (stride == 0)
    return abi::D3DERR_INVALIDCALL;
  const size_t total = buffer->bytes.size() / stride;
  if (startVertex > total || count > total - startVertex)
    return abi::D3DERR_INVALIDCALL;
  for (DWORD i = 0; i < indexCount; ++i)
    if (indices[i] >= count)
      return abi::D3DERR_INVALIDCALL;
  return drawVerticesFromBuffer7(device, primitiveType, buffer, indices, indexCount, startVertex)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawPrimitive(void *face, DWORD primitiveType, DWORD startVertex,
                                        DWORD count) {
  DeviceObject *device = asDevice(face);
  if (!device->stream || !count)
    return abi::D3DERR_INVALIDCALL;
  const size_t required = fvfStride(device->fvf);
  const size_t step = device->stride ? device->stride : required;
  if (!required || step < required || startVertex > device->stream->bytes.size() / step)
    return abi::D3DERR_INVALIDCALL;
  const size_t offset = static_cast<size_t>(startVertex) * step;
  return drawVertices(device, device->stream->bytes.data() + offset, device->stride, primitiveType,
                      count, device->fvf, device->stream->bytes.size() - offset)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawPrimitiveUP(void *face, DWORD primitiveType, DWORD count,
                                          const void *vertices, DWORD stride) {
  return drawVertices(asDevice(face), static_cast<const u8 *>(vertices), stride, primitiveType,
                      count, asDevice(face)->fvf, std::numeric_limits<size_t>::max())
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

bool stridedPointerValid(const abi::D3DDPPtrStride &ptr, size_t minimum, DWORD count) {
  if (!ptr.data || ptr.stride < minimum)
    return false;
  return static_cast<size_t>(count) <= std::numeric_limits<size_t>::max() / ptr.stride;
}

bool stridedDataValid(DWORD fvf, const abi::D3DDrawPrimitiveStridedData &data, DWORD count) {
  if (!count || count > 65535 || fvfStride(fvf) == 0)
    return false;
  if (!(fvf & (abi::D3DFVF_XYZ | abi::D3DFVF_XYZRHW)))
    return false;
  const size_t positionBytes = (fvf & abi::D3DFVF_XYZRHW) ? 16 : 12;
  if (!stridedPointerValid(data.position, positionBytes, count))
    return false;
  if ((fvf & abi::D3DFVF_NORMAL) && !stridedPointerValid(data.normal, 12, count))
    return false;
  if ((fvf & abi::D3DFVF_DIFFUSE) && !stridedPointerValid(data.diffuse, 4, count))
    return false;
  if ((fvf & abi::D3DFVF_SPECULAR) && !stridedPointerValid(data.specular, 4, count))
    return false;
  if (((fvf >> 8) & 7) && !stridedPointerValid(data.textureCoords[0], 8, count))
    return false;
  return true;
}

const u8 *stridedRow(const abi::D3DDPPtrStride &ptr, size_t index) {
  return static_cast<const u8 *>(ptr.data) + index * ptr.stride;
}

Vertex decodeStridedVertex(const abi::D3DDrawPrimitiveStridedData &data, DWORD fvf, size_t index) {
  Vertex v;
  float position[4] = {0, 0, 0, 1};
  std::memcpy(position, stridedRow(data.position, index), 12);
  if (fvf & abi::D3DFVF_XYZRHW)
    std::memcpy(&position[3], stridedRow(data.position, index) + 12, 4);
  v.position = {position[0], position[1], position[2], position[3]};
  if (fvf & abi::D3DFVF_NORMAL) {
    float normal[3];
    std::memcpy(normal, stridedRow(data.normal, index), sizeof(normal));
    v.normal = {normal[0], normal[1], normal[2], 0};
  }
  if (fvf & abi::D3DFVF_DIFFUSE) {
    u32 color = 0;
    std::memcpy(&color, stridedRow(data.diffuse, index), sizeof(color));
    v.diffuse = makeColor(color);
  }
  if ((fvf >> 8) & 7) {
    float uv[2];
    std::memcpy(uv, stridedRow(data.textureCoords[0], index), sizeof(uv));
    v.u = uv[0];
    v.v = uv[1];
  }
  return v;
}

void submitVertices(DeviceObject *device, DWORD primitiveType, const std::vector<Vertex> &vertices) {
  if (!device || !device->d7 || vertices.empty())
    return;
  std::vector<BackendVertex> converted;
  converted.reserve(vertices.size());
  for (const Vertex &v : vertices)
    converted.push_back(toBackendVertex(v));
  drawBackend7(device->d7->backend.get(), primitiveType, converted.data(), converted.size(), 0,
               nullptr, 0);
}

HRESULT OV_STDCALL deviceDrawPrimitiveStrided(void *face, DWORD primitiveType, DWORD fvf,
                                               const abi::D3DDrawPrimitiveStridedData *data,
                                               DWORD count, DWORD) {
  if (!data || !stridedDataValid(fvf, *data, count))
    return abi::D3DERR_INVALIDCALL;
  std::vector<Vertex> vertices;
  vertices.reserve(count);
  for (DWORD i = 0; i < count; ++i)
    vertices.push_back(decodeStridedVertex(*data, fvf, i));
  submitVertices(asDevice(face), primitiveType, vertices);
  return S_OK;
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitiveStrided(void *face, DWORD primitiveType, DWORD fvf,
                                                      const abi::D3DDrawPrimitiveStridedData *data,
                                                      DWORD count, const u16 *indices,
                                                      DWORD indexCount, DWORD) {
  if (!data || !indices || !indexCount || indexCount > 65535 ||
      !stridedDataValid(fvf, *data, count))
    return abi::D3DERR_INVALIDCALL;
  for (DWORD i = 0; i < indexCount; ++i)
    if (indices[i] >= count)
      return abi::D3DERR_INVALIDCALL;
  std::vector<Vertex> source;
  source.reserve(count);
  for (DWORD i = 0; i < count; ++i)
    source.push_back(decodeStridedVertex(*data, fvf, i));
  std::vector<Vertex> vertices;
  vertices.reserve(indexCount);
  for (DWORD i = 0; i < indexCount; ++i)
    vertices.push_back(source[indices[i]]);
  submitVertices(asDevice(face), primitiveType, vertices);
  return S_OK;
}

HRESULT OV_STDCALL surfaceQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  TextureObject *texture = asSurface(face);
  if (iid == IID_IUnknown ||
      (texture->version == 8 && iid == abi::IID_IDirect3DSurface8) ||
      (texture->version == 9 && iid == abi::IID_IDirect3DSurface9))
    *result = face;
  if (*result)
    textureAddRef(*result);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL surfaceAddRef(void *face) { return textureAddRef(face); }

ULONG OV_STDCALL surfaceRelease(void *face) { return textureRelease(face); }

HRESULT OV_STDCALL surfaceGetDevice(void *, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  return E_NOTIMPL;
}

HRESULT OV_STDCALL surfaceGetDesc8(void *face, abi::D3DSurfaceDesc8 *desc) {
  if (!desc)
    return E_INVALIDARG;
  TextureObject *texture = asSurface(face);
  const u32 bytes = static_cast<u32>(texture->surface.width() * texture->surface.height() * 4);
  *desc = {abi::D3DFMT_A8R8G8B8, 1, 0, 0, bytes, 0, static_cast<u32>(texture->surface.width()),
           static_cast<u32>(texture->surface.height())};
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDesc9(void *face, abi::D3DSurfaceDesc9 *desc) {
  if (!desc)
    return E_INVALIDARG;
  TextureObject *texture = asSurface(face);
  *desc = {abi::D3DFMT_A8R8G8B8, 1, 0, 0, 0, 0, static_cast<u32>(texture->surface.width()),
           static_cast<u32>(texture->surface.height())};
  return S_OK;
}

HRESULT OV_STDCALL surfaceLockRect(void *face, abi::D3DLockedRect *locked, const Rect *rect,
                                    DWORD) {
  if (!locked)
    return E_INVALIDARG;
  TextureObject *texture = asSurface(face);
  const int width = texture->surface.width();
  const int height = texture->surface.height();
  const Rect area = rect ? *rect : Rect{0, 0, width, height};
  if (area.left < 0 || area.top < 0 || area.right > width || area.bottom > height ||
      area.left >= area.right || area.top >= area.bottom)
    return abi::D3DERR_INVALIDCALL;
  locked->pitch = static_cast<abi::LONG>(texture->surface.pitch());
  locked->bits = texture->surface.row(area.top) +
                 static_cast<size_t>(area.left) * bytesPerPixel(texture->surface.format());
  return S_OK;
}

HRESULT OV_STDCALL surfaceUnlockRect(void *) { return S_OK; }

HRESULT OV_STDCALL textureGetLevel(void *face, DWORD level, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  TextureObject *texture = asTexture(face);
  *result = texture->version == 8 ? &texture->surfaceFace8 : &texture->surfaceFace9;
  textureAddRef(*result);
  return S_OK;
}

TextureObject *createTexture(int version, UINT width, UINT height) {
  auto *texture = new TextureObject();
  texture->version = version;
  texture->surface.create(std::max(1, static_cast<int>(width)),
                          std::max(1, static_cast<int>(height)), PixelFormat::ARGB8888);
  texture->face = {textureVtbl(version), texture};
  texture->surfaceFace8 = {&TextureObject::surfaceVtbl8, texture};
  texture->surfaceFace9 = {&TextureObject::surfaceVtbl9, texture};
  texture->keeper = std::shared_ptr<TextureObject>(texture);
  return texture;
}

HRESULT OV_STDCALL makeTexture8(void *face, UINT width, UINT height, UINT, DWORD, DWORD, DWORD,
                                void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = &createTexture(8, width, height)->face;
  return S_OK;
}

HRESULT OV_STDCALL makeTexture9(void *face, UINT width, UINT height, UINT, DWORD, DWORD, DWORD,
                                void **result, void *) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = &createTexture(9, width, height)->face;
  return S_OK;
}

struct VertexBufferDesc7 {
  u32 size;
  u32 caps;
  u32 fvf;
  u32 numVertices;
};

HRESULT OV_STDCALL d3dCreateVertexBuffer7(void *face, void *desc, void **result, DWORD) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto *buffer = new BufferObject();
  if (desc) {
    auto *vb = static_cast<VertexBufferDesc7 *>(desc);
    buffer->fvf = vb->fvf;
    buffer->bytes.resize(static_cast<size_t>(vb->numVertices) * fvfStride(vb->fvf));
  }
  buffer->face = {&BufferObject::vtbl7, buffer};
  buffer->keeper = std::shared_ptr<BufferObject>(buffer);
  *result = &buffer->face;
  return S_OK;
}

BufferObject *createBuffer(int version, UINT bytes, DWORD fvf) {
  auto *buffer = new BufferObject();
  buffer->bytes.resize(bytes);
  buffer->fvf = fvf;
  buffer->face = {version == 7 ? &BufferObject::vtbl7 : &BufferObject::vtbl89, buffer};
  buffer->keeper = std::shared_ptr<BufferObject>(buffer);
  return buffer;
}

HRESULT OV_STDCALL makeVertexBuffer8(void *face, UINT bytes, DWORD, DWORD fvf, DWORD,
                                     void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = &createBuffer(8, bytes, fvf)->face;
  return S_OK;
}

HRESULT OV_STDCALL makeVertexBuffer9(void *face, UINT bytes, DWORD, DWORD fvf, DWORD, void **result,
                                     void *) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = &createBuffer(9, bytes, fvf)->face;
  return S_OK;
}

ULONG OV_STDCALL textureAddRef(void *face) { return ++asTexture(face)->refs; }

ULONG OV_STDCALL textureRelease(void *face) {
  TextureObject *texture = asTexture(face);
  const ULONG refs = --texture->refs;
  if (refs == 0)
    texture->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL textureQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  TextureObject *texture = asTexture(face);
  const bool textureIid =
      (texture->version == 8 && (iid == abi::IID_IDirect3DTexture8 ||
                                 iid == abi::IID_IDirect3DBaseTexture8)) ||
      (texture->version == 9 && (iid == abi::IID_IDirect3DTexture9 ||
                                 iid == abi::IID_IDirect3DBaseTexture9));
  if (iid == IID_IUnknown || textureIid)
    *result = face;
  else if (texture->version == 8 && iid == abi::IID_IDirect3DSurface8)
    *result = &texture->surfaceFace8;
  else if (texture->version == 9 && iid == abi::IID_IDirect3DSurface9)
    *result = &texture->surfaceFace9;
  if (*result)
    textureAddRef(*result);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL bufferAddRef(void *face) { return ++asBuffer(face)->refs; }

ULONG OV_STDCALL bufferRelease(void *face) {
  BufferObject *buffer = asBuffer(face);
  const ULONG refs = --buffer->refs;
  if (refs == 0)
    buffer->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL bufferQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = (iid == IID_IUnknown || iid == abi::IID_IDirect3DVertexBuffer7 ||
             iid == abi::IID_IDirect3DVertexBuffer8 || iid == abi::IID_IDirect3DVertexBuffer9)
                ? face
                : nullptr;
  if (*result)
    bufferAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

HRESULT OV_STDCALL bufferLock7(void *face, DWORD, void **result, DWORD *size) {
  if (!result)
    return E_INVALIDARG;
  BufferObject *buffer = asBuffer(face);
  if (size)
    *size = static_cast<DWORD>(buffer->bytes.size());
  *result = buffer->bytes.empty() ? nullptr : buffer->bytes.data();
  return S_OK;
}

HRESULT OV_STDCALL bufferLock89(void *face, UINT, UINT, void **result, DWORD) {
  if (!result)
    return E_INVALIDARG;
  BufferObject *buffer = asBuffer(face);
  *result = buffer->bytes.empty() ? nullptr : buffer->bytes.data();
  return S_OK;
}

HRESULT OV_STDCALL bufferUnlock(void *face) {
  (void)face;
  return S_OK;
}

// Render target face exposed by IDirect3DDevice7::GetRenderTarget. It exposes
// the same DirectDrawSurface7 slot layout used by src/ddraw.cpp.
struct RenderTargetFace7 {
  const Vtbl *vtbl;
  DeviceObject *object;
  ULONG refs = 1;
};

Vtbl RenderTargetFace7Vtbl7{};

RenderTargetFace7 *asRenderTarget(void *face) { return static_cast<RenderTargetFace7 *>(face); }

HRESULT OV_STDCALL renderTargetQuery7(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = (iid == IID_IUnknown || iid == IID_IDirectDrawSurface7) ? face : nullptr;
  if (*result)
    ++asRenderTarget(face)->refs;
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL renderTargetAddRef7(void *face) { return ++asRenderTarget(face)->refs; }

ULONG OV_STDCALL renderTargetRelease7(void *face) {
  RenderTargetFace7 *target = asRenderTarget(face);
  const ULONG refs = --target->refs;
  if (!refs)
    delete target;
  return refs;
}

void fillSurfaceDesc7(abi::SurfaceDesc2 &desc, int width, int height, int pitch, void *bits) {
  std::memset(&desc, 0, sizeof(desc));
  desc.size = sizeof(desc);
  desc.flags = 0x1 | 0x2 | 0x4 | 0x1000; // caps, height, width, pixelformat
  desc.width = static_cast<u32>(width);
  desc.height = static_cast<u32>(height);
  desc.pitch = static_cast<abi::LONG>(pitch);
  desc.pixelFormat.size = sizeof(abi::PixelFormat);
  desc.pixelFormat.flags = 0x40; // DDPF_RGB
  desc.pixelFormat.bitCount = 32;
  desc.pixelFormat.rMask = 0xff0000;
  desc.pixelFormat.gMask = 0xff00;
  desc.pixelFormat.bMask = 0xff;
  desc.pixelFormat.alphaMask = 0xff000000;
  desc.surface = bits;
}

HRESULT OV_STDCALL renderTargetGetDesc7(void *face, abi::SurfaceDesc2 *desc) {
  if (!desc)
    return E_INVALIDARG;
  Surface &target = asRenderTarget(face)->object->target;
  fillSurfaceDesc7(*desc, target.width(), target.height(), static_cast<int>(target.pitch()),
                   target.pixels());
  return S_OK;
}

HRESULT OV_STDCALL renderTargetLock7(void *face, Rect *rect, abi::SurfaceDesc2 *desc, u32, void *) {
  if (!desc)
    return E_INVALIDARG;
  Surface &target = asRenderTarget(face)->object->target;
  fillSurfaceDesc7(*desc, target.width(), target.height(), static_cast<int>(target.pitch()),
                   target.pixels());
  const int left = rect ? std::max(0, rect->left) : 0;
  const int top = rect ? std::max(0, rect->top) : 0;
  desc->surface = target.row(top) + static_cast<size_t>(left) * 4;
  return S_OK;
}

HRESULT OV_STDCALL renderTargetUnlock7(void *) { return S_OK; }
HRESULT OV_STDCALL renderTargetIsLost7(void *) { return S_OK; }

HRESULT OV_STDCALL deviceGetRenderTarget7(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return E_NOTIMPL;
  void *surface = device->d7->renderTarget;
  if (!surface) {
    if (!device->d7->internalTarget)
      device->d7->internalTarget = new RenderTargetFace7{&RenderTargetFace7Vtbl7, device};
    surface = device->d7->internalTarget;
  }
  addRefSurfaceFace7(surface);
  *result = surface;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetRenderTarget7(void *face, void *surface, DWORD) {
  DeviceObject *device = asDevice(face);
  if (!device->d7)
    return E_NOTIMPL;
  SurfaceView7 view{};
  if (!describeSurface7(surface, view) || view.width != device->target.width() ||
      view.height != device->target.height())
    return abi::D3DERR_INVALIDCALL;
  for (int y = 0; y < view.height; ++y) {
    const u8 *row = view.bits + static_cast<size_t>(y) * view.pitch;
    for (int x = 0; x < view.width; ++x) {
      u32 value = 0;
      if (view.format == PixelFormat::RGB565) {
        std::memcpy(&value, row + x * 2, sizeof(u16));
        value = 0xff000000u | ((value & 0xf800u) << 8) | ((value & 0x07e0u) << 5) |
                ((value & 0x001fu) << 3);
      } else {
        std::memcpy(&value, row + x * 4, sizeof(value));
      }
      device->target.set(x, y, makeColor(value));
    }
  }
  addRefSurfaceFace7(surface);
  releaseSurfaceFace7(device->d7->renderTarget);
  device->d7->renderTarget = surface;
  pushState7(device);
  return S_OK;
}

HRESULT OV_STDCALL devicePresent7(DeviceObject *device) {
  if (!device->d7)
    return S_OK;
  const Status status = device->d7->backend->present();
  if (status != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  // Software backends expose a CPU mirror; hardware backends may return null.
  Surface *mirror = device->d7->backend->frontSurface();
  if (mirror && mirror != &device->target)
    copySurfacePixels(*mirror, device->target);
  void *surface = device->d7->renderTarget;
  if (!surface)
    return S_OK;
  SurfaceView7 view{};
  if (!describeSurface7(surface, view) || view.width != device->target.width() ||
      view.height != device->target.height())
    return S_OK;
  using Lock = HRESULT (*)(void *, Rect *, abi::SurfaceDesc2 *, u32, void *);
  using Unlock = HRESULT (*)(void *);
  auto **table = reinterpret_cast<Fn **>(surface);
  const auto lock = reinterpret_cast<Lock>((*table)[25]);
  const auto unlock = reinterpret_cast<Unlock>((*table)[26]);
  abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  if (!lock || lock(surface, nullptr, &desc, 0, nullptr) != S_OK || !desc.surface)
    return S_OK;
  auto *bits = static_cast<u8 *>(desc.surface);
  for (int y = 0; y < view.height; ++y) {
    u8 *row = bits + static_cast<size_t>(y) * desc.pitch;
    const u8 *source = device->target.row(y);
    for (int x = 0; x < view.width; ++x) {
      u32 value = 0;
      std::memcpy(&value, source + x * 4, sizeof(value));
      const u32 packed = packColor(makeColor(value));
      std::memcpy(row + x * 4, &packed, sizeof(packed));
    }
  }
  if (unlock)
    unlock(surface);
  return S_OK;
}

HRESULT OV_STDCALL deviceEndScene7(void *face) {
  const HRESULT hr = deviceEnd(face);
  return FAILED(hr) ? hr : devicePresent7(asDevice(face));
}

HRESULT OV_STDCALL deviceEnumTextureFormats7(void *face, void *callback, void *context) {
  (void)face;
  using EnumFn = HRESULT (*)(abi::PixelFormat *, void *);
  if (!callback)
    return E_INVALIDARG;
  abi::PixelFormat format{};
  format.size = sizeof(format);
  format.flags = 0x40; // DDPF_RGB
  format.bitCount = 32;
  format.rMask = 0xff0000;
  format.gMask = 0xff00;
  format.bMask = 0xff;
  format.alphaMask = 0xff000000;
  return reinterpret_cast<EnumFn>(callback)(&format, context);
}

HRESULT OV_STDCALL d3dEnumDevices7(void *face, void *callback, void *context) {
  (void)face;
  // LPD3DENUMDEVICESCALLBACK7: HRESULT (char *description, char *name,
  // D3DDEVICEDESC7 *desc, void *ctx); a zeroed descriptor reports no caps.
  using EnumFn = HRESULT (*)(char *, char *, void *, void *);
  if (!callback)
    return E_INVALIDARG;
  std::array<u8, 512> descriptor{};
  char name[] = "Software rasterizer";
  char description[] = "OpenVoodoo D3D7 software device";
  return reinterpret_cast<EnumFn>(callback)(description, name, descriptor.data(), context);
}

HRESULT OV_STDCALL d3dEvictManagedTextures7(void *) {
  // There is no managed texture pool in this build.
  return E_NOTIMPL;
}

const int d3d7Arity[8] = {
    2, 0, 0, 2, 3, 3, 3, 0
};
const int renderTargetArity7[49] = {
    2, 0, 0, 1, 1, 5, 3, 5, 2, 2, 3, 2, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 2, 0, 4,
    1, 0, 1, 2, 2, 1, 1, 5, 1, 2, 1, 1, 1, 2, 4, 3, 1, 1, 0, 1, 1, 1, 1
};
const int d3d8Arity[16] = {
    2, 0, 0, 1, 0, 3, 1, 3, 2, 5,
    6, 5, 5, 3, 1, 6
};
const int d3d9Arity[17] = {
    2, 0, 0, 1, 0, 3, 2, 4, 2, 5,
    6, 6, 5, 4, 3, 1, 6
};
const int dev7Arity[49] = {
    2, 0, 0, 1, 2, 0, 0, 1, 2, 1,
    6, 2, 2, 1, 2, 1, 1, 1, 2, 2,
    2, 2, 0, 1, 1, 5, 7, 1, 1, 5,
    7, 5, 7, 5, 2, 2, 3, 3, 1, 1,
    1, 1, 2, 5, 2, 2, 2, 2, 3
};
const int dev8Arity[97] = {
    2, 0, 0, 0, 0, 1, 1, 1, 1, 1,
    3, 3, 1, 2, 1, 4, 3, 1, 2, 1,
    7, 8, 6, 5, 5, 6, 5, 4, 5, 2,
    1, 2, 1, 1, 0, 0, 6, 2, 2, 2,
    1, 1, 1, 1, 2, 2, 2, 2, 2, 2,
    2, 2, 0, 1, 1, 1, 1, 2, 1, 1,
    2, 2, 3, 3, 1, 3, 2, 2, 1, 1,
    3, 5, 4, 8, 5, 4, 1, 1, 1, 3,
    3, 3, 3, 3, 3, 2, 2, 2, 1, 1,
    1, 3, 3, 3, 3, 3, 1
};
const int dev9Arity[119] = {
    2, 0, 0, 0, 0, 0, 1, 1, 2, 1,
    3, 3, 1, 2, 2, 0, 1, 4, 4, 2,
    1, 3, 2, 8, 9, 7, 6, 6, 8, 8,
    4, 2, 2, 2, 5, 3, 6, 2, 2, 1,
    1, 0, 0, 6, 2, 2, 2, 1, 1, 1,
    1, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    0, 1, 1, 1, 2, 2, 3, 3, 3, 3,
    1, 2, 2, 1, 1, 1, 1, 1, 0, 1,
    0, 3, 6, 4, 8, 6, 2, 1, 1, 1,
    1, 2, 1, 1, 3, 3, 3, 3, 3, 3,
    4, 4, 2, 2, 1, 1, 2, 1, 1, 3,
    3, 3, 3, 3, 3, 3, 3, 1, 2
};
const int tex8Arity[19] = {
    2, 0, 0, 1, 4, 3, 1, 1, 0, 0,
    0, 1, 0, 0, 2, 2, 4, 1, 1
};
const int tex9Arity[22] = {
    2, 0, 0, 1, 4, 3, 1, 1, 0, 0,
    0, 1, 0, 0, 1, 0, 0, 2, 2, 4,
    1, 1
};
const int vb7Arity[9] = {
    2, 0, 0, 3, 0, 7, 1, 2, 7
};
const int vb89Arity[14] = {
    2, 0, 0, 1, 4, 3, 1, 1, 0, 0,
    0, 4, 0, 1
};
const int surface8Arity[11] = {
    2, 0, 0, 1, 4, 3, 1, 2, 1, 3,
    0
};
const int surface9Arity[17] = {
    2, 0, 0, 1, 4, 3, 1, 1, 0, 0,
    0, 2, 1, 3, 0, 1, 1
};
const int stateBlock9Arity[6] = {2, 0, 0, 1, 0, 0};
const int query9Arity[8] = {2, 0, 0, 1, 0, 0, 1, 3};
} // namespace

void initVtables() {
  fillStubs(D3DObject::vtbl7, d3d7Arity, 8);
  fillStubs(D3DObject::vtbl8, d3d8Arity, 16);
  fillStubs(D3DObject::vtbl9, d3d9Arity, 17);
  for (Vtbl *table : {&D3DObject::vtbl7, &D3DObject::vtbl8, &D3DObject::vtbl9}) {
    set<0>(*table, d3dQuery);
    set<1>(*table, d3dAddRef);
    set<2>(*table, d3dRelease);
  }
  set<3>(D3DObject::vtbl7, d3dEnumDevices7);
  set<4>(D3DObject::vtbl7, d3dCreateDevice7);
  set<5>(D3DObject::vtbl7, d3dCreateVertexBuffer7);
  set<7>(D3DObject::vtbl7, d3dEvictManagedTextures7);
  set<4>(D3DObject::vtbl8, d3dAdapterCount);
  set<8>(D3DObject::vtbl8, d3dDisplayMode);
  set<9>(D3DObject::vtbl8, d3dCheck);
  set<10>(D3DObject::vtbl8, d3dCheckFormat);
  set<13>(D3DObject::vtbl8, d3dGetCaps);
  set<15>(D3DObject::vtbl8, d3dCreateDevice89);
  set<4>(D3DObject::vtbl9, d3dAdapterCount);
  set<8>(D3DObject::vtbl9, d3dDisplayMode);
  set<9>(D3DObject::vtbl9, d3dCheck);
  set<10>(D3DObject::vtbl9, d3dCheckFormat);
  set<14>(D3DObject::vtbl9, d3dGetCaps);
  set<16>(D3DObject::vtbl9, d3dCreateDevice89);

  fillStubs(RenderTargetFace7Vtbl7, renderTargetArity7, 49);
  set<0>(RenderTargetFace7Vtbl7, renderTargetQuery7);
  set<1>(RenderTargetFace7Vtbl7, renderTargetAddRef7);
  set<2>(RenderTargetFace7Vtbl7, renderTargetRelease7);
  set<22>(RenderTargetFace7Vtbl7, renderTargetGetDesc7);
  set<24>(RenderTargetFace7Vtbl7, renderTargetIsLost7);
  set<25>(RenderTargetFace7Vtbl7, renderTargetLock7);
  set<26>(RenderTargetFace7Vtbl7, renderTargetUnlock7);

  fillStubs(DeviceObject::vtbl7, dev7Arity, 49);
  fillStubs(DeviceObject::vtbl8, dev8Arity, 97);
  fillStubs(DeviceObject::vtbl9, dev9Arity, 119);
  for (Vtbl *table : {&DeviceObject::vtbl7, &DeviceObject::vtbl8, &DeviceObject::vtbl9}) {
    set<0>(*table, deviceQuery);
    set<1>(*table, deviceAddRef);
    set<2>(*table, deviceRelease);
  }
  set<3>(DeviceObject::vtbl7, deviceGetCaps);
  set<4>(DeviceObject::vtbl7, deviceEnumTextureFormats7);
  set<5>(DeviceObject::vtbl7, deviceBegin);
  set<6>(DeviceObject::vtbl7, deviceEndScene7);
  set<7>(DeviceObject::vtbl7, deviceGetD3D);
  set<8>(DeviceObject::vtbl7, deviceSetRenderTarget7);
  set<9>(DeviceObject::vtbl7, deviceGetRenderTarget7);
  set<10>(DeviceObject::vtbl7, deviceClear7);
  set<11>(DeviceObject::vtbl7, deviceSetTransform7);
  set<12>(DeviceObject::vtbl7, deviceGetTransform);
  set<13>(DeviceObject::vtbl7, deviceSetViewport7);
  set<14>(DeviceObject::vtbl7, deviceMultiplyTransform7);
  set<15>(DeviceObject::vtbl7, deviceGetViewport);
  set<16>(DeviceObject::vtbl7, deviceSetMaterial7);
  set<17>(DeviceObject::vtbl7, deviceGetMaterial);
  set<18>(DeviceObject::vtbl7, deviceSetLight7);
  set<19>(DeviceObject::vtbl7, deviceGetLight);
  set<20>(DeviceObject::vtbl7, deviceSetRenderState7);
  set<21>(DeviceObject::vtbl7, deviceGetRenderState);
  set<22>(DeviceObject::vtbl7, deviceBeginStateBlock7);
  set<23>(DeviceObject::vtbl7, deviceEndStateBlock7);
  set<25>(DeviceObject::vtbl7, deviceDrawPrimitive7);
  set<26>(DeviceObject::vtbl7, deviceDrawIndexedPrimitive7);
  set<27>(DeviceObject::vtbl7, deviceSetClipStatus);
  set<28>(DeviceObject::vtbl7, deviceGetClipStatus);
  set<29>(DeviceObject::vtbl7, deviceDrawPrimitiveStrided);
  set<30>(DeviceObject::vtbl7, deviceDrawIndexedPrimitiveStrided);
  set<31>(DeviceObject::vtbl7, deviceDrawPrimitiveVB);
  set<32>(DeviceObject::vtbl7, deviceDrawIndexedPrimitiveVB);
  set<33>(DeviceObject::vtbl7, deviceComputeSphereVisibility7);
  set<34>(DeviceObject::vtbl7, deviceGetTexture7);
  set<35>(DeviceObject::vtbl7, deviceSetTexture7);
  set<36>(DeviceObject::vtbl7, deviceGetTextureStageState);
  set<37>(DeviceObject::vtbl7, deviceSetTextureStageState7);
  set<38>(DeviceObject::vtbl7, deviceValidateDevice7);
  set<39>(DeviceObject::vtbl7, deviceApplyStateBlock7);
  set<40>(DeviceObject::vtbl7, deviceCaptureStateBlock7);
  set<41>(DeviceObject::vtbl7, deviceDeleteStateBlock);
  set<42>(DeviceObject::vtbl7, deviceCreateStateBlock7);
  set<44>(DeviceObject::vtbl7, deviceLightEnable7);
  set<45>(DeviceObject::vtbl7, deviceGetLightEnable7);
  set<46>(DeviceObject::vtbl7, deviceSetClipPlane7);
  set<47>(DeviceObject::vtbl7, deviceGetClipPlane7);
  set<48>(DeviceObject::vtbl7, deviceGetInfo7);
  set<6>(DeviceObject::vtbl8, deviceGetD3D);
  set<7>(DeviceObject::vtbl8, deviceGetCaps);
  set<8>(DeviceObject::vtbl8, deviceDisplayMode);
  set<20>(DeviceObject::vtbl8, makeTexture8);
  set<23>(DeviceObject::vtbl8, makeVertexBuffer8);
  set<34>(DeviceObject::vtbl8, deviceBegin);
  set<35>(DeviceObject::vtbl8, deviceEnd);
  set<36>(DeviceObject::vtbl8, deviceClear);
  set<37>(DeviceObject::vtbl8, deviceSetTransform);
  set<38>(DeviceObject::vtbl8, deviceGetTransform);
  set<40>(DeviceObject::vtbl8, deviceSetViewport);
  set<41>(DeviceObject::vtbl8, deviceGetViewport);
  set<50>(DeviceObject::vtbl8, deviceSetRenderState);
  set<51>(DeviceObject::vtbl8, deviceGetRenderState);
  set<52>(DeviceObject::vtbl8, deviceBeginStateBlock);
  set<53>(DeviceObject::vtbl8, deviceEndStateBlock);
  set<54>(DeviceObject::vtbl8, deviceApplyStateBlock);
  set<55>(DeviceObject::vtbl8, deviceCaptureStateBlock);
  set<56>(DeviceObject::vtbl8, deviceDeleteStateBlock);
  set<57>(DeviceObject::vtbl8, deviceCreateStateBlock);
  set<60>(DeviceObject::vtbl8, deviceGetTexture);
  set<61>(DeviceObject::vtbl8, deviceSetTexture);
  set<62>(DeviceObject::vtbl8, deviceGetTextureStageState);
  set<63>(DeviceObject::vtbl8, deviceSetTextureStageState);
  set<70>(DeviceObject::vtbl8, deviceDrawPrimitive);
  set<72>(DeviceObject::vtbl8, deviceDrawPrimitiveUP);
  set<76>(DeviceObject::vtbl8, deviceSetFVF);
  set<83>(DeviceObject::vtbl8, deviceSetStreamSource);
  set<6>(DeviceObject::vtbl9, deviceGetD3D);
  set<7>(DeviceObject::vtbl9, deviceGetCaps);
  set<8>(DeviceObject::vtbl9, deviceDisplayMode);
  set<23>(DeviceObject::vtbl9, makeTexture9);
  set<26>(DeviceObject::vtbl9, makeVertexBuffer9);
  set<41>(DeviceObject::vtbl9, deviceBegin);
  set<42>(DeviceObject::vtbl9, deviceEnd);
  set<43>(DeviceObject::vtbl9, deviceClear);
  set<44>(DeviceObject::vtbl9, deviceSetTransform);
  set<45>(DeviceObject::vtbl9, deviceGetTransform);
  set<47>(DeviceObject::vtbl9, deviceSetViewport);
  set<48>(DeviceObject::vtbl9, deviceGetViewport);
  set<57>(DeviceObject::vtbl9, deviceSetRenderState);
  set<58>(DeviceObject::vtbl9, deviceGetRenderState);
  set<59>(DeviceObject::vtbl9, deviceCreateStateBlock9);
  set<60>(DeviceObject::vtbl9, deviceBeginStateBlock9);
  set<61>(DeviceObject::vtbl9, deviceEndStateBlock9);
  set<64>(DeviceObject::vtbl9, deviceGetTexture);
  set<65>(DeviceObject::vtbl9, deviceSetTexture);
  set<66>(DeviceObject::vtbl9, deviceGetTextureStageState);
  set<67>(DeviceObject::vtbl9, deviceSetTextureStageState);
  set<81>(DeviceObject::vtbl9, deviceDrawPrimitive);
  set<83>(DeviceObject::vtbl9, deviceDrawPrimitiveUP);
  set<89>(DeviceObject::vtbl9, deviceSetFVF);
  set<90>(DeviceObject::vtbl9, deviceGetFVF);
  set<100>(DeviceObject::vtbl9, deviceSetStreamSource9);
  set<118>(DeviceObject::vtbl9, deviceCreateQuery9);

  fillStubs(StateBlockObject::vtbl9, stateBlock9Arity, 6);
  set<0>(StateBlockObject::vtbl9, stateBlockQuery);
  set<1>(StateBlockObject::vtbl9, stateBlockAddRef);
  set<2>(StateBlockObject::vtbl9, stateBlockRelease);
  set<3>(StateBlockObject::vtbl9, stateBlockGetDevice);
  set<4>(StateBlockObject::vtbl9, stateBlockCapture);
  set<5>(StateBlockObject::vtbl9, stateBlockApply);

  fillStubs(QueryObject::vtbl9, query9Arity, 8);
  set<0>(QueryObject::vtbl9, queryQuery);
  set<1>(QueryObject::vtbl9, queryAddRef);
  set<2>(QueryObject::vtbl9, queryRelease);
  set<3>(QueryObject::vtbl9, queryGetDevice);
  set<4>(QueryObject::vtbl9, queryGetType);
  set<5>(QueryObject::vtbl9, queryGetDataSize);
  set<6>(QueryObject::vtbl9, queryIssue);
  set<7>(QueryObject::vtbl9, queryGetData);

  fillStubs(TextureObject::vtbl8, tex8Arity, 19);
  fillStubs(TextureObject::vtbl9, tex9Arity, 22);
  for (Vtbl *table : {&TextureObject::vtbl8, &TextureObject::vtbl9}) {
    set<0>(*table, textureQuery);
    set<1>(*table, textureAddRef);
    set<2>(*table, textureRelease);
  }
  set<15>(TextureObject::vtbl8, textureGetLevel);
  set<18>(TextureObject::vtbl9, textureGetLevel);

  fillStubs(TextureObject::surfaceVtbl8, surface8Arity, 11);
  fillStubs(TextureObject::surfaceVtbl9, surface9Arity, 17);
  for (Vtbl *table : {&TextureObject::surfaceVtbl8, &TextureObject::surfaceVtbl9}) {
    set<0>(*table, surfaceQuery);
    set<1>(*table, surfaceAddRef);
    set<2>(*table, surfaceRelease);
    set<3>(*table, surfaceGetDevice);
  }
  set<8>(TextureObject::surfaceVtbl8, surfaceGetDesc8);
  set<9>(TextureObject::surfaceVtbl8, surfaceLockRect);
  set<10>(TextureObject::surfaceVtbl8, surfaceUnlockRect);
  set<12>(TextureObject::surfaceVtbl9, surfaceGetDesc9);
  set<13>(TextureObject::surfaceVtbl9, surfaceLockRect);
  set<14>(TextureObject::surfaceVtbl9, surfaceUnlockRect);

  fillStubs(BufferObject::vtbl7, vb7Arity, 9);
  fillStubs(BufferObject::vtbl89, vb89Arity, 14);
  for (Vtbl *table : {&BufferObject::vtbl7, &BufferObject::vtbl89}) {
    set<0>(*table, bufferQuery);
    set<1>(*table, bufferAddRef);
    set<2>(*table, bufferRelease);
  }
  set<3>(BufferObject::vtbl7, bufferLock7);
  set<4>(BufferObject::vtbl7, bufferUnlock);
  set<11>(BufferObject::vtbl89, bufferLock89);
  set<12>(BufferObject::vtbl89, bufferUnlock);
}

Vtbl D3DObject::vtbl7{};
Vtbl D3DObject::vtbl8{};
Vtbl D3DObject::vtbl9{};
Vtbl DeviceObject::vtbl7{};
Vtbl DeviceObject::vtbl8{};
Vtbl DeviceObject::vtbl9{};
Vtbl TextureObject::vtbl8{};
Vtbl TextureObject::vtbl9{};
Vtbl TextureObject::surfaceVtbl8{};
Vtbl TextureObject::surfaceVtbl9{};
Vtbl BufferObject::vtbl7{};
Vtbl BufferObject::vtbl89{};
Vtbl StateBlockObject::vtbl9{};
Vtbl QueryObject::vtbl9{};

} // namespace d3d

using namespace d3d;

namespace d3d7 {

BackendInfo backendInfo(void *deviceFace) {
  BackendInfo result{};
  auto *face = static_cast<Face *>(deviceFace);
  if (!face || face->vtbl != &DeviceObject::vtbl7)
    return result;
  auto *device = static_cast<DeviceObject *>(face->object);
  if (!device || !device->d7)
    return result;
  result.kind = device->d7->selectedKind;
  result.vulkanDeviceDetected = device->d7->vulkanDeviceDetected;
  result.reason = device->d7->backendReason.c_str();
  return result;
}

void setBackendFactoryForTests(BackendFactory factory, void *context) {
  testFactory = factory;
  testContext = context;
}

bool vulkanDriverPresent() { return probeVulkan().loader; }

} // namespace d3d7

void *OV_STDCALL Direct3DCreate7(u32 sdkVersion) {
  (void)sdkVersion;
  d3d::initVtables();
  auto *object = new d3d::D3DObject();
  object->version = 7;
  object->face = {&D3DObject::vtbl7, object};
  return &object->face;
}

void *OV_STDCALL Direct3DCreate8(u32 sdkVersion) {
  (void)sdkVersion;
  d3d::initVtables();
  auto *object = new d3d::D3DObject();
  object->version = 8;
  object->face = {&D3DObject::vtbl8, object};
  return &object->face;
}

void *OV_STDCALL Direct3DCreate9(u32 sdkVersion) {
  (void)sdkVersion;
  d3d::initVtables();
  auto *object = new d3d::D3DObject();
  object->version = 9;
  object->face = {&D3DObject::vtbl9, object};
  return &object->face;
}

} // namespace ov
