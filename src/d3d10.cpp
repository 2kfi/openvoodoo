#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d10_abi.h"
#include "ov/surface.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace ov {
namespace d3d10 {

using Vtbl = compat::Vtbl<128>;
using Fn = compat::Fn;
using compat::fillStubs;
using compat::set;

HRESULT hresultFromStatus(Status status) {
  switch (status) {
  case Status::Ok: return S_OK;
  case Status::Unsupported: return abi10::DXGI_ERROR_UNSUPPORTED;
  case Status::InvalidArgument: return E_INVALIDARG;
  case Status::OutOfMemory: return E_OUTOFMEMORY;
  default: return E_FAIL;
  }
}

using BackendFactoryForTests = std::unique_ptr<Backend> (*)(BackendKind *selected, const char **reason);
namespace { BackendFactoryForTests g_testBackendFactory = nullptr; }
void setBackendFactoryForTests(BackendFactoryForTests fn) { g_testBackendFactory = fn; }

struct Face {
  const Vtbl *vtbl;
  void *object;
};

struct PrivateDataEntry {
  Guid guid{};
  std::vector<u8> bytes;
  void *iface = nullptr; // AddRef'd IUnknown*, mutually exclusive with bytes payload
};

struct PrivateDataStore {
  std::vector<PrivateDataEntry> entries;

  ~PrivateDataStore() { clear(); }

  PrivateDataEntry *find(const Guid &guid) {
    for (auto &e : entries) if (e.guid == guid) return &e;
    return nullptr;
  }
  const PrivateDataEntry *find(const Guid &guid) const {
    for (const auto &e : entries) if (e.guid == guid) return &e;
    return nullptr;
  }

  void erase(const Guid &guid) {
    for (auto it = entries.begin(); it != entries.end(); ++it) {
      if (it->guid == guid) {
        releaseEntry(*it);
        entries.erase(it);
        return;
      }
    }
  }

  void clear() {
    for (auto &e : entries) releaseEntry(e);
    entries.clear();
  }

  static void releaseEntry(PrivateDataEntry &e) {
    if (e.iface) {
      using ReleaseFn = ULONG(OV_STDCALL *)(void *);
      auto *vt = *reinterpret_cast<void ***>(e.iface);
      reinterpret_cast<ReleaseFn>(vt[2])(e.iface);
      e.iface = nullptr;
    }
    e.bytes.clear();
  }
};

inline HRESULT privateDataSet(PrivateDataStore &store, const Guid &guid, UINT dataSize, const void *data) {
  if (!data) {
    if (dataSize != 0) return E_INVALIDARG;
    store.erase(guid);
    return S_OK;
  }
  if (dataSize == 0) return E_INVALIDARG;
  const auto *src = static_cast<const u8 *>(data);
  std::vector<u8> payload(src, src + dataSize); // copy before touching the stored entry
  PrivateDataEntry *e = store.find(guid);
  if (!e) {
    store.entries.push_back(PrivateDataEntry{});
    e = &store.entries.back();
    e->guid = guid;
  } else {
    PrivateDataStore::releaseEntry(*e);
    e->guid = guid;
  }
  e->bytes.swap(payload);
  e->iface = nullptr;
  return S_OK;
}

inline HRESULT privateDataSetInterface(PrivateDataStore &store, const Guid &guid, const void *iface) {
  if (!iface) {
    store.erase(guid);
    return S_OK;
  }
  using AddRefFn = ULONG(OV_STDCALL *)(void *);
  auto *unk = const_cast<void *>(iface);
  auto *vt = *reinterpret_cast<void ***>(unk);
  PrivateDataEntry *e = store.find(guid);
  if (!e) store.entries.reserve(store.entries.size() + 1); // keep push_back non-throwing after AddRef
  reinterpret_cast<AddRefFn>(vt[1])(unk);
  if (!e) {
    store.entries.push_back(PrivateDataEntry{});
    e = &store.entries.back();
    e->guid = guid;
  } else {
    PrivateDataStore::releaseEntry(*e);
    e->guid = guid;
  }
  e->iface = unk;
  e->bytes.clear();
  return S_OK;
}

inline HRESULT privateDataGet(const PrivateDataStore &store, const Guid &guid, UINT *dataSize, void *data) {
  if (!dataSize) return E_INVALIDARG;
  const PrivateDataEntry *e = store.find(guid);
  if (!e) return E_FAIL;
  if (e->iface) return E_FAIL; // interface-stored data not readable as raw bytes
  const UINT size = static_cast<UINT>(e->bytes.size());
  if (!data) {
    *dataSize = size;
    return S_OK;
  }
  if (*dataSize < size) {
    *dataSize = size;
    return E_INVALIDARG;
  }
  std::memcpy(data, e->bytes.data(), size);
  *dataSize = size;
  return S_OK;
}

struct DeviceObject;
struct SwapChainObject;
struct Texture2DObject;
struct BufferObject;
struct ViewObject;
struct StateObject;

enum class ViewKind { RTV, DSV, SRV };
enum class StateKind { Blend, DepthStencil, Rasterizer, Sampler };

struct D3D10BlendDesc {
  int32_t alphaToCoverage = 0;
  int32_t blendEnable[8] = {};
  u32 srcBlend = 1;
  u32 destBlend = 0;
  u32 blendOp = 1;
  u32 srcBlendAlpha = 1;
  u32 destBlendAlpha = 0;
  u32 blendOpAlpha = 1;
  u8 renderTargetWriteMask[8] = {0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f, 0x0f};
};

struct D3D10DepthStencilDesc {
  int32_t depthEnable = 1;
  u32 depthWriteMask = 1;
  u32 depthFunc = 2;
  int32_t stencilEnable = 0;
  u8 stencilReadMask = 0xff;
  u8 stencilWriteMask = 0xff;
  u32 frontFailOp = 1;
  u32 frontDepthFailOp = 1;
  u32 frontPassOp = 1;
  u32 frontFunc = 8;
  u32 backFailOp = 1;
  u32 backDepthFailOp = 1;
  u32 backPassOp = 1;
  u32 backFunc = 8;
};

struct D3D10RasterizerDesc {
  u32 fillMode = 3;
  u32 cullMode = 1;
  int32_t frontCounterClockwise = 0;
  int32_t depthBias = 0;
  float depthBiasClamp = 0.0f;
  float slopeScaledDepthBias = 0.0f;
  int32_t depthClipEnable = 1;
  int32_t scissorEnable = 0;
  int32_t multisampleEnable = 0;
  int32_t antialiasedLineEnable = 0;
};

struct D3D10SamplerDesc {
  u32 filter = 21;
  u32 addressU = 3;
  u32 addressV = 3;
  u32 addressW = 3;
  float mipLODBias = 0.0f;
  u32 maxAnisotropy = 1;
  u32 comparisonFunc = 1;
  float borderColor[4] = {0, 0, 0, 0};
  float minLOD = 0.0f;
  float maxLOD = 3.402823466e+38f;
};

// SDK view descs: RTV/DSV are 20 bytes (u32 format, u32 dimension, 3-u32 union),
// SRV is 24 bytes (4-u32 union). The union is kept as raw u32s to preserve layout.
struct D3D10ViewDesc {
  u32 format = 0;
  u32 viewDimension = 0;
  u32 view[4] = {};
};
constexpr size_t kRtvDsvDescBytes = 20;
constexpr size_t kSrvDescBytes = 24;
static_assert(sizeof(D3D10ViewDesc) == kSrvDescBytes, "SRV desc layout");
static_assert(sizeof(D3D10BlendDesc) == 68, "blend desc layout");
static_assert(sizeof(D3D10DepthStencilDesc) == 52, "depth-stencil desc layout");
static_assert(sizeof(D3D10RasterizerDesc) == 40, "rasterizer desc layout");
static_assert(sizeof(D3D10SamplerDesc) == 52, "sampler desc layout");

struct DeviceState {
  std::shared_ptr<ViewObject> rtvs[8];
  std::shared_ptr<ViewObject> dsv;
  std::shared_ptr<StateObject> blendState;
  float blendFactor[4] = {1, 1, 1, 1};
  u32 sampleMask = 0xffffffffu;
  std::shared_ptr<StateObject> depthStencilState;
  u32 stencilRef = 0;
  std::shared_ptr<StateObject> rasterizerState;
  std::shared_ptr<StateObject> samplerStates[16];
  abi10::D3D10_VIEWPORT viewports[16]{};
  u32 numViewports = 0;
  Rect scissorRects[16]{};
  u32 numScissorRects = 0;
  u32 primitiveTopology = 4; // D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST
  std::shared_ptr<BufferObject> vertexBuffers[16];
  u32 vertexStrides[16] = {};
  u32 vertexOffsets[16] = {};
  std::shared_ptr<BufferObject> indexBuffer;
  u32 indexFormat = 0;
  u32 indexOffset = 0;
  void *inputLayout = nullptr;
};

struct DeviceObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  std::unique_ptr<Backend> backend;
  BackendKind backendKind = BackendKind::Software;
  std::string backendReason;
  std::string presentPath;
  DeviceState state;
  std::shared_ptr<Texture2DObject> backBufferRef; // weak-ish tracking via shared_ptr ownership in swapchain
  PrivateDataStore privateData;
};

struct SwapChainObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::DXGI_SWAP_CHAIN_DESC desc{};
  std::shared_ptr<Texture2DObject> backBuffer;
  Surface front; // used only for software fallback presentation mirror
  std::string lastPresentPath;
  PrivateDataStore privateData;
};

struct Texture2DObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::D3D10_TEXTURE2D_DESC desc{};
  Surface surface; // CPU mirror
  u64 backendHandle = 0;
  u64 renderTargetHandle = 0;
  bool isBackBuffer = false;
  bool mapped = false;
  std::shared_ptr<Texture2DObject> keeper;
  PrivateDataStore privateData;
};

struct BufferObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::D3D10_BUFFER_DESC desc{};
  std::vector<u8> bytes;
  u64 backendHandle = 0;
  std::shared_ptr<BufferObject> keeper;
  PrivateDataStore privateData;
};

struct ViewObject {
  static Vtbl rtvVtbl;
  static Vtbl dsvVtbl;
  static Vtbl srvVtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  ViewKind kind = ViewKind::RTV;
  D3D10ViewDesc desc{};
  std::shared_ptr<Texture2DObject> resource;
  std::shared_ptr<ViewObject> keeper;
  PrivateDataStore privateData;
};

struct StateObject {
  static Vtbl blendVtbl;
  static Vtbl depthStencilVtbl;
  static Vtbl rasterizerVtbl;
  static Vtbl samplerVtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  StateKind kind = StateKind::Blend;
  D3D10BlendDesc blend{};
  D3D10DepthStencilDesc depthStencil{};
  D3D10RasterizerDesc rasterizer{};
  D3D10SamplerDesc sampler{};
  std::shared_ptr<StateObject> keeper;
  PrivateDataStore privateData;
};

namespace {

DeviceObject *asDevice(void *face) { return static_cast<DeviceObject *>(static_cast<Face *>(face)->object); }
SwapChainObject *asSwapChain(void *face) { return static_cast<SwapChainObject *>(static_cast<Face *>(face)->object); }
Texture2DObject *asTexture(void *face) { return static_cast<Texture2DObject *>(static_cast<Face *>(face)->object); }
BufferObject *asBuffer(void *face) { return static_cast<BufferObject *>(static_cast<Face *>(face)->object); }
ViewObject *asView(void *face) { return static_cast<ViewObject *>(static_cast<Face *>(face)->object); }
StateObject *asState(void *face) { return static_cast<StateObject *>(static_cast<Face *>(face)->object); }

ULONG OV_STDCALL deviceAddRef(void *face);
ULONG OV_STDCALL deviceRelease(void *face);
ULONG OV_STDCALL swapChainAddRef(void *face);
ULONG OV_STDCALL swapChainRelease(void *face);
ULONG OV_STDCALL textureAddRef(void *face);
ULONG OV_STDCALL textureRelease(void *face);
ULONG OV_STDCALL bufferAddRef(void *face);
ULONG OV_STDCALL bufferRelease(void *face);
ULONG OV_STDCALL viewAddRef(void *face);
ULONG OV_STDCALL viewRelease(void *face);
ULONG OV_STDCALL stateAddRef(void *face);
ULONG OV_STDCALL stateRelease(void *face);

void OV_STDCALL vstub0(void *) {}
#define OV_VSTUB(N, ...) void OV_STDCALL vstub##N(void *, __VA_ARGS__) {}
OV_VSTUB(1, void *)
OV_VSTUB(2, void *, void *)
OV_VSTUB(3, void *, void *, void *)
OV_VSTUB(4, void *, void *, void *, void *)
OV_VSTUB(5, void *, void *, void *, void *, void *)
OV_VSTUB(6, void *, void *, void *, void *, void *, void *)
OV_VSTUB(7, void *, void *, void *, void *, void *, void *, void *)
OV_VSTUB(8, void *, void *, void *, void *, void *, void *, void *, void *)
OV_VSTUB(9, void *, void *, void *, void *, void *, void *, void *, void *, void *)
#undef OV_VSTUB
HRESULT OV_STDCALL hstub0(void *) { return E_NOTIMPL; }
#define OV_HSTUB(N, ...) HRESULT OV_STDCALL hstub##N(void *, __VA_ARGS__) { return E_NOTIMPL; }
OV_HSTUB(1, void *)
OV_HSTUB(2, void *, void *)
OV_HSTUB(3, void *, void *, void *)
OV_HSTUB(4, void *, void *, void *, void *)
OV_HSTUB(5, void *, void *, void *, void *, void *)
OV_HSTUB(6, void *, void *, void *, void *, void *, void *)
OV_HSTUB(7, void *, void *, void *, void *, void *, void *, void *)
OV_HSTUB(8, void *, void *, void *, void *, void *, void *, void *, void *)
OV_HSTUB(9, void *, void *, void *, void *, void *, void *, void *, void *, void *)
#undef OV_HSTUB
UINT OV_STDCALL ustub0(void *) { return 0; }
#define OV_USTUB(N, ...) UINT OV_STDCALL ustub##N(void *, __VA_ARGS__) { return 0; }
OV_USTUB(1, void *)
OV_USTUB(2, void *, void *)
OV_USTUB(3, void *, void *, void *)
OV_USTUB(4, void *, void *, void *, void *)
OV_USTUB(5, void *, void *, void *, void *, void *)
OV_USTUB(6, void *, void *, void *, void *, void *, void *)
OV_USTUB(7, void *, void *, void *, void *, void *, void *, void *)
OV_USTUB(8, void *, void *, void *, void *, void *, void *, void *, void *)
OV_USTUB(9, void *, void *, void *, void *, void *, void *, void *, void *, void *)
#undef OV_USTUB

Fn vstubFor(int argc) {
  switch (argc) {
  case 0: return reinterpret_cast<Fn>(&vstub0);
  case 1: return reinterpret_cast<Fn>(&vstub1);
  case 2: return reinterpret_cast<Fn>(&vstub2);
  case 3: return reinterpret_cast<Fn>(&vstub3);
  case 4: return reinterpret_cast<Fn>(&vstub4);
  case 5: return reinterpret_cast<Fn>(&vstub5);
  case 6: return reinterpret_cast<Fn>(&vstub6);
  case 7: return reinterpret_cast<Fn>(&vstub7);
  case 8: return reinterpret_cast<Fn>(&vstub8);
  case 9: return reinterpret_cast<Fn>(&vstub9);
  default: return reinterpret_cast<Fn>(&vstub9);
  }
}
Fn hstubFor(int argc) {
  switch (argc) {
  case 0: return reinterpret_cast<Fn>(&hstub0);
  case 1: return reinterpret_cast<Fn>(&hstub1);
  case 2: return reinterpret_cast<Fn>(&hstub2);
  case 3: return reinterpret_cast<Fn>(&hstub3);
  case 4: return reinterpret_cast<Fn>(&hstub4);
  case 5: return reinterpret_cast<Fn>(&hstub5);
  case 6: return reinterpret_cast<Fn>(&hstub6);
  case 7: return reinterpret_cast<Fn>(&hstub7);
  case 8: return reinterpret_cast<Fn>(&hstub8);
  case 9: return reinterpret_cast<Fn>(&hstub9);
  default: return reinterpret_cast<Fn>(&hstub9);
  }
}
Fn ustubFor(int argc) {
  switch (argc) {
  case 0: return reinterpret_cast<Fn>(&ustub0);
  case 1: return reinterpret_cast<Fn>(&ustub1);
  case 2: return reinterpret_cast<Fn>(&ustub2);
  case 3: return reinterpret_cast<Fn>(&ustub3);
  case 4: return reinterpret_cast<Fn>(&ustub4);
  case 5: return reinterpret_cast<Fn>(&ustub5);
  case 6: return reinterpret_cast<Fn>(&ustub6);
  case 7: return reinterpret_cast<Fn>(&ustub7);
  case 8: return reinterpret_cast<Fn>(&ustub8);
  case 9: return reinterpret_cast<Fn>(&ustub9);
  default: return reinterpret_cast<Fn>(&ustub9);
  }
}

enum RetKind : u8 { RET_HRESULT = 0, RET_VOID = 1, RET_UINT = 2 };
struct Slot { u8 arity; u8 ret; };
void fillSlots(Vtbl &table, const Slot *slots, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (slots[i].ret == RET_VOID) table[i] = vstubFor(slots[i].arity);
    else if (slots[i].ret == RET_UINT) table[i] = ustubFor(slots[i].arity);
    else table[i] = hstubFor(slots[i].arity);
  }
}

Color float4ToColor(const float rgba[4]) {
  Color c;
  c.r = static_cast<u8>(std::clamp(rgba[0], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.g = static_cast<u8>(std::clamp(rgba[1], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.b = static_cast<u8>(std::clamp(rgba[2], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.a = static_cast<u8>(std::clamp(rgba[3], 0.0f, 1.0f) * 255.0f + 0.5f);
  return c;
}

static std::string vulkanFallbackReason(const char *reason) {
  const char *r = (reason && *reason) ? reason : "Vulkan backend unavailable";
  std::string s = r;
  if (s.rfind("Vulkan backend:", 0) == 0) return s;
  return std::string("Vulkan backend: ") + s;
}

// Backend exposes no device-type or WSI query, so label the selected backend
// rather than claiming hardware execution.
static const char *presentPathFor(BackendKind kind) {
  return kind == BackendKind::Vulkan ? "backend:vulkan" : "software-fallback";
}

Status ensureBackend(DeviceObject *device, int width, int height, void *outputWindow = nullptr) {
  if (!device) return Status::InvalidArgument;
  if (device->backend) return Status::Ok;
  BackendDesc desc;
  desc.width = std::max(1, width);
  desc.height = std::max(1, height);
  desc.format = PixelFormat::ARGB8888;
  BackendWindowDesc window{};
  window.nativeWindowHandle = reinterpret_cast<uintptr_t>(outputWindow);
  BackendPresentationConfig presentation{};

  BackendKind selected = BackendKind::Software;
  const char *reason = nullptr;
  std::unique_ptr<Backend> backend =
      g_testBackendFactory ? g_testBackendFactory(&selected, &reason)
                           : ov::createBestBackend(&selected, &reason);
  if (backend) {
    Status st = backend->initialize(desc, window, presentation);
    if (st == Status::Ok) {
      device->backendKind = backend->kind();
      device->backendReason = backend->kind() == BackendKind::Software ? vulkanFallbackReason(reason) : "";
      device->presentPath = presentPathFor(device->backendKind);
      device->backend = std::move(backend);
      return Status::Ok;
    }
    reason = reason ? reason : "backend initialization failed";
  }

  // D3D8/9 input shims and this output shim share one software backend.
  auto fallback = ov::createBackend(BackendKind::Software);
  Status st = fallback->initialize(desc, window, presentation);
  if (st != Status::Ok) return st;
  device->backend = std::move(fallback);
  device->backendKind = BackendKind::Software;
  device->backendReason = vulkanFallbackReason(reason ? reason : "factory returned no backend");
  device->presentPath = presentPathFor(device->backendKind);
  return Status::Ok;
}

BlendMode translateBlend(const D3D10BlendDesc &d) {
  // D3D10_BLEND_ONE=1, SRC_ALPHA=5, INV_SRC_ALPHA=6
  if (!d.blendEnable[0]) return BlendMode::None;
  if (d.srcBlend == 5 && d.destBlend == 6) return BlendMode::Alpha;
  if (d.srcBlend == 1 && d.destBlend == 1) return BlendMode::Additive;
  return BlendMode::Alpha; // best-effort; documented
}

CullMode translateCull(u32 cullMode) {
  // D3D10_CULL_NONE=1, FRONT=2, BACK=3. Map to rasterizer's CW/CCW modes; documented best-effort.
  if (cullMode == 2) return CullMode::CounterClockwise;
  if (cullMode == 3) return CullMode::Clockwise;
  return CullMode::None;
}

TextureFilter translateFilter(u32 filter) {
  // D3D10_FILTER_MIN_MAG_MIP_POINT=0; simplified: 0 -> Nearest, others -> Bilinear.
  if (filter == 0) return TextureFilter::Nearest;
  return TextureFilter::Bilinear;
}

WrapMode translateAddress(u32 addr) {
  // D3D10_TEXTURE_ADDRESS_WRAP=1, MIRROR=2, CLAMP=3, BORDER=4, MIRROR_ONCE=5
  if (addr == 1) return WrapMode::Repeat;
  // MIRROR/MIRROR_ONCE not represented in ov::WrapMode; clamp as documented fallback.
  return WrapMode::Clamp;
}

BackendPrimitive translateTopology(u32 topo) {
  // D3D10_PRIMITIVE_TOPOLOGY_POINTLIST=1, LINELIST=2, LINESTRIP=3, TRIANGLELIST=4, TRIANGLESTRIP=5
  if (topo == 1) return BackendPrimitive::PointList;
  if (topo == 2) return BackendPrimitive::LineList;
  if (topo == 4) return BackendPrimitive::TriangleList;
  if (topo == 5) return BackendPrimitive::TriangleStrip;
  // TRIANGLEFAN not a D3D10 topology, but map strips/lists; others fallback
  if (topo == 3) return BackendPrimitive::LineList; // strip degraded; documented
  return BackendPrimitive::TriangleList;
}

bool isBackBufferRTV(ViewObject *view, DeviceObject *device) {
  return view && view->kind == ViewKind::RTV && view->resource && view->resource->isBackBuffer &&
         view->resource->device == device;
}

BackendState buildBackendState(DeviceObject *device) {
  BackendState bs{};
  if (device->backend) device->backend->saveState(&bs); // preserve backend defaults/dimensions
  bs.projection = Mat4::identity();
  bs.view = Mat4::identity();
  bs.world = Mat4::identity();
  if (device->state.numViewports > 0) {
    const auto &vp = device->state.viewports[0];
    bs.viewport = {vp.topLeftX, vp.topLeftY, static_cast<int>(vp.width), static_cast<int>(vp.height)};
  } else if (device->state.rtvs[0] && device->state.rtvs[0]->resource) {
    bs.viewport = {0, 0, static_cast<int>(device->state.rtvs[0]->resource->desc.width),
                   static_cast<int>(device->state.rtvs[0]->resource->desc.height)};
  }
  if (device->state.rasterizerState && device->state.rasterizerState->rasterizer.scissorEnable &&
      device->state.numScissorRects > 0) {
    bs.scissor = device->state.scissorRects[0];
  } else {
    bs.scissor = bs.viewport;
  }
  if (device->state.rasterizerState) {
    bs.cull = translateCull(device->state.rasterizerState->rasterizer.cullMode);
  } else {
    bs.cull = CullMode::None;
  }
  if (device->state.blendState) {
    bs.blend = translateBlend(device->state.blendState->blend);
  } else {
    bs.blend = BlendMode::None;
  }
  if (device->state.depthStencilState) {
    const auto &ds = device->state.depthStencilState->depthStencil;
    bs.depthTest = ds.depthEnable != 0;
    bs.depthWrite = (ds.depthWriteMask & 1u) != 0;
  } else {
    bs.depthTest = false;
    bs.depthWrite = false;
  }
  if (device->state.samplerStates[0]) {
    const auto &s = device->state.samplerStates[0]->sampler;
    bs.filter = translateFilter(s.filter);
    bs.wrap = translateAddress(s.addressU);
  }
  bs.texture = 0;
  return bs;
}

Status applyState(DeviceObject *device) {
  if (!device || !device->backend) return Status::RuntimeError;
  BackendState bs = buildBackendState(device);
  return device->backend->restoreState(bs);
}

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Device) *result = &device->face;
  if (*result) deviceAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL deviceAddRef(void *face) { return ++asDevice(face)->refs; }
ULONG OV_STDCALL deviceRelease(void *face) {
  DeviceObject *device = asDevice(face);
  const ULONG refs = --device->refs;
  if (refs == 0) {
    device->backend.reset();
    delete device;
  }
  return refs;
}

HRESULT OV_STDCALL swapChainQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (iid == IID_IUnknown || iid == abi10::IID_IDXGISwapChain || iid == abi10::IID_IDXGIDeviceSubObject ||
      iid == abi10::IID_IDXGIObject)
    *result = &sc->face;
  if (*result) swapChainAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL swapChainAddRef(void *face) { return ++asSwapChain(face)->refs; }
ULONG OV_STDCALL swapChainRelease(void *face) {
  SwapChainObject *sc = asSwapChain(face);
  const ULONG refs = --sc->refs;
  if (refs == 0) {
    if (sc->backBuffer) {
      textureRelease(&sc->backBuffer->face);
      sc->backBuffer.reset();
    }
    DeviceObject *device = sc->device;
    delete sc;
    if (device) deviceRelease(&device->face);
  }
  return refs;
}

HRESULT OV_STDCALL textureQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  Texture2DObject *tex = asTexture(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Texture2D || iid == abi10::IID_ID3D10Resource ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &tex->face;
  if (*result) textureAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL textureAddRef(void *face) { return ++asTexture(face)->refs; }
ULONG OV_STDCALL textureRelease(void *face) {
  Texture2DObject *tex = asTexture(face);
  const ULONG refs = --tex->refs;
  if (refs == 0) {
    auto keeper = std::move(tex->keeper);
    if (tex->device && tex->device->backend) {
      if (tex->backendHandle != 0)
        tex->device->backend->destroyResource(tex->backendHandle);
      if (tex->renderTargetHandle != 0)
        tex->device->backend->destroyRenderTarget(tex->renderTargetHandle);
    }
    tex->backendHandle = 0;
    tex->renderTargetHandle = 0;
    if (tex->device) deviceRelease(&tex->device->face);
    tex->device = nullptr;
    keeper.reset();
  }
  return refs;
}

HRESULT OV_STDCALL bufferQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  BufferObject *buf = asBuffer(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Buffer || iid == abi10::IID_ID3D10Resource ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &buf->face;
  if (*result) bufferAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL bufferAddRef(void *face) { return ++asBuffer(face)->refs; }
ULONG OV_STDCALL bufferRelease(void *face) {
  BufferObject *buf = asBuffer(face);
  const ULONG refs = --buf->refs;
  if (refs == 0) {
    auto keeper = std::move(buf->keeper);
    if (buf->device && buf->device->backend && buf->backendHandle != 0)
      buf->device->backend->destroyResource(buf->backendHandle);
    buf->backendHandle = 0;
    if (buf->device) deviceRelease(&buf->device->face);
    buf->device = nullptr;
    keeper.reset();
  }
  return refs;
}

const Guid &viewIid(ViewKind kind) {
  if (kind == ViewKind::DSV) return abi10::IID_ID3D10DepthStencilView;
  if (kind == ViewKind::SRV) return abi10::IID_ID3D10ShaderResourceView;
  return abi10::IID_ID3D10RenderTargetView;
}
HRESULT OV_STDCALL viewQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  ViewObject *view = asView(face);
  if (iid == IID_IUnknown || iid == viewIid(view->kind) || iid == abi10::IID_ID3D10View ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &view->face;
  if (*result) viewAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL viewAddRef(void *face) { return ++asView(face)->refs; }
ULONG OV_STDCALL viewRelease(void *face) {
  ViewObject *view = asView(face);
  const ULONG refs = --view->refs;
  if (refs == 0) {
    auto keeper = std::move(view->keeper);
    view->resource.reset();
    if (view->device) deviceRelease(&view->device->face);
    view->device = nullptr;
    keeper.reset();
  }
  return refs;
}

const Guid &stateIid(StateKind kind) {
  switch (kind) {
  case StateKind::DepthStencil: return abi10::IID_ID3D10DepthStencilState;
  case StateKind::Rasterizer: return abi10::IID_ID3D10RasterizerState;
  case StateKind::Sampler: return abi10::IID_ID3D10SamplerState;
  default: return abi10::IID_ID3D10BlendState;
  }
}
HRESULT OV_STDCALL stateQuery(void *face, const Guid &iid, void **result) {
  if (!result) return E_INVALIDARG;
  *result = nullptr;
  StateObject *state = asState(face);
  if (iid == IID_IUnknown || iid == stateIid(state->kind) || iid == abi10::IID_ID3D10DeviceChild)
    *result = &state->face;
  if (*result) stateAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}
ULONG OV_STDCALL stateAddRef(void *face) { return ++asState(face)->refs; }
ULONG OV_STDCALL stateRelease(void *face) {
  StateObject *state = asState(face);
  const ULONG refs = --state->refs;
  if (refs == 0) {
    auto keeper = std::move(state->keeper);
    if (state->device) deviceRelease(&state->device->face);
    state->device = nullptr;
    keeper.reset();
  }
  return refs;
}

Texture2DObject *createTexture2D(DeviceObject *device, const abi10::D3D10_TEXTURE2D_DESC *desc,
                                 const abi10::D3D10_SUBRESOURCE_DATA *initialData, bool backBuffer,
                                 Status *creationStatus = nullptr) {
  if (creationStatus)
    *creationStatus = Status::Ok;
  auto *tex = new (std::nothrow) Texture2DObject();
  if (!tex) {
    if (creationStatus) *creationStatus = Status::OutOfMemory;
    return nullptr;
  }
  tex->device = device;
  if (device) deviceAddRef(&device->face);
  if (desc) tex->desc = *desc;
  const int w = std::max(1, static_cast<int>(tex->desc.width ? tex->desc.width : 1));
  const int h = std::max(1, static_cast<int>(tex->desc.height ? tex->desc.height : 1));
  tex->desc.width = static_cast<u32>(w);
  tex->desc.height = static_cast<u32>(h);
  if (tex->desc.mipLevels == 0) tex->desc.mipLevels = 1;
  if (tex->desc.arraySize == 0) tex->desc.arraySize = 1;
  if (tex->desc.format == 0) tex->desc.format = abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  if (tex->desc.sampleDesc.count == 0) tex->desc.sampleDesc.count = 1;
  tex->isBackBuffer = backBuffer;
  tex->face = {&Texture2DObject::vtbl, tex};
  tex->keeper = std::shared_ptr<Texture2DObject>(tex);
  try {
    if (!tex->surface.create(w, h, PixelFormat::ARGB8888)) {
      if (creationStatus) *creationStatus = Status::OutOfMemory;
      textureRelease(&tex->face);
      return nullptr;
    }
  } catch (const std::bad_alloc &) {
    if (creationStatus) *creationStatus = Status::OutOfMemory;
    textureRelease(&tex->face);
    return nullptr;
  }
  if (initialData && initialData->sysMem) {
    const u8 *src = static_cast<const u8 *>(initialData->sysMem);
    const size_t rowBytes = static_cast<size_t>(w) * 4;
    const size_t srcPitch = initialData->sysMemPitch ? initialData->sysMemPitch : rowBytes;
    if (srcPitch < rowBytes) {
      if (creationStatus) *creationStatus = Status::InvalidArgument;
      textureRelease(&tex->face);
      return nullptr;
    }
    for (int y = 0; y < h; ++y)
      std::memcpy(tex->surface.row(y), src + static_cast<size_t>(y) * srcPitch, rowBytes);
  }
  if (device && device->backend) {
    if (!backBuffer) {
      u64 handle = 0;
      if (device->backend->createTexture(w, h, PixelFormat::ARGB8888,
                                         initialData && initialData->sysMem ? tex->surface.row(0) : nullptr,
                                         &handle) == Status::Ok)
        tex->backendHandle = handle;
    }
    if (backBuffer || (tex->desc.bindFlags & 0x20u) != 0) {
      u64 target = 0;
      const BackendRenderTargetDesc targetDesc{w, h, PixelFormat::ARGB8888};
      const Status status = device->backend->createRenderTarget(targetDesc, &target);
      if (status == Status::Ok) {
        tex->renderTargetHandle = target;
        // A render target has independent storage from the texture's sampling
        // mirror. Seed its CPU surface so Map(READ) observes the supplied
        // initial subresource data before the first clear or draw.
        Surface *targetSurface = device->backend->renderTargetSurface(target);
        if (targetSurface && targetSurface->valid() && tex->surface.valid() &&
            targetSurface->width() == tex->surface.width() &&
            targetSurface->height() == tex->surface.height()) {
          BlitFlags flags;
          targetSurface->blit(
              tex->surface, {0, 0, tex->surface.width(), tex->surface.height()},
              {0, 0, targetSurface->width(), targetSurface->height()}, flags);
        }
      } else if (status != Status::Unsupported) {
        if (creationStatus) *creationStatus = status;
        textureRelease(&tex->face);
        return nullptr;
      }
    }
  }
  return tex;
}

BufferObject *createBuffer(DeviceObject *device, const abi10::D3D10_BUFFER_DESC *desc,
                           const abi10::D3D10_SUBRESOURCE_DATA *initialData) {
  auto *buf = new BufferObject();
  buf->device = device;
  if (device) deviceAddRef(&device->face);
  if (desc) buf->desc = *desc;
  buf->bytes.resize(buf->desc.byteWidth);
  if (initialData && initialData->sysMem && !buf->bytes.empty())
    std::memcpy(buf->bytes.data(), initialData->sysMem, buf->bytes.size());
  buf->face = {&BufferObject::vtbl, buf};
  buf->keeper = std::shared_ptr<BufferObject>(buf);
  if (device && device->backend && !buf->bytes.empty()) {
    u64 handle = 0;
    if (device->backend->createBuffer(buf->bytes.data(), buf->bytes.size(), &handle) == Status::Ok)
      buf->backendHandle = handle;
  }
  return buf;
}

ViewObject *createView(DeviceObject *device, ViewKind kind, Texture2DObject *resource, const void *desc) {
  auto *view = new ViewObject();
  view->device = device;
  if (device) deviceAddRef(&device->face);
  view->kind = kind;
  if (resource) view->resource = std::static_pointer_cast<Texture2DObject>(resource->keeper);
  if (desc) {
    std::memcpy(&view->desc, desc, kind == ViewKind::SRV ? kSrvDescBytes : kRtvDsvDescBytes);
  } else if (view->resource) {
    view->desc.format = view->resource->desc.format;
    // SDK defaults for a Texture2D resource: RTV_DIMENSION/SRV_DIMENSION_TEXTURE2D = 4,
    // DSV_DIMENSION_TEXTURE2D = 3, top mip 0, SRV MipLevels from the resource.
    view->desc.viewDimension = kind == ViewKind::DSV ? 3 : 4;
    if (kind == ViewKind::SRV) view->desc.view[1] = view->resource->desc.mipLevels;
  }
  Vtbl *vt = kind == ViewKind::DSV ? &ViewObject::dsvVtbl
             : kind == ViewKind::SRV ? &ViewObject::srvVtbl
                                     : &ViewObject::rtvVtbl;
  view->face = {vt, view};
  view->keeper = std::shared_ptr<ViewObject>(view);
  return view;
}

StateObject *createState(DeviceObject *device, StateKind kind, const void *desc) {
  auto *state = new StateObject();
  state->device = device;
  if (device) deviceAddRef(&device->face);
  state->kind = kind;
  if (desc) {
    if (kind == StateKind::Blend) std::memcpy(&state->blend, desc, sizeof(D3D10BlendDesc));
    else if (kind == StateKind::DepthStencil) std::memcpy(&state->depthStencil, desc, sizeof(D3D10DepthStencilDesc));
    else if (kind == StateKind::Rasterizer) std::memcpy(&state->rasterizer, desc, sizeof(D3D10RasterizerDesc));
    else if (kind == StateKind::Sampler) std::memcpy(&state->sampler, desc, sizeof(D3D10SamplerDesc));
  }
  Vtbl *vt = kind == StateKind::DepthStencil ? &StateObject::depthStencilVtbl
             : kind == StateKind::Rasterizer ? &StateObject::rasterizerVtbl
             : kind == StateKind::Sampler    ? &StateObject::samplerVtbl
                                             : &StateObject::blendVtbl;
  state->face = {vt, state};
  state->keeper = std::shared_ptr<StateObject>(state);
  return state;
}

void OV_STDCALL textureGetDevice(void *face, void **device) {
  if (!device) return;
  Texture2DObject *tex = asTexture(face);
  *device = tex->device ? &tex->device->face : nullptr;
  if (*device) deviceAddRef(*device);
}
void OV_STDCALL bufferGetDevice(void *face, void **device) {
  if (!device) return;
  BufferObject *buf = asBuffer(face);
  *device = buf->device ? &buf->device->face : nullptr;
  if (*device) deviceAddRef(*device);
}
void OV_STDCALL viewGetDevice(void *face, void **device) {
  if (!device) return;
  ViewObject *view = asView(face);
  *device = view->device ? &view->device->face : nullptr;
  if (*device) deviceAddRef(*device);
}
void OV_STDCALL stateGetDevice(void *face, void **device) {
  if (!device) return;
  StateObject *state = asState(face);
  *device = state->device ? &state->device->face : nullptr;
  if (*device) deviceAddRef(*device);
}
void OV_STDCALL textureGetDesc(void *face, abi10::D3D10_TEXTURE2D_DESC *desc) {
  if (desc) *desc = asTexture(face)->desc;
}
void OV_STDCALL bufferGetDesc(void *face, abi10::D3D10_BUFFER_DESC *desc) {
  if (desc) *desc = asBuffer(face)->desc;
}
void OV_STDCALL viewGetResource(void *face, void **resource) {
  if (!resource) return;
  ViewObject *view = asView(face);
  *resource = view->resource ? &view->resource->face : nullptr;
  if (*resource) textureAddRef(*resource);
}
void OV_STDCALL viewGetDesc(void *face, void *desc) {
  if (!desc) return;
  ViewObject *view = asView(face);
  std::memcpy(desc, &view->desc, view->kind == ViewKind::SRV ? kSrvDescBytes : kRtvDsvDescBytes);
}
void OV_STDCALL stateGetDesc(void *face, void *desc) {
  if (!desc) return;
  StateObject *state = asState(face);
  switch (state->kind) {
  case StateKind::Blend: std::memcpy(desc, &state->blend, sizeof(state->blend)); break;
  case StateKind::DepthStencil: std::memcpy(desc, &state->depthStencil, sizeof(state->depthStencil)); break;
  case StateKind::Rasterizer: std::memcpy(desc, &state->rasterizer, sizeof(state->rasterizer)); break;
  case StateKind::Sampler: std::memcpy(desc, &state->sampler, sizeof(state->sampler)); break;
  }
}

HRESULT OV_STDCALL textureSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asTexture(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL textureSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asTexture(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL textureGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asTexture(face)->privateData, guid, dataSize, data);
}

HRESULT OV_STDCALL bufferSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asBuffer(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL bufferSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asBuffer(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL bufferGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asBuffer(face)->privateData, guid, dataSize, data);
}

HRESULT OV_STDCALL viewSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asView(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL viewSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asView(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL viewGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asView(face)->privateData, guid, dataSize, data);
}

HRESULT OV_STDCALL stateSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asState(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL stateSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asState(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL stateGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asState(face)->privateData, guid, dataSize, data);
}

HRESULT OV_STDCALL swapChainSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asSwapChain(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL swapChainSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asSwapChain(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL swapChainGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asSwapChain(face)->privateData, guid, dataSize, data);
}

HRESULT OV_STDCALL deviceSetPrivateData(void *face, const Guid &guid, UINT dataSize, const void *data) {
  return privateDataSet(asDevice(face)->privateData, guid, dataSize, data);
}
HRESULT OV_STDCALL deviceSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  return privateDataSetInterface(asDevice(face)->privateData, guid, iface);
}
HRESULT OV_STDCALL deviceGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  return privateDataGet(asDevice(face)->privateData, guid, dataSize, data);
}

Surface *mappedSurface(Texture2DObject *tex) {
  if (tex && tex->device && tex->device->backend && tex->renderTargetHandle != 0) {
    Surface *target = tex->device->backend->renderTargetSurface(tex->renderTargetHandle);
    if (target && target->valid())
      return target;
  }
  return tex ? &tex->surface : nullptr;
}

void syncTextureMirror(Texture2DObject *tex) {
  if (!tex || !tex->device || !tex->device->backend || !tex->renderTargetHandle)
    return;
  Surface *target = tex->device->backend->renderTargetSurface(tex->renderTargetHandle);
  if (!target || !target->valid())
    return;
  if (tex->surface.valid() && target != &tex->surface &&
      target->width() == tex->surface.width() && target->height() == tex->surface.height()) {
    BlitFlags flags;
    tex->surface.blit(*target, {0, 0, target->width(), target->height()},
                      {0, 0, tex->surface.width(), tex->surface.height()}, flags);
  }
  if (tex->backendHandle)
    tex->device->backend->updateTexture(tex->backendHandle, target->width(), target->height(),
                                        target->pixels());
}

HRESULT OV_STDCALL textureMap(void *face, UINT subresource, UINT, UINT, void *mapped) {
  if (!mapped) return E_INVALIDARG;
  auto *out = static_cast<abi10::D3D10_MAPPED_TEXTURE2D *>(mapped);
  out->data = nullptr;
  out->rowPitch = 0;
  Texture2DObject *tex = asTexture(face);
  if (subresource != 0) return E_INVALIDARG;
  if (tex->mapped) return abi10::DXGI_ERROR_INVALID_CALL;
  Surface *surface = mappedSurface(tex);
  if (!surface || !surface->valid()) return E_FAIL;
  out->rowPitch = static_cast<u32>(surface->pitch());
  out->data = surface->row(0);
  tex->mapped = true;
  return S_OK;
}
void OV_STDCALL textureUnmap(void *face, UINT) {
  Texture2DObject *tex = asTexture(face);
  if (!tex->mapped)
    return;
  tex->mapped = false;
  Surface *surface = mappedSurface(tex);
  if (surface && surface->valid() && tex->device && tex->device->backend) {
    syncTextureMirror(tex);
    if (tex->backendHandle != 0)
      tex->device->backend->updateTexture(tex->backendHandle, surface->width(),
                                          surface->height(), surface->row(0));
  }
}
HRESULT OV_STDCALL bufferMap(void *face, UINT, UINT, void **data) {
  if (!data) return E_INVALIDARG;
  BufferObject *buf = asBuffer(face);
  *data = buf->bytes.empty() ? nullptr : buf->bytes.data();
  return S_OK;
}
void OV_STDCALL bufferUnmap(void *face) {
  BufferObject *buf = asBuffer(face);
  if (buf->device && buf->device->backend && buf->backendHandle != 0 && !buf->bytes.empty())
    buf->device->backend->updateBuffer(buf->backendHandle, buf->bytes.data(), buf->bytes.size());
}

void OV_STDCALL deviceClearRenderTargetView(void *face, void *rtvFace, const float colorRGBA[4]) {
  if (!face || !rtvFace || !colorRGBA) return;
  DeviceObject *device = asDevice(face);
  ViewObject *view = asView(rtvFace);
  if (view->kind != ViewKind::RTV || !view->resource || view->device != device)
    return;
  Texture2DObject *resource = view->resource.get();
  const bool implicitBackBuffer = resource->isBackBuffer && resource->renderTargetHandle == 0;
  if (!device->backend || (!resource->renderTargetHandle && !implicitBackBuffer))
    return;
  const Color c = float4ToColor(colorRGBA);
  applyState(device);
  const Status status = device->backend->clearRenderTarget(resource->renderTargetHandle, c, 1.0f);
  if (status != Status::Ok)
    return;
  if (resource->renderTargetHandle != 0)
    syncTextureMirror(resource);
  else if (resource->surface.valid())
    resource->surface.clear(c);
}

void OV_STDCALL deviceClearDepthStencilView(void *face, void *dsvFace, UINT clearFlags, float depth, u8 stencil) {
  (void)face; (void)dsvFace; (void)clearFlags; (void)depth; (void)stencil;
  // No depth-stencil buffer; Backend::clear would also clear the bound color target.
}

void OV_STDCALL deviceOMSetRenderTargets(void *face, UINT numViews, void *const *rtvs, void *dsv) {
  DeviceObject *device = asDevice(face);
  for (size_t i = 0; i < 8; ++i) device->state.rtvs[i].reset();
  device->state.dsv.reset();
  for (UINT i = 0; i < numViews && i < 8; ++i) {
    if (rtvs && rtvs[i]) {
      ViewObject *view = asView(rtvs[i]);
      if (view->device == device && view->kind == ViewKind::RTV && view->resource &&
          (view->resource->renderTargetHandle != 0 || view->resource->isBackBuffer))
        device->state.rtvs[i] = view->keeper;
    }
  }
  if (dsv) {
    ViewObject *view = asView(dsv);
    if (view->device == device && view->kind == ViewKind::DSV)
      device->state.dsv = view->keeper;
  }
}

void OV_STDCALL devicePSSetSamplers(void *face, UINT startSlot, UINT numSamplers, void *const *samplers) {
  DeviceObject *device = asDevice(face);
  for (UINT i = 0; i < numSamplers && (startSlot + i) < 16; ++i) {
    const UINT slot = startSlot + i;
    device->state.samplerStates[slot] = (samplers && samplers[i]) ? asState(samplers[i])->keeper : nullptr;
  }
}
void OV_STDCALL deviceRSSetState(void *face, void *stateFace) {
  DeviceObject *device = asDevice(face);
  device->state.rasterizerState = stateFace ? asState(stateFace)->keeper : nullptr;
}
void OV_STDCALL deviceRSSetViewports(void *face, UINT numViewports, const abi10::D3D10_VIEWPORT *vps) {
  DeviceObject *device = asDevice(face);
  device->state.numViewports = std::min(numViewports, 16u);
  for (UINT i = 0; i < device->state.numViewports; ++i) device->state.viewports[i] = vps[i];
}
void OV_STDCALL deviceRSSetScissorRects(void *face, UINT numRects, const i32 *rects) {
  DeviceObject *device = asDevice(face);
  device->state.numScissorRects = std::min(numRects, 16u);
  for (UINT i = 0; i < device->state.numScissorRects; ++i) {
    const i32 *r = rects + i * 4; // left, top, right, bottom
    device->state.scissorRects[i] = {r[0], r[1], r[2] - r[0], r[3] - r[1]};
  }
}
void OV_STDCALL deviceOMSetBlendState(void *face, void *stateFace, const float blendFactor[4], UINT sampleMask) {
  DeviceObject *device = asDevice(face);
  device->state.blendState = stateFace ? asState(stateFace)->keeper : nullptr;
  if (blendFactor) std::memcpy(device->state.blendFactor, blendFactor, sizeof(device->state.blendFactor));
  device->state.sampleMask = sampleMask;
}
void OV_STDCALL deviceOMSetDepthStencilState(void *face, void *stateFace, UINT stencilRef) {
  DeviceObject *device = asDevice(face);
  device->state.depthStencilState = stateFace ? asState(stateFace)->keeper : nullptr;
  device->state.stencilRef = stencilRef;
}
void OV_STDCALL deviceIASetPrimitiveTopology(void *face, u32 topology) {
  asDevice(face)->state.primitiveTopology = topology;
}
void OV_STDCALL deviceIASetVertexBuffers(void *face, UINT startSlot, UINT numBuffers, void *const *buffers,
                                         const UINT *strides, const UINT *offsets) {
  DeviceObject *device = asDevice(face);
  if (numBuffers == 0 || startSlot >= 16) return;
  const UINT count = std::min(numBuffers, 16u - startSlot);
  for (UINT i = 0; i < count; ++i) {
    const UINT slot = startSlot + i;
    device->state.vertexBuffers[slot] = (buffers && buffers[i]) ? asBuffer(buffers[i])->keeper : nullptr;
    device->state.vertexStrides[slot] = strides ? strides[i] : 0;
    device->state.vertexOffsets[slot] = offsets ? offsets[i] : 0;
  }
}
void OV_STDCALL deviceIASetIndexBuffer(void *face, void *buffer, u32 format, UINT offset) {
  DeviceObject *device = asDevice(face);
  if (buffer && format != 57u && format != 42u) return;
  device->state.indexBuffer = buffer ? asBuffer(buffer)->keeper : nullptr;
  device->state.indexFormat = buffer ? format : 0;
  device->state.indexOffset = buffer ? offset : 0;
}
void OV_STDCALL deviceIASetInputLayout(void *face, void *layout) { asDevice(face)->state.inputLayout = layout; }

bool buildVertices(DeviceObject *device, UINT start, UINT count, std::vector<BackendVertex> &out) {
  out.clear();
  if (count == 0) return false;
  BufferObject *vb = device->state.vertexBuffers[0].get();
  const UINT stride = device->state.vertexStrides[0];
  if (!vb) return false;
  const size_t expectedStride = sizeof(BackendVertex);
  if (stride != 0 && stride != expectedStride) return false; // unsupported layout; documented
  const u64 off64 = static_cast<u64>(device->state.vertexOffsets[0]) +
                    static_cast<u64>(start) * expectedStride;
  const u64 need64 = static_cast<u64>(count) * expectedStride;
  if (off64 > static_cast<u64>(vb->bytes.size()) ||
      need64 > static_cast<u64>(vb->bytes.size()) - off64)
    return false;
  out.resize(count);
  std::memcpy(out.data(), vb->bytes.data() + static_cast<size_t>(off64),
              static_cast<size_t>(need64));
  return true;
}

void OV_STDCALL deviceDraw(void *face, UINT vertexCount, UINT startVertexLocation) {
  DeviceObject *device = asDevice(face);
  if (!device->backend || !device->state.rtvs[0]) return;
  ViewObject *view = device->state.rtvs[0].get();
  if (view->device != device || !view->resource) return;
  Texture2DObject *target = view->resource.get();
  if (!target->renderTargetHandle && !target->isBackBuffer) return;
  // This shim has no D3D10 shader execution or per-slot pixel outputs. Do not
  // silently approximate a multi-target draw by writing only RTV[0].
  for (size_t i = 1; i < (sizeof(device->state.rtvs) / sizeof(device->state.rtvs[0])); ++i)
    if (device->state.rtvs[i]) return;
  std::vector<BackendVertex> verts;
  if (!buildVertices(device, startVertexLocation, vertexCount, verts)) return;
  applyState(device);
  if (device->backend->drawRenderTarget(target->renderTargetHandle,
                                        translateTopology(device->state.primitiveTopology),
                                        verts.data(), verts.size()) == Status::Ok)
    syncTextureMirror(target);
}

void OV_STDCALL deviceDrawIndexed(void *face, UINT indexCount, UINT startIndexLocation, i32 baseVertexLocation) {
  DeviceObject *device = asDevice(face);
  if (indexCount == 0 || !device->backend || !device->state.rtvs[0]) return;
  ViewObject *view = device->state.rtvs[0].get();
  if (view->device != device || !view->resource) return;
  Texture2DObject *target = view->resource.get();
  if (!target->renderTargetHandle && !target->isBackBuffer) return;
  // Multi-RTV shader outputs cannot be reconstructed without D3D10 shader
  // execution; keep the output deterministic instead of dropping later RTVs.
  for (size_t i = 1; i < (sizeof(device->state.rtvs) / sizeof(device->state.rtvs[0])); ++i)
    if (device->state.rtvs[i]) return;
  BufferObject *ib = device->state.indexBuffer.get();
  BufferObject *vb = device->state.vertexBuffers[0].get();
  if (!ib || !vb) return;
  const UINT stride = device->state.vertexStrides[0];
  if (stride != 0 && stride != sizeof(BackendVertex)) return;
  if (device->state.indexFormat != 42u && device->state.indexFormat != 57u) return;
  const size_t idxSize = device->state.indexFormat == 42u ? 4u : 2u;
  const u64 ibSize = static_cast<u64>(ib->bytes.size());
  const u64 firstIndexOffset = static_cast<u64>(device->state.indexOffset) +
                               static_cast<u64>(startIndexLocation) * idxSize;
  const u64 indexBytes = static_cast<u64>(indexCount) * idxSize;
  if (firstIndexOffset > ibSize || indexBytes > ibSize - firstIndexOffset)
    return;
  std::vector<u32> indices(indexCount);
  for (UINT i = 0; i < indexCount; ++i) {
    const u64 idxOff = firstIndexOffset + static_cast<u64>(i) * idxSize;
    u32 idx = 0;
    if (idxSize == 2) {
      u16 v;
      std::memcpy(&v, ib->bytes.data() + static_cast<size_t>(idxOff), 2);
      idx = v;
    } else {
      std::memcpy(&idx, ib->bytes.data() + static_cast<size_t>(idxOff), 4);
    }
    const std::int64_t finalIdx =
        static_cast<std::int64_t>(idx) + static_cast<std::int64_t>(baseVertexLocation);
    if (finalIdx < 0) return;
    indices[i] = static_cast<u32>(finalIdx);
  }
  // Find max index to build vertex array
  u32 maxIdx = 0;
  for (u32 idx : indices) maxIdx = std::max(maxIdx, idx);
  if (maxIdx == UINT_MAX) return;
  std::vector<BackendVertex> verts;
  if (!buildVertices(device, 0, maxIdx + 1, verts)) return;
  applyState(device);
  if (device->backend->drawRenderTarget(target->renderTargetHandle,
                                        translateTopology(device->state.primitiveTopology),
                                        verts.data(), verts.size(), 0,
                                        indices.data(), indices.size()) == Status::Ok)
    syncTextureMirror(target);
}

HRESULT OV_STDCALL swapChainPresent(void *face, UINT syncInterval, UINT flags) {
  if (syncInterval > 4)
    return abi10::DXGI_ERROR_INVALID_CALL;
  if (flags == abi10::DXGI_PRESENT_TEST)
    return S_OK;
  if (flags != 0 || syncInterval != 0)
    return abi10::DXGI_ERROR_UNSUPPORTED;

  SwapChainObject *sc = asSwapChain(face);
  DeviceObject *device = sc->device;
  if (!device || !device->backend) {
    sc->lastPresentPath = "error-no-backend";
    return E_FAIL;
  }
  // Present is owned by the selected backend regardless of its label.
  Status st = device->backend->presentRenderTarget(
      sc->backBuffer ? sc->backBuffer->renderTargetHandle : 0);
  if (st != Status::Ok) {
    sc->lastPresentPath = "error-backend-present";
    return hresultFromStatus(st);
  }

  sc->lastPresentPath = device->presentPath;
  // Copy only when the backend actually exposes a CPU front surface.
  Surface *front = device->backend->frontSurface();
  if (front && front->valid()) {
    if (!sc->front.valid() || sc->front.width() != front->width() ||
        sc->front.height() != front->height())
      sc->front.create(front->width(), front->height(), PixelFormat::ARGB8888);
    ov::BlitFlags flags;
    sc->front.blit(*front, {0, 0, front->width(), front->height()},
                   {0, 0, front->width(), front->height()}, flags);
  }
  if (sc->backBuffer) {
    if (sc->backBuffer->renderTargetHandle != 0) {
      syncTextureMirror(sc->backBuffer.get());
    } else if (front && front->valid() && sc->backBuffer->surface.valid()) {
      // Legacy backends expose only their implicit target/front surface. Preserve
      // the old CPU mirror readback path while routing explicit targets directly.
      ov::BlitFlags flags;
      sc->backBuffer->surface.blit(*front, {0, 0, front->width(), front->height()},
                                   {0, 0, sc->backBuffer->surface.width(),
                                    sc->backBuffer->surface.height()}, flags);
    }
  }
  return S_OK;
}

HRESULT OV_STDCALL swapChainGetBuffer(void *face, UINT bufferIdx, const Guid &riid, void **surface) {
  if (!surface) return E_INVALIDARG;
  *surface = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (bufferIdx != 0 || !sc->backBuffer) return E_INVALIDARG;
  return textureQuery(&sc->backBuffer->face, riid, surface);
}
HRESULT OV_STDCALL swapChainGetDesc(void *face, abi10::DXGI_SWAP_CHAIN_DESC *desc) {
  if (!desc) return E_INVALIDARG;
  *desc = asSwapChain(face)->desc;
  return S_OK;
}

HRESULT OV_STDCALL swapChainResizeBuffers(void *face, UINT bufferCount, UINT width, UINT height,
                                          u32 newFormat, UINT flags) {
  SwapChainObject *sc = asSwapChain(face);
  if (!sc || !sc->device || !sc->device->backend)
    return E_FAIL;
  if ((bufferCount != 0 && bufferCount != 1) || flags != 0 ||
      (newFormat != 0 && newFormat != sc->desc.bufferDesc.format))
    return abi10::DXGI_ERROR_UNSUPPORTED;
  const UINT newWidth = width ? width : sc->desc.bufferDesc.width;
  const UINT newHeight = height ? height : sc->desc.bufferDesc.height;
  if (!newWidth || !newHeight || newWidth > 8192 || newHeight > 8192)
    return E_INVALIDARG;
  if (!sc->backBuffer || sc->backBuffer->mapped || sc->backBuffer->refs != 1 ||
      sc->backBuffer.use_count() != 2)
    return abi10::DXGI_ERROR_INVALID_CALL;

  Surface nextMirror;
  Surface nextFront;
  if (!nextMirror.create(static_cast<int>(newWidth), static_cast<int>(newHeight),
                         PixelFormat::ARGB8888) ||
      !nextFront.create(static_cast<int>(newWidth), static_cast<int>(newHeight),
                        PixelFormat::ARGB8888))
    return E_OUTOFMEMORY;

  Texture2DObject *buffer = sc->backBuffer.get();
  const BackendRenderTargetDesc targetDesc{static_cast<int>(newWidth),
                                            static_cast<int>(newHeight),
                                            PixelFormat::ARGB8888};
  Status status = buffer->renderTargetHandle
                      ? sc->device->backend->resizeRenderTarget(buffer->renderTargetHandle, targetDesc)
                      : sc->device->backend->resize(static_cast<int>(newWidth),
                                                    static_cast<int>(newHeight));
  if (status != Status::Ok)
    return hresultFromStatus(status);
  buffer->surface = std::move(nextMirror);
  buffer->desc.width = newWidth;
  buffer->desc.height = newHeight;
  sc->front = std::move(nextFront);
  sc->desc.bufferDesc.width = newWidth;
  sc->desc.bufferDesc.height = newHeight;
  if (sc->device->state.numViewports == 0) {
    sc->device->state.viewports[0] = {0, 0, newWidth, newHeight, 0.0f, 1.0f};
    sc->device->state.numViewports = 1;
  }
  return S_OK;
}
HRESULT OV_STDCALL swapChainGetDevice(void *face, const Guid &riid, void **deviceOut) {
  if (!deviceOut) return E_INVALIDARG;
  *deviceOut = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (!sc->device) return E_NOINTERFACE;
  return deviceQuery(&sc->device->face, riid, deviceOut);
}

HRESULT OV_STDCALL deviceCreateBuffer(void *face, const abi10::D3D10_BUFFER_DESC *desc,
                                      const abi10::D3D10_SUBRESOURCE_DATA *initialData, void **out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!desc) return E_INVALIDARG;
  *out = &createBuffer(asDevice(face), desc, initialData)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateTexture2D(void *face, const abi10::D3D10_TEXTURE2D_DESC *desc,
                                         const abi10::D3D10_SUBRESOURCE_DATA *initialData, void **out) {
  if (!out || !face || !desc) return E_INVALIDARG;
  *out = nullptr;
  Status status = Status::Ok;
  Texture2DObject *texture = createTexture2D(asDevice(face), desc, initialData, false, &status);
  if (!texture)
    return hresultFromStatus(status);
  *out = &texture->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateRenderTargetView(void *face, void *resource, void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!resource) return E_INVALIDARG;
  DeviceObject *device = asDevice(face);
  Texture2DObject *texture = asTexture(resource);
  if (texture->device != device || (!texture->renderTargetHandle && !texture->isBackBuffer))
    return abi10::DXGI_ERROR_UNSUPPORTED;
  *out = &createView(device, ViewKind::RTV, texture, desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateDepthStencilView(void *face, void *resource, void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!resource) return E_INVALIDARG;
  *out = &createView(asDevice(face), ViewKind::DSV, asTexture(resource), desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateShaderResourceView(void *face, void *resource, void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!resource) return E_INVALIDARG;
  *out = &createView(asDevice(face), ViewKind::SRV, asTexture(resource), desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateBlendState(void *face, const void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Blend, desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateDepthStencilState(void *face, const void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::DepthStencil, desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateRasterizerState(void *face, const void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Rasterizer, desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateSamplerState(void *face, const void *desc, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Sampler, desc)->face;
  return S_OK;
}
HRESULT OV_STDCALL deviceCreateInputLayout(void *, const void *elements, UINT numElements,
                                           const void *shaderBytecode, size_t bytecodeLength,
                                           void **out) {
  if (out) *out = nullptr;
  if (!out || !elements || numElements == 0 || !shaderBytecode || bytecodeLength == 0)
    return E_INVALIDARG;
  return E_NOTIMPL;
}
HRESULT OV_STDCALL deviceCreateVertexShader(void *, const void *bytecode,
                                            size_t bytecodeLength, void **out) {
  if (out) *out = nullptr;
  if (!out || !bytecode || bytecodeLength == 0)
    return E_INVALIDARG;
  return E_NOTIMPL;
}
HRESULT OV_STDCALL deviceCreatePixelShader(void *, const void *bytecode,
                                           size_t bytecodeLength, void **out) {
  if (out) *out = nullptr;
  if (!out || !bytecode || bytecodeLength == 0)
    return E_INVALIDARG;
  return E_NOTIMPL;
}
UINT OV_STDCALL deviceGetCreationFlags(void *) { return 0; }
HRESULT OV_STDCALL deviceGetDeviceRemovedReason(void *) { return S_OK; }

void OV_STDCALL deviceClearState(void *face) {
  DeviceObject *device = asDevice(face);
  device->state = DeviceState{};
}
void OV_STDCALL deviceFlush(void *) {}

const Slot deviceSlots[98] = {
  {2, RET_HRESULT},{0, RET_UINT},{0, RET_UINT},{3, RET_VOID},{3, RET_VOID},{1, RET_VOID},{3, RET_VOID},
  {1, RET_VOID},{3, RET_VOID},{2, RET_VOID},{3, RET_VOID},{1, RET_VOID},{5, RET_VOID},{3, RET_VOID},
  {5, RET_VOID},{4, RET_VOID},{3, RET_VOID},{1, RET_VOID},{1, RET_VOID},{3, RET_VOID},{3, RET_VOID},
  {2, RET_VOID},{3, RET_VOID},{3, RET_VOID},{3, RET_VOID},{3, RET_VOID},{2, RET_VOID},{3, RET_VOID},
  {0, RET_VOID},{1, RET_VOID},{2, RET_VOID},{2, RET_VOID},{8, RET_VOID},{2, RET_VOID},{6, RET_VOID},
  {2, RET_VOID},{4, RET_VOID},{1, RET_VOID},{5, RET_VOID},{3, RET_VOID},{3, RET_VOID},{1, RET_VOID},
  {3, RET_VOID},{1, RET_VOID},{3, RET_VOID},{1, RET_VOID},{5, RET_VOID},{3, RET_VOID},{3, RET_VOID},
  {1, RET_VOID},{1, RET_VOID},{3, RET_VOID},{3, RET_VOID},{2, RET_VOID},{3, RET_VOID},{3, RET_VOID},
  {3, RET_VOID},{3, RET_VOID},{2, RET_VOID},{3, RET_VOID},{1, RET_VOID},{2, RET_VOID},{2, RET_VOID},
  {0, RET_HRESULT},{1, RET_HRESULT},{0, RET_UINT},{3, RET_HRESULT},{3, RET_HRESULT},{2, RET_HRESULT},
  {0, RET_VOID},{0, RET_VOID},{3, RET_HRESULT},{3, RET_HRESULT},{3, RET_HRESULT},{3, RET_HRESULT},
  {3, RET_HRESULT},{3, RET_HRESULT},{3, RET_HRESULT},{5, RET_HRESULT},{3, RET_HRESULT},{3, RET_HRESULT},
  {6, RET_HRESULT},{3, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},
  {2, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},{3, RET_HRESULT},{1, RET_VOID},
  {9, RET_HRESULT},{0, RET_UINT},{3, RET_HRESULT},{2, RET_VOID},{2, RET_VOID},
};
const Slot swapChainSlots[18] = {
  {2, RET_HRESULT},{0, RET_UINT},{0, RET_UINT},{3, RET_HRESULT},{2, RET_HRESULT},{3, RET_HRESULT},
  {2, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},{3, RET_HRESULT},{2, RET_HRESULT},{2, RET_HRESULT},
  {1, RET_HRESULT},{5, RET_HRESULT},{1, RET_HRESULT},{1, RET_HRESULT},{1, RET_HRESULT},{1, RET_HRESULT},
};
const Slot bufferSlots[13] = {
  {2, RET_HRESULT},{0, RET_UINT},{0, RET_UINT},{1, RET_VOID},{3, RET_HRESULT},{3, RET_HRESULT},
  {2, RET_HRESULT},{1, RET_VOID},{1, RET_VOID},{0, RET_UINT},{3, RET_HRESULT},{0, RET_VOID},{1, RET_VOID},
};
const Slot texture2DSlots[13] = {
  {2, RET_HRESULT},{0, RET_UINT},{0, RET_UINT},{1, RET_VOID},{3, RET_HRESULT},{3, RET_HRESULT},
  {2, RET_HRESULT},{1, RET_VOID},{1, RET_VOID},{0, RET_UINT},{4, RET_HRESULT},{1, RET_VOID},{1, RET_VOID},
};
const Slot rtvSlots[9] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID},{1,RET_VOID}};
const Slot dsvSlots[9] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID},{1,RET_VOID}};
const Slot srvSlots[9] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID},{1,RET_VOID}};
const Slot blendSlots[8] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID}};
const Slot depthStencilSlots[8] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID}};
const Slot rasterizerSlots[8] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID}};
const Slot samplerSlots[8] = {{2,RET_HRESULT},{0,RET_UINT},{0,RET_UINT},{1,RET_VOID},{3,RET_HRESULT},{3,RET_HRESULT},{2,RET_HRESULT},{1,RET_VOID}};

void initVtables() {
  static bool done = false;
  if (done) return;
  done = true;

  fillSlots(DeviceObject::vtbl, deviceSlots, 98);
  set<0>(DeviceObject::vtbl, deviceQuery);
  set<1>(DeviceObject::vtbl, deviceAddRef);
  set<2>(DeviceObject::vtbl, deviceRelease);
  set<6>(DeviceObject::vtbl, devicePSSetSamplers);
  set<8>(DeviceObject::vtbl, deviceDrawIndexed);
  set<9>(DeviceObject::vtbl, deviceDraw);
  set<11>(DeviceObject::vtbl, deviceIASetInputLayout);
  set<12>(DeviceObject::vtbl, deviceIASetVertexBuffers);
  set<13>(DeviceObject::vtbl, deviceIASetIndexBuffer);
  set<18>(DeviceObject::vtbl, deviceIASetPrimitiveTopology);
  set<24>(DeviceObject::vtbl, deviceOMSetRenderTargets);
  set<25>(DeviceObject::vtbl, deviceOMSetBlendState);
  set<26>(DeviceObject::vtbl, deviceOMSetDepthStencilState);
  set<29>(DeviceObject::vtbl, deviceRSSetState);
  set<30>(DeviceObject::vtbl, deviceRSSetViewports);
  set<31>(DeviceObject::vtbl, deviceRSSetScissorRects);
  set<35>(DeviceObject::vtbl, deviceClearRenderTargetView);
  set<36>(DeviceObject::vtbl, deviceClearDepthStencilView);
  set<63>(DeviceObject::vtbl, deviceGetDeviceRemovedReason);
  set<66>(DeviceObject::vtbl, deviceGetPrivateData);
  set<67>(DeviceObject::vtbl, deviceSetPrivateData);
  set<68>(DeviceObject::vtbl, deviceSetPrivateDataInterface);
  set<69>(DeviceObject::vtbl, deviceClearState);
  set<70>(DeviceObject::vtbl, deviceFlush);
  set<71>(DeviceObject::vtbl, deviceCreateBuffer);
  set<73>(DeviceObject::vtbl, deviceCreateTexture2D);
  set<75>(DeviceObject::vtbl, deviceCreateShaderResourceView);
  set<76>(DeviceObject::vtbl, deviceCreateRenderTargetView);
  set<77>(DeviceObject::vtbl, deviceCreateDepthStencilView);
  set<78>(DeviceObject::vtbl, deviceCreateInputLayout);
  set<79>(DeviceObject::vtbl, deviceCreateVertexShader);
  set<82>(DeviceObject::vtbl, deviceCreatePixelShader);
  set<83>(DeviceObject::vtbl, deviceCreateBlendState);
  set<84>(DeviceObject::vtbl, deviceCreateDepthStencilState);
  set<85>(DeviceObject::vtbl, deviceCreateRasterizerState);
  set<86>(DeviceObject::vtbl, deviceCreateSamplerState);
  set<94>(DeviceObject::vtbl, deviceGetCreationFlags);

  fillSlots(SwapChainObject::vtbl, swapChainSlots, 18);
  set<0>(SwapChainObject::vtbl, swapChainQuery);
  set<1>(SwapChainObject::vtbl, swapChainAddRef);
  set<2>(SwapChainObject::vtbl, swapChainRelease);
  set<3>(SwapChainObject::vtbl, swapChainSetPrivateData);
  set<4>(SwapChainObject::vtbl, swapChainSetPrivateDataInterface);
  set<5>(SwapChainObject::vtbl, swapChainGetPrivateData);
  set<7>(SwapChainObject::vtbl, swapChainGetDevice);
  set<8>(SwapChainObject::vtbl, swapChainPresent);
  set<9>(SwapChainObject::vtbl, swapChainGetBuffer);
  set<12>(SwapChainObject::vtbl, swapChainGetDesc);
  set<13>(SwapChainObject::vtbl, swapChainResizeBuffers);

  fillSlots(Texture2DObject::vtbl, texture2DSlots, 13);
  set<0>(Texture2DObject::vtbl, textureQuery);
  set<1>(Texture2DObject::vtbl, textureAddRef);
  set<2>(Texture2DObject::vtbl, textureRelease);
  set<3>(Texture2DObject::vtbl, textureGetDevice);
  set<4>(Texture2DObject::vtbl, textureGetPrivateData);
  set<5>(Texture2DObject::vtbl, textureSetPrivateData);
  set<6>(Texture2DObject::vtbl, textureSetPrivateDataInterface);
  set<10>(Texture2DObject::vtbl, textureMap);
  set<11>(Texture2DObject::vtbl, textureUnmap);
  set<12>(Texture2DObject::vtbl, textureGetDesc);

  fillSlots(BufferObject::vtbl, bufferSlots, 13);
  set<0>(BufferObject::vtbl, bufferQuery);
  set<1>(BufferObject::vtbl, bufferAddRef);
  set<2>(BufferObject::vtbl, bufferRelease);
  set<3>(BufferObject::vtbl, bufferGetDevice);
  set<4>(BufferObject::vtbl, bufferGetPrivateData);
  set<5>(BufferObject::vtbl, bufferSetPrivateData);
  set<6>(BufferObject::vtbl, bufferSetPrivateDataInterface);
  set<10>(BufferObject::vtbl, bufferMap);
  set<11>(BufferObject::vtbl, bufferUnmap);
  set<12>(BufferObject::vtbl, bufferGetDesc);

  auto setupView = [](Vtbl &vt, const Slot *slots) {
    fillSlots(vt, slots, 9);
    set<0>(vt, viewQuery); set<1>(vt, viewAddRef); set<2>(vt, viewRelease);
    set<3>(vt, viewGetDevice); set<4>(vt, viewGetPrivateData); set<5>(vt, viewSetPrivateData);
    set<6>(vt, viewSetPrivateDataInterface); set<7>(vt, viewGetResource); set<8>(vt, viewGetDesc);
  };
  setupView(ViewObject::rtvVtbl, rtvSlots);
  setupView(ViewObject::dsvVtbl, dsvSlots);
  setupView(ViewObject::srvVtbl, srvSlots);

  auto setupState = [](Vtbl &vt, const Slot *slots) {
    fillSlots(vt, slots, 8);
    set<0>(vt, stateQuery); set<1>(vt, stateAddRef); set<2>(vt, stateRelease);
    set<3>(vt, stateGetDevice); set<4>(vt, stateGetPrivateData); set<5>(vt, stateSetPrivateData);
    set<6>(vt, stateSetPrivateDataInterface); set<7>(vt, stateGetDesc);
  };
  setupState(StateObject::blendVtbl, blendSlots);
  setupState(StateObject::depthStencilVtbl, depthStencilSlots);
  setupState(StateObject::rasterizerVtbl, rasterizerSlots);
  setupState(StateObject::samplerVtbl, samplerSlots);
}

} // namespace

Vtbl DeviceObject::vtbl{};
Vtbl SwapChainObject::vtbl{};
Vtbl Texture2DObject::vtbl{};
Vtbl BufferObject::vtbl{};
Vtbl ViewObject::rtvVtbl{};
Vtbl ViewObject::dsvVtbl{};
Vtbl ViewObject::srvVtbl{};
Vtbl StateObject::blendVtbl{};
Vtbl StateObject::depthStencilVtbl{};
Vtbl StateObject::rasterizerVtbl{};
Vtbl StateObject::samplerVtbl{};

DeviceObject *createDevice() {
  initVtables();
  auto *device = new DeviceObject();
  device->face = {&DeviceObject::vtbl, device};
  // Backend initialized lazily on swapchain creation or first use.
  device->backendKind = BackendKind::Software;
  device->backendReason = "Vulkan backend: not initialized";
  device->presentPath = "none";
  return device;
}

HRESULT validateSwapChainDesc(const abi10::DXGI_SWAP_CHAIN_DESC *desc) {
  if (!desc || desc->bufferDesc.width == 0 || desc->bufferDesc.height == 0 ||
      desc->bufferDesc.width > 8192 || desc->bufferDesc.height > 8192)
    return E_INVALIDARG;
  if (desc->bufferDesc.format != abi10::DXGI_FORMAT_R8G8B8A8_UNORM ||
      desc->sampleDesc.count != 1 || desc->sampleDesc.quality != 0 ||
      desc->bufferCount != 1 || desc->swapEffect != 0 || desc->flags != 0)
    return abi10::DXGI_ERROR_UNSUPPORTED;
  if ((desc->bufferUsage & abi10::DXGI_USAGE_RENDER_TARGET_OUTPUT) == 0)
    return E_INVALIDARG;
  return S_OK;
}

SwapChainObject *createSwapChain(DeviceObject *device, const abi10::DXGI_SWAP_CHAIN_DESC *desc) {
  initVtables();
  auto *sc = new SwapChainObject();
  sc->face = {&SwapChainObject::vtbl, sc};
  sc->device = device;
  if (device) deviceAddRef(&device->face);
  if (desc) sc->desc = *desc;

  const int w = static_cast<int>(sc->desc.bufferDesc.width ? sc->desc.bufferDesc.width : 1);
  const int h = static_cast<int>(sc->desc.bufferDesc.height ? sc->desc.bufferDesc.height : 1);
  if (device) {
    const Status status = ensureBackend(device, w, h, sc->desc.outputWindow);
    if (status != Status::Ok) {
      deviceRelease(&device->face);
      delete sc;
      return nullptr;
    }
  }

  abi10::D3D10_TEXTURE2D_DESC texDesc{};
  texDesc.width = static_cast<u32>(w);
  texDesc.height = static_cast<u32>(h);
  texDesc.mipLevels = 1;
  texDesc.arraySize = 1;
  texDesc.format = sc->desc.bufferDesc.format ? sc->desc.bufferDesc.format : abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  texDesc.sampleDesc.count = sc->desc.sampleDesc.count ? sc->desc.sampleDesc.count : 1;
  texDesc.usage = abi10::D3D10_USAGE_DEFAULT;
  texDesc.bindFlags = sc->desc.bufferUsage;
  Status backBufferStatus = Status::Ok;
  Texture2DObject *bb = createTexture2D(device, &texDesc, nullptr, true, &backBufferStatus);
  if (!bb) {
    if (device) deviceRelease(&device->face);
    delete sc;
    return nullptr;
  }
  sc->backBuffer = bb->keeper;
  if (device && device->backBufferRef)
    device->backBufferRef.reset();
  sc->front.create(w, h, PixelFormat::ARGB8888);
  sc->lastPresentPath = device ? device->presentPath : "none";
  return sc;
}

} // namespace d3d10

using namespace d3d10;

extern "C" {

OV_EXPORT const char *OV_STDCALL D3D10GetSwapChainPresentPath(void *swapChain) {
  if (!swapChain) return "error";
  return static_cast<SwapChainObject *>(static_cast<Face *>(swapChain)->object)->lastPresentPath.c_str();
}

OV_EXPORT HRESULT OV_STDCALL D3D10CreateDevice(void *adapter, u32 driverType, void *swrast, u32 flags,
                                               u32 sdkVersion, void **device) {
  if (!device) return E_INVALIDARG;
  *device = nullptr;
  if (sdkVersion != abi10::D3D10_SDK_VERSION) return E_INVALIDARG;
  if (adapter ||
      (driverType != abi10::D3D10_DRIVER_TYPE_UNKNOWN &&
       driverType != abi10::D3D10_DRIVER_TYPE_HARDWARE) ||
      swrast || flags != 0)
    return abi10::DXGI_ERROR_UNSUPPORTED;
  DeviceObject *dev = d3d10::createDevice();
  const Status status = ensureBackend(dev, 1, 1);
  if (status != Status::Ok) {
    deviceRelease(&dev->face);
    return hresultFromStatus(status);
  }
  *device = &dev->face;
  return S_OK;
}

OV_EXPORT HRESULT OV_STDCALL D3D10CreateDeviceAndSwapChain(void *adapter, u32 driverType, void *swrast,
                                                           u32 flags, u32 sdkVersion,
                                                           abi10::DXGI_SWAP_CHAIN_DESC *swapChainDesc,
                                                           void **swapChain, void **device) {
  if (swapChain) *swapChain = nullptr;
  if (device) *device = nullptr;
  if (!swapChain || !device || sdkVersion != abi10::D3D10_SDK_VERSION)
    return E_INVALIDARG;
  if (adapter ||
      (driverType != abi10::D3D10_DRIVER_TYPE_UNKNOWN &&
       driverType != abi10::D3D10_DRIVER_TYPE_HARDWARE) ||
      swrast || flags != 0)
    return abi10::DXGI_ERROR_UNSUPPORTED;
  const HRESULT validation = d3d10::validateSwapChainDesc(swapChainDesc);
  if (validation != S_OK)
    return validation;

  DeviceObject *dev = d3d10::createDevice();
  SwapChainObject *sc = d3d10::createSwapChain(dev, swapChainDesc);
  if (!sc) {
    deviceRelease(&dev->face);
    return E_FAIL;
  }
  *device = &dev->face;
  *swapChain = &sc->face;
  return S_OK;
}

} // extern "C"

} // namespace ov
