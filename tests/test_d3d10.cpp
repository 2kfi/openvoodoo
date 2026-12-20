#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d10_abi.h"
#include "ov/backend.h"
#include "ov/ov.h"
#include "ov/surface.h"
#include "test_loader.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace ov { namespace d3d10 {
using BackendFactoryForTests = std::unique_ptr<Backend> (*)(BackendKind *selected, const char **reason);
void setBackendFactoryForTests(BackendFactoryForTests fn);
} }

extern "C" const char *OV_STDCALL D3D10GetSwapChainPresentPath(void *swapChain);

namespace {
struct InjectedBackend final : ov::Backend {
  int presentCalls = 0;
  int initializeCalls = 0;
  mutable int saveCalls = 0;
  int restoreCalls = 0;
  int clearCalls = 0;
  float lastClearDepth = 0;
  ov::BackendDesc desc{};
  ov::BackendKind kindValue = ov::BackendKind::Vulkan;
  bool withMirror = false;
  ov::Surface mirror;
  ov::BackendState saved{};
  ov::BackendState restored{};
  struct DrawRecord {
    ov::BackendPrimitive primitive = ov::BackendPrimitive::TriangleList;
    std::vector<ov::BackendVertex> vertices;
    ov::u64 vertexBuffer = 0;
    std::vector<ov::u32> indices;
  };
  std::vector<DrawRecord> draws;
  std::vector<ov::Color> clears;

  ov::BackendKind kind() const override { return kindValue; }
  ov::Status initialize(const ov::BackendDesc &d) override {
    initializeCalls++;
    desc = d;
    if (withMirror) {
      if (!mirror.create(d.width, d.height, d.format)) return ov::Status::InvalidArgument;
      mirror.clear({0, 0, 255, 255});
    }
    saved = ov::BackendState{};
    saved.viewport = {7, 8, 20, 30};
    saved.scissor = saved.viewport;
    saved.alphaTest = 17;
    return ov::Status::Ok;
  }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }
  ov::Status createTexture(int,int,ov::PixelFormat,const void*,ov::u64 *h) override { if(h)*h=1; return ov::Status::Ok; }
  ov::Status updateTexture(ov::u64,int,int,const void*) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void*,size_t,ov::u64 *h) override { if(h)*h=1; return ov::Status::Ok; }
  ov::Status updateBuffer(ov::u64,const void*,size_t) override { return ov::Status::Ok; }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }
  ov::Status saveState(ov::BackendState *s) const override { saveCalls++; if(s)*s=saved; return ov::Status::Ok; }
  ov::Status restoreState(const ov::BackendState &s) override { restoreCalls++; restored = s; return ov::Status::Ok; }
  ov::Status clear(const ov::Color &c, float depth) override {
    clearCalls++; clears.push_back(c); lastClearDepth = depth; return ov::Status::Ok;
  }
  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *vertices, size_t count,
                  ov::u64 vertexBuffer, const ov::u32 *indices, size_t indexCount) override {
    DrawRecord rec;
    rec.primitive = primitive;
    if (vertices) rec.vertices.assign(vertices, vertices + count);
    rec.vertexBuffer = vertexBuffer;
    if (indices) rec.indices.assign(indices, indices + indexCount);
    draws.push_back(std::move(rec));
    return ov::Status::Ok;
  }
  ov::Status present() override { presentCalls++; return ov::Status::Ok; }
  ov::Surface *frontSurface() override { return withMirror ? &mirror : nullptr; }
};
InjectedBackend *g_injected = nullptr;
std::unique_ptr<ov::Backend> injectedFactory(ov::BackendKind *selected, const char **reason) {
  auto b = std::make_unique<InjectedBackend>();
  g_injected = b.get();
  if (selected) *selected = ov::BackendKind::Vulkan;
  if (reason) *reason = nullptr;
  return b;
}
std::unique_ptr<ov::Backend> mirroredFactory(ov::BackendKind *selected, const char **reason) {
  auto b = std::make_unique<InjectedBackend>();
  b->kindValue = ov::BackendKind::Software;
  b->withMirror = true;
  g_injected = b.get();
  if (selected) *selected = ov::BackendKind::Software;
  if (reason) *reason = nullptr;
  return b;
}
std::unique_ptr<ov::Backend> mirroredVulkanFactory(ov::BackendKind *selected, const char **reason) {
  auto b = std::make_unique<InjectedBackend>();
  b->kindValue = ov::BackendKind::Vulkan;
  b->withMirror = true;
  g_injected = b.get();
  if (selected) *selected = ov::BackendKind::Vulkan;
  if (reason) *reason = nullptr;
  return b;
}

static void expectGuid(const ov::Guid &actual, ov::u32 data1, ov::u16 data2, ov::u16 data3,
                       const ov::u8 *data4) {
  assert(actual.data1 == data1);
  assert(actual.data2 == data2);
  assert(actual.data3 == data3);
  assert(std::memcmp(actual.data4, data4, 8) == 0);
}
}

struct D3D10BlendDesc {
  int32_t alphaToCoverage = 0; int32_t blendEnable[8] = {};
  uint32_t srcBlend = 1, destBlend = 0, blendOp = 1, srcBlendAlpha = 1, destBlendAlpha = 0, blendOpAlpha = 1;
  uint8_t renderTargetWriteMask[8] = {0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f};
};
struct D3D10DepthStencilDesc {
  int32_t depthEnable = 1; uint32_t depthWriteMask = 1, depthFunc = 2;
  int32_t stencilEnable = 0; uint8_t stencilReadMask = 0xff, stencilWriteMask = 0xff;
  uint32_t frontFailOp=1,frontDepthFailOp=1,frontPassOp=1,frontFunc=8;
  uint32_t backFailOp=1,backDepthFailOp=1,backPassOp=1,backFunc=8;
};
struct D3D10RasterizerDesc {
  uint32_t fillMode=3,cullMode=1; int32_t frontCounterClockwise=0, depthBias=0;
  float depthBiasClamp=0,slopeScaledDepthBias=0; int32_t depthClipEnable=1, scissorEnable=0, multisampleEnable=0, antialiasedLineEnable=0;
};
struct D3D10SamplerDesc {
  uint32_t filter=21,addressU=3,addressV=3,addressW=3; float mipLODBias=0; uint32_t maxAnisotropy=1, comparisonFunc=1;
  float borderColor[4]={0,0,0,0}; float minLOD=0, maxLOD=3.402823466e+38f;
};
// SDK union payloads reduced to the fields the shim stores: RTV/DSV 20 bytes, SRV 24 bytes.
struct D3D10RenderTargetViewDesc {
  uint32_t format=0, viewDimension=0, mipSlice=0, unused[2]={};
};
struct D3D10DepthStencilViewDesc {
  uint32_t format=0, viewDimension=0, mipSlice=0, unused[2]={};
};
struct D3D10ShaderResourceViewDesc {
  uint32_t format=0, viewDimension=0, mostDetailedMip=0, mipLevels=0, unused[2]={};
};

using Fn = ov::compat::Fn;
template <typename S> static ov::compat::StdcallFunctionT<S> m(void *f, size_t i) {
  auto **vt = reinterpret_cast<Fn **>(f);
  return reinterpret_cast<ov::compat::StdcallFunctionT<S>>((*vt)[i]);
}

static void test_guids_and_structs() {
  using namespace ov::abi10;
  // Literal expectations from include/ov/compat/d3d10_abi.h, not derived from the constants under test.
  constexpr ov::u8 d3d10Tail[8] = {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0};
  constexpr ov::u8 viewTail[8] = {0x99, 0x36, 0x2a, 0x3a, 0xb3, 0x7a, 0x7e, 0x33};
  constexpr ov::u8 blendTail[8] = {0x85, 0x66, 0x2e, 0xa2, 0x76, 0xcd, 0xe1, 0x61};
  constexpr ov::u8 dsTail[8] = {0x83, 0x22, 0xca, 0x86, 0xfc, 0x3e, 0xc6, 0x75};
  constexpr ov::u8 rsTail[8] = {0xbe, 0x2e, 0xc5, 0x3d, 0x9f, 0xbb, 0x6e, 0x9f};
  constexpr ov::u8 dxgiObjectTail[8] = {0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e};
  constexpr ov::u8 dxgiSubObjectTail[8] = {0xbb, 0x6c, 0x18, 0xd6, 0x29, 0x92, 0xf1, 0xa6};
  constexpr ov::u8 adapterTail[8] = {0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0};
  constexpr ov::u8 swapChainTail[8] = {0xaa, 0x04, 0x6a, 0x9d, 0x23, 0xb8, 0x88, 0x6a};
  constexpr ov::u8 factoryTail[8] = {0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69};
  constexpr ov::u8 dxgiDeviceTail[8] = {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c};
  constexpr ov::u8 unknownTail[8] = {0xc0, 0, 0, 0, 0, 0, 0, 0x46};
  expectGuid(IID_ID3D10DeviceChild,       0x9b7e4c00u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10Resource,          0x9b7e4c01u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10Buffer,            0x9b7e4c02u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10Texture2D,         0x9b7e4c04u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10View,              0xc902b03fu, 0x60a7, 0x49ba, viewTail);
  expectGuid(IID_ID3D10ShaderResourceView,0x9b7e4c07u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10RenderTargetView,  0x9b7e4c08u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10DepthStencilView,  0x9b7e4c09u, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10BlendState,        0xedad8d19u, 0x8a35, 0x4d6d, blendTail);
  expectGuid(IID_ID3D10DepthStencilState, 0x2b4b1cc8u, 0xa4ad, 0x41f8, dsTail);
  expectGuid(IID_ID3D10RasterizerState,   0xa2a07292u, 0x89af, 0x4345, rsTail);
  expectGuid(IID_ID3D10SamplerState,      0x9b7e4c0cu, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_ID3D10Device,            0x9b7e4c0fu, 0x342c, 0x4106, d3d10Tail);
  expectGuid(IID_IDXGIObject,             0xaec22fb8u, 0x76f3, 0x4639, dxgiObjectTail);
  expectGuid(IID_IDXGIDeviceSubObject,    0x3d3e0379u, 0xf9de, 0x4d58, dxgiSubObjectTail);
  expectGuid(IID_IDXGIAdapter,            0x2411e7e1u, 0x12ac, 0x4ccf, adapterTail);
  expectGuid(IID_IDXGISwapChain,          0x310d36a0u, 0xd2e7, 0x4c0a, swapChainTail);
  expectGuid(IID_IDXGIFactory,            0x7b7166ecu, 0x21c7, 0x44ae, factoryTail);
  expectGuid(IID_IDXGIDevice,             0x54ec77fau, 0x1377, 0x44e6, dxgiDeviceTail);
  expectGuid(ov::IID_IUnknown, 0, 0, 0, unknownTail);
  assert(!(IID_ID3D10Device == IID_ID3D10Texture2D));
  assert(!(IID_IDXGISwapChain == IID_ID3D10Device));
  // Struct layouts (sizes/offsets sanity)
  assert(sizeof(DXGI_RATIONAL) == 8);
  assert(sizeof(DXGI_SAMPLE_DESC) == 8);
  assert(sizeof(DXGI_MODE_DESC) == 28);
  assert(sizeof(DXGI_SWAP_CHAIN_DESC) == (sizeof(void *) == 8 ? 72u : 60u));
  assert(sizeof(D3D10_BUFFER_DESC) == 20);
  assert(sizeof(D3D10_TEXTURE2D_DESC) == 44);
  assert(sizeof(D3D10_VIEWPORT) == 24);
  assert(sizeof(D3D10_MAPPED_TEXTURE2D) == (sizeof(void *) == 8 ? 16u : 8u));
  assert(offsetof(D3D10_TEXTURE2D_DESC, width) == 0);
  assert(offsetof(D3D10_TEXTURE2D_DESC, height) == 4);
  assert(offsetof(D3D10_TEXTURE2D_DESC, format) == 16);
  assert(offsetof(DXGI_SWAP_CHAIN_DESC, bufferDesc) == 0);
  assert(offsetof(DXGI_SWAP_CHAIN_DESC, outputWindow) == (sizeof(void *) == 8 ? 48u : 44u));
  assert(sizeof(D3D10RenderTargetViewDesc) == 20);
  assert(sizeof(D3D10DepthStencilViewDesc) == 20);
  assert(sizeof(D3D10ShaderResourceViewDesc) == 24);
  assert(offsetof(D3D10RenderTargetViewDesc, format) == 0);
  assert(offsetof(D3D10RenderTargetViewDesc, viewDimension) == 4);
  assert(offsetof(D3D10RenderTargetViewDesc, mipSlice) == 8);
  assert(offsetof(D3D10ShaderResourceViewDesc, mipLevels) == 12);
  assert(sizeof(D3D10BlendDesc) == 68);
  assert(sizeof(D3D10DepthStencilDesc) == 52);
  assert(sizeof(D3D10RasterizerDesc) == 40);
  assert(sizeof(D3D10SamplerDesc) == 52);
  assert(offsetof(D3D10DepthStencilDesc, frontFailOp) == 20);
  assert(offsetof(D3D10DepthStencilDesc, backFailOp) == 36);
  assert(offsetof(D3D10SamplerDesc, borderColor) == 28);
  std::printf("ok guids/structs\n");
}

static void test_creation_validation() {
  using namespace ov;
  using namespace ov::abi10;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 16;
  desc.bufferDesc.height = 16;
  desc.bufferDesc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.sampleDesc.count = 1;
  desc.bufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  desc.bufferCount = 1;

  void *device = reinterpret_cast<void *>(1);
  assert(D3D10CreateDevice(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION + 1, &device) == E_INVALIDARG);
  assert(device == nullptr);
  assert(D3D10CreateDevice(nullptr, D3D10_DRIVER_TYPE_UNKNOWN, nullptr, 0,
                            D3D10_SDK_VERSION, &device) == S_OK);
  assert(device != nullptr);
  m<ULONG(OV_STDCALL*)(void *)>(device, 2)(device);
  device = nullptr;
  assert(D3D10CreateDevice(nullptr, 4, nullptr, 0, D3D10_SDK_VERSION, &device) ==
         DXGI_ERROR_UNSUPPORTED);
  assert(device == nullptr);
  assert(D3D10CreateDevice(nullptr, 1, nullptr, 1, D3D10_SDK_VERSION, &device) ==
         DXGI_ERROR_UNSUPPORTED);
  assert(device == nullptr);
  assert(D3D10CreateDevice(reinterpret_cast<void *>(1), 1, nullptr, 0, D3D10_SDK_VERSION, &device) ==
         DXGI_ERROR_UNSUPPORTED);
  assert(device == nullptr);

  void *swap = reinterpret_cast<void *>(1);
  device = reinterpret_cast<void *>(1);
  DXGI_SWAP_CHAIN_DESC invalid = desc;
  invalid.bufferCount = 2;
  assert(D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION,
                                       &invalid, &swap, &device) == DXGI_ERROR_UNSUPPORTED);
  assert(swap == nullptr && device == nullptr);

  invalid = desc;
  invalid.bufferDesc.width = 0;
  assert(D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION,
                                       &invalid, &swap, &device) == E_INVALIDARG);
  assert(swap == nullptr && device == nullptr);

  invalid = desc;
  invalid.bufferUsage = 0;
  assert(D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION,
                                       &invalid, &swap, &device) == E_INVALIDARG);
  assert(swap == nullptr && device == nullptr);
}

static void test_vtable_and_exports() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  HRESULT hr = D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION, &desc, &sc, &device);
  assert(hr == S_OK && device && sc);

  auto *dvt = *reinterpret_cast<Fn *const *>(device);
  auto *svt = *reinterpret_cast<Fn *const *>(sc);
  // IUnknown slots
  assert(dvt[0] && dvt[1] && dvt[2]);
  assert(svt[0] && svt[1] && svt[2]);
  // Key device slots
  assert(dvt[8] && dvt[9] && dvt[35] && dvt[36] && dvt[66] && dvt[67] && dvt[68] && dvt[71] && dvt[73] && dvt[76] && dvt[77] && dvt[83] && dvt[94]);
  // Swapchain slots
  assert(svt[8] && svt[9] && svt[12]);

  // QI
  using QI = HRESULT(OV_STDCALL*)(void*, const Guid&, void**);
  void *q = nullptr;
  assert(m<QI>(device,0)(device, IID_ID3D10Device, &q) == S_OK && q == device);
  m<ULONG(OV_STDCALL*)(void*)>(device,2)(device);
  q = nullptr;
  assert(m<QI>(sc,0)(sc, IID_IDXGISwapChain, &q) == S_OK && q == sc);
  m<ULONG(OV_STDCALL*)(void*)>(sc,2)(sc);

  // Unmangled exports
  assert(ovtest::hasExport("D3D10CreateDevice"));
  assert(ovtest::hasExport("D3D10CreateDeviceAndSwapChain"));
  assert(ovtest::hasExport("D3D10GetSwapChainPresentPath"));
  assert(std::strcmp(D3D10GetSwapChainPresentPath(nullptr), "error") == 0);

  m<ULONG(OV_STDCALL*)(void*)>(sc,2)(sc);
  m<ULONG(OV_STDCALL*)(void*)>(device,2)(device);
  std::printf("ok vtable/exports\n");
}

// Arity and return-kind expectations mirrored from the slot tables in src/d3d10.cpp.
struct SlotExpect { ov::u8 arity; char ret; };
static const SlotExpect kDeviceSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {3,'V'}, {3,'V'}, {1,'V'}, {3,'V'}, {1,'V'}, {3,'V'}, {2,'V'},
  {3,'V'}, {1,'V'}, {5,'V'}, {3,'V'}, {5,'V'}, {4,'V'}, {3,'V'}, {1,'V'}, {1,'V'}, {3,'V'},
  {3,'V'}, {2,'V'}, {3,'V'}, {3,'V'}, {3,'V'}, {3,'V'}, {2,'V'}, {3,'V'}, {0,'V'}, {1,'V'},
  {2,'V'}, {2,'V'}, {8,'V'}, {2,'V'}, {6,'V'}, {2,'V'}, {4,'V'}, {1,'V'}, {5,'V'}, {3,'V'},
  {3,'V'}, {1,'V'}, {3,'V'}, {1,'V'}, {3,'V'}, {1,'V'}, {5,'V'}, {3,'V'}, {3,'V'}, {1,'V'},
  {1,'V'}, {3,'V'}, {3,'V'}, {2,'V'}, {3,'V'}, {3,'V'}, {3,'V'}, {3,'V'}, {2,'V'}, {3,'V'},
  {1,'V'}, {2,'V'}, {2,'V'}, {0,'H'}, {1,'H'}, {0,'U'}, {3,'H'}, {3,'H'}, {2,'H'}, {0,'V'},
  {0,'V'}, {3,'H'}, {3,'H'}, {3,'H'}, {3,'H'}, {3,'H'}, {3,'H'}, {3,'H'}, {5,'H'}, {3,'H'},
  {3,'H'}, {6,'H'}, {3,'H'}, {2,'H'}, {2,'H'}, {2,'H'}, {2,'H'}, {2,'H'}, {2,'H'}, {2,'H'},
  {2,'H'}, {3,'H'}, {1,'V'}, {9,'H'}, {0,'U'}, {3,'H'}, {2,'V'}, {2,'V'},
};
static_assert(sizeof(kDeviceSlotExpect) / sizeof(kDeviceSlotExpect[0]) == 98);
static const SlotExpect kSwapChainSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {3,'H'}, {2,'H'}, {3,'H'}, {2,'H'}, {2,'H'}, {2,'H'}, {3,'H'},
  {2,'H'}, {2,'H'}, {1,'H'}, {5,'H'}, {1,'H'}, {1,'H'}, {1,'H'}, {1,'H'},
};
static const SlotExpect kTextureSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {1,'V'}, {3,'H'}, {3,'H'}, {2,'H'}, {1,'V'}, {1,'V'}, {0,'U'},
  {4,'H'}, {1,'V'}, {1,'V'},
};
static const SlotExpect kBufferSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {1,'V'}, {3,'H'}, {3,'H'}, {2,'H'}, {1,'V'}, {1,'V'}, {0,'U'},
  {3,'H'}, {0,'V'}, {1,'V'},
};
static const SlotExpect kViewSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {1,'V'}, {3,'H'}, {3,'H'}, {2,'H'}, {1,'V'}, {1,'V'},
};
static const SlotExpect kStateSlotExpect[] = {
  {2,'H'}, {0,'U'}, {0,'U'}, {1,'V'}, {3,'H'}, {3,'H'}, {2,'H'}, {1,'V'},
};

struct VTableSpec {
  const char *name;
  const Fn *vt;
  void *face;
  size_t count;
  const SlotExpect *expected;
  std::initializer_list<size_t> wired;
};

static bool isWired(const VTableSpec &spec, size_t slot) {
  for (size_t index : spec.wired)
    if (index == slot) return true;
  return false;
}

static ov::HRESULT callStub(void *fn, void *face, int arity, void *const *args) {
  using H0 = ov::HRESULT(OV_STDCALL*)(void*);
  using H1 = ov::HRESULT(OV_STDCALL*)(void*, void*);
  using H2 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*);
  using H3 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*);
  using H4 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*);
  using H5 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*, void*);
  using H6 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*, void*, void*);
  using H7 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*, void*, void*, void*);
  using H8 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*, void*, void*, void*, void*);
  using H9 = ov::HRESULT(OV_STDCALL*)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*);
  switch (arity) {
  case 0: return reinterpret_cast<H0>(fn)(face);
  case 1: return reinterpret_cast<H1>(fn)(face, args[0]);
  case 2: return reinterpret_cast<H2>(fn)(face, args[0], args[1]);
  case 3: return reinterpret_cast<H3>(fn)(face, args[0], args[1], args[2]);
  case 4: return reinterpret_cast<H4>(fn)(face, args[0], args[1], args[2], args[3]);
  case 5: return reinterpret_cast<H5>(fn)(face, args[0], args[1], args[2], args[3], args[4]);
  case 6: return reinterpret_cast<H6>(fn)(face, args[0], args[1], args[2], args[3], args[4], args[5]);
  case 7: return reinterpret_cast<H7>(fn)(face, args[0], args[1], args[2], args[3], args[4], args[5], args[6]);
  case 8: return reinterpret_cast<H8>(fn)(face, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
  case 9: return reinterpret_cast<H9>(fn)(face, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8]);
  default: assert(false); return 0;
  }
}

static void checkVtable(const VTableSpec &spec, void *face,
                        std::map<std::pair<int,char>, Fn> &shapeToFn,
                        std::map<Fn, std::pair<int,char>> &fnToShape,
                        std::vector<Fn> &stubs) {
  assert(spec.name != nullptr);
  assert(spec.vt[spec.count] == nullptr); // no entries beyond the documented slot count
  void *vtBefore = *reinterpret_cast<void**>(face);
  void *const sentinels[9] = {
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xa11ce)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xb0b1)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xc0de)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xdead)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xbeef)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x5eed)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0xfeed)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1234)),
    reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x9876)),
  };
  for (size_t i = 0; i < spec.count; ++i) {
    const Fn fn = spec.vt[i];
    assert(fn != nullptr);
    if (isWired(spec, i)) continue;
    const std::pair<int,char> shape{static_cast<int>(spec.expected[i].arity), spec.expected[i].ret};
    auto byShape = shapeToFn.find(shape);
    if (byShape != shapeToFn.end()) assert(byShape->second == fn);
    else { shapeToFn[shape] = fn; stubs.push_back(fn); }
    auto byFn = fnToShape.find(fn);
    if (byFn != fnToShape.end()) assert(byFn->second == shape);
    else fnToShape[fn] = shape;
    const ov::HRESULT result = callStub(reinterpret_cast<void*>(fn), face, shape.first, sentinels);
    if (shape.second == 'H') assert(result == ov::E_NOTIMPL);
    else if (shape.second == 'U') assert(result == 0);
  }
  assert(*reinterpret_cast<void**>(face) == vtBefore); // sentinels must not reach into the object
}

static void test_vtable_arity_and_stubs() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);

  D3D10_TEXTURE2D_DESC td{}; td.width=4; td.height=4; td.mipLevels=1; td.arraySize=1; td.format=28; td.sampleDesc.count=1; td.bindFlags=0x20;
  void *tex = nullptr;
  using CreateTex = HRESULT(OV_STDCALL*)(void*,const D3D10_TEXTURE2D_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateTex>(device,73)(device,&td,nullptr,&tex) == S_OK && tex);
  D3D10_BUFFER_DESC bd{}; bd.byteWidth=8; bd.usage=D3D10_USAGE_DEFAULT;
  void *buf = nullptr;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateBuf>(device,71)(device,&bd,nullptr,&buf) == S_OK && buf);
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr, *dsv = nullptr, *srv = nullptr;
  assert(m<CreateView>(device,76)(device,tex,nullptr,&rtv) == S_OK && rtv);
  assert(m<CreateView>(device,77)(device,tex,nullptr,&dsv) == S_OK && dsv);
  assert(m<CreateView>(device,75)(device,tex,nullptr,&srv) == S_OK && srv);
  using CreateState = HRESULT(OV_STDCALL*)(void*,const void*,void**);
  void *bs = nullptr, *dss = nullptr, *rss = nullptr, *ss = nullptr;
  assert(m<CreateState>(device,83)(device,nullptr,&bs) == S_OK && bs);
  assert(m<CreateState>(device,84)(device,nullptr,&dss) == S_OK && dss);
  assert(m<CreateState>(device,85)(device,nullptr,&rss) == S_OK && rss);
  assert(m<CreateState>(device,86)(device,nullptr,&ss) == S_OK && ss);

  const VTableSpec specs[] = {
    {"device",     *reinterpret_cast<Fn*const*>(device), device, 98, kDeviceSlotExpect,
     {0,1,2,6,8,9,11,12,13,18,24,25,26,29,30,31,35,36,63,66,67,68,69,70,71,73,75,76,77,78,79,82,83,84,85,86,94}},
    {"swapchain",  *reinterpret_cast<Fn*const*>(sc),     sc,     18, kSwapChainSlotExpect, {0,1,2,3,4,5,7,8,9,12,13}},
    {"texture2d",  *reinterpret_cast<Fn*const*>(tex),    tex,    13, kTextureSlotExpect,  {0,1,2,3,4,5,6,10,11,12}},
    {"buffer",     *reinterpret_cast<Fn*const*>(buf),    buf,    13, kBufferSlotExpect,   {0,1,2,3,4,5,6,10,11,12}},
    {"rtv",        *reinterpret_cast<Fn*const*>(rtv),    rtv,     9, kViewSlotExpect,     {0,1,2,3,4,5,6,7,8}},
    {"blendState", *reinterpret_cast<Fn*const*>(bs),     bs,      8, kStateSlotExpect,    {0,1,2,3,4,5,6,7}},
  };
  std::map<std::pair<int,char>, Fn> shapeToFn;
  std::map<Fn, std::pair<int,char>> fnToShape;
  std::vector<Fn> stubs;
  for (const VTableSpec &spec : specs) checkVtable(spec, spec.face, shapeToFn, fnToShape, stubs);
  for (const VTableSpec &spec : specs)
    for (size_t i = 0; i < spec.count; ++i)
      if (isWired(spec, i))
        for (Fn stub : stubs)
          assert(spec.vt[i] != stub); // implemented slots cannot alias an E_NOTIMPL/zero/void stub

  auto sameVt = [](void *a, void *b, size_t count) {
    auto *va = *reinterpret_cast<Fn*const*>(a);
    auto *vb = *reinterpret_cast<Fn*const*>(b);
    for (size_t i = 0; i < count; ++i) assert(va[i] == vb[i]);
  };
  sameVt(dsv, rtv, 9); sameVt(srv, rtv, 9);
  sameVt(dss, bs, 8); sameVt(rss, bs, 8); sameVt(ss, bs, 8);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(ss); rel(rss); rel(dss); rel(bs);
  rel(srv); rel(dsv); rel(rtv); rel(buf); rel(tex); rel(sc); rel(device);
  std::printf("ok vtable arity/stubs\n");
}

static void test_unimplemented_shader_creation_validation() {
  using namespace ov;
  using namespace ov::abi10;

  void *device = nullptr;
  assert(D3D10CreateDevice(nullptr, D3D10_DRIVER_TYPE_UNKNOWN, nullptr, 0,
                           D3D10_SDK_VERSION, &device) == S_OK);
  assert(device != nullptr);

  const u32 inputElement = 0;
  const u8 bytecode = 0;
  using CreateInputLayout =
      HRESULT(OV_STDCALL *)(void *, const void *, UINT, const void *, size_t, void **);
  const auto createInputLayout = m<CreateInputLayout>(device, 78);
  const void *elements = &inputElement;
  const void *code = &bytecode;
  void *output = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));

  // The handler clears caller storage before rejecting invalid arguments.
  assert(createInputLayout(device, nullptr, 1, code, 1, &output) == E_INVALIDARG);
  assert(output == nullptr);
  output = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
  assert(createInputLayout(device, elements, 0, code, 1, &output) == E_INVALIDARG);
  assert(output == nullptr);
  output = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
  assert(createInputLayout(device, elements, 1, nullptr, 1, &output) == E_INVALIDARG);
  assert(output == nullptr);
  output = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
  assert(createInputLayout(device, elements, 1, code, 0, &output) == E_INVALIDARG);
  assert(output == nullptr);
  assert(createInputLayout(device, elements, 1, code, 1, nullptr) == E_INVALIDARG);
  output = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
  assert(createInputLayout(device, elements, 1, code, 1, &output) == E_NOTIMPL);
  assert(output == nullptr);

  using CreateShader = HRESULT(OV_STDCALL *)(void *, const void *, size_t, void **);
  const auto checkShaderCreation = [&](size_t slot) {
    const auto createShader = m<CreateShader>(device, slot);
    void *shader = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
    assert(createShader(device, nullptr, 1, &shader) == E_INVALIDARG);
    assert(shader == nullptr);
    shader = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
    assert(createShader(device, code, 0, &shader) == E_INVALIDARG);
    assert(shader == nullptr);
    assert(createShader(device, code, 1, nullptr) == E_INVALIDARG);
    shader = reinterpret_cast<void *>(static_cast<std::uintptr_t>(1));
    assert(createShader(device, code, 1, &shader) == E_NOTIMPL);
    assert(shader == nullptr);
  };

  checkShaderCreation(79); // CreateVertexShader
  checkShaderCreation(82); // CreatePixelShader

  m<ULONG(OV_STDCALL *)(void *)>(device, 2)(device);
  std::printf("ok shader creation validation\n");
}

static void test_resource_lifecycle_and_state() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 4; desc.bufferDesc.height = 4; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);

  // Buffer create/map/unmap/release
  D3D10_BUFFER_DESC bd{}; bd.byteWidth = 64; bd.usage = D3D10_USAGE_DEFAULT;
  void *buf = nullptr;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateBuf>(device,71)(device,&bd,nullptr,&buf) == S_OK && buf);
  void *data = nullptr;
  using MapBuf = HRESULT(OV_STDCALL*)(void*,UINT,UINT,void**);
  using UnmapBuf = void(OV_STDCALL*)(void*);
  assert(m<MapBuf>(buf,10)(buf,0,0,&data) == S_OK && data);
  memset(data, 0xAB, 64);
  m<UnmapBuf>(buf,11)(buf);
  // Texture2D
  D3D10_TEXTURE2D_DESC td{}; td.width=4; td.height=4; td.mipLevels=1; td.arraySize=1; td.format=28; td.sampleDesc.count=1; td.bindFlags=0x20;
  void *tex = nullptr;
  using CreateTex = HRESULT(OV_STDCALL*)(void*,const D3D10_TEXTURE2D_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateTex>(device,73)(device,&td,nullptr,&tex) == S_OK && tex);
  D3D10_MAPPED_TEXTURE2D mt{};
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  assert(m<MapTex>(tex,10)(tex,0,0,0,&mt) == S_OK && mt.data);
  static_cast<u8*>(mt.data)[0] = 7;
  m<UnmapTex>(tex,11)(tex,0);

  // RTV/DSV/SRV creation with SDK-derived literal view descriptors.
  void *rtv=nullptr,*dsv=nullptr,*srv=nullptr;
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  D3D10RenderTargetViewDesc rtvd{}; rtvd.format=28; rtvd.viewDimension=4; rtvd.mipSlice=3;
  D3D10DepthStencilViewDesc dsvd{}; dsvd.format=40; dsvd.viewDimension=3; dsvd.mipSlice=5;
  D3D10ShaderResourceViewDesc srvd{}; srvd.format=28; srvd.viewDimension=4; srvd.mostDetailedMip=2; srvd.mipLevels=7;
  assert(m<CreateView>(device,76)(device,tex,&rtvd,&rtv) == S_OK && rtv);
  assert(m<CreateView>(device,77)(device,tex,&dsvd,&dsv) == S_OK && dsv);
  assert(m<CreateView>(device,75)(device,tex,&srvd,&srv) == S_OK && srv);

  // State objects with desc capture
  D3D10BlendDesc bdesc{}; bdesc.blendEnable[0]=1; bdesc.srcBlend=5; bdesc.destBlend=6; bdesc.renderTargetWriteMask[0]=0xF;
  D3D10DepthStencilDesc dsdesc{}; dsdesc.depthEnable=1; dsdesc.depthWriteMask=1;
  D3D10RasterizerDesc rsdesc{}; rsdesc.cullMode=3; rsdesc.fillMode=3;
  D3D10SamplerDesc sdesc{}; sdesc.filter=21; sdesc.addressU=1; sdesc.addressV=1; sdesc.addressW=1;
  void *bs=nullptr,*dss=nullptr,*rss=nullptr,*ss=nullptr;
  using CreateState = HRESULT(OV_STDCALL*)(void*,const void*,void**);
  assert(m<CreateState>(device,83)(device,&bdesc,&bs) == S_OK && bs);
  assert(m<CreateState>(device,84)(device,&dsdesc,&dss) == S_OK && dss);
  assert(m<CreateState>(device,85)(device,&rsdesc,&rss) == S_OK && rss);
  assert(m<CreateState>(device,86)(device,&sdesc,&ss) == S_OK && ss);

  // Descriptions and parent pointers round-trip through GetDesc/GetDevice/GetResource.
  D3D10_BUFFER_DESC gotBuf{};
  m<void(OV_STDCALL*)(void*,D3D10_BUFFER_DESC*)>(buf,12)(buf,&gotBuf);
  assert(gotBuf.byteWidth == 64 && gotBuf.usage == D3D10_USAGE_DEFAULT);
  D3D10_TEXTURE2D_DESC gotTex{};
  m<void(OV_STDCALL*)(void*,D3D10_TEXTURE2D_DESC*)>(tex,12)(tex,&gotTex);
  assert(gotTex.width == 4 && gotTex.height == 4 && gotTex.mipLevels == 1 && gotTex.arraySize == 1);
  assert(gotTex.format == 28 && gotTex.sampleDesc.count == 1 && gotTex.usage == D3D10_USAGE_DEFAULT);
  using GetDeviceFn = void(OV_STDCALL*)(void*,void**);
  auto checkParent = [&](void *object, size_t slot) {
    void *parent = nullptr;
    m<GetDeviceFn>(object,slot)(object,&parent);
    assert(parent == device);
    m<ULONG(OV_STDCALL*)(void*)>(parent,2)(parent);
  };
  checkParent(tex,3); checkParent(buf,3); checkParent(rtv,3); checkParent(bs,3);
  void *resource = nullptr;
  m<GetDeviceFn>(rtv,7)(rtv,&resource);
  assert(resource == tex);
  m<ULONG(OV_STDCALL*)(void*)>(resource,2)(resource);
  DXGI_SWAP_CHAIN_DESC gotSc{};
  using ScGetDesc = HRESULT(OV_STDCALL*)(void*,DXGI_SWAP_CHAIN_DESC*);
  assert(m<ScGetDesc>(sc,12)(sc,&gotSc) == S_OK);
  assert(gotSc.bufferDesc.width == 4 && gotSc.bufferDesc.height == 4 && gotSc.bufferDesc.format == 28);
  assert(gotSc.sampleDesc.count == 1 && gotSc.bufferCount == 1 && gotSc.bufferUsage == 0x20);
  void *scDevice = nullptr;
  using ScGetDevice = HRESULT(OV_STDCALL*)(void*,const Guid&,void**);
  assert(m<ScGetDevice>(sc,7)(sc,IID_ID3D10Device,&scDevice) == S_OK && scDevice == device);
  m<ULONG(OV_STDCALL*)(void*)>(scDevice,2)(scDevice);
  using GetViewDesc = void(OV_STDCALL*)(void*,void*);
  D3D10RenderTargetViewDesc gotRtv{};
  m<GetViewDesc>(rtv,8)(rtv,&gotRtv);
  assert(gotRtv.format == 28 && gotRtv.viewDimension == 4 && gotRtv.mipSlice == 3);
  D3D10DepthStencilViewDesc gotDsv{};
  m<GetViewDesc>(dsv,8)(dsv,&gotDsv);
  assert(gotDsv.format == 40 && gotDsv.viewDimension == 3 && gotDsv.mipSlice == 5);
  D3D10ShaderResourceViewDesc gotSrv{};
  m<GetViewDesc>(srv,8)(srv,&gotSrv);
  assert(gotSrv.format == 28 && gotSrv.viewDimension == 4 &&
         gotSrv.mostDetailedMip == 2 && gotSrv.mipLevels == 7);
  // Null creation desc reports the SDK Texture2D defaults for this 1-mip resource.
  void *rtvDefault=nullptr, *srvDefault=nullptr;
  assert(m<CreateView>(device,76)(device,tex,nullptr,&rtvDefault) == S_OK && rtvDefault);
  assert(m<CreateView>(device,75)(device,tex,nullptr,&srvDefault) == S_OK && srvDefault);
  D3D10RenderTargetViewDesc gotRtvDefault{};
  m<GetViewDesc>(rtvDefault,8)(rtvDefault,&gotRtvDefault);
  assert(gotRtvDefault.format == 28 && gotRtvDefault.viewDimension == 4 && gotRtvDefault.mipSlice == 0);
  D3D10ShaderResourceViewDesc gotSrvDefault{};
  m<GetViewDesc>(srvDefault,8)(srvDefault,&gotSrvDefault);
  assert(gotSrvDefault.format == 28 && gotSrvDefault.viewDimension == 4 &&
         gotSrvDefault.mostDetailedMip == 0 && gotSrvDefault.mipLevels == 1);

  using GetStateDesc = void(OV_STDCALL*)(void*,void*);
  D3D10BlendDesc gotB{};
  m<GetStateDesc>(bs,7)(bs,&gotB);
  assert(gotB.alphaToCoverage == 0 && gotB.blendEnable[0] == 1 && gotB.blendEnable[1] == 0);
  assert(gotB.srcBlend == 5 && gotB.destBlend == 6 && gotB.blendOp == 1);
  assert(gotB.srcBlendAlpha == 1 && gotB.destBlendAlpha == 0 && gotB.blendOpAlpha == 1);
  assert(gotB.renderTargetWriteMask[0] == 0x0f && gotB.renderTargetWriteMask[7] == 0x0f);
  D3D10DepthStencilDesc gotDS{};
  m<GetStateDesc>(dss,7)(dss,&gotDS);
  assert(gotDS.depthEnable == 1 && gotDS.depthWriteMask == 1 && gotDS.depthFunc == 2);
  assert(gotDS.stencilEnable == 0 && gotDS.stencilReadMask == 0xff && gotDS.stencilWriteMask == 0xff);
  assert(gotDS.frontFailOp == 1 && gotDS.frontFunc == 8 && gotDS.backPassOp == 1 && gotDS.backFunc == 8);
  D3D10RasterizerDesc gotRS{};
  m<GetStateDesc>(rss,7)(rss,&gotRS);
  assert(gotRS.fillMode == 3 && gotRS.cullMode == 3 && gotRS.frontCounterClockwise == 0);
  assert(gotRS.depthBias == 0 && gotRS.depthBiasClamp == 0.0f && gotRS.slopeScaledDepthBias == 0.0f);
  assert(gotRS.depthClipEnable == 1 && gotRS.scissorEnable == 0 &&
         gotRS.multisampleEnable == 0 && gotRS.antialiasedLineEnable == 0);
  D3D10SamplerDesc gotSampler{};
  m<GetStateDesc>(ss,7)(ss,&gotSampler);
  assert(gotSampler.filter == 21 && gotSampler.addressU == 1 && gotSampler.addressV == 1 && gotSampler.addressW == 1);
  assert(gotSampler.mipLODBias == 0.0f && gotSampler.maxAnisotropy == 1 && gotSampler.comparisonFunc == 1);
  assert(gotSampler.borderColor[0] == 0.0f && gotSampler.borderColor[3] == 0.0f);
  assert(gotSampler.minLOD == 0.0f && gotSampler.maxLOD == 3.402823466e+38f);

  // Bind state, then ClearState, then rebind - state capture/restore through backend is exercised by draw/clear.
  using SetBlend = void(OV_STDCALL*)(void*,void*,const float[4],UINT);
  using SetDS = void(OV_STDCALL*)(void*,void*,UINT);
  using SetRS = void(OV_STDCALL*)(void*,void*);
  float factor[4]={1,1,1,1};
  m<SetBlend>(device,25)(device,bs,factor,0xffffffffu);
  m<SetDS>(device,26)(device,dss,0);
  m<SetRS>(device,29)(device,rss);
  m<void(OV_STDCALL*)(void*)>(device,69)(device); // ClearState
  // Rebind after clear - should be fine (restore/capture smoke)
  m<SetBlend>(device,25)(device,bs,factor,0xffffffffu);
  m<SetDS>(device,26)(device,dss,0);
  m<SetRS>(device,29)(device,rss);

  // Release in reverse-ish order
  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(ss); rel(rss); rel(dss); rel(bs);
  rel(srvDefault); rel(rtvDefault);
  rel(srv); rel(dsv); rel(rtv);
  rel(tex); rel(buf);
  rel(sc); rel(device);
  std::printf("ok lifecycle/state\n");
}

static void test_offscreen_render_target_selection() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr;
  assert(D3D10CreateDevice(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION, &device) == S_OK);

  D3D10_TEXTURE2D_DESC textureDesc{};
  textureDesc.width = 16;
  textureDesc.height = 16;
  textureDesc.mipLevels = 1;
  textureDesc.arraySize = 1;
  textureDesc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
  textureDesc.sampleDesc = {1, 0};
  textureDesc.usage = D3D10_USAGE_DEFAULT;
  textureDesc.bindFlags = 0x20; // D3D10_BIND_RENDER_TARGET
  using CreateTexture = HRESULT(OV_STDCALL *)(void *, const D3D10_TEXTURE2D_DESC *,
                                               const D3D10_SUBRESOURCE_DATA *, void **);
  std::vector<u8> initialPixels(16 * 16 * 4);
  for (size_t i = 0; i < initialPixels.size(); i += 4) {
    initialPixels[i + 0] = 0x12;
    initialPixels[i + 1] = 0x34;
    initialPixels[i + 2] = 0x56;
    initialPixels[i + 3] = 0xff;
  }
  D3D10_SUBRESOURCE_DATA initialData{};
  initialData.sysMem = initialPixels.data();
  initialData.sysMemPitch = 16 * 4;

  void *textureA = nullptr;
  void *textureB = nullptr;
  assert(m<CreateTexture>(device, 73)(device, &textureDesc, &initialData, &textureA) == S_OK);
  assert(m<CreateTexture>(device, 73)(device, &textureDesc, nullptr, &textureB) == S_OK);

  using CreateView = HRESULT(OV_STDCALL *)(void *, void *, void *, void **);
  void *rtvA = nullptr;
  void *rtvB = nullptr;
  assert(m<CreateView>(device, 76)(device, textureA, nullptr, &rtvA) == S_OK);
  assert(m<CreateView>(device, 76)(device, textureB, nullptr, &rtvB) == S_OK);

  D3D10_VIEWPORT viewport{0, 0, 16, 16, 0.0f, 1.0f};
  m<void(OV_STDCALL *)(void *, UINT, const D3D10_VIEWPORT *)>(device, 30)(
      device, 1, &viewport);
  using OMSetTargets = void(OV_STDCALL *)(void *, UINT, void *const *, void *);
  using Clear = void(OV_STDCALL *)(void *, void *, const float *);
  using MapTexture = HRESULT(OV_STDCALL *)(void *, UINT, UINT, UINT, void *);
  using UnmapTexture = void(OV_STDCALL *)(void *, UINT);
  const float red[4] = {1, 0, 0, 1};
  const float blue[4] = {0, 0, 1, 1};

  // Initialized Texture2D render targets must expose their supplied contents
  // through Map(READ), even before the first clear or draw.
  D3D10_MAPPED_TEXTURE2D initialized{};
  assert(m<MapTexture>(textureA, 10)(textureA, 0, 1, 0, &initialized) == S_OK);
  const u8 *initialPixel = static_cast<const u8 *>(initialized.data) +
                           8 * initialized.rowPitch + 8 * 4;
  assert(initialPixel[0] == 0x12 && initialPixel[1] == 0x34 &&
         initialPixel[2] == 0x56 && initialPixel[3] == 0xff);
  m<UnmapTexture>(textureA, 11)(textureA, 0);

  void *targetA[] = {rtvA};
  m<OMSetTargets>(device, 24)(device, 1, targetA, nullptr);
  m<Clear>(device, 35)(device, rtvA, red);
  m<Clear>(device, 35)(device, rtvB, blue);

  auto pixelAtCenter = [&](void *texture, u8 *rgba) {
    D3D10_MAPPED_TEXTURE2D mapped{};
    assert(m<MapTexture>(texture, 10)(texture, 0, 1, 0, &mapped) == S_OK);
    const u8 *pixel = static_cast<const u8 *>(mapped.data) +
                      8 * mapped.rowPitch + 8 * 4;
    std::memcpy(rgba, pixel, 4);
    m<UnmapTexture>(texture, 11)(texture, 0);
  };
  u8 a[4]{};
  u8 b[4]{};
  pixelAtCenter(textureA, a);
  pixelAtCenter(textureB, b);
  assert(a[2] == 0xff && a[0] == 0); // A is red in BGRA memory.
  assert(b[0] == 0xff && b[2] == 0); // B is blue in BGRA memory.

  BackendVertex triangle[3]{};
  triangle[0].position = {-1, -1, 0, 1};
  triangle[1].position = {3, -1, 0, 1};
  triangle[2].position = {-1, 3, 0, 1};
  for (auto &vertex : triangle)
    vertex.diffuse = Color{0, 255, 0, 255};
  D3D10_BUFFER_DESC bufferDesc{};
  bufferDesc.byteWidth = sizeof(triangle);
  bufferDesc.usage = D3D10_USAGE_DEFAULT;
  D3D10_SUBRESOURCE_DATA initial{};
  initial.sysMem = triangle;
  initial.sysMemPitch = sizeof(triangle);
  void *vertexBuffer = nullptr;
  assert(m<HRESULT(OV_STDCALL *)(void *, const D3D10_BUFFER_DESC *,
                                  const D3D10_SUBRESOURCE_DATA *, void **)>(device, 71)(
             device, &bufferDesc, &initial, &vertexBuffer) == S_OK);
  void *buffers[] = {vertexBuffer};
  UINT stride = sizeof(BackendVertex);
  UINT offset = 0;
  m<void(OV_STDCALL *)(void *, UINT, UINT, void *const *, const UINT *, const UINT *)>(
      device, 12)(device, 0, 1, buffers, &stride, &offset);
  m<void(OV_STDCALL *)(void *, UINT)>(device, 18)(device, 4); // TRIANGLELIST
  using Draw = void(OV_STDCALL *)(void *, UINT, UINT);
  m<Draw>(device, 9)(device, 3, 0);
  pixelAtCenter(textureA, a);
  pixelAtCenter(textureB, b);
  assert(a[1] > 200 && a[0] < 50 && a[2] < 50); // Bound target A receives draw.
  assert(b[0] == 0xff && b[2] == 0);           // Unbound target B stays blue.

  void *targetB[] = {rtvB};
  m<OMSetTargets>(device, 24)(device, 1, targetB, nullptr);
  m<Draw>(device, 9)(device, 3, 0);
  pixelAtCenter(textureA, a);
  pixelAtCenter(textureB, b);
  assert(a[1] > 200 && a[0] < 50 && a[2] < 50); // Target A is unchanged.
  assert(b[1] > 200 && b[0] < 50 && b[2] < 50); // Bound target B receives draw.

  // With multiple distinct RTVs bound, shader outputs are unavailable; do not
  // silently draw only to RTV[0].
  void *bothTargets[] = {rtvA, rtvB};
  m<OMSetTargets>(device, 24)(device, 2, bothTargets, nullptr);
  m<Clear>(device, 35)(device, rtvA, red);
  m<Clear>(device, 35)(device, rtvB, blue);
  m<Draw>(device, 9)(device, 3, 0);
  pixelAtCenter(textureA, a);
  pixelAtCenter(textureB, b);
  assert(a[2] == 0xff && a[1] == 0);
  assert(b[0] == 0xff && b[1] == 0);

  m<void(OV_STDCALL *)(void *)>(device, 69)(device);
  auto release = [](void *object) {
    m<ULONG(OV_STDCALL *)(void *)>(object, 2)(object);
  };
  release(vertexBuffer);
  release(rtvA);
  release(rtvB);
  release(textureA);
  release(textureB);
  release(device);
}

static void test_draw_present_path() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 64; desc.bufferDesc.height = 64; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);

  // Backbuffer + RTV
  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr;
  assert(m<CreateView>(device,76)(device,bb,nullptr,&rtv) == S_OK);

  // Bind RTV
  using OMSetRT = void(OV_STDCALL*)(void*,UINT,void*const*,void*);
  void *rtvs[1] = {rtv};
  m<OMSetRT>(device,24)(device,1,rtvs,nullptr);

  // Viewport
  D3D10_VIEWPORT vp{0,0,64,64,0.0f,1.0f};
  using RSSetVP = void(OV_STDCALL*)(void*,UINT,const D3D10_VIEWPORT*);
  m<RSSetVP>(device,30)(device,1,&vp);

  // Clear via backend; the CPU mirror must show the clear before any present.
  float green[4] = {0,1,0,1};
  using ClearRTV = void(OV_STDCALL*)(void*,void*,const float*);
  m<ClearRTV>(device,35)(device,rtv,green);
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  D3D10_MAPPED_TEXTURE2D clearMap{};
  assert(m<MapTex>(bb,10)(bb,0,1,0,&clearMap) == S_OK && clearMap.data);
  const u8 *clearedPixel = static_cast<const u8*>(clearMap.data) + 32 * clearMap.rowPitch + 32 * 4;
  assert(clearedPixel[1] > 200 && clearedPixel[0] < 50 && clearedPixel[2] < 50); // BGRA green
  m<UnmapTex>(bb,11)(bb,0);

  // Draw a red triangle through backend
  BackendVertex verts[3]{};
  verts[0].position = {-1,-1,0,1}; verts[0].diffuse = Color{255,0,0,255};
  verts[1].position = { 3,-1,0,1}; verts[1].diffuse = Color{255,0,0,255};
  verts[2].position = {-1, 3,0,1}; verts[2].diffuse = Color{255,0,0,255};
  D3D10_BUFFER_DESC bd{}; bd.byteWidth = sizeof(verts); bd.usage = D3D10_USAGE_DEFAULT;
  D3D10_SUBRESOURCE_DATA init{}; init.sysMem = verts; init.sysMemPitch = bd.byteWidth;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  void *vb = nullptr;
  assert(m<CreateBuf>(device,71)(device,&bd,&init,&vb) == S_OK);
  using IASetVB = void(OV_STDCALL*)(void*,UINT,UINT,void*const*,const UINT*,const UINT*);
  void *vbs[1]={vb}; UINT strides[1]={sizeof(BackendVertex)}; UINT offs[1]={0};
  m<IASetVB>(device,12)(device,0,1,vbs,strides,offs);
  using IASetTopo = void(OV_STDCALL*)(void*,UINT);
  m<IASetTopo>(device,18)(device,4); // TRIANGLELIST
  using Draw = void(OV_STDCALL*)(void*,UINT,UINT);
  m<Draw>(device,9)(device,3,0);

  using ResizeBuffers = HRESULT(OV_STDCALL*)(void*, UINT, UINT, UINT, u32, UINT);
  assert(m<ResizeBuffers>(sc,13)(sc,1,32,24,0,0) == DXGI_ERROR_INVALID_CALL);
  assert(m<ResizeBuffers>(sc,13)(sc,1,32,24,0,0x2) == DXGI_ERROR_UNSUPPORTED);
  assert(m<ResizeBuffers>(sc,13)(sc,1,8193,24,0,0) == E_INVALIDARG);

  D3D10_MAPPED_TEXTURE2D prePresent{};
  assert(m<MapTex>(bb,10)(bb,0,1,0,&prePresent) == S_OK && prePresent.data);
  const u8 *prePx = static_cast<const u8 *>(prePresent.data) +
                    32 * prePresent.rowPitch + 32 * 4;
  assert(prePx[2] > 200 && prePx[1] < 50 && prePx[0] < 50);
  m<UnmapTex>(bb,11)(bb,0);

  // Present exchanges the backbuffer with the previous front image.
  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);

  // Present path is labeled by the selected backend, not by an unprovable hardware claim.
  using GetPath = const char*(OV_STDCALL*)(void*);
  GetPath getPath = &D3D10GetSwapChainPresentPath;
  assert(getPath);
  const char *path = getPath(sc);
  assert(path && (std::strcmp(path, "software-fallback") == 0 ||
                  std::strcmp(path, "backend:vulkan") == 0));

  // CPU-mirror readback after Present. Explicit software targets now contain
  // the previous front image; injected legacy backends keep their legacy mirror path.
  D3D10_MAPPED_TEXTURE2D mt{};
  const bool softwarePath = std::strcmp(path, "software-fallback") == 0;
  if (m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data) {
    const u8 *px = static_cast<const u8*>(mt.data) + 32 * mt.rowPitch + 32 * 4;
    if (softwarePath) {
      assert(px[0] < 50 && px[1] < 50 && px[2] < 50); // previous front image
    } else {
      assert(px[1] > 200); // green from ClearRenderTargetView's CPU mirror
      assert(px[2] < 50);  // no backend draw pixels copied without a CPU front surface
      assert(px[0] < 50);
      std::fprintf(stderr,
                   "skip d3d10 Vulkan pixel validation: backend exposes no CPU front surface; "
                   "no hardware-GPU or WSI claim\n");
    }
    m<UnmapTex>(bb,11)(bb,0);
  } else {
    assert(!softwarePath);
    std::fprintf(stderr, "skip d3d10 draw/present pixel readback: Map(READ) unavailable\n");
  }

  // Unbind and release all external backbuffer/view references before resizing.
  m<void(OV_STDCALL*)(void*)>(device,69)(device);
  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(rtv);
  rel(bb);
  assert(m<ResizeBuffers>(sc,13)(sc,1,32,24,0,0) == S_OK);
  DXGI_SWAP_CHAIN_DESC resized{};
  assert(m<HRESULT(OV_STDCALL*)(void*,DXGI_SWAP_CHAIN_DESC*)>(sc,12)(sc,&resized) == S_OK);
  assert(resized.bufferDesc.width == 32 && resized.bufferDesc.height == 24);
  void *resizedBackBuffer = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&resizedBackBuffer) == S_OK);
  D3D10_TEXTURE2D_DESC resizedDesc{};
  m<void(OV_STDCALL*)(void*,D3D10_TEXTURE2D_DESC*)>(resizedBackBuffer,12)(
      resizedBackBuffer,&resizedDesc);
  assert(resizedDesc.width == 32 && resizedDesc.height == 24);
  D3D10_MAPPED_TEXTURE2D resizedMap{};
  assert(m<MapTex>(resizedBackBuffer,10)(resizedBackBuffer,0,1,0,&resizedMap) == S_OK);
  assert(resizedMap.rowPitch == 32u * 4u);
  m<UnmapTex>(resizedBackBuffer,11)(resizedBackBuffer,0);
  rel(resizedBackBuffer);
  rel(vb); rel(sc); rel(device);
  std::printf("ok draw/present/resize\n");
}

static void test_injected_present_mirror_pixels() {
  using namespace ov;
  using namespace ov::abi10;
  g_injected = nullptr;
  ov::d3d10::setBackendFactoryForTests(&mirroredFactory);

  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);
  assert(g_injected && g_injected->kindValue == ov::BackendKind::Software);
  assert(g_injected->desc.width == 8 && g_injected->desc.height == 8);

  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  D3D10_MAPPED_TEXTURE2D mt{};
  assert(m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data);
  auto blue = [&]() { return static_cast<const u8*>(mt.data) + 4 * mt.rowPitch + 4 * 4; };
  assert(blue()[0] < 50); // no backend mirror before Present
  m<UnmapTex>(bb,11)(bb,0);

  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,DXGI_PRESENT_TEST) == S_OK);
  assert(m<Present>(sc,8)(sc,4,DXGI_PRESENT_TEST) == S_OK);
  assert(g_injected->presentCalls == 0); // TEST must not advance or present the image
  assert(m<Present>(sc,8)(sc,1,0) == DXGI_ERROR_UNSUPPORTED);
  assert(m<Present>(sc,8)(sc,5,0) == DXGI_ERROR_INVALID_CALL);
  assert(m<Present>(sc,8)(sc,0,0x8) == DXGI_ERROR_UNSUPPORTED);
  assert(g_injected->presentCalls == 0);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);
  assert(g_injected->presentCalls == 1);
  assert(m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data);
  assert(blue()[0] > 200); // B in BGRA bytes copied from the injected front surface
  assert(blue()[1] < 50);
  assert(blue()[2] < 50);
  m<UnmapTex>(bb,11)(bb,0);

  using GetPath = const char*(OV_STDCALL*)(void*);
  GetPath getPath = &D3D10GetSwapChainPresentPath;
  assert(getPath && std::strcmp(getPath(sc), "software-fallback") == 0);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(bb); rel(sc); rel(device);
  ov::d3d10::setBackendFactoryForTests(nullptr);
  g_injected = nullptr;
  std::printf("ok injected mirror pixels\n");
}

static void test_injected_vulkan_mirror_pixels() {
  using namespace ov;
  using namespace ov::abi10;
  g_injected = nullptr;
  ov::d3d10::setBackendFactoryForTests(&mirroredVulkanFactory);

  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);
  assert(g_injected && g_injected->kindValue == BackendKind::Vulkan);

  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  D3D10_MAPPED_TEXTURE2D mt{};
  assert(m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data);
  auto blue = [&]() { return static_cast<const u8*>(mt.data) + 4 * mt.rowPitch + 4 * 4; };
  assert(blue()[0] < 50); // no backend mirror before Present
  m<UnmapTex>(bb,11)(bb,0);

  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);
  assert(g_injected->presentCalls == 1);
  assert(m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data);
  assert(blue()[0] > 200); // backend-owned present still copies an exposed CPU mirror
  assert(blue()[1] < 50 && blue()[2] < 50);
  m<UnmapTex>(bb,11)(bb,0);

  using GetPath = const char*(OV_STDCALL*)(void*);
  GetPath getPath = &D3D10GetSwapChainPresentPath;
  assert(getPath && std::strcmp(getPath(sc), "backend:vulkan") == 0);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(bb); rel(sc); rel(device);
  ov::d3d10::setBackendFactoryForTests(nullptr);
  g_injected = nullptr;
  std::printf("ok injected vulkan mirror pixels\n");
}

static void test_clear_depth_keeps_color() {
  using namespace ov;
  using namespace ov::abi10;
  g_injected = nullptr;
  ov::d3d10::setBackendFactoryForTests(&mirroredFactory);

  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);
  assert(g_injected && g_injected->kindValue == BackendKind::Software);

  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr, *dsv = nullptr;
  assert(m<CreateView>(device,76)(device,bb,nullptr,&rtv) == S_OK && rtv);
  assert(m<CreateView>(device,77)(device,bb,nullptr,&dsv) == S_OK && dsv);
  using OMSetRT = void(OV_STDCALL*)(void*,UINT,void*const*,void*);
  void *rtvs[1] = {rtv};
  m<OMSetRT>(device,24)(device,1,rtvs,dsv);

  float greenRGBA[4] = {0,1,0,1};
  using ClearRTV = void(OV_STDCALL*)(void*,void*,const float*);
  m<ClearRTV>(device,35)(device,rtv,greenRGBA);
  using ClearDSV = void(OV_STDCALL*)(void*,void*,UINT,float,u8);
  m<ClearDSV>(device,36)(device,dsv,D3D10_CLEAR_DEPTH,0.25f,0);

  // A depth clear must not submit another color clear to the backend.
  assert(g_injected->clears.size() == 1);
  const Color &clearColor = g_injected->clears[0];
  assert(clearColor.r == 0 && clearColor.g == 255 && clearColor.b == 0 && clearColor.a == 255);

  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  D3D10_MAPPED_TEXTURE2D mt{};
  auto expectGreen = [&]() {
    assert(m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data);
    const u8 *px = static_cast<const u8*>(mt.data) + 4 * mt.rowPitch + 4 * 4;
    assert(px[1] > 200 && px[0] < 50 && px[2] < 50); // BGRA green
    m<UnmapTex>(bb,11)(bb,0);
  };
  expectGreen();

  // Keep the injected front surface green so the presented surface is checked too.
  g_injected->mirror.clear(Color{0,255,0,255});
  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);
  expectGreen();
  const Surface *front = g_injected->frontSurface();
  assert(front && front->valid());
  const Color frontPixel = front->get(4,4);
  assert(frontPixel.r == 0 && frontPixel.g > 200 && frontPixel.b == 0);
  assert(std::strcmp(D3D10GetSwapChainPresentPath(sc), "software-fallback") == 0);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(dsv); rel(rtv); rel(bb); rel(sc); rel(device);
  ov::d3d10::setBackendFactoryForTests(nullptr);
  g_injected = nullptr;
  std::printf("ok clear depth keeps color\n");
}

static void test_injected_vulkan_present() {
  using namespace ov;
  using namespace ov::abi10;
  g_injected = nullptr;
  ov::d3d10::setBackendFactoryForTests(&injectedFactory);

  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 16; desc.bufferDesc.height = 16; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);
  assert(g_injected != nullptr);
  assert(g_injected->initializeCalls >= 1);
  assert(g_injected->desc.width == 16 && g_injected->desc.height == 16);

  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr;
  assert(m<CreateView>(device,76)(device,bb,nullptr,&rtv) == S_OK && rtv);
  using OMSetRT = void(OV_STDCALL*)(void*,UINT,void*const*,void*);
  void *rtvs[1] = {rtv};
  m<OMSetRT>(device,24)(device,1,rtvs,nullptr);

  // saveState/restoreState round-trip: no D3D10 state set yet, so backend defaults must be preserved.
  float green[4] = {0,1,0,1};
  using ClearRTV = void(OV_STDCALL*)(void*,void*,const float*);
  m<ClearRTV>(device,35)(device,rtv,green);
  assert(g_injected->saveCalls >= 1 && g_injected->restoreCalls >= 1);
  assert(g_injected->clearCalls == 1);
  assert(g_injected->clears[0].r == 0 && g_injected->clears[0].g == 255 &&
         g_injected->clears[0].b == 0 && g_injected->clears[0].a == 255);
  assert(g_injected->lastClearDepth == 1.0f);
  // saveState's viewport is replaced by the bound RTV size, but other backend defaults survive.
  assert(g_injected->restored.viewport.left == 0 && g_injected->restored.viewport.top == 0);
  assert(g_injected->restored.viewport.right == 16 && g_injected->restored.viewport.bottom == 16);
  assert(g_injected->restored.scissor.left == 0 && g_injected->restored.scissor.top == 0);
  assert(g_injected->restored.scissor.right == 16 && g_injected->restored.scissor.bottom == 16);
  assert(g_injected->restored.alphaTest == 17);
  assert(!g_injected->restored.depthTest && !g_injected->restored.depthWrite);
  assert(g_injected->restored.blend == ov::BlendMode::None);
  assert(g_injected->restored.cull == ov::CullMode::None);

  // Bind D3D10 state and verify the translated state reaches the injected backend on Draw.
  D3D10BlendDesc bdesc{}; bdesc.blendEnable[0]=1; bdesc.srcBlend=1; bdesc.destBlend=1;
  D3D10DepthStencilDesc dsdesc{}; dsdesc.depthEnable=1; dsdesc.depthWriteMask=1;
  D3D10RasterizerDesc rsdesc{}; rsdesc.cullMode=2; rsdesc.scissorEnable=1;
  D3D10SamplerDesc ssdesc{}; ssdesc.filter=21; ssdesc.addressU=1;
  void *bs=nullptr,*dss=nullptr,*rss=nullptr,*ss=nullptr;
  using CreateState = HRESULT(OV_STDCALL*)(void*,const void*,void**);
  assert(m<CreateState>(device,83)(device,&bdesc,&bs) == S_OK && bs);
  assert(m<CreateState>(device,84)(device,&dsdesc,&dss) == S_OK && dss);
  assert(m<CreateState>(device,85)(device,&rsdesc,&rss) == S_OK && rss);
  assert(m<CreateState>(device,86)(device,&ssdesc,&ss) == S_OK && ss);
  using SetBlend = void(OV_STDCALL*)(void*,void*,const float[4],UINT);
  using SetDS = void(OV_STDCALL*)(void*,void*,UINT);
  using SetRS = void(OV_STDCALL*)(void*,void*);
  m<SetBlend>(device,25)(device,bs,green,0xffffffffu);
  m<SetDS>(device,26)(device,dss,0);
  m<SetRS>(device,29)(device,rss);
  void *samplers[1] = {ss};
  m<void(OV_STDCALL*)(void*,UINT,UINT,void*const*)>(device,6)(device,0,1,samplers);
  D3D10_VIEWPORT vp{2,3,10,11,0.0f,1.0f};
  using RSSetVP = void(OV_STDCALL*)(void*,UINT,const D3D10_VIEWPORT*);
  m<RSSetVP>(device,30)(device,1,&vp);
  using RSSetScissor = void(OV_STDCALL*)(void*,UINT,const i32*);
  const i32 scissor[4] = {3,4,9,10};
  m<RSSetScissor>(device,31)(device,1,scissor);

  BackendVertex verts[3]{};
  verts[0].position={-1,-1,0,1}; verts[0].diffuse=Color{255,0,0,255};
  verts[1].position={ 3,-1,0,1}; verts[1].diffuse=Color{255,0,0,255};
  verts[2].position={-1, 3,0,1}; verts[2].diffuse=Color{255,0,0,255};
  D3D10_BUFFER_DESC bd{}; bd.byteWidth=sizeof(verts); bd.usage=D3D10_USAGE_DEFAULT;
  D3D10_SUBRESOURCE_DATA init{}; init.sysMem=verts; init.sysMemPitch=bd.byteWidth;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  void *vb=nullptr;
  assert(m<CreateBuf>(device,71)(device,&bd,&init,&vb) == S_OK && vb);
  using IASetVB = void(OV_STDCALL*)(void*,UINT,UINT,void*const*,const UINT*,const UINT*);
  void *vbs[1]={vb}; UINT strides[1]={sizeof(BackendVertex)}; UINT offs[1]={0};
  m<IASetVB>(device,12)(device,0,1,vbs,strides,offs);
  using IASetTopo = void(OV_STDCALL*)(void*,UINT);
  m<IASetTopo>(device,18)(device,4);
  using Draw = void(OV_STDCALL*)(void*,UINT,UINT);
  m<Draw>(device,9)(device,3,0);

  assert(g_injected->draws.size() == 1);
  const auto &draw = g_injected->draws[0];
  assert(draw.primitive == ov::BackendPrimitive::TriangleList);
  assert(draw.vertices.size() == 3 && draw.vertexBuffer == 0 && draw.indices.empty());
  assert(draw.vertices[0].position.x == -1.0f && draw.vertices[2].position.y == 3.0f);
  assert(draw.vertices[1].diffuse.r == 255 && draw.vertices[1].diffuse.g == 0);
  assert(g_injected->restored.viewport.left == 2 && g_injected->restored.viewport.top == 3);
  assert(g_injected->restored.viewport.right == 10 && g_injected->restored.viewport.bottom == 11);
  assert(g_injected->restored.scissor.left == 3 && g_injected->restored.scissor.top == 4);
  assert(g_injected->restored.scissor.right == 6 && g_injected->restored.scissor.bottom == 6);
  assert(g_injected->restored.cull == ov::CullMode::CounterClockwise);
  assert(g_injected->restored.blend == ov::BlendMode::Additive);
  assert(g_injected->restored.depthTest && g_injected->restored.depthWrite);
  assert(g_injected->restored.filter == ov::TextureFilter::Bilinear);
  assert(g_injected->restored.wrap == ov::WrapMode::Repeat);
  assert(g_injected->restored.texture == 0);

  // DrawIndexed must route through the same backend with decoded u16 indices.
  const u16 indices[3] = {2,0,1};
  D3D10_BUFFER_DESC ibd{}; ibd.byteWidth=sizeof(indices); ibd.usage=D3D10_USAGE_DEFAULT;
  D3D10_SUBRESOURCE_DATA iinit{}; iinit.sysMem=indices; iinit.sysMemPitch=sizeof(indices);
  void *ib=nullptr;
  assert(m<CreateBuf>(device,71)(device,&ibd,&iinit,&ib) == S_OK && ib);
  using IASetIndexBuffer = void(OV_STDCALL*)(void*,void*,u32,UINT);
  m<IASetIndexBuffer>(device,13)(device,ib,57,0); // DXGI_FORMAT_R16_UINT
  using DrawIndexed = void(OV_STDCALL*)(void*,UINT,UINT,i32);
  m<DrawIndexed>(device,8)(device,3,0,0);
  assert(g_injected->draws.size() == 2);
  assert(g_injected->draws[1].primitive == ov::BackendPrimitive::TriangleList);
  assert(g_injected->draws[1].indices.size() == 3);
  assert(g_injected->draws[1].indices[0] == 2 && g_injected->draws[1].indices[1] == 0 &&
         g_injected->draws[1].indices[2] == 1);
  assert(g_injected->draws[1].vertices.size() == 3);

  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);
  assert(g_injected->presentCalls == 1);
  assert(g_injected->frontSurface() == nullptr); // no CPU mirror on the injected Vulkan path

  using GetPath = const char*(OV_STDCALL*)(void*);
  GetPath getPath = &D3D10GetSwapChainPresentPath;
  assert(getPath);
  const char *path = getPath(sc);
  assert(path && std::strcmp(path, "backend:vulkan") == 0);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(ss); rel(ib); rel(vb); rel(rss); rel(dss); rel(bs); rel(rtv); rel(bb); rel(sc); rel(device);

  ov::d3d10::setBackendFactoryForTests(nullptr);
  g_injected = nullptr;
  std::printf("ok injected vulkan present/draw/state\n");
}

static void test_private_data() {
  using namespace ov;
  using namespace ov::abi10;
  if (std::getenv("VK_ICD_FILENAMES") || std::getenv("VK_DRIVER_FILES")) {
    std::printf("skip private data: VK_ICD_FILENAMES/VK_DRIVER_FILES set in env\\n");
    return;
  }
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.bufferDesc.width=8; sd.bufferDesc.height=8; sd.bufferDesc.format=28;
  sd.bufferDesc.refreshRate={60,1}; sd.sampleDesc={1,0}; sd.bufferUsage=0x20;
  sd.bufferCount=1; sd.windowed=1; sd.swapEffect=0;
  void *sc=nullptr, *device=nullptr;
  HRESULT hr = D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&sd,&sc,&device);
  if (hr != S_OK) { std::printf("skip private data: device creation failed hr=0x%08x\\n", (unsigned)hr); return; }

  // SDK-literal GUID constants (field-by-field, not from source tables).
  constexpr Guid kGuidA = {0x01020304u, 0x0506u, 0x0708u, {0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f,0x10}};
  constexpr Guid kGuidB = {0x11121314u, 0x1516u, 0x1718u, {0x19,0x1a,0x1b,0x1c,0x1d,0x1e,0x1f,0x20}};
  constexpr Guid kGuidAbsent = {0xdeadbeefu, 0x1234u, 0x5678u, {0x9a,0xbc,0xde,0xf0,0x00,0x11,0x22,0x33}};

  using SetPD = HRESULT(OV_STDCALL*)(void*,const Guid&,UINT,const void*);
  using GetPD = HRESULT(OV_STDCALL*)(void*,const Guid&,UINT*,void*);
  using SetPDI = HRESULT(OV_STDCALL*)(void*,const Guid&,const void*);

  // Minimal IUnknown for interface refcount tests.
  struct FakeUnk {
    void **vtbl; ULONG refs;
    static HRESULT OV_STDCALL QI(void*,const Guid&,void** out){ if(out)*out=nullptr; return E_NOINTERFACE; }
    static ULONG OV_STDCALL AddRef(void* p){ return ++static_cast<FakeUnk*>(p)->refs; }
    static ULONG OV_STDCALL Release(void* p){ return --static_cast<FakeUnk*>(p)->refs; }
  };
  void *fakeVtbl[3] = {reinterpret_cast<void*>(&FakeUnk::QI), reinterpret_cast<void*>(&FakeUnk::AddRef), reinterpret_cast<void*>(&FakeUnk::Release)};
  FakeUnk fake{fakeVtbl, 1};

  auto checkObject = [&](void* obj, size_t setSlot, size_t getSlot, size_t setIfSlot, const char* name) {
    // Absent GUID
    UINT sz = 0;
    HRESULT got = m<GetPD>(obj,getSlot)(obj,kGuidAbsent,&sz,nullptr);
    assert(got == E_FAIL || got == E_NOINTERFACE);
    // Null pDataSize
    assert(m<GetPD>(obj,getSlot)(obj,kGuidA,nullptr,nullptr) == E_INVALIDARG);

    // Round-trip binary data
    const u8 payload[6] = {0,1,2,255,128,7};
    assert(m<SetPD>(obj,setSlot)(obj,kGuidA,sizeof(payload),payload) == S_OK);
    sz = 0;
    assert(m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,nullptr) == S_OK);
    assert(sz == sizeof(payload));
    u8 out[6] = {};
    sz = sizeof(out);
    assert(m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,out) == S_OK);
    assert(sz == sizeof(payload));
    assert(std::memcmp(out, payload, sizeof(payload)) == 0);

    // Out-size too small
    sz = 2;
    u8 small[2] = {};
    HRESULT smallHr = m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,small);
    assert(smallHr == E_INVALIDARG);
    assert(sz == sizeof(payload));

    // Overwrite with different size
    const u8 payload2[3] = {9,8,7};
    assert(m<SetPD>(obj,setSlot)(obj,kGuidA,sizeof(payload2),payload2) == S_OK);
    u8 out2[3] = {}; sz = sizeof(out2);
    assert(m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,out2) == S_OK && sz == 3);
    assert(std::memcmp(out2, payload2, 3) == 0);

    // SetPrivateData null clears (size must be 0)
    assert(m<SetPD>(obj,setSlot)(obj,kGuidA,0,nullptr) == S_OK);
    sz = 0;
    HRESULT gotCleared = m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,nullptr);
    assert(gotCleared == E_FAIL || gotCleared == E_NOINTERFACE);

    // Invalid null-data/size combos
    assert(m<SetPD>(obj,setSlot)(obj,kGuidB,1,nullptr) == E_INVALIDARG);
    assert(m<SetPD>(obj,setSlot)(obj,kGuidB,0,(const void*)payload) == E_INVALIDARG);

    // Large data
    std::vector<u8> big(4096);
    for (size_t i=0;i<big.size();++i) big[i] = static_cast<u8>(i*31 + 7);
    assert(m<SetPD>(obj,setSlot)(obj,kGuidB,(UINT)big.size(),big.data()) == S_OK);
    sz = 0; assert(m<GetPD>(obj,getSlot)(obj,kGuidB,&sz,nullptr) == S_OK && sz == big.size());
    std::vector<u8> bigOut(big.size());
    sz = (UINT)bigOut.size();
    assert(m<GetPD>(obj,getSlot)(obj,kGuidB,&sz,bigOut.data()) == S_OK && sz == big.size());
    assert(bigOut == big);

    // Interface refcount behavior
    ULONG refsBefore = fake.refs;
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,&fake) == S_OK);
    assert(fake.refs == refsBefore + 1);
    // Replacing interface with same guid releases old
    FakeUnk fake2{fakeVtbl, 1};
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,&fake2) == S_OK);
    assert(fake.refs == refsBefore);
    assert(fake2.refs == 2);
    // Clearing interface with null releases
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,nullptr) == S_OK);
    assert(fake2.refs == 1);
    // Storing interface then overwriting with binary data releases interface
    FakeUnk fake3{fakeVtbl, 1};
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,&fake3) == S_OK);
    assert(fake3.refs == 2);
    assert(m<SetPD>(obj,setSlot)(obj,kGuidA,sizeof(payload),payload) == S_OK);
    assert(fake3.refs == 1);
    // Storing binary data then overwriting with interface frees data and AddRefs
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,&fake3) == S_OK);
    assert(fake3.refs == 2);
    sz = 0; // interface-stored: GetPrivateData should not succeed as raw bytes
    HRESULT ifGet = m<GetPD>(obj,getSlot)(obj,kGuidA,&sz,nullptr);
    assert(ifGet == E_FAIL || ifGet == E_INVALIDARG || ifGet == E_NOINTERFACE);
    // cleanup
    assert(m<SetPDI>(obj,setIfSlot)(obj,kGuidA,nullptr) == S_OK);
    assert(fake3.refs == 1);
    assert(m<SetPD>(obj,setSlot)(obj,kGuidB,0,nullptr) == S_OK);
    std::printf("ok private data %s\\n", name);
  };

  // Device: ID3D10Device slots 66=GetPrivateData,67=SetPrivateData,68=SetPrivateDataInterface
  checkObject(device, 67, 66, 68, "device");

  // SwapChain: IDXGIObject slots 3=SetPrivateData,4=SetPrivateDataInterface,5=GetPrivateData
  checkObject(sc, 3, 5, 4, "swapchain");

  // Texture2D + views + states
  D3D10_TEXTURE2D_DESC td{}; td.width=4; td.height=4; td.mipLevels=1; td.arraySize=1; td.format=28; td.sampleDesc={1,0}; td.usage=0; td.bindFlags=0x28;
  void *tex=nullptr;
  assert(m<HRESULT(OV_STDCALL*)(void*,const D3D10_TEXTURE2D_DESC*,const void*,void**)>(device,73)(device,&td,nullptr,&tex)==S_OK && tex);
  // Texture2D: DeviceChild slots 4=GetPrivateData,5=SetPrivateData,6=SetPrivateDataInterface
  checkObject(tex, 5, 4, 6, "texture2d");

  D3D10_BUFFER_DESC bd{}; bd.byteWidth=64; bd.usage=0; bd.bindFlags=1;
  void *buf=nullptr;
  assert(m<HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const void*,void**)>(device,71)(device,&bd,nullptr,&buf)==S_OK && buf);
  checkObject(buf, 5, 4, 6, "buffer");

  void *rtv=nullptr,*dsv=nullptr,*srv=nullptr;
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  assert(m<CreateView>(device,76)(device,tex,nullptr,&rtv)==S_OK && rtv);
  assert(m<CreateView>(device,77)(device,tex,nullptr,&dsv)==S_OK && dsv);
  assert(m<CreateView>(device,75)(device,tex,nullptr,&srv)==S_OK && srv);
  checkObject(rtv, 5, 4, 6, "rtv");
  checkObject(dsv, 5, 4, 6, "dsv");
  checkObject(srv, 5, 4, 6, "srv");

  D3D10BlendDesc bdesc{}; void *bs=nullptr;
  D3D10DepthStencilDesc dsdesc{}; void *dss=nullptr;
  D3D10RasterizerDesc rsdesc{}; rsdesc.cullMode=1; void *rss=nullptr;
  D3D10SamplerDesc ssdesc{}; void *sampler=nullptr;
  assert(m<HRESULT(OV_STDCALL*)(void*,const void*,void**)>(device,83)(device,&bdesc,&bs)==S_OK && bs);
  assert(m<HRESULT(OV_STDCALL*)(void*,const void*,void**)>(device,84)(device,&dsdesc,&dss)==S_OK && dss);
  assert(m<HRESULT(OV_STDCALL*)(void*,const void*,void**)>(device,85)(device,&rsdesc,&rss)==S_OK && rss);
  assert(m<HRESULT(OV_STDCALL*)(void*,const void*,void**)>(device,86)(device,&ssdesc,&sampler)==S_OK && sampler);
  checkObject(bs, 5, 4, 6, "blendState");
  checkObject(dss, 5, 4, 6, "depthStencilState");
  checkObject(rss, 5, 4, 6, "rasterizerState");
  checkObject(sampler, 5, 4, 6, "samplerState");

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(sampler); rel(rss); rel(dss); rel(bs);
  rel(srv); rel(dsv); rel(rtv);
  rel(buf); rel(tex);
  rel(sc); rel(device);
  std::printf("ok private data\\n");
}

void test_device_lifetime_before_children() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC sd{}; sd.bufferDesc.width = 4; sd.bufferDesc.height = 4; sd.bufferDesc.format = 28; sd.bufferDesc.refreshRate = {60,1}; sd.sampleDesc = {1,0}; sd.bufferUsage = 0x20; sd.bufferCount = 1; sd.outputWindow = nullptr; sd.windowed = 1; sd.swapEffect = 0; sd.flags = 0;
  assert(D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION, &sd, &sc, &device) == S_OK && device && sc);

  D3D10_TEXTURE2D_DESC td{}; td.width = 4; td.height = 4; td.mipLevels = 1; td.arraySize = 1; td.format = 28; td.sampleDesc = {1,0}; td.usage = 0; td.bindFlags = 0x28;
  void *tex = nullptr;
  using CreateTex = HRESULT(OV_STDCALL*)(void*,const D3D10_TEXTURE2D_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateTex>(device, 73)(device, &td, nullptr, &tex) == S_OK && tex);

  D3D10_BUFFER_DESC bd{}; bd.byteWidth = 64; bd.usage = D3D10_USAGE_DEFAULT; bd.bindFlags = 1;
  void *buf = nullptr;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateBuf>(device, 71)(device, &bd, nullptr, &buf) == S_OK && buf);

  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr, *srv = nullptr;
  assert(m<CreateView>(device, 76)(device, tex, nullptr, &rtv) == S_OK && rtv);
  assert(m<CreateView>(device, 75)(device, tex, nullptr, &srv) == S_OK && srv);

  D3D10BlendDesc bdesc{}; void *bs = nullptr;
  D3D10DepthStencilDesc dsdesc{}; void *dss = nullptr;
  using CreateState = HRESULT(OV_STDCALL*)(void*,const void*,void**);
  assert(m<CreateState>(device, 83)(device, &bdesc, &bs) == S_OK && bs);
  assert(m<CreateState>(device, 84)(device, &dsdesc, &dss) == S_OK && dss);

  // Release device BEFORE children - this should not crash with the fix
  m<ULONG(OV_STDCALL*)(void*)>(device, 2)(device);

  // Now release all children - should work correctly
  auto rel2 = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o, 2)(o); };
  rel2(bs); rel2(dss);
  rel2(srv); rel2(rtv);
  rel2(buf); rel2(tex);
  rel2(sc);
  std::printf("ok device lifetime before children\n");
}

int main() {
  test_guids_and_structs();
  test_creation_validation();
  test_vtable_and_exports();
  test_vtable_arity_and_stubs();
  test_unimplemented_shader_creation_validation();
  test_resource_lifecycle_and_state();
  test_private_data();
  test_device_lifetime_before_children();
  test_offscreen_render_target_selection();
  test_draw_present_path();
  test_injected_present_mirror_pixels();
  test_injected_vulkan_mirror_pixels();
  test_clear_depth_keeps_color();
  test_injected_vulkan_present();
  std::printf("all d3d10 checks passed\\n");
  return 0;
}
