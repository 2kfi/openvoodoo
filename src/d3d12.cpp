#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d12_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <memory>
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

struct Device;
struct Resource;
struct DescriptorHeap;
struct CommandAllocator;
struct CommandList;
struct CommandQueue;
struct Debug;

struct Descriptor {
  std::shared_ptr<Resource> resource;
};

struct Device {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  std::vector<std::weak_ptr<Resource>> resources;
  std::vector<std::weak_ptr<DescriptorHeap>> heaps;
  std::shared_ptr<Device> keeper;
};

struct Resource {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  Surface surface;
  u32 dimension = 0;
  u32 format = 0;
  std::weak_ptr<Device> device;
  std::shared_ptr<Resource> keeper;
};

struct DescriptorHeap {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  abi::D3D12DescriptorHeapDesc desc{};
  std::vector<Descriptor> descriptors;
  std::shared_ptr<DescriptorHeap> keeper;
};

struct CommandAllocator {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  u32 type = 0;
  std::shared_ptr<CommandAllocator> keeper;
};

struct CommandList {
  struct Command {
    enum class Kind { Clear, Draw } kind = Kind::Clear;
    std::shared_ptr<Resource> target;
    Color color{};
    Rect viewport{};
    bool hasViewport = false;
    std::vector<Vertex> vertices;
  };

  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  u32 type = 0;
  bool closed = false;
  u32 topology = 0;
  std::shared_ptr<Resource> vertexBuffer;
  size_t vertexOffset = 0;
  u32 vertexSize = 0;
  u32 vertexStride = 0;
  std::shared_ptr<Resource> renderTarget;
  Rect viewport{};
  bool hasViewport = false;
  std::vector<Command> commands;
  std::weak_ptr<CommandAllocator> allocator;
  std::weak_ptr<Device> device;
  std::shared_ptr<CommandList> keeper;
};

struct CommandQueue {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  abi::D3D12CommandQueueDesc desc{};
  std::shared_ptr<CommandQueue> keeper;
};

struct Debug {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  std::shared_ptr<Debug> keeper;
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

Resource *findResource(Device *device, u64 address) {
  for (const auto &weak : device->resources) {
    auto resource = weak.lock();
    if (!resource)
      continue;
    const u64 base = reinterpret_cast<u64>(resource->surface.pixels());
    if (address >= base && address - base <= surfaceBytes(resource->surface))
      return resource.get();
  }
  return nullptr;
}

Descriptor *findDescriptor(Device *device, abi::D3D12CpuDescriptorHandle handle) {
  if (!device || !handle.ptr)
    return nullptr;
  for (const auto &weak : device->heaps) {
    auto heap = weak.lock();
    if (!heap || heap->descriptors.empty())
      continue;
    const size_t base = reinterpret_cast<size_t>(heap->descriptors.data());
    if (handle.ptr < base)
      continue;
    const size_t offset = handle.ptr - base;
    if (offset % sizeof(Descriptor) == 0 && offset / sizeof(Descriptor) < heap->descriptors.size())
      return &heap->descriptors[offset / sizeof(Descriptor)];
  }
  return nullptr;
}

Color clearColor(const float color[4]) {
  auto channel = [](float value) -> u8 {
    if (std::isnan(value) || value <= 0.0f)
      return 0;
    return static_cast<u8>(std::min(255.0f, std::min(1.0f, value) * 255.0f));
  };
  return {channel(color[0]), channel(color[1]), channel(color[2]), channel(color[3])};
}

ULONG OV_STDCALL deviceAddRef(void *face);
ULONG OV_STDCALL resourceAddRef(void *face);
ULONG OV_STDCALL heapAddRef(void *face);
ULONG OV_STDCALL allocatorAddRef(void *face);
ULONG OV_STDCALL listAddRef(void *face);
ULONG OV_STDCALL queueAddRef(void *face);
ULONG OV_STDCALL debugAddRef(void *face);

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  return query(face, iid, result, {&IID_IUnknown, &abi::IID_ID3D12Object, &abi::IID_ID3D12Device}, deviceAddRef);
}

ULONG OV_STDCALL deviceAddRef(void *face) {
  Device *device = as<Device>(face, &Device::vtbl);
  return device ? ++device->refs : 0;
}

ULONG OV_STDCALL deviceRelease(void *face) { return release(as<Device>(face, &Device::vtbl)); }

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
  if (!device || !allocator || nodeMask != 0 || type != abi::D3D12_COMMAND_LIST_TYPE_DIRECT ||
      initialState)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !supports(iid, {&abi::IID_ID3D12CommandList,
                                           &abi::IID_ID3D12GraphicsCommandList}))
    return E_NOINTERFACE;
  auto *list = new CommandList();
  list->type = type;
  list->allocator = allocator->keeper;
  list->device = device->keeper;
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
  if (!device || !desc || desc->type != abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV ||
      desc->numDescriptors == 0 || desc->numDescriptors > 4096 ||
      desc->flags != abi::D3D12_DESCRIPTOR_HEAP_FLAG_NONE)
    return E_INVALIDARG;
  if (!pageableIid(iid) && !(iid == abi::IID_ID3D12DescriptorHeap))
    return E_NOINTERFACE;
  auto *heap = new DescriptorHeap();
  heap->desc = *desc;
  heap->descriptors.resize(desc->numDescriptors);
  heap->face = {&DescriptorHeap::vtbl, heap};
  heap->keeper.reset(heap);
  track(device->heaps, heap->keeper);
  *result = &heap->face;
  return S_OK;
}

UINT OV_STDCALL deviceHandleIncrement(void *face, u32 type) {
  (void)face;
  return type == abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV ? static_cast<UINT>(sizeof(Descriptor)) : 0;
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
      desc->sampleDesc.quality != 0)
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
  resource->dimension = desc->dimension;
  resource->format = desc->format;
  resource->device = device->keeper;
  resource->face = {&Resource::vtbl, resource};
  resource->keeper = keeper;
  track(device->resources, keeper);
  *result = &resource->face;
  return S_OK;
}

void OV_STDCALL deviceCreateRtv(void *face, void *resourceFace, const void *viewDesc,
                                abi::D3D12CpuDescriptorHandle descriptor) {
  Device *device = as<Device>(face, &Device::vtbl);
  Resource *resource = as<Resource>(resourceFace, &Resource::vtbl);
  if (!device || !resource || viewDesc)
    return;
  Descriptor *entry = findDescriptor(device, descriptor);
  if (entry)
    entry->resource = resource->keeper;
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

abi::D3D12CpuDescriptorHandle OV_STDCALL heapCpuStart(void *face) {
  DescriptorHeap *heap = as<DescriptorHeap>(face, &DescriptorHeap::vtbl);
  return {heap && !heap->descriptors.empty()
              ? reinterpret_cast<size_t>(heap->descriptors.data())
              : 0};
}

abi::D3D12GpuDescriptorHandle OV_STDCALL heapGpuStart(void *) { return {0}; }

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
  list->closed = false;
  list->topology = 0;
  list->vertexBuffer.reset();
  list->renderTarget.reset();
  list->hasViewport = false;
  list->commands.clear();
  return S_OK;
}

void OV_STDCALL listClearState(void *face, void *pipelineState) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || pipelineState)
    return;
  list->topology = 0;
  list->vertexBuffer.reset();
  list->renderTarget.reset();
  list->hasViewport = false;
}

void OV_STDCALL listTopology(void *face, u32 topology) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (list)
    list->topology = topology == abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST ? topology : 0;
}

void OV_STDCALL listViewports(void *face, UINT count, const abi::D3D12Viewport *viewports) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->hasViewport = false;
  if (count == 0)
    return;
  if (!viewports)
    return;
  auto clampInt = [](float v) {
    return static_cast<int>(std::max(0.0f, std::min(32767.0f, std::floor(v))));
  };
  list->viewport = {clampInt(viewports[0].topLeftX), clampInt(viewports[0].topLeftY),
                    clampInt(viewports[0].topLeftX + viewports[0].width),
                    clampInt(viewports[0].topLeftY + viewports[0].height)};
  list->hasViewport = list->viewport.left < list->viewport.right &&
                      list->viewport.top < list->viewport.bottom;
}

void OV_STDCALL listVertexBuffers(void *face, UINT startSlot, UINT viewCount,
                                  const abi::D3D12VertexBufferView *views) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || startSlot != 0 || viewCount != 1 || !views)
    return;
  auto owner = list->device.lock();
  Device *device = owner.get();
  if (!device)
    return;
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

void OV_STDCALL listRenderTargets(void *face, UINT count,
                                  const abi::D3D12CpuDescriptorHandle *descriptors, BOOL,
                                  const abi::D3D12CpuDescriptorHandle *) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list)
    return;
  list->renderTarget.reset();
  if (count == 0 || !descriptors)
    return;
  auto owner = list->device.lock();
  Descriptor *descriptor = findDescriptor(owner.get(), descriptors[0]);
  if (descriptor)
    list->renderTarget = descriptor->resource;
}

void OV_STDCALL listClear(void *face, abi::D3D12CpuDescriptorHandle descriptor,
                          const float color[4], UINT rectCount, const Rect *) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || list->closed || !color || rectCount != 0)
    return;
  auto owner = list->device.lock();
  Descriptor *entry = findDescriptor(owner.get(), descriptor);
  if (!entry || !entry->resource)
    return;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::Clear;
  command.target = entry->resource;
  command.color = clearColor(color);
  list->commands.push_back(std::move(command));
}

void OV_STDCALL listDraw(void *face, UINT vertexCount, UINT instanceCount, UINT startVertex,
                         UINT startInstance) {
  CommandList *list = as<CommandList>(face, &CommandList::vtbl);
  if (!list || list->closed || instanceCount != 1 || startInstance != 0 || !list->renderTarget ||
      list->topology != abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST || !list->vertexBuffer ||
      list->vertexStride != 10 * sizeof(float))
    return;
  const size_t offset = list->vertexOffset + static_cast<size_t>(startVertex) * list->vertexStride;
  if (offset > list->vertexSize || vertexCount > (list->vertexSize - offset) / list->vertexStride)
    return;
  const u8 *bytes = list->vertexBuffer->surface.pixels() + offset;
  CommandList::Command command;
  command.kind = CommandList::Command::Kind::Draw;
  command.target = list->renderTarget;
  command.viewport = list->viewport;
  command.hasViewport = list->hasViewport;
  command.vertices.reserve(vertexCount);
  for (UINT i = 0; i < vertexCount; ++i) {
    const float *raw = reinterpret_cast<const float *>(bytes + static_cast<size_t>(i) * list->vertexStride);
    u32 argb = 0;
    std::memcpy(&argb, raw + 7, sizeof(argb));
    Vertex vertex;
    vertex.position = {raw[0], raw[1], raw[2], raw[3]};
    vertex.normal = {raw[4], raw[5], raw[6], 0};
    vertex.diffuse = makeColor(argb);
    vertex.u = raw[8];
    vertex.v = raw[9];
    command.vertices.push_back(vertex);
  }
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

void executeCommand(CommandList::Command &command) {
  if (!command.target)
    return;
  if (command.kind == CommandList::Command::Kind::Clear) {
    command.target->surface.clear(command.color);
    return;
  }
  if (command.vertices.empty())
    return;
  Rasterizer raster(command.target->surface);
  const Rect area = command.hasViewport ? command.viewport
                                         : Rect{0, 0, command.target->surface.width(),
                                                command.target->surface.height()};
  raster.setViewport(area);
  raster.setScissor(area);
  raster.setDepthTest(false);
  raster.drawTriangles(command.vertices.data(), command.vertices.size());
}

void OV_STDCALL queueExecute(void *face, UINT count, void *const *lists) {
  if (!as<CommandQueue>(face, &CommandQueue::vtbl) || !lists)
    return;
  for (UINT i = 0; i < count; ++i) {
    CommandList *list = as<CommandList>(lists[i], &CommandList::vtbl);
    if (!list || !list->closed)
      continue;
    for (auto &command : list->commands)
      executeCommand(command);
  }
}

void OV_STDCALL queueGetDesc(void *face, abi::D3D12CommandQueueDesc *desc) {
  CommandQueue *queue = as<CommandQueue>(face, &CommandQueue::vtbl);
  if (queue && desc)
    *desc = queue->desc;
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
    3, 3, 2, 7, 4, 5, 4, 7, 3, 7,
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

} // namespace

void initVtables() {
  fillStubs(Device::vtbl, deviceArity, 44);
  set<0>(Device::vtbl, deviceQuery);
  set<1>(Device::vtbl, deviceAddRef);
  set<2>(Device::vtbl, deviceRelease);
  set<7>(Device::vtbl, deviceGetNodeCount);
  set<8>(Device::vtbl, deviceCreateQueue);
  set<9>(Device::vtbl, deviceCreateAllocator);
  set<12>(Device::vtbl, deviceCreateList);
  set<14>(Device::vtbl, deviceCreateHeap);
  set<15>(Device::vtbl, deviceHandleIncrement);
  set<20>(Device::vtbl, deviceCreateRtv);
  set<27>(Device::vtbl, deviceCreateResource);

  fillStubs(Resource::vtbl, resourceArity, 15);
  set<0>(Resource::vtbl, resourceQuery);
  set<1>(Resource::vtbl, resourceAddRef);
  set<2>(Resource::vtbl, resourceRelease);
  set<8>(Resource::vtbl, resourceMap);
  set<9>(Resource::vtbl, resourceUnmap);
  set<11>(Resource::vtbl, resourceAddress);

  fillStubs(DescriptorHeap::vtbl, heapArity, 11);
  set<0>(DescriptorHeap::vtbl, heapQuery);
  set<1>(DescriptorHeap::vtbl, heapAddRef);
  set<2>(DescriptorHeap::vtbl, heapRelease);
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
  set<9>(CommandList::vtbl, listClose);
  set<10>(CommandList::vtbl, listReset);
  set<11>(CommandList::vtbl, listClearState);
  set<12>(CommandList::vtbl, listDraw);
  set<20>(CommandList::vtbl, listTopology);
  set<21>(CommandList::vtbl, listViewports);
  set<44>(CommandList::vtbl, listVertexBuffers);
  set<46>(CommandList::vtbl, listRenderTargets);
  set<48>(CommandList::vtbl, listClear);

  fillStubs(CommandQueue::vtbl, queueArity, 19);
  set<0>(CommandQueue::vtbl, queueQuery);
  set<1>(CommandQueue::vtbl, queueAddRef);
  set<2>(CommandQueue::vtbl, queueRelease);
  set<10>(CommandQueue::vtbl, queueExecute);
  set<18>(CommandQueue::vtbl, queueGetDesc);

  fillStubs(Debug::vtbl, debugArity, 4);
  set<0>(Debug::vtbl, debugQuery);
  set<1>(Debug::vtbl, debugAddRef);
  set<2>(Debug::vtbl, debugRelease);
  set<3>(Debug::vtbl, debugEnableLayer);
}

Vtbl Device::vtbl{};
Vtbl Resource::vtbl{};
Vtbl DescriptorHeap::vtbl{};
Vtbl CommandAllocator::vtbl{};
Vtbl CommandList::vtbl{};
Vtbl CommandQueue::vtbl{};
Vtbl Debug::vtbl{};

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
