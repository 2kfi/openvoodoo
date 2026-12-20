#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d11_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <new>
#include <unordered_map>
#include <vector>

namespace ov {

namespace d3d11 {

using Vtbl = compat::Vtbl<128>;
using compat::fillStubs;
using compat::set;

using BackendSelector = std::unique_ptr<Backend> (*)(u32 driverType, bool *localPath);

namespace {
BackendSelector g_testSelector = nullptr;
BackendKind g_lastSelectedKind = BackendKind::Software;
const char *g_lastReason = nullptr;
}

void setBackendSelectorForTests(BackendSelector selector) { g_testSelector = selector; }
BackendKind lastSelectedKindForTests() { return g_lastSelectedKind; }
const char *lastBackendReasonForTests() { return g_lastReason; }

struct BackendSelection {
  std::unique_ptr<Backend> backend;
  bool localPath = false;
};

struct Face {
  const Vtbl *vtbl;
  void *object;
};

constexpr Guid IID_ID3D11InputLayout = {0xe4819ddc, 0x4cf0, 0x4025, {0xbd, 0x26, 0x5d, 0xe8, 0x2a, 0x3e, 0x07, 0xb7}};
constexpr Guid IID_ID3D11VertexShader = {0x3b301d64, 0xd678, 0x4289, {0x88, 0x97, 0x22, 0xf8, 0x92, 0x8b, 0x72, 0xf3}};
constexpr Guid IID_ID3D11PixelShader = {0xea82e40d, 0x51dc, 0x4f33, {0x93, 0xd4, 0xdb, 0x7c, 0x91, 0x25, 0xae, 0x8c}};
constexpr Guid IID_ID3D11Query = {0xd6c00747, 0x87b7, 0x425e, {0xb8, 0x4d, 0x44, 0xd1, 0x08, 0x56, 0x0a, 0xfd}};

constexpr u32 D3D11_BIND_INDEX_BUFFER = 0x2;
constexpr u32 D3D11_BIND_DEPTH_STENCIL = 0x40;
constexpr u32 D3D11_MAP_WRITE = 2;
constexpr u32 D3D11_MAP_READ_WRITE = 3;
constexpr u32 DXGI_FORMAT_R32_UINT = 0x2a;
constexpr u32 DXGI_FORMAT_R16_UINT = 0x39;
constexpr u32 D3D11_CULL_FRONT = 2;
constexpr u32 D3D11_CULL_BACK = 3;
constexpr u32 D3D11_TEXTURE_ADDRESS_WRAP = 1;
constexpr u32 D3D11_TEXTURE_ADDRESS_MIRROR = 2;
constexpr u32 D3D11_DEPTH_WRITE_MASK_ALL = 1;
constexpr u32 D3D11_BLEND_ONE = 2;
constexpr u32 D3D11_BLEND_SRC_ALPHA = 5;
constexpr u32 D3D11_BLEND_INV_SRC_ALPHA = 6;
constexpr u32 D3D11_BLEND_DST_COLOR = 9;
constexpr u32 D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP = 5;
constexpr u32 D3D11_PRIMITIVE_TOPOLOGY_TRIANGLEFAN = 6;
constexpr u32 D3D11_DEVICE_CONTEXT_IMMEDIATE = 1;
constexpr u32 D3D11_CREATE_DEVICE_SINGLETHREADED_LOCAL = 0x1;

// Mirror of the MinGW-w64 D3D11 state descriptions. Sizes are asserted so a
// caller compiled against the real headers keeps the same layout.
struct RenderTargetBlendDesc {
  u32 blendEnable;
  u32 srcBlend;
  u32 destBlend;
  u32 blendOp;
  u32 srcBlendAlpha;
  u32 destBlendAlpha;
  u32 blendOpAlpha;
  u8 renderTargetWriteMask;
};
struct BlendDesc {
  u32 alphaToCoverageEnable;
  u32 independentBlendEnable;
  RenderTargetBlendDesc renderTarget[8];
};
static_assert(sizeof(RenderTargetBlendDesc) == 32, "D3D11_RENDER_TARGET_BLEND_DESC layout");
static_assert(sizeof(BlendDesc) == 264, "D3D11_BLEND_DESC layout");

struct DepthStencilOpDesc {
  u32 stencilFailOp;
  u32 stencilDepthFailOp;
  u32 stencilPassOp;
  u32 stencilFunc;
};
struct DepthStencilDesc {
  u32 depthEnable;
  u32 depthWriteMask;
  u32 depthFunc;
  u32 stencilEnable;
  u8 stencilReadMask;
  u8 stencilWriteMask;
  DepthStencilOpDesc frontFace;
  DepthStencilOpDesc backFace;
};
static_assert(sizeof(DepthStencilOpDesc) == 16, "D3D11_DEPTH_STENCILOP_DESC layout");
static_assert(sizeof(DepthStencilDesc) == 52, "D3D11_DEPTH_STENCIL_DESC layout");

struct RasterizerDesc {
  u32 fillMode;
  u32 cullMode;
  u32 frontCounterClockwise;
  i32 depthBias;
  float depthBiasClamp;
  float slopeScaledDepthBias;
  u32 depthClipEnable;
  u32 scissorEnable;
  u32 multisampleEnable;
  u32 antialiasedLineEnable;
};
static_assert(sizeof(RasterizerDesc) == 40, "D3D11_RASTERIZER_DESC layout");

struct SamplerDesc {
  u32 filter;
  u32 addressU;
  u32 addressV;
  u32 addressW;
  float mipLodBias;
  u32 maxAnisotropy;
  u32 comparisonFunc;
  float borderColor[4];
  float minLod;
  float maxLod;
};
static_assert(sizeof(SamplerDesc) == 52, "D3D11_SAMPLER_DESC layout");

struct InputElementDesc {
  const char *semanticName;
  u32 semanticIndex;
  u32 format;
  u32 inputSlot;
  u32 alignedByteOffset;
  u32 inputSlotClass;
  u32 instanceDataStepRate;
};
static_assert(sizeof(InputElementDesc) == (sizeof(void *) == 8 ? 32u : 28u),
              "D3D11_INPUT_ELEMENT_DESC layout");
static_assert(sizeof(BackendVertex) == sizeof(Vertex), "backend and rasterizer vertex layouts");

HRESULT asHresult(Status status) {
  switch (status) {
  case Status::Ok: return S_OK;
  case Status::Unsupported: return E_NOTIMPL;
  case Status::InvalidArgument: return E_INVALIDARG;
  case Status::OutOfMemory: return E_OUTOFMEMORY;
  default: return E_FAIL;
  }
}

// Local CPU fallback for the software driver or an unusable factory result. It
// exposes the same Backend interface as hardware so clear and draw share one path.
class SoftwareBackend final : public Backend {
public:
  BackendKind kind() const override { return BackendKind::Software; }

  Status initialize(const BackendDesc &desc) override {
    if (desc.width <= 0 || desc.height <= 0 || !target_.create(desc.width, desc.height, desc.format))
      return Status::OutOfMemory;
    desc_ = desc;
    raster_ = std::unique_ptr<Rasterizer>(new Rasterizer(target_));
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    applyState();
    return Status::Ok;
  }

  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    if (!handle || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    *handle = 0;
    Surface surface;
    if (!surface.create(width, height, format))
      return Status::OutOfMemory;
    if (data) {
      const size_t rowBytes = static_cast<size_t>(width) * bytesPerPixel(format);
      const u8 *src = static_cast<const u8 *>(data);
      for (int y = 0; y < height; ++y)
        std::memcpy(surface.row(y), src + static_cast<size_t>(y) * rowBytes, rowBytes);
    }
    const u64 key = nextHandle_++;
    textures_.emplace(key, std::move(surface));
    *handle = key;
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    auto it = textures_.find(handle);
    if (it == textures_.end() || !data || width <= 0 || height <= 0 ||
        it->second.width() != width || it->second.height() != height)
      return Status::InvalidArgument;
    const size_t rowBytes = static_cast<size_t>(width) *
                            bytesPerPixel(it->second.format());
    const u8 *src = static_cast<const u8 *>(data);
    for (int y = 0; y < height; ++y)
      std::memcpy(it->second.row(y), src + static_cast<size_t>(y) * rowBytes, rowBytes);
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    if (!handle)
      return Status::InvalidArgument;
    *handle = 0;
    const u64 key = nextHandle_++;
    auto &buffer = buffers_[key];
    if (data && bytes)
      buffer.assign(static_cast<const u8 *>(data), static_cast<const u8 *>(data) + bytes);
    else
      buffer.resize(bytes);
    *handle = key;
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    auto it = buffers_.find(handle);
    if (it == buffers_.end() || !data || it->second.size() != bytes)
      return Status::InvalidArgument;
    std::memcpy(it->second.data(), data, bytes);
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    textures_.erase(handle);
    buffers_.erase(handle);
    if (state_.texture == handle)
      state_.texture = 0;
    return Status::Ok;
  }

  Status saveState(BackendState *state) const override {
    if (!state)
      return Status::InvalidArgument;
    *state = state_;
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    state_ = state;
    applyState();
    return Status::Ok;
  }

  Status clear(const Color &color, float depth) override {
    if (!raster_)
      return Status::NoDevice;
    raster_->clear(color, depth);
    return Status::Ok;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64, const u32 *indices, size_t indexCount) override {
    if (!raster_ || !vertices || !count)
      return Status::InvalidArgument;
    applyState();
    std::vector<BackendVertex> selected;
    if (indices) {
      if (!indexCount)
        return Status::InvalidArgument;
      selected.reserve(indexCount);
      for (size_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= count)
          return Status::InvalidArgument;
        selected.push_back(vertices[indices[i]]);
      }
      vertices = selected.data();
      count = selected.size();
    }
    const Vertex *rasterVertices = reinterpret_cast<const Vertex *>(vertices);
    switch (primitive) {
    case BackendPrimitive::PointList: raster_->drawPoints(rasterVertices, count); break;
    case BackendPrimitive::LineList: raster_->drawLines(rasterVertices, count); break;
    case BackendPrimitive::TriangleList: raster_->drawTriangles(rasterVertices, count); break;
    case BackendPrimitive::TriangleStrip:
      for (size_t i = 2; i < count; ++i)
        raster_->drawTriangle(rasterVertices[i - 2], rasterVertices[i - 1], rasterVertices[i]);
      break;
    case BackendPrimitive::TriangleFan:
      for (size_t i = 2; i < count; ++i)
        raster_->drawTriangle(rasterVertices[0], rasterVertices[i - 1], rasterVertices[i]);
      break;
    }
    return Status::Ok;
  }

  Status present() override { return Status::Ok; }

  Surface *frontSurface() override { return &target_; }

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
    auto it = textures_.find(state_.texture);
    raster_->setTexture(it == textures_.end() ? nullptr : &it->second);
  }

  BackendDesc desc_{};
  BackendState state_{};
  Surface target_;
  std::unique_ptr<Rasterizer> raster_;
  std::unordered_map<u64, Surface> textures_;
  std::unordered_map<u64, std::vector<u8>> buffers_;
  u64 nextHandle_ = 1;
};

// The Backend contract has no pixel readback. A selected software backend owns
// its render target, so replay its commands into a local mirror for Map(READ).
class MirroringBackend final : public Backend {
public:
  explicit MirroringBackend(std::unique_ptr<Backend> real)
      : real_(std::move(real)), mirror_(new SoftwareBackend()) {}

  BackendKind kind() const override { return real_->kind(); }

  Status initialize(const BackendDesc &desc) override {
    Status status = real_->initialize(desc);
    if (status != Status::Ok)
      return status;
    status = mirror_->initialize(desc);
    if (status != Status::Ok)
      return status;
    mirrorHandles_.clear();
    return Status::Ok;
  }

  bool available() const override { return real_->available(); }
  const char *unavailableReason() const override { return real_->unavailableReason(); }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    u64 primary = 0;
    Status status = real_->createTexture(width, height, format, data, &primary);
    if (status != Status::Ok)
      return status;
    u64 copy = 0;
    status = mirror_->createTexture(width, height, format, data, &copy);
    if (status != Status::Ok) {
      real_->destroyResource(primary);
      return status;
    }
    mirrorHandles_[primary] = copy;
    *handle = primary;
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    Status status = real_->updateTexture(handle, width, height, data);
    if (status != Status::Ok)
      return status;
    const u64 copy = mirrorHandle(handle);
    return copy ? mirror_->updateTexture(copy, width, height, data) : Status::InvalidArgument;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    return real_->createBuffer(data, bytes, handle);
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    return real_->updateBuffer(handle, data, bytes);
  }

  Status destroyResource(u64 handle) override {
    Status status = real_->destroyResource(handle);
    if (status != Status::Ok)
      return status;
    const u64 copy = mirrorHandle(handle);
    mirrorHandles_.erase(handle);
    return copy ? mirror_->destroyResource(copy) : Status::Ok;
  }

  Status saveState(BackendState *state) const override { return real_->saveState(state); }

  Status restoreState(const BackendState &state) override {
    Status status = real_->restoreState(state);
    if (status != Status::Ok)
      return status;
    BackendState mirrored = state;
    if (mirrored.texture) {
      const u64 copy = mirrorHandle(mirrored.texture);
      if (!copy)
        return Status::InvalidArgument;
      mirrored.texture = copy;
    }
    return mirror_->restoreState(mirrored);
  }

  Status clear(const Color &color, float depth) override {
    Status status = real_->clear(color, depth);
    if (status != Status::Ok)
      return status;
    return mirror_->clear(color, depth);
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer, const u32 *indices, size_t indexCount) override {
    Status status = real_->draw(primitive, vertices, count, vertexBuffer, indices, indexCount);
    if (status != Status::Ok)
      return status;
    // The in-shim software backend consumes the decoded vertex array directly.
    return mirror_->draw(primitive, vertices, count, 0, indices, indexCount);
  }

  Status present() override { return real_->present(); }
  Surface *frontSurface() override { return mirror_->frontSurface(); }

private:
  u64 mirrorHandle(u64 handle) const {
    auto it = mirrorHandles_.find(handle);
    return it == mirrorHandles_.end() ? 0 : it->second;
  }

  std::unique_ptr<Backend> real_;
  std::unique_ptr<Backend> mirror_;
  std::unordered_map<u64, u64> mirrorHandles_;
};

struct DeviceObject;
struct ContextObject;
struct SwapChainObject;
struct ViewObject;
struct StateObject;

using AddRefFn = ULONG (OV_STDCALL *)(void *);
using ReleaseFn = ULONG (OV_STDCALL *)(void *);

void retainInterface(void *object) {
  if (!object)
    return;
  void **table = *reinterpret_cast<void ***>(object);
  reinterpret_cast<AddRefFn>(table[1])(object);
}

void releaseInterface(void *object) {
  if (!object)
    return;
  void **table = *reinterpret_cast<void ***>(object);
  reinterpret_cast<ReleaseFn>(table[2])(object);
}

struct PrivateValue {
  std::vector<u8> bytes;
  void *interfaceObject = nullptr;
};

struct PrivateData {
  std::unordered_map<Guid, PrivateValue> values;

  ~PrivateData() {
    for (auto &item : values)
      releaseInterface(item.second.interfaceObject);
  }
};

void replacePrivateValue(PrivateData &store, const Guid &tag, PrivateValue &&value) {
  auto it = store.values.find(tag);
  if (it == store.values.end()) {
    store.values.emplace(tag, std::move(value));
    return;
  }
  releaseInterface(it->second.interfaceObject);
  it->second = std::move(value);
}

void clearPrivateValue(PrivateData &store, const Guid &tag) {
  auto it = store.values.find(tag);
  if (it == store.values.end())
    return;
  releaseInterface(it->second.interfaceObject);
  store.values.erase(it);
}

HRESULT setPrivateBytes(PrivateData &store, const Guid &tag, u32 size, const void *data) {
  if (!data && size)
    return E_INVALIDARG;
  if (!data || size == 0) {
    clearPrivateValue(store, tag);
    return S_OK;
  }
  const auto *bytes = static_cast<const u8 *>(data);
  PrivateValue value;
  value.bytes.assign(bytes, bytes + size);
  replacePrivateValue(store, tag, std::move(value));
  return S_OK;
}

HRESULT setPrivateInterface(PrivateData &store, const Guid &tag, const void *object) {
  if (!object) {
    clearPrivateValue(store, tag);
    return S_OK;
  }
  void *held = const_cast<void *>(object);
  retainInterface(held); // AddRef first so replacing the same pointer cannot drop its last reference.
  PrivateValue value;
  const auto *bytes = reinterpret_cast<const u8 *>(&held);
  value.bytes.assign(bytes, bytes + sizeof(held));
  value.interfaceObject = held;
  replacePrivateValue(store, tag, std::move(value));
  return S_OK;
}

HRESULT getPrivateBytes(PrivateData &store, const Guid &tag, u32 *size, void *data) {
  if (!size)
    return E_INVALIDARG;
  const auto it = store.values.find(tag);
  if (it == store.values.end()) {
    *size = 0;
    return E_FAIL;
  }
  const u32 stored = static_cast<u32>(it->second.bytes.size());
  if (!data) {
    *size = stored;
    return S_OK;
  }
  if (*size < stored)
    return E_FAIL;
  if (stored)
    std::memcpy(data, it->second.bytes.data(), stored);
  *size = stored;
  return S_OK;
}

template <typename T> PrivateData &privateDataOf(void *face) {
  return static_cast<T *>(static_cast<Face *>(face)->object)->privateData;
}

template <typename T>
HRESULT OV_STDCALL objectSetPrivateData(void *face, const Guid &tag, u32 size, const void *data) {
  return setPrivateBytes(privateDataOf<T>(face), tag, size, data);
}

template <typename T>
HRESULT OV_STDCALL objectSetPrivateDataInterface(void *face, const Guid &tag, const void *object) {
  return setPrivateInterface(privateDataOf<T>(face), tag, object);
}

template <typename T>
HRESULT OV_STDCALL objectGetPrivateData(void *face, const Guid &tag, u32 *size, void *data) {
  return getPrivateBytes(privateDataOf<T>(face), tag, size, data);
}

struct ResourceObject {
  static Vtbl bufferVtbl;
  static Vtbl textureVtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  u32 dimension = 0;
  abi11::BufferDesc bufferDesc{};
  abi11::Texture2DDesc textureDesc{};
  std::unique_ptr<Surface> owned;
  Surface *surface = nullptr;
  std::vector<u8> bytes;
  u64 backendHandle = 0;
  u64 renderTargetHandle = 0;
  DeviceObject *device = nullptr;
  bool isBackBuffer = false;
  bool mapped = false;
  u32 mappedType = 0;
  std::shared_ptr<ResourceObject> keeper;
};

enum ViewKind { ViewRenderTarget, ViewShaderResource, ViewDepthStencil };

struct ViewObject {
  static Vtbl renderTargetVtbl;
  static Vtbl shaderResourceVtbl;
  static Vtbl depthStencilVtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  ViewKind kind = ViewRenderTarget;
  std::shared_ptr<ResourceObject> resource;
  ~ViewObject();
  std::shared_ptr<ViewObject> keeper;
};

enum ObjectKind {
  ObjectBlend,
  ObjectDepthStencil,
  ObjectRasterizer,
  ObjectSampler,
  ObjectInputLayout,
  ObjectVertexShader,
  ObjectPixelShader,
  ObjectQuery
};

struct StateObject {
  static Vtbl blendVtbl;
  static Vtbl depthStencilVtbl;
  static Vtbl rasterizerVtbl;
  static Vtbl samplerVtbl;
  static Vtbl inputLayoutVtbl;
  static Vtbl vertexShaderVtbl;
  static Vtbl pixelShaderVtbl;
  static Vtbl queryVtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  ObjectKind kind = ObjectBlend;
  BlendDesc blendDesc{};
  DepthStencilDesc depthDesc{};
  RasterizerDesc rasterDesc{};
  SamplerDesc samplerDesc{};
  std::vector<InputElementDesc> elements;
  size_t bytecodeSize = 0;
  u32 queryType = 0;
  std::shared_ptr<StateObject> keeper;
};

struct DeviceObject {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  u32 flags = 0;
  u32 level = abi11::D3D_FEATURE_LEVEL_11_0;
  u32 exceptionMode = 0;
  ContextObject *context = nullptr;
  std::unique_ptr<Backend> backend;
  bool localBackend = false;
  int width = 640;
  int height = 480;
  BackendState initialState{};

  explicit DeviceObject(BackendSelection selection)
      : backend(std::move(selection.backend)), localBackend(selection.localPath) {}
};

struct ContextObject {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  DeviceObject *device = nullptr;
  std::shared_ptr<ResourceObject> vertexBuffer;
  std::shared_ptr<ResourceObject> indexBuffer;
  std::shared_ptr<ResourceObject> pendingTextureWrite;
  std::vector<std::shared_ptr<ViewObject>> renderTargets;
  std::shared_ptr<ViewObject> depthView;
  std::shared_ptr<ViewObject> shaderResource;
  std::shared_ptr<StateObject> blend;
  std::shared_ptr<StateObject> depthState;
  std::shared_ptr<StateObject> rasterState;
  std::shared_ptr<StateObject> sampler;
  std::shared_ptr<StateObject> inputLayout;
  std::shared_ptr<StateObject> vertexShader;
  std::shared_ptr<StateObject> pixelShader;
  u32 stride = 0;
  u32 indexFormat = DXGI_FORMAT_R16_UINT;
  u32 indexOffset = 0;
  u32 topology = abi11::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  u32 viewportCount = 0;
  u32 scissorCount = 0;
  abi11::Viewport viewport{0, 0, 0, 0, 0, 1};
  Rect scissor{0, 0, 0, 0};
  BackendState backendState{};

  explicit ContextObject(DeviceObject *owner) : device(owner), backendState(owner->initialState) {}
};

struct SwapChainObject {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  PrivateData privateData;
  DeviceObject *device = nullptr;
  abi11::SwapChainDesc desc{};
  std::unique_ptr<Surface> front;
  std::shared_ptr<ResourceObject> back;

  SwapChainObject(DeviceObject *owner, const abi11::SwapChainDesc &swapDesc,
                  std::unique_ptr<Surface> frontSurface, std::shared_ptr<ResourceObject> backBuffer)
      : device(owner), desc(swapDesc), front(std::move(frontSurface)), back(std::move(backBuffer)) {}
};

constexpr u32 MaxBufferBytes = 16u * 1024u * 1024u;
constexpr u32 MaxTextureDimension = 8192;
// D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT and
// D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT from the MinGW-w64 d3d11.h.
constexpr u32 MaxInputLayoutElements = 32;
constexpr u32 MaxInputLayoutSlots = 32;

DeviceObject *asDevice(void *face) { return static_cast<DeviceObject *>(static_cast<Face *>(face)->object); }
ContextObject *asContext(void *face) { return static_cast<ContextObject *>(static_cast<Face *>(face)->object); }
ResourceObject *asResource(void *face) { return static_cast<ResourceObject *>(static_cast<Face *>(face)->object); }
ViewObject *asView(void *face) { return static_cast<ViewObject *>(static_cast<Face *>(face)->object); }
StateObject *asState(void *face) { return static_cast<StateObject *>(static_cast<Face *>(face)->object); }
SwapChainObject *asSwapChain(void *face) { return static_cast<SwapChainObject *>(static_cast<Face *>(face)->object); }

template <typename T> T *makeResource(u32 dimension) {
  auto *object = new T();
  object->dimension = dimension;
  object->face = {dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER ? &T::bufferVtbl
                                                                     : &T::textureVtbl,
                  object};
  object->keeper = std::shared_ptr<T>(object);
  return object;
}

ULONG OV_STDCALL deviceAddRef(void *face);
ULONG OV_STDCALL contextAddRef(void *face);
ULONG OV_STDCALL contextRelease(void *face);
ULONG OV_STDCALL resourceAddRef(void *face);
ULONG OV_STDCALL resourceRelease(void *face);
ULONG OV_STDCALL viewAddRef(void *face);
ULONG OV_STDCALL stateAddRef(void *face);
ULONG OV_STDCALL swapAddRef(void *face);

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (iid == IID_IUnknown || iid == abi11::IID_ID3D11Device) {
    *result = face;
    deviceAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL deviceAddRef(void *face) { return ++asDevice(face)->refs; }

ULONG OV_STDCALL deviceRelease(void *face) {
  DeviceObject *device = asDevice(face);
  const ULONG refs = --device->refs;
  if (refs == 0) {
    ContextObject *context = device->context;
    device->context = nullptr;
    delete device;
    if (context) {
      context->device = nullptr;
      contextRelease(&context->face);
    }
  }
  return refs;
}

HRESULT OV_STDCALL contextQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (iid == IID_IUnknown || iid == abi11::IID_ID3D11DeviceContext ||
      iid == abi11::IID_ID3D11DeviceChild) {
    *result = face;
    contextAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL contextAddRef(void *face) { return ++asContext(face)->refs; }

ULONG OV_STDCALL contextRelease(void *face) {
  ContextObject *context = asContext(face);
  const ULONG refs = --context->refs;
  if (refs == 0) {
    DeviceObject *device = context->device;
    context->device = nullptr;
    delete context;
    if (device) {
      device->context = nullptr;
      deviceRelease(&device->face);
    }
  }
  return refs;
}

HRESULT OV_STDCALL contextGetDevice(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  *result = context->device ? &context->device->face : nullptr;
  if (*result)
    deviceAddRef(*result);
  return *result ? S_OK : E_FAIL;
}

const Guid &objectIid(ObjectKind kind) {
  switch (kind) {
  case ObjectBlend: return abi11::IID_ID3D11BlendState;
  case ObjectDepthStencil: return abi11::IID_ID3D11DepthStencilState;
  case ObjectRasterizer: return abi11::IID_ID3D11RasterizerState;
  case ObjectSampler: return abi11::IID_ID3D11SamplerState;
  case ObjectInputLayout: return IID_ID3D11InputLayout;
  case ObjectVertexShader: return IID_ID3D11VertexShader;
  case ObjectPixelShader: return IID_ID3D11PixelShader;
  case ObjectQuery: return IID_ID3D11Query;
  }
  return abi11::IID_ID3D11BlendState;
}

const Vtbl &objectVtbl(ObjectKind kind) {
  switch (kind) {
  case ObjectBlend: return StateObject::blendVtbl;
  case ObjectDepthStencil: return StateObject::depthStencilVtbl;
  case ObjectRasterizer: return StateObject::rasterizerVtbl;
  case ObjectSampler: return StateObject::samplerVtbl;
  case ObjectInputLayout: return StateObject::inputLayoutVtbl;
  case ObjectVertexShader: return StateObject::vertexShaderVtbl;
  case ObjectPixelShader: return StateObject::pixelShaderVtbl;
  case ObjectQuery: return StateObject::queryVtbl;
  }
  return StateObject::blendVtbl;
}

HRESULT makeState(void **result, ObjectKind kind) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto *state = new StateObject();
  state->kind = kind;
  state->face = {&objectVtbl(kind), state};
  state->keeper = std::shared_ptr<StateObject>(state);
  *result = &state->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateBuffer(void *face, const abi11::BufferDesc *desc,
                                      const abi11::SubresourceData *initialData, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!desc || !face || desc->byteWidth == 0 || desc->byteWidth > MaxBufferBytes)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  u64 handle = 0;
  Status status = device->backend->createBuffer(nullptr, desc->byteWidth, &handle);
  if (status != Status::Ok)
    return asHresult(status);
  ResourceObject *buffer = makeResource<ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_BUFFER);
  buffer->device = device;
  deviceAddRef(&device->face);
  buffer->bufferDesc = *desc;
  buffer->backendHandle = handle;
  try {
    buffer->bytes.resize(desc->byteWidth);
  } catch (const std::bad_alloc &) {
    resourceRelease(&buffer->face);
    return E_OUTOFMEMORY;
  }
  if (initialData && initialData->sysMem)
    std::memcpy(buffer->bytes.data(), initialData->sysMem, desc->byteWidth);
  status = device->backend->updateBuffer(handle, buffer->bytes.data(), buffer->bytes.size());
  if (status != Status::Ok) {
    resourceRelease(&buffer->face);
    return asHresult(status);
  }
  *result = &buffer->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateTexture2D(void *face, const abi11::Texture2DDesc *desc,
                                         const abi11::SubresourceData *initialData, void **result) {
  if (!result || !face || !desc)
    return E_INVALIDARG;
  *result = nullptr;
  if (desc->width == 0 || desc->height == 0 || desc->width > MaxTextureDimension ||
      desc->height > MaxTextureDimension || desc->mipLevels > 1 || desc->arraySize != 1 ||
      desc->format != abi11::DXGI_FORMAT_R8G8B8A8_UNORM || desc->sampleDesc.count != 1)
    return E_INVALIDARG;
  const size_t rowBytes = static_cast<size_t>(desc->width) * 4;
  const u32 pitch = initialData ? initialData->sysMemPitch : 0;
  if (initialData && initialData->sysMem && pitch && pitch < rowBytes)
    return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  u64 handle = 0;
  Status textureStatus = device->backend->createTexture(
      static_cast<int>(desc->width), static_cast<int>(desc->height),
      PixelFormat::ARGB8888, nullptr, &handle);
  if (textureStatus != Status::Ok)
    return asHresult(textureStatus);
  u64 renderTargetHandle = 0;
  if (desc->bindFlags & abi11::D3D11_BIND_RENDER_TARGET) {
    const BackendRenderTargetDesc targetDesc{static_cast<int>(desc->width),
                                              static_cast<int>(desc->height),
                                              PixelFormat::ARGB8888};
    const Status targetStatus = device->backend->createRenderTarget(targetDesc,
                                                                      &renderTargetHandle);
    if (targetStatus != Status::Ok && targetStatus != Status::Unsupported) {
      if (renderTargetHandle)
        device->backend->destroyRenderTarget(renderTargetHandle);
      device->backend->destroyResource(handle);
      return asHresult(targetStatus);
    }
  }
  std::vector<u8> pixels;
  if (initialData && initialData->sysMem) {
    const size_t step = pitch ? pitch : rowBytes;
    try {
      pixels.resize(static_cast<size_t>(desc->height) * rowBytes);
    } catch (const std::bad_alloc &) {
      if (renderTargetHandle)
        device->backend->destroyRenderTarget(renderTargetHandle);
      device->backend->destroyResource(handle);
      return E_OUTOFMEMORY;
    }
    const u8 *src = static_cast<const u8 *>(initialData->sysMem);
    for (u32 y = 0; y < desc->height; ++y)
      std::memcpy(pixels.data() + static_cast<size_t>(y) * rowBytes,
                  src + static_cast<size_t>(y) * step, rowBytes);
    textureStatus = device->backend->updateTexture(handle, static_cast<int>(desc->width),
                                                   static_cast<int>(desc->height), pixels.data());
    if (textureStatus != Status::Ok) {
      if (renderTargetHandle)
        device->backend->destroyRenderTarget(renderTargetHandle);
      device->backend->destroyResource(handle);
      return asHresult(textureStatus);
    }
  }
  ResourceObject *resource = makeResource<ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D);
  resource->device = device;
  deviceAddRef(&device->face);
  resource->textureDesc = *desc;
  resource->backendHandle = handle;
  resource->renderTargetHandle = renderTargetHandle;
  if (renderTargetHandle != 0) {
    resource->surface = device->backend->renderTargetSurface(renderTargetHandle);
    if (resource->surface && !pixels.empty())
      std::memcpy(resource->surface->pixels(), pixels.data(), pixels.size());
  } else if (device->localBackend) {
    resource->owned.reset(new Surface());
    if (!resource->owned->create(static_cast<int>(desc->width), static_cast<int>(desc->height),
                                 PixelFormat::ARGB8888)) {
      resourceRelease(&resource->face);
      return E_OUTOFMEMORY;
    }
    if (!pixels.empty())
      std::memcpy(resource->owned->pixels(), pixels.data(), pixels.size());
    resource->surface = resource->owned.get();
  }
  *result = &resource->face;
  return S_OK;
}

ResourceObject *textureResource(void *face, void **result) {
  *result = nullptr;
  if (!face)
    return nullptr;
  ResourceObject *texture = asResource(face);
  if (texture->dimension != abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    return nullptr;
  return texture;
}

HRESULT makeView(void **result, ViewKind kind, const Vtbl *vtbl, void *resourceFace) {
  ResourceObject *resource = textureResource(resourceFace, result);
  if (!resource || !resource->backendHandle)
    return E_INVALIDARG;
  if (kind == ViewRenderTarget && !resource->renderTargetHandle && !resource->isBackBuffer)
    return abi11::DXGI_ERROR_UNSUPPORTED;
  auto *view = new ViewObject();
  view->kind = kind;
  view->resource = resource->keeper;
  resourceAddRef(&resource->face);
  view->face = {vtbl, view};
  view->keeper = std::shared_ptr<ViewObject>(view);
  *result = &view->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRenderTargetView(void *face, void *resource, void *, void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  ResourceObject *texture = textureResource(resource, result);
  if (!texture || !(texture->textureDesc.bindFlags & abi11::D3D11_BIND_RENDER_TARGET))
    return E_INVALIDARG;
  return makeView(result, ViewRenderTarget, &ViewObject::renderTargetVtbl, resource);
}

HRESULT OV_STDCALL deviceCreateShaderResourceView(void *face, void *resource, void *, void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!textureResource(resource, result))
    return E_INVALIDARG;
  return makeView(result, ViewShaderResource, &ViewObject::shaderResourceVtbl, resource);
}

HRESULT OV_STDCALL deviceCreateDepthStencilView(void *face, void *resource, void *, void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  ResourceObject *texture = textureResource(resource, result);
  if (!texture || !(texture->textureDesc.bindFlags & D3D11_BIND_DEPTH_STENCIL))
    return E_INVALIDARG;
  return makeView(result, ViewDepthStencil, &ViewObject::depthStencilVtbl, resource);
}

HRESULT OV_STDCALL deviceCreateBlendState(void *, const BlendDesc *desc, void **result) {
  const HRESULT status = makeState(result, ObjectBlend);
  if (status != S_OK || !desc)
    return status;
  asState(*result)->blendDesc = *desc;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateDepthStencilState(void *, const DepthStencilDesc *desc, void **result) {
  const HRESULT status = makeState(result, ObjectDepthStencil);
  if (status != S_OK || !desc)
    return status;
  asState(*result)->depthDesc = *desc;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRasterizerState(void *, const RasterizerDesc *desc, void **result) {
  const HRESULT status = makeState(result, ObjectRasterizer);
  if (status != S_OK || !desc)
    return status;
  asState(*result)->rasterDesc = *desc;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateSamplerState(void *, const SamplerDesc *desc, void **result) {
  const HRESULT status = makeState(result, ObjectSampler);
  if (status != S_OK || !desc)
    return status;
  asState(*result)->samplerDesc = *desc;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateInputLayout(void *, const InputElementDesc *elements, u32 count,
                                           const void *, size_t, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!elements || count == 0 || count > MaxInputLayoutElements)
    return E_INVALIDARG;
  for (u32 i = 0; i < count; ++i) {
    const InputElementDesc &element = elements[i];
    if (!element.semanticName || element.format == 0 ||
        element.inputSlot >= MaxInputLayoutSlots || element.inputSlotClass > 1)
      return E_INVALIDARG;
  }
  const HRESULT status = makeState(result, ObjectInputLayout);
  if (status != S_OK)
    return status;
  StateObject *layout = asState(*result);
  layout->elements.assign(elements, elements + count);
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateShader(void **result, ObjectKind kind, const void *bytecode,
                                      size_t bytes) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!bytecode || bytes == 0)
    return E_INVALIDARG;
  const HRESULT status = makeState(result, kind);
  if (status == S_OK)
    asState(*result)->bytecodeSize = bytes;
  return status;
}

HRESULT OV_STDCALL deviceCreateVertexShader(void *, const void *bytecode, size_t bytes, void *,
                                            void **result) {
  return deviceCreateShader(result, ObjectVertexShader, bytecode, bytes);
}

HRESULT OV_STDCALL deviceCreatePixelShader(void *, const void *bytecode, size_t bytes, void *,
                                           void **result) {
  return deviceCreateShader(result, ObjectPixelShader, bytecode, bytes);
}

HRESULT OV_STDCALL deviceCreateQuery(void *, const void *desc, void **result) {
  if (!desc)
    return E_INVALIDARG;
  const HRESULT status = makeState(result, ObjectQuery);
  if (status == S_OK)
    asState(*result)->queryType = *static_cast<const u32 *>(desc);
  return status;
}

HRESULT OV_STDCALL deviceCheckMultisampleQualityLevels(void *, u32 format, u32 sampleCount,
                                                       u32 *levels) {
  (void)format;
  if (!levels)
    return E_INVALIDARG;
  *levels = 0;
  return sampleCount <= 1 ? S_OK : E_INVALIDARG;
}

u32 OV_STDCALL deviceGetFeatureLevel(void *face) { return asDevice(face)->level; }
u32 OV_STDCALL deviceGetCreationFlags(void *face) { return asDevice(face)->flags; }

// The MinGW-w64 header defines no exception flags, so only the zero mode is accepted.
HRESULT OV_STDCALL deviceSetExceptionMode(void *face, u32 raiseFlags) {
  if (raiseFlags)
    return E_INVALIDARG;
  asDevice(face)->exceptionMode = 0;
  return S_OK;
}

u32 OV_STDCALL deviceGetExceptionMode(void *face) { return asDevice(face)->exceptionMode; }

HRESULT OV_STDCALL deviceGetDeviceRemovedReason(void *) { return S_OK; }

HRESULT OV_STDCALL deviceGetImmediateContext(void *face, void **result) {
  if (!result)
    return E_INVALIDARG;
  ContextObject *context = asDevice(face)->context;
  *result = context ? &context->face : nullptr;
  if (*result)
    contextAddRef(*result);
  return *result ? S_OK : E_FAIL;
}

u8 colorByte(float value) {
  if (!(value > 0.0f))
    return 0;
  if (value >= 1.0f)
    return 255;
  return static_cast<u8>(value * 255.0f + 0.5f);
}

CullMode toCullMode(u32 mode) {
  if (mode == D3D11_CULL_FRONT)
    return CullMode::Clockwise;
  if (mode == D3D11_CULL_BACK)
    return CullMode::CounterClockwise;
  return CullMode::None;
}

BlendMode toBlendMode(const BlendDesc &desc) {
  const RenderTargetBlendDesc &rt = desc.renderTarget[0];
  if (!rt.blendEnable)
    return BlendMode::None;
  if (rt.srcBlend == D3D11_BLEND_ONE && rt.destBlend == D3D11_BLEND_ONE)
    return BlendMode::Additive;
  if (rt.srcBlend == D3D11_BLEND_SRC_ALPHA && rt.destBlend == D3D11_BLEND_INV_SRC_ALPHA)
    return BlendMode::Alpha;
  if (rt.destBlend == D3D11_BLEND_DST_COLOR || rt.srcBlend == D3D11_BLEND_DST_COLOR)
    return BlendMode::Multiply;
  return BlendMode::None;
}

TextureFilter toTextureFilter(u32 filter) {
  return (filter & 0x14u) ? TextureFilter::Bilinear : TextureFilter::Nearest;
}

WrapMode toWrapMode(u32 address) {
  return address == D3D11_TEXTURE_ADDRESS_WRAP || address == D3D11_TEXTURE_ADDRESS_MIRROR
             ? WrapMode::Repeat
             : WrapMode::Clamp;
}

BackendPrimitive toPrimitive(u32 topology) {
  switch (topology) {
  case abi11::D3D_PRIMITIVE_TOPOLOGY_POINTLIST: return BackendPrimitive::PointList;
  case abi11::D3D_PRIMITIVE_TOPOLOGY_LINELIST: return BackendPrimitive::LineList;
  case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: return BackendPrimitive::TriangleStrip;
  case D3D11_PRIMITIVE_TOPOLOGY_TRIANGLEFAN: return BackendPrimitive::TriangleFan;
  default: return BackendPrimitive::TriangleList;
  }
}

Surface *resourceRenderSurface(ResourceObject *resource) {
  if (resource && resource->device && resource->device->backend &&
      resource->renderTargetHandle != 0) {
    Surface *surface = resource->device->backend->renderTargetSurface(resource->renderTargetHandle);
    if (surface && surface->valid())
      return surface;
  }
  return resource ? resource->surface : nullptr;
}

void syncRenderTargetMirror(ResourceObject *resource) {
  if (!resource || !resource->device || !resource->device->backend ||
      !resource->renderTargetHandle)
    return;
  Surface *target = resourceRenderSurface(resource);
  if (!target || !target->valid())
    return;
  if (resource->surface && target != resource->surface && resource->surface->valid() &&
      target->width() == resource->surface->width() &&
      target->height() == resource->surface->height()) {
    BlitFlags flags;
    resource->surface->blit(*target, {0, 0, target->width(), target->height()},
                            {0, 0, resource->surface->width(), resource->surface->height()}, flags);
  }
  // Keep the texture object synchronized when the same resource is later bound
  // as an SRV. The render-target surface and texture sampling handle are distinct.
  if (resource->backendHandle)
    resource->device->backend->updateTexture(resource->backendHandle, target->width(),
                                              target->height(), target->pixels());
}

void applyBackendState(ContextObject *context) {
  if (!context->device)
    return;
  BackendState &state = context->backendState;
  if (context->viewportCount) {
    const int x = static_cast<int>(context->viewport.topLeftX);
    const int y = static_cast<int>(context->viewport.topLeftY);
    state.viewport = {x, y, x + static_cast<int>(context->viewport.width),
                      y + static_cast<int>(context->viewport.height)};
  } else if (!context->renderTargets.empty() && context->renderTargets[0] &&
             context->renderTargets[0]->resource) {
    const auto &desc = context->renderTargets[0]->resource->textureDesc;
    state.viewport = {0, 0, static_cast<int>(desc.width), static_cast<int>(desc.height)};
  } else {
    state.viewport = {0, 0, context->device->width, context->device->height};
  }
  const bool scissorEnabled = context->rasterState && context->rasterState->rasterDesc.scissorEnable;
  state.scissor = scissorEnabled && context->scissorCount ? context->scissor : state.viewport;
  state.cull = context->rasterState ? toCullMode(context->rasterState->rasterDesc.cullMode)
                                    : CullMode::None;
  state.blend = context->blend ? toBlendMode(context->blend->blendDesc) : BlendMode::None;
  if (context->sampler) {
    state.filter = toTextureFilter(context->sampler->samplerDesc.filter);
    state.wrap = toWrapMode(context->sampler->samplerDesc.addressU);
  }
  if (context->depthState) {
    state.depthTest = context->depthState->depthDesc.depthEnable != 0;
    state.depthWrite = context->depthState->depthDesc.depthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
  }
  state.texture = context->shaderResource && context->shaderResource->resource
                      ? context->shaderResource->resource->backendHandle
                      : 0;
  context->device->backend->restoreState(state);
}

void syncResource(ContextObject *context, ResourceObject *resource) {
  if (!context->device || !resource)
    return;
  Backend *backend = context->device->backend.get();
  if (resource->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER) {
    backend->updateBuffer(resource->backendHandle, resource->bytes.data(), resource->bytes.size());
  } else if (Surface *surface = resourceRenderSurface(resource)) {
    backend->updateTexture(resource->backendHandle, surface->width(), surface->height(),
                           surface->pixels());
  }
}

HRESULT OV_STDCALL contextMap(void *face, void *resource, u32, u32 mapType, u32,
                              abi11::MappedSubresource *mapped) {
  if (!face || !resource || !mapped ||
      (mapType != abi11::D3D11_MAP_READ && mapType != abi11::D3D11_MAP_WRITE_DISCARD &&
       mapType != D3D11_MAP_WRITE && mapType != D3D11_MAP_READ_WRITE))
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  ResourceObject *object = asResource(resource);
  if (object->device != context->device)
    return E_INVALIDARG;
  if (object->mapped)
    return abi11::DXGI_ERROR_INVALID_CALL;
  if (object->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER) {
    mapped->data = object->bytes.empty() ? nullptr : object->bytes.data();
    mapped->rowPitch = static_cast<u32>(object->bytes.size());
    mapped->depthPitch = mapped->rowPitch;
  } else if (Surface *surface = resourceRenderSurface(object)) {
    mapped->data = surface->pixels();
    mapped->rowPitch = static_cast<u32>(surface->pitch());
    mapped->depthPitch = mapped->rowPitch * static_cast<u32>(surface->height());
  } else {
    return E_INVALIDARG;
  }
  if (!mapped->data)
    return E_INVALIDARG;
  object->mapped = true;
  object->mappedType = mapType;
  return S_OK;
}

HRESULT OV_STDCALL contextUnmap(void *face, void *resource, u32) {
  if (!resource || !face)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  ResourceObject *object = asResource(resource);
  if (object->device != context->device)
    return E_INVALIDARG;
  if (!object->mapped)
    return S_OK;
  if (object->mappedType != abi11::D3D11_MAP_READ)
    syncResource(context, object);
  object->mapped = false;
  object->mappedType = 0;
  return S_OK;
}

HRESULT OV_STDCALL contextIASetVertexBuffers(void *face, u32 startSlot, u32 count, void **buffers,
                                             const u32 *strides, const u32 *offsets) {
  if (!face || startSlot != 0 || count != 1 || !buffers || !buffers[0] || !strides)
    return E_INVALIDARG;
  if (*strides < sizeof(BackendVertex))
    return E_INVALIDARG;
  if (offsets && *offsets != 0)
    return E_INVALIDARG;
  ResourceObject *buffer = asResource(buffers[0]);
  if (buffer->dimension != abi11::D3D11_RESOURCE_DIMENSION_BUFFER ||
      !(buffer->bufferDesc.bindFlags & abi11::D3D11_BIND_VERTEX_BUFFER))
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  context->vertexBuffer = buffer->keeper;
  context->stride = *strides;
  return S_OK;
}

HRESULT OV_STDCALL contextIASetIndexBuffer(void *face, void *bufferFace, u32 format, u32 offset) {
  if (!face || !bufferFace || (format != DXGI_FORMAT_R16_UINT && format != DXGI_FORMAT_R32_UINT))
    return E_INVALIDARG;
  ResourceObject *buffer = asResource(bufferFace);
  if (buffer->dimension != abi11::D3D11_RESOURCE_DIMENSION_BUFFER ||
      !(buffer->bufferDesc.bindFlags & D3D11_BIND_INDEX_BUFFER))
    return E_INVALIDARG;
  const size_t indexWidth = format == DXGI_FORMAT_R16_UINT ? 2 : 4;
  if (offset % indexWidth != 0 || offset >= buffer->bytes.size())
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  context->indexBuffer = buffer->keeper;
  context->indexFormat = format;
  context->indexOffset = offset;
  return S_OK;
}

HRESULT OV_STDCALL contextIASetInputLayout(void *face, void *layoutFace) {
  if (!face)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  context->inputLayout.reset();
  if (!layoutFace)
    return S_OK;
  StateObject *layout = asState(layoutFace);
  if (layout->kind != ObjectInputLayout)
    return E_INVALIDARG;
  context->inputLayout = layout->keeper;
  return S_OK;
}

void OV_STDCALL contextVSSetShader(void *face, void *shaderFace, void *, u32) {
  if (!face)
    return;
  ContextObject *context = asContext(face);
  context->vertexShader.reset();
  if (shaderFace && asState(shaderFace)->kind == ObjectVertexShader)
    context->vertexShader = asState(shaderFace)->keeper;
}

void OV_STDCALL contextPSSetShader(void *face, void *shaderFace, void *, u32) {
  if (!face)
    return;
  ContextObject *context = asContext(face);
  context->pixelShader.reset();
  if (shaderFace && asState(shaderFace)->kind == ObjectPixelShader)
    context->pixelShader = asState(shaderFace)->keeper;
}

void OV_STDCALL contextPSSetShaderResources(void *face, u32 startSlot, u32 count, void **views) {
  ContextObject *context = asContext(face);
  if (startSlot != 0 || count > 1)
    return;
  context->shaderResource.reset();
  if (count && views && views[0] && asView(views[0])->kind == ViewShaderResource)
    context->shaderResource = asView(views[0])->keeper;
  applyBackendState(context);
}

void OV_STDCALL contextPSSetSamplers(void *face, u32 startSlot, u32 count, void **samplers) {
  ContextObject *context = asContext(face);
  if (startSlot != 0 || count > 1)
    return;
  context->sampler.reset();
  if (count && samplers && samplers[0] && asState(samplers[0])->kind == ObjectSampler)
    context->sampler = asState(samplers[0])->keeper;
  applyBackendState(context);
}

HRESULT OV_STDCALL contextIASetPrimitiveTopology(void *face, u32 topology) {
  asContext(face)->topology = topology;
  return S_OK;
}

HRESULT OV_STDCALL contextOMSetRenderTargets(void *face, u32 count, void **views, void *depthView) {
  if (!face || count > 8 || (count && !views))
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  std::vector<std::shared_ptr<ViewObject>> targets;
  targets.reserve(count);
  for (u32 i = 0; i < count; ++i) {
    if (!views[i]) {
      targets.emplace_back();
      continue;
    }
    ViewObject *view = asView(views[i]);
    if (view->kind != ViewRenderTarget || !view->resource ||
        view->resource->device != context->device ||
        (!view->resource->renderTargetHandle && !view->resource->isBackBuffer))
      return E_INVALIDARG;
    targets.push_back(view->keeper);
  }
  std::shared_ptr<ViewObject> depth;
  if (depthView) {
    ViewObject *view = asView(depthView);
    if (view->kind != ViewDepthStencil || !view->resource ||
        view->resource->device != context->device)
      return E_INVALIDARG;
    depth = view->keeper;
  }
  context->renderTargets = std::move(targets);
  context->depthView = std::move(depth);
  return S_OK;
}

void OV_STDCALL contextOMSetBlendState(void *face, void *stateFace, const float *, u32) {
  ContextObject *context = asContext(face);
  context->blend.reset();
  if (stateFace && asState(stateFace)->kind == ObjectBlend)
    context->blend = asState(stateFace)->keeper;
  applyBackendState(context);
}

void OV_STDCALL contextOMSetDepthStencilState(void *face, void *stateFace, u32) {
  ContextObject *context = asContext(face);
  context->depthState.reset();
  if (stateFace && asState(stateFace)->kind == ObjectDepthStencil)
    context->depthState = asState(stateFace)->keeper;
  applyBackendState(context);
}

void OV_STDCALL contextRSSetState(void *face, void *stateFace) {
  ContextObject *context = asContext(face);
  context->rasterState.reset();
  if (stateFace && asState(stateFace)->kind == ObjectRasterizer)
    context->rasterState = asState(stateFace)->keeper;
  applyBackendState(context);
}

HRESULT OV_STDCALL contextRSSetViewports(void *face, u32 count, const abi11::Viewport *viewports) {
  if (count > 16 || !viewports)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  context->viewportCount = count;
  if (count) {
    const abi11::Viewport &vp = viewports[0];
    if (vp.width <= 0 || vp.height <= 0)
      return E_INVALIDARG;
    context->viewport = vp;
  }
  applyBackendState(context);
  return S_OK;
}

void OV_STDCALL contextRSSetScissorRects(void *face, u32 count, const Rect *rects) {
  ContextObject *context = asContext(face);
  context->scissorCount = count;
  if (count && rects)
    context->scissor = rects[0];
  applyBackendState(context);
}

HRESULT OV_STDCALL contextClearRenderTargetView(void *face, void *viewFace, const float *color) {
  if (!viewFace || !color || !face)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  ViewObject *view = asView(viewFace);
  if (view->kind != ViewRenderTarget || !view->resource ||
      view->resource->device != context->device)
    return E_INVALIDARG;
  if (!view->resource->renderTargetHandle && !view->resource->isBackBuffer)
    return abi11::DXGI_ERROR_UNSUPPORTED;
  applyBackendState(context);
  const Color clearColor{colorByte(color[0]), colorByte(color[1]), colorByte(color[2]),
                         colorByte(color[3])};
  const HRESULT status = asHresult(context->device->backend->clearRenderTarget(
      view->resource->renderTargetHandle, clearColor, 1.0f));
  if (status == S_OK) {
    syncRenderTargetMirror(view->resource.get());
    if (view->resource->surface && !view->resource->renderTargetHandle)
      view->resource->surface->clear(clearColor);
  }
  return status;
}

HRESULT OV_STDCALL contextClearDepthStencilView(void *face, void *viewFace, u32 flags, float depth,
                                                u8) {
  if (!viewFace || !face)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  ViewObject *view = asView(viewFace);
  if (view->kind != ViewDepthStencil || !view->resource || !context->device)
    return E_INVALIDARG;
  if (flags & ~(abi11::D3D11_CLEAR_DEPTH | abi11::D3D11_CLEAR_STENCIL))
    return E_INVALIDARG;
  if (!flags)
    return S_OK;
  (void)depth;
  return E_NOTIMPL; // No target-specific depth/stencil storage is implemented.
}

HRESULT OV_STDCALL contextUpdateSubresource(void *face, void *resourceFace, u32, const void *,
                                            const void *data, u32 rowPitch, u32) {
  if (!face || !resourceFace || !data)
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  ResourceObject *object = asResource(resourceFace);
  if (object->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER) {
    if (object->bytes.size() < object->bufferDesc.byteWidth)
      return E_INVALIDARG;
    std::memcpy(object->bytes.data(), data, object->bufferDesc.byteWidth);
    syncResource(context, object);
    return S_OK;
  }
  Surface *surface = resourceRenderSurface(object);
  if (!surface || !surface->valid())
    return E_NOTIMPL;
  const size_t rowBytes = static_cast<size_t>(surface->width()) * 4;
  if (rowPitch < rowBytes)
    return E_INVALIDARG;
  const u8 *src = static_cast<const u8 *>(data);
  for (int y = 0; y < surface->height(); ++y)
    std::memcpy(surface->row(y), src + static_cast<size_t>(y) * rowPitch, rowBytes);
  syncResource(context, object);
  return S_OK;
}

HRESULT drawVertices(ContextObject *context, u32 vertexCount, u32 startVertex, const u32 *indices,
                     size_t indexCount) {
  if (!context->vertexBuffer || !vertexCount || !context->device)
    return abi11::DXGI_ERROR_INVALID_CALL;
  const std::vector<u8> &bytes = context->vertexBuffer->bytes;
  const size_t stride = context->stride ? context->stride : sizeof(BackendVertex);
  if (stride < sizeof(BackendVertex) || startVertex > bytes.size() / stride ||
      vertexCount > (bytes.size() - static_cast<size_t>(startVertex) * stride) / stride)
    return abi11::DXGI_ERROR_INVALID_CALL;
  std::vector<BackendVertex> vertices;
  vertices.reserve(vertexCount);
  const u8 *base = bytes.data() + static_cast<size_t>(startVertex) * stride;
  for (u32 i = 0; i < vertexCount; ++i) {
    BackendVertex vertex;
    std::memcpy(&vertex, base + static_cast<size_t>(i) * stride, sizeof(vertex));
    vertices.push_back(vertex);
  }
  bool hasBoundRenderTarget = false;
  for (const auto &renderTarget : context->renderTargets)
    hasBoundRenderTarget = hasBoundRenderTarget || static_cast<bool>(renderTarget);
  // D3D11 permits Draw with no color targets bound. The command is a successful
  // no-op in this shim because there is no shader output destination.
  if (!hasBoundRenderTarget)
    return S_OK;
  if (context->renderTargets.empty() || !context->renderTargets[0] ||
      !context->renderTargets[0]->resource)
    return abi11::DXGI_ERROR_UNSUPPORTED;
  for (size_t i = 1; i < context->renderTargets.size(); ++i)
    if (context->renderTargets[i])
      return abi11::DXGI_ERROR_UNSUPPORTED; // Shader MRT outputs are not implemented.
  ResourceObject *target = context->renderTargets[0]->resource.get();
  const u64 targetHandle = target->renderTargetHandle;
  applyBackendState(context);
  // The shim has already applied the bound stream stride and Draw start
  // vertex while decoding this array. Passing the backend buffer handle here
  // would make SoftwareBackend decode the raw buffer again as tightly packed
  // vertices from offset zero, discarding the decoded stream.
  const HRESULT status = asHresult(context->device->backend->drawRenderTarget(
      targetHandle, toPrimitive(context->topology), vertices.data(), vertices.size(),
      0, indices, indexCount));
  if (status == S_OK)
    syncRenderTargetMirror(target);
  return status;
}

HRESULT OV_STDCALL contextDraw(void *face, u32 vertexCount, u32 startVertex) {
  return drawVertices(asContext(face), vertexCount, startVertex, nullptr, 0);
}

HRESULT OV_STDCALL contextDrawIndexed(void *face, u32 indexCount, u32 startIndex, i32 baseVertex) {
  ContextObject *context = asContext(face);
  if (!context->indexBuffer || !indexCount || !context->device)
    return abi11::DXGI_ERROR_INVALID_CALL;
  const std::vector<u8> &bytes = context->indexBuffer->bytes;
  const size_t width = context->indexFormat == DXGI_FORMAT_R16_UINT ? 2 : 4;
  // Widen before multiplying: on Win32 a u32 startIndex * width wraps size_t.
  const u64 offset64 = static_cast<u64>(context->indexOffset) +
                       static_cast<u64>(startIndex) * width;
  if (offset64 > bytes.size() ||
      indexCount > (bytes.size() - static_cast<size_t>(offset64)) / width ||
      !context->vertexBuffer || context->stride == 0)
    return abi11::DXGI_ERROR_INVALID_CALL;
  const size_t offset = static_cast<size_t>(offset64);
  std::vector<u32> indices;
  indices.reserve(indexCount);
  const u8 *base = bytes.data() + offset;
  for (u32 i = 0; i < indexCount; ++i) {
    u32 index = width == 2 ? (base[i * 2] | (static_cast<u32>(base[i * 2 + 1]) << 8))
                           : *reinterpret_cast<const u32 *>(base + static_cast<size_t>(i) * 4);
    index = static_cast<u32>(static_cast<long long>(index) + baseVertex);
    indices.push_back(index);
  }
  return drawVertices(context, context->vertexBuffer->bufferDesc.byteWidth / context->stride,
                      0, indices.data(), indices.size());
}

void OV_STDCALL contextIAGetPrimitiveTopology(void *face, u32 *topology) {
  if (topology)
    *topology = asContext(face)->topology;
}

void OV_STDCALL contextRSGetViewports(void *face, u32 *count, abi11::Viewport *viewports) {
  ContextObject *context = asContext(face);
  if (!count)
    return;
  const u32 requested = *count;
  if (requested && viewports && context->viewportCount)
    viewports[0] = context->viewport;
  *count = context->viewportCount;
}

void OV_STDCALL contextRSGetScissorRects(void *face, u32 *count, Rect *rects) {
  ContextObject *context = asContext(face);
  if (!count)
    return;
  const u32 requested = *count;
  if (requested && rects && context->scissorCount)
    rects[0] = context->scissor;
  *count = context->scissorCount;
}

void OV_STDCALL contextClearState(void *face) {
  ContextObject *context = asContext(face);
  context->vertexBuffer.reset();
  context->indexBuffer.reset();
  context->renderTargets.clear();
  context->depthView.reset();
  context->shaderResource.reset();
  context->blend.reset();
  context->depthState.reset();
  context->rasterState.reset();
  context->sampler.reset();
  context->inputLayout.reset();
  context->vertexShader.reset();
  context->pixelShader.reset();
  context->stride = 0;
  context->indexOffset = 0;
  context->topology = abi11::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  context->viewportCount = 0;
  context->scissorCount = 0;
  context->scissor = {0, 0, 0, 0};
  context->viewport = {0, 0, 0, 0, 0, 1};
  if (context->device)
    context->backendState = context->device->initialState;
  applyBackendState(context);
}

u32 OV_STDCALL contextGetType(void *) { return D3D11_DEVICE_CONTEXT_IMMEDIATE; }

u32 OV_STDCALL contextGetContextFlags(void *face) { return asDevice(asContext(face)->device)->flags & D3D11_CREATE_DEVICE_SINGLETHREADED_LOCAL; }

HRESULT OV_STDCALL contextFlush(void *face) {
  applyBackendState(asContext(face));
  return S_OK;
}

HRESULT OV_STDCALL resourceQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  ResourceObject *resource = asResource(face);
  const bool known = iid == abi11::IID_ID3D11DeviceChild || iid == abi11::IID_ID3D11Resource ||
                     (resource->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER &&
                      iid == abi11::IID_ID3D11Buffer) ||
                     (resource->dimension == abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D &&
                      iid == abi11::IID_ID3D11Texture2D);
  if (iid == IID_IUnknown || known) {
    *result = face;
    resourceAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL resourceAddRef(void *face) { return ++asResource(face)->refs; }

ULONG OV_STDCALL resourceRelease(void *face) {
  ResourceObject *resource = asResource(face);
  const ULONG refs = --resource->refs;
  if (refs == 0) {
    DeviceObject *device = resource->device;
    if (device && device->backend) {
      if (resource->backendHandle)
        device->backend->destroyResource(resource->backendHandle);
      if (resource->renderTargetHandle)
        device->backend->destroyRenderTarget(resource->renderTargetHandle);
    }
    resource->backendHandle = 0;
    resource->renderTargetHandle = 0;
    resource->device = nullptr;
    resource->keeper.reset();
    if (device)
      deviceRelease(&device->face);
  }
  return refs;
}

ViewObject::~ViewObject() {
  if (resource)
    resourceRelease(&resource->face);
}

HRESULT OV_STDCALL resourceGetType(void *face, u32 *dimension) {
  if (!dimension)
    return E_INVALIDARG;
  *dimension = asResource(face)->dimension;
  return S_OK;
}

void OV_STDCALL resourceGetDevice(void *face, void **result) {
  if (!result)
    return;
  ResourceObject *resource = asResource(face);
  *result = resource->device ? &resource->device->face : nullptr;
  if (*result)
    deviceAddRef(*result);
}

HRESULT OV_STDCALL bufferGetDesc(void *face, abi11::BufferDesc *desc) {
  if (!desc)
    return E_INVALIDARG;
  *desc = asResource(face)->bufferDesc;
  return S_OK;
}

HRESULT OV_STDCALL textureGetDesc(void *face, abi11::Texture2DDesc *desc) {
  if (!desc)
    return E_INVALIDARG;
  *desc = asResource(face)->textureDesc;
  return S_OK;
}

HRESULT OV_STDCALL viewQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  ViewObject *view = asView(face);
  const Guid &specific = view->kind == ViewRenderTarget   ? abi11::IID_ID3D11RenderTargetView
                         : view->kind == ViewShaderResource ? abi11::IID_ID3D11ShaderResourceView
                                                            : abi11::IID_ID3D11DepthStencilView;
  if (iid == IID_IUnknown || iid == abi11::IID_ID3D11DeviceChild || iid == abi11::IID_ID3D11View ||
      iid == specific) {
    *result = face;
    viewAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL viewAddRef(void *face) { return ++asView(face)->refs; }

ULONG OV_STDCALL viewRelease(void *face) {
  ViewObject *view = asView(face);
  const ULONG refs = --view->refs;
  if (refs == 0)
    view->keeper.reset();
  return refs;
}

void OV_STDCALL viewGetResource(void *face, void **result) {
  if (!result)
    return;
  ViewObject *view = asView(face);
  *result = view->resource ? &view->resource->face : nullptr;
  if (*result)
    resourceAddRef(*result);
}

HRESULT OV_STDCALL stateQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  StateObject *state = asState(face);
  if (iid == IID_IUnknown || iid == abi11::IID_ID3D11DeviceChild || iid == objectIid(state->kind)) {
    *result = face;
    stateAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL stateAddRef(void *face) { return ++asState(face)->refs; }

ULONG OV_STDCALL stateRelease(void *face) {
  StateObject *state = asState(face);
  const ULONG refs = --state->refs;
  if (refs == 0)
    state->keeper.reset();
  return refs;
}

void OV_STDCALL stateGetDevice(void *face, void **result) {
  (void)face;
  if (result)
    *result = nullptr;
}

HRESULT OV_STDCALL swapQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (iid == IID_IUnknown || iid == abi11::IID_IDXGIObject ||
      iid == abi11::IID_IDXGIDeviceSubObject || iid == abi11::IID_IDXGISwapChain) {
    *result = face;
    swapAddRef(face);
    return S_OK;
  }
  return E_NOINTERFACE;
}

ULONG OV_STDCALL swapAddRef(void *face) { return ++asSwapChain(face)->refs; }

ULONG OV_STDCALL swapRelease(void *face) {
  SwapChainObject *swap = asSwapChain(face);
  const ULONG refs = --swap->refs;
  if (refs == 0) {
    DeviceObject *device = swap->device;
    swap->device = nullptr;
    if (swap->back)
      resourceRelease(&swap->back->face); // break the self-owned keeper cycle
    swap->back.reset();
    swap->front.reset();
    delete swap;
    if (device)
      deviceRelease(&device->face);
  }
  return refs;
}

HRESULT OV_STDCALL swapGetDevice(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  SwapChainObject *swap = asSwapChain(face);
  if (!swap->device || (!(iid == IID_IUnknown) && !(iid == abi11::IID_ID3D11Device)))
    return E_NOINTERFACE;
  *result = &swap->device->face;
  deviceAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL swapPresent(void *face, u32 syncInterval, u32 flags) {
  if (syncInterval > 4)
    return abi11::DXGI_ERROR_INVALID_CALL;
  if (flags == abi11::DXGI_PRESENT_TEST)
    return S_OK;
  if (flags != 0 || syncInterval != 0)
    return abi11::DXGI_ERROR_UNSUPPORTED;

  SwapChainObject *swap = asSwapChain(face);
  if (!swap->device || !swap->device->backend)
    return E_FAIL;
  if (!swap->back)
    return abi11::DXGI_ERROR_INVALID_CALL;
  const HRESULT status = asHresult(swap->device->backend->presentRenderTarget(
      swap->back->renderTargetHandle));
  if (status == S_OK && swap->back) {
    syncRenderTargetMirror(swap->back.get());
    if (swap->device->localBackend) {
      Surface *front = swap->device->backend->frontSurface();
      if (front && front->valid() && swap->front && swap->front->valid()) {
        BlitFlags flags;
        swap->front->blit(*front, {0, 0, front->width(), front->height()},
                          {0, 0, swap->front->width(), swap->front->height()}, flags);
      }
    }
  }
  return status;
}

HRESULT OV_STDCALL swapGetBuffer(void *face, u32 index, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  SwapChainObject *swap = asSwapChain(face);
  if (index != 0 || !swap->back)
    return abi11::DXGI_ERROR_INVALID_CALL;
  if (!(iid == IID_IUnknown) && !(iid == abi11::IID_ID3D11Texture2D) &&
      !(iid == abi11::IID_ID3D11Resource) && !(iid == abi11::IID_ID3D11DeviceChild))
    return E_NOINTERFACE;
  *result = &swap->back->face;
  resourceAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL swapGetDesc(void *face, abi11::SwapChainDesc *desc) {
  if (!desc)
    return E_INVALIDARG;
  *desc = asSwapChain(face)->desc;
  return S_OK;
}

HRESULT OV_STDCALL swapResizeBuffers(void *face, u32 bufferCount, u32 width, u32 height,
                                     u32 newFormat, u32 flags) {
  SwapChainObject *swap = asSwapChain(face);
  if (!swap || !swap->device || !swap->device->backend)
    return E_FAIL;
  if ((bufferCount != 0 && bufferCount != 1) || flags != 0 ||
      (newFormat != 0 && newFormat != swap->desc.bufferDesc.format))
    return abi11::DXGI_ERROR_UNSUPPORTED;
  const u32 newWidth = width ? width : swap->desc.bufferDesc.width;
  const u32 newHeight = height ? height : swap->desc.bufferDesc.height;
  if (!newWidth || !newHeight || newWidth > MaxTextureDimension ||
      newHeight > MaxTextureDimension)
    return E_INVALIDARG;
  if (!swap->back || swap->back->mapped || swap->back->refs != 1 ||
      swap->back.use_count() != 2)
    return abi11::DXGI_ERROR_INVALID_CALL;

  std::unique_ptr<Surface> nextFront(new (std::nothrow) Surface());
  if (!nextFront ||
      !nextFront->create(static_cast<int>(newWidth), static_cast<int>(newHeight),
                         PixelFormat::ARGB8888))
    return E_OUTOFMEMORY;
  std::unique_ptr<Surface> nextOwned;
  if (swap->back->owned) {
    nextOwned.reset(new (std::nothrow) Surface());
    if (!nextOwned ||
        !nextOwned->create(static_cast<int>(newWidth), static_cast<int>(newHeight),
                           PixelFormat::ARGB8888))
      return E_OUTOFMEMORY;
  }
  const BackendRenderTargetDesc targetDesc{static_cast<int>(newWidth),
                                            static_cast<int>(newHeight),
                                            PixelFormat::ARGB8888};
  Status status = swap->back->renderTargetHandle
                      ? swap->device->backend->resizeRenderTarget(
                            swap->back->renderTargetHandle, targetDesc)
                      : swap->device->backend->resize(static_cast<int>(newWidth),
                                                      static_cast<int>(newHeight));
  if (status != Status::Ok)
    return asHresult(status);
  if (nextOwned) {
    *swap->back->owned = std::move(*nextOwned);
    swap->back->surface = swap->back->owned.get();
  } else if (swap->back->renderTargetHandle) {
    swap->back->surface =
        swap->device->backend->renderTargetSurface(swap->back->renderTargetHandle);
  }
  swap->back->textureDesc.width = newWidth;
  swap->back->textureDesc.height = newHeight;
  swap->front = std::move(nextFront);
  swap->desc.bufferDesc.width = newWidth;
  swap->desc.bufferDesc.height = newHeight;
  swap->device->width = static_cast<int>(newWidth);
  swap->device->height = static_cast<int>(newHeight);
  if (swap->device->context) {
    swap->device->context->viewportCount = 0;
    applyBackendState(swap->device->context);
  }
  return S_OK;
}

u32 selectLevel(const u32 *levels, u32 count) {
  if (!levels || count == 0)
    return abi11::D3D_FEATURE_LEVEL_11_0;
  u32 best = 0;
  for (u32 i = 0; i < count; ++i)
    if (levels[i] <= abi11::D3D_FEATURE_LEVEL_11_0)
      best = std::max(best, levels[i]);
  return best;
}

BackendSelection wrapForMirror(std::unique_ptr<Backend> backend, bool localPath) {
  // Software is already a CPU renderer with readable target surfaces. Do not
  // wrap it in a second renderer or report it as a non-local presentation path.
  if (backend && backend->kind() == BackendKind::Software)
    localPath = true;
  return {std::move(backend), localPath};
}

BackendSelection selectBackend(u32 driverType) {
  if (g_testSelector) {
    bool localPath = false;
    std::unique_ptr<Backend> backend = g_testSelector(driverType, &localPath);
    if (!backend) {
      g_lastSelectedKind = BackendKind::Software;
      g_lastReason = "test selector returned null; using local software backend";
      return {ov::createBackend(BackendKind::Software), true};
    }
    g_lastSelectedKind = backend->kind();
    g_lastReason = nullptr;
    return wrapForMirror(std::move(backend), localPath);
  }
  if (driverType == abi11::D3D_DRIVER_TYPE_SOFTWARE) {
    g_lastSelectedKind = BackendKind::Software;
    g_lastReason = "D3D_DRIVER_TYPE_SOFTWARE; using shared software renderer";
    return {ov::createBackend(BackendKind::Software), true};
  }
  BackendKind selected = BackendKind::Software;
  const char *reason = nullptr;
  std::unique_ptr<Backend> backend = ov::createBestBackend(&selected, &reason);
  g_lastSelectedKind = selected;
  g_lastReason = reason;
  if (!backend)
    return {ov::createBackend(BackendKind::Software), true};
  return wrapForMirror(std::move(backend), false);
}

Status initOneBackend(DeviceObject *device, int width, int height,
                      const BackendWindowDesc &window = {}) {
  const BackendDesc desc{width, height, PixelFormat::ARGB8888};
  const BackendPresentationConfig presentation{};
  Status status = device->backend->initialize(desc, window, presentation);
  if (status != Status::Ok)
    return status;
  status = device->backend->saveState(&device->initialState);
  if (status != Status::Ok)
    return status;
  return Status::Ok;
}

Status initializeDevice(DeviceObject *device, int width, int height,
                        const BackendWindowDesc &window = {}) {
  const Status status = initOneBackend(device, width, height, window);
  if (status == Status::Ok || device->localBackend)
    return status;
  // A selected backend that cannot initialize is the only production fallback;
  // the software path receives the same native destination descriptor.
  device->backend = ov::createBackend(BackendKind::Software);
  device->localBackend = true;
  g_lastSelectedKind = BackendKind::Software;
  g_lastReason = "Backend::initialize failed; using local software backend";
  return device->backend ? initOneBackend(device, width, height, window) : Status::NoDevice;
}

// Slot counts and arities transcribed from Wine's d3d11.idl/dxgi.idl and checked
// against the MinGW-w64 d3d11.h/dxgi.h vtable declarations.
const int deviceArity[43] = {
    2, 0, 0, 3, 3, 3, 3, 3, 3, 3,
    3, 5, 4, 4, 9, 4, 4, 4, 4, 1,
    2, 2, 2, 2, 2, 2, 2, 2, 3, 2,
    3, 1, 9, 3, 3, 3, 2, 0, 0, 0,
    1, 1, 0,
};
const int contextArity[115] = {
    2, 0, 0, 1, 3, 3, 2, 3, 3, 3,
    3, 3, 3, 2, 5, 2, 3, 1, 5, 3,
    5, 4, 3, 3, 1, 3, 3, 1, 1, 4,
    2, 3, 3, 3, 7, 3, 2, 3, 0, 2,
    2, 3, 2, 1, 2, 2, 8, 2, 6, 3,
    2, 2, 2, 4, 1, 2, 1, 5, 2, 3,
    3, 3, 3, 3, 3, 3, 3, 3, 4, 3,
    3, 3, 3, 3, 3, 3, 3, 3, 1, 5,
    3, 3, 3, 1, 3, 3, 2, 3, 3, 3,
    6, 3, 2, 2, 1, 2, 2, 3, 3, 3,
    3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
    0, 0, 0, 0, 2,
};
const int swapArity[18] = {
    2, 0, 0, 3, 2, 3, 2, 2, 2, 3,
    2, 2, 1, 5, 1, 1, 1, 1,
};
const int resourceArity[11] = {
    2, 0, 0, 1, 3, 3, 2, 1, 1, 0,
    1,
};
const int viewArity[9] = {
    2, 0, 0, 1, 3, 3, 2, 1, 1,
};
const int stateArity[8] = {
    2, 0, 0, 1, 3, 3, 2, 1,
};

void initResourceVtbl(Vtbl &table) {
  fillStubs(table, resourceArity, 11);
  set<0>(table, resourceQuery);
  set<1>(table, resourceAddRef);
  set<2>(table, resourceRelease);
  set<3>(table, resourceGetDevice);
  set<4>(table, objectGetPrivateData<ResourceObject>);
  set<5>(table, objectSetPrivateData<ResourceObject>);
  set<6>(table, objectSetPrivateDataInterface<ResourceObject>);
  set<7>(table, resourceGetType);
}

void initViewVtbl(Vtbl &table) {
  fillStubs(table, viewArity, 9);
  set<0>(table, viewQuery);
  set<1>(table, viewAddRef);
  set<2>(table, viewRelease);
  set<4>(table, objectGetPrivateData<ViewObject>);
  set<5>(table, objectSetPrivateData<ViewObject>);
  set<6>(table, objectSetPrivateDataInterface<ViewObject>);
  set<7>(table, viewGetResource);
}

void initStateVtbl(Vtbl &table) {
  fillStubs(table, stateArity, 8);
  set<0>(table, stateQuery);
  set<1>(table, stateAddRef);
  set<2>(table, stateRelease);
  set<3>(table, stateGetDevice);
  set<4>(table, objectGetPrivateData<StateObject>);
  set<5>(table, objectSetPrivateData<StateObject>);
  set<6>(table, objectSetPrivateDataInterface<StateObject>);
}

void initVtables() {
  fillStubs(DeviceObject::vtbl, deviceArity, 43);
  set<0>(DeviceObject::vtbl, deviceQuery);
  set<1>(DeviceObject::vtbl, deviceAddRef);
  set<2>(DeviceObject::vtbl, deviceRelease);
  set<3>(DeviceObject::vtbl, deviceCreateBuffer);
  set<5>(DeviceObject::vtbl, deviceCreateTexture2D);
  set<7>(DeviceObject::vtbl, deviceCreateShaderResourceView);
  set<9>(DeviceObject::vtbl, deviceCreateRenderTargetView);
  set<10>(DeviceObject::vtbl, deviceCreateDepthStencilView);
  set<11>(DeviceObject::vtbl, deviceCreateInputLayout);
  set<12>(DeviceObject::vtbl, deviceCreateVertexShader);
  set<15>(DeviceObject::vtbl, deviceCreatePixelShader);
  set<20>(DeviceObject::vtbl, deviceCreateBlendState);
  set<21>(DeviceObject::vtbl, deviceCreateDepthStencilState);
  set<22>(DeviceObject::vtbl, deviceCreateRasterizerState);
  set<23>(DeviceObject::vtbl, deviceCreateSamplerState);
  set<24>(DeviceObject::vtbl, deviceCreateQuery);
  set<30>(DeviceObject::vtbl, deviceCheckMultisampleQualityLevels);
  set<34>(DeviceObject::vtbl, objectGetPrivateData<DeviceObject>);
  set<35>(DeviceObject::vtbl, objectSetPrivateData<DeviceObject>);
  set<36>(DeviceObject::vtbl, objectSetPrivateDataInterface<DeviceObject>);
  set<37>(DeviceObject::vtbl, deviceGetFeatureLevel);
  set<38>(DeviceObject::vtbl, deviceGetCreationFlags);
  set<39>(DeviceObject::vtbl, deviceGetDeviceRemovedReason);
  set<40>(DeviceObject::vtbl, deviceGetImmediateContext);
  set<41>(DeviceObject::vtbl, deviceSetExceptionMode);
  set<42>(DeviceObject::vtbl, deviceGetExceptionMode);

  fillStubs(ContextObject::vtbl, contextArity, 115);
  set<0>(ContextObject::vtbl, contextQuery);
  set<1>(ContextObject::vtbl, contextAddRef);
  set<2>(ContextObject::vtbl, contextRelease);
  set<3>(ContextObject::vtbl, contextGetDevice);
  set<4>(ContextObject::vtbl, objectGetPrivateData<ContextObject>);
  set<5>(ContextObject::vtbl, objectSetPrivateData<ContextObject>);
  set<6>(ContextObject::vtbl, objectSetPrivateDataInterface<ContextObject>);
  set<8>(ContextObject::vtbl, contextPSSetShaderResources);
  set<9>(ContextObject::vtbl, contextPSSetShader);
  set<10>(ContextObject::vtbl, contextPSSetSamplers);
  set<11>(ContextObject::vtbl, contextVSSetShader);
  set<12>(ContextObject::vtbl, contextDrawIndexed);
  set<13>(ContextObject::vtbl, contextDraw);
  set<14>(ContextObject::vtbl, contextMap);
  set<15>(ContextObject::vtbl, contextUnmap);
  set<17>(ContextObject::vtbl, contextIASetInputLayout);
  set<18>(ContextObject::vtbl, contextIASetVertexBuffers);
  set<19>(ContextObject::vtbl, contextIASetIndexBuffer);
  set<24>(ContextObject::vtbl, contextIASetPrimitiveTopology);
  set<33>(ContextObject::vtbl, contextOMSetRenderTargets);
  set<35>(ContextObject::vtbl, contextOMSetBlendState);
  set<36>(ContextObject::vtbl, contextOMSetDepthStencilState);
  set<43>(ContextObject::vtbl, contextRSSetState);
  set<44>(ContextObject::vtbl, contextRSSetViewports);
  set<45>(ContextObject::vtbl, contextRSSetScissorRects);
  set<48>(ContextObject::vtbl, contextUpdateSubresource);
  set<50>(ContextObject::vtbl, contextClearRenderTargetView);
  set<53>(ContextObject::vtbl, contextClearDepthStencilView);
  set<83>(ContextObject::vtbl, contextIAGetPrimitiveTopology);
  set<95>(ContextObject::vtbl, contextRSGetViewports);
  set<96>(ContextObject::vtbl, contextRSGetScissorRects);
  set<110>(ContextObject::vtbl, contextClearState);
  set<111>(ContextObject::vtbl, contextFlush);
  set<112>(ContextObject::vtbl, contextGetType);
  set<113>(ContextObject::vtbl, contextGetContextFlags);

  fillStubs(SwapChainObject::vtbl, swapArity, 18);
  set<0>(SwapChainObject::vtbl, swapQuery);
  set<1>(SwapChainObject::vtbl, swapAddRef);
  set<2>(SwapChainObject::vtbl, swapRelease);
  set<3>(SwapChainObject::vtbl, objectSetPrivateData<SwapChainObject>);
  set<4>(SwapChainObject::vtbl, objectSetPrivateDataInterface<SwapChainObject>);
  set<5>(SwapChainObject::vtbl, objectGetPrivateData<SwapChainObject>);
  set<7>(SwapChainObject::vtbl, swapGetDevice);
  set<8>(SwapChainObject::vtbl, swapPresent);
  set<9>(SwapChainObject::vtbl, swapGetBuffer);
  set<12>(SwapChainObject::vtbl, swapGetDesc);
  set<13>(SwapChainObject::vtbl, swapResizeBuffers);

  initResourceVtbl(ResourceObject::bufferVtbl);
  initResourceVtbl(ResourceObject::textureVtbl);
  set<10>(ResourceObject::bufferVtbl, bufferGetDesc);
  set<10>(ResourceObject::textureVtbl, textureGetDesc);
  initViewVtbl(ViewObject::renderTargetVtbl);
  initViewVtbl(ViewObject::shaderResourceVtbl);
  initViewVtbl(ViewObject::depthStencilVtbl);
  initStateVtbl(StateObject::blendVtbl);
  initStateVtbl(StateObject::depthStencilVtbl);
  initStateVtbl(StateObject::rasterizerVtbl);
  initStateVtbl(StateObject::samplerVtbl);
  initStateVtbl(StateObject::inputLayoutVtbl);
  initStateVtbl(StateObject::vertexShaderVtbl);
  initStateVtbl(StateObject::pixelShaderVtbl);
  initStateVtbl(StateObject::queryVtbl);
}

HRESULT validateSwapChainDesc(const abi11::SwapChainDesc *desc) {
  if (!desc || desc->bufferDesc.width == 0 || desc->bufferDesc.height == 0 ||
      desc->bufferDesc.width > MaxTextureDimension ||
      desc->bufferDesc.height > MaxTextureDimension)
    return E_INVALIDARG;
  if (desc->bufferDesc.format != abi11::DXGI_FORMAT_R8G8B8A8_UNORM ||
      desc->bufferCount != 1 || desc->sampleDesc.count != 1 ||
      desc->sampleDesc.quality != 0 ||
      desc->swapEffect != abi11::DXGI_SWAP_EFFECT_DISCARD || desc->flags != 0)
    return abi11::DXGI_ERROR_UNSUPPORTED;
  if ((desc->bufferUsage & abi11::DXGI_USAGE_RENDER_TARGET_OUTPUT) == 0)
    return E_INVALIDARG;
  return S_OK;
}

bool validCreation(u32 sdkVersion, u32 *featureLevel, void **device, void **context) {
  return sdkVersion == abi11::D3D11_SDK_VERSION && featureLevel && device && context;
}

void destroyFresh(DeviceObject *device, ContextObject *context) {
  if (context) {
    context->device = nullptr;
    delete context;
  }
  if (device) {
    device->context = nullptr;
    delete device;
  }
}

Vtbl DeviceObject::vtbl{};
Vtbl ContextObject::vtbl{};
Vtbl SwapChainObject::vtbl{};
Vtbl ResourceObject::bufferVtbl{};
Vtbl ResourceObject::textureVtbl{};
Vtbl ViewObject::renderTargetVtbl{};
Vtbl ViewObject::shaderResourceVtbl{};
Vtbl ViewObject::depthStencilVtbl{};
Vtbl StateObject::blendVtbl{};
Vtbl StateObject::depthStencilVtbl{};
Vtbl StateObject::rasterizerVtbl{};
Vtbl StateObject::samplerVtbl{};
Vtbl StateObject::inputLayoutVtbl{};
Vtbl StateObject::vertexShaderVtbl{};
Vtbl StateObject::pixelShaderVtbl{};
Vtbl StateObject::queryVtbl{};

} // namespace d3d11

extern "C" OV_EXPORT HRESULT OV_STDCALL D3D11CreateDevice(
    void *adapter, u32 driverType, void *software, u32 flags, const u32 *featureLevels,
    u32 levelCount, u32 sdkVersion, void **device, u32 *featureLevel, void **immediateContext) {
  if (device) *device = nullptr;
  if (featureLevel) *featureLevel = 0;
  if (immediateContext) *immediateContext = nullptr;
  if (!d3d11::validCreation(sdkVersion, featureLevel, device, immediateContext))
    return E_INVALIDARG;
  if (adapter || software ||
      (driverType != abi11::D3D_DRIVER_TYPE_UNKNOWN &&
       driverType != abi11::D3D_DRIVER_TYPE_HARDWARE &&
       driverType != abi11::D3D_DRIVER_TYPE_SOFTWARE) ||
      (flags & ~abi11::D3D11_CREATE_DEVICE_SINGLETHREADED) != 0)
    return abi11::DXGI_ERROR_UNSUPPORTED;
  const u32 level = d3d11::selectLevel(featureLevels, levelCount);
  if (level == 0)
    return E_INVALIDARG;
  d3d11::initVtables();
  *featureLevel = level;
  auto *object = new d3d11::DeviceObject(d3d11::selectBackend(driverType));
  object->flags = flags;
  object->level = level;
  const Status backendStatus = d3d11::initializeDevice(object, object->width, object->height);
  if (backendStatus != Status::Ok) {
    delete object;
    return d3d11::asHresult(backendStatus);
  }
  auto *context = new d3d11::ContextObject(object);
  object->context = context;
  object->refs = 2; // caller plus context
  context->face = {&d3d11::ContextObject::vtbl, context};
  object->face = {&d3d11::DeviceObject::vtbl, object};
  *device = &object->face;
  *immediateContext = &context->face;
  return S_OK;
}

extern "C" OV_EXPORT HRESULT OV_STDCALL D3D11CreateDeviceAndSwapChain(
    void *adapter, u32 driverType, void *software, u32 flags, const u32 *featureLevels,
    u32 levelCount, u32 sdkVersion, const abi11::SwapChainDesc *swapChainDesc,
    void **swapChain, void **device, u32 *featureLevel, void **immediateContext) {
  if (swapChain) *swapChain = nullptr;
  if (device) *device = nullptr;
  if (featureLevel) *featureLevel = 0;
  if (immediateContext) *immediateContext = nullptr;
  if (!swapChain)
    return E_INVALIDARG;
  const HRESULT validation = d3d11::validateSwapChainDesc(swapChainDesc);
  if (validation != S_OK)
    return validation;
  const HRESULT result = D3D11CreateDevice(adapter, driverType, software, flags, featureLevels,
                                           levelCount, sdkVersion, device, featureLevel,
                                           immediateContext);
  if (result != S_OK)
    return result;
  auto *owner = static_cast<d3d11::DeviceObject *>(
      static_cast<d3d11::Face *>(*device)->object);
  const int width = static_cast<int>(swapChainDesc->bufferDesc.width);
  const int height = static_cast<int>(swapChainDesc->bufferDesc.height);
  owner->width = width;
  owner->height = height;
  BackendWindowDesc window{};
  window.nativeWindowHandle = reinterpret_cast<uintptr_t>(swapChainDesc->outputWindow);
  const Status backendStatus = d3d11::initializeDevice(owner, width, height, window);
  if (backendStatus != Status::Ok) {
    d3d11::destroyFresh(owner,
                        static_cast<d3d11::ContextObject *>(
                            static_cast<d3d11::Face *>(*immediateContext)->object));
    *device = nullptr;
    *immediateContext = nullptr;
    return d3d11::asHresult(backendStatus);
  }
  d3d11::ContextObject *context = static_cast<d3d11::ContextObject *>(
      static_cast<d3d11::Face *>(*immediateContext)->object);
  context->backendState = owner->initialState;
  u64 handle = 0;
  if (owner->backend->createTexture(width, height, PixelFormat::ARGB8888, nullptr, &handle) !=
      Status::Ok) {
    d3d11::destroyFresh(owner, context);
    *device = nullptr;
    *immediateContext = nullptr;
    return E_OUTOFMEMORY;
  }
  auto front = std::unique_ptr<Surface>(new Surface(width, height, PixelFormat::ARGB8888));
  front->clear(makeColor(0xff000000));
  auto *back = d3d11::makeResource<d3d11::ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D);
  back->device = owner;
  d3d11::deviceAddRef(&owner->face);
  back->isBackBuffer = true;
  const BackendRenderTargetDesc targetDesc{width, height, PixelFormat::ARGB8888};
  const Status targetStatus = owner->backend->createRenderTarget(targetDesc,
                                                                   &back->renderTargetHandle);
  if (targetStatus != Status::Ok && targetStatus != Status::Unsupported) {
    owner->backend->destroyResource(handle);
    d3d11::resourceRelease(&back->face);
    d3d11::destroyFresh(owner, context);
    *device = nullptr;
    *immediateContext = nullptr;
    return d3d11::asHresult(targetStatus);
  }
  back->textureDesc.width = static_cast<u32>(width);
  back->textureDesc.height = static_cast<u32>(height);
  back->textureDesc.mipLevels = 1;
  back->textureDesc.arraySize = 1;
  back->textureDesc.format = abi11::DXGI_FORMAT_R8G8B8A8_UNORM;
  back->textureDesc.sampleDesc.count = 1;
  back->textureDesc.usage = abi11::D3D11_USAGE_DEFAULT;
  back->textureDesc.bindFlags = abi11::D3D11_BIND_RENDER_TARGET;
  back->backendHandle = handle;
  back->surface = back->renderTargetHandle
                      ? owner->backend->renderTargetSurface(back->renderTargetHandle)
                      : owner->backend->frontSurface();
  auto *swap = new d3d11::SwapChainObject(owner, *swapChainDesc, std::move(front), back->keeper);
  swap->face = {&d3d11::SwapChainObject::vtbl, swap};
  owner->refs++; // swapchain holds a device reference
  *swapChain = &swap->face;
  return S_OK;
}

} // namespace ov
