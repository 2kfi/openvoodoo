#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d12_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <algorithm>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <vector>

namespace ov {
namespace d3d12 {

using Vtbl = compat::Vtbl<64>;
using compat::fillStubs;
using compat::set;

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

inline HRESULT privateDataSet(PrivateDataStore &store, const Guid &guid, UINT dataSize,
                              const void *data) {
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

inline HRESULT privateDataSetInterface(PrivateDataStore &store, const Guid &guid,
                                       const void *iface) {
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

inline HRESULT privateDataGet(const PrivateDataStore &store, const Guid &guid, UINT *dataSize,
                              void *data) {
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

struct Device;
struct Resource;
struct DescriptorHeap;
struct CommandAllocator;
struct CommandList;
struct CommandQueue;
struct Debug;
struct PipelineState;
struct RootSignature;
struct Fence;
struct QueryHeap;
struct NativeHeap;

enum class ObjectKind {
  Device,
  Resource,
  DescriptorHeap,
  CommandAllocator,
  CommandList,
  CommandQueue,
  Debug,
  PipelineState,
  RootSignature,
  Fence,
  QueryHeap,
  NativeHeap
};

// Values and GUIDs below follow d3d12.h; the compat header only publishes the
// subset needed by the legacy output path.
constexpr Guid IID_ID3D12PipelineState = {
    0x765a30f3, 0xf624, 0x4c6f, {0xa8, 0x28, 0xac, 0xe9, 0x48, 0x62, 0x24, 0x45}};
constexpr Guid IID_ID3D12RootSignature = {
    0xc54a6b66, 0x72df, 0x4ee8, {0x8b, 0xe5, 0xa9, 0x46, 0xa1, 0x42, 0x92, 0x14}};
constexpr Guid IID_ID3D12Fence = {
    0x0a753dcf, 0xc4d8, 0x4b91, {0xad, 0xf6, 0xbe, 0x5a, 0x60, 0xd9, 0x5a, 0x76}};
constexpr Guid IID_ID3D12QueryHeap = {
    0x0d9658ae, 0xed45, 0x469e, {0xa6, 0x1d, 0x97, 0x0e, 0xc5, 0x83, 0xca, 0xb4}};
constexpr Guid IID_ID3D12Heap = {
    0x6b3b2502, 0x6e51, 0x45b3, {0x90, 0xee, 0x98, 0x84, 0x26, 0x5e, 0x8d, 0xf3}};

constexpr u32 CommandListTypeBundle = 1;
constexpr u32 TopologyPointList = 1;
constexpr u32 TopologyLineList = 2;
constexpr u32 TopologyLineStrip = 3;
constexpr u32 TopologyTriangleStrip = 5;
constexpr u32 TopologyTriangleFan = 6;
constexpr u32 DXGI_FORMAT_R32_UINT = 0x2a;
constexpr u32 DXGI_FORMAT_R16_UINT = 0x39;

constexpr u32 FillWireframe = 2;
constexpr u32 FillSolid = 3;
constexpr u32 CullNone = 1;
constexpr u32 CullFront = 2;
constexpr u32 CullBack = 3;
constexpr u32 BlendZero = 1;
constexpr u32 BlendOne = 2;
constexpr u32 BlendSrcColor = 3;
constexpr u32 BlendOpAdd = 1;
constexpr u32 DepthWriteAll = 1;

struct RenderTargetBlendLite {
  u32 blendEnable;
  u32 logicOpEnable;
  u32 srcBlend;
  u32 destBlend;
  u32 blendOp;
  u32 srcBlendAlpha;
  u32 destBlendAlpha;
  u32 blendOpAlpha;
  u32 logicOp;
  u8 writeMask;
  u8 padding[3];
};
static_assert(sizeof(RenderTargetBlendLite) == 40, "D3D12_RENDER_TARGET_BLEND_DESC layout");

struct BlendDescLite {
  u32 alphaToCoverage;
  u32 independentBlend;
  RenderTargetBlendLite target[8];
};
static_assert(sizeof(BlendDescLite) == 328, "D3D12_BLEND_DESC layout");

struct RasterizerDescLite {
  u32 fillMode;
  u32 cullMode;
  u32 frontCounterClockwise;
  i32 depthBias;
  float depthBiasClamp;
  float slopeScaledDepthBias;
  u32 depthClipEnable;
  u32 multisampleEnable;
  u32 antialiasedLineEnable;
  u32 forcedSampleCount;
  u32 conservativeRaster;
};
static_assert(sizeof(RasterizerDescLite) == 44, "D3D12_RASTERIZER_DESC layout");

struct DepthStencilOpLite {
  u32 failOp;
  u32 depthFailOp;
  u32 passOp;
  u32 func;
};

struct DepthStencilDescLite {
  u32 depthEnable;
  u32 depthWriteMask;
  u32 depthFunc;
  u32 stencilEnable;
  u8 stencilReadMask;
  u8 stencilWriteMask;
  u8 padding[2];
  DepthStencilOpLite front;
  DepthStencilOpLite back;
};
static_assert(sizeof(DepthStencilDescLite) == 52, "D3D12_DEPTH_STENCIL_DESC layout");

struct ShaderByteCodeLite {
  const void *bytecode;
  size_t length;
};

struct StreamOutputLite {
  const void *declaration;
  u32 entryCount;
  u32 padding0;
  const void *strides;
  u32 strideCount;
  u32 rasterizedStream;
};

struct PipelineDescPrefix {
  const void *rootSignature;
  ShaderByteCodeLite vs;
  ShaderByteCodeLite ps;
  ShaderByteCodeLite ds;
  ShaderByteCodeLite hs;
  ShaderByteCodeLite gs;
  StreamOutputLite streamOutput;
  BlendDescLite blend;
  u32 sampleMask;
  u32 padding0;
  RasterizerDescLite rasterizer;
  DepthStencilDescLite depthStencil;
};
static_assert(sizeof(PipelineDescPrefix) == (sizeof(void *) == 8 ? 552u : 500u),
              "D3D12_GRAPHICS_PIPELINE_STATE_DESC prefix");

struct IndexBufferViewLite {
  u64 location;
  u32 sizeInBytes;
  u32 format;
};

struct BufferRangeLite {
  size_t begin;
  size_t end;
};

struct SubresourceFootprintLite {
  u32 format;
  u32 width;
  u32 height;
  u32 depth;
  u32 rowPitch;
};

struct PlacedFootprintLite {
  u64 offset;
  SubresourceFootprintLite footprint;
};

struct TextureCopyLocationLite {
  void *resource;
  u32 type;
  u32 padding0;
  PlacedFootprintLite placed;
};

// Published layouts: D3D12_HEAP_DESC (SizeInBytes, Properties, Alignment,
// Flags) and D3D12_QUERY_HEAP_DESC (Type, Count, NodeMask).
struct NativeHeapDescLite {
  u64 sizeInBytes;
  abi::D3D12HeapProperties properties;
  u64 alignment;
  u32 flags;
};

struct QueryHeapDescLite {
  u32 type;
  u32 count;
  u32 nodeMask;
};
static_assert(sizeof(QueryHeapDescLite) == 12, "D3D12_QUERY_HEAP_DESC layout");

struct VertexUpload {
  std::shared_ptr<Backend> backend;
  u64 handle = 0;
  ~VertexUpload() {
    if (backend && handle)
      backend->destroyResource(handle);
  }
};

enum class ViewKind { None, RenderTarget, ShaderResource, UnorderedAccess, DepthStencil, Constant, Sampler };

struct Descriptor {
  std::shared_ptr<Resource> resource;
  ViewKind kind = ViewKind::None;
};
constexpr size_t DescriptorStride = sizeof(Descriptor);

struct Device {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  std::shared_ptr<Backend> backend;
  BackendKind backendKind = BackendKind::Software;
  const char *backendReason = "backend factory unavailable";
  bool backendReady = false;
  BackendState state{};
  std::vector<std::weak_ptr<Resource>> resources;
  std::vector<std::weak_ptr<DescriptorHeap>> heaps;
  std::shared_ptr<Device> keeper;
  PrivateDataStore privateData;
};

struct Resource {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  Surface surface;
  abi::D3D12ResourceDesc desc{};
  u32 dimension = 0;
  u32 format = 0;
  std::shared_ptr<Backend> backend;
  u64 backendHandle = 0;
  std::weak_ptr<Device> device;
  std::shared_ptr<Resource> keeper;

  ~Resource() {
    if (backend && backendHandle)
      backend->destroyResource(backendHandle);
  }
};

struct DescriptorHeap {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  abi::D3D12DescriptorHeapDesc desc{};
  std::vector<Descriptor> descriptors;
  size_t stride = 0;
  std::weak_ptr<Device> device;
  std::shared_ptr<DescriptorHeap> keeper;
};

struct CommandAllocator {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  u32 type = 0;
  std::shared_ptr<CommandAllocator> keeper;
};

struct CommandList {
  struct Command {
    enum class Kind { Clear, Draw, CopyResource, CopyBuffer, CopyTexture, Resolve } kind = Kind::Clear;
    std::shared_ptr<Resource> target;
    std::shared_ptr<Resource> source;
    Color color{};
    float depth = 1.0f;
    BackendState state{};
    BackendPrimitive primitive = BackendPrimitive::TriangleList;
    Rect viewport{0, 0, 0, 0};
    Rect scissor{0, 0, 0, 0};
    bool hasViewport = false;
    bool hasScissor = false;
    std::vector<Vertex> vertices;
    std::shared_ptr<VertexUpload> upload;
    size_t destOffset = 0;
    size_t srcOffset = 0;
    size_t bytes = 0;
  };

  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  u32 type = 0;
  bool closed = false;
  u32 topology = 0;
  BackendState state{};
  BackendPrimitive primitive = BackendPrimitive::TriangleList;
  std::shared_ptr<Resource> vertexBuffer;
  std::shared_ptr<Resource> indexBuffer;
  size_t vertexOffset = 0;
  size_t indexOffset = 0;
  u32 vertexSize = 0;
  u32 indexSize = 0;
  u32 vertexStride = 0;
  u32 indexFormat = 0;
  std::shared_ptr<Resource> renderTarget;
  Rect viewport{0, 0, 0, 0};
  Rect scissor{0, 0, 0, 0};
  bool hasViewport = false;
  bool hasScissor = false;
  float blendFactor[4] = {0, 0, 0, 0};
  u32 stencilRef = 0;
  std::shared_ptr<PipelineState> pipeline;
  std::shared_ptr<RootSignature> rootSignature;
  std::vector<std::shared_ptr<DescriptorHeap>> heaps;
  std::vector<Command> commands;
  std::weak_ptr<CommandAllocator> allocator;
  std::weak_ptr<Device> device;
  std::shared_ptr<CommandList> keeper;
};

struct CommandQueue {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  abi::D3D12CommandQueueDesc desc{};
  std::shared_ptr<CommandQueue> keeper;
};

struct Debug {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  std::shared_ptr<Debug> keeper;
};

struct PipelineState {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  BackendState state{};
  BackendPrimitive primitive = BackendPrimitive::TriangleList;
  std::vector<u8> cachedBlob;
  std::shared_ptr<PipelineState> keeper;
};

struct RootSignature {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  std::vector<u8> blob;
  std::shared_ptr<RootSignature> keeper;
};

struct Fence {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  std::mutex mutex;
  std::condition_variable changed;
  u64 value = 0;
  std::shared_ptr<Fence> keeper;
};

struct QueryHeap {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  u32 type = 0;
  u32 count = 0;
  std::shared_ptr<QueryHeap> keeper;
};

struct NativeHeap {
  static Vtbl vtbl;
  Face face{};
  ULONG refs = 1;
  NativeHeapDescLite desc{};
  std::shared_ptr<NativeHeap> keeper;
};

namespace {

template <typename T> T *as(void *face, const Vtbl *expected) {
  if (!face)
    return nullptr;
  auto *header = static_cast<Face *>(face);
  return header->vtbl == expected ? static_cast<T *>(header->object) : nullptr;
}

bool supports(const Guid &iid, std::initializer_list<const Guid *> ids) {
  for (const Guid *candidate : ids)
    if (iid == *candidate)
      return true;
  return false;
}

HRESULT query(void *face, const Guid &iid, void **result,
              std::initializer_list<const Guid *> ids, ULONG(OV_STDCALL *addRef)(void *)) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  if (!supports(iid, ids))
    return E_NOINTERFACE;
  *result = face;
  addRef(face);
  return S_OK;
}

template <typename T> ULONG release(T *object) {
  if (!object || object->refs == 0)
    return 0;
  const ULONG refs = --object->refs;
  if (refs == 0)
    object->keeper.reset();
  return refs;
}

size_t surfaceBytes(const Surface &surface) { return surface.pitch() * surface.height(); }

template <typename T> void track(std::vector<std::weak_ptr<T>> &list, const std::shared_ptr<T> &item) {
  list.erase(std::remove_if(list.begin(), list.end(),
                            [](const std::weak_ptr<T> &weak) { return weak.expired(); }),
             list.end());
  list.push_back(item);
}

bool validHeapType(u32 type) {
  return type == abi::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
         type == abi::D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
         type == abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV ||
         type == abi::D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
}

UINT heapIncrement(u32 type) {
  return validHeapType(type) ? static_cast<UINT>(DescriptorStride) : 0;
}

bool validQueryHeapType(u32 type) {
  return type <= 5 || type == 7; // 6 is not a defined D3D12_QUERY_HEAP_TYPE
}

Resource *findResource(Device *device, u64 address) {
  if (!device)
    return nullptr;
  for (const auto &weak : device->resources) {
    auto resource = weak.lock();
    if (!resource)
      continue;
    const u64 base = reinterpret_cast<u64>(resource->surface.pixels());
    const u64 bytes = static_cast<u64>(surfaceBytes(resource->surface));
    if (address >= base && address - base < bytes)
      return resource.get();
  }
  return nullptr;
}

struct DescriptorLoc {
  Descriptor *entry = nullptr;
  DescriptorHeap *heap = nullptr;
  size_t index = 0;
};

DescriptorLoc resolveCpuDescriptor(Device *device, abi::D3D12CpuDescriptorHandle handle) {
  DescriptorLoc loc;
  if (!device || !handle.ptr)
    return loc;
  for (const auto &weak : device->heaps) {
    auto owner = weak.lock();
    if (!owner || owner->descriptors.empty() || owner->stride == 0)
      continue;
    const size_t base = reinterpret_cast<size_t>(owner->descriptors.data());
    if (handle.ptr < base)
      continue;
    const size_t offset = handle.ptr - base;
    if (offset % owner->stride == 0) {
      const size_t index = offset / owner->stride;
      if (index < owner->descriptors.size())
        return {&owner->descriptors[index], owner.get(), index};
    }
  }
  return loc;
}

DescriptorLoc resolveGpuDescriptor(Device *device, abi::D3D12GpuDescriptorHandle handle) {
  return resolveCpuDescriptor(device, {static_cast<size_t>(handle.ptr)});
}

struct DescriptorSpan {
  Descriptor *first = nullptr;
  size_t count = 0;
};

DescriptorSpan resolveDescriptorSpan(Device *device, abi::D3D12CpuDescriptorHandle handle,
                                     UINT count) {
  DescriptorLoc loc = resolveCpuDescriptor(device, handle);
  if (!loc.entry || !loc.heap || count == 0)
    return {};
  if (loc.index > loc.heap->descriptors.size() ||
      static_cast<size_t>(count) > loc.heap->descriptors.size() - loc.index)
    return {};
  return {loc.entry, count};
}

Color clearColor(const float color[4]) {
  auto channel = [](float value) -> u8 {
    if (std::isnan(value) || value <= 0.0f)
      return 0;
    return static_cast<u8>(std::min(255.0f, std::min(1.0f, value) * 255.0f));
  };
  return {channel(color[0]), channel(color[1]), channel(color[2]), channel(color[3])};
}

Rect clampRect(float x, float y, float width, float height) {
  auto clamp = [](float value) {
    return static_cast<int>(std::max(-32768.0f, std::min(32767.0f, std::floor(value))));
  };
  return {clamp(x), clamp(y), clamp(x + width), clamp(y + height)};
}

Rect clampToExtent(const Rect &rect, int width, int height) {
  auto clampX = [width](int value) { return std::max(0, std::min(width, value)); };
  auto clampY = [height](int value) { return std::max(0, std::min(height, value)); };
  return {clampX(rect.left), clampY(rect.top), clampX(rect.right), clampY(rect.bottom)};
}

BackendPrimitive toPrimitive(u32 topology) {
  switch (topology) {
  case TopologyPointList:
    return BackendPrimitive::PointList;
  case TopologyLineList:
  case TopologyLineStrip:
    return BackendPrimitive::LineList;
  case abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST:
    return BackendPrimitive::TriangleList;
  case TopologyTriangleStrip:
    return BackendPrimitive::TriangleStrip;
  case TopologyTriangleFan:
    return BackendPrimitive::TriangleFan;
  default:
    return BackendPrimitive::TriangleList;
  }
}

bool validTopology(u32 topology) {
  return topology == TopologyPointList || topology == TopologyLineList ||
         topology == TopologyLineStrip || topology == abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST ||
         topology == TopologyTriangleStrip || topology == TopologyTriangleFan;
}

BlendMode toBlendMode(const RenderTargetBlendLite &target) {
  if (!target.blendEnable || target.blendOp != BlendOpAdd)
    return BlendMode::None;
  if (target.srcBlend == BlendSrcColor && target.destBlend == BlendZero)
    return BlendMode::Multiply;
  if (target.srcBlend == BlendOne && target.destBlend == BlendOne)
    return BlendMode::Additive;
  if (target.srcBlend != BlendOne && target.destBlend != BlendZero)
    return BlendMode::Alpha;
  return BlendMode::None;
}

CullMode toCullMode(u32 mode) {
  if (mode == CullFront)
    return CullMode::Clockwise;
  if (mode == CullBack)
    return CullMode::CounterClockwise;
  return CullMode::None;
}

void applyPipeline(BackendState &state, const PipelineState *pso) {
  if (!pso)
    return;
  state.blend = pso->state.blend;
  state.cull = pso->state.cull;
  state.depthTest = pso->state.depthTest;
  state.depthWrite = pso->state.depthWrite;
}

bool ensureBackend(Device *device, int width, int height) {
  if (!device || !device->backend)
    return false;
  if (device->backendReady)
    return true;
  BackendDesc desc;
  desc.width = width;
  desc.height = height;
  desc.format = PixelFormat::ARGB8888;
  if (device->backend->initialize(desc) != Status::Ok) {
    device->backend.reset();
    device->backendReason = "backend initialization failed";
    return false;
  }
  device->backendReady = true;
  BackendState state{};
  if (device->backend->saveState(&state) == Status::Ok)
    device->state = state;
  return true;
}

void mirrorResource(const std::shared_ptr<Resource> &resource) {
  if (!resource || !resource->backend || !resource->backendHandle)
    return;
  if (resource->dimension == abi::D3D12_RESOURCE_DIMENSION_BUFFER)
    resource->backend->updateBuffer(resource->backendHandle, resource->surface.pixels(),
                                    surfaceBytes(resource->surface));
  else
    resource->backend->updateTexture(resource->backendHandle, resource->surface.width(),
                                     resource->surface.height(), resource->surface.pixels());
}

ULONG OV_STDCALL deviceAddRef(void *face);
ULONG OV_STDCALL resourceAddRef(void *face);
ULONG OV_STDCALL heapAddRef(void *face);
ULONG OV_STDCALL allocatorAddRef(void *face);
ULONG OV_STDCALL listAddRef(void *face);
ULONG OV_STDCALL queueAddRef(void *face);
ULONG OV_STDCALL debugAddRef(void *face);
ULONG OV_STDCALL pipelineAddRef(void *face);
ULONG OV_STDCALL rootAddRef(void *face);
ULONG OV_STDCALL fenceAddRef(void *face);
ULONG OV_STDCALL queryAddRef(void *face);
ULONG OV_STDCALL nativeHeapAddRef(void *face);

HRESULT getDevice(void *face, const Guid &iid, void **result, const std::weak_ptr<Device> &owner,
                  ULONG(OV_STDCALL *addRef)(void *)) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto device = owner.lock();
  if (!device)
    return E_FAIL;
  void *deviceFace = &device->face;
  if (!supports(iid, {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12Device})) {
    if (!supports(iid, {&abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable}))
      return E_NOINTERFACE;
  }
  *result = deviceFace;
  addRef(deviceFace);
  return S_OK;
}

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result, {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12Device},
               deviceAddRef);
}

ULONG OV_STDCALL deviceAddRef(void *face) {
  Device *device = as<Device>(face, &Device::vtbl);
  return device ? ++device->refs : 0;
}

ULONG OV_STDCALL deviceRelease(void *face) { return release(as<Device>(face, &Device::vtbl)); }

HRESULT OV_STDCALL deviceGetPrivateData(void *face, const Guid &guid, UINT *dataSize, void *data) {
  Device *device = as<Device>(face, &Device::vtbl);
  return device ? privateDataGet(device->privateData, guid, dataSize, data) : E_INVALIDARG;
}

HRESULT OV_STDCALL deviceSetPrivateData(void *face, const Guid &guid, UINT dataSize,
                                        const void *data) {
  Device *device = as<Device>(face, &Device::vtbl);
  return device ? privateDataSet(device->privateData, guid, dataSize, data) : E_INVALIDARG;
}

HRESULT OV_STDCALL deviceSetPrivateDataInterface(void *face, const Guid &guid, const void *iface) {
  Device *device = as<Device>(face, &Device::vtbl);
  return device ? privateDataSetInterface(device->privateData, guid, iface) : E_INVALIDARG;
}

UINT OV_STDCALL deviceGetNodeCount(void *) { return 1; }

bool deviceIid(const Guid &iid) {
  return supports(iid, {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12Device});
}

bool pageableIid(const Guid &iid) {
  return supports(iid, {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild,
                        &abi::IID_ID3D12Pageable});
}

HRESULT OV_STDCALL deviceCreateQueue(void *face, const abi::D3D12CommandQueueDesc *desc,
                                     const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !desc || desc->type != abi::D3D12_COMMAND_LIST_TYPE_DIRECT ||
      desc->flags != abi::D3D12_COMMAND_QUEUE_FLAG_NONE)
    return E_INVALIDARG;
  if (!deviceIid(iid) && !pageableIid(iid) && !(iid == abi::IID_ID3D12CommandQueue))
    return E_NOINTERFACE;
  auto *queue = new CommandQueue();
  queue->desc = *desc;
  queue->face = {&CommandQueue::vtbl, queue};
  queue->keeper.reset(queue);
  *result = &queue->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateAllocator(void *face, u32 type, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || type != abi::D3D12_COMMAND_LIST_TYPE_DIRECT)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == abi::IID_ID3D12CommandAllocator))
    return E_NOINTERFACE;
  auto *allocator = new CommandAllocator();
  allocator->type = type;
  allocator->face = {&CommandAllocator::vtbl, allocator};
  allocator->keeper.reset(allocator);
  *result = &allocator->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateList(void *face, UINT nodeMask, u32 type, void *allocatorFace,
                                    void *initialState, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  CommandAllocator *allocator = as<CommandAllocator>(allocatorFace, &CommandAllocator::vtbl);
  if (!device || !allocator || nodeMask != 0 ||
      (type != abi::D3D12_COMMAND_LIST_TYPE_DIRECT && type != CommandListTypeBundle) || initialState)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !supports(iid, {&abi::IID_ID3D12CommandList,
                                           &abi::IID_ID3D12GraphicsCommandList}))
    return E_NOINTERFACE;
  auto *list = new CommandList();
  list->type = type;
  list->allocator = allocator->keeper;
  list->device = device->keeper;
  list->state = device->state;
  list->face = {&CommandList::vtbl, list};
  list->keeper.reset(list);
  *result = &list->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateHeap(void *face, const abi::D3D12DescriptorHeapDesc *desc,
                                    const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !desc || !validHeapType(desc->type) || desc->numDescriptors == 0 ||
      desc->numDescriptors > 4096 ||
      (desc->flags != abi::D3D12_DESCRIPTOR_HEAP_FLAG_NONE &&
       desc->flags != abi::D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == abi::IID_ID3D12DescriptorHeap))
    return E_NOINTERFACE;
  // SHADER_VISIBLE is a CPU-token heap here; no GPU-visible descriptors are produced.
  auto *heap = new DescriptorHeap();
  heap->desc = *desc;
  heap->descriptors.resize(desc->numDescriptors);
  heap->stride = heapIncrement(desc->type);
  heap->device = device->keeper;
  heap->face = {&DescriptorHeap::vtbl, heap};
  heap->keeper.reset(heap);
  track(device->heaps, heap->keeper);
  *result = &heap->face;
  return S_OK;
}

UINT OV_STDCALL deviceHandleIncrement(void *face, u32 type) {
  (void)face;
  return heapIncrement(type);
}

HRESULT OV_STDCALL deviceCreateResource(void *face, const abi::D3D12HeapProperties *properties,
                                        u32 heapFlags, const abi::D3D12ResourceDesc *desc,
                                        u32 initialState, const void *clearValue, const Guid &iid,
                                        void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !properties || !desc)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == abi::IID_ID3D12Resource))
    return E_NOINTERFACE;
  if ((properties->type != abi::D3D12_HEAP_TYPE_DEFAULT &&
       properties->type != abi::D3D12_HEAP_TYPE_UPLOAD) ||
      heapFlags != abi::D3D12_HEAP_FLAG_NONE ||
      (desc->dimension != abi::D3D12_RESOURCE_DIMENSION_BUFFER &&
       desc->dimension != abi::D3D12_RESOURCE_DIMENSION_TEXTURE2D) ||
      desc->format != abi::DXGI_FORMAT_R8G8B8A8_UNORM || desc->sampleDesc.count != 1 ||
      desc->sampleDesc.quality != 0 ||
      desc->layout != abi::D3D12_TEXTURE_LAYOUT_ROW_MAJOR)
    return E_INVALIDARG;
  // Only a single mip and a single array slice are backed by the CPU surface.
  if (desc->dimension == abi::D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
      (desc->depthOrArraySize != 1 || desc->mipLevels != 1))
    return E_INVALIDARG;
  (void)initialState;
  (void)clearValue;
  const u64 width = desc->width;
  const u32 height = desc->dimension == abi::D3D12_RESOURCE_DIMENSION_BUFFER ? 1 : desc->height;
  if (width == 0 || height == 0 || width > 8192 || height > 8192 ||
      width * height > 16u * 1024u * 1024u)
    return E_OUTOFMEMORY;
  auto *resource = new Resource();
  std::shared_ptr<Resource> keeper(resource);
  if (!resource->surface.create(static_cast<int>(width), static_cast<int>(height),
                                PixelFormat::ARGB8888))
    return E_OUTOFMEMORY;
  resource->desc = *desc;
  resource->dimension = desc->dimension;
  resource->format = desc->format;
  resource->device = device->keeper;
  resource->face = {&Resource::vtbl, resource};
  resource->keeper = keeper;
  if (ensureBackend(device, resource->surface.width(), resource->surface.height())) {
    resource->backend = device->backend;
    const Status status =
        desc->dimension == abi::D3D12_RESOURCE_DIMENSION_BUFFER
            ? resource->backend->createBuffer(nullptr, surfaceBytes(resource->surface),
                                              &resource->backendHandle)
            : resource->backend->createTexture(resource->surface.width(),
                                               resource->surface.height(), PixelFormat::ARGB8888,
                                               nullptr, &resource->backendHandle);
    if (status != Status::Ok)
      resource->backendHandle = 0;
  }
  track(device->resources, keeper);
  *result = &resource->face;
  return S_OK;
}

void writeDescriptor(Device *device, abi::D3D12CpuDescriptorHandle handle, ViewKind kind,
                     const std::shared_ptr<Resource> &resource) {
  DescriptorLoc loc = resolveCpuDescriptor(device, handle);
  if (!loc.entry)
    return;
  loc.entry->kind = kind;
  loc.entry->resource = resource;
}

void OV_STDCALL deviceCreateRtv(void *face, void *resourceFace, const void *viewDesc,
                                abi::D3D12CpuDescriptorHandle descriptor) {
  (void)viewDesc;
  Device *device = as<Device>(face, &Device::vtbl);
  Resource *resource = as<Resource>(resourceFace, &Resource::vtbl);
  if (!device || !resource)
    return;
  writeDescriptor(device, descriptor, ViewKind::RenderTarget, resource->keeper);
}

void OV_STDCALL deviceCreateSrv(void *face, void *resourceFace, const void *viewDesc,
                                abi::D3D12CpuDescriptorHandle descriptor) {
  (void)viewDesc;
  Device *device = as<Device>(face, &Device::vtbl);
  Resource *resource = as<Resource>(resourceFace, &Resource::vtbl);
  if (!device || !resource)
    return;
  writeDescriptor(device, descriptor, ViewKind::ShaderResource, resource->keeper);
}

void OV_STDCALL deviceCreateUav(void *face, void *resourceFace, void *counterFace,
                                const void *viewDesc, abi::D3D12CpuDescriptorHandle descriptor) {
  (void)viewDesc;
  Device *device = as<Device>(face, &Device::vtbl);
  Resource *resource = as<Resource>(resourceFace, &Resource::vtbl);
  (void)counterFace;
  if (!device || !resource)
    return;
  writeDescriptor(device, descriptor, ViewKind::UnorderedAccess, resource->keeper);
}

void OV_STDCALL deviceCreateCbv(void *face, const void *viewDesc,
                                abi::D3D12CpuDescriptorHandle descriptor) {
  Device *device = as<Device>(face, &Device::vtbl);
  (void)viewDesc;
  writeDescriptor(device, descriptor, ViewKind::Constant, {});
}

void OV_STDCALL deviceCreateDsv(void *face, void *resourceFace, const void *viewDesc,
                                abi::D3D12CpuDescriptorHandle descriptor) {
  (void)viewDesc;
  Device *device = as<Device>(face, &Device::vtbl);
  Resource *resource = as<Resource>(resourceFace, &Resource::vtbl);
  if (!device || !resource)
    return;
  writeDescriptor(device, descriptor, ViewKind::DepthStencil, resource->keeper);
}

void OV_STDCALL deviceCreateSampler(void *face, const void *desc,
                                    abi::D3D12CpuDescriptorHandle descriptor) {
  (void)desc;
  Device *device = as<Device>(face, &Device::vtbl);
  writeDescriptor(device, descriptor, ViewKind::Sampler, {});
}

void OV_STDCALL deviceCopyDescriptors(void *face, UINT destRanges,
                                      const abi::D3D12CpuDescriptorHandle *destStarts,
                                      const UINT *destCounts, UINT sourceRanges,
                                      const abi::D3D12CpuDescriptorHandle *sourceStarts,
                                      const UINT *sourceCounts, u32 heapType) {
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !destStarts || !destCounts || !sourceStarts || !sourceCounts ||
      !validHeapType(heapType) || destRanges != sourceRanges)
    return;
  // A range must fit inside one heap; otherwise the whole range is skipped so a
  // malformed count never walks off the descriptor vector.
  for (UINT range = 0; range < destRanges; ++range) {
    const UINT count = destCounts[range];
    if (count == 0 || count != sourceCounts[range])
      continue;
    const DescriptorSpan dest = resolveDescriptorSpan(device, destStarts[range], count);
    const DescriptorSpan source = resolveDescriptorSpan(device, sourceStarts[range], count);
    if (!dest.first || !source.first)
      continue;
    for (UINT i = 0; i < count; ++i)
      dest.first[i] = source.first[i];
  }
}

void OV_STDCALL deviceCopyDescriptorsSimple(void *face, UINT count,
                                            abi::D3D12CpuDescriptorHandle dest,
                                            abi::D3D12CpuDescriptorHandle source, u32 heapType) {
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !validHeapType(heapType) || count == 0)
    return;
  const DescriptorSpan destSpan = resolveDescriptorSpan(device, dest, count);
  const DescriptorSpan sourceSpan = resolveDescriptorSpan(device, source, count);
  if (!destSpan.first || !sourceSpan.first)
    return;
  for (UINT i = 0; i < count; ++i)
    destSpan.first[i] = sourceSpan.first[i];
}

HRESULT OV_STDCALL deviceCreatePipelineState(void *face, const void *desc, const Guid &iid,
                                             void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !desc)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == IID_ID3D12PipelineState))
    return E_NOINTERFACE;
  PipelineDescPrefix prefix{};
  std::memcpy(&prefix, desc, sizeof(prefix));
  if (prefix.rootSignature &&
      !as<RootSignature>(const_cast<void *>(prefix.rootSignature), &RootSignature::vtbl))
    return E_INVALIDARG;
  if ((prefix.rasterizer.fillMode != FillWireframe &&
       prefix.rasterizer.fillMode != FillSolid) ||
      prefix.rasterizer.cullMode < CullNone || prefix.rasterizer.cullMode > CullBack ||
      prefix.depthStencil.depthWriteMask > DepthWriteAll)
    return E_INVALIDARG;
  auto *pso = new PipelineState();
  pso->state = device->state;
  pso->state.blend = toBlendMode(prefix.blend.target[0]);
  pso->state.cull = toCullMode(prefix.rasterizer.cullMode);
  pso->state.depthTest = prefix.depthStencil.depthEnable != 0;
  pso->state.depthWrite = prefix.depthStencil.depthEnable != 0 &&
                          prefix.depthStencil.depthWriteMask == DepthWriteAll;
  pso->primitive = prefix.rasterizer.fillMode == FillWireframe
                       ? BackendPrimitive::LineList
                       : BackendPrimitive::TriangleList;
  pso->face = {&PipelineState::vtbl, pso};
  pso->keeper.reset(pso);
  *result = &pso->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRootSignature(void *face, UINT nodeMask, const void *bytecode,
                                             size_t length, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || nodeMask != 0 || !bytecode || length == 0)
    return E_INVALIDARG;
  if (length > 16u * 1024u * 1024u)
    return E_OUTOFMEMORY;
  if (!pageableIid(iid) && !(iid == IID_ID3D12RootSignature))
    return E_NOINTERFACE;
  auto *root = new RootSignature();
  const auto *bytes = static_cast<const u8 *>(bytecode);
  root->blob.assign(bytes, bytes + length);
  root->face = {&RootSignature::vtbl, root};
  root->keeper.reset(root);
  *result = &root->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateFence(void *face, u64 initialValue, u32 flags, const Guid &iid,
                                     void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || flags != 0)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == IID_ID3D12Fence))
    return E_NOINTERFACE;
  auto *fence = new Fence();
  fence->value = initialValue;
  fence->face = {&Fence::vtbl, fence};
  fence->keeper.reset(fence);
  *result = &fence->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateQueryHeap(void *face, const void *desc, const Guid &iid,
                                         void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !desc)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == IID_ID3D12QueryHeap))
    return E_NOINTERFACE;
  QueryHeapDescLite parsed{};
  std::memcpy(&parsed, desc, sizeof(parsed));
  if (parsed.count == 0 || parsed.nodeMask != 0 || !validQueryHeapType(parsed.type))
    return E_INVALIDARG;
  auto *heap = new QueryHeap();
  heap->type = parsed.type;
  heap->count = parsed.count;
  heap->face = {&QueryHeap::vtbl, heap};
  heap->keeper.reset(heap);
  *result = &heap->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateNativeHeap(void *face, const void *desc, const Guid &iid,
                                          void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Device *device = as<Device>(face, &Device::vtbl);
  if (!device || !desc)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == IID_ID3D12Heap))
    return E_NOINTERFACE;
  NativeHeapDescLite parsed{};
  std::memcpy(&parsed, desc, sizeof(parsed));
  if (parsed.sizeInBytes == 0 || parsed.sizeInBytes > 16u * 1024u * 1024u)
    return E_OUTOFMEMORY;
  if (parsed.alignment != 0 && (parsed.alignment & (parsed.alignment - 1)) != 0)
    return E_INVALIDARG;
  auto *heap = new NativeHeap();
  heap->desc = parsed;
  heap->face = {&NativeHeap::vtbl, heap};
  heap->keeper.reset(heap);
  *result = &heap->face;
  return S_OK;
}

HRESULT OV_STDCALL resourceQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &abi::IID_ID3D12Resource},
               resourceAddRef);
}

ULONG OV_STDCALL resourceAddRef(void *face) {
  Resource *resource = as<Resource>(face, &Resource::vtbl);
  return resource ? ++resource->refs : 0;
}

ULONG OV_STDCALL resourceRelease(void *face) { return release(as<Resource>(face, &Resource::vtbl)); }

HRESULT OV_STDCALL resourceGetDevice(void *face, const Guid &iid, void **result) {
  Resource *resource = as<Resource>(face, &Resource::vtbl);
  return resource ? getDevice(face, iid, result, resource->device, deviceAddRef) : E_INVALIDARG;
}

HRESULT OV_STDCALL resourceMap(void *face, UINT subresource, const abi::D3D12Range *readRange,
                               void **data) {
  if (!data)
    return E_INVALIDARG;
  *data = nullptr;
  Resource *resource = as<Resource>(face, &Resource::vtbl);
  if (!resource || subresource != 0)
    return E_INVALIDARG;
  if (readRange && (readRange->begin != 0 || readRange->end != 0))
    return E_INVALIDARG;
  *data = resource->surface.pixels();
  return S_OK;
}

void OV_STDCALL resourceUnmap(void *, UINT, const abi::D3D12Range *) {}

u64 OV_STDCALL resourceAddress(void *face) {
  Resource *resource = as<Resource>(face, &Resource::vtbl);
  return resource ? reinterpret_cast<u64>(resource->surface.pixels()) : 0;
}

HRESULT OV_STDCALL resourceGetDesc(void *face, abi::D3D12ResourceDesc *desc) {
  Resource *resource = as<Resource>(face, &Resource::vtbl);
  if (!resource || !desc)
    return E_INVALIDARG;
  *desc = resource->desc;
  return S_OK;
}

HRESULT OV_STDCALL heapQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &abi::IID_ID3D12DescriptorHeap},
               heapAddRef);
}

ULONG OV_STDCALL heapAddRef(void *face) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  return heap ? ++heap->refs : 0;
}

ULONG OV_STDCALL heapRelease(void *face) {
  return release(as<DescriptorHeap>(face, &DescriptorHeap::vtbl));
}

HRESULT OV_STDCALL heapGetDevice(void *face, const Guid &iid, void **result) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  return heap ? getDevice(face, iid, result, heap->device, deviceAddRef) : E_INVALIDARG;
}

HRESULT OV_STDCALL heapGetDesc(void *face, abi::D3D12DescriptorHeapDesc *desc) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  if (!heap || !desc)
    return E_INVALIDARG;
  *desc = heap->desc;
  return S_OK;
}

abi::D3D12CpuDescriptorHandle OV_STDCALL heapCpuStart(void *face) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  return {heap && !heap->descriptors.empty()
              ? reinterpret_cast<size_t>(heap->descriptors.data())
              : 0};
}

abi::D3D12GpuDescriptorHandle OV_STDCALL heapGpuStart(void *face) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  // The shim has no GPU-visible heaps; its GPU handles are CPU tokens used to
  // route Set*RootDescriptorTable back to the matching CPU descriptor.
  return {heap && !heap->descriptors.empty()
              ? static_cast<u64>(reinterpret_cast<size_t>(heap->descriptors.data()))
              : 0};
}

HRESULT OV_STDCALL allocatorQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &abi::IID_ID3D12CommandAllocator},
               allocatorAddRef);
}

ULONG OV_STDCALL allocatorAddRef(void *face) {
  CommandAllocator *allocator = as<CommandAllocator>(face, &CommandAllocator::vtbl);
  return allocator ? ++allocator->refs : 0;
}

ULONG OV_STDCALL allocatorRelease(void *face) {
  return release(as<CommandAllocator>(face, &CommandAllocator::vtbl));
}

HRESULT OV_STDCALL allocatorReset(void *face) {
  return as<CommandAllocator>(face, &CommandAllocator::vtbl) ? S_OK : E_INVALIDARG;
}

void resetList(CommandList *list) {
  list->closed = false;
  list->topology = 0;
  list->primitive = BackendPrimitive::TriangleList;
  list->vertexBuffer.reset();
  list->indexBuffer.reset();
  list->renderTarget.reset();
  list->pipeline.reset();
  list->rootSignature.reset();
  list->heaps.clear();
  list->hasViewport = false;
  list->hasScissor = false;
  list->commands.clear();
  list->state = BackendState{};
  if (auto device = list->device.lock())
    list->state = device->state;
}

HRESULT OV_STDCALL listQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12CommandList,
                &abi::IID_ID3D12GraphicsCommandList},
               listAddRef);
}

ULONG OV_STDCALL listAddRef(void *face) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  return list ? ++list->refs : 0;
}

ULONG OV_STDCALL listRelease(void *face) { return release(as<CommandList>(face, &CommandList::vtbl)); }

HRESULT OV_STDCALL listGetType(void *face, u32 *type) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || !type)
    return E_INVALIDARG;
  *type = list->type;
  return S_OK;
}

HRESULT OV_STDCALL listGetDevice(void *face, const Guid &iid, void **result) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  return list ? getDevice(face, iid, result, list->device, deviceAddRef) : E_INVALIDARG;
}

HRESULT OV_STDCALL listClose(void *face) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return E_INVALIDARG;
  if (list->closed)
    return E_FAIL;
  list->closed = true;
  return S_OK;
}

HRESULT OV_STDCALL listReset(void *face, void *allocatorFace, void *initialState) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  CommandAllocator *allocator = as<CommandAllocator>(allocatorFace, &CommandAllocator::vtbl);
  if (!list || !allocator || initialState)
    return E_INVALIDARG;
  list->allocator = allocator->keeper;
  resetList(list);
  return S_OK;
}

void OV_STDCALL listClearState(void *face, void *pipelineState) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || pipelineState)
    return;
  resetList(list);
}

void OV_STDCALL listTopology(void *face, u32 topology) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || !validTopology(topology))
    return;
  list->topology = topology;
  list->primitive = toPrimitive(topology);
}

void OV_STDCALL listViewports(void *face, UINT count, const abi::D3D12Viewport *viewports) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->hasViewport = false;
  if (count == 0 || !viewports)
    return;
  list->viewport = clampRect(viewports[0].topLeftX, viewports[0].topLeftY, viewports[0].width,
                             viewports[0].height);
  list->hasViewport = list->viewport.left < list->viewport.right &&
                      list->viewport.top < list->viewport.bottom;
  list->state.viewport = list->viewport;
}

void OV_STDCALL listScissors(void *face, UINT count, const Rect *rects) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->hasScissor = false;
  if (count == 0 || !rects)
    return;
  list->scissor = rects[0];
  list->hasScissor = list->scissor.left < list->scissor.right &&
                     list->scissor.top < list->scissor.bottom;
  list->state.scissor = list->scissor;
}

void OV_STDCALL listBlendFactor(void *face, const float factor[4]) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || !factor)
    return;
  std::memcpy(list->blendFactor, factor, sizeof(list->blendFactor));
}

void OV_STDCALL listStencilRef(void *face, u32 ref) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (list)
    list->stencilRef = ref;
}

void OV_STDCALL listPipelineState(void *face, void *psoFace) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  PipelineState *pso = psoFace ? as<PipelineState>(psoFace, &PipelineState::vtbl) : nullptr;
  list->pipeline = pso ? pso->keeper : nullptr;
  applyPipeline(list->state, pso);
  if (pso) {
    list->primitive = list->topology ? toPrimitive(list->topology) : pso->primitive;
  } else {
    list->primitive = toPrimitive(list->topology);
  }
}

void OV_STDCALL listResourceBarrier(void *face, UINT count, const void *barriers) {
  (void)face;
  (void)count;
  (void)barriers;
  // Barriers are no-ops: command lists execute synchronously on the CPU mirror.
}

HRESULT OV_STDCALL listExecuteBundle(void *face, void *bundleFace) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  CommandList *bundle = as<CommandList>(bundleFace, &CommandList::vtbl);
  if (!list || !bundle || list->closed || !bundle->closed ||
      bundle->type != CommandListTypeBundle)
    return E_INVALIDARG;
  list->commands.insert(list->commands.end(), bundle->commands.begin(), bundle->commands.end());
  return S_OK;
}

void OV_STDCALL listSetHeaps(void *face, UINT count, void *const *heaps) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->heaps.clear();
  if (!heaps || count > 4)
    return;
  for (UINT i = 0; i < count; ++i) {
    DescriptorHeap *heap = as<DescriptorHeap>(heaps[i], &DescriptorHeap::vtbl);
    if (heap)
      list->heaps.push_back(heap->keeper);
  }
}

void OV_STDCALL listRootSignature(void *face, void *rootFace) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  RootSignature *root = rootFace ? as<RootSignature>(rootFace, &RootSignature::vtbl) : nullptr;
  list->rootSignature = root ? root->keeper : nullptr;
}

void OV_STDCALL listRootTable(void *face, UINT index, abi::D3D12GpuDescriptorHandle handle) {
  (void)index;
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  auto device = list->device.lock();
  DescriptorLoc loc = resolveGpuDescriptor(device.get(), handle);
  if (!loc.entry || !loc.entry->resource)
    return;
  if (loc.entry->kind == ViewKind::ShaderResource ||
      loc.entry->kind == ViewKind::UnorderedAccess || loc.entry->kind == ViewKind::RenderTarget)
    list->state.texture = loc.entry->resource->backendHandle;
}

void OV_STDCALL listVertexBuffers(void *face, UINT startSlot, UINT viewCount,
                                  const abi::D3D12VertexBufferView *views) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || startSlot != 0 || viewCount != 1 || !views)
    return;
  auto owner = list->device.lock();
  Device *device = owner.get();
  Resource *resource = findResource(device, views->bufferLocation);
  if (!resource)
    return;
  const size_t offset = static_cast<size_t>(views->bufferLocation -
                                            reinterpret_cast<u64>(resource->surface.pixels()));
  if (offset > surfaceBytes(resource->surface))
    return;
  list->vertexBuffer = resource->keeper;
  list->vertexOffset = offset;
  list->vertexSize = static_cast<u32>(std::min<size_t>(views->sizeInBytes,
                                                       surfaceBytes(resource->surface) - offset));
  list->vertexStride = views->strideInBytes;
}

void OV_STDCALL listIndexBuffer(void *face, const void *view) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || !view)
    return;
  IndexBufferViewLite parsed{};
  std::memcpy(&parsed, view, sizeof(parsed));
  auto owner = list->device.lock();
  Resource *resource = findResource(owner.get(), parsed.location);
  if (!resource)
    return;
  const size_t offset = static_cast<size_t>(parsed.location -
                                            reinterpret_cast<u64>(resource->surface.pixels()));
  if (offset > surfaceBytes(resource->surface))
    return;
  list->indexBuffer = resource->keeper;
  list->indexOffset = offset;
  list->indexSize = std::min<size_t>(parsed.sizeInBytes, surfaceBytes(resource->surface) - offset);
  list->indexFormat = parsed.format;
}

void OV_STDCALL listRenderTargets(void *face, UINT count,
                                  const abi::D3D12CpuDescriptorHandle *descriptors, BOOL,
                                  const abi::D3D12CpuDescriptorHandle *) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->renderTarget.reset();
  list->state.texture = 0;
  if (count == 0 || !descriptors)
    return;
  auto owner = list->device.lock();
  DescriptorLoc loc = resolveCpuDescriptor(owner.get(), descriptors[0]);
  if (loc.entry && loc.entry->kind == ViewKind::RenderTarget)
    list->renderTarget = loc.entry->resource;
  if (list->renderTarget)
    list->state.texture = list->renderTarget->backendHandle;
}

void OV_STDCALL listClear(void *face, abi::D3D12CpuDescriptorHandle descriptor,
                          const float color[4], UINT rectCount, const Rect *) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || list->closed || !color || rectCount != 0)
    return;
  auto owner = list->device.lock();
  DescriptorLoc loc = resolveCpuDescriptor(owner.get(), descriptor);
  if (!loc.entry || !loc.entry->resource)
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::Clear;
  command.target = loc.entry->resource;
  command.color = clearColor(color);
  command.state = list->state;
  list->commands.push_back(std::move(command));
}

bool readVertex(const CommandList *list, const u8 *bytes, Vertex *vertex) {
  if (list->vertexStride != 10 * sizeof(float))
    return false;
  const float *raw = reinterpret_cast<const float *>(bytes);
  u32 argb = 0;
  std::memcpy(&argb, raw + 7, sizeof(argb));
  vertex->position = {raw[0], raw[1], raw[2], raw[3]};
  vertex->normal = {raw[4], raw[5], raw[6], 0};
  vertex->diffuse = makeColor(argb);
  vertex->u = raw[8];
  vertex->v = raw[9];
  return true;
}

bool recordDraw(CommandList *list, UINT vertexCount, UINT startVertex, u32 *indices,
                UINT indexCount, int baseVertex) {
  (void)indexCount;
  if (list->closed || !list->renderTarget || !validTopology(list->topology) || !list->vertexBuffer)
    return false;
  std::vector<Vertex> vertices;
  vertices.reserve(vertexCount);
  for (UINT i = 0; i < vertexCount; ++i) {
    const u32 vertexIndex = indices ? static_cast<u32>(static_cast<int>(indices[i]) + baseVertex)
                                    : static_cast<u32>(startVertex) + i;
    const size_t offset = list->vertexOffset + static_cast<size_t>(vertexIndex) * list->vertexStride;
    if (offset > list->vertexSize || list->vertexStride == 0 ||
        list->vertexSize - offset < list->vertexStride)
      return false;
    Vertex vertex;
    if (!readVertex(list, list->vertexBuffer->surface.pixels() + offset, &vertex))
      return false;
    vertices.push_back(vertex);
  }
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::Draw;
  command.target = list->renderTarget;
  command.state = list->state;
  command.primitive = list->primitive;
  command.viewport = list->viewport;
  command.scissor = list->scissor;
  command.hasViewport = list->hasViewport;
  command.hasScissor = list->hasScissor;
  command.vertices = std::move(vertices);
  auto device = list->device.lock();
  if (device && device->backend && device->backendReady && !command.vertices.empty()) {
    std::vector<BackendVertex> backendVertices;
    backendVertices.reserve(command.vertices.size());
    for (const Vertex &vertex : command.vertices)
      backendVertices.push_back({vertex.position, vertex.normal, vertex.diffuse, vertex.u, vertex.v});
    auto upload = std::make_shared<VertexUpload>();
    upload->backend = device->backend;
    const size_t bytes = backendVertices.size() * sizeof(BackendVertex);
    if (device->backend->createBuffer(backendVertices.data(), bytes, &upload->handle) == Status::Ok)
      command.upload = upload;
  }
  list->commands.push_back(std::move(command));
  return true;
}

void OV_STDCALL listDraw(void *face, UINT vertexCount, UINT instanceCount, UINT startVertex,
                         UINT startInstance) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || instanceCount != 1 || startInstance != 0)
    return;
  recordDraw(list, vertexCount, startVertex, nullptr, 0, 0);
}

HRESULT OV_STDCALL listDrawIndexed(void *face, UINT indexCount, UINT instanceCount, UINT startIndex,
                                   int baseVertex, UINT startInstance) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || instanceCount != 1 || startInstance != 0 || !list->indexBuffer)
    return E_INVALIDARG;
  const size_t width = (list->indexFormat == 0x39 /* R16_UINT */) ? 2 : 4;
  if (width != 2 && width != 4)
    return E_INVALIDARG;
  if (list->indexSize < (static_cast<size_t>(startIndex) + indexCount) * width)
    return E_INVALIDARG;
  const u8 *bytes = list->indexBuffer->surface.pixels() + list->indexOffset +
                    static_cast<size_t>(startIndex) * width;
  std::vector<u32> indices(indexCount);
  for (UINT i = 0; i < indexCount; ++i) {
    if (width == 2) {
      u16 value = 0;
      std::memcpy(&value, bytes + static_cast<size_t>(i) * 2, sizeof(value));
      indices[i] = value;
    } else {
      std::memcpy(&indices[i], bytes + static_cast<size_t>(i) * 4, sizeof(u32));
    }
  }
  return recordDraw(list, indexCount, 0, indices.data(), indexCount, baseVertex) ? S_OK : E_FAIL;
}

void OV_STDCALL listCopyBufferRegion(void *face, u64 destOffset, void *destFace, u64 srcOffset,
                                     u64 bytes) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  Resource *dest = as<Resource>(destFace, &Resource::vtbl);
  if (!list || list->closed || !dest)
    return;
  auto owner = list->device.lock();
  Resource *source = findResource(owner.get(), srcOffset);
  if (!source || source == dest)
    return;
  const size_t offset = static_cast<size_t>(srcOffset -
      reinterpret_cast<u64>(source->surface.pixels()));
  if (offset > surfaceBytes(source->surface) || bytes > surfaceBytes(source->surface) - offset ||
      destOffset > surfaceBytes(dest->surface) || bytes > surfaceBytes(dest->surface) - destOffset)
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::CopyBuffer;
  command.target = dest->keeper;
  command.source = source->keeper;
  command.srcOffset = offset;
  command.destOffset = static_cast<size_t>(destOffset);
  command.bytes = static_cast<size_t>(bytes);
  command.state = list->state;
  list->commands.push_back(std::move(command));
}

void OV_STDCALL listCopyResource(void *face, void *destFace, void *sourceFace) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  Resource *dest = as<Resource>(destFace, &Resource::vtbl);
  Resource *source = as<Resource>(sourceFace, &Resource::vtbl);
  if (!list || list->closed || !dest || !source || source == dest)
    return;
  if (dest->dimension != source->dimension || surfaceBytes(dest->surface) !=
                                               surfaceBytes(source->surface))
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::CopyResource;
  command.target = dest->keeper;
  command.source = source->keeper;
  command.bytes = surfaceBytes(source->surface);
  command.state = list->state;
  list->commands.push_back(std::move(command));
}

void OV_STDCALL listCopyTextureRegion(void *face, const void *dest, const void *src,
                                      const void *box) {
  (void)box;
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || list->closed || !dest || !src)
    return;
  TextureCopyLocationLite destLoc{};
  TextureCopyLocationLite srcLoc{};
  std::memcpy(&destLoc, dest, sizeof(destLoc));
  std::memcpy(&srcLoc, src, sizeof(srcLoc));
  Resource *destResource = as<Resource>(destLoc.resource, &Resource::vtbl);
  Resource *srcResource = as<Resource>(srcLoc.resource, &Resource::vtbl);
  if (!destResource || !srcResource)
    return;
  const size_t rowPitch = std::min<size_t>(srcLoc.placed.footprint.rowPitch,
                                           destLoc.placed.footprint.rowPitch);
  const size_t bytes = static_cast<size_t>(srcLoc.placed.footprint.height) * rowPitch;
  if (bytes == 0 || bytes > surfaceBytes(srcResource->surface) - srcLoc.placed.offset ||
      bytes > surfaceBytes(destResource->surface) - destLoc.placed.offset)
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::CopyTexture;
  command.target = destResource->keeper;
  command.source = srcResource->keeper;
  command.srcOffset = static_cast<size_t>(srcLoc.placed.offset);
  command.destOffset = static_cast<size_t>(destLoc.placed.offset);
  command.bytes = bytes;
  command.state = list->state;
  list->commands.push_back(std::move(command));
}

void OV_STDCALL listResolve(void *face, void *sourceFace, UINT srcSubresource, void *destFace,
                            UINT destSubresource, u32 format) {
  (void)srcSubresource;
  (void)destSubresource;
  (void)format;
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  Resource *source = as<Resource>(sourceFace, &Resource::vtbl);
  Resource *dest = as<Resource>(destFace, &Resource::vtbl);
  if (!list || list->closed || !source || !dest)
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::Resolve;
  command.target = dest->keeper;
  command.source = source->keeper;
  command.bytes = std::min(surfaceBytes(dest->surface), surfaceBytes(source->surface));
  command.state = list->state;
  list->commands.push_back(std::move(command));
}

HRESULT OV_STDCALL queueQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &abi::IID_ID3D12CommandQueue},
               queueAddRef);
}

ULONG OV_STDCALL queueAddRef(void *face) {
  CommandQueue *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  return queue ? ++queue->refs : 0;
}

ULONG OV_STDCALL queueRelease(void *face) {
  return release(as<CommandQueue>(face, &CommandQueue::vtbl));
}

void applyRasterizerState(Rasterizer &raster, const BackendState &state, const Rect &viewport,
                          const Rect &scissor, bool hasViewport, bool hasScissor) {
  const int width = raster.target().width();
  const int height = raster.target().height();
  raster.setViewport(hasViewport ? viewport : Rect{0, 0, width, height});
  raster.setScissor(hasScissor ? scissor : Rect{0, 0, width, height});
  raster.setCullMode(state.cull);
  raster.setBlendMode(state.blend);
  raster.setDepthTest(state.depthTest);
  raster.setDepthWrite(state.depthWrite);
  raster.setAlphaTest(state.alphaTest);
}

void executeCommand(Device *device, CommandList::Command &command) {
  if (!command.target)
    return;
  if (device && device->backend && device->backendReady)
    device->backend->restoreState(command.state);
  switch (command.kind) {
  case CommandList::Command::Kind::Clear:
    command.target->surface.clear(command.color);
    mirrorResource(command.target);
    return;
  case CommandList::Command::Kind::CopyResource:
  case CommandList::Command::Kind::CopyBuffer:
  case CommandList::Command::Kind::CopyTexture:
  case CommandList::Command::Kind::Resolve: {
    if (!command.source || command.bytes == 0)
      return;
    std::memcpy(command.target->surface.pixels() + command.destOffset,
                command.source->surface.pixels() + command.srcOffset, command.bytes);
    mirrorResource(command.target);
    return;
  }
  case CommandList::Command::Kind::Draw:
    break;
  }
  if (command.vertices.empty())
    return;
  Rasterizer raster(command.target->surface);
  applyRasterizerState(raster, command.state, command.viewport, command.scissor,
                       command.hasViewport, command.hasScissor);
  if (command.primitive == BackendPrimitive::LineList)
    raster.drawLines(command.vertices.data(), command.vertices.size());
  else if (command.primitive == BackendPrimitive::PointList)
    raster.drawPoints(command.vertices.data(), command.vertices.size());
  else
    raster.drawTriangles(command.vertices.data(), command.vertices.size());
  mirrorResource(command.target);
  if (device && device->backend && device->backendReady && command.upload)
    device->backend->draw(command.primitive, nullptr, command.vertices.size(),
                          command.upload->handle);
}

void OV_STDCALL queueExecute(void *face, UINT count, void *const *lists) {
  auto *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  if (!queue || !lists)
    return;
  for (UINT i = 0; i < count; ++i) {
    CommandList *list = as<CommandList>(lists[i], &CommandList::vtbl);
    if (!list || !list->closed || list->type != abi::D3D12_COMMAND_LIST_TYPE_DIRECT)
      continue;
    auto owner = list->device.lock();
    for (auto &command : list->commands)
      executeCommand(owner.get(), command);
    if (owner && owner->backend && owner->backendReady)
      owner->backend->saveState(&owner->state);
  }
}

void OV_STDCALL queueGetDesc(void *face, abi::D3D12CommandQueueDesc *desc) {
  CommandQueue *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  if (queue && desc)
    *desc = queue->desc;
}

HRESULT OV_STDCALL queueSignal(void *face, void *fenceFace, u64 value) {
  CommandQueue *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  Fence *fence = as<Fence>(fenceFace, &Fence::vtbl);
  if (!queue || !fence)
    return E_INVALIDARG;
  {
    std::lock_guard<std::mutex> lock(fence->mutex);
    if (value < fence->value)
      return E_INVALIDARG;
    fence->value = value;
  }
  fence->changed.notify_all();
  return S_OK;
}

HRESULT OV_STDCALL queueWait(void *face, void *fenceFace, u64 value) {
  CommandQueue *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  Fence *fence = as<Fence>(fenceFace, &Fence::vtbl);
  if (!queue || !fence)
    return E_INVALIDARG;
  std::unique_lock<std::mutex> lock(fence->mutex);
  fence->changed.wait(lock, [&] { return fence->value >= value; });
  return S_OK;
}

u64 OV_STDCALL fenceValue(void *face) {
  Fence *fence = as<Fence>(face, &Fence::vtbl);
  if (!fence)
    return 0;
  std::lock_guard<std::mutex> lock(fence->mutex);
  return fence->value;
}

HRESULT OV_STDCALL fenceSignal(void *face, u64 value) {
  Fence *fence = as<Fence>(face, &Fence::vtbl);
  if (!fence)
    return E_INVALIDARG;
  {
    std::lock_guard<std::mutex> lock(fence->mutex);
    if (value < fence->value)
      return E_INVALIDARG;
    fence->value = value;
  }
  fence->changed.notify_all();
  return S_OK;
}

HRESULT OV_STDCALL fenceSetEvent(void *face, u64, void *) {
  return as<Fence>(face, &Fence::vtbl) ? E_NOTIMPL : E_INVALIDARG;
}

HRESULT OV_STDCALL pipelineQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &IID_ID3D12PipelineState},
               pipelineAddRef);
}

ULONG OV_STDCALL pipelineAddRef(void *face) {
  PipelineState *pso = as<PipelineState>(face, &PipelineState::vtbl);
  return pso ? ++pso->refs : 0;
}

ULONG OV_STDCALL pipelineRelease(void *face) {
  return release(as<PipelineState>(face, &PipelineState::vtbl));
}

HRESULT OV_STDCALL rootQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &IID_ID3D12RootSignature},
               rootAddRef);
}

ULONG OV_STDCALL rootAddRef(void *face) {
  RootSignature *root = as<RootSignature>(face, &RootSignature::vtbl);
  return root ? ++root->refs : 0;
}

ULONG OV_STDCALL rootRelease(void *face) { return release(as<RootSignature>(face, &RootSignature::vtbl)); }

HRESULT OV_STDCALL fenceQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &IID_ID3D12Fence},
               fenceAddRef);
}

ULONG OV_STDCALL fenceAddRef(void *face) {
  Fence *fence = as<Fence>(face, &Fence::vtbl);
  return fence ? ++fence->refs : 0;
}

ULONG OV_STDCALL fenceRelease(void *face) { return release(as<Fence>(face, &Fence::vtbl)); }

HRESULT OV_STDCALL queryHeapQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &IID_ID3D12QueryHeap},
               queryAddRef);
}

ULONG OV_STDCALL queryAddRef(void *face) {
  QueryHeap *heap = as<QueryHeap>(face, &QueryHeap::vtbl);
  return heap ? ++heap->refs : 0;
}

ULONG OV_STDCALL queryRelease(void *face) { return release(as<QueryHeap>(face, &QueryHeap::vtbl)); }

HRESULT OV_STDCALL nativeHeapQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result,
               {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12DeviceChild, &abi::IID_ID3D12Pageable,
                &IID_ID3D12Heap},
               nativeHeapAddRef);
}

ULONG OV_STDCALL nativeHeapAddRef(void *face) {
  NativeHeap *heap = as<NativeHeap>(face, &NativeHeap::vtbl);
  return heap ? ++heap->refs : 0;
}

ULONG OV_STDCALL nativeHeapRelease(void *face) {
  return release(as<NativeHeap>(face, &NativeHeap::vtbl));
}

HRESULT OV_STDCALL debugQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result, {&IID_IUnknown, &abi::IID_ID3D12Debug}, debugAddRef);
}

ULONG OV_STDCALL debugAddRef(void *face) {
  Debug *debug = as<Debug>(face, &Debug::vtbl);
  return debug ? ++debug->refs : 0;
}

ULONG OV_STDCALL debugRelease(void *face) { return release(as<Debug>(face, &Debug::vtbl)); }

void OV_STDCALL debugEnableLayer(void *) {}

// Arity excludes `this`; struct-return methods include the hidden result pointer
// used by the MinGW vtable. Unimplemented slots keep these exact arities.
const int deviceArity[44] = {
    2, 0, 0, 3, 3, 2, 1, 0, 3, 3,
    3, 3, 6, 3, 3, 1, 5, 2, 3, 4,
    3, 3, 2, 7, 4, 4, 3, 7, 3, 7,
    5, 5, 3, 3, 2, 2, 3, 0, 8, 3,
    1, 4, 7, 1
};
const int resourceArity[15] = {2, 0, 0, 3, 3, 2, 1, 2, 3, 2, 1, 0, 5, 5, 2};
const int heapArity[11] = {2, 0, 0, 3, 3, 2, 1, 2, 1, 1, 1};
const int allocatorArity[9] = {2, 0, 0, 3, 3, 2, 1, 2, 0};
const int listArity[60] = {
    2, 0, 0, 3, 3, 2, 1, 2, 0, 0,
    2, 1, 4, 5, 3, 5, 6, 2, 6, 5,
    1, 2, 2, 1, 1, 1, 2, 1, 2, 1,
    1, 2, 2, 3, 3, 4, 4, 2, 2, 2,
    2, 2, 2, 1, 3, 3, 4, 6, 4, 6,
    6, 2, 3, 3, 6, 3, 3, 3, 0, 6
};
const int queueArity[19] = {2, 0, 0, 3, 3, 2, 1, 2, 10, 6, 2, 3, 3, 0, 2, 2, 1, 2, 1};
const int debugArity[4] = {2, 0, 0, 0};
const int pipelineArity[9] = {2, 0, 0, 3, 3, 2, 1, 2, 1};
const int rootArity[8] = {2, 0, 0, 3, 3, 2, 1, 2};
const int fenceArity[11] = {2, 0, 0, 3, 3, 2, 1, 2, 0, 2, 1};
const int queryArity[8] = {2, 0, 0, 3, 3, 2, 1, 2};
const int nativeHeapArity[9] = {2, 0, 0, 3, 3, 2, 1, 2, 1};

} // namespace

void initVtables() {
  fillStubs(Device::vtbl, deviceArity, 44);
  set<0>(Device::vtbl, deviceQuery);
  set<1>(Device::vtbl, deviceAddRef);
  set<2>(Device::vtbl, deviceRelease);
  set<3>(Device::vtbl, deviceGetPrivateData);
  set<4>(Device::vtbl, deviceSetPrivateData);
  set<5>(Device::vtbl, deviceSetPrivateDataInterface);
  // Slot 6 (SetName) stays an arity-correct E_NOTIMPL stub.
  set<7>(Device::vtbl, deviceGetNodeCount);
  set<8>(Device::vtbl, deviceCreateQueue);
  set<9>(Device::vtbl, deviceCreateAllocator);
  set<10>(Device::vtbl, deviceCreatePipelineState);
  set<12>(Device::vtbl, deviceCreateList);
  set<14>(Device::vtbl, deviceCreateHeap);
  set<15>(Device::vtbl, deviceHandleIncrement);
  set<16>(Device::vtbl, deviceCreateRootSignature);
  set<17>(Device::vtbl, deviceCreateCbv);
  set<18>(Device::vtbl, deviceCreateSrv);
  set<19>(Device::vtbl, deviceCreateUav);
  set<20>(Device::vtbl, deviceCreateRtv);
  set<21>(Device::vtbl, deviceCreateDsv);
  set<22>(Device::vtbl, deviceCreateSampler);
  set<23>(Device::vtbl, deviceCopyDescriptors);
  set<24>(Device::vtbl, deviceCopyDescriptorsSimple);
  set<27>(Device::vtbl, deviceCreateResource);
  set<28>(Device::vtbl, deviceCreateNativeHeap);
  set<36>(Device::vtbl, deviceCreateFence);
  set<39>(Device::vtbl, deviceCreateQueryHeap);

  fillStubs(Resource::vtbl, resourceArity, 15);
  set<0>(Resource::vtbl, resourceQuery);
  set<1>(Resource::vtbl, resourceAddRef);
  set<2>(Resource::vtbl, resourceRelease);
  set<7>(Resource::vtbl, resourceGetDevice);
  set<8>(Resource::vtbl, resourceMap);
  set<9>(Resource::vtbl, resourceUnmap);
  set<10>(Resource::vtbl, resourceGetDesc);
  set<11>(Resource::vtbl, resourceAddress);

  fillStubs(DescriptorHeap::vtbl, heapArity, 11);
  set<0>(DescriptorHeap::vtbl, heapQuery);
  set<1>(DescriptorHeap::vtbl, heapAddRef);
  set<2>(DescriptorHeap::vtbl, heapRelease);
  set<7>(DescriptorHeap::vtbl, heapGetDevice);
  set<8>(DescriptorHeap::vtbl, heapGetDesc);
  set<9>(DescriptorHeap::vtbl, heapCpuStart);
  set<10>(DescriptorHeap::vtbl, heapGpuStart);

  fillStubs(CommandAllocator::vtbl, allocatorArity, 9);
  set<0>(CommandAllocator::vtbl, allocatorQuery);
  set<1>(CommandAllocator::vtbl, allocatorAddRef);
  set<2>(CommandAllocator::vtbl, allocatorRelease);
  set<8>(CommandAllocator::vtbl, allocatorReset);

  fillStubs(CommandList::vtbl, listArity, 60);
  set<0>(CommandList::vtbl, listQuery);
  set<1>(CommandList::vtbl, listAddRef);
  set<2>(CommandList::vtbl, listRelease);
  set<7>(CommandList::vtbl, listGetDevice);
  set<8>(CommandList::vtbl, listGetType);
  set<9>(CommandList::vtbl, listClose);
  set<10>(CommandList::vtbl, listReset);
  set<11>(CommandList::vtbl, listClearState);
  set<12>(CommandList::vtbl, listDraw);
  set<13>(CommandList::vtbl, listDrawIndexed);
  set<15>(CommandList::vtbl, listCopyBufferRegion);
  set<16>(CommandList::vtbl, listCopyTextureRegion);
  set<17>(CommandList::vtbl, listCopyResource);
  set<19>(CommandList::vtbl, listResolve);
  set<20>(CommandList::vtbl, listTopology);
  set<21>(CommandList::vtbl, listViewports);
  set<22>(CommandList::vtbl, listScissors);
  set<23>(CommandList::vtbl, listBlendFactor);
  set<24>(CommandList::vtbl, listStencilRef);
  set<25>(CommandList::vtbl, listPipelineState);
  set<26>(CommandList::vtbl, listResourceBarrier);
  set<27>(CommandList::vtbl, listExecuteBundle);
  set<28>(CommandList::vtbl, listSetHeaps);
  set<29>(CommandList::vtbl, listRootSignature);
  set<30>(CommandList::vtbl, listRootSignature);
  set<31>(CommandList::vtbl, listRootTable);
  set<32>(CommandList::vtbl, listRootTable);
  // Slot 33 keeps the SDK's 3-argument E_NOTIMPL stub: constants have no shim behavior.
  set<43>(CommandList::vtbl, listIndexBuffer);
  set<44>(CommandList::vtbl, listVertexBuffers);
  set<46>(CommandList::vtbl, listRenderTargets);
  set<48>(CommandList::vtbl, listClear);
  set<51>(CommandList::vtbl, listResourceBarrier);

  fillStubs(CommandQueue::vtbl, queueArity, 19);
  set<0>(CommandQueue::vtbl, queueQuery);
  set<1>(CommandQueue::vtbl, queueAddRef);
  set<2>(CommandQueue::vtbl, queueRelease);
  set<10>(CommandQueue::vtbl, queueExecute);
  set<14>(CommandQueue::vtbl, queueSignal);
  set<15>(CommandQueue::vtbl, queueWait);
  set<18>(CommandQueue::vtbl, queueGetDesc);

  fillStubs(Debug::vtbl, debugArity, 4);
  set<0>(Debug::vtbl, debugQuery);
  set<1>(Debug::vtbl, debugAddRef);
  set<2>(Debug::vtbl, debugRelease);
  set<3>(Debug::vtbl, debugEnableLayer);

  fillStubs(PipelineState::vtbl, pipelineArity, 9);
  set<0>(PipelineState::vtbl, pipelineQuery);
  set<1>(PipelineState::vtbl, pipelineAddRef);
  set<2>(PipelineState::vtbl, pipelineRelease);

  fillStubs(RootSignature::vtbl, rootArity, 8);
  set<0>(RootSignature::vtbl, rootQuery);
  set<1>(RootSignature::vtbl, rootAddRef);
  set<2>(RootSignature::vtbl, rootRelease);

  fillStubs(Fence::vtbl, fenceArity, 11);
  set<0>(Fence::vtbl, fenceQuery);
  set<1>(Fence::vtbl, fenceAddRef);
  set<2>(Fence::vtbl, fenceRelease);
  set<8>(Fence::vtbl, fenceValue);
  set<9>(Fence::vtbl, fenceSetEvent);
  set<10>(Fence::vtbl, fenceSignal);

  fillStubs(QueryHeap::vtbl, queryArity, 8);
  set<0>(QueryHeap::vtbl, queryHeapQuery);
  set<1>(QueryHeap::vtbl, queryAddRef);
  set<2>(QueryHeap::vtbl, queryRelease);

  fillStubs(NativeHeap::vtbl, nativeHeapArity, 9);
  set<0>(NativeHeap::vtbl, nativeHeapQuery);
  set<1>(NativeHeap::vtbl, nativeHeapAddRef);
  set<2>(NativeHeap::vtbl, nativeHeapRelease);
}

Vtbl Device::vtbl{};
Vtbl Resource::vtbl{};
Vtbl DescriptorHeap::vtbl{};
Vtbl CommandAllocator::vtbl{};
Vtbl CommandList::vtbl{};
Vtbl CommandQueue::vtbl{};
Vtbl Debug::vtbl{};
Vtbl PipelineState::vtbl{};
Vtbl RootSignature::vtbl{};
Vtbl Fence::vtbl{};
Vtbl QueryHeap::vtbl{};
Vtbl NativeHeap::vtbl{};

const int *arityTable(ObjectKind kind, size_t *count) {
  switch (kind) {
  case ObjectKind::Device: *count = 44; return deviceArity;
  case ObjectKind::Resource: *count = 15; return resourceArity;
  case ObjectKind::DescriptorHeap: *count = 11; return heapArity;
  case ObjectKind::CommandAllocator: *count = 9; return allocatorArity;
  case ObjectKind::CommandList: *count = 60; return listArity;
  case ObjectKind::CommandQueue: *count = 19; return queueArity;
  case ObjectKind::Debug: *count = 4; return debugArity;
  case ObjectKind::PipelineState: *count = 9; return pipelineArity;
  case ObjectKind::RootSignature: *count = 8; return rootArity;
  case ObjectKind::Fence: *count = 11; return fenceArity;
  case ObjectKind::QueryHeap: *count = 8; return queryArity;
  case ObjectKind::NativeHeap: *count = 9; return nativeHeapArity;
  }
  *count = 0;
  return nullptr;
}

const Vtbl *vtblFor(ObjectKind kind) {
  switch (kind) {
  case ObjectKind::Device: return &Device::vtbl;
  case ObjectKind::Resource: return &Resource::vtbl;
  case ObjectKind::DescriptorHeap: return &DescriptorHeap::vtbl;
  case ObjectKind::CommandAllocator: return &CommandAllocator::vtbl;
  case ObjectKind::CommandList: return &CommandList::vtbl;
  case ObjectKind::CommandQueue: return &CommandQueue::vtbl;
  case ObjectKind::Debug: return &Debug::vtbl;
  case ObjectKind::PipelineState: return &PipelineState::vtbl;
  case ObjectKind::RootSignature: return &RootSignature::vtbl;
  case ObjectKind::Fence: return &Fence::vtbl;
  case ObjectKind::QueryHeap: return &QueryHeap::vtbl;
  case ObjectKind::NativeHeap: return &NativeHeap::vtbl;
  }
  return nullptr;
}

std::shared_ptr<Backend> selectBackend(BackendKind *selected, const char **reason) {
  BackendKind reported = BackendKind::Software;
  const char *why = "backend factory unavailable";
  std::shared_ptr<Backend> backend = createBestBackend(&reported, &why);
  if (!backend)
    why = "no backend available";
  // The backend object is the source of truth; the factory out-parameter is advisory.
  const BackendKind kind = backend ? backend->kind() : reported;
  if (selected)
    *selected = kind;
  if (reason)
    *reason = why;
  if (!backend || kind == BackendKind::Software || !backend->available()) {
    if (selected)
      *selected = BackendKind::Software;
    if (reason && backend)
      *reason = kind == BackendKind::Software ? "software backend cannot present"
                                              : "present backend unavailable";
    return {};
  }
  if (backend->initialize({1, 1, PixelFormat::ARGB8888}) != Status::Ok) {
    if (selected)
      *selected = BackendKind::Software;
    if (reason)
      *reason = "present backend initialization failed";
    return {};
  }
  return backend;
}

HRESULT presentSurface(const Surface &surface, Backend *backend, BackendKind *selected) {
  const BackendKind kind = backend ? backend->kind() : BackendKind::Software;
  if (selected)
    *selected = kind;
  if (!backend || kind == BackendKind::Software || !backend->available())
    return E_FAIL;
  if (!surface.valid())
    return E_INVALIDARG;
  const BackendDesc desc{surface.width(), surface.height(), surface.format()};
  if (backend->initialize(desc) != Status::Ok)
    return E_FAIL;
  u64 texture = 0;
  if (backend->createTexture(surface.width(), surface.height(), surface.format(),
                             surface.pixels(), &texture) != Status::Ok)
    return E_FAIL;
  // Only the injected backend presents; there is no D3D12/DXGI swapchain or WSI claim here.
  const Status status = backend->present();
  backend->destroyResource(texture);
  return status == Status::Ok ? S_OK : E_FAIL;
}

bool listState(void *face, BackendState *out) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || !out)
    return false;
  *out = list->state;
  return true;
}

} // namespace d3d12

using namespace d3d12;

extern "C" HRESULT OV_STDCALL D3D12CreateDevice(void *adapter, u32 minimumFeatureLevel,
                                                const Guid &iid, void **device) {
  (void)adapter;
  (void)minimumFeatureLevel;
  if (!device)
    return E_INVALIDARG;
  *device = nullptr;
  if (!deviceIid(iid))
    return E_NOINTERFACE;
  initVtables();
  auto *object = new Device();
  object->face = {&Device::vtbl, object};
  object->keeper.reset(object);
  BackendKind kind = BackendKind::Software;
  object->backend = selectBackend(&kind, &object->backendReason);
  object->backendKind = object->backend ? object->backend->kind() : BackendKind::Software;
  *device = &object->face;
  return S_OK;
}

extern "C" HRESULT OV_STDCALL D3D12GetDebugInterface(const Guid &iid, void **debug) {
  if (!debug)
    return E_INVALIDARG;
  *debug = nullptr;
  if (!(iid == abi::IID_ID3D12Debug) && !(iid == IID_IUnknown))
    return E_NOINTERFACE;
  initVtables();
  auto *object = new Debug();
  object->face = {&Debug::vtbl, object};
  object->keeper.reset(object);
  *debug = &object->face;
  return S_OK;
}

} // namespace ov
