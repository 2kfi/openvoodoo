#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/input_backend.h"
#include "ov/rasterizer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <new>
#include <unordered_map>
#include <utility>
#include <vector>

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

using BackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **);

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

struct PrivateDataValue {
  std::vector<u8> bytes;
  void *unknown = nullptr; // strong reference when set with D3DSPD_IUNKNOWN
};

using PrivateDataStore = std::unordered_map<Guid, PrivateDataValue>;

using UnknownMethod = ULONG (OV_STDCALL *)(void *);

ULONG addRefUnknown(void *object) {
  auto **table = reinterpret_cast<Fn **>(object);
  return reinterpret_cast<UnknownMethod>((*table)[1])(object);
}

void releaseUnknown(void *object) {
  auto **table = reinterpret_cast<Fn **>(object);
  reinterpret_cast<UnknownMethod>((*table)[2])(object);
}

void clearPrivateData(PrivateDataValue &value) {
  if (value.unknown) {
    releaseUnknown(value.unknown);
    value.unknown = nullptr;
  }
  value.bytes.clear();
}

void clearPrivateData(PrivateDataStore &store) {
  for (auto &entry : store)
    clearPrivateData(entry.second);
  store.clear();
}

struct TextureObject;

struct SurfaceFace {
  const Vtbl *vtbl;
  TextureObject *object;
};

struct D3DObject;
struct DeviceObject;

void initD3d9Backend(DeviceObject *device);
Surface *d3d9FrontSurface(void *deviceFace);
const char *d3d9LastInputReason(void *deviceFace);
using BackendFactory9 = std::unique_ptr<Backend> (*)(BackendKind *, const char **);
void d3d9SetBackendFactoryForTests(BackendFactory9 factory);

constexpr DWORD d3d9Index16 = 101;
constexpr DWORD d3d9Index32 = 102;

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
  DeviceObject *device = nullptr;
  u64 backendHandle = 0;
  std::shared_ptr<TextureObject> keeper;
  std::weak_ptr<Backend> backend;
  u64 backendTexture = 0;
  std::shared_ptr<bool> deviceAlive;
  bool locked = false;
  PrivateDataStore privateData;
  PrivateDataStore surfacePrivateData;
  ~TextureObject() {
    clearPrivateData(privateData);
    clearPrivateData(surfacePrivateData);
  }
};

struct BufferObject {
  static Vtbl vtbl7;
  static Vtbl vtbl8;
  static Vtbl vtbl89;
  Face face;
  ULONG refs = 1;
  int version = 0;
  DWORD fvf = 0;
  DWORD format = 0;
  DeviceObject *device = nullptr;
  u64 backendHandle = 0;
  UINT stride = 0;
  std::vector<u8> bytes;
  u64 backendHandle7 = 0;
  Backend *backend7 = nullptr;
  std::shared_ptr<BufferObject> keeper;
  std::weak_ptr<Backend> backend;
  u64 backendBuffer = 0;
  std::shared_ptr<bool> deviceAlive;
  PrivateDataStore privateData;
  ~BufferObject() { clearPrivateData(privateData); }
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
  BackendState backend;
  abi::D3DClipStatus clipStatus{};
  bool lightEnabled[8]{};
  DWORD samplerStates[16][16]{};
  bool full = false;
};

struct SavedState8 {
  SavedState base;
  BackendState backend;
  std::array<bool, 8> lightEnabled{};
  std::array<std::array<float, 4>, 6> clipPlanes{};
  std::array<Mat4, 3> transforms{};
  Rect viewport{};
  Material material{};
  std::shared_ptr<TextureObject> texture;
  std::shared_ptr<BufferObject> stream;
  std::shared_ptr<BufferObject> indices;
  DWORD streamStride = 0;
  DWORD baseVertexIndex = 0;
  DWORD indexFormat = 0;
  Shading shading = Shading::Gouraud;
  bool full = false;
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
  std::shared_ptr<BufferObject> indices;
  DWORD states[512] = {};
  DWORD stageStates[16][33] = {};
  DWORD fvf = 0;
  UINT stride = 0;
  Material material;
  abi::D3DLight7 lights[8]{};
  abi::D3DClipStatus clipStatus{};
  std::unordered_map<u64, std::weak_ptr<TextureObject>> textureByHandle;
  std::unordered_map<u64, std::weak_ptr<BufferObject>> bufferByHandle;
  size_t streamVertexCount = 0;
  std::unordered_map<DWORD, SavedState> stateBlocks;
  std::unordered_map<DWORD, SavedState8> stateBlocks8;
  DWORD nextStateBlock = 1;
  bool recording = false;
  std::unique_ptr<D7Data> d7;
  BackendState d3d8State;
  std::array<bool, 8> d3d8LightEnabled{};
  std::array<std::array<float, 4>, 6> d3d8ClipPlanes{};
  DWORD baseVertexIndex = 0;
  DWORD indexFormat = 0;
  UINT adapterOrdinal = 0;
  UINT deviceType = abi::D3DDEVTYPE_HAL;
  void *focusWindow = nullptr;
  DWORD behaviorFlags = 0;
  std::array<u16, 768> gammaRamp{};
  // D3D9 backend resources and state snapshot; untouched by D3D7/D3D8 paths.
  std::shared_ptr<Backend> backend;
  BackendKind backendKind = BackendKind::Software;
  const char *backendReason = nullptr;
  BackendState backendState{};
  bool lightEnabled[8]{};
  DWORD samplerStates[16][16]{};
  u64 textureHandle = 0;
  u64 streamBuffer = 0;
  u64 eventSerial = 0;
  const char *inputReason = nullptr;
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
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
  bool began = false;
  bool ended = false;
  u64 eventStart = 0;
  DWORD result = 0;
};

namespace {

// D3D8 render-state values from d3d8types.h; d3d_abi.h carries D3D7 values for some of these.
constexpr DWORD kAlphaRef = 24;
constexpr DWORD kAlphaBlendEnable = 27;
constexpr DWORD kFogEnable = 28;
constexpr DWORD kFogColor = 34;
constexpr DWORD kFogStart = 36;
constexpr DWORD kFogEnd = 37;
constexpr DWORD kAmbient = 139;
constexpr DWORD kShadeMode = 9;
constexpr DWORD kTssAddressU = 13;
constexpr DWORD kTssAddressV = 14;
constexpr DWORD kTssMagFilter = 16;
constexpr DWORD kTssMinFilter = 17;
constexpr DWORD kIndex16 = 101;
constexpr DWORD kIndex32 = 102;
constexpr Guid kIIDIndexBuffer8 = {0x0e689c9a, 0x053d, 0x44a0, {0x9d, 0x92, 0xdb, 0x0e, 0x3d, 0x75, 0x0f, 0x86}};

// D3D8 translation always records the adapter's named reason, even when the ABI can
// only report D3DERR_INVALIDCALL.
input::Reason d3d8LastReason = input::Reason::None;

BackendFactory d3d8FactoryOverride = nullptr;

std::unique_ptr<Backend> selectD3D8Backend(BackendKind *kind, const char **reason) {
  BackendFactory factory = d3d8FactoryOverride ? d3d8FactoryOverride : createBestBackend;
  if (!factory) {
    *kind = BackendKind::Software;
    *reason = "backend factory unavailable";
    return nullptr;
  }
  return factory(kind, reason);
}

size_t fvfStride(DWORD fvf);
Vertex decodeFvfVertex(const u8 *p, DWORD fvf);
BackendVertex toBackendVertex(const Vertex &v);
bool decodeFvf8(const u8 *data, DWORD stride, DWORD fvf, size_t count,
                std::vector<BackendVertex> *out);

struct BackendBufferRecord {
  std::vector<u8> bytes;
  std::vector<u8> *view = nullptr;
  DWORD fvf = 0;
  UINT stride = 0;
};

struct BackendTextureRecord {
  std::unique_ptr<Surface> owned;
  Surface *surface = nullptr;
};

// Delegates the published Backend contract to the factory-selected backend and keeps a CPU
// rasterizer mirror for legacy surface reads. Missing or failed hardware falls back to software.
class D3D8Backend final : public Backend {
public:
  D3D8Backend(Surface &target, Rasterizer &raster) : target_(&target), raster_(&raster) {}

  void adopt(std::unique_ptr<Backend> backend, BackendKind kind, const char *reason) {
    if (backend && (!backend->available() || backend->kind() != kind)) {
      reason = "hardware backend unavailable";
      backend.reset();
      kind = BackendKind::Software;
    }
    inner_ = std::move(backend);
    kind_ = kind;
    reason_ = reason;
  }

  BackendKind kind() const override { return kind_; }
  Status initialize(const BackendDesc &desc) override {
    if (!target_ || !raster_ || desc.width <= 0 || desc.height <= 0)
      return Status::InvalidArgument;
    if (inner_ && inner_->initialize(desc) != Status::Ok) {
      const char *why = inner_->unavailableReason();
      inner_.reset();
      kind_ = BackendKind::Software;
      reason_ = why && *why ? why : "hardware backend initialization failed";
    }
    return Status::Ok;
  }
  bool available() const override { return inner_ ? inner_->available() : true; }
  const char *unavailableReason() const override {
    return inner_ && !inner_->available() ? inner_->unavailableReason() : reason_;
  }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    if (!handle || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    auto owned = std::make_unique<Surface>(width, height, format);
    if (!owned->valid())
      return Status::OutOfMemory;
    if (data) {
      const size_t row = static_cast<size_t>(width) * bytesPerPixel(format);
      for (int y = 0; y < height; ++y)
        std::memcpy(owned->row(y), static_cast<const u8 *>(data) + static_cast<size_t>(y) * row, row);
    }
    u64 id = 0;
    if (inner_) {
      const Status status = inner_->createTexture(width, height, format, data, &id);
      if (status != Status::Ok)
        return status;
    } else {
      id = nextHandle_++;
    }
    auto &record = textures_[id];
    record.surface = owned.get();
    record.owned = std::move(owned);
    *handle = id;
    return Status::Ok;
  }

  Status attachTexture(u64 handle, Surface *surface) {
    const auto it = textures_.find(handle);
    if (it == textures_.end() || !surface)
      return Status::InvalidArgument;
    it->second.owned.reset();
    it->second.surface = surface;
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    const auto it = textures_.find(handle);
    if (it == textures_.end() || !it->second.surface || !data || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    Surface &surface = *it->second.surface;
    const size_t row = static_cast<size_t>(width) * bytesPerPixel(surface.format());
    if (width > surface.width() || height > surface.height() || row > surface.pitch())
      return Status::InvalidArgument;
    if (inner_) {
      const Status status = inner_->updateTexture(handle, width, height, data);
      if (status != Status::Ok)
        return status;
    }
    const u8 *source = static_cast<const u8 *>(data);
    if (source == surface.pixels())
      return Status::Ok;
    for (int y = 0; y < height; ++y)
      std::memcpy(surface.row(y), source + static_cast<size_t>(y) * row, row);
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    if (!handle)
      return Status::InvalidArgument;
    if (!data && bytes != 0)
      return Status::InvalidArgument;
    u64 id = 0;
    if (inner_) {
      const Status status = inner_->createBuffer(data, bytes, &id);
      if (status != Status::Ok)
        return status;
    } else {
      id = nextHandle_++;
    }
    BackendBufferRecord record;
    record.bytes.resize(bytes);
    if (!record.bytes.empty())
      std::memcpy(record.bytes.data(), data, bytes);
    buffers_.emplace(id, std::move(record));
    *handle = id;
    return Status::Ok;
  }

  Status attachBuffer(u64 handle, std::vector<u8> *bytes, DWORD fvf, UINT stride) {
    const auto it = buffers_.find(handle);
    if (it == buffers_.end() || !bytes)
      return Status::InvalidArgument;
    it->second.bytes = *bytes;
    it->second.view = bytes;
    it->second.fvf = fvf;
    it->second.stride = stride;
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    const auto it = buffers_.find(handle);
    if (it == buffers_.end())
      return Status::InvalidArgument;
    std::vector<u8> &target = it->second.view ? *it->second.view : it->second.bytes;
    if (target.size() != bytes || (!data && bytes != 0))
      return Status::InvalidArgument;
    if (inner_) {
      const Status status = inner_->updateBuffer(handle, data, bytes);
      if (status != Status::Ok)
        return status;
    }
    if (bytes != 0)
      std::memcpy(target.data(), data, bytes);
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    if (inner_) {
      const Status status = inner_->destroyResource(handle);
      if (status != Status::Ok)
        return status;
    }
    textures_.erase(handle);
    buffers_.erase(handle);
    if (state_.texture == handle)
      state_.texture = 0;
    if (stream_ == handle)
      stream_ = 0;
    if (indices_ == handle)
      indices_ = 0;
    return Status::Ok;
  }

  Status saveState(BackendState *state) const override {
    if (!state)
      return Status::InvalidArgument;
    if (inner_) {
      const Status status = inner_->saveState(state);
      if (status != Status::Ok)
        return status;
    } else {
      *state = state_;
    }
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    if (inner_) {
      const Status status = inner_->restoreState(state);
      if (status != Status::Ok)
        return status;
    }
    state_ = state;
    applyState();
    return Status::Ok;
  }

  void setStream(u64 handle, UINT stride, DWORD fvf) {
    stream_ = handle;
    streamStride_ = stride;
    streamFvf_ = fvf;
  }
  void setIndices(u64 handle) { indices_ = handle; }
  u64 stream() const { return stream_; }
  u64 indices() const { return indices_; }
  UINT streamStride() const { return streamStride_; }
  DWORD streamFvf() const { return streamFvf_; }

  Status clear(const Color &color, float depth) override {
    if (!raster_)
      return Status::NoDevice;
    if (inner_) {
      const Status status = inner_->clear(color, depth);
      if (status != Status::Ok)
        return status;
    }
    raster_->clear(color, depth);
    return Status::Ok;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer = 0, const u32 *indices = nullptr,
              size_t indexCount = 0) override {
    if (!raster_)
      return Status::NoDevice;
    std::vector<BackendVertex> source;
    if (vertices && count) {
      source.assign(vertices, vertices + count);
    } else if (vertexBuffer) {
      const auto it = buffers_.find(vertexBuffer);
      if (it == buffers_.end())
        return Status::InvalidArgument;
      const std::vector<u8> &bytes = it->second.view ? *it->second.view : it->second.bytes;
      const size_t stride = it->second.stride ? it->second.stride : fvfStride(it->second.fvf);
      if (stride == 0 || bytes.size() < stride)
        return Status::InvalidArgument;
      const size_t total = bytes.size() / stride;
      if (!decodeFvf8(bytes.data(), static_cast<DWORD>(stride), it->second.fvf, total, &source))
        return Status::InvalidArgument;
    } else {
      return Status::InvalidArgument;
    }

    std::vector<BackendVertex> expanded;
    if (indices && indexCount) {
      expanded.reserve(indexCount);
      for (size_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= source.size())
          return Status::InvalidArgument;
        expanded.push_back(source[indices[i]]);
      }
    } else {
      expanded = source;
    }

    if (inner_ && !expanded.empty()) {
      const Status status = inner_->draw(primitive, expanded.data(), expanded.size());
      if (status != Status::Ok)
        return status;
    }

    std::vector<Vertex> rasterVertices;
    rasterVertices.reserve(expanded.size());
    for (const BackendVertex &vertex : expanded)
      rasterVertices.push_back({vertex.position, vertex.normal, vertex.diffuse, vertex.u, vertex.v});
    const auto *rasterData = rasterVertices.data();
    const size_t rasterCount = rasterVertices.size();
    if (primitive == BackendPrimitive::PointList) {
      raster_->drawPoints(rasterData, rasterCount);
      return Status::Ok;
    }
    if (primitive == BackendPrimitive::LineList) {
      raster_->drawLines(rasterData, rasterCount);
      return Status::Ok;
    }
    if (primitive == BackendPrimitive::TriangleList) {
      raster_->drawTriangles(rasterData, rasterCount);
      return Status::Ok;
    }
    std::vector<Vertex> triangles;
    if (primitive == BackendPrimitive::TriangleStrip) {
      for (size_t i = 0; i + 2 < rasterCount; ++i) {
        if (i % 2 == 0) {
          triangles.push_back(rasterData[i]);
          triangles.push_back(rasterData[i + 1]);
        } else {
          triangles.push_back(rasterData[i + 1]);
          triangles.push_back(rasterData[i]);
        }
        triangles.push_back(rasterData[i + 2]);
      }
    } else if (primitive == BackendPrimitive::TriangleFan) {
      for (size_t i = 1; i + 1 < rasterCount; ++i) {
        triangles.push_back(rasterData[0]);
        triangles.push_back(rasterData[i]);
        triangles.push_back(rasterData[i + 1]);
      }
    } else {
      return Status::InvalidArgument;
    }
    raster_->drawTriangles(triangles.data(), triangles.size());
    return Status::Ok;
  }

  Status present() override { return inner_ ? inner_->present() : Status::Ok; }
  Surface *frontSurface() override { return target_; }

  Surface *textureSurface(u64 handle) const {
    if (handle == 0)
      return nullptr;
    const auto it = textures_.find(handle);
    return it == textures_.end() ? nullptr : it->second.surface;
  }

private:
  void applyState() {
    if (!raster_)
      return;
    raster_->setTransform(TransformState::World, state_.world);
    raster_->setTransform(TransformState::View, state_.view);
    raster_->setTransform(TransformState::Projection, state_.projection);
    raster_->setViewport(state_.viewport);
    raster_->setScissor(state_.scissor);
    raster_->setCullMode(state_.cull);
    raster_->setBlendMode(state_.blend);
    raster_->setTexture(textureSurface(state_.texture));
    raster_->setTextureFilter(state_.filter);
    raster_->setWrapMode(state_.wrap);
    raster_->setDepthTest(state_.depthTest);
    raster_->setDepthWrite(state_.depthWrite);
    raster_->setAlphaTest(state_.alphaTest);
    raster_->setFog(state_.fogEnabled, state_.fogColor, state_.fogStart, state_.fogEnd);
    raster_->setMaterial(state_.material);
    raster_->setAmbientLight(state_.ambient);
    for (size_t i = 0; i < state_.lights.size(); ++i) {
      if (state_.lightEnabled[i])
        raster_->setLight(static_cast<int>(i), state_.lights[i]);
      else
        raster_->disableLight(static_cast<int>(i));
    }
  }

  Surface *target_ = nullptr;
  Rasterizer *raster_ = nullptr;
  BackendState state_;
  u64 nextHandle_ = 1;
  u64 stream_ = 0;
  u64 indices_ = 0;
  UINT streamStride_ = 0;
  DWORD streamFvf_ = 0;
  std::unordered_map<u64, BackendTextureRecord> textures_;
  std::unordered_map<u64, BackendBufferRecord> buffers_;
  std::unique_ptr<Backend> inner_;
  BackendKind kind_ = BackendKind::Software;
  const char *reason_ = nullptr;
};

TextureObject *createTexture(int version, UINT width, UINT height);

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

#if defined(_WIN32)
using VulkanLibrary = HMODULE;
VulkanLibrary loadVulkanLibrary() { return LoadLibraryA("vulkan-1.dll"); }
template <typename Fn> Fn resolveVulkan(VulkanLibrary library, const char *name) {
  return reinterpret_cast<Fn>(GetProcAddress(library, name));
}
void closeVulkanLibrary(VulkanLibrary library) { FreeLibrary(library); }
#else
using VulkanLibrary = void *;
VulkanLibrary loadVulkanLibrary() { return dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL); }
template <typename Fn> Fn resolveVulkan(VulkanLibrary library, const char *name) {
  return reinterpret_cast<Fn>(dlsym(library, name));
}
void closeVulkanLibrary(VulkanLibrary library) { dlclose(library); }
#endif

struct VulkanProbe {
  bool loader = false;
  bool device = false;
  std::string reason;
};

VulkanProbe probeVulkan() {
  VulkanProbe result;
  VulkanLibrary library = loadVulkanLibrary();
  if (!library) {
    result.reason = "Vulkan loader library is not installed";
    return result;
  }
  result.loader = true;
  using CreateInstanceFn = int (OV_STDCALL *)(const void *, const void *, void **);
  using EnumerateFn = int (OV_STDCALL *)(void *, u32 *, void **);
  using DestroyInstanceFn = void (OV_STDCALL *)(void *, void *);
  auto create = resolveVulkan<CreateInstanceFn>(library, "vkCreateInstance");
  auto enumerate = resolveVulkan<EnumerateFn>(library, "vkEnumeratePhysicalDevices");
  auto destroy = resolveVulkan<DestroyInstanceFn>(library, "vkDestroyInstance");
  if (!create || !enumerate || !destroy) {
    result.reason = "Vulkan loader is missing required core entry points";
    closeVulkanLibrary(library);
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
    closeVulkanLibrary(library);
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
    result.reason.clear();
  }
  destroy(instance, nullptr);
  closeVulkanLibrary(library);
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
    if ((src == 5 && dst == 6) || (src == 1 && dst == 3))
      out.blend = BlendMode::Alpha;
    else if (src == 2 && dst == 2)
      out.blend = BlendMode::Additive;
    else if ((src == 3 && dst == 1) || (src == 9 && dst == 1))
      out.blend = BlendMode::Multiply;
    else if ((src == 1 && dst == 1) || (src == 2 && dst == 1) || src == 0 || dst == 0)
      out.blend = BlendMode::None;
    else
      out.blend = BlendMode::Multiply;
    break;
  }
  case abi::D3DRS_CULLMODE:
    // D3DCULL_NONE=1, D3DCULL_CW=2, D3DCULL_CCW=3.
    out.cull = value == 2   ? CullMode::Clockwise
               : value == 3 ? CullMode::CounterClockwise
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
ULONG OV_STDCALL bufferAddRef(void *face);
ULONG OV_STDCALL bufferRelease(void *face);
void releaseD3D8BlockRefs(SavedState8 &block);
ULONG OV_STDCALL stateBlockAddRef(void *face);
ULONG OV_STDCALL queryAddRef(void *face);
size_t fvfStride(DWORD fvf);
Status updateBuffer9(BufferObject *buffer);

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

constexpr char kD3D8SoftwareDriver[] = "OpenVoodoo software rasterizer";
constexpr char kD3D8SoftwareDescription[] = "OpenVoodoo D3D8 software adapter";
constexpr abi::D3DDisplayMode kD3D8Modes[] = {{640, 480, 60, abi::D3DFMT_A8R8G8B8}};
constexpr UINT kD3D8ModeCount = sizeof(kD3D8Modes) / sizeof(kD3D8Modes[0]);

bool d3d8SoftwareFormat(DWORD format) {
  return format == abi::D3DFMT_A8R8G8B8 || format == abi::D3DFMT_X8R8G8B8;
}

bool d3d8DeviceType(UINT deviceType) {
  return deviceType == abi::D3DDEVTYPE_HAL || deviceType == abi::D3DDEVTYPE_REF;
}

HRESULT OV_STDCALL d3d8AdapterIdentifier(void *, UINT adapter, DWORD flags,
                                         abi::D3DAdapterIdentifier8 *identifier) {
  if (!identifier)
    return E_INVALIDARG;
  if (adapter != 0 || (flags & ~abi::D3DENUM_NO_WHQL_LEVEL) != 0)
    return abi::D3DERR_INVALIDCALL;
  std::memset(identifier, 0, sizeof(*identifier));
  std::strcpy(identifier->driver, kD3D8SoftwareDriver);
  std::strcpy(identifier->description, kD3D8SoftwareDescription);
  return S_OK;
}

UINT OV_STDCALL d3d8AdapterModeCount(void *, UINT adapter) {
  return adapter == 0 ? kD3D8ModeCount : 0;
}

HRESULT OV_STDCALL d3d8EnumAdapterModes(void *, UINT adapter, UINT mode,
                                        abi::D3DDisplayMode *result) {
  if (!result)
    return E_INVALIDARG;
  if (adapter != 0 || mode >= kD3D8ModeCount)
    return abi::D3DERR_INVALIDCALL;
  *result = kD3D8Modes[mode];
  return S_OK;
}

HRESULT OV_STDCALL d3d8CheckDeviceMultiSampleType(void *, UINT adapter, UINT deviceType,
                                                  DWORD format, BOOL windowed, DWORD sampleType) {
  (void)windowed; // No WSI is involved, so the shim has no windowed-only modes.
  if (adapter != 0 || !d3d8DeviceType(deviceType))
    return abi::D3DERR_INVALIDCALL;
  if (!d3d8SoftwareFormat(format) || sampleType != abi::D3DMULTISAMPLE_NONE)
    return abi::D3DERR_NOTAVAILABLE;
  return S_OK;
}

HRESULT OV_STDCALL d3d8CheckDepthStencilMatch(void *, UINT adapter, UINT deviceType, DWORD,
                                              DWORD, DWORD) {
  if (adapter != 0 || !d3d8DeviceType(deviceType))
    return abi::D3DERR_INVALIDCALL;
  // The rasterizer has an internal depth test but no selectable D3D depth-stencil format.
  return abi::D3DERR_NOTAVAILABLE;
}

void *OV_STDCALL d3d8AdapterMonitor(void *, UINT) { return nullptr; }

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

HRESULT OV_STDCALL deviceDisplayMode9(void *, UINT, abi::D3DDisplayMode *mode) {
  return deviceDisplayMode(nullptr, mode);
}

DeviceObject *makeDevice(int version, D3DObject *d3d, const Vtbl *vtbl) {
  auto *device = new DeviceObject();
  device->version = version;
  device->d3d = d3d;
  device->face = {vtbl, device};
  if (version == 7)
    initD3D7(device);
  if (version == 8) {
    BackendKind kind = BackendKind::Software;
    const char *reason = "backend factory unavailable";
    auto selected = selectD3D8Backend(&kind, &reason);
    auto *backend = new D3D8Backend(device->target, device->raster);
    backend->adopt(std::move(selected), kind, reason);
    device->backend.reset(backend);
  }
  d3dAddRef(&d3d->face);
  return device;
}

void initD3D8Backend(DeviceObject *device) {
  auto *backend = static_cast<D3D8Backend *>(device->backend.get());
  backend->initialize({device->target.width(), device->target.height(), device->target.format()});
  device->d3d8State = BackendState{};
  device->d3d8State.viewport = {0, 0, device->target.width(), device->target.height()};
  device->d3d8State.scissor = device->d3d8State.viewport;
  device->d3d8State.filter = TextureFilter::Bilinear;
  device->d3d8State.wrap = WrapMode::Repeat;
  device->d3d8State.depthTest = true;
  device->d3d8State.depthWrite = true;
  device->d3d8State.material = Material{};
  backend->restoreState(device->d3d8State);
  device->raster.setShading(Shading::Gouraud);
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

HRESULT OV_STDCALL d3dCreateDevice89(void *face, UINT adapter, UINT deviceType, void *window,
                                     DWORD flags, abi::D3DPresentParameters *pp, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  D3DObject *d3d = asD3D(face);
  if (deviceType != abi::D3DDEVTYPE_HAL && deviceType != abi::D3DDEVTYPE_REF)
    return abi::D3DERR_INVALIDCALL;
  auto *device = makeDevice(d3d->version, d3d,
                            d3d->version == 8 ? &DeviceObject::vtbl8 : &DeviceObject::vtbl9);
  device->adapterOrdinal = adapter;
  device->deviceType = deviceType;
  device->focusWindow = window;
  device->behaviorFlags = flags;
  if (pp && pp->backBufferWidth && pp->backBufferHeight) {
    device->target.create(static_cast<int>(pp->backBufferWidth),
                          static_cast<int>(pp->backBufferHeight), PixelFormat::ARGB8888);
    device->raster.resize();
  }
  // No hardware backend is published yet; HAL and REF both use the documented software path.
  if (d3d->version == 8)
    initD3D8Backend(device);
  if (d3d->version == 9)
    initD3d9Backend(device);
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
    // Children share this flag to reject GetDevice calls after destruction.
    if (device->alive)
      *device->alive = false;
    D3DObject *d3d = device->d3d;
    releaseDeviceTexture(device);
    releaseD3D7Resources7(device);
    if (device->version == 8) {
      for (auto &entry : device->stateBlocks8)
        releaseD3D8BlockRefs(entry.second);
    }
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
  DeviceObject *device = asDevice(face);
  if (device->version == 8) {
    if (device->backend->clear(makeColor(color), depth) != Status::Ok)
      return E_FAIL;
  } else {
    device->raster.clear(makeColor(color), depth);
  }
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
    // D3DCULL_NONE=1, D3DCULL_CW=2, D3DCULL_CCW=3 (published D3D7/8/9 values).
    device->raster.setCullMode(value == 2   ? CullMode::Clockwise
                               : value == 3 ? CullMode::CounterClockwise
                                            : CullMode::None);
    break;
  case abi::D3DRS_SRCBLEND:
  case abi::D3DRS_DESTBLEND: {
    const DWORD src = device->states[abi::D3DRS_SRCBLEND];
    const DWORD dst = device->states[abi::D3DRS_DESTBLEND];
    // Published D3DBLEND values (D3D7/8/9); legacy 0 means unset/none.
    if ((src == 5 && dst == 6) || (src == 1 && dst == 3))
      device->raster.setBlendMode(BlendMode::Alpha);
    else if (src == 2 && dst == 2)
      device->raster.setBlendMode(BlendMode::Additive);
    else if ((src == 3 && dst == 1) || (src == 9 && dst == 1))
      device->raster.setBlendMode(BlendMode::Multiply);
    else if ((src == 1 && dst == 1) || (src == 2 && dst == 1) || src == 0 || dst == 0)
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
    return S_OK;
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

TextureObject *createSurfaceView(DeviceObject *device, const Surface &source) {
  auto *texture = new TextureObject();
  texture->version = 8;
  texture->device = device;
  texture->deviceAlive = device->alive;
  if (!texture->surface.create(source.width(), source.height(), source.format())) {
    delete texture;
    return nullptr;
  }
  const size_t bytes = static_cast<size_t>(source.width()) * bytesPerPixel(source.format());
  const size_t total = bytes * static_cast<size_t>(source.height());
  if (total != 0)
    std::memcpy(texture->surface.pixels(), source.pixels(), total);
  texture->face = {&TextureObject::vtbl8, texture};
  texture->surfaceFace8 = {&TextureObject::surfaceVtbl8, texture};
  texture->surfaceFace9 = {&TextureObject::surfaceVtbl9, texture};
  texture->keeper = std::shared_ptr<TextureObject>(texture);
  return texture;
}

HRESULT OV_STDCALL deviceTestCooperativeLevel8(void *) { return S_OK; }

UINT OV_STDCALL deviceGetAvailableTextureMem8(void *) { return 64u * 1024 * 1024; }

HRESULT OV_STDCALL devicePresent8(void *face, const Rect *, const Rect *, void *, const void *) {
  DeviceObject *device = asDevice(face);
  return device->backend->present() == Status::Ok ? S_OK : E_FAIL;
}

HRESULT OV_STDCALL deviceReset8(void *face, abi::D3DPresentParameters *pp) {
  DeviceObject *device = asDevice(face);
  if (pp && pp->backBufferWidth && pp->backBufferHeight) {
    if (!device->target.create(static_cast<int>(pp->backBufferWidth),
                               static_cast<int>(pp->backBufferHeight), PixelFormat::ARGB8888))
      return abi::D3DERR_INVALIDCALL;
    device->raster.resize();
  }
  initD3D8Backend(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetBackBuffer8(void *face, UINT backBuffer, DWORD type, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (backBuffer != 0 || type != 0)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  Surface *front = device->backend ? device->backend->frontSurface() : nullptr;
  if (!front)
    return abi::D3DERR_INVALIDCALL;
  TextureObject *view = createSurfaceView(device, *front);
  if (!view)
    return abi::D3DERR_INVALIDCALL;
  *result = &view->surfaceFace8;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetFrontBuffer8(void *face, void *destination) {
  if (!destination)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  TextureObject *target = asSurface(destination);
  const Surface *front = device->backend ? device->backend->frontSurface() : nullptr;
  if (!front || !target->surface.blit(*front, Rect{0, 0, front->width(), front->height()},
                                      Rect{0, 0, target->surface.width(), target->surface.height()}))
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceCopyRects8(void *, void *srcFace, const Rect *srcRects, UINT count,
                                    void *dstFace, const Point *dstPoints) {
  if (!srcFace || !dstFace)
    return E_INVALIDARG;
  TextureObject *source = asSurface(srcFace);
  TextureObject *destination = asSurface(dstFace);
  if (count == 0)
    return destination->surface.blit(
               source->surface, Rect{0, 0, source->surface.width(), source->surface.height()},
               Rect{0, 0, destination->surface.width(), destination->surface.height()})
               ? S_OK
               : abi::D3DERR_INVALIDCALL;
  if (!srcRects || !dstPoints)
    return E_INVALIDARG;
  for (UINT i = 0; i < count; ++i) {
    const Rect &src = srcRects[i];
    const Point &dst = dstPoints[i];
    const Rect target{dst.x, dst.y, dst.x + (src.right - src.left),
                      dst.y + (src.bottom - src.top)};
    if (!destination->surface.blit(source->surface, src, target))
      return abi::D3DERR_INVALIDCALL;
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceUpdateTexture8(void *, void *sourceFace, void *destinationFace) {
  if (!sourceFace || !destinationFace)
    return E_INVALIDARG;
  TextureObject *source = asTexture(sourceFace);
  TextureObject *destination = asTexture(destinationFace);
  if (!destination->device || !destination->deviceAlive || !*destination->deviceAlive ||
      !destination->backendHandle || source->surface.width() != destination->surface.width() ||
      source->surface.height() != destination->surface.height())
    return abi::D3DERR_INVALIDCALL;
  return static_cast<D3D8Backend *>(destination->device->backend.get())
                 ->updateTexture(destination->backendHandle, destination->surface.width(),
                                 destination->surface.height(), source->surface.pixels()) ==
             Status::Ok
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceSetRenderTarget8(void *, void *target, void *) {
  return target ? abi::D3DERR_INVALIDCALL : S_OK;
}

HRESULT OV_STDCALL deviceGetRenderTarget8(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  Surface *front = device->backend ? device->backend->frontSurface() : nullptr;
  if (!front)
    return abi::D3DERR_INVALIDCALL;
  TextureObject *view = createSurfaceView(device, *front);
  if (!view)
    return abi::D3DERR_INVALIDCALL;
  *result = &view->surfaceFace8;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetDepthStencilSurface8(void *, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateSurface8(void *face, UINT width, UINT height, DWORD, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!width || !height)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  Surface surface(static_cast<int>(width), static_cast<int>(height), PixelFormat::ARGB8888);
  surface.clear({0, 0, 0, 255});
  TextureObject *view = createSurfaceView(device, surface);
  if (!view)
    return abi::D3DERR_INVALIDCALL;
  *result = &view->surfaceFace8;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRenderTarget8(void *face, UINT width, UINT height, DWORD format,
                                             DWORD, DWORD, void **result) {
  return deviceCreateSurface8(face, width, height, format, result);
}

HRESULT OV_STDCALL deviceCreateDepthStencilSurface8(void *face, UINT width, UINT height,
                                                    DWORD format, DWORD, void **result) {
  return deviceCreateSurface8(face, width, height, format, result);
}

struct D3DRasterStatus8 {
  BOOL inVBlank;
  UINT scanLine;
};

HRESULT OV_STDCALL deviceGetRasterStatus8(void *, D3DRasterStatus8 *status) {
  if (!status)
    return E_INVALIDARG;
  *status = {0, 0};
  return S_OK;
}

struct D3DCreationParameters8 {
  UINT adapterOrdinal;
  UINT deviceType;
  void *focusWindow;
  DWORD behaviorFlags;
};

HRESULT OV_STDCALL deviceGetCreationParameters8(void *face, D3DCreationParameters8 *parameters) {
  if (!parameters)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *parameters = {device->adapterOrdinal, device->deviceType, device->focusWindow,
                 device->behaviorFlags};
  return S_OK;
}

HRESULT OV_STDCALL deviceSetGammaRamp8(void *face, DWORD, const u16 *ramp) {
  if (!ramp)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  std::memcpy(device->gammaRamp.data(), ramp, device->gammaRamp.size() * sizeof(u16));
  return S_OK;
}

HRESULT OV_STDCALL deviceGetGammaRamp8(void *face, u16 *ramp) {
  if (!ramp)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  std::memcpy(ramp, device->gammaRamp.data(), device->gammaRamp.size() * sizeof(u16));
  return S_OK;
}

HRESULT OV_STDCALL deviceValidateDevice8(void *, DWORD *passes) {
  if (!passes)
    return E_INVALIDARG;
  *passes = 1;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetInfo8(void *, DWORD, void *info, DWORD bytes) {
  if (!info)
    return E_INVALIDARG;
  std::memset(info, 0, bytes);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTextureStageState(void *face, DWORD stage, DWORD state, DWORD value) {
  DeviceObject *device = asDevice(face);
  if (stage < 16 && state <= (device->version == 7 ? 31u : abi::D3DTSS_CONSTANT))
    device->stageStates[stage][state] = value;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetTextureStageState(void *face, DWORD stage, DWORD state, DWORD *value) {
  if (!value)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *value = stage < 16 && state <= (device->version == 7 ? 31u : abi::D3DTSS_CONSTANT)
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
  // Slots 22/1/2/25/26 are stdcall shims; calling them through a cdecl pointer
  // leaves the Win32 stack unbalanced and corrupts the caller.
  using GetDesc = HRESULT (OV_STDCALL *)(void *, abi::SurfaceDesc2 *);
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
  using Release = ULONG (OV_STDCALL *)(void *);
  auto **table = reinterpret_cast<Fn **>(face);
  const auto release = reinterpret_cast<Release>((*table)[2]);
  if (release)
    release(face);
}

void addRefSurfaceFace7(void *face) {
  if (!face)
    return;
  using AddRef = ULONG (OV_STDCALL *)(void *);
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
      device->d7->backend->destroyResource(state.texture);
      state.texture = 0;
    }
    if (!state.texture) {
      device->d7->backend->createTexture(view.width, view.height, PixelFormat::ARGB8888,
                                         pixels.data(), &state.texture);
    }
    addRefSurfaceFace7(texture);
  } else {
    if (state.texture) {
      device->d7->backend->destroyResource(state.texture);
      state.texture = 0;
    }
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
  if (stage != 0 || !device->d7)
    return E_FAIL;
  if (!device->d7->boundSurface)
    return S_OK;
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

bool primitive8(DWORD type, BackendPrimitive *out) {
  if (!out)
    return false;
  input::Reason reason = input::Reason::None;
  const Status status = input::mapD3DPrimitive(type, out, &reason);
  d3d8LastReason = status == Status::Ok ? input::Reason::None : reason;
  return status == Status::Ok;
}

bool vertexCount8(DWORD type, DWORD primitives, size_t *out) {
  size_t per = 0;
  size_t extra = 0;
  switch (type) {
  case abi::D3DPT_POINTLIST: per = 1; break;
  case abi::D3DPT_LINELIST: per = 2; break;
  case abi::D3DPT_LINESTRIP: per = 1; extra = 1; break;
  case abi::D3DPT_TRIANGLELIST: per = 3; break;
  case abi::D3DPT_TRIANGLESTRIP: per = 1; extra = 2; break;
  case abi::D3DPT_TRIANGLEFAN: per = 1; extra = 2; break;
  default: return false;
  }
  if (per && primitives > (std::numeric_limits<size_t>::max() - extra) / per)
    return false;
  *out = static_cast<size_t>(primitives) * per + extra;
  return true;
}

Light backendLight(const abi::D3DLight7 &light) {
  Light value;
  value.type = light.type == abi::D3DLIGHT_POINT ? LightType::Point : LightType::Directional;
  value.position = {light.position.x, light.position.y, light.position.z, 1};
  value.direction = {light.direction.x, light.direction.y, light.direction.z, 0};
  value.diffuse = fromColorValue(light.diffuse);
  value.specular = fromColorValue(light.specular);
  value.range = light.range;
  value.attenuation0 = light.attenuation0;
  value.attenuation1 = light.attenuation1;
  value.attenuation2 = light.attenuation2;
  return value;
}

Status rebuildD3D8State(DeviceObject *device) {
  // The shim stores its own cull/blend shortcuts; translate them to the published
  // D3D values the adapter expects instead of passing raw slots through.
  input::D3DStateInput in;
  in.base.world = device->raster.transform(TransformState::World);
  in.base.view = device->raster.transform(TransformState::View);
  in.base.projection = device->raster.transform(TransformState::Projection);
  in.base.viewport = device->raster.viewport();
  in.base.scissor = in.base.viewport;
  in.base.filter = TextureFilter::Bilinear;
  in.base.wrap = WrapMode::Repeat;
  in.base.material = device->material;
  in.base.ambient = makeColor(device->states[kAmbient]);
  for (size_t i = 0; i < in.base.lights.size(); ++i) {
    in.base.lights[i] = backendLight(device->lights[i]);
    in.base.lightEnabled[i] = device->d3d8LightEnabled[i];
  }
  // Flat shading stays on the CPU mirror; it is not a backend state.
  in.base.texture = device->texture ? device->texture->backendHandle : 0;
  const auto copy = [&](DWORD from, u32 to) { in.render[to] = device->states[from]; };
  const DWORD depth = device->states[abi::D3DRS_ZENABLE];
  in.render[input::d3d::RsZEnable] = depth == 2 ? 2 : depth != 0 ? 1 : 0;
  copy(abi::D3DRS_ZWRITEENABLE, input::d3d::RsZWriteEnable);
  copy(abi::D3DRS_ALPHATESTENABLE, input::d3d::RsAlphaTestEnable);
  copy(kAlphaRef, input::d3d::RsAlphaRef);
  const DWORD cull = device->states[abi::D3DRS_CULLMODE];
  // D3DCULL_NONE=1, D3DCULL_CW=2, D3DCULL_CCW=3 (published D3D8 values).
  in.render[input::d3d::RsCullMode] =
      cull == 0 ? input::d3d::CullNone : cull;
  copy(kAlphaBlendEnable, input::d3d::RsAlphaBlendEnable);
  copy(kFogEnable, input::d3d::RsFogEnable);
  copy(kFogColor, input::d3d::RsFogColor);
  copy(kFogStart, input::d3d::RsFogStart);
  copy(kFogEnd, input::d3d::RsFogEnd);
  copy(abi::D3DRS_SRCBLEND, input::d3d::RsSrcBlend);
  copy(abi::D3DRS_DESTBLEND, input::d3d::RsDestBlend);
  // The CPU mirror only has linear fog, so that is what the backend is told.
  in.render[input::d3d::RsFogMode] = input::d3d::FogLinear;
  DWORD src = in.render[input::d3d::RsSrcBlend];
  DWORD dst = in.render[input::d3d::RsDestBlend];
  // D3D8 uses published D3DBLEND values; 0 means unset.
  if (src == 0)
    src = input::d3d::BlendOne;
  if (dst == 0)
    dst = input::d3d::BlendZero;
  if (in.render[input::d3d::RsAlphaBlendEnable] != 0) {
    input::Reason blendReason = input::Reason::None;
    ov::BlendMode blendMode = ov::BlendMode::None;
    if (input::mapD3DBlendPair(src, dst, &blendMode, &blendReason) != Status::Ok) {
      // Transient: apps set blend factors separately. Keep the backend in a
      // safe no-blend state until the pair is representable.
      in.render[input::d3d::RsAlphaBlendEnable] = 0;
    }
  }
  in.render[input::d3d::RsSrcBlend] = src;
  in.render[input::d3d::RsDestBlend] = dst;
  in.textureStage[0][input::d3d::TssMinFilter] = device->stageStates[0][kTssMinFilter];
  in.textureStage[0][input::d3d::TssMagFilter] = device->stageStates[0][kTssMagFilter];
  in.textureStage[0][input::d3d::TssAddressU] = device->stageStates[0][kTssAddressU];
  in.textureStage[0][input::d3d::TssAddressV] = device->stageStates[0][kTssAddressV];
  in.textures[0] = in.base.texture;
  input::Reason reason = input::Reason::None;
  BackendState mapped;
  const Status status = input::mapD3DState(in, &mapped, &reason);
  d3d8LastReason = status == Status::Ok ? input::Reason::None : reason;
  if (status == Status::Ok)
    device->d3d8State = mapped;
  return status;
}

Status syncD3D8(DeviceObject *device) {
  if (!device->backend)
    return Status::Ok;
  const Status status = rebuildD3D8State(device);
  if (status != Status::Ok)
    return status;
  static_cast<D3D8Backend *>(device->backend.get())->restoreState(device->d3d8State);
  device->raster.setShading(device->states[kShadeMode] == 1 ? Shading::Flat : Shading::Gouraud);
  return Status::Ok;
}

HRESULT d3d8MappingResult(Status status) {
  return status == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceSetTransform8(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  const HRESULT result = deviceSetTransform(face, state, matrix);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceMultiplyTransform8(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  const HRESULT result = deviceMultiplyTransform(face, state, matrix);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetViewport8(void *face, const abi::D3DViewport *viewport) {
  const HRESULT result = deviceSetViewport(face, viewport);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetMaterial8(void *face, const abi::D3DMaterial7 *material) {
  const HRESULT result = deviceSetMaterial(face, material);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetLight8(void *face, DWORD index, const abi::D3DLight7 *light) {
  if (!light || index >= 8 || (light->type != abi::D3DLIGHT_POINT &&
                               light->type != abi::D3DLIGHT_SPOT &&
                               light->type != abi::D3DLIGHT_DIRECTIONAL))
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  device->lights[index] = *light;
  device->d3d8LightEnabled[index] = true;
  device->raster.setLight(static_cast<int>(index), backendLight(*light));
  return d3d8MappingResult(syncD3D8(device));
}

HRESULT OV_STDCALL deviceLightEnable8(void *face, DWORD index, BOOL enable) {
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  device->d3d8LightEnabled[index] = enable != 0;
  return d3d8MappingResult(syncD3D8(device));
}

HRESULT OV_STDCALL deviceGetLightEnable8(void *face, DWORD index, BOOL *enable) {
  if (!enable || index >= 8)
    return abi::D3DERR_INVALIDCALL;
  *enable = asDevice(face)->d3d8LightEnabled[index] ? 1 : 0;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetRenderState8(void *face, DWORD state, DWORD value) {
  const HRESULT result = deviceSetRenderState(face, state, value);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetTextureStageState8(void *face, DWORD stage, DWORD state, DWORD value) {
  const HRESULT result = deviceSetTextureStageState(face, stage, state, value);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetTexture8(void *face, DWORD stage, void *texture) {
  const HRESULT result = deviceSetTexture(face, stage, texture);
  return result == S_OK ? d3d8MappingResult(syncD3D8(asDevice(face))) : result;
}

HRESULT OV_STDCALL deviceSetFVF8(void *face, DWORD fvf) {
  asDevice(face)->fvf = fvf;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetVertexShader8(void *face, DWORD handle) {
  return deviceSetFVF8(face, handle);
}

HRESULT OV_STDCALL deviceGetVertexShader8(void *face, DWORD *handle) {
  return deviceGetFVF(face, handle);
}

HRESULT OV_STDCALL deviceSetClipPlane8(void *face, DWORD index, const float *plane) {
  if (index >= 6 || !plane)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  std::memcpy(device->d3d8ClipPlanes[index].data(), plane, 4 * sizeof(float));
  return S_OK;
}

HRESULT OV_STDCALL deviceGetClipPlane8(void *face, DWORD index, float *plane) {
  if (index >= 6 || !plane)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  std::memcpy(plane, device->d3d8ClipPlanes[index].data(), 4 * sizeof(float));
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

// D3D9 render-state tokens follow Wine d3d9types.h; the D3D7 constants in
// d3d_abi.h intentionally keep their older values for the older devices.
constexpr DWORD d3d9FogEnable = 28;
constexpr DWORD d3d9FogColor = 34;
constexpr DWORD d3d9FogStart = 36;
constexpr DWORD d3d9FogEnd = 37;
constexpr DWORD d3d9Ambient = 139;
constexpr DWORD d3d9ScissorEnable = 174;
constexpr DWORD d3d9AlphaRef = 24;
constexpr DWORD d3d9AlphaBlendEnable = 11;
constexpr DWORD d3d9FogMode = 38;
constexpr DWORD d3d9AddressU = 1;
constexpr DWORD d3d9AddressV = 2;
constexpr DWORD d3d9MagFilter = 5;
constexpr DWORD d3d9MinFilter = 6;

float d3d9Float(DWORD bits) {
  float value = 0;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

DWORD d3d9FloatBits(float value) {
  DWORD bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

Light d3d9Light(const abi::D3DLight7 &light) {
  Light value;
  value.type = light.type == abi::D3DLIGHT_POINT ? LightType::Point : LightType::Directional;
  value.position = {light.position.x, light.position.y, light.position.z, 1};
  value.direction = {light.direction.x, light.direction.y, light.direction.z, 0};
  value.diffuse = fromColorValue(light.diffuse);
  value.specular = fromColorValue(light.specular);
  value.range = light.range;
  value.attenuation0 = light.attenuation0;
  value.attenuation1 = light.attenuation1;
  value.attenuation2 = light.attenuation2;
  return value;
}

abi::D3DLight7 d3d9AbiLight(const Light &light) {
  abi::D3DLight7 value{};
  value.type = light.type == LightType::Point ? abi::D3DLIGHT_POINT : abi::D3DLIGHT_DIRECTIONAL;
  value.diffuse = toColorValue(light.diffuse);
  value.specular = toColorValue(light.specular);
  value.ambient = toColorValue({0, 0, 0, 255});
  value.position = {light.position.x, light.position.y, light.position.z};
  value.direction = {light.direction.x, light.direction.y, light.direction.z};
  value.range = light.range;
  value.attenuation0 = light.attenuation0;
  value.attenuation1 = light.attenuation1;
  value.attenuation2 = light.attenuation2;
  return value;
}

// Applies a BackendState to the legacy mirror so D3D9 getters stay consistent.
void applyBackendState9(DeviceObject *device, const BackendState &state) {
  device->backendState = state;
  device->raster.setTransform(TransformState::World, state.world);
  device->raster.setTransform(TransformState::View, state.view);
  device->raster.setTransform(TransformState::Projection, state.projection);
  device->raster.setViewport(state.viewport);
  device->raster.setScissor(state.scissor);
  device->raster.setCullMode(state.cull);
  device->raster.setBlendMode(state.blend);
  device->raster.setTextureFilter(state.filter);
  device->raster.setWrapMode(state.wrap);
  device->raster.setDepthTest(state.depthTest);
  device->raster.setDepthWrite(state.depthWrite);
  device->raster.setAlphaTest(state.alphaTest);
  device->raster.setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
  device->raster.setMaterial(state.material);
  device->raster.setAmbientLight(state.ambient);
  for (size_t i = 0; i < state.lights.size(); ++i) {
    device->lights[i] = d3d9AbiLight(state.lights[i]);
    device->lightEnabled[i] = state.lightEnabled[i];
    if (state.lightEnabled[i])
      device->raster.setLight(static_cast<int>(i), state.lights[i]);
    else
      device->raster.disableLight(static_cast<int>(i));
  }
  device->material = state.material;
  device->textureHandle = state.texture;
  const Rect &scissor = device->states[d3d9ScissorEnable] ? state.scissor : state.viewport;
  device->raster.setScissor(scissor);
}

void d3d9SetInputReason(DeviceObject *device, input::Reason reason) {
  if (device)
    device->inputReason = reason == input::Reason::None ? nullptr : input::reasonName(reason);
}

HRESULT d3d9InputFailure(DeviceObject *device, input::Reason reason) {
  d3d9SetInputReason(device, reason);
  return abi::D3DERR_INVALIDCALL;
}

Status d3d9MapFvfVertices(const void *data, size_t bytes, size_t stride, DWORD fvf,
                          std::vector<BackendVertex> *out, input::Reason *reason) {
  if (!data || bytes == 0 || !out) {
    if (reason)
      *reason = input::Reason::InvalidArgument;
    return Status::InvalidArgument;
  }
  return input::mapFvfVertices(data, bytes, stride, fvf, out, reason);
}

Status d3d9ValidateFvf(DWORD fvf, input::Reason *reason) {
  if (fvf == 0) {
    if (reason)
      *reason = input::Reason::None;
    return Status::Ok;
  }
  size_t bytes = fvfStride(fvf);
  if (bytes == 0)
    bytes = 1;
  std::vector<u8> scratch(bytes, 0);
  std::vector<BackendVertex> decoded;
  return d3d9MapFvfVertices(scratch.data(), scratch.size(), 0, fvf, &decoded, reason);
}

Status d3d9ValidatePixelFormat(DWORD format, PixelFormat *mapped, input::Reason *reason) {
  if (!mapped) {
    if (reason)
      *reason = input::Reason::InvalidArgument;
    return Status::InvalidArgument;
  }
  const Status status = input::mapD3DFormat(format, mapped, reason);
  if (status != Status::Ok)
    return status;
  // The D3D9 shim keeps an ARGB8888 CPU mirror; accepting another backend
  // format here would silently reinterpret LockRect bytes.
  if (*mapped != PixelFormat::ARGB8888) {
    if (reason)
      *reason = input::Reason::InvalidFormat;
    return Status::Unsupported;
  }
  return Status::Ok;
}

HRESULT OV_STDCALL deviceSetFVF9(void *face, DWORD fvf);

Status buildBackendState9(const DeviceObject *device, BackendState *state, input::Reason *reason) {
  if (!state) {
    if (reason)
      *reason = input::Reason::InvalidArgument;
    return Status::InvalidArgument;
  }
  // D3D9 state is translated by ov::input using its published tokens; the shim's
  // D3D9-specific slots (alpha ref, fog start/end, sampler states) are moved first.
  input::D3DStateInput translated;
  input::LegacyRasterizerState &base = translated.base;
  base.world = device->raster.transform(TransformState::World);
  base.view = device->raster.transform(TransformState::View);
  base.projection = device->raster.transform(TransformState::Projection);
  base.viewport = device->raster.viewport();
  base.scissor = device->backendState.scissor;
  base.cull = device->backendState.cull;
  base.blend = device->backendState.blend;
  base.filter = device->backendState.filter;
  base.wrap = device->backendState.wrap;
  base.depthTest = device->backendState.depthTest;
  base.depthWrite = device->backendState.depthWrite;
  base.alphaTest = device->backendState.alphaTest;
  base.fogEnabled = device->backendState.fogEnabled;
  base.fogColor = device->backendState.fogColor;
  base.fogStart = device->backendState.fogStart;
  base.fogEnd = device->backendState.fogEnd;
  base.material = device->material;
  base.ambient = makeColor(device->states[d3d9Ambient]);
  for (size_t i = 0; i < base.lights.size(); ++i) {
    base.lights[i] = d3d9Light(device->lights[i]);
    base.lightEnabled[i] = device->lightEnabled[i];
  }
  base.shading = Shading::Gouraud;

  const DWORD zEnable = device->states[abi::D3DRS_ZENABLE];
  // Legacy state blocks store arbitrary nonzero ZENABLE values; only D3DZB_USEW
  // needs a distinct (unsupported) token.
  translated.render[input::d3d::RsZEnable] =
      zEnable == 0 ? 0 : zEnable == 2 ? 2 : 1;
  translated.render[input::d3d::RsZWriteEnable] = device->states[abi::D3DRS_ZWRITEENABLE];
  translated.render[input::d3d::RsAlphaTestEnable] = device->states[abi::D3DRS_ALPHATESTENABLE];
  translated.render[input::d3d::RsAlphaRef] = device->states[d3d9AlphaRef];
  const DWORD src = device->states[abi::D3DRS_SRCBLEND] ? device->states[abi::D3DRS_SRCBLEND]
                                                       : input::d3d::BlendOne;
  const DWORD dst = device->states[abi::D3DRS_DESTBLEND] ? device->states[abi::D3DRS_DESTBLEND]
                                                        : input::d3d::BlendZero;
  translated.render[input::d3d::RsSrcBlend] = src;
  translated.render[input::d3d::RsDestBlend] = dst;
  bool alphaBlend = device->states[d3d9AlphaBlendEnable] != 0 || src != input::d3d::BlendOne ||
                    dst != input::d3d::BlendZero;
  if (alphaBlend) {
    input::Reason blendReason = input::Reason::None;
    ov::BlendMode blendMode = ov::BlendMode::None;
    if (input::mapD3DBlendPair(src, dst, &blendMode, &blendReason) != Status::Ok) {
      // Transient: blend factors are set separately. Keep the backend in a
      // safe no-blend state until the pair is representable.
      alphaBlend = false;
    }
  }
  translated.render[input::d3d::RsAlphaBlendEnable] = alphaBlend ? 1 : 0;
  translated.render[input::d3d::RsCullMode] = device->states[abi::D3DRS_CULLMODE];
  translated.render[input::d3d::RsFogEnable] = device->states[d3d9FogEnable];
  translated.render[input::d3d::RsFogColor] = device->states[d3d9FogColor];
  translated.render[input::d3d::RsFogMode] =
      device->states[d3d9FogMode] ? device->states[d3d9FogMode] : input::d3d::FogLinear;
  // Unset D3D9 fog distances use adapter defaults. A state setter can be called
  // before its pair is valid; keep the transient state representable so the
  // existing setter/state-block contract is unchanged.
  float fogStart = device->states[d3d9FogStart] ? d3d9Float(device->states[d3d9FogStart]) : 0.0f;
  float fogEnd = device->states[d3d9FogEnd] ? d3d9Float(device->states[d3d9FogEnd]) : 1.0f;
  if (device->states[d3d9FogEnable] && !(fogEnd > fogStart)) {
    if (!device->states[d3d9FogEnd])
      fogEnd = fogStart + 1.0f;
    else if (!device->states[d3d9FogStart])
      fogStart = fogEnd - 1.0f;
  }
  translated.render[input::d3d::RsFogStart] = d3d9FloatBits(fogStart);
  translated.render[input::d3d::RsFogEnd] = d3d9FloatBits(fogEnd);
  translated.textureStage[0][input::d3d::TssAddressU] = device->samplerStates[0][d3d9AddressU];
  translated.textureStage[0][input::d3d::TssAddressV] = device->samplerStates[0][d3d9AddressV];
  translated.textureStage[0][input::d3d::TssMinFilter] = device->samplerStates[0][d3d9MinFilter];
  translated.textureStage[0][input::d3d::TssMagFilter] = device->samplerStates[0][d3d9MagFilter];
  translated.textures[0] = device->textureHandle;

  const Status status = input::mapD3DState(translated, state, reason);
  if (status != Status::Ok)
    return status;
  state->scissor = device->states[d3d9ScissorEnable] ? state->scissor : state->viewport;
  return Status::Ok;
}

Status syncBackend9(DeviceObject *device) {
  if (!device || device->version != 9 || !device->backend)
    return Status::Ok;
  BackendState state;
  input::Reason reason = input::Reason::None;
  const Status status = buildBackendState9(device, &state, &reason);
  if (status != Status::Ok) {
    d3d9SetInputReason(device, reason);
    return status;
  }
  if (device->backend->restoreState(state) != Status::Ok) {
    d3d9SetInputReason(device, input::Reason::BackendError);
    return Status::RuntimeError;
  }
  device->backendState = state;
  return Status::Ok;
}

void captureState9(const DeviceObject *device, SavedState &out) {
  captureState(device, out);
  BackendState backend;
  input::Reason reason = input::Reason::None;
  out.backend = buildBackendState9(device, &backend, &reason) == Status::Ok ? backend
                                                                           : device->backendState;
  out.clipStatus = device->clipStatus;
  std::memcpy(out.lightEnabled, device->lightEnabled, sizeof(out.lightEnabled));
  std::memcpy(out.samplerStates, device->samplerStates, sizeof(out.samplerStates));
  out.full = true;
}

void applyState9(DeviceObject *device, const SavedState &in) {
  applyState(device, in);
  if (!in.full)
    return;
  device->clipStatus = in.clipStatus;
  std::memcpy(device->lightEnabled, in.lightEnabled, sizeof(device->lightEnabled));
  std::memcpy(device->samplerStates, in.samplerStates, sizeof(device->samplerStates));
  applyBackendState9(device, in.backend);
  if (device->backend)
    device->backend->restoreState(in.backend);
  device->texture.reset();
  device->raster.setTexture(nullptr);
  if (device->textureHandle) {
    const auto it = device->textureByHandle.find(device->textureHandle);
    if (it != device->textureByHandle.end())
      device->texture = it->second.lock();
    if (device->texture)
      device->raster.setTexture(&device->texture->surface);
  }
}

void applyRenderState9(DeviceObject *device, DWORD state, DWORD value) {
  switch (state) {
  case abi::D3DRS_ZENABLE:
    device->raster.setDepthTest(value != 0);
    break;
  case abi::D3DRS_ZWRITEENABLE:
    device->raster.setDepthWrite(value != 0);
    break;
  case abi::D3DRS_ALPHATESTENABLE:
    device->raster.setAlphaTest(value ? static_cast<u8>(device->states[d3d9AlphaRef]) : 0);
    break;
  case d3d9AlphaRef:
    if (device->states[abi::D3DRS_ALPHATESTENABLE])
      device->raster.setAlphaTest(static_cast<u8>(value));
    break;
  case abi::D3DRS_CULLMODE:
    device->raster.setCullMode(value == 2 ? CullMode::Clockwise
                               : value == 3 ? CullMode::CounterClockwise
                                            : CullMode::None);
    break;
  case abi::D3DRS_SRCBLEND:
  case abi::D3DRS_DESTBLEND: {
    const DWORD src = device->states[abi::D3DRS_SRCBLEND] ? device->states[abi::D3DRS_SRCBLEND] : 2;
    const DWORD dst = device->states[abi::D3DRS_DESTBLEND] ? device->states[abi::D3DRS_DESTBLEND] : 1;
    // Published D3DBLEND values; ONE,ZERO and ZERO,ZERO are no-blend.
    if ((src == 5 && dst == 6) || (src == 1 && dst == 3))
      device->raster.setBlendMode(BlendMode::Alpha);
    else if (src == 2 && dst == 2)
      device->raster.setBlendMode(BlendMode::Additive);
    else if ((src == 2 && dst == 1) || (src == 1 && dst == 1))
      device->raster.setBlendMode(BlendMode::None);
    else
      device->raster.setBlendMode(BlendMode::Multiply);
    break;
  }
  case d3d9FogEnable:
  case d3d9FogColor:
  case d3d9FogStart:
  case d3d9FogEnd:
    device->raster.setFog(device->states[d3d9FogEnable] != 0,
                          makeColor(device->states[d3d9FogColor]),
                          d3d9Float(device->states[d3d9FogStart]),
                          d3d9Float(device->states[d3d9FogEnd]));
    break;
  case d3d9Ambient:
    device->raster.setAmbientLight(makeColor(value));
    break;
  case d3d9ScissorEnable:
    device->raster.setScissor(value ? device->backendState.scissor : device->raster.viewport());
    break;
  default:
    break;
  }
}

HRESULT OV_STDCALL deviceSetRenderState9(void *face, DWORD state, DWORD value) {
  DeviceObject *device = asDevice(face);
  if (state >= 512)
    return abi::D3DERR_INVALIDCALL;
  device->states[state] = value;
  applyRenderState9(device, state, value);
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTransform9(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  const HRESULT result = deviceSetTransform(face, state, matrix);
  if (result != S_OK)
    return result;
  return syncBackend9(asDevice(face)) == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceMultiplyTransform9(void *face, DWORD state, const abi::D3DMatrix *matrix) {
  if (!matrix)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  const TransformState target = transformState(state);
  Mat4 value{};
  std::memcpy(value.m, matrix->m, sizeof(value.m));
  device->raster.setTransform(target, Mat4::multiply(device->raster.transform(target), value));
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetViewport9(void *face, const abi::D3DViewport *viewport) {
  const HRESULT result = deviceSetViewport(face, viewport);
  if (result != S_OK)
    return result;
  return syncBackend9(asDevice(face)) == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceSetMaterial9(void *face, const abi::D3DMaterial7 *material) {
  const HRESULT result = deviceSetMaterial(face, material);
  if (result != S_OK)
    return result;
  return syncBackend9(asDevice(face)) == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceSetLight9(void *face, DWORD index, const abi::D3DLight7 *light) {
  if (!light || index >= 8)
    return abi::D3DERR_INVALIDCALL;
  if (light->type != abi::D3DLIGHT_POINT && light->type != abi::D3DLIGHT_SPOT &&
      light->type != abi::D3DLIGHT_DIRECTIONAL)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  const bool enabled = device->lightEnabled[index];
  const HRESULT result = deviceSetLight(face, index, light);
  if (result != S_OK)
    return result;
  device->lightEnabled[index] = enabled;
  if (enabled)
    device->raster.setLight(static_cast<int>(index), d3d9Light(device->lights[index]));
  else
    device->raster.disableLight(static_cast<int>(index));
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceLightEnable9(void *face, DWORD index, int enable) {
  if (index >= 8)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  device->lightEnabled[index] = enable != 0;
  if (enable)
    device->raster.setLight(static_cast<int>(index), d3d9Light(device->lights[index]));
  else
    device->raster.disableLight(static_cast<int>(index));
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetLightEnable9(void *face, DWORD index, int *enable) {
  if (!enable || index >= 8)
    return abi::D3DERR_INVALIDCALL;
  *enable = asDevice(face)->lightEnabled[index] ? 1 : 0;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTexture9(void *face, DWORD stage, void *texture) {
  const HRESULT result = deviceSetTexture(face, stage, texture);
  if (result != S_OK)
    return result;
  DeviceObject *device = asDevice(face);
  device->textureHandle = device->texture ? device->texture->backendTexture : 0;
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetTextureStageState9(void *face, DWORD stage, DWORD state, DWORD value) {
  const HRESULT result = deviceSetTextureStageState(face, stage, state, value);
  if (result != S_OK)
    return result;
  return syncBackend9(asDevice(face)) == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceSetSamplerState9(void *face, DWORD sampler, DWORD state, DWORD value) {
  DeviceObject *device = asDevice(face);
  if (sampler >= 16 || state >= 16)
    return abi::D3DERR_INVALIDCALL;
  device->samplerStates[sampler][state] = value;
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetSamplerState9(void *face, DWORD sampler, DWORD state, DWORD *value) {
  if (!value || sampler >= 16 || state >= 16)
    return abi::D3DERR_INVALIDCALL;
  *value = asDevice(face)->samplerStates[sampler][state];
  return S_OK;
}

HRESULT OV_STDCALL deviceSetScissorRect9(void *face, const Rect *rect) {
  if (!rect)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  device->backendState.scissor = *rect;
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetScissorRect9(void *face, Rect *rect) {
  if (!rect)
    return E_INVALIDARG;
  *rect = asDevice(face)->backendState.scissor;
  return S_OK;
}

HRESULT OV_STDCALL deviceClear9(void *face, DWORD rectCount, Rect *rects, DWORD flags, DWORD color,
                                float depth, DWORD stencil) {
  (void)rectCount;
  (void)rects;
  (void)stencil;
  DeviceObject *device = asDevice(face);
  if (flags & 1)
    device->target.clear(makeColor(color));
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  const Status status = device->backend ? device->backend->clear(makeColor(color), depth)
                                         : Status::RuntimeError;
  if (status != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  ++device->eventSerial;
  return S_OK;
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
  // Legacy Begin/EndStateBlock recording keeps D3D7-era state semantics.
  captureState(device, device->stateBlocks[id]);
  device->recording = false;
  *handle = id;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateStateBlock(void *face, DWORD type, DWORD *handle) {
  DeviceObject *device = asDevice(face);
  if (!handle)
    return stateBlockArgError(device, E_INVALIDARG);
  if (device->version >= 8 &&
      (type != abi::D3DSBT_ALL && type != abi::D3DSBT_PIXELSTATE &&
       type != abi::D3DSBT_VERTEXSTATE))
    return abi::D3DERR_INVALIDCALL;
  if (device->version == 8 && device->recording)
    return abi::D3DERR_INVALIDCALL;
  const DWORD id = device->nextStateBlock++;
  if (device->version == 9)
    captureState9(device, device->stateBlocks[id]);
  else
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
  if (device->version == 9)
    applyState9(device, it->second);
  else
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
  if (device->version == 9)
    captureState9(device, it->second);
  else
    captureState(device, it->second);
  return S_OK;
}

HRESULT OV_STDCALL deviceDeleteStateBlock(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  return device->stateBlocks.erase(handle) ? S_OK : stateBlockArgError(device, E_INVALIDARG);
}

void releaseD3D8BlockRefs(SavedState8 &block) {
  if (block.texture) {
    textureRelease(&block.texture->face);
    block.texture.reset();
  }
  if (block.stream) {
    bufferRelease(&block.stream->face);
    block.stream.reset();
  }
  if (block.indices) {
    bufferRelease(&block.indices->face);
    block.indices.reset();
  }
}

void captureState8(DeviceObject *device, SavedState8 &out, bool full) {
  SavedState8 previous = out;
  out.full = full;
  out.texture.reset();
  out.stream.reset();
  out.indices.reset();
  captureState(device, out.base);
  syncD3D8(device);
  out.backend = device->d3d8State;
  out.lightEnabled = device->d3d8LightEnabled;
  out.clipPlanes = device->d3d8ClipPlanes;
  for (int i = 0; i < 3; ++i)
    out.transforms[i] = device->raster.transform(static_cast<TransformState>(i));
  out.viewport = device->raster.viewport();
  out.material = device->material;
  out.shading = device->states[kShadeMode] == 1 ? Shading::Flat : Shading::Gouraud;
  if (full) {
    out.texture = device->texture;
    out.stream = device->stream;
    out.indices = device->indices;
    out.streamStride = device->stride;
    out.baseVertexIndex = device->baseVertexIndex;
    out.indexFormat = device->indexFormat;
    if (out.texture)
      textureAddRef(&out.texture->face);
    if (out.stream)
      bufferAddRef(&out.stream->face);
    if (out.indices)
      bufferAddRef(&out.indices->face);
  }
  if (previous.texture)
    textureRelease(&previous.texture->face);
  if (previous.stream)
    bufferRelease(&previous.stream->face);
  if (previous.indices)
    bufferRelease(&previous.indices->face);
}

void applyState8(DeviceObject *device, const SavedState8 &in) {
  applyState(device, in.base);
  if (in.full) {
    if (device->texture != in.texture) {
      releaseDeviceTexture(device);
      if (in.texture) {
        textureAddRef(&in.texture->face);
        device->texture = in.texture;
      }
    }
    device->stream = in.stream;
    device->indices = in.indices;
    device->stride = in.streamStride;
    device->baseVertexIndex = in.baseVertexIndex;
    device->indexFormat = in.indexFormat;
    device->d3d8LightEnabled = in.lightEnabled;
    device->d3d8ClipPlanes = in.clipPlanes;
    for (int i = 0; i < 3; ++i)
      device->raster.setTransform(static_cast<TransformState>(i), in.transforms[i]);
    device->raster.setViewport(in.viewport);
    device->raster.setScissor(in.viewport);
    device->material = in.material;
    device->raster.setMaterial(in.material);
  }
  syncD3D8(device);
  auto *backend = static_cast<D3D8Backend *>(device->backend.get());
  backend->setStream(device->stream ? device->stream->backendHandle : 0, device->stride,
                     device->stream ? device->stream->fvf : 0);
  backend->setIndices(device->indices ? device->indices->backendHandle : 0);
  device->raster.setShading(in.shading);
}

HRESULT OV_STDCALL deviceBeginStateBlock8(void *face) {
  DeviceObject *device = asDevice(face);
  if (device->recording)
    return abi::D3DERR_INVALIDCALL;
  device->recording = true;
  return S_OK;
}

HRESULT OV_STDCALL deviceEndStateBlock8(void *face, DWORD *handle) {
  DeviceObject *device = asDevice(face);
  if (!handle)
    return abi::D3DERR_INVALIDCALL;
  *handle = 0;
  if (!device->recording)
    return abi::D3DERR_INVALIDCALL;
  const DWORD id = device->nextStateBlock++;
  captureState8(device, device->stateBlocks8[id], false);
  device->recording = false;
  *handle = id;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateStateBlock8(void *face, DWORD type, DWORD *handle) {
  DeviceObject *device = asDevice(face);
  if (!handle)
    return abi::D3DERR_INVALIDCALL;
  *handle = 0;
  if (type != abi::D3DSBT_ALL && type != abi::D3DSBT_PIXELSTATE &&
      type != abi::D3DSBT_VERTEXSTATE)
    return abi::D3DERR_INVALIDCALL;
  if (device->recording)
    return abi::D3DERR_INVALIDCALL;
  const DWORD id = device->nextStateBlock++;
  captureState8(device, device->stateBlocks8[id], true);
  *handle = id;
  return S_OK;
}

HRESULT OV_STDCALL deviceApplyStateBlock8(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  if (handle == 0)
    return S_OK;
  if (device->recording)
    return abi::D3DERR_INVALIDCALL;
  const auto it = device->stateBlocks8.find(handle);
  if (it == device->stateBlocks8.end())
    return abi::D3DERR_INVALIDCALL;
  applyState8(device, it->second);
  return S_OK;
}

HRESULT OV_STDCALL deviceCaptureStateBlock8(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  if (device->recording)
    return abi::D3DERR_INVALIDCALL;
  const auto it = device->stateBlocks8.find(handle);
  if (it == device->stateBlocks8.end())
    return abi::D3DERR_INVALIDCALL;
  captureState8(device, it->second, it->second.full);
  return S_OK;
}

HRESULT OV_STDCALL deviceDeleteStateBlock8(void *face, DWORD handle) {
  DeviceObject *device = asDevice(face);
  const auto it = device->stateBlocks8.find(handle);
  if (it == device->stateBlocks8.end())
    return abi::D3DERR_INVALIDCALL;
  releaseD3D8BlockRefs(it->second);
  device->stateBlocks8.erase(it);
  return S_OK;
}

StateBlockObject *makeStateBlock(DeviceObject *device, bool full = true) {
  auto *block = new StateBlockObject();
  block->device = device;
  deviceAddRef(&device->face);
  if (full && device->version == 9)
    captureState9(device, block->saved);
  else
    captureState(device, block->saved);
  block->face = {&StateBlockObject::vtbl9, block};
  return block;
}

HRESULT OV_STDCALL deviceCreateStateBlock9(void *face, DWORD type, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (type != abi::D3DSBT_ALL && type != abi::D3DSBT_PIXELSTATE &&
      type != abi::D3DSBT_VERTEXSTATE)
    return abi::D3DERR_INVALIDCALL;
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
  // Legacy recording restores render state only, as D3D7/8 callers expect.
  *result = &makeStateBlock(device, false)->face;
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
  if (block->device->version == 9)
    captureState9(block->device, block->saved);
  else
    captureState(block->device, block->saved);
  return S_OK;
}

HRESULT OV_STDCALL stateBlockApply(void *face) {
  StateBlockObject *block = asStateBlock(face);
  if (!block)
    return E_INVALIDARG;
  if (block->device->version == 9)
    applyState9(block->device, block->saved);
  else
    applyState(block->device, block->saved);
  return S_OK;
}

bool validQueryType9(DWORD type) {
  return type == 4 || type == 5 || type == 6 || (type >= 8 && type <= 19);
}

DWORD queryDataSize9(DWORD type) {
  switch (type) {
  case 4:
    return 12;
  case 5:
  case 13:
  case 14:
  case 15:
  case 16:
  case 17:
  case 18:
  case 19:
    return 16;
  case 6:
    return 8;
  case 10:
  case 12:
    return 8;
  case 8:
  case 9:
  case 11:
    return 4;
  default:
    return 0;
  }
}

HRESULT OV_STDCALL deviceCreateQuery9(void *face, DWORD type, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!validQueryType9(type))
    return abi::D3DERR_INVALIDCALL;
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
  return query ? queryDataSize9(query->type) : 0;
}

HRESULT OV_STDCALL queryIssue(void *face, DWORD flags) {
  QueryObject *query = asQuery(face);
  if (!query)
    return E_INVALIDARG;
  // Windows issues END with bit 0; the legacy core test uses bit 1. Both sample here.
  if (flags != 1 && flags != 2)
    return abi::D3DERR_INVALIDCALL;
  if (flags == 1) {
    query->began = true;
    query->eventStart = query->device->eventSerial;
    return S_OK;
  }
  query->ended = true;
  query->issued = true;
  if (!query->began)
    query->eventStart = query->device->eventSerial;
  query->result = 0;
  return S_OK;
}

HRESULT OV_STDCALL queryGetData(void *face, void *data, DWORD size, DWORD flags) {
  QueryObject *query = asQuery(face);
  if (!query || !data || (flags & ~1u))
    return E_INVALIDARG;
  const DWORD bytes = queryDataSize9(query->type);
  if (size < std::max<DWORD>(4, bytes))
    return E_INVALIDARG;
  if (!query->issued || !query->ended)
    return S_FALSE;
  if (query->type != 8)
    return abi::D3DERR_NOTAVAILABLE;
  const DWORD eventResult = query->device->eventSerial > query->eventStart ? 1u : 0u;
  std::memcpy(data, &eventResult, sizeof(eventResult));
  return S_OK;
}

HRESULT setStreamSource(void *face, void *stream, UINT stride) {
  DeviceObject *device = asDevice(face);
  if (stream) {
    auto *f = static_cast<Face *>(stream);
    if (!f || f->vtbl != &BufferObject::vtbl8)
      return abi::D3DERR_INVALIDCALL;
    BufferObject *buffer = asBuffer(stream);
    if (buffer->version != 8 || buffer->format != 0)
      return abi::D3DERR_INVALIDCALL;
    device->stream = std::static_pointer_cast<BufferObject>(buffer->keeper);
    device->stride = stride;
    device->fvf = buffer->fvf;
    if (device->version == 8)
      static_cast<D3D8Backend *>(device->backend.get())
          ->setStream(buffer->backendHandle, stride, buffer->fvf);
  } else {
    device->stream.reset();
    device->stride = stride;
    device->fvf = 0;
    if (device->version == 8)
      static_cast<D3D8Backend *>(device->backend.get())->setStream(0, 0, 0);
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetStreamSource(void *face, UINT streamNumber, void *stream, UINT stride) {
  if (streamNumber != 0)
    return abi::D3DERR_INVALIDCALL;
  return setStreamSource(face, stream, stride);
}

HRESULT OV_STDCALL deviceSetStreamSource9(void *face, UINT streamNumber, void *stream, UINT,
                                          UINT stride) {
  if (streamNumber != 0)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  if (!stream) {
    device->stream.reset();
    device->streamBuffer = 0;
    device->streamVertexCount = 0;
    device->stride = stride;
    return S_OK;
  }
  if (static_cast<Face *>(stream)->vtbl != &BufferObject::vtbl89)
    return abi::D3DERR_INVALIDCALL;
  BufferObject *buffer = asBuffer(stream);
  if (buffer->version != 9 || buffer->format != 0)
    return abi::D3DERR_INVALIDCALL;
  std::vector<BackendVertex> decoded;
  input::Reason reason = input::Reason::None;
  const Status status = d3d9MapFvfVertices(buffer->bytes.data(), buffer->bytes.size(), stride,
                                           buffer->fvf, &decoded, &reason);
  if (status != Status::Ok)
    return d3d9InputFailure(device, reason);
  device->stream = std::static_pointer_cast<BufferObject>(buffer->keeper);
  device->fvf = buffer->fvf;
  device->streamBuffer = buffer->backendBuffer;
  device->streamVertexCount = decoded.size();
  device->stride = stride;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetStreamSource9(void *face, UINT streamNumber, void **stream,
                                          UINT *offset, UINT *stride) {
  if (!stream || !offset || !stride)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  if (streamNumber != 0)
    return abi::D3DERR_INVALIDCALL;
  *stream = nullptr;
  if (offset)
    *offset = 0;
  *stride = device->stride;
  if (!device->stream)
    return S_OK;
  *stream = &device->stream->face;
  bufferAddRef(*stream);
  return S_OK;
}

HRESULT OV_STDCALL deviceSetIndices9(void *face, void *indices) {
  DeviceObject *device = asDevice(face);
  if (!indices) {
    device->indices.reset();
    return S_OK;
  }
  if (static_cast<Face *>(indices)->vtbl != &BufferObject::vtbl89)
    return abi::D3DERR_INVALIDCALL;
  BufferObject *buffer = asBuffer(indices);
  if (buffer->version != 9 || (buffer->format != d3d9Index16 && buffer->format != d3d9Index32))
    return abi::D3DERR_INVALIDCALL;
  device->indices = std::static_pointer_cast<BufferObject>(buffer->keeper);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetIndices9(void *face, void **indices) {
  if (!indices)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *indices = device->indices ? &device->indices->face : nullptr;
  if (*indices)
    bufferAddRef(*indices);
  return S_OK;
}

HRESULT OV_STDCALL bufferUnlock9(void *face) {
  BufferObject *buffer = asBuffer(face);
  if (buffer->device && buffer->deviceAlive && *buffer->deviceAlive &&
      buffer->device->version == 9)
    return updateBuffer9(buffer) == Status::Ok ? S_OK : abi::D3DERR_INVALIDCALL;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetStreamSource8(void *face, UINT streamNumber, void **result, UINT *stride) {
  if (!result || !stride)
    return E_INVALIDARG;
  if (streamNumber != 0)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  *result = nullptr;
  *stride = device->stride;
  if (device->stream) {
    *result = &device->stream->face;
    bufferAddRef(*result);
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceSetIndices8(void *face, void *indices, UINT baseVertexIndex) {
  DeviceObject *device = asDevice(face);
  if (!indices) {
    device->indices.reset();
    device->indexFormat = 0;
    device->baseVertexIndex = baseVertexIndex;
    return S_OK;
  }
  if (static_cast<Face *>(indices)->vtbl != &BufferObject::vtbl8)
    return abi::D3DERR_INVALIDCALL;
  BufferObject *buffer = asBuffer(indices);
  if (buffer->version != 8 || (buffer->format != kIndex16 && buffer->format != kIndex32))
    return abi::D3DERR_INVALIDCALL;
  device->indices = std::static_pointer_cast<BufferObject>(buffer->keeper);
  device->indexFormat = buffer->format;
  device->baseVertexIndex = baseVertexIndex;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetIndices8(void *face, void **result, UINT *baseVertexIndex) {
  if (!result || !baseVertexIndex)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  *result = nullptr;
  *baseVertexIndex = device->baseVertexIndex;
  if (device->indices) {
    *result = &device->indices->face;
    bufferAddRef(*result);
  }
  return S_OK;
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

bool decodeFvf8(const u8 *data, DWORD stride, DWORD fvf, size_t count,
                std::vector<BackendVertex> *out) {
  if (!out || !data || count == 0)
    return false;
  const size_t step = stride ? stride : fvfStride(fvf);
  if (step == 0 || count > std::numeric_limits<size_t>::max() / step)
    return false;
  input::Reason reason = input::Reason::None;
  const Status status = input::mapFvfVertices(data, count * step, step, fvf, out, &reason);
  d3d8LastReason = status == Status::Ok ? input::Reason::None : reason;
  return status == Status::Ok;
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

HRESULT submitD3D8(DeviceObject *device, DWORD primitiveType, const BackendVertex *vertices,
                   size_t count, u64 vertexBuffer, const u32 *indices, size_t indexCount) {
  BackendPrimitive primitive;
  if (!primitive8(primitiveType, &primitive) || !device->backend)
    return abi::D3DERR_INVALIDCALL;
  return device->backend->draw(primitive, vertices, count, vertexBuffer, indices, indexCount) ==
                 Status::Ok
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT drawPrimitive8(DeviceObject *device, DWORD primitiveType, DWORD startVertex,
                       DWORD primitiveCount) {
  if (!device->stream || !primitiveCount)
    return abi::D3DERR_INVALIDCALL;
  size_t needed = 0;
  const size_t required = fvfStride(device->fvf);
  const size_t step = device->stride ? device->stride : required;
  if (!required || step < required || !vertexCount8(primitiveType, primitiveCount, &needed))
    return abi::D3DERR_INVALIDCALL;
  const size_t availableVertices = device->stream->bytes.size() / step;
  if (startVertex > availableVertices || needed > availableVertices - startVertex)
    return abi::D3DERR_INVALIDCALL;
  std::vector<u32> indices(needed);
  for (size_t i = 0; i < needed; ++i)
    indices[i] = static_cast<u32>(startVertex + i);
  return submitD3D8(device, primitiveType, nullptr, 0, device->stream->backendHandle,
                    indices.data(), indices.size());
}

HRESULT drawPrimitiveUP8(DeviceObject *device, DWORD primitiveType, DWORD primitiveCount,
                         const void *data, DWORD stride) {
  size_t needed = 0;
  if (!primitiveCount || !data || !vertexCount8(primitiveType, primitiveCount, &needed))
    return abi::D3DERR_INVALIDCALL;
  if (!vertexRangeValid(static_cast<const u8 *>(data), stride, needed, device->fvf,
                        std::numeric_limits<size_t>::max()))
    return abi::D3DERR_INVALIDCALL;
  std::vector<BackendVertex> vertices;
  if (!decodeFvf8(static_cast<const u8 *>(data), stride, device->fvf, needed, &vertices))
    return abi::D3DERR_INVALIDCALL;
  return submitD3D8(device, primitiveType, vertices.data(), vertices.size(), 0, nullptr, 0);
}

bool indexSize8(DWORD format, size_t *size) {
  if (format == kIndex16) {
    *size = 2;
    return true;
  }
  if (format == kIndex32) {
    *size = 4;
    return true;
  }
  return false;
}

HRESULT drawIndexed8(DeviceObject *device, DWORD primitiveType, DWORD minIndex, DWORD numVertices,
                     DWORD startIndex, DWORD primitiveCount) {
  if (!device->stream || !device->indices || !primitiveCount || !numVertices)
    return abi::D3DERR_INVALIDCALL;
  size_t needed = 0;
  size_t indexBytes = 0;
  const size_t required = fvfStride(device->fvf);
  const size_t step = device->stride ? device->stride : required;
  if (!required || step < required || !indexSize8(device->indexFormat, &indexBytes) ||
      !vertexCount8(primitiveType, primitiveCount, &needed) ||
      minIndex > std::numeric_limits<DWORD>::max() - numVertices)
    return abi::D3DERR_INVALIDCALL;
  const size_t availableIndices = device->indices->bytes.size() / indexBytes;
  const size_t availableVertices = device->stream->bytes.size() / step;
  if (startIndex > availableIndices || needed > availableIndices - startIndex)
    return abi::D3DERR_INVALIDCALL;
  const u8 *source = device->indices->bytes.data() + static_cast<size_t>(startIndex) * indexBytes;
  std::vector<u32> indices(needed);
  for (size_t i = 0; i < needed; ++i) {
    u32 value = 0;
    if (indexBytes == 2) {
      u16 narrow = 0;
      std::memcpy(&narrow, source + i * 2, sizeof(narrow));
      value = narrow;
    } else {
      std::memcpy(&value, source + i * 4, sizeof(value));
    }
    const u64 adjusted = static_cast<u64>(value) + device->baseVertexIndex;
    if (adjusted < minIndex || adjusted >= static_cast<u64>(minIndex) + numVertices ||
        adjusted >= availableVertices)
      return abi::D3DERR_INVALIDCALL;
    indices[i] = static_cast<u32>(adjusted);
  }
  return submitD3D8(device, primitiveType, nullptr, 0, device->stream->backendHandle,
                    indices.data(), indices.size());
}

HRESULT drawIndexedUP8(DeviceObject *device, DWORD primitiveType, DWORD minIndex,
                       DWORD numVertices, DWORD primitiveCount, const void *indexData,
                       DWORD indexFormat, const void *vertices, DWORD stride) {
  size_t needed = 0;
  size_t indexBytes = 0;
  if (!indexData || !vertices || !primitiveCount || !numVertices ||
      !vertexCount8(primitiveType, primitiveCount, &needed) ||
      !indexSize8(indexFormat, &indexBytes) ||
      minIndex > std::numeric_limits<DWORD>::max() - numVertices)
    return abi::D3DERR_INVALIDCALL;
  if (!vertexRangeValid(static_cast<const u8 *>(vertices), stride, numVertices, device->fvf,
                        std::numeric_limits<size_t>::max()))
    return abi::D3DERR_INVALIDCALL;
  std::vector<BackendVertex> source;
  if (!decodeFvf8(static_cast<const u8 *>(vertices), stride, device->fvf, numVertices, &source))
    return abi::D3DERR_INVALIDCALL;
  std::vector<BackendVertex> expanded;
  expanded.reserve(needed);
  for (size_t i = 0; i < needed; ++i) {
    u32 index = 0;
    if (indexBytes == 2) {
      u16 narrow = 0;
      std::memcpy(&narrow, static_cast<const u8 *>(indexData) + i * 2, sizeof(narrow));
      index = narrow;
    } else {
      std::memcpy(&index, static_cast<const u8 *>(indexData) + i * 4, sizeof(index));
    }
    if (index < minIndex || index >= minIndex + numVertices)
      return abi::D3DERR_INVALIDCALL;
    expanded.push_back(source[index - minIndex]);
  }
  return submitD3D8(device, primitiveType, expanded.data(), expanded.size(), 0, nullptr, 0);
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitive8(void *face, DWORD primitiveType, DWORD minIndex,
                                               DWORD numVertices, DWORD startIndex,
                                               DWORD primitiveCount) {
  return drawIndexed8(asDevice(face), primitiveType, minIndex, numVertices, startIndex,
                      primitiveCount);
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitiveUP8(void *face, DWORD primitiveType, DWORD minIndex,
                                                 DWORD numVertices, DWORD primitiveCount,
                                                 const void *indexData, DWORD indexFormat,
                                                 const void *vertices, DWORD stride) {
  return drawIndexedUP8(asDevice(face), primitiveType, minIndex, numVertices, primitiveCount,
                        indexData, indexFormat, vertices, stride);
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
  if (device->version == 8)
    return drawPrimitive8(device, primitiveType, startVertex, count);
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
  DeviceObject *device = asDevice(face);
  if (device->version == 8)
    return drawPrimitiveUP8(device, primitiveType, count, vertices, stride);
  return drawVertices(device, static_cast<const u8 *>(vertices), stride, primitiveType,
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

bool d3d9VertexCount(DWORD type, DWORD primitiveCount, size_t &count) {
  switch (type) {
  case abi::D3DPT_POINTLIST:
    count = primitiveCount;
    return true;
  case abi::D3DPT_LINELIST:
    count = static_cast<size_t>(primitiveCount) * 2;
    return true;
  case abi::D3DPT_LINESTRIP:
  case abi::D3DPT_TRIANGLESTRIP:
  case abi::D3DPT_TRIANGLEFAN:
    count = static_cast<size_t>(primitiveCount) + 2;
    return true;
  case abi::D3DPT_TRIANGLELIST:
    count = static_cast<size_t>(primitiveCount) * 3;
    return true;
  default:
    return false;
  }
}

std::vector<BackendVertex> toBackendVertices(const std::vector<Vertex> &vertices) {
  std::vector<BackendVertex> result;
  result.reserve(vertices.size());
  for (const Vertex &vertex : vertices)
    result.push_back(toBackendVertex(vertex));
  return result;
}

void drawMirror9(DeviceObject *device, BackendPrimitive primitive,
                 const std::vector<Vertex> &vertices) {
  if (vertices.empty())
    return;
  switch (primitive) {
  case BackendPrimitive::PointList:
    device->raster.drawPoints(vertices.data(), vertices.size());
    break;
  case BackendPrimitive::LineList:
    device->raster.drawLines(vertices.data(), vertices.size());
    break;
  case BackendPrimitive::TriangleList:
    device->raster.drawTriangles(vertices.data(), vertices.size());
    break;
  case BackendPrimitive::TriangleStrip:
    for (size_t i = 0; i + 2 < vertices.size(); ++i) {
      if ((i & 1) == 0)
        device->raster.drawTriangle(vertices[i], vertices[i + 1], vertices[i + 2]);
      else
        device->raster.drawTriangle(vertices[i + 1], vertices[i], vertices[i + 2]);
    }
    break;
  case BackendPrimitive::TriangleFan:
    for (size_t i = 1; i + 1 < vertices.size(); ++i)
      device->raster.drawTriangle(vertices[0], vertices[i], vertices[i + 1]);
    break;
  }
}

HRESULT submitDraw9(DeviceObject *device, DWORD primitiveType, const std::vector<Vertex> &vertices,
                    u64 vertexBuffer = 0, const std::vector<u32> *indices = nullptr) {
  BackendPrimitive primitive;
  input::Reason reason = input::Reason::None;
  if (input::mapD3DPrimitive(primitiveType, &primitive, &reason) != Status::Ok)
    return d3d9InputFailure(device, reason);
  if (vertices.empty())
    return d3d9InputFailure(device, input::Reason::InvalidArgument);
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  const std::vector<BackendVertex> backendVertices = toBackendVertices(vertices);
  const Status status =
      device->backend
          ? device->backend->draw(primitive, backendVertices.data(), backendVertices.size(),
                                  vertexBuffer, indices ? indices->data() : nullptr,
                                  indices ? indices->size() : 0)
          : Status::RuntimeError;
  if (status != Status::Ok) {
    d3d9SetInputReason(device, input::Reason::BackendError);
    return abi::D3DERR_INVALIDCALL;
  }
  drawMirror9(device, primitive, vertices);
  ++device->eventSerial;
  d3d9SetInputReason(device, input::Reason::None);
  return S_OK;
}

Status registerTexture9(DeviceObject *device, TextureObject *texture) {
  if (!device || device->version != 9 || !device->backend || !texture) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return Status::InvalidArgument;
  }
  texture->device = device;
  texture->deviceAlive = device->alive;
  u64 handle = 0;
  const Status status = device->backend->createTexture(
      texture->surface.width(), texture->surface.height(), texture->surface.format(), nullptr,
      &handle);
  if (status != Status::Ok) {
    d3d9SetInputReason(device, input::Reason::BackendError);
    return status;
  }
  texture->backend = device->backend;
  texture->backendTexture = handle;
  device->textureByHandle[handle] = texture->keeper;
  d3d9SetInputReason(device, input::Reason::None);
  return Status::Ok;
}

void updateTexture9(TextureObject *texture) {
  if (!texture || !texture->backendTexture)
    return;
  if (const std::shared_ptr<Backend> backend = texture->backend.lock())
    backend->updateTexture(texture->backendTexture, texture->surface.width(),
                           texture->surface.height(), texture->surface.pixels());
}

void unregisterTexture9(TextureObject *texture) {
  if (!texture || !texture->backendTexture)
    return;
  if (const std::shared_ptr<Backend> backend = texture->backend.lock())
    backend->destroyResource(texture->backendTexture);
  texture->backendTexture = 0;
  texture->backend.reset();
}

Status backendBufferBytes9(const BufferObject *buffer, std::vector<u8> *result,
                           input::Reason *reason) {
  if (!buffer || !result) {
    if (reason)
      *reason = input::Reason::InvalidArgument;
    return Status::InvalidArgument;
  }
  result->clear();
  if (buffer->format == d3d9Index16 || buffer->format == d3d9Index32) {
    *result = buffer->bytes;
    if (result->empty()) {
      if (reason)
        *reason = input::Reason::InvalidArgument;
      return Status::InvalidArgument;
    }
    return Status::Ok;
  }
  std::vector<BackendVertex> converted;
  const Status status = d3d9MapFvfVertices(buffer->bytes.data(), buffer->bytes.size(), 0,
                                           buffer->fvf, &converted, reason);
  if (status != Status::Ok)
    return status;
  result->resize(converted.size() * sizeof(BackendVertex));
  std::memcpy(result->data(), converted.data(), result->size());
  return Status::Ok;
}

Status registerBuffer9(DeviceObject *device, BufferObject *buffer) {
  if (!device || device->version != 9 || !device->backend || !buffer) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return Status::InvalidArgument;
  }
  buffer->device = device;
  buffer->deviceAlive = device->alive;
  std::vector<u8> data;
  input::Reason reason = input::Reason::None;
  const Status status = backendBufferBytes9(buffer, &data, &reason);
  if (status != Status::Ok) {
    d3d9SetInputReason(device, reason);
    return status;
  }
  u64 handle = 0;
  if (device->backend->createBuffer(data.data(), data.size(), &handle) != Status::Ok) {
    d3d9SetInputReason(device, input::Reason::BackendError);
    return Status::RuntimeError;
  }
  buffer->backend = device->backend;
  buffer->backendBuffer = handle;
  device->bufferByHandle[handle] = buffer->keeper;
  d3d9SetInputReason(device, input::Reason::None);
  return Status::Ok;
}

Status updateBuffer9(BufferObject *buffer) {
  if (!buffer || !buffer->backendBuffer) {
    d3d9SetInputReason(buffer && buffer->device ? buffer->device : nullptr,
                       input::Reason::InvalidHandle);
    return Status::InvalidArgument;
  }
  if (const std::shared_ptr<Backend> backend = buffer->backend.lock()) {
    std::vector<u8> data;
    input::Reason reason = input::Reason::None;
    const Status status = backendBufferBytes9(buffer, &data, &reason);
    if (status != Status::Ok) {
      d3d9SetInputReason(buffer->device, reason);
      return status;
    }
    if (backend->updateBuffer(buffer->backendBuffer, data.data(), data.size()) != Status::Ok) {
      d3d9SetInputReason(buffer->device, input::Reason::BackendError);
      return Status::RuntimeError;
    }
  }
  return Status::Ok;
}

void unregisterBuffer9(BufferObject *buffer) {
  if (!buffer || !buffer->backendBuffer)
    return;
  if (const std::shared_ptr<Backend> backend = buffer->backend.lock())
    backend->destroyResource(buffer->backendBuffer);
  buffer->backendBuffer = 0;
  buffer->backend.reset();
}

Vertex fromBackendVertex9(const BackendVertex &v) {
  return {v.position, v.normal, v.diffuse, v.u, v.v};
}

bool decodeStream9(DeviceObject *device, DWORD startVertex, size_t count,
                   std::vector<Vertex> &vertices) {
  if (!device->stream || count == 0) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return false;
  }
  const size_t required = fvfStride(device->fvf);
  const size_t step = device->stride ? device->stride : required;
  if (required == 0 || step < required) {
    d3d9SetInputReason(device, input::Reason::InvalidFvf);
    return false;
  }
  if (static_cast<size_t>(startVertex) > device->streamVertexCount ||
      count > device->streamVertexCount - startVertex || count > std::numeric_limits<size_t>::max() / step) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return false;
  }
  const size_t offset = static_cast<size_t>(startVertex) * step;
  const size_t bytes = count * step;
  if (offset > device->stream->bytes.size() ||
      bytes > device->stream->bytes.size() - offset) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return false;
  }
  std::vector<BackendVertex> decoded;
  input::Reason reason = input::Reason::None;
  const Status status =
      d3d9MapFvfVertices(device->stream->bytes.data() + offset, bytes, device->stride,
                         device->fvf, &decoded, &reason);
  if (status != Status::Ok || decoded.size() != count) {
    d3d9SetInputReason(device, status == Status::Ok ? input::Reason::InvalidArgument : reason);
    return false;
  }
  vertices.clear();
  vertices.reserve(count);
  for (const BackendVertex &vertex : decoded)
    vertices.push_back(fromBackendVertex9(vertex));
  d3d9SetInputReason(device, input::Reason::None);
  return true;
}

bool decodeIndexData9(const void *data, DWORD format, size_t startIndex, size_t count,
                      std::vector<u32> &indices) {
  if (!data || (format != d3d9Index16 && format != d3d9Index32))
    return false;
  indices.clear();
  indices.reserve(count);
  if (format == d3d9Index16) {
    const auto *source = static_cast<const u16 *>(data);
    for (size_t i = 0; i < count; ++i)
      indices.push_back(source[startIndex + i]);
  } else {
    const auto *source = static_cast<const u32 *>(data);
    for (size_t i = 0; i < count; ++i)
      indices.push_back(source[startIndex + i]);
  }
  return true;
}

bool decodeVertices9(DeviceObject *device, const u8 *data, size_t stride, size_t count, DWORD fvf,
                     size_t available, std::vector<Vertex> &vertices);

// D3DPT_LINESTRIP has no Backend equivalent. Expanding it into independent
// segments draws exactly the requested lines, so non-indexed strips are not
// rejected. Indexed strips still take the named-reason failure path.
bool expandLineStrip(DWORD primitiveType, std::vector<Vertex> &vertices) {
  if (primitiveType != abi::D3DPT_LINESTRIP)
    return false;
  std::vector<Vertex> segments;
  segments.reserve(vertices.size() * 2);
  for (size_t i = 0; i + 1 < vertices.size(); ++i) {
    segments.push_back(vertices[i]);
    segments.push_back(vertices[i + 1]);
  }
  vertices.swap(segments);
  return true;
}

HRESULT OV_STDCALL deviceDrawPrimitive9(void *face, DWORD primitiveType, DWORD startVertex,
                                        DWORD primitiveCount) {
  DeviceObject *device = asDevice(face);
  size_t count = 0;
  std::vector<Vertex> vertices;
  if (!d3d9VertexCount(primitiveType, primitiveCount, count) ||
      !decodeStream9(device, startVertex, count, vertices))
    return abi::D3DERR_INVALIDCALL;
  const bool expanded = expandLineStrip(primitiveType, vertices);
  return submitDraw9(device, expanded ? abi::D3DPT_LINELIST : primitiveType, vertices,
                     expanded ? 0 : device->streamBuffer);
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitive9(void *face, DWORD primitiveType,
                                               int baseVertexIndex, UINT, UINT numVertices,
                                               UINT startIndex, UINT primitiveCount) {
  DeviceObject *device = asDevice(face);
  if (!device->indices || (device->indices->format != d3d9Index16 &&
                           device->indices->format != d3d9Index32))
    return abi::D3DERR_INVALIDCALL;
  size_t indexCount = 0;
  if (!d3d9VertexCount(primitiveType, primitiveCount, indexCount))
    return abi::D3DERR_INVALIDCALL;
  std::vector<Vertex> vertices;
  if (!decodeStream9(device, 0, std::max<size_t>(numVertices, 1), vertices))
    return abi::D3DERR_INVALIDCALL;
  std::vector<u32> indices;
  const size_t available = device->indices->bytes.size() /
                           (device->indices->format == d3d9Index16 ? sizeof(u16) : sizeof(u32));
  if (startIndex > available || indexCount > available - startIndex ||
      !decodeIndexData9(device->indices->bytes.data(), device->indices->format, startIndex,
                        indexCount, indices))
    return abi::D3DERR_INVALIDCALL;
  for (u32 index : indices) {
    const int64_t resolved = static_cast<int64_t>(baseVertexIndex) + index;
    if (resolved < 0 || static_cast<size_t>(resolved) >= vertices.size())
      return abi::D3DERR_INVALIDCALL;
  }
  return submitDraw9(device, primitiveType, vertices, device->streamBuffer, &indices);
}

HRESULT OV_STDCALL deviceDrawPrimitiveUP9(void *face, DWORD primitiveType, UINT primitiveCount,
                                          const void *data, UINT stride) {
  DeviceObject *device = asDevice(face);
  size_t count = 0;
  if (!d3d9VertexCount(primitiveType, primitiveCount, count))
    return abi::D3DERR_INVALIDCALL;
  std::vector<Vertex> vertices;
  if (!decodeVertices9(device, static_cast<const u8 *>(data), stride, count, device->fvf,
                       std::numeric_limits<size_t>::max(), vertices))
    return abi::D3DERR_INVALIDCALL;
  const bool expanded = expandLineStrip(primitiveType, vertices);
  return submitDraw9(device, expanded ? abi::D3DPT_LINELIST : primitiveType, vertices);
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitiveUP9(void *face, DWORD primitiveType, UINT,
                                                 UINT vertexCount, UINT primitiveCount,
                                                 const void *indexData, DWORD indexFormat,
                                                 const void *vertexData, UINT stride) {
  DeviceObject *device = asDevice(face);
  size_t indexCount = 0;
  if (!d3d9VertexCount(primitiveType, primitiveCount, indexCount))
    return abi::D3DERR_INVALIDCALL;
  std::vector<Vertex> vertices;
  if (!decodeVertices9(device, static_cast<const u8 *>(vertexData), stride, vertexCount,
                       device->fvf, std::numeric_limits<size_t>::max(), vertices))
    return abi::D3DERR_INVALIDCALL;
  std::vector<u32> indices;
  if (!decodeIndexData9(indexData, indexFormat, 0, indexCount, indices))
    return abi::D3DERR_INVALIDCALL;
  for (u32 index : indices)
    if (index >= vertices.size())
      return abi::D3DERR_INVALIDCALL;
  return submitDraw9(device, primitiveType, vertices, 0, &indices);
}

bool decodeVertices9(DeviceObject *device, const u8 *data, size_t stride, size_t count, DWORD fvf,
                     size_t available, std::vector<Vertex> &vertices) {
  if (!vertexRangeValid(data, stride, count, fvf, available)) {
    d3d9SetInputReason(device, input::Reason::InvalidArgument);
    return false;
  }
  const size_t step = stride ? stride : fvfStride(fvf);
  std::vector<BackendVertex> decoded;
  input::Reason reason = input::Reason::None;
  const Status status =
      d3d9MapFvfVertices(data, count * step, stride, fvf, &decoded, &reason);
  if (status != Status::Ok || decoded.size() != count) {
    d3d9SetInputReason(device, status == Status::Ok ? input::Reason::InvalidArgument : reason);
    return false;
  }
  vertices.clear();
  vertices.reserve(count);
  for (const BackendVertex &vertex : decoded)
    vertices.push_back(fromBackendVertex9(vertex));
  d3d9SetInputReason(device, input::Reason::None);
  return true;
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

HRESULT OV_STDCALL surfaceGetDevice8(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  TextureObject *texture = asSurface(face);
  if (!texture->device || !texture->deviceAlive || !*texture->deviceAlive)
    return E_FAIL;
  *result = &texture->device->face;
  deviceAddRef(*result);
  return S_OK;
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

HRESULT OV_STDCALL surfaceUnlockRect8(void *face) {
  TextureObject *texture = asSurface(face);
  if (texture->version == 8 && texture->device && texture->deviceAlive &&
      *texture->deviceAlive && texture->backendHandle) {
    static_cast<D3D8Backend *>(texture->device->backend.get())
        ->updateTexture(texture->backendHandle, texture->surface.width(),
                        texture->surface.height(), texture->surface.pixels());
  }
  return S_OK;
}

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

HRESULT OV_STDCALL textureGetDevice8(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  TextureObject *texture = asTexture(face);
  if (!texture->device || !texture->deviceAlive || !*texture->deviceAlive)
    return E_FAIL;
  *result = &texture->device->face;
  deviceAddRef(*result);
  return S_OK;
}

HRESULT surfaceDevice9(TextureObject *texture, void **result) {
  *result = nullptr;
  if (!texture->device || !texture->deviceAlive || !*texture->deviceAlive)
    return E_FAIL;
  *result = &texture->device->face;
  deviceAddRef(*result);
  return S_OK;
}

DWORD OV_STDCALL textureSetPriority8(void *face, DWORD) {
  (void)face;
  return 0;
}

DWORD OV_STDCALL textureGetPriority8(void *face) {
  (void)face;
  return 0;
}

void OV_STDCALL texturePreLoad8(void *) {}

DWORD OV_STDCALL textureGetType8(void *face) {
  (void)face;
  return 3; // D3DRTYPE_TEXTURE
}

DWORD OV_STDCALL textureSetLOD8(void *face, DWORD) {
  (void)face;
  return 0;
}

DWORD OV_STDCALL textureGetLOD8(void *face) {
  (void)face;
  return 0;
}

DWORD OV_STDCALL textureGetLevelCount8(void *face) {
  (void)face;
  return 1;
}

HRESULT OV_STDCALL textureGetLevelDesc8(void *face, DWORD level, abi::D3DSurfaceDesc8 *desc) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  return surfaceGetDesc8(&asTexture(face)->surfaceFace8, desc);
}

HRESULT OV_STDCALL textureLockRect8(void *face, DWORD level, abi::D3DLockedRect *locked,
                                    const Rect *rect, DWORD flags) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  return surfaceLockRect(&asTexture(face)->surfaceFace8, locked, rect, flags);
}

HRESULT OV_STDCALL textureUnlockRect8(void *face, DWORD level) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  return surfaceUnlockRect8(&asTexture(face)->surfaceFace8);
}

HRESULT OV_STDCALL textureAddDirtyRect8(void *face, const Rect *dirty) {
  (void)dirty;
  TextureObject *texture = asTexture(face);
  if (!texture->device || !texture->deviceAlive || !*texture->deviceAlive ||
      !texture->backendHandle)
    return E_FAIL;
  static_cast<D3D8Backend *>(texture->device->backend.get())
      ->updateTexture(texture->backendHandle, texture->surface.width(), texture->surface.height(),
                      texture->surface.pixels());
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDevice9(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  return surfaceDevice9(asSurface(face), result);
}

HRESULT OV_STDCALL textureGetDevice9(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  return surfaceDevice9(asTexture(face), result);
}

HRESULT OV_STDCALL surfaceLockRect9(void *face, abi::D3DLockedRect *locked, const Rect *rect,
                                    DWORD flags) {
  TextureObject *texture = asSurface(face);
  if (texture->locked)
    return abi::D3DERR_INVALIDCALL;
  const HRESULT result = surfaceLockRect(face, locked, rect, flags);
  if (result == S_OK)
    texture->locked = true;
  return result;
}

HRESULT OV_STDCALL surfaceUnlockRect9(void *face) {
  TextureObject *texture = asSurface(face);
  if (!texture->locked)
    return abi::D3DERR_INVALIDCALL;
  texture->locked = false;
  updateTexture9(texture);
  return S_OK;
}

HRESULT OV_STDCALL textureGetLevelDesc9(void *face, DWORD level, abi::D3DSurfaceDesc9 *desc) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  return surfaceGetDesc9(&asTexture(face)->surfaceFace9, desc);
}

HRESULT OV_STDCALL textureLockRect9(void *face, DWORD level, abi::D3DLockedRect *locked,
                                    const Rect *rect, DWORD flags) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  return surfaceLockRect9(&asTexture(face)->surfaceFace9, locked, rect, flags);
}

HRESULT OV_STDCALL textureUnlockRect9(void *face, DWORD level) {
  if (level != 0)
    return abi::D3DERR_INVALIDCALL;
  TextureObject *texture = asTexture(face);
  if (!texture->locked)
    return abi::D3DERR_INVALIDCALL;
  texture->locked = false;
  updateTexture9(texture);
  return S_OK;
}

HRESULT OV_STDCALL textureAddDirtyRect9(void *face, const Rect *) {
  updateTexture9(asTexture(face));
  return S_OK;
}

void copySurface9(const Surface &source, Surface &destination) {
  const int width = std::min(source.width(), destination.width());
  const int height = std::min(source.height(), destination.height());
  if (width <= 0 || height <= 0)
    return;
  if (source.format() == destination.format()) {
    const size_t bytes = static_cast<size_t>(width) * bytesPerPixel(source.format());
    if (static_cast<size_t>(source.pitch()) == bytes &&
        static_cast<size_t>(destination.pitch()) == bytes) {
      std::memcpy(destination.row(0), source.row(0), bytes * static_cast<size_t>(height));
      return;
    }
    for (int y = 0; y < height; ++y)
      std::memcpy(destination.row(y), source.row(y), bytes);
    return;
  }
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      destination.set(x, y, source.get(x, y));
}

HRESULT OV_STDCALL devicePresent9(void *face, const Rect *, const Rect *, void *, const void *) {
  DeviceObject *device = asDevice(face);
  if (syncBackend9(device) != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  if (!device->backend || device->backend->present() != Status::Ok)
    return abi::D3DERR_INVALIDCALL;
  if (Surface *front = d3d9FrontSurface(face))
    copySurface9(*front, device->target);
  ++device->eventSerial;
  return S_OK;
}

HRESULT OV_STDCALL deviceReset9(void *face, abi::D3DPresentParameters *parameters) {
  DeviceObject *device = asDevice(face);
  if (parameters && parameters->backBufferWidth && parameters->backBufferHeight) {
    if (!device->target.create(static_cast<int>(parameters->backBufferWidth),
                               static_cast<int>(parameters->backBufferHeight),
                               PixelFormat::ARGB8888))
      return abi::D3DERR_INVALIDCALL;
    device->raster.resize();
  }
  device->textureHandle = 0;
  device->streamBuffer = 0;
  device->streamVertexCount = 0;
  device->indices.reset();
  initD3d9Backend(device);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetFrontBufferData9(void *face, UINT swapChain, void *destination) {
  if (swapChain != 0 || !destination)
    return abi::D3DERR_INVALIDCALL;
  Surface *front = d3d9FrontSurface(face);
  if (!front)
    return abi::D3DERR_INVALIDCALL;
  copySurface9(*front, asSurface(destination)->surface);
  return S_OK;
}

HRESULT OV_STDCALL deviceGetBackBuffer9(void *face, UINT swapChain, UINT backBuffer, DWORD type,
                                        void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (swapChain != 0 || backBuffer != 0 || type != 0)
    return abi::D3DERR_INVALIDCALL;
  DeviceObject *device = asDevice(face);
  Surface *front = d3d9FrontSurface(face);
  if (!front)
    return abi::D3DERR_INVALIDCALL;
  TextureObject *view = createSurfaceView(device, *front);
  if (!view)
    return abi::D3DERR_INVALIDCALL;
  // createSurfaceView tags views as D3D8; this snapshot is exposed through the D3D9 surface vtbl.
  view->version = 9;
  *result = &view->surfaceFace9;
  return S_OK;
}

HRESULT OV_STDCALL deviceGetRenderTargetData9(void *face, void *, void *destination) {
  if (!destination)
    return E_INVALIDARG;
  copySurface9(asDevice(face)->target, asSurface(destination)->surface);
  return S_OK;
}

HRESULT OV_STDCALL deviceUpdateTexture9(void *, void *source, void *destination) {
  if (!source || !destination)
    return E_INVALIDARG;
  TextureObject *src = asTexture(source);
  TextureObject *dst = asTexture(destination);
  copySurface9(src->surface, dst->surface);
  updateTexture9(dst);
  return S_OK;
}

HRESULT OV_STDCALL deviceColorFill9(void *, void *surface, const Rect *rect, DWORD color) {
  if (!surface)
    return E_INVALIDARG;
  TextureObject *texture = asSurface(surface);
  if (rect)
    texture->surface.fill(*rect, makeColor(color));
  else
    texture->surface.clear(makeColor(color));
  updateTexture9(texture);
  return S_OK;
}

HRESULT OV_STDCALL deviceUpdateSurface9(void *, void *source, const Rect *sourceRect,
                                        void *destination, const void *destinationPoint) {
  if (!source || !destination || !destinationPoint)
    return E_INVALIDARG;
  TextureObject *src = asSurface(source);
  TextureObject *dst = asSurface(destination);
  const Rect full{0, 0, src->surface.width(), src->surface.height()};
  const Rect &area = sourceRect ? *sourceRect : full;
  const auto *point = static_cast<const Rect *>(destinationPoint);
  const Rect target{point->left, point->top, point->left + (area.right - area.left),
                    point->top + (area.bottom - area.top)};
  if (!dst->surface.blit(src->surface, area, target))
    return abi::D3DERR_INVALIDCALL;
  updateTexture9(dst);
  return S_OK;
}

HRESULT OV_STDCALL deviceStretchRect9(void *, void *source, const Rect *sourceRect,
                                      void *destination, const Rect *destinationRect, DWORD) {
  if (!source || !destination)
    return E_INVALIDARG;
  TextureObject *src = asSurface(source);
  TextureObject *dst = asSurface(destination);
  const Rect fullSrc{0, 0, src->surface.width(), src->surface.height()};
  const Rect fullDst{0, 0, dst->surface.width(), dst->surface.height()};
  BlitFlags flags;
  flags.stretch = true;
  if (!dst->surface.blit(src->surface, sourceRect ? *sourceRect : fullSrc,
                         destinationRect ? *destinationRect : fullDst, flags))
    return abi::D3DERR_INVALIDCALL;
  updateTexture9(dst);
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateOffscreenSurface9(void *face, UINT width, UINT height, DWORD format,
                                                 DWORD, void **result, void *) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  PixelFormat mapped = PixelFormat::ARGB8888;
  input::Reason reason = input::Reason::None;
  if (d3d9ValidatePixelFormat(format, &mapped, &reason) != Status::Ok)
    return d3d9InputFailure(device, reason);
  TextureObject *texture = createTexture(9, width, height);
  if (registerTexture9(device, texture) != Status::Ok) {
    texture->keeper.reset();
    return abi::D3DERR_INVALIDCALL;
  }
  *result = &texture->surfaceFace9;
  return S_OK;
}

HRESULT OV_STDCALL deviceUnavailableOut1(void *, void **result) {
  if (result)
    *result = nullptr;
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceUnavailableOut2(void *, const void *, void **result) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableIn1(void *, void *value) {
  (void)value;
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceUnavailableIn2(void *, DWORD, void *value) {
  (void)value;
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceUnavailableOutIndex(void *, DWORD, void **result) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableOut4(void *, UINT, UINT, DWORD, void **result) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableVolume9(void *, UINT, UINT, UINT, UINT, DWORD, DWORD, DWORD,
                                            void **result, void **) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableCube9(void *, UINT, UINT, DWORD, DWORD, DWORD, void **result,
                                          void **) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableSurface9(void *, UINT, UINT, DWORD, DWORD, DWORD, int,
                                             void **result, void **) {
  return deviceUnavailableOut1(nullptr, result);
}

HRESULT OV_STDCALL deviceUnavailableTarget9(void *, DWORD, void *surface) {
  (void)surface;
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceUnavailableDepthStencil9(void *, void *surface) {
  (void)surface;
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceTestCooperativeLevel9(void *) { return S_OK; }

UINT OV_STDCALL deviceAvailableTextureMem9(void *) { return 64u * 1024u * 1024u; }

HRESULT OV_STDCALL deviceEvictResources9(void *) { return S_OK; }

HRESULT OV_STDCALL deviceSetDialogBoxMode9(void *, int) { return abi::D3DERR_NOTAVAILABLE; }

HRESULT OV_STDCALL deviceValidateDevice9(void *, DWORD *passes) {
  if (!passes)
    return E_INVALIDARG;
  *passes = 1;
  return S_OK;
}

HRESULT OV_STDCALL deviceProcessVertices9(void *, UINT, UINT, UINT, void *, void *, DWORD) {
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceShaderConstants9(void *, UINT, const void *, UINT) {
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceShaderConstantsGet9(void *, UINT, void *, UINT) {
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL devicePatch9(void *, UINT, const float *, const void *) {
  return abi::D3DERR_NOTAVAILABLE;
}

HRESULT OV_STDCALL deviceDeletePatch9(void *, UINT) { return abi::D3DERR_NOTAVAILABLE; }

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

HRESULT OV_STDCALL makeTexture8(void *face, UINT width, UINT height, UINT levels, DWORD,
                                DWORD format, DWORD, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (levels > 1 || (format != abi::D3DFMT_A8R8G8B8 && format != abi::D3DFMT_X8R8G8B8))
    return abi::D3DERR_NOTAVAILABLE;
  DeviceObject *device = asDevice(face);
  TextureObject *texture = createTexture(8, width, height);
  texture->device = device;
  texture->deviceAlive = device->alive;
  u64 handle = 0;
  if (device->backend->createTexture(texture->surface.width(), texture->surface.height(),
                                     PixelFormat::ARGB8888, nullptr, &handle) != Status::Ok) {
    texture->keeper.reset();
    return abi::D3DERR_INVALIDCALL;
  }
  texture->backendHandle = handle;
  static_cast<D3D8Backend *>(device->backend.get())->attachTexture(handle, &texture->surface);
  *result = &texture->face;
  return S_OK;
}

HRESULT OV_STDCALL makeTexture9(void *face, UINT width, UINT height, UINT, DWORD, DWORD format,
                                DWORD, void **result, void *) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  PixelFormat mapped = PixelFormat::ARGB8888;
  input::Reason reason = input::Reason::None;
  if (d3d9ValidatePixelFormat(format, &mapped, &reason) != Status::Ok)
    return d3d9InputFailure(device, reason);
  TextureObject *texture = createTexture(9, width, height);
  if (registerTexture9(device, texture) != Status::Ok) {
    texture->keeper.reset();
    return abi::D3DERR_INVALIDCALL;
  }
  *result = &texture->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceSetFVF9(void *face, DWORD fvf) {
  DeviceObject *device = asDevice(face);
  input::Reason reason = input::Reason::None;
  if (d3d9ValidateFvf(fvf, &reason) != Status::Ok)
    return d3d9InputFailure(device, reason);
  return deviceSetFVF(face, fvf);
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
    buffer->version = 7;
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
  buffer->version = version;
  buffer->bytes.resize(bytes);
  buffer->fvf = fvf;
  buffer->face = {version == 7 ? &BufferObject::vtbl7
                               : version == 8 ? &BufferObject::vtbl8 : &BufferObject::vtbl89,
                  buffer};
  buffer->keeper = std::shared_ptr<BufferObject>(buffer);
  return buffer;
}

void attachBackendBuffer(DeviceObject *device, BufferObject *buffer, UINT stride) {
  u64 handle = 0;
  if (device->backend->createBuffer(buffer->bytes.data(), buffer->bytes.size(), &handle) ==
      Status::Ok) {
    buffer->backendHandle = handle;
    static_cast<D3D8Backend *>(device->backend.get())
        ->attachBuffer(handle, &buffer->bytes, buffer->fvf, stride);
  }
  buffer->device = device;
  buffer->deviceAlive = device->alive;
  buffer->stride = stride;
}

HRESULT OV_STDCALL makeVertexBuffer8(void *face, UINT bytes, DWORD, DWORD fvf, DWORD,
                                     void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  BufferObject *buffer = createBuffer(8, bytes, fvf);
  attachBackendBuffer(device, buffer, static_cast<UINT>(fvfStride(fvf)));
  *result = &buffer->face;
  return S_OK;
}

HRESULT OV_STDCALL makeIndexBuffer8(void *face, UINT bytes, DWORD, DWORD format, DWORD,
                                    void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (format != kIndex16 && format != kIndex32)
    return abi::D3DERR_NOTAVAILABLE;
  DeviceObject *device = asDevice(face);
  BufferObject *buffer = createBuffer(8, bytes, 0);
  buffer->format = format;
  attachBackendBuffer(device, buffer, format == kIndex16 ? 2 : 4);
  *result = &buffer->face;
  return S_OK;
}

HRESULT OV_STDCALL makeVertexBuffer9(void *face, UINT bytes, DWORD, DWORD fvf, DWORD, void **result,
                                     void *) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  input::Reason reason = input::Reason::None;
  if (d3d9ValidateFvf(fvf, &reason) != Status::Ok)
    return d3d9InputFailure(device, reason);
  BufferObject *buffer = createBuffer(9, bytes, fvf);
  if (registerBuffer9(device, buffer) != Status::Ok) {
    buffer->keeper.reset();
    return abi::D3DERR_INVALIDCALL;
  }
  *result = &buffer->face;
  return S_OK;
}

HRESULT OV_STDCALL makeIndexBuffer9(void *face, UINT bytes, DWORD usage, DWORD format, DWORD pool,
                                    void **result, void *) {
  (void)usage;
  (void)pool;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (bytes == 0 || (format != d3d9Index16 && format != d3d9Index32))
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  BufferObject *buffer = createBuffer(9, bytes, 0);
  buffer->format = format;
  if (registerBuffer9(device, buffer) != Status::Ok) {
    buffer->keeper.reset();
    return abi::D3DERR_INVALIDCALL;
  }
  *result = &buffer->face;
  return S_OK;
}

ULONG OV_STDCALL textureAddRef(void *face) { return ++asTexture(face)->refs; }

ULONG OV_STDCALL textureRelease(void *face) {
  TextureObject *texture = asTexture(face);
  const ULONG refs = --texture->refs;
  if (refs == 0) {
    if (texture->version == 8 && texture->device && texture->deviceAlive &&
        *texture->deviceAlive && texture->backendHandle)
      static_cast<D3D8Backend *>(texture->device->backend.get())
          ->destroyResource(texture->backendHandle);
    if (texture->version == 9)
      unregisterTexture9(texture);
    texture->keeper.reset();
  }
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
  if (refs == 0) {
    const bool deviceLive = buffer->device && buffer->deviceAlive && *buffer->deviceAlive;
    if (deviceLive && buffer->backendHandle)
      static_cast<D3D8Backend *>(buffer->device->backend.get())
          ->destroyResource(buffer->backendHandle);
    if (deviceLive && buffer->device->version == 9)
      unregisterBuffer9(buffer);
    buffer->keeper.reset();
  }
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

HRESULT OV_STDCALL bufferQuery8(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  BufferObject *buffer = asBuffer(face);
  const bool indexBuffer = buffer->format != 0;
  *result = (iid == IID_IUnknown ||
             (!indexBuffer && iid == abi::IID_IDirect3DVertexBuffer8) ||
             (indexBuffer && iid == kIIDIndexBuffer8))
                ? face
                : nullptr;
  if (*result)
    bufferAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

constexpr DWORD kD3DSPD_IUNKNOWN = 0x1; // d3d8.h/d3d9.h SetPrivateData flag

HRESULT storeSetPrivateData(PrivateDataStore &store, const Guid &tag, const void *data,
                            u32 size, u32 flags) {
  if ((!data && size != 0) || ((flags & kD3DSPD_IUNKNOWN) && size != 0 && size != sizeof(void *)))
    return E_INVALIDARG;
  auto old = store.find(tag);
  if (old != store.end()) {
    clearPrivateData(old->second);
    store.erase(old);
  }
  if (size == 0 || !data)
    return S_OK;
  if (flags & kD3DSPD_IUNKNOWN) {
    void *interfacePointer = nullptr;
    std::memcpy(&interfacePointer, data, sizeof(interfacePointer));
    if (!interfacePointer)
      return S_OK;
    PrivateDataValue &value = store[tag];
    addRefUnknown(interfacePointer);
    value.unknown = interfacePointer;
    const u8 *bytes = reinterpret_cast<const u8 *>(&interfacePointer);
    value.bytes.assign(bytes, bytes + sizeof(interfacePointer));
    return S_OK;
  }
  const u8 *bytes = static_cast<const u8 *>(data);
  store[tag].bytes.assign(bytes, bytes + size);
  return S_OK;
}

HRESULT storeGetPrivateData(const PrivateDataStore &store, const Guid &tag, void *data, u32 *size) {
  if (!size)
    return E_INVALIDARG;
  auto it = store.find(tag);
  if (it == store.end())
    return E_FAIL;
  const u32 available = static_cast<u32>(it->second.bytes.size());
  if (!data) {
    *size = available;
    return S_OK;
  }
  if (*size < available) {
    *size = available;
    return E_INVALIDARG;
  }
  if (available)
    std::memcpy(data, it->second.bytes.data(), available);
  *size = available;
  if (it->second.unknown)
    addRefUnknown(it->second.unknown);
  return S_OK;
}

HRESULT OV_STDCALL resourceSetPrivateData(void *face, const Guid &tag, const void *data, u32 size,
                                          u32 flags) {
  return storeSetPrivateData(asTexture(face)->privateData, tag, data, size, flags);
}

HRESULT OV_STDCALL resourceGetPrivateData(void *face, const Guid &tag, void *data, u32 *size) {
  return storeGetPrivateData(asTexture(face)->privateData, tag, data, size);
}

HRESULT OV_STDCALL textureSurfaceSetPrivateData(void *face, const Guid &tag, const void *data,
                                                u32 size, u32 flags) {
  return storeSetPrivateData(asSurface(face)->surfacePrivateData, tag, data, size, flags);
}

HRESULT OV_STDCALL textureSurfaceGetPrivateData(void *face, const Guid &tag, void *data, u32 *size) {
  return storeGetPrivateData(asSurface(face)->surfacePrivateData, tag, data, size);
}

HRESULT OV_STDCALL bufferSetPrivateData(void *face, const Guid &tag, const void *data, u32 size,
                                        u32 flags) {
  return storeSetPrivateData(asBuffer(face)->privateData, tag, data, size, flags);
}

HRESULT OV_STDCALL bufferGetPrivateData(void *face, const Guid &tag, void *data, u32 *size) {
  return storeGetPrivateData(asBuffer(face)->privateData, tag, data, size);
}

struct D3DBufferDesc8 {
  u32 format;
  u32 type;
  u32 usage;
  u32 pool;
  u32 size;
};

struct D3DVertexBufferDesc8 {
  D3DBufferDesc8 base;
  u32 fvf;
};

HRESULT OV_STDCALL bufferGetDevice8(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  BufferObject *buffer = asBuffer(face);
  if (!buffer->device || !buffer->deviceAlive || !*buffer->deviceAlive)
    return E_FAIL;
  *result = &buffer->device->face;
  deviceAddRef(*result);
  return S_OK;
}

DWORD OV_STDCALL bufferSetPriority8(void *face, DWORD) {
  (void)face;
  return 0;
}

DWORD OV_STDCALL bufferGetPriority8(void *face) {
  (void)face;
  return 0;
}

void OV_STDCALL bufferPreLoad8(void *) {}

DWORD OV_STDCALL bufferGetType8(void *face) {
  return asBuffer(face)->format ? 7 : 6; // D3DRTYPE_INDEXBUFFER / D3DRTYPE_VERTEXBUFFER
}

HRESULT OV_STDCALL bufferGetDesc8(void *face, void *desc) {
  if (!desc)
    return E_INVALIDARG;
  BufferObject *buffer = asBuffer(face);
  D3DBufferDesc8 base = {buffer->format ? buffer->format : abi::D3DFMT_A8R8G8B8,
                         bufferGetType8(face), 0, 0, static_cast<u32>(buffer->bytes.size())};
  if (buffer->format)
    *static_cast<D3DBufferDesc8 *>(desc) = base;
  else
    *static_cast<D3DVertexBufferDesc8 *>(desc) = {base, buffer->fvf};
  return S_OK;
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
      view.height != device->target.height() || !view.bits || view.pitch <= 0)
    return S_OK;
  // describeSurface7 already resolved the (possibly DDraw or render-target-face)
  // pixel pointer and pitch via slot 22, so no Lock/Unlock vtable call is needed;
  // calling slot 26 as "Unlock" was wrong for DDraw surfaces (slot 26 is
  // ReleaseDC there) and unbalanced the Win32 stack.
  // Preserve the historical refcount balance: presenting releases the render
  // target once (matching the addRef in SetRenderTarget). Use the surface's
  // Release slot instead of slot 26, which is ReleaseDC on DDraw surfaces and
  // would leave the Win32 stack unbalanced.
  releaseSurfaceFace7(surface);
  auto *bits = const_cast<u8 *>(view.bits);
  for (int y = 0; y < view.height; ++y) {
    u8 *row = bits + static_cast<size_t>(y) * view.pitch;
    const u8 *source = device->target.row(y);
    for (int x = 0; x < view.width; ++x) {
      u32 value = 0;
      std::memcpy(&value, source + x * 4, sizeof(value));
      const u32 packed = packColor(makeColor(value));
      std::memcpy(row + x * 4, &packed, sizeof(packed));
    }
  }
  return S_OK;
}

HRESULT OV_STDCALL deviceEndScene7(void *face) {
  const HRESULT hr = deviceEnd(face);
  return FAILED(hr) ? hr : devicePresent7(asDevice(face));
}

HRESULT OV_STDCALL deviceEnumTextureFormats7(void *face, void *callback, void *context) {
  (void)face;
  using EnumFn = HRESULT (OV_STDCALL *)(abi::PixelFormat *, void *);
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
  using EnumFn = HRESULT (OV_STDCALL *)(char *, char *, void *, void *);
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

HRESULT OV_STDCALL bufferUnlock8(void *face) {
  BufferObject *buffer = asBuffer(face);
  if (buffer->version == 8 && buffer->device && buffer->deviceAlive && *buffer->deviceAlive &&
      buffer->backendHandle)
    static_cast<D3D8Backend *>(buffer->device->backend.get())
        ->updateBuffer(buffer->backendHandle, buffer->bytes.data(), buffer->bytes.size());
  return S_OK;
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

BackendKind selectedBackendKind = BackendKind::Software;
const char *selectedBackendReason = "no D3D9 device created";
BackendFactory9 backendFactoryOverride9 = nullptr;

struct D3d9Resource {
  enum class Type { Texture, Buffer };

  Type type = Type::Buffer;
  Surface texture;
  std::vector<u8> bytes;
};

// Self-contained fallback for builds without a linked backend implementation.
// It implements the same Backend contract as backend-core's software backend.
class D3d9SoftwareBackend final : public Backend {
public:
  BackendKind kind() const override { return BackendKind::Software; }

  Status initialize(const BackendDesc &desc) override {
    if (desc.width <= 0 || desc.height <= 0 || bytesPerPixel(desc.format) == 0)
      return Status::InvalidArgument;
    try {
      Surface back(desc.width, desc.height, desc.format);
      Surface front(desc.width, desc.height, desc.format);
      back_ = std::move(back);
      front_ = std::move(front);
      rasterizer_ = std::make_unique<Rasterizer>(back_);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    resources_.clear();
    initialized_ = true;
    state_ = BackendState{};
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    return restoreState(state_);
  }

  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || width <= 0 || height <= 0 || bytesPerPixel(format) == 0)
      return Status::InvalidArgument;
    D3d9Resource resource;
    resource.type = D3d9Resource::Type::Texture;
    try {
      if (!resource.texture.create(width, height, format))
        return Status::InvalidArgument;
      if (data) {
        const size_t rowBytes = static_cast<size_t>(width) * bytesPerPixel(format);
        const u8 *source = static_cast<const u8 *>(data);
        for (int y = 0; y < height; ++y)
          std::memcpy(resource.texture.row(y), source + static_cast<size_t>(y) * rowBytes, rowBytes);
      }
      const u64 id = nextHandle_++;
      if (!resources_.emplace(id, std::move(resource)).second)
        return Status::RuntimeError;
      *handle = id;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!data || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    D3d9Resource *resource = find(handle);
    if (!resource || resource->type != D3d9Resource::Type::Texture ||
        width > resource->texture.width() || height > resource->texture.height())
      return Status::InvalidArgument;
    Surface &texture = resource->texture;
    const size_t rowBytes = static_cast<size_t>(width) * bytesPerPixel(texture.format());
    const u8 *source = static_cast<const u8 *>(data);
    for (int y = 0; y < height; ++y)
      std::memcpy(texture.row(y), source + static_cast<size_t>(y) * rowBytes, rowBytes);
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || bytes == 0)
      return Status::InvalidArgument;
    D3d9Resource resource;
    try {
      if (data) {
        const u8 *source = static_cast<const u8 *>(data);
        resource.bytes.assign(source, source + bytes);
      } else {
        resource.bytes.assign(bytes, 0);
      }
      const u64 id = nextHandle_++;
      if (!resources_.emplace(id, std::move(resource)).second)
        return Status::RuntimeError;
      *handle = id;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!data || bytes == 0)
      return Status::InvalidArgument;
    D3d9Resource *resource = find(handle);
    if (!resource || resource->type != D3d9Resource::Type::Buffer ||
        bytes > resource->bytes.size())
      return Status::InvalidArgument;
    std::memcpy(resource->bytes.data(), data, bytes);
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    D3d9Resource *resource = find(handle);
    if (!resource)
      return Status::InvalidArgument;
    if (state_.texture == handle) {
      rasterizer_->setTexture(nullptr);
      state_.texture = 0;
    }
    resources_.erase(handle);
    return Status::Ok;
  }

  Status saveState(BackendState *state) const override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!state)
      return Status::InvalidArgument;
    *state = state_;
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    const Surface *texture = nullptr;
    if (state.texture != 0) {
      D3d9Resource *resource = find(state.texture);
      if (!resource || resource->type != D3d9Resource::Type::Texture)
        return Status::InvalidArgument;
      texture = &resource->texture;
    }
    rasterizer_->setTransform(TransformState::World, state.world);
    rasterizer_->setTransform(TransformState::View, state.view);
    rasterizer_->setTransform(TransformState::Projection, state.projection);
    rasterizer_->setViewport(state.viewport);
    rasterizer_->setScissor(state.scissor);
    rasterizer_->setCullMode(state.cull);
    rasterizer_->setBlendMode(state.blend);
    rasterizer_->setTextureFilter(state.filter);
    rasterizer_->setWrapMode(state.wrap);
    rasterizer_->setDepthTest(state.depthTest);
    rasterizer_->setDepthWrite(state.depthWrite);
    rasterizer_->setAlphaTest(state.alphaTest);
    rasterizer_->setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
    rasterizer_->setMaterial(state.material);
    rasterizer_->setAmbientLight(state.ambient);
    for (size_t i = 0; i < state.lights.size(); ++i) {
      if (state.lightEnabled[i])
        rasterizer_->setLight(static_cast<int>(i), state.lights[i]);
      else
        rasterizer_->disableLight(static_cast<int>(i));
    }
    rasterizer_->setTexture(texture);
    state_ = state;
    return Status::Ok;
  }

  Status clear(const Color &color, float depth) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    rasterizer_->clear(color, depth);
    return Status::Ok;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer, const u32 *indices, size_t indexCount) override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    if (count == 0 || (indices != nullptr && indexCount == 0) ||
        (indices == nullptr && indexCount != 0))
      return Status::InvalidArgument;
    const u8 *raw = nullptr;
    if (vertexBuffer != 0) {
      D3d9Resource *resource = find(vertexBuffer);
      if (!resource || resource->type != D3d9Resource::Type::Buffer ||
          count > resource->bytes.size() / sizeof(BackendVertex))
        return Status::InvalidArgument;
      raw = resource->bytes.data();
    } else if (!vertices) {
      return Status::InvalidArgument;
    }
    std::vector<Vertex> converted;
    bool validIndex = true;
    try {
      const size_t total = indices ? indexCount : count;
      converted.reserve(total);
      auto append = [&](size_t index) {
        if (index >= count) {
          validIndex = false;
          return;
        }
        BackendVertex vertex{};
        if (raw)
          std::memcpy(&vertex, raw + index * sizeof(BackendVertex), sizeof(vertex));
        else
          vertex = vertices[index];
        converted.push_back({vertex.position, vertex.normal, vertex.diffuse, vertex.u, vertex.v});
      };
      for (size_t i = 0; i < total; ++i)
        append(indices ? indices[i] : i);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    if (!validIndex)
      return Status::InvalidArgument;
    switch (primitive) {
    case BackendPrimitive::PointList:
      rasterizer_->drawPoints(converted.data(), converted.size());
      break;
    case BackendPrimitive::LineList:
      rasterizer_->drawLines(converted.data(), converted.size());
      break;
    case BackendPrimitive::TriangleList:
      rasterizer_->drawTriangles(converted.data(), converted.size());
      break;
    case BackendPrimitive::TriangleStrip:
      for (size_t i = 0; i + 2 < converted.size(); ++i) {
        if ((i & 1) == 0)
          rasterizer_->drawTriangle(converted[i], converted[i + 1], converted[i + 2]);
        else
          rasterizer_->drawTriangle(converted[i + 1], converted[i], converted[i + 2]);
      }
      break;
    case BackendPrimitive::TriangleFan:
      for (size_t i = 1; i + 1 < converted.size(); ++i)
        rasterizer_->drawTriangle(converted[0], converted[i], converted[i + 1]);
      break;
    default:
      return Status::InvalidArgument;
    }
    rasterizer_->flush();
    return Status::Ok;
  }

  Status present() override {
    const Status status = ready();
    if (status != Status::Ok)
      return status;
    std::swap(back_, front_);
    rasterizer_->resize();
    return restoreState(state_);
  }

  Surface *frontSurface() override { return initialized_ ? &front_ : nullptr; }

private:
  D3d9Resource *find(u64 handle) {
    const auto it = resources_.find(handle);
    return it == resources_.end() ? nullptr : &it->second;
  }

  Status ready() const { return initialized_ ? Status::Ok : Status::RuntimeError; }

  bool initialized_ = false;
  Surface back_;
  Surface front_;
  std::unique_ptr<Rasterizer> rasterizer_;
  BackendState state_;
  std::map<u64, D3d9Resource> resources_;
  u64 nextHandle_ = 1;
};
} // namespace

BackendKind d3d9SelectedBackend() { return selectedBackendKind; }
const char *d3d9BackendReason() { return selectedBackendReason; }

void d3d9SetBackendFactoryForTests(BackendFactory9 factory) {
  backendFactoryOverride9 = factory;
}

BackendKind d3d9DeviceBackendKind(void *deviceFace) {
  return asDevice(deviceFace)->backendKind;
}

const char *d3d9DeviceBackendReason(void *deviceFace) {
  return asDevice(deviceFace)->backendReason;
}

const char *d3d9LastInputReason(void *deviceFace) {
  return asDevice(deviceFace)->inputReason;
}

Surface *d3d9FrontSurface(void *deviceFace) {
  DeviceObject *device = asDevice(deviceFace);
  return device->backend && device->backend->frontSurface() ? device->backend->frontSurface()
                                                            : &device->target;
}

void initD3d9Backend(DeviceObject *device) {
  const BackendDesc desc{device->target.width(), device->target.height(), device->target.format()};
  BackendKind kind = BackendKind::Software;
  const char *reason = nullptr;
  std::unique_ptr<Backend> chosen;
  const BackendFactory9 factory =
      backendFactoryOverride9 ? backendFactoryOverride9 : ov::createBestBackend;
  if (factory) {
    chosen = factory(&kind, &reason);
    if (chosen && !chosen->available())
      chosen.reset();
  } else {
    reason = "shared backend implementation is not linked; using D3D9 software fallback";
  }
  if (chosen && chosen->initialize(desc) == Status::Ok && chosen->available()) {
    if (!reason)
      reason = "selected by ov::createBestBackend";
  } else {
    if (chosen && !reason)
      reason = chosen->unavailableReason();
    if (!reason)
      reason = "backend initialization failed; using D3D9 software fallback";
    chosen = std::make_unique<D3d9SoftwareBackend>();
    kind = BackendKind::Software;
    chosen->initialize(desc);
  }
  device->backend = std::move(chosen);
  device->backendKind = kind;
  device->backendReason = reason;
  selectedBackendKind = kind;
  selectedBackendReason = reason;
  if (syncBackend9(device) != Status::Ok && !device->inputReason)
    d3d9SetInputReason(device, input::Reason::BackendError);
}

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
  set<5>(D3DObject::vtbl8, d3d8AdapterIdentifier);
  set<6>(D3DObject::vtbl8, d3d8AdapterModeCount);
  set<7>(D3DObject::vtbl8, d3d8EnumAdapterModes);
  set<8>(D3DObject::vtbl8, d3dDisplayMode);
  set<9>(D3DObject::vtbl8, d3dCheck);
  set<10>(D3DObject::vtbl8, d3dCheckFormat);
  set<11>(D3DObject::vtbl8, d3d8CheckDeviceMultiSampleType);
  set<12>(D3DObject::vtbl8, d3d8CheckDepthStencilMatch);
  set<13>(D3DObject::vtbl8, d3dGetCaps);
  set<14>(D3DObject::vtbl8, d3d8AdapterMonitor);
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
  set<3>(DeviceObject::vtbl8, deviceTestCooperativeLevel8);
  set<4>(DeviceObject::vtbl8, deviceGetAvailableTextureMem8);
  set<6>(DeviceObject::vtbl8, deviceGetD3D);
  set<7>(DeviceObject::vtbl8, deviceGetCaps);
  set<8>(DeviceObject::vtbl8, deviceDisplayMode);
  set<9>(DeviceObject::vtbl8, deviceGetCreationParameters8);
  set<14>(DeviceObject::vtbl8, deviceReset8);
  set<15>(DeviceObject::vtbl8, devicePresent8);
  set<16>(DeviceObject::vtbl8, deviceGetBackBuffer8);
  set<17>(DeviceObject::vtbl8, deviceGetRasterStatus8);
  set<18>(DeviceObject::vtbl8, deviceSetGammaRamp8);
  set<19>(DeviceObject::vtbl8, deviceGetGammaRamp8);
  set<20>(DeviceObject::vtbl8, makeTexture8);
  set<23>(DeviceObject::vtbl8, makeVertexBuffer8);
  set<24>(DeviceObject::vtbl8, makeIndexBuffer8);
  set<25>(DeviceObject::vtbl8, deviceCreateRenderTarget8);
  set<26>(DeviceObject::vtbl8, deviceCreateDepthStencilSurface8);
  set<27>(DeviceObject::vtbl8, deviceCreateSurface8);
  set<28>(DeviceObject::vtbl8, deviceCopyRects8);
  set<29>(DeviceObject::vtbl8, deviceUpdateTexture8);
  set<30>(DeviceObject::vtbl8, deviceGetFrontBuffer8);
  set<31>(DeviceObject::vtbl8, deviceSetRenderTarget8);
  set<32>(DeviceObject::vtbl8, deviceGetRenderTarget8);
  set<33>(DeviceObject::vtbl8, deviceGetDepthStencilSurface8);
  set<34>(DeviceObject::vtbl8, deviceBegin);
  set<35>(DeviceObject::vtbl8, deviceEnd);
  set<36>(DeviceObject::vtbl8, deviceClear);
  set<37>(DeviceObject::vtbl8, deviceSetTransform8);
  set<38>(DeviceObject::vtbl8, deviceGetTransform);
  set<39>(DeviceObject::vtbl8, deviceMultiplyTransform8);
  set<40>(DeviceObject::vtbl8, deviceSetViewport8);
  set<41>(DeviceObject::vtbl8, deviceGetViewport);
  set<42>(DeviceObject::vtbl8, deviceSetMaterial8);
  set<43>(DeviceObject::vtbl8, deviceGetMaterial);
  set<44>(DeviceObject::vtbl8, deviceSetLight8);
  set<45>(DeviceObject::vtbl8, deviceGetLight);
  set<46>(DeviceObject::vtbl8, deviceLightEnable8);
  set<47>(DeviceObject::vtbl8, deviceGetLightEnable8);
  set<48>(DeviceObject::vtbl8, deviceSetClipPlane8);
  set<49>(DeviceObject::vtbl8, deviceGetClipPlane8);
  set<50>(DeviceObject::vtbl8, deviceSetRenderState8);
  set<51>(DeviceObject::vtbl8, deviceGetRenderState);
  set<52>(DeviceObject::vtbl8, deviceBeginStateBlock8);
  set<53>(DeviceObject::vtbl8, deviceEndStateBlock8);
  set<54>(DeviceObject::vtbl8, deviceApplyStateBlock8);
  set<55>(DeviceObject::vtbl8, deviceCaptureStateBlock8);
  set<56>(DeviceObject::vtbl8, deviceDeleteStateBlock8);
  set<57>(DeviceObject::vtbl8, deviceCreateStateBlock8);
  set<58>(DeviceObject::vtbl8, deviceSetClipStatus);
  set<59>(DeviceObject::vtbl8, deviceGetClipStatus);
  set<60>(DeviceObject::vtbl8, deviceGetTexture);
  set<61>(DeviceObject::vtbl8, deviceSetTexture8);
  set<62>(DeviceObject::vtbl8, deviceGetTextureStageState);
  set<63>(DeviceObject::vtbl8, deviceSetTextureStageState8);
  set<64>(DeviceObject::vtbl8, deviceValidateDevice8);
  set<65>(DeviceObject::vtbl8, deviceGetInfo8);
  set<70>(DeviceObject::vtbl8, deviceDrawPrimitive);
  set<71>(DeviceObject::vtbl8, deviceDrawIndexedPrimitive8);
  set<72>(DeviceObject::vtbl8, deviceDrawPrimitiveUP);
  set<73>(DeviceObject::vtbl8, deviceDrawIndexedPrimitiveUP8);
  set<76>(DeviceObject::vtbl8, deviceSetVertexShader8);
  set<77>(DeviceObject::vtbl8, deviceGetVertexShader8);
  set<83>(DeviceObject::vtbl8, deviceSetStreamSource);
  set<84>(DeviceObject::vtbl8, deviceGetStreamSource8);
  set<85>(DeviceObject::vtbl8, deviceSetIndices8);
  set<86>(DeviceObject::vtbl8, deviceGetIndices8);
  set<3>(DeviceObject::vtbl9, deviceTestCooperativeLevel9);
  set<4>(DeviceObject::vtbl9, deviceAvailableTextureMem9);
  set<5>(DeviceObject::vtbl9, deviceEvictResources9);
  set<6>(DeviceObject::vtbl9, deviceGetD3D);
  set<7>(DeviceObject::vtbl9, deviceGetCaps);
  set<8>(DeviceObject::vtbl9, deviceDisplayMode9);
  set<16>(DeviceObject::vtbl9, deviceReset9);
  set<17>(DeviceObject::vtbl9, devicePresent9);
  set<18>(DeviceObject::vtbl9, deviceGetBackBuffer9);
  set<19>(DeviceObject::vtbl9, deviceUnavailableIn2);
  set<20>(DeviceObject::vtbl9, deviceSetDialogBoxMode9);
  set<23>(DeviceObject::vtbl9, makeTexture9);
  set<24>(DeviceObject::vtbl9, deviceUnavailableVolume9);
  set<25>(DeviceObject::vtbl9, deviceUnavailableCube9);
  set<26>(DeviceObject::vtbl9, makeVertexBuffer9);
  set<27>(DeviceObject::vtbl9, makeIndexBuffer9);
  set<28>(DeviceObject::vtbl9, deviceUnavailableSurface9);
  set<29>(DeviceObject::vtbl9, deviceUnavailableSurface9);
  set<30>(DeviceObject::vtbl9, deviceUpdateSurface9);
  set<31>(DeviceObject::vtbl9, deviceUpdateTexture9);
  set<32>(DeviceObject::vtbl9, deviceGetRenderTargetData9);
  set<33>(DeviceObject::vtbl9, deviceGetFrontBufferData9);
  set<34>(DeviceObject::vtbl9, deviceStretchRect9);
  set<35>(DeviceObject::vtbl9, deviceColorFill9);
  set<36>(DeviceObject::vtbl9, deviceCreateOffscreenSurface9);
  set<37>(DeviceObject::vtbl9, deviceUnavailableTarget9);
  set<38>(DeviceObject::vtbl9, deviceUnavailableOutIndex);
  set<39>(DeviceObject::vtbl9, deviceUnavailableDepthStencil9);
  set<40>(DeviceObject::vtbl9, deviceUnavailableOut1);
  set<41>(DeviceObject::vtbl9, deviceBegin);
  set<42>(DeviceObject::vtbl9, deviceEnd);
  set<43>(DeviceObject::vtbl9, deviceClear9);
  set<44>(DeviceObject::vtbl9, deviceSetTransform9);
  set<45>(DeviceObject::vtbl9, deviceGetTransform);
  set<46>(DeviceObject::vtbl9, deviceMultiplyTransform9);
  set<47>(DeviceObject::vtbl9, deviceSetViewport9);
  set<48>(DeviceObject::vtbl9, deviceGetViewport);
  set<49>(DeviceObject::vtbl9, deviceSetMaterial9);
  set<50>(DeviceObject::vtbl9, deviceGetMaterial);
  set<51>(DeviceObject::vtbl9, deviceSetLight9);
  set<52>(DeviceObject::vtbl9, deviceGetLight);
  set<53>(DeviceObject::vtbl9, deviceLightEnable9);
  set<54>(DeviceObject::vtbl9, deviceGetLightEnable9);
  set<55>(DeviceObject::vtbl9, deviceUnavailableIn2);
  set<56>(DeviceObject::vtbl9, deviceUnavailableIn2);
  set<57>(DeviceObject::vtbl9, deviceSetRenderState9);
  set<58>(DeviceObject::vtbl9, deviceGetRenderState);
  set<59>(DeviceObject::vtbl9, deviceCreateStateBlock9);
  set<60>(DeviceObject::vtbl9, deviceBeginStateBlock9);
  set<61>(DeviceObject::vtbl9, deviceEndStateBlock9);
  set<62>(DeviceObject::vtbl9, deviceSetClipStatus);
  set<63>(DeviceObject::vtbl9, deviceGetClipStatus);
  set<64>(DeviceObject::vtbl9, deviceGetTexture);
  set<65>(DeviceObject::vtbl9, deviceSetTexture9);
  set<66>(DeviceObject::vtbl9, deviceGetTextureStageState);
  set<67>(DeviceObject::vtbl9, deviceSetTextureStageState9);
  set<68>(DeviceObject::vtbl9, deviceGetSamplerState9);
  set<69>(DeviceObject::vtbl9, deviceSetSamplerState9);
  set<70>(DeviceObject::vtbl9, deviceValidateDevice9);
  set<75>(DeviceObject::vtbl9, deviceSetScissorRect9);
  set<76>(DeviceObject::vtbl9, deviceGetScissorRect9);
  set<81>(DeviceObject::vtbl9, deviceDrawPrimitive9);
  set<82>(DeviceObject::vtbl9, deviceDrawIndexedPrimitive9);
  set<83>(DeviceObject::vtbl9, deviceDrawPrimitiveUP9);
  set<84>(DeviceObject::vtbl9, deviceDrawIndexedPrimitiveUP9);
  set<85>(DeviceObject::vtbl9, deviceProcessVertices9);
  set<86>(DeviceObject::vtbl9, deviceUnavailableOut2);
  set<87>(DeviceObject::vtbl9, deviceUnavailableIn1);
  set<88>(DeviceObject::vtbl9, deviceUnavailableOut1);
  set<89>(DeviceObject::vtbl9, deviceSetFVF9);
  set<90>(DeviceObject::vtbl9, deviceGetFVF);
  set<91>(DeviceObject::vtbl9, deviceUnavailableOut2);
  set<92>(DeviceObject::vtbl9, deviceUnavailableIn1);
  set<93>(DeviceObject::vtbl9, deviceUnavailableOut1);
  set<94>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<95>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<96>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<97>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<98>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<99>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<100>(DeviceObject::vtbl9, deviceSetStreamSource9);
  set<101>(DeviceObject::vtbl9, deviceGetStreamSource9);
  set<104>(DeviceObject::vtbl9, deviceSetIndices9);
  set<105>(DeviceObject::vtbl9, deviceGetIndices9);
  set<106>(DeviceObject::vtbl9, deviceUnavailableOut2);
  set<107>(DeviceObject::vtbl9, deviceUnavailableIn1);
  set<108>(DeviceObject::vtbl9, deviceUnavailableOut1);
  set<109>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<110>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<111>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<112>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<113>(DeviceObject::vtbl9, deviceShaderConstants9);
  set<114>(DeviceObject::vtbl9, deviceShaderConstantsGet9);
  set<115>(DeviceObject::vtbl9, devicePatch9);
  // Slot 116 keeps its arity-correct stub (E_NOTIMPL) for the shared ABI test.
  set<117>(DeviceObject::vtbl9, deviceDeletePatch9);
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
    set<4>(*table, resourceSetPrivateData);
    set<5>(*table, resourceGetPrivateData);
  }
  set<3>(TextureObject::vtbl8, textureGetDevice8);
  set<7>(TextureObject::vtbl8, textureSetPriority8);
  set<8>(TextureObject::vtbl8, textureGetPriority8);
  set<9>(TextureObject::vtbl8, texturePreLoad8);
  set<10>(TextureObject::vtbl8, textureGetType8);
  set<11>(TextureObject::vtbl8, textureSetLOD8);
  set<12>(TextureObject::vtbl8, textureGetLOD8);
  set<13>(TextureObject::vtbl8, textureGetLevelCount8);
  set<14>(TextureObject::vtbl8, textureGetLevelDesc8);
  set<15>(TextureObject::vtbl8, textureGetLevel);
  set<16>(TextureObject::vtbl8, textureLockRect8);
  set<17>(TextureObject::vtbl8, textureUnlockRect8);
  set<18>(TextureObject::vtbl8, textureAddDirtyRect8);
  set<3>(TextureObject::vtbl9, textureGetDevice9);
  set<17>(TextureObject::vtbl9, textureGetLevelDesc9);
  set<18>(TextureObject::vtbl9, textureGetLevel);
  set<19>(TextureObject::vtbl9, textureLockRect9);
  set<20>(TextureObject::vtbl9, textureUnlockRect9);
  set<21>(TextureObject::vtbl9, textureAddDirtyRect9);

  fillStubs(TextureObject::surfaceVtbl8, surface8Arity, 11);
  fillStubs(TextureObject::surfaceVtbl9, surface9Arity, 17);
  for (Vtbl *table : {&TextureObject::surfaceVtbl8, &TextureObject::surfaceVtbl9}) {
    set<0>(*table, surfaceQuery);
    set<1>(*table, surfaceAddRef);
    set<2>(*table, surfaceRelease);
    set<4>(*table, textureSurfaceSetPrivateData);
    set<5>(*table, textureSurfaceGetPrivateData);
  }
  set<3>(TextureObject::surfaceVtbl8, surfaceGetDevice8);
  set<3>(TextureObject::surfaceVtbl9, surfaceGetDevice9);
  set<8>(TextureObject::surfaceVtbl8, surfaceGetDesc8);
  set<9>(TextureObject::surfaceVtbl8, surfaceLockRect);
  set<10>(TextureObject::surfaceVtbl8, surfaceUnlockRect8);
  set<12>(TextureObject::surfaceVtbl9, surfaceGetDesc9);
  set<13>(TextureObject::surfaceVtbl9, surfaceLockRect9);
  set<14>(TextureObject::surfaceVtbl9, surfaceUnlockRect9);

  fillStubs(BufferObject::vtbl7, vb7Arity, 9);
  fillStubs(BufferObject::vtbl8, vb89Arity, 14);
  fillStubs(BufferObject::vtbl89, vb89Arity, 14);
  for (Vtbl *table : {&BufferObject::vtbl7, &BufferObject::vtbl8, &BufferObject::vtbl89}) {
    set<0>(*table, bufferQuery);
    set<1>(*table, bufferAddRef);
    set<2>(*table, bufferRelease);
  }
  for (Vtbl *table : {&BufferObject::vtbl8, &BufferObject::vtbl89}) {
    set<4>(*table, bufferSetPrivateData);
    set<5>(*table, bufferGetPrivateData);
  }
  set<0>(BufferObject::vtbl8, bufferQuery8);
  set<3>(BufferObject::vtbl8, bufferGetDevice8);
  set<7>(BufferObject::vtbl8, bufferSetPriority8);
  set<8>(BufferObject::vtbl8, bufferGetPriority8);
  set<9>(BufferObject::vtbl8, bufferPreLoad8);
  set<10>(BufferObject::vtbl8, bufferGetType8);
  set<3>(BufferObject::vtbl7, bufferLock7);
  set<4>(BufferObject::vtbl7, bufferUnlock);
  set<11>(BufferObject::vtbl8, bufferLock89);
  set<12>(BufferObject::vtbl8, bufferUnlock8);
  set<13>(BufferObject::vtbl8, bufferGetDesc8);
  set<11>(BufferObject::vtbl89, bufferLock89);
  set<12>(BufferObject::vtbl89, bufferUnlock9);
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
Vtbl BufferObject::vtbl8{};
Vtbl BufferObject::vtbl89{};
Vtbl StateBlockObject::vtbl9{};
Vtbl QueryObject::vtbl9{};

Backend *d3d8Backend(void *deviceFace) { return asDevice(deviceFace)->backend.get(); }

void setD3D8BackendFactoryForTests(BackendFactory factory) { d3d8FactoryOverride = factory; }

// Test-only adapters for checking named reasons across the ABI boundary.
#if defined(__GNUC__)
#define OV_D3D8_TEST_HOOK __attribute__((visibility("hidden")))
#else
#define OV_D3D8_TEST_HOOK
#endif
OV_D3D8_TEST_HOOK const char *d3d8LastMappingReason() { return input::reasonName(d3d8LastReason); }

OV_D3D8_TEST_HOOK Status d3d8MapPrimitiveForTests(DWORD type, BackendPrimitive *out,
                                                  const char **reason) {
  input::Reason mapped = input::Reason::None;
  const Status status = input::mapD3DPrimitive(type, out, &mapped);
  d3d8LastReason = status == Status::Ok ? input::Reason::None : mapped;
  if (reason)
    *reason = input::reasonName(mapped);
  return status;
}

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
  if (sdkVersion != abi::D3D_SDK_VERSION_8)
    return nullptr;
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
