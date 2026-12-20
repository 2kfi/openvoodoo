#include "ov/compat/com_stubs.h"
#include "ov/backend.h"
#include "ov/compat/d3d11_abi.h"
#include "ov/types.h"
#include "test_loader.h"
#include "test_crt.h"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

namespace ov {
namespace d3d11 {
using BackendSelector = std::unique_ptr<Backend> (*)(u32 driverType, bool *localPath);
void setBackendSelectorForTests(BackendSelector selector);
BackendKind lastSelectedKindForTests();
const char *lastBackendReasonForTests();
} // namespace d3d11
} // namespace ov

namespace {

using ov::u8;
using ov::u16;
using ov::u32;
using ov::u64;
namespace A = ov::abi11;

// SDK-literal private-data tags: MinGW-w64 d3dcommon.h WKPDID_D3DDebugObjectName,
// d3d11.h D3D11_DECODER_PROFILE_MPEG2_VLD and D3D11_DECODER_PROFILE_MPEG1_VLD.
constexpr ov::Guid kDebugNameTag = {0x429b8c22, 0x9188, 0x4b0c, {0x87, 0x42, 0xac, 0xb0, 0xbf, 0x85, 0xc2, 0x00}};
constexpr ov::Guid kDecoderTag = {0xee27417f, 0x5e28, 0x4e65, {0xbe, 0xea, 0x1d, 0x26, 0xb5, 0x08, 0xad, 0xc9}};
constexpr ov::Guid kAbsentTag = {0x6f3ec719, 0x3735, 0x42cc, {0x80, 0x63, 0x65, 0xcc, 0x3c, 0xb3, 0x66, 0x16}};
static_assert(kDebugNameTag.data1 == 0x429b8c22 && kDecoderTag.data1 == 0xee27417f &&
              kAbsentTag.data1 == 0x6f3ec719, "SDK private-data GUID literals");

enum class TestMode { ForceFallback, SoftwareBackend, VulkanBackend, RealFallback, InitFailure };

TestMode g_mode = TestMode::VulkanBackend;

struct FakeBackend final : ov::Backend {
  explicit FakeBackend(ov::BackendKind backendKind, bool failInitialize = false)
      : kind_(backendKind), failInitialize_(failInitialize) {}

  ov::BackendKind kind() const override { return kind_; }
  ov::Status initialize(const ov::BackendDesc &desc) override {
    if (failInitialize_)
      return ov::Status::RuntimeError;
    desc_ = desc;
    if (!surface_.create(desc.width, desc.height, desc.format))
      return ov::Status::OutOfMemory;
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    savedState_ = state_;
    return ov::Status::Ok;
  }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  ov::Status createTexture(int width, int height, ov::PixelFormat, const void *, u64 *handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = nextHandle_++;
    dimensions_[*handle] = {width, height};
    ++createTextureCalls;
    return ov::Status::Ok;
  }
  ov::Status updateTexture(u64 handle, int, int, const void *) override {
    return textures_.count(handle) || dimensions_.count(handle) ? ov::Status::Ok
                                                               : ov::Status::InvalidArgument;
  }
  ov::Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = nextHandle_++;
    buffers_[*handle].resize(bytes);
    if (data && bytes)
      std::memcpy(buffers_[*handle].data(), data, bytes);
    ++createBufferCalls;
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    auto it = buffers_.find(handle);
    if (it == buffers_.end() || bytes != it->second.size())
      return ov::Status::InvalidArgument;
    if (data && bytes)
      std::memcpy(it->second.data(), data, bytes);
    ++updateBufferCalls;
    return ov::Status::Ok;
  }
  ov::Status destroyResource(u64 handle) override {
    buffers_.erase(handle);
    textures_.erase(handle);
    dimensions_.erase(handle);
    return ov::Status::Ok;
  }
  ov::Status createRenderTarget(const ov::BackendRenderTargetDesc &desc, u64 *handle) override {
    if (!handle || desc.width <= 0 || desc.height <= 0)
      return ov::Status::InvalidArgument;
    const u64 id = nextHandle_++;
    targetDimensions_[id] = {desc.width, desc.height};
    if (kind_ == ov::BackendKind::Software) {
      ov::Surface target;
      if (!target.create(desc.width, desc.height, desc.format))
        return ov::Status::OutOfMemory;
      target.clear(ov::makeColor(0xff000000));
      targetSurfaces_.emplace(id, std::move(target));
    }
    *handle = id;
    ++createRenderTargetCalls;
    return ov::Status::Ok;
  }
  ov::Status destroyRenderTarget(u64 target) override {
    targetSurfaces_.erase(target);
    targetDimensions_.erase(target);
    return ov::Status::Ok;
  }
  ov::Status clearRenderTarget(u64 target, const ov::Color &color, float depth) override {
    if (!targetDimensions_.count(target))
      return ov::Status::InvalidArgument;
    lastTarget = target;
    lastColor = color;
    lastDepth = depth;
    ++clearCalls;
    auto it = targetSurfaces_.find(target);
    if (it != targetSurfaces_.end())
      it->second.clear(color);
    return ov::Status::Ok;
  }
  ov::Status drawRenderTarget(u64 target, ov::BackendPrimitive primitive,
                              const ov::BackendVertex *vertices, size_t count, u64 vertexBuffer,
                              const u32 *indices, size_t indexCount) override {
    if (!targetDimensions_.count(target))
      return ov::Status::InvalidArgument;
    lastTarget = target;
    return draw(primitive, vertices, count, vertexBuffer, indices, indexCount);
  }
  ov::Surface *renderTargetSurface(u64 target) override {
    ++renderTargetSurfaceCalls;
    auto it = targetSurfaces_.find(target);
    return it == targetSurfaces_.end() ? nullptr : &it->second;
  }
  ov::Status resizeRenderTarget(u64 target, const ov::BackendRenderTargetDesc &desc) override {
    auto it = targetDimensions_.find(target);
    if (it == targetDimensions_.end() || desc.width <= 0 || desc.height <= 0)
      return ov::Status::InvalidArgument;
    auto surface = targetSurfaces_.find(target);
    if (surface != targetSurfaces_.end() &&
        !surface->second.create(desc.width, desc.height, desc.format))
      return ov::Status::OutOfMemory;
    it->second = {desc.width, desc.height};
    return ov::Status::Ok;
  }
  ov::Status presentRenderTarget(u64 target) override {
    lastPresentedTarget = target;
    if (!targetDimensions_.count(target))
      return ov::Status::InvalidArgument;
    auto it = targetSurfaces_.find(target);
    if (it != targetSurfaces_.end()) {
      std::swap(surface_, it->second);
      ++presentTargetCalls;
      return ov::Status::Ok;
    }
    return present();
  }
  ov::Status saveState(ov::BackendState *state) const override {
    if (!state)
      return ov::Status::InvalidArgument;
    *state = savedState_;
    ++saveCalls;
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &state) override {
    state_ = state;
    lastState = state;
    ++restoreCalls;
    return ov::Status::Ok;
  }
  ov::Status clear(const ov::Color &color, float depth) override {
    lastColor = color;
    lastDepth = depth;
    ++clearCalls;
    return ov::Status::Ok;
  }
  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *vertices, size_t count,
                  u64 vertexBuffer, const u32 *indices, size_t indexCount) override {
    lastPrimitive = primitive;
    lastVertexBuffer = vertexBuffer;
    lastVertices.assign(vertices, vertices + count);
    lastIndices.clear();
    if (indices)
      lastIndices.assign(indices, indices + indexCount);
    ++drawCalls;
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++presentCalls;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override {
    ++frontSurfaceCalls;
    return kind_ == ov::BackendKind::Software ? &surface_ : nullptr;
  }

  ov::BackendKind kind_;
  bool failInitialize_ = false;
  ov::BackendDesc desc_{};
  ov::BackendState state_{};
  ov::BackendState savedState_{};
  ov::BackendState lastState{};
  ov::Color lastColor{};
  float lastDepth = 0;
  ov::BackendPrimitive lastPrimitive = ov::BackendPrimitive::PointList;
  u64 lastVertexBuffer = 0;
  std::vector<ov::BackendVertex> lastVertices;
  std::vector<u32> lastIndices;
  mutable int saveCalls = 0;
  int restoreCalls = 0;
  int clearCalls = 0;
  int drawCalls = 0;
  int presentCalls = 0;
  int frontSurfaceCalls = 0;
  int createRenderTargetCalls = 0;
  int renderTargetSurfaceCalls = 0;
  int presentTargetCalls = 0;
  u64 lastTarget = 0;
  u64 lastPresentedTarget = 0;
  int createBufferCalls = 0;
  int createTextureCalls = 0;
  int updateBufferCalls = 0;
  u64 nextHandle_ = 100;
  ov::Surface surface_;
  std::unordered_map<u64, std::vector<u8>> buffers_;
  std::unordered_map<u64, ov::Surface> textures_;
  std::unordered_map<u64, std::pair<int, int>> dimensions_;
  std::unordered_map<u64, std::pair<int, int>> targetDimensions_;
  std::unordered_map<u64, ov::Surface> targetSurfaces_;
};

FakeBackend *g_fake = nullptr;
ov::Backend *g_realBackend = nullptr;
ov::BackendKind g_realSelected = ov::BackendKind::Vulkan;
const char *g_realReason = nullptr;

std::unique_ptr<ov::Backend> testBackendSelector(u32, bool *localPath) {
  g_fake = nullptr;
  g_realBackend = nullptr;
  g_realSelected = ov::BackendKind::Vulkan;
  g_realReason = nullptr;
  if (g_mode == TestMode::ForceFallback)
    return nullptr; // shim's explicit fallback path
  if (g_mode == TestMode::InitFailure) {
    auto backend = std::make_unique<FakeBackend>(ov::BackendKind::Vulkan, true);
    g_fake = backend.get();
    *localPath = false;
    return backend;
  }
  if (g_mode == TestMode::RealFallback) {
    auto backend = ov::createBestBackend(&g_realSelected, &g_realReason);
    g_realBackend = backend.get();
    *localPath = false; // the real backend owns presentation
    return backend;
  }
  const bool vulkanKind = g_mode == TestMode::VulkanBackend;
  const ov::BackendKind kind =
      vulkanKind ? ov::BackendKind::Vulkan : ov::BackendKind::Software;
  auto backend = std::make_unique<FakeBackend>(kind);
  g_fake = backend.get();
  *localPath = !vulkanKind;
  return backend;
}

void injectBackend(TestMode mode) {
  g_mode = mode;
  ov::d3d11::setBackendSelectorForTests(&testBackendSelector);
}

void useProductionBackend() { ov::d3d11::setBackendSelectorForTests(nullptr); }

ov::ULONG OV_STDCALL fakeAddRef(void *object);
ov::ULONG OV_STDCALL fakeRelease(void *object);

// Minimal IUnknown-shaped interface: SetPrivateDataInterface calls slots 1/2.
struct FakeUnknown {
  using Fn = ov::compat::Fn;
  Fn *vtbl;
  ov::ULONG refs = 1;
  Fn table[3];

  FakeUnknown() : vtbl(table) {
    table[0] = nullptr;
    table[1] = reinterpret_cast<Fn>(&fakeAddRef);
    table[2] = reinterpret_cast<Fn>(&fakeRelease);
  }
};

ov::ULONG OV_STDCALL fakeAddRef(void *object) {
  return ++static_cast<FakeUnknown *>(object)->refs;
}

ov::ULONG OV_STDCALL fakeRelease(void *object) {
  return --static_cast<FakeUnknown *>(object)->refs;
}

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t index) {
  auto **table = *reinterpret_cast<void ***>(face);
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>(table[index]);
}

void assertVtable(void *face, size_t slots) {
  auto **table = *reinterpret_cast<void ***>(face);
  for (size_t i = 0; i < slots; ++i)
    assert(table[i] != nullptr);
}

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
struct RasterizerDesc {
  u32 fillMode;
  u32 cullMode;
  u32 frontCounterClockwise;
  ov::i32 depthBias;
  float depthBiasClamp;
  float slopeScaledDepthBias;
  u32 depthClipEnable;
  u32 scissorEnable;
  u32 multisampleEnable;
  u32 antialiasedLineEnable;
};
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
struct InputElementDesc {
  const char *semanticName;
  u32 semanticIndex;
  u32 format;
  u32 inputSlot;
  u32 alignedByteOffset;
  u32 inputSlotClass;
  u32 instanceDataStepRate;
};

static_assert(sizeof(A::SwapChainDesc) == (sizeof(void *) == 8 ? 72u : 60u), "DXGI_SWAP_CHAIN_DESC layout");
static_assert(sizeof(A::BufferDesc) == 24, "D3D11_BUFFER_DESC layout");
static_assert(sizeof(A::Texture2DDesc) == 44, "D3D11_TEXTURE2D_DESC layout");
static_assert(sizeof(A::SubresourceData) == (sizeof(void *) == 8 ? 16u : 12u), "D3D11_SUBRESOURCE_DATA layout");
static_assert(sizeof(A::Viewport) == 24, "D3D11_VIEWPORT layout");
static_assert(sizeof(A::MappedSubresource) == (sizeof(void *) == 8 ? 16u : 12u), "D3D11_MAPPED_SUBRESOURCE layout");
static_assert(sizeof(BlendDesc) == 264, "D3D11_BLEND_DESC layout");
static_assert(sizeof(DepthStencilDesc) == 52, "D3D11_DEPTH_STENCIL_DESC layout");
static_assert(sizeof(RasterizerDesc) == 40, "D3D11_RASTERIZER_DESC layout");
static_assert(sizeof(SamplerDesc) == 52, "D3D11_SAMPLER_DESC layout");
static_assert(sizeof(InputElementDesc) == (sizeof(void *) == 8 ? 32u : 28u), "D3D11_INPUT_ELEMENT_DESC layout");

using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
using Ref = ov::ULONG (*)(void *);
using CreateBuffer = ov::HRESULT (*)(void *, const A::BufferDesc *, const A::SubresourceData *, void **);
using CreateTexture = ov::HRESULT (*)(void *, const A::Texture2DDesc *, const A::SubresourceData *, void **);
using CreateView = ov::HRESULT (*)(void *, void *, void *, void **);
using CreateBlend = ov::HRESULT (*)(void *, const BlendDesc *, void **);
using CreateDepth = ov::HRESULT (*)(void *, const DepthStencilDesc *, void **);
using CreateRaster = ov::HRESULT (*)(void *, const RasterizerDesc *, void **);
using CreateSampler = ov::HRESULT (*)(void *, const SamplerDesc *, void **);
using CreateInput = ov::HRESULT (*)(void *, const InputElementDesc *, u32, const void *, size_t, void **);
using CreateShader = ov::HRESULT (*)(void *, const void *, size_t, void *, void **);
using CreateQuery = ov::HRESULT (*)(void *, const void *, void **);
using CheckMsaa = ov::HRESULT (*)(void *, u32, u32, u32 *);
using GetU32 = u32 (*)(void *);
using SetExceptionMode = ov::HRESULT (*)(void *, u32);
using GetType = ov::HRESULT (*)(void *, u32 *);
using BufferDescFn = ov::HRESULT (*)(void *, A::BufferDesc *);
using TextureDescFn = ov::HRESULT (*)(void *, A::Texture2DDesc *);
using Map = ov::HRESULT (*)(void *, void *, u32, u32, u32, A::MappedSubresource *);
using Unmap = ov::HRESULT (*)(void *, void *, u32);
using Update = ov::HRESULT (*)(void *, void *, u32, const void *, const void *, u32, u32);
using SetBuffers = ov::HRESULT (*)(void *, u32, u32, void **, const u32 *, const u32 *);
using SetIndexBuffer = ov::HRESULT (*)(void *, void *, u32, u32);
using SetInputLayout = ov::HRESULT (*)(void *, void *);
using SetShader = void (*)(void *, void *, void *, u32);
using SetShaderResources = void (*)(void *, u32, u32, void **);
using SetTopology = ov::HRESULT (*)(void *, u32);
using SetTargets = ov::HRESULT (*)(void *, u32, void **, void *);
using SetState = void (*)(void *, void *, const float *, u32);
using SetDepthState = void (*)(void *, void *, u32);
using SetRasterState = void (*)(void *, void *);
using SetViewports = ov::HRESULT (*)(void *, u32, const A::Viewport *);
using SetScissors = void (*)(void *, u32, const ov::Rect *);
using Clear = ov::HRESULT (*)(void *, void *, const float *);
using ClearDepth = ov::HRESULT (*)(void *, void *, u32, float, u8);
using Draw = ov::HRESULT (*)(void *, u32, u32);
using DrawIndexed = ov::HRESULT (*)(void *, u32, u32, ov::i32);
using GetTopology = void (*)(void *, u32 *);
using GetViewports = void (*)(void *, u32 *, A::Viewport *);
using GetScissors = void (*)(void *, u32 *, ov::Rect *);
using ClearState = void (*)(void *);
using Stub1 = ov::HRESULT (*)(void *, void *);
using Stub2 = ov::HRESULT (*)(void *, void *, void *);
using Stub3 = ov::HRESULT (*)(void *, void *, void *, void *);
using SetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, u32, const void *);
using GetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, u32 *, void *);
using SetPrivateDataInterface = ov::HRESULT (*)(void *, const ov::Guid &, const void *);
using SwapPresent = ov::HRESULT (*)(void *, u32, u32);
using SwapGetBuffer = ov::HRESULT (*)(void *, u32, const ov::Guid &, void **);

ov::Vertex vertex(float x, float y, float z, u32 argb) {
  return {{x, y, z, 1}, {0, 0, 1, 0}, ov::makeColor(argb), 0, 0};
}

void testAbiAndExports() {
  assert(A::IID_ID3D11Device.data1 == 0xdb6f6ddbu);
  assert(A::IID_ID3D11DeviceContext.data1 == 0xc0bfa96cu);
  assert(A::IID_ID3D11DeviceChild.data1 == 0x1841e5c8u);
  assert(A::IID_ID3D11Resource.data1 == 0xdc8e63f3u);
  assert(A::IID_ID3D11View.data1 == 0x839d1216u);
  assert(A::IID_IDXGISwapChain.data1 == 0x310d36a0u);
  assert(A::D3D11_SDK_VERSION == 7);
  assert(A::DXGI_FORMAT_R8G8B8A8_UNORM == 0x1c);
  assert(A::DXGI_ERROR_INVALID_CALL == static_cast<ov::HRESULT>(0x887a0001u));

  assert(ovtest::hasExport("D3D11CreateDevice"));
  assert(ovtest::hasExport("D3D11CreateDeviceAndSwapChain"));
  assert(!ovtest::hasExport("_ZN2ov16D3D11CreateDeviceEPvjPvjPKjjjPPvPjPS0_"));
}

void testInjectedVulkanResourcesAndState() {
  injectBackend(TestMode::VulkanBackend);
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 1,
                              A::D3D11_SDK_VERSION, &device, &level, &context) == ov::S_OK);
  assert(g_fake != nullptr && g_fake->kind() == ov::BackendKind::Vulkan);
  assert(std::strcmp(ov::backendKindName(g_fake->kind()), "Vulkan") == 0);
  assert(g_fake->saveCalls >= 1);
  assert(level == A::D3D_FEATURE_LEVEL_11_0);
  std::fprintf(stderr, "  d3d11: device created\n");
  assertVtable(device, 43);
  assertVtable(context, 115);
  std::fprintf(stderr, "  d3d11: vtables checked\n");

  void *other = nullptr;
  assert(method<Query>(device, 0)(device, ov::IID_IUnknown, &other) == ov::S_OK);
  assert(other == device);
  assert(method<Ref>(other, 2)(other) == 2);
  u32 quality = 9;
  assert(method<CheckMsaa>(device, 30)(device, A::DXGI_FORMAT_R8G8B8A8_UNORM, 2, &quality) == ov::E_INVALIDARG);
  assert(method<CheckMsaa>(device, 30)(device, A::DXGI_FORMAT_R8G8B8A8_UNORM, 1, &quality) == ov::S_OK);
  assert(quality == 0);
  assert(method<Stub3>(device, 8)(device, nullptr, nullptr, nullptr) == ov::E_NOTIMPL); // UAV
  assert(method<Stub3>(context, 7)(context, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);

  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = static_cast<u32>(4 * sizeof(ov::Vertex));
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER | 0x2; // index buffer
  const ov::Vertex vertices[] = {vertex(-1, -1, 0, 0xff0000ff), vertex(1, -1, 0, 0xff0000ff),
                                 vertex(1, 1, 0, 0xff0000ff), vertex(-1, 1, 0, 0xff0000ff)};
  A::SubresourceData initial{vertices, 0, 0};
  void *vertexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, &initial, &vertexBuffer) == ov::S_OK);
  assert(g_fake->createBufferCalls == 1 && g_fake->updateBufferCalls == 1);
  u32 dimension = 0;
  assert(method<GetType>(vertexBuffer, 7)(vertexBuffer, &dimension) == ov::S_OK);
  assert(dimension == A::D3D11_RESOURCE_DIMENSION_BUFFER);
  A::BufferDesc readBack{};
  assert(method<BufferDescFn>(vertexBuffer, 10)(vertexBuffer, &readBack) == ov::S_OK);
  assert(readBack.byteWidth == bufferDesc.byteWidth);
  std::fprintf(stderr, "  d3d11: buffer created\n");
  assertVtable(vertexBuffer, 11);
  std::fprintf(stderr, "  d3d11: buffer vtable ok\n");

  A::Texture2DDesc textureDesc{};
  textureDesc.width = 32;
  textureDesc.height = 32;
  textureDesc.mipLevels = 1;
  textureDesc.arraySize = 1;
  textureDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  textureDesc.sampleDesc.count = 1;
  textureDesc.bindFlags = A::D3D11_BIND_RENDER_TARGET | A::D3D11_BIND_SHADER_RESOURCE;
  void *texture = nullptr;
  std::fprintf(stderr, "  d3d11: creating texture\n");
  assert(method<CreateTexture>(device, 5)(device, &textureDesc, nullptr, &texture) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: texture created\n");
  assert(g_fake->createTextureCalls == 1);
  assertVtable(texture, 11);
  std::fprintf(stderr, "  d3d11: texture vtable ok\n");
  void *rtv = nullptr;
  void *srv = nullptr;
  std::fprintf(stderr, "  d3d11: creating rtv\n");
  assert(method<CreateView>(device, 9)(device, texture, nullptr, &rtv) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: rtv created\n");
  assertVtable(rtv, 9);
  std::fprintf(stderr, "  d3d11: rtv vtable ok\n");
  assert(method<Query>(rtv, 0)(rtv, A::IID_ID3D11RenderTargetView, &other) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: rtv queried\n");
  assert(other == rtv);
  assert(method<Ref>(other, 2)(other) == 1);
  std::fprintf(stderr, "  d3d11: rtv ref ok\n");
  assert(method<Query>(rtv, 0)(rtv, A::IID_ID3D11DepthStencilView, &other) == ov::E_NOINTERFACE);
  std::fprintf(stderr, "  d3d11: rtv nointerface ok\n");
  std::fprintf(stderr, "  d3d11: creating srv\n");
  assert(method<CreateView>(device, 7)(device, texture, nullptr, &srv) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: srv created\n");
  assert(method<Query>(srv, 0)(srv, A::IID_ID3D11ShaderResourceView, &other) == ov::S_OK);
  assert(method<Ref>(other, 2)(other) == 1);
  std::fprintf(stderr, "  d3d11: srv queried\n");

  std::fprintf(stderr, "  d3d11: creating depth texture\n");
  A::Texture2DDesc depthDesc = textureDesc;
  depthDesc.bindFlags = 0x40; // D3D11_BIND_DEPTH_STENCIL
  void *depthTexture = nullptr;
  assert(method<CreateTexture>(device, 5)(device, &depthDesc, nullptr, &depthTexture) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: depth texture created\n");
  void *dsv = nullptr;
  std::fprintf(stderr, "  d3d11: creating dsv\n");
  assert(method<CreateView>(device, 10)(device, depthTexture, nullptr, &dsv) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: dsv created\n");
  assert(method<Query>(dsv, 0)(dsv, A::IID_ID3D11DepthStencilView, &other) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: dsv queried\n");
  assert(method<Ref>(other, 2)(other) == 1);
  std::fprintf(stderr, "  d3d11: dsv ref ok\n");
  // (moved above)

  BlendDesc blend{};
  blend.renderTarget[0].blendEnable = 1;
  blend.renderTarget[0].srcBlend = 5; // SRC_ALPHA
  blend.renderTarget[0].destBlend = 6; // INV_SRC_ALPHA
  blend.renderTarget[0].renderTargetWriteMask = 0xf;
  DepthStencilDesc depth{};
  depth.depthEnable = 1;
  depth.depthWriteMask = 1;
  depth.depthFunc = 2; // LESS
  RasterizerDesc raster{};
  raster.cullMode = 3; // BACK
  raster.scissorEnable = 1;
  SamplerDesc sampler{};
  sampler.filter = 0x14; // mag linear
  sampler.addressU = 1;   // WRAP
  sampler.addressV = 3;   // CLAMP
  void *blendState = nullptr;
  void *depthState = nullptr;
  void *rasterState = nullptr;
  void *samplerState = nullptr;
  std::fprintf(stderr, "  d3d11: creating blend\n");
  assert(method<CreateBlend>(device, 20)(device, &blend, &blendState) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: blend created\n");
  assert(method<CreateDepth>(device, 21)(device, &depth, &depthState) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: depth created\n");
  assert(method<CreateRaster>(device, 22)(device, &raster, &rasterState) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: raster created\n");
  assert(method<CreateSampler>(device, 23)(device, &sampler, &samplerState) == ov::S_OK);
  std::fprintf(stderr, "  d3d11: sampler created\n");
  assertVtable(blendState, 8);
  assert(method<Query>(blendState, 0)(blendState, A::IID_ID3D11BlendState, &other) == ov::S_OK);
  assert(method<Ref>(other, 2)(other) == 1);
  assert(method<Stub1>(blendState, 7)(blendState, nullptr) == ov::E_NOTIMPL); // GetDesc has one argument.

  InputElementDesc elements[] = {{"POSITION", 0, 2, 0, 0, 0, 0}};
  void *layout = nullptr;
  assert(method<CreateInput>(device, 11)(device, elements, 1, nullptr, 0, &layout) == ov::S_OK);
  assert(method<Query>(layout, 0)(layout, ov::Guid{0xe4819ddc, 0x4cf0, 0x4025, {0xbd, 0x26, 0x5d, 0xe8, 0x2a, 0x3e, 0x07, 0xb7}}, &other) == ov::S_OK);
  assert(method<Ref>(other, 2)(other) == 1);
  const u8 code[] = {1, 2, 3, 4};
  void *vs = nullptr;
  void *ps = nullptr;
  assert(method<CreateShader>(device, 12)(device, code, sizeof(code), nullptr, &vs) == ov::S_OK);
  assert(method<CreateShader>(device, 15)(device, code, sizeof(code), nullptr, &ps) == ov::S_OK);
  u32 queryType = 0;
  void *query = nullptr;
  assert(method<CreateQuery>(device, 24)(device, &queryType, &query) == ov::S_OK);
  void *bare = nullptr;
  assert(method<CreateInput>(device, 11)(device, nullptr, 0, nullptr, 0, &bare) == ov::E_INVALIDARG);

  // Explicit state translation into the backend.
  const int restoreBefore = g_fake->restoreCalls;
  method<SetState>(context, 35)(context, blendState, nullptr, 0xffffffff);
  method<SetDepthState>(context, 36)(context, depthState, 0);
  method<SetRasterState>(context, 43)(context, rasterState);
  void *samplers[] = {samplerState};
  method<SetShaderResources>(context, 10)(context, 0, 1, samplers);
  void *srvs[] = {srv};
  method<SetShaderResources>(context, 8)(context, 0, 1, srvs);
  A::Viewport vp{4, 6, 16, 24, 0, 1};
  assert(method<SetViewports>(context, 44)(context, 1, &vp) == ov::S_OK);
  const ov::Rect scissorRect{4, 6, 12, 20};
  method<SetScissors>(context, 45)(context, 1, &scissorRect);
  assert(g_fake->restoreCalls > restoreBefore);
  assert(g_fake->lastState.blend == ov::BlendMode::Alpha);
  assert(g_fake->lastState.depthTest && g_fake->lastState.depthWrite);
  assert(g_fake->lastState.cull == ov::CullMode::CounterClockwise);
  assert(g_fake->lastState.filter == ov::TextureFilter::Bilinear);
  assert(g_fake->lastState.wrap == ov::WrapMode::Repeat);
  assert(g_fake->lastState.viewport.left == 4 && g_fake->lastState.viewport.bottom == 30);
  assert(g_fake->lastState.scissor.right == 12 && g_fake->lastState.scissor.bottom == 20);
  assert(g_fake->lastState.texture >= 100);

  u32 topology = 0;
  method<GetTopology>(context, 83)(context, &topology);
  assert(topology == A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  u32 viewportCount = 1;
  A::Viewport readVp{};
  method<GetViewports>(context, 95)(context, &viewportCount, &readVp);
  assert(viewportCount == 1 && readVp.width == 16 && readVp.topLeftY == 6);
  u32 scissorCount = 1;
  ov::Rect readScissor{};
  method<GetScissors>(context, 96)(context, &scissorCount, &readScissor);
  assert(scissorCount == 1 && readScissor.left == 4 && readScissor.bottom == 20);

  // Draw and indexed draw go through the backend with decoded vertices.
  u32 stride = sizeof(ov::Vertex);
  void *buffers[] = {vertexBuffer};
  assert(method<SetBuffers>(context, 18)(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  const int clearBefore = g_fake->clearCalls;
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  assert(g_fake->clearCalls == clearBefore + 1);
  assert(g_fake->lastTarget != 0);
  assert(g_fake->lastColor.r == 255 && g_fake->lastColor.g == 0);
  void *boundTargets[] = {rtv};
  assert(method<SetTargets>(context, 33)(context, 1, boundTargets, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 0) == ov::S_OK);
  assert(g_fake->drawCalls == 1 && g_fake->lastVertices.size() == 3);
  assert(g_fake->lastTarget != 0);
  assert(g_fake->lastVertices[0].position.x == -1);
  assert(g_fake->lastVertexBuffer == 0); // The shim passes its decoded vertex array.
  assert(g_fake->lastPrimitive == ov::BackendPrimitive::TriangleList);

  const int depthClearBefore = g_fake->clearCalls;
  assert(method<ClearDepth>(context, 53)(context, dsv, A::D3D11_CLEAR_DEPTH, 0.25f, 0) ==
         ov::E_NOTIMPL);
  assert(g_fake->clearCalls == depthClearBefore);
  assert(method<ClearDepth>(context, 53)(context, dsv, A::D3D11_CLEAR_STENCIL, 0.25f, 0) ==
         ov::E_NOTIMPL);

  const u16 indicesData[] = {0, 1, 2, 0, 2, 3};
  A::BufferDesc indexDesc{};
  indexDesc.byteWidth = sizeof(indicesData);
  indexDesc.bindFlags = 0x2;
  void *indexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &indexDesc, nullptr, &indexBuffer) == ov::S_OK);
  A::MappedSubresource indexMap{};
  assert(method<Map>(context, 14)(context, indexBuffer, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &indexMap) == ov::S_OK);
  std::memcpy(indexMap.data, indicesData, sizeof(indicesData));
  assert(method<Unmap>(context, 15)(context, indexBuffer, 0) == ov::S_OK);
  assert(method<SetIndexBuffer>(context, 19)(context, indexBuffer, 0x39, 0) == ov::S_OK);
  assert(method<DrawIndexed>(context, 12)(context, 3, 0, 1) == ov::S_OK);
  assert(g_fake->drawCalls == 2 && g_fake->lastIndices.size() == 3);
  assert(g_fake->lastIndices[0] == 1 && g_fake->lastIndices[2] == 3);

  // ClearState restores the full saved backend state.
  method<ClearState>(context, 110)(context);
  topology = 99;
  method<GetTopology>(context, 83)(context, &topology);
  assert(topology == A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  assert(g_fake->lastState.blend == ov::BlendMode::None);
  assert(!g_fake->lastState.depthTest && !g_fake->lastState.depthWrite);
  assert(method<GetU32>(context, 112)(context) == 1);
  assert(method<GetU32>(context, 113)(context) == 0);
  assert(method<Stub2>(device, 27)(device, nullptr, nullptr) == ov::E_NOTIMPL); // deferred context

  assert(method<Ref>(query, 2)(query) == 0);
  assert(method<Ref>(ps, 2)(ps) == 0);
  assert(method<Ref>(vs, 2)(vs) == 0);
  assert(method<Ref>(layout, 2)(layout) == 0);
  assert(method<Ref>(samplerState, 2)(samplerState) == 0);
  assert(method<Ref>(rasterState, 2)(rasterState) == 0);
  assert(method<Ref>(depthState, 2)(depthState) == 0);
  assert(method<Ref>(blendState, 2)(blendState) == 0);
  assert(method<Ref>(dsv, 2)(dsv) == 0);
  assert(method<Ref>(depthTexture, 2)(depthTexture) == 0);
  assert(method<Ref>(srv, 2)(srv) == 0);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  assert(method<Ref>(texture, 2)(texture) == 0);
  assert(method<Ref>(indexBuffer, 2)(indexBuffer) == 0);
  assert(method<Ref>(vertexBuffer, 2)(vertexBuffer) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testDeviceExceptionMode() {
  injectBackend(TestMode::VulkanBackend);
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  const u32 creationFlags = A::D3D11_CREATE_DEVICE_SINGLETHREADED;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, creationFlags, levels, 1,
                               A::D3D11_SDK_VERSION, &device, &level, &context) == ov::S_OK);

  auto **table = *reinterpret_cast<void ***>(device);
  assert(table[41] != nullptr && table[42] != nullptr);
  assertVtable(device, 43);
  assert(table[43] == nullptr); // device vtable still ends at 43 slots

  const auto setExceptionMode = method<SetExceptionMode>(device, 41);
  const auto getExceptionMode = method<GetU32>(device, 42);
  const auto getCreationFlags = method<GetU32>(device, 38);
  const auto getFeatureLevel = method<GetU32>(device, 37);

  assert(getCreationFlags(device) == creationFlags);
  assert(getFeatureLevel(device) == A::D3D_FEATURE_LEVEL_11_0);
  assert(getExceptionMode(device) == 0);

  assert(setExceptionMode(device, 0) == ov::S_OK);
  assert(getExceptionMode(device) == 0);
  assert(setExceptionMode(device, 1) == ov::E_INVALIDARG);
  assert(getExceptionMode(device) == 0);
  assert(setExceptionMode(device, 0xffffffffu) == ov::E_INVALIDARG);
  assert(getExceptionMode(device) == 0);
  assert(getCreationFlags(device) == creationFlags);
  assert(getFeatureLevel(device) == A::D3D_FEATURE_LEVEL_11_0);
  assert(level == A::D3D_FEATURE_LEVEL_11_0);

  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

struct PrivateSlots {
  void *face;
  size_t getSlot;
  size_t setSlot;
  size_t interfaceSlot;
};

void checkPrivateDataSlots(const PrivateSlots &slots) {
  const auto set = method<SetPrivateData>(slots.face, slots.setSlot);
  const auto get = method<GetPrivateData>(slots.face, slots.getSlot);
  const auto setInterface = method<SetPrivateDataInterface>(slots.face, slots.interfaceSlot);

  const u8 payload[] = {0xde, 0xad, 0x00, 0xbe, 0xef, 0x42};
  assert(set(slots.face, kDebugNameTag, sizeof(payload), payload) == ov::S_OK);

  u32 size = 0;
  assert(get(slots.face, kDebugNameTag, &size, nullptr) == ov::S_OK && size == sizeof(payload));

  u8 shortBuffer[8] = {};
  u32 shortSize = 2;
  assert(get(slots.face, kDebugNameTag, &shortSize, shortBuffer) == ov::E_FAIL);
  assert(shortBuffer[0] == 0 && shortSize == 2); // no partial copy

  u8 result[8] = {};
  size = sizeof(result);
  assert(get(slots.face, kDebugNameTag, &size, result) == ov::S_OK);
  assert(size == sizeof(payload) && std::memcmp(result, payload, sizeof(payload)) == 0);
  assert(result[sizeof(payload)] == 0); // exact stored size reported

  const u32 other = 0x12345678;
  assert(set(slots.face, kDecoderTag, sizeof(other), &other) == ov::S_OK);
  u32 otherResult = 0;
  size = sizeof(otherResult);
  assert(get(slots.face, kDecoderTag, &size, &otherResult) == ov::S_OK);
  assert(size == sizeof(other) && otherResult == other);
  size = sizeof(result);
  assert(get(slots.face, kDebugNameTag, &size, result) == ov::S_OK);
  assert(size == sizeof(payload) && std::memcmp(result, payload, sizeof(payload)) == 0);

  size = 0xffffffffu;
  assert(get(slots.face, kAbsentTag, &size, nullptr) == ov::E_FAIL && size == 0);
  assert(set(slots.face, kDebugNameTag, sizeof(payload), nullptr) == ov::E_INVALIDARG);
  assert(get(slots.face, kDebugNameTag, nullptr, result) == ov::E_INVALIDARG);
  assert(set(slots.face, kDebugNameTag, 0, nullptr) == ov::S_OK);
  assert(get(slots.face, kDebugNameTag, &size, nullptr) == ov::E_FAIL);

  FakeUnknown unknown;
  assert(setInterface(slots.face, kDecoderTag, &unknown) == ov::S_OK);
  assert(unknown.refs == 2);
  void *readBack = nullptr;
  size = sizeof(readBack);
  assert(get(slots.face, kDecoderTag, &size, &readBack) == ov::S_OK);
  assert(size == sizeof(readBack) && readBack == &unknown && unknown.refs == 2);
  assert(setInterface(slots.face, kDecoderTag, nullptr) == ov::S_OK);
  assert(unknown.refs == 1);
  assert(get(slots.face, kDecoderTag, &size, nullptr) == ov::E_FAIL);
}

void testPrivateData() {
  injectBackend(TestMode::VulkanBackend);
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 1,
                               A::D3D11_SDK_VERSION, &device, &level, &context) == ov::S_OK);

  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = 64;
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER | 0x2;
  void *buffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, nullptr, &buffer) == ov::S_OK);

  A::Texture2DDesc textureDesc{};
  textureDesc.width = 32;
  textureDesc.height = 32;
  textureDesc.mipLevels = 1;
  textureDesc.arraySize = 1;
  textureDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  textureDesc.sampleDesc.count = 1;
  textureDesc.bindFlags = A::D3D11_BIND_RENDER_TARGET | A::D3D11_BIND_SHADER_RESOURCE;
  void *texture = nullptr;
  assert(method<CreateTexture>(device, 5)(device, &textureDesc, nullptr, &texture) == ov::S_OK);
  void *rtv = nullptr;
  void *srv = nullptr;
  assert(method<CreateView>(device, 9)(device, texture, nullptr, &rtv) == ov::S_OK);
  assert(method<CreateView>(device, 7)(device, texture, nullptr, &srv) == ov::S_OK);
  A::Texture2DDesc depthTextureDesc = textureDesc;
  depthTextureDesc.bindFlags = 0x40;
  void *depthTexture = nullptr;
  assert(method<CreateTexture>(device, 5)(device, &depthTextureDesc, nullptr, &depthTexture) == ov::S_OK);
  void *dsv = nullptr;
  assert(method<CreateView>(device, 10)(device, depthTexture, nullptr, &dsv) == ov::S_OK);

  BlendDesc blend{};
  void *blendState = nullptr;
  assert(method<CreateBlend>(device, 20)(device, &blend, &blendState) == ov::S_OK);
  DepthStencilDesc depth{};
  void *depthState = nullptr;
  assert(method<CreateDepth>(device, 21)(device, &depth, &depthState) == ov::S_OK);
  RasterizerDesc raster{};
  void *rasterState = nullptr;
  assert(method<CreateRaster>(device, 22)(device, &raster, &rasterState) == ov::S_OK);
  SamplerDesc sampler{};
  void *samplerState = nullptr;
  assert(method<CreateSampler>(device, 23)(device, &sampler, &samplerState) == ov::S_OK);
  InputElementDesc elements[] = {{"POSITION", 0, 2, 0, 0, 0, 0}};
  void *layout = nullptr;
  assert(method<CreateInput>(device, 11)(device, elements, 1, nullptr, 0, &layout) == ov::S_OK);
  const u8 code[] = {1, 2, 3, 4};
  void *vs = nullptr;
  void *ps = nullptr;
  assert(method<CreateShader>(device, 12)(device, code, sizeof(code), nullptr, &vs) == ov::S_OK);
  assert(method<CreateShader>(device, 15)(device, code, sizeof(code), nullptr, &ps) == ov::S_OK);
  u32 queryType = 0;
  void *query = nullptr;
  assert(method<CreateQuery>(device, 24)(device, &queryType, &query) == ov::S_OK);

  const PrivateSlots all[] = {
      {device, 34, 35, 36},     {context, 4, 5, 6},       {buffer, 4, 5, 6},
      {texture, 4, 5, 6},       {rtv, 4, 5, 6},           {srv, 4, 5, 6},
      {dsv, 4, 5, 6},           {blendState, 4, 5, 6},    {depthState, 4, 5, 6},
      {rasterState, 4, 5, 6},   {samplerState, 4, 5, 6},  {layout, 4, 5, 6},
      {vs, 4, 5, 6},            {ps, 4, 5, 6},            {query, 4, 5, 6},
  };
  for (const PrivateSlots &slots : all)
    checkPrivateDataSlots(slots);

  const u8 devicePayload[] = {1, 2};
  const u8 bufferPayload[] = {3, 4, 5};
  assert(method<SetPrivateData>(device, 35)(device, kDebugNameTag, sizeof(devicePayload),
                                             devicePayload) == ov::S_OK);
  assert(method<SetPrivateData>(buffer, 5)(buffer, kDebugNameTag, sizeof(bufferPayload),
                                            bufferPayload) == ov::S_OK);
  u8 result[4] = {};
  u32 size = sizeof(result);
  assert(method<GetPrivateData>(device, 34)(device, kDebugNameTag, &size, result) == ov::S_OK);
  assert(size == sizeof(devicePayload) && std::memcmp(result, devicePayload, sizeof(devicePayload)) == 0);
  size = sizeof(result);
  assert(method<GetPrivateData>(buffer, 4)(buffer, kDebugNameTag, &size, result) == ov::S_OK);
  assert(size == sizeof(bufferPayload) && std::memcmp(result, bufferPayload, sizeof(bufferPayload)) == 0);

  void *lifetimeBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, nullptr, &lifetimeBuffer) == ov::S_OK);
  FakeUnknown first;
  FakeUnknown second;
  const auto setInterface = method<SetPrivateDataInterface>(lifetimeBuffer, 6);
  assert(setInterface(lifetimeBuffer, kDecoderTag, &first) == ov::S_OK && first.refs == 2);
  assert(setInterface(lifetimeBuffer, kDecoderTag, &second) == ov::S_OK);
  assert(first.refs == 1 && second.refs == 2);
  assert(setInterface(lifetimeBuffer, kDecoderTag, nullptr) == ov::S_OK && second.refs == 1);
  assert(setInterface(lifetimeBuffer, kDecoderTag, &first) == ov::S_OK && first.refs == 2);
  assert(method<Ref>(lifetimeBuffer, 2)(lifetimeBuffer) == 0 && first.refs == 1);

  assert(method<Ref>(query, 2)(query) == 0);
  assert(method<Ref>(ps, 2)(ps) == 0);
  assert(method<Ref>(vs, 2)(vs) == 0);
  assert(method<Ref>(layout, 2)(layout) == 0);
  assert(method<Ref>(samplerState, 2)(samplerState) == 0);
  assert(method<Ref>(rasterState, 2)(rasterState) == 0);
  assert(method<Ref>(depthState, 2)(depthState) == 0);
  assert(method<Ref>(blendState, 2)(blendState) == 0);
  assert(method<Ref>(dsv, 2)(dsv) == 0);
  assert(method<Ref>(depthTexture, 2)(depthTexture) == 0);
  assert(method<Ref>(srv, 2)(srv) == 0);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  assert(method<Ref>(texture, 2)(texture) == 0);
  assert(method<Ref>(buffer, 2)(buffer) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testSwapChainSdkVtableOrder(void *swap, void *device) {
  // SDK IDXGISwapChainVtbl order (dxgi.h): 0-2 IUnknown, 3-6 IDXGIObject,
  // 7 IDXGIDeviceSubObject::GetDevice, 8 Present, 9 GetBuffer, 12 GetDesc.
  constexpr size_t kSetPrivateData = 3;
  constexpr size_t kSetPrivateDataInterface = 4;
  constexpr size_t kGetPrivateData = 5;
  constexpr size_t kGetDevice = 7;
  using SetPrivateDataFn = ov::HRESULT (*)(void *, const ov::Guid &, u32, const void *);
  using SetPrivateDataInterfaceFn = ov::HRESULT (*)(void *, const ov::Guid &, const void *);
  using GetPrivateDataFn = ov::HRESULT (*)(void *, const ov::Guid &, u32 *, void *);
  using GetDeviceFn = ov::HRESULT (*)(void *, const ov::Guid &, void **);

  auto **table = *reinterpret_cast<void ***>(swap);
  assert(table[kSetPrivateData] != table[kGetDevice]);

  const ov::ULONG refsAfterAdd = method<Ref>(device, 1)(device);
  assert(method<Ref>(device, 2)(device) == refsAfterAdd - 1);

  const u8 payload[] = {0x5a, 0xa5, 0x11};
  assert(method<SetPrivateDataFn>(swap, kSetPrivateData)(swap, kDebugNameTag, sizeof(payload),
                                                         payload) == ov::S_OK);
  u32 size = 0;
  assert(method<GetPrivateDataFn>(swap, kGetPrivateData)(swap, kDebugNameTag, &size, nullptr) ==
             ov::S_OK &&
         size == sizeof(payload));
  u8 readBack[sizeof(payload)] = {};
  assert(method<GetPrivateDataFn>(swap, kGetPrivateData)(swap, kDebugNameTag, &size, readBack) ==
         ov::S_OK);
  assert(size == sizeof(payload) && std::memcmp(readBack, payload, sizeof(payload)) == 0);

  FakeUnknown unknown;
  assert(method<SetPrivateDataInterfaceFn>(swap, kSetPrivateDataInterface)(swap, kDecoderTag,
                                                                          &unknown) == ov::S_OK);
  assert(unknown.refs == 2);
  void *held = nullptr;
  size = sizeof(held);
  assert(method<GetPrivateDataFn>(swap, kGetPrivateData)(swap, kDecoderTag, &size, &held) ==
         ov::S_OK);
  assert(size == sizeof(held) && held == &unknown && unknown.refs == 2);
  assert(method<SetPrivateDataInterfaceFn>(swap, kSetPrivateDataInterface)(swap, kDecoderTag,
                                                                          nullptr) == ov::S_OK);
  assert(unknown.refs == 1);

  void *fromDevice = nullptr;
  assert(method<GetDeviceFn>(swap, kGetDevice)(swap, A::IID_ID3D11Device, &fromDevice) == ov::S_OK);
  assert(fromDevice == device);
  void *queried = nullptr;
  assert(method<Query>(fromDevice, 0)(fromDevice, A::IID_ID3D11Device, &queried) == ov::S_OK);
  assert(queried == device);
  assert(method<Ref>(queried, 2)(queried) == refsAfterAdd);
  assert(method<Ref>(fromDevice, 2)(fromDevice) == refsAfterAdd - 1);

  void *fromUnknown = nullptr;
  assert(method<GetDeviceFn>(swap, kGetDevice)(swap, ov::IID_IUnknown, &fromUnknown) == ov::S_OK);
  assert(fromUnknown == device);
  assert(method<Ref>(fromUnknown, 2)(fromUnknown) == refsAfterAdd - 1);

  void *unsupported = nullptr;
  assert(method<GetDeviceFn>(swap, kGetDevice)(swap, A::IID_ID3D11DeviceContext, &unsupported) ==
         ov::E_NOINTERFACE);
  assert(unsupported == nullptr);
  assert(method<GetDeviceFn>(swap, kGetDevice)(swap, A::IID_ID3D11Device, nullptr) ==
         ov::E_INVALIDARG);
}

void testSwapChainCreationValidation() {
  const u32 supportedLevels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *deviceOut = reinterpret_cast<void *>(1);
  void *contextOut = reinterpret_cast<void *>(1);
  u32 levelOut = 0xffffffffu;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0x2,
                              supportedLevels, 1, A::D3D11_SDK_VERSION, &deviceOut,
                              &levelOut, &contextOut) == A::DXGI_ERROR_UNSUPPORTED);
  assert(deviceOut == nullptr && contextOut == nullptr && levelOut == 0);
  assert(ov::D3D11CreateDevice(reinterpret_cast<void *>(1), A::D3D_DRIVER_TYPE_HARDWARE,
                              nullptr, 0, supportedLevels, 1, A::D3D11_SDK_VERSION,
                              &deviceOut, &levelOut, &contextOut) == A::DXGI_ERROR_UNSUPPORTED);
  assert(deviceOut == nullptr && contextOut == nullptr && levelOut == 0);

  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.bufferCount = 1;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;

  void *swap = reinterpret_cast<void *>(1);
  void *device = reinterpret_cast<void *>(1);
  void *context = reinterpret_cast<void *>(1);
  u32 featureLevel = 0xffffffffu;

  A::SwapChainDesc invalid = desc;
  invalid.bufferCount = 2;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &invalid, &swap,
                                           &device, &featureLevel, &context) ==
         A::DXGI_ERROR_UNSUPPORTED);
  assert(swap == nullptr && device == nullptr && context == nullptr && featureLevel == 0);

  invalid = desc;
  invalid.bufferDesc.width = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &invalid, &swap,
                                           &device, &featureLevel, &context) == ov::E_INVALIDARG);
  assert(swap == nullptr && device == nullptr && context == nullptr && featureLevel == 0);

  invalid = desc;
  invalid.bufferUsage = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &invalid, &swap,
                                           &device, &featureLevel, &context) == ov::E_INVALIDARG);
  assert(swap == nullptr && device == nullptr && context == nullptr && featureLevel == 0);
}

void testInjectedVulkanPresentPath() {
  injectBackend(TestMode::VulkanBackend);
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr,
                                          0, A::D3D11_SDK_VERSION, &desc, &swap, &device, &level,
                                          &context) == ov::S_OK);
  assertVtable(swap, 18);
  testSwapChainSdkVtableOrder(swap, device);
  assert(g_fake != nullptr && g_fake->kind() == ov::BackendKind::Vulkan);
  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  const float blue[4] = {0, 0, 1, 1};
  assert(method<Clear>(context, 50)(context, rtv, blue) == ov::S_OK);
  assert(g_fake->clearCalls == 1);
  assert(g_fake->presentCalls == 0);
  // Injected Vulkan-kind backend, not hardware evidence: no CPU surface is
  // exposed, so Present must not swap or mirror pixels through ov::Surface.
  const int frontSurfaceCallsBeforePresent = g_fake->frontSurfaceCalls;
  assert(frontSurfaceCallsBeforePresent == 0); // explicit target acquisition is separate
  A::MappedSubresource noMirror{};
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &noMirror) ==
         ov::E_INVALIDARG);
  assert(method<SwapPresent>(swap, 8)(swap, 0, A::DXGI_PRESENT_TEST) == ov::S_OK);
  assert(method<SwapPresent>(swap, 8)(swap, 4, A::DXGI_PRESENT_TEST) == ov::S_OK);
  assert(g_fake->presentCalls == 0); // TEST is a probe, not a present operation
  assert(method<SwapPresent>(swap, 8)(swap, 1, 0) == A::DXGI_ERROR_UNSUPPORTED);
  assert(method<SwapPresent>(swap, 8)(swap, 5, 0) == A::DXGI_ERROR_INVALID_CALL);
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0x8) == A::DXGI_ERROR_UNSUPPORTED);
  assert(g_fake->presentCalls == 0);
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);
  assert(g_fake->presentCalls == 1);
  assert(g_fake->lastPresentedTarget != 0);
  assert(g_fake->frontSurfaceCalls == frontSurfaceCallsBeforePresent);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testSoftwareFallbackPixels() {
  injectBackend(TestMode::ForceFallback);
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0, nullptr,
                                          0, A::D3D11_SDK_VERSION, &desc, &swap, &device, &level,
                                          &context) == ov::S_OK);
  assert(g_fake == nullptr); // optional factory absent: in-shim software backend
  assert(ov::d3d11::lastSelectedKindForTests() == ov::BackendKind::Software);
  const char *selectorReason = ov::d3d11::lastBackendReasonForTests();
  assert(selectorReason != nullptr && std::strstr(selectorReason, "test selector") != nullptr);
  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  void *views[] = {rtv};
  assert(method<SetTargets>(context, 33)(context, 1, views, nullptr) == ov::S_OK);
  A::Viewport vp{0, 0, 64, 64, 0, 1};
  assert(method<SetViewports>(context, 44)(context, 1, &vp) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  A::MappedSubresource mapped{};
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  auto *pixels = static_cast<u8 *>(mapped.data);
  assert(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0xff && pixels[3] == 0xff);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);

  const ov::Vertex tri[] = {vertex(-0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0, 0.75f, 0, 0xffff0000)};
  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = sizeof(tri);
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  void *vb = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, nullptr, &vb) == ov::S_OK);
  A::MappedSubresource written{};
  assert(method<Map>(context, 14)(context, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &written) == ov::S_OK);
  std::memcpy(written.data, tri, sizeof(tri));
  assert(method<Unmap>(context, 15)(context, vb, 0) == ov::S_OK);
  u32 stride = sizeof(ov::Vertex);
  void *buffers[] = {vb};
  assert(method<SetBuffers>(context, 18)(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 0) == ov::S_OK);
  mapped = {};
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  pixels = static_cast<u8 *>(mapped.data);
  const size_t center = 32 * static_cast<size_t>(mapped.rowPitch) + 32 * 4;
  assert(pixels[center + 2] == 0xff);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);

  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);
  // DXGI_SWAP_EFFECT_DISCARD allows the contents to change after Present.
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  assert(mapped.data != nullptr && mapped.rowPitch >= 64u * 4u);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);

  assert(method<Ref>(vb, 2)(vb) == 0);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testSoftwarePresentPathWithFake() {
  injectBackend(TestMode::SoftwareBackend);
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &desc, &swap, &device,
                                           &level, &context) == ov::S_OK);
  assert(g_fake != nullptr && g_fake->kind() == ov::BackendKind::Software);
  assert(std::strcmp(ov::backendKindName(g_fake->kind()), "Software") == 0);
  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  assert(g_fake->clearCalls == 1);
  const int frontSurfaceCallsBeforePresent = g_fake->frontSurfaceCalls;
  assert(frontSurfaceCallsBeforePresent == 0); // explicit target surface is tracked separately
  assert(g_fake->presentCalls == 0);
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);
  assert(g_fake->presentCalls == 0); // local software path swaps target and front surfaces
  assert(g_fake->frontSurfaceCalls == frontSurfaceCallsBeforePresent + 1); // CPU front mirror read
  A::MappedSubresource mapped{};
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  assert(mapped.data != nullptr && mapped.rowPitch >= 64u * 4u);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testRealBackendFallback() {
  injectBackend(TestMode::RealFallback);

  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &desc, &swap, &device,
                                           &level, &context) == ov::S_OK);
  assert(g_realBackend != nullptr);
  std::fprintf(stderr,
               "skip d3d11 hardware-GPU/WSI present checks: backend kind %s proves routing only; "
               "ICD type and window output are not verified\n",
               ov::backendKindName(g_realSelected));
  if (g_realSelected == ov::BackendKind::Software) {
    assert(g_realReason != nullptr && std::strstr(g_realReason, "Vulkan") != nullptr);
    assert(g_realBackend->kind() == ov::BackendKind::Software);
  } else {
    assert(g_realSelected == ov::BackendKind::Vulkan);
    assert(g_realBackend->kind() == ov::BackendKind::Vulkan);
  }
  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  void *views[] = {rtv};
  assert(method<SetTargets>(context, 33)(context, 1, views, nullptr) == ov::S_OK);
  A::Viewport vp{0, 0, 64, 64, 0, 1};
  assert(method<SetViewports>(context, 44)(context, 1, &vp) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  A::MappedSubresource mapped{};
  const bool canMapRead =
      method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK;
  if (canMapRead) {
    auto *mirrorPixels = static_cast<u8 *>(mapped.data);
    assert(mirrorPixels[0] == 0 && mirrorPixels[2] == 0xff && mirrorPixels[3] == 0xff);
    assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  } else {
    assert(g_realSelected == ov::BackendKind::Vulkan);
    std::fprintf(stderr,
                 "skip d3d11 real-backend Map(READ) checks: Vulkan-kind backend exposes no CPU "
                 "readback; a software ICD is not hardware evidence\n");
  }

  const ov::Vertex tri[] = {vertex(-0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0, 0.75f, 0, 0xffff0000)};
  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = sizeof(tri);
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  void *vb = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, nullptr, &vb) == ov::S_OK);
  A::MappedSubresource written{};
  assert(method<Map>(context, 14)(context, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &written) == ov::S_OK);
  std::memcpy(written.data, tri, sizeof(tri));
  assert(method<Unmap>(context, 15)(context, vb, 0) == ov::S_OK);
  u32 stride = sizeof(ov::Vertex);
  void *buffers[] = {vb};
  assert(method<SetBuffers>(context, 18)(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 0) == ov::S_OK);
  mapped = {};
  if (canMapRead) {
    assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
    auto *mirrorPixels = static_cast<u8 *>(mapped.data);
    const size_t mirrorCenter = 32 * static_cast<size_t>(mapped.rowPitch) + 32 * 4;
    assert(mirrorPixels[mirrorCenter + 2] == 0xff);
    assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  }
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);

  ov::Surface *front = g_realBackend->frontSurface();
  if (g_realSelected == ov::BackendKind::Software) {
    assert(front != nullptr && front->valid());
    const u8 *pixels = front->pixels();
    assert(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0xff && pixels[3] == 0xff);
    const size_t center = 32 * static_cast<size_t>(front->pitch()) + 32 * 4;
    assert(pixels[center + 2] == 0xff);
  } else {
    // Vulkan-kind path: present is backend-owned and frontSurface() is null;
    // no CPU pixel check is possible here. MirroringBackend wraps only
    // BackendKind::Software, so a software ICD does not create a CPU mirror.
    assert(front == nullptr);
  }

  assert(method<Ref>(vb, 2)(vb) == 0);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
  ov::d3d11::setBackendSelectorForTests(nullptr);
}

void testInitializeFailureFallback() {
  injectBackend(TestMode::InitFailure);
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &desc, &swap, &device,
                                           &level, &context) == ov::S_OK);
  assert(ov::d3d11::lastSelectedKindForTests() == ov::BackendKind::Software);
  const char *fallbackReason = ov::d3d11::lastBackendReasonForTests();
  assert(fallbackReason != nullptr && std::strstr(fallbackReason, "initialize") != nullptr);
  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  A::MappedSubresource mapped{};
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  auto *pixels = static_cast<u8 *>(mapped.data);
  assert(pixels[0] == 0 && pixels[2] == 0xff && pixels[3] == 0xff);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);
  // DXGI_SWAP_EFFECT_DISCARD allows the contents to change after Present.
  assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
  assert(mapped.data != nullptr && mapped.rowPitch >= 64u * 4u);
  assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);

  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testD3D11RenderTargetSelectionAndMrtLimit() {
  useProductionBackend();
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0,
                               levels, 1, A::D3D11_SDK_VERSION, &device, &level,
                               &context) == ov::S_OK);

  A::Texture2DDesc desc{};
  desc.width = 32;
  desc.height = 32;
  desc.mipLevels = 1;
  desc.arraySize = 1;
  desc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.sampleDesc.count = 1;
  desc.bindFlags = A::D3D11_BIND_RENDER_TARGET;
  void *textureA = nullptr;
  void *textureB = nullptr;
  assert(method<CreateTexture>(device, 5)(device, &desc, nullptr, &textureA) == ov::S_OK);
  assert(method<CreateTexture>(device, 5)(device, &desc, nullptr, &textureB) == ov::S_OK);
  void *rtvA = nullptr;
  void *rtvB = nullptr;
  assert(method<CreateView>(device, 9)(device, textureA, nullptr, &rtvA) == ov::S_OK);
  assert(method<CreateView>(device, 9)(device, textureB, nullptr, &rtvB) == ov::S_OK);

  void *twoTargets[] = {rtvA, rtvB};
  assert(method<SetTargets>(context, 33)(context, 2, twoTargets, nullptr) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  const float blue[4] = {0, 0, 1, 1};
  assert(method<Clear>(context, 50)(context, rtvA, red) == ov::S_OK);
  assert(method<Clear>(context, 50)(context, rtvB, blue) == ov::S_OK);

  A::MappedSubresource mapA{};
  A::MappedSubresource mapB{};
  assert(method<Map>(context, 14)(context, textureA, 0, A::D3D11_MAP_READ, 0, &mapA) == ov::S_OK);
  assert(method<Map>(context, 14)(context, textureB, 0, A::D3D11_MAP_READ, 0, &mapB) == ov::S_OK);
  const auto *pixelA = static_cast<const u8 *>(mapA.data) + 16 * mapA.rowPitch + 16 * 4;
  const auto *pixelB = static_cast<const u8 *>(mapB.data) + 16 * mapB.rowPitch + 16 * 4;
  assert(pixelA[2] == 0xff && pixelA[0] == 0);
  assert(pixelB[0] == 0xff && pixelB[2] == 0);
  assert(method<Unmap>(context, 15)(context, textureA, 0) == ov::S_OK);
  assert(method<Unmap>(context, 15)(context, textureB, 0) == ov::S_OK);

  struct PaddedVertex {
    ov::Vertex vertex;
    u32 padding;
  };
  // The first vertex is a red sentinel outside the viewport. The green
  // triangle starts at vertex 1, and each entry has padding after its payload.
  const PaddedVertex triangle[] = {
      {vertex(2, 2, 0, 0xffff0000), 0xa5a5a5a5},
      {vertex(-1, -1, 0, 0xff00ff00), 0x11111111},
      {vertex(1, -1, 0, 0xff00ff00), 0x22222222},
      {vertex(0, 1, 0, 0xff00ff00), 0x33333333},
  };
  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = sizeof(triangle);
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  A::SubresourceData initial{triangle, 0, 0};
  void *vertexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, &initial, &vertexBuffer) == ov::S_OK);
  const u32 stride = sizeof(PaddedVertex);
  void *buffers[] = {vertexBuffer};
  assert(method<SetBuffers>(context, 18)(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 0) == A::DXGI_ERROR_UNSUPPORTED);

  // Select only target B: Draw must honor both the padded stream stride and
  // nonzero StartVertexLocation, rather than reading raw bytes at offset zero.
  void *oneTarget[] = {rtvB};
  assert(method<SetTargets>(context, 33)(context, 1, oneTarget, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 1) == ov::S_OK);
  mapA = {};
  mapB = {};
  assert(method<Map>(context, 14)(context, textureA, 0, A::D3D11_MAP_READ, 0, &mapA) == ov::S_OK);
  assert(method<Map>(context, 14)(context, textureB, 0, A::D3D11_MAP_READ, 0, &mapB) == ov::S_OK);
  pixelA = static_cast<const u8 *>(mapA.data) + 16 * mapA.rowPitch + 16 * 4;
  pixelB = static_cast<const u8 *>(mapB.data) + 16 * mapB.rowPitch + 16 * 4;
  assert(pixelA[2] == 0xff && pixelA[0] == 0);
  assert(pixelB[1] > 200 && pixelB[0] < 50 && pixelB[2] < 50);
  assert(method<Unmap>(context, 15)(context, textureA, 0) == ov::S_OK);
  assert(method<Unmap>(context, 15)(context, textureB, 0) == ov::S_OK);

  // DrawIndexed uses the same decoded stream path. Indices select the padded
  // triangle vertices, so the backend must consume the decoded array here too.
  const u32 drawIndices[] = {1, 2, 3};
  A::BufferDesc indexDesc{};
  indexDesc.byteWidth = sizeof(drawIndices);
  indexDesc.bindFlags = A::D3D11_BIND_INDEX_BUFFER;
  A::SubresourceData indexInitial{drawIndices, 0, 0};
  void *indexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &indexDesc, &indexInitial, &indexBuffer) == ov::S_OK);
  assert(method<SetIndexBuffer>(context, 19)(context, indexBuffer, A::DXGI_FORMAT_R32_UINT, 0) ==
         ov::S_OK);
  assert(method<Clear>(context, 50)(context, rtvB, blue) == ov::S_OK);
  assert(method<DrawIndexed>(context, 12)(context, 3, 0, 0) == ov::S_OK);
  mapB = {};
  assert(method<Map>(context, 14)(context, textureB, 0, A::D3D11_MAP_READ, 0, &mapB) == ov::S_OK);
  pixelB = static_cast<const u8 *>(mapB.data) + 16 * mapB.rowPitch + 16 * 4;
  assert(pixelB[1] > 200 && pixelB[0] < 50 && pixelB[2] < 50);
  assert(method<Unmap>(context, 15)(context, textureB, 0) == ov::S_OK);

  method<ClearState>(context, 110)(context);
  assert(method<Ref>(indexBuffer, 2)(indexBuffer) == 0);
  assert(method<Ref>(vertexBuffer, 2)(vertexBuffer) == 0);
  assert(method<Ref>(rtvA, 2)(rtvA) == 0);
  assert(method<Ref>(rtvB, 2)(rtvB) == 0);
  assert(method<Ref>(textureA, 2)(textureA) == 0);
  assert(method<Ref>(textureB, 2)(textureB) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testD3D11ResizeBuffersLifetime() {
  useProductionBackend();
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 48;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.bufferCount = 1;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0,
                                           levels, 1, A::D3D11_SDK_VERSION, &desc, &swap,
                                           &device, &level, &context) == ov::S_OK);
  using ResizeBuffers = ov::HRESULT (*)(void *, u32, u32, u32, u32, u32);
  auto resize = method<ResizeBuffers>(swap, 13);
  assert(resize(swap, 1, 32, 24, 0, 0x2) == A::DXGI_ERROR_UNSUPPORTED);
  assert(resize(swap, 1, 9000, 24, 0, 0) == ov::E_INVALIDARG);

  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  void *targets[] = {rtv};
  assert(method<SetTargets>(context, 33)(context, 1, targets, nullptr) == ov::S_OK);
  assert(resize(swap, 1, 32, 24, 0, 0) == A::DXGI_ERROR_INVALID_CALL);

  method<ClearState>(context, 110)(context);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(resize(swap, 1, 32, 24, 0, 0) == ov::S_OK);

  A::SwapChainDesc resized{};
  assert(method<ov::HRESULT (*)(void *, A::SwapChainDesc *)>(swap, 12)(swap, &resized) == ov::S_OK);
  assert(resized.bufferDesc.width == 32 && resized.bufferDesc.height == 24);
  void *resizedBack = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &resizedBack) == ov::S_OK);
  A::Texture2DDesc textureDesc{};
  assert(method<TextureDescFn>(resizedBack, 10)(resizedBack, &textureDesc) == ov::S_OK);
  assert(textureDesc.width == 32 && textureDesc.height == 24);
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);

  assert(method<Ref>(resizedBack, 2)(resizedBack) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testSoftwareDriverTypeSelection() {
  useProductionBackend();
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0, levels, 1,
                               A::D3D11_SDK_VERSION, &device, &level, &context) == ov::S_OK);
  assert(ov::d3d11::lastSelectedKindForTests() == ov::BackendKind::Software);
  const char *reason = ov::d3d11::lastBackendReasonForTests();
  assert(reason != nullptr && std::strstr(reason, "D3D_DRIVER_TYPE_SOFTWARE") != nullptr);
  assertVtable(device, 43);
  assertVtable(context, 115);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testProductionFactorySelection() {
  useProductionBackend();
  A::SwapChainDesc desc{};
  desc.bufferDesc.width = 64;
  desc.bufferDesc.height = 64;
  desc.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.bufferCount = 1;
  desc.bufferUsage = A::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.sampleDesc.count = 1;
  desc.windowed = 1;
  void *swap = nullptr;
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDeviceAndSwapChain(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                           nullptr, 0, A::D3D11_SDK_VERSION, &desc, &swap, &device,
                                           &level, &context) == ov::S_OK);
  const ov::BackendKind selected = ov::d3d11::lastSelectedKindForTests();
  const char *reason = ov::d3d11::lastBackendReasonForTests();
  if (selected == ov::BackendKind::Software) {
    assert(reason != nullptr && std::strstr(reason, "Vulkan") != nullptr);
  } else {
    assert(selected == ov::BackendKind::Vulkan);
  }
  std::fprintf(stderr, "d3d11 production backend kind: %s\n", ov::backendKindName(selected));
  if (reason)
    std::fprintf(stderr, "d3d11 backend rejection reason: %s\n", reason);
  std::fprintf(stderr,
               "skip d3d11 hardware-GPU/WSI present checks: backend kind and CPU mirror do not "
               "prove an ICD type or window output\n");

  void *back = nullptr;
  assert(method<SwapGetBuffer>(swap, 9)(swap, 0, A::IID_ID3D11Texture2D, &back) == ov::S_OK);
  void *rtv = nullptr;
  assert(method<CreateView>(device, 9)(device, back, nullptr, &rtv) == ov::S_OK);
  void *views[] = {rtv};
  assert(method<SetTargets>(context, 33)(context, 1, views, nullptr) == ov::S_OK);
  A::Viewport vp{0, 0, 64, 64, 0, 1};
  assert(method<SetViewports>(context, 44)(context, 1, &vp) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  assert(method<Clear>(context, 50)(context, rtv, red) == ov::S_OK);
  A::MappedSubresource mapped{};
  const bool canMapRead =
      method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK;
  if (canMapRead) {
    auto *pixels = static_cast<u8 *>(mapped.data);
    assert(pixels[0] == 0 && pixels[2] == 0xff && pixels[3] == 0xff);
    assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  } else {
    assert(selected == ov::BackendKind::Vulkan);
    std::fprintf(stderr,
                 "skip d3d11 production Map(READ) checks: Vulkan-kind backend exposes no CPU "
                 "readback; a software ICD is not hardware evidence\n");
  }

  const ov::Vertex tri[] = {vertex(-0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0, 0.75f, 0, 0xffff0000)};
  A::BufferDesc bufferDesc{};
  bufferDesc.byteWidth = sizeof(tri);
  bufferDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  void *vb = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &bufferDesc, nullptr, &vb) == ov::S_OK);
  A::MappedSubresource written{};
  assert(method<Map>(context, 14)(context, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &written) == ov::S_OK);
  std::memcpy(written.data, tri, sizeof(tri));
  assert(method<Unmap>(context, 15)(context, vb, 0) == ov::S_OK);
  u32 stride = sizeof(ov::Vertex);
  void *buffers[] = {vb};
  assert(method<SetBuffers>(context, 18)(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  assert(method<Draw>(context, 13)(context, 3, 0) == ov::S_OK);
  mapped = {};
  if (canMapRead) {
    assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
    auto *pixels = static_cast<u8 *>(mapped.data);
    const size_t center = 32 * static_cast<size_t>(mapped.rowPitch) + 32 * 4;
    assert(pixels[center + 2] == 0xff);
    assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  }
  assert(method<SwapPresent>(swap, 8)(swap, 0, 0) == ov::S_OK);
  if (canMapRead) {
    mapped = {};
    assert(method<Map>(context, 14)(context, back, 0, A::D3D11_MAP_READ, 0, &mapped) == ov::S_OK);
    auto *postPixels = static_cast<u8 *>(mapped.data);
    // DXGI_SWAP_EFFECT_DISCARD does not promise post-Present pixel contents.
    // Check the CPU mirror mapping itself, not the discarded image.
    assert(mapped.rowPitch >= 256 && postPixels != nullptr);
    assert(method<Unmap>(context, 15)(context, back, 0) == ov::S_OK);
  }

  assert(method<Ref>(vb, 2)(vb) == 0);
  assert(method<Ref>(rtv, 2)(rtv) == 0);
  // Do not let the immediate context's RTV binding keep the swapchain
  // backbuffer alive after the application releases its view.
  assert(method<SetTargets>(context, 33)(context, 0, nullptr, nullptr) == ov::S_OK);
  assert(method<Ref>(back, 2)(back) == 1);
  assert(method<Ref>(swap, 2)(swap) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

void testInputLayoutAndBindingValidation() {
  injectBackend(TestMode::VulkanBackend);
  const u32 levels[] = {A::D3D_FEATURE_LEVEL_11_0};
  void *device = nullptr;
  void *context = nullptr;
  u32 level = 0;
  assert(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 1,
                               A::D3D11_SDK_VERSION, &device, &level, &context) == ov::S_OK);

  A::BufferDesc vertexDesc{};
  vertexDesc.byteWidth = static_cast<u32>(4 * sizeof(ov::Vertex));
  vertexDesc.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  void *vertexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &vertexDesc, nullptr, &vertexBuffer) == ov::S_OK);

  A::BufferDesc indexDesc{};
  indexDesc.byteWidth = 8;
  indexDesc.bindFlags = 0x2; // D3D11_BIND_INDEX_BUFFER
  void *indexBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &indexDesc, nullptr, &indexBuffer) == ov::S_OK);

  A::BufferDesc plainDesc{};
  plainDesc.byteWidth = 16;
  void *plainBuffer = nullptr;
  assert(method<CreateBuffer>(device, 3)(device, &plainDesc, nullptr, &plainBuffer) == ov::S_OK);

  A::Texture2DDesc textureDesc{};
  textureDesc.width = 4;
  textureDesc.height = 4;
  textureDesc.mipLevels = 1;
  textureDesc.arraySize = 1;
  textureDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  textureDesc.sampleDesc.count = 1;
  textureDesc.bindFlags = A::D3D11_BIND_RENDER_TARGET;
  void *texture = nullptr;
  assert(method<CreateTexture>(device, 5)(device, &textureDesc, nullptr, &texture) == ov::S_OK);

  const auto createLayout = method<CreateInput>(device, 11);
  InputElementDesc element{"POSITION", 0, 2, 0, 0, 0, 0};
  void *layout = nullptr;
  assert(createLayout(device, &element, 1, nullptr, 0, &layout) == ov::S_OK);

  void *failed = reinterpret_cast<void *>(1);
  assert(createLayout(device, nullptr, 1, nullptr, 0, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  failed = reinterpret_cast<void *>(1);
  assert(createLayout(device, &element, 0, nullptr, 0, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  failed = reinterpret_cast<void *>(1);
  assert(createLayout(device, &element, 0xffffffffu, nullptr, 0, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);

  InputElementDesc tooMany[33]{};
  for (u32 i = 0; i < 33; ++i) {
    tooMany[i].semanticName = "TEXCOORD";
    tooMany[i].semanticIndex = i;
    tooMany[i].format = 2;
  }
  assert(createLayout(device, tooMany, 33, nullptr, 0, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  void *maxLayout = nullptr;
  assert(createLayout(device, tooMany, 32, nullptr, 0, &maxLayout) == ov::S_OK);

  InputElementDesc malformed = element;
  malformed.semanticName = nullptr;
  assert(createLayout(device, &malformed, 1, nullptr, 0, &failed) == ov::E_INVALIDARG);
  malformed = element;
  malformed.format = 0; // DXGI_FORMAT_UNKNOWN
  assert(createLayout(device, &malformed, 1, nullptr, 0, &failed) == ov::E_INVALIDARG);
  malformed = element;
  malformed.inputSlot = 32;
  assert(createLayout(device, &malformed, 1, nullptr, 0, &failed) == ov::E_INVALIDARG);
  malformed = element;
  malformed.inputSlotClass = 2;
  assert(createLayout(device, &malformed, 1, nullptr, 0, &failed) == ov::E_INVALIDARG);
  malformed = element;
  malformed.inputSlot = 31;
  void *slot31Layout = nullptr;
  assert(createLayout(device, &malformed, 1, nullptr, 0, &slot31Layout) == ov::S_OK);
  assert(createLayout(device, &element, 1, nullptr, 0, nullptr) == ov::E_INVALIDARG);

  const u8 code[] = {1, 2, 3, 4};
  const auto createVertexShader = method<CreateShader>(device, 12);
  const auto createPixelShader = method<CreateShader>(device, 15);
  failed = reinterpret_cast<void *>(1);
  assert(createVertexShader(device, nullptr, sizeof(code), nullptr, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  failed = reinterpret_cast<void *>(1);
  assert(createVertexShader(device, code, 0, nullptr, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  failed = reinterpret_cast<void *>(1);
  assert(createPixelShader(device, nullptr, sizeof(code), nullptr, &failed) == ov::E_INVALIDARG);
  assert(failed == nullptr);
  assert(createVertexShader(device, code, sizeof(code), nullptr, nullptr) == ov::E_INVALIDARG);
  void *vertexShader = nullptr;
  void *pixelShader = nullptr;
  assert(createVertexShader(device, code, sizeof(code), nullptr, &vertexShader) == ov::S_OK);
  assert(createPixelShader(device, code, sizeof(code), nullptr, &pixelShader) == ov::S_OK);

  const auto setBuffers = method<SetBuffers>(context, 18);
  u32 stride = sizeof(ov::Vertex);
  void *buffers[] = {vertexBuffer};
  void *plainBuffers[] = {plainBuffer};
  void *textureBuffers[] = {texture};
  assert(setBuffers(context, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  assert(setBuffers(nullptr, 0, 1, buffers, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 1, nullptr, &stride, nullptr) == ov::E_INVALIDARG);
  void *noBuffer[] = {nullptr};
  assert(setBuffers(context, 0, 1, noBuffer, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 1, buffers, nullptr, nullptr) == ov::E_INVALIDARG);
  u32 shortStride = sizeof(ov::Vertex) - 1;
  assert(setBuffers(context, 0, 1, buffers, &shortStride, nullptr) == ov::E_INVALIDARG);
  u32 vertexOffset = 4;
  assert(setBuffers(context, 0, 1, buffers, &stride, &vertexOffset) == ov::E_INVALIDARG);
  assert(setBuffers(context, 1, 1, buffers, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 0, buffers, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 2, buffers, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 1, plainBuffers, &stride, nullptr) == ov::E_INVALIDARG);
  assert(setBuffers(context, 0, 1, textureBuffers, &stride, nullptr) == ov::E_INVALIDARG);

  const auto setIndex = method<SetIndexBuffer>(context, 19);
  assert(setIndex(context, indexBuffer, 0x39, 2) == ov::S_OK); // R16_UINT
  assert(setIndex(context, indexBuffer, 0x2a, 4) == ov::S_OK); // R32_UINT
  assert(setIndex(nullptr, indexBuffer, 0x39, 0) == ov::E_INVALIDARG);
  assert(setIndex(context, nullptr, 0x39, 0) == ov::E_INVALIDARG);
  assert(setIndex(context, indexBuffer, A::DXGI_FORMAT_R8G8B8A8_UNORM, 0) == ov::E_INVALIDARG);
  assert(setIndex(context, indexBuffer, 0x39, 1) == ov::E_INVALIDARG); // unaligned
  assert(setIndex(context, indexBuffer, 0x39, 8) == ov::E_INVALIDARG); // at end
  assert(setIndex(context, indexBuffer, 0x39, 0xffffffffu) == ov::E_INVALIDARG);
  assert(setIndex(context, indexBuffer, 0x2a, 6) == ov::E_INVALIDARG); // unaligned
  assert(setIndex(context, plainBuffer, 0x39, 0) == ov::E_INVALIDARG);
  assert(setIndex(context, texture, 0x39, 0) == ov::E_INVALIDARG);

  // A u32 startIndex * 4 that wraps size_t on Win32 must fail, not read offset 0.
  assert(setIndex(context, indexBuffer, 0x2a, 0) == ov::S_OK);
  assert(method<DrawIndexed>(context, 12)(context, 1, 0x40000000u, 0) ==
         A::DXGI_ERROR_INVALID_CALL);
  assert(setIndex(context, indexBuffer, 0x39, 2) == ov::S_OK);
  assert(method<DrawIndexed>(context, 12)(context, 1, 0, 0) == ov::S_OK);

  method<ClearState>(context, 110)(context);
  assert(method<Ref>(vertexShader, 2)(vertexShader) == 0);
  assert(method<Ref>(pixelShader, 2)(pixelShader) == 0);
  assert(method<Ref>(slot31Layout, 2)(slot31Layout) == 0);
  assert(method<Ref>(maxLayout, 2)(maxLayout) == 0);
  assert(method<Ref>(layout, 2)(layout) == 0);
  assert(method<Ref>(texture, 2)(texture) == 0);
  assert(method<Ref>(plainBuffer, 2)(plainBuffer) == 0);
  assert(method<Ref>(indexBuffer, 2)(indexBuffer) == 0);
  assert(method<Ref>(vertexBuffer, 2)(vertexBuffer) == 0);
  assert(method<Ref>(context, 2)(context) == 0);
  assert(method<Ref>(device, 2)(device) == 0);
}

} // namespace

int main() {
  ovtest::configureCrtReporting();
  std::fprintf(stderr, "START testAbiAndExports\n");
  testAbiAndExports();
  std::fprintf(stderr, "DONE testAbiAndExports\n");
  std::fprintf(stderr, "START testSwapChainCreationValidation\n");
  testSwapChainCreationValidation();
  std::fprintf(stderr, "DONE testSwapChainCreationValidation\n");
  std::fprintf(stderr, "START testInjectedVulkanResourcesAndState\n");
  testInjectedVulkanResourcesAndState();
  std::fprintf(stderr, "DONE testInjectedVulkanResourcesAndState\n");
  std::fprintf(stderr, "START testInputLayoutAndBindingValidation\n");
  testInputLayoutAndBindingValidation();
  std::fprintf(stderr, "DONE testInputLayoutAndBindingValidation\n");
  std::fprintf(stderr, "START testDeviceExceptionMode\n");
  testDeviceExceptionMode();
  std::fprintf(stderr, "DONE testDeviceExceptionMode\n");
  std::fprintf(stderr, "START testPrivateData\n");
  testPrivateData();
  std::fprintf(stderr, "DONE testPrivateData\n"); // CPU-side shim store, not backend/driver private data
  std::fprintf(stderr, "START testInjectedVulkanPresentPath\n");
  testInjectedVulkanPresentPath();
  std::fprintf(stderr, "DONE testInjectedVulkanPresentPath\n");
  std::fprintf(stderr, "START testSoftwareFallbackPixels\n");
  testSoftwareFallbackPixels();
  std::fprintf(stderr, "DONE testSoftwareFallbackPixels\n");
  std::fprintf(stderr, "START testSoftwarePresentPathWithFake\n");
  testSoftwarePresentPathWithFake();
  std::fprintf(stderr, "DONE testSoftwarePresentPathWithFake\n");
  std::fprintf(stderr, "START testRealBackendFallback\n");
  testRealBackendFallback();
  std::fprintf(stderr, "DONE testRealBackendFallback\n");
  std::fprintf(stderr, "START testInitializeFailureFallback\n");
  testInitializeFailureFallback();
  std::fprintf(stderr, "DONE testInitializeFailureFallback\n");
  std::fprintf(stderr, "START testSoftwareDriverTypeSelection\n");
  testSoftwareDriverTypeSelection();
  std::fprintf(stderr, "DONE testSoftwareDriverTypeSelection\n");
  std::fprintf(stderr, "START testProductionFactorySelection\n");
  testProductionFactorySelection();
  std::fprintf(stderr, "DONE testProductionFactorySelection\n");
  std::fprintf(stderr, "START testD3D11RenderTargetSelectionAndMrtLimit\n");
  testD3D11RenderTargetSelectionAndMrtLimit();
  std::fprintf(stderr, "DONE testD3D11RenderTargetSelectionAndMrtLimit\n");
  std::fprintf(stderr, "START testD3D11ResizeBuffersLifetime\n");
  testD3D11ResizeBuffersLifetime();
  std::fprintf(stderr, "DONE testD3D11ResizeBuffersLifetime\n");
  return 0;
}
