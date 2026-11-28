#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d11_abi.h"
#include "ov/rasterizer.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace ov {
namespace d3d11 {

using Vtbl = compat::Vtbl<128>;
using compat::fillStubs;
using compat::set;

struct Face {
  const Vtbl *vtbl;
  void *object;
};

struct DeviceObject;
struct ContextObject;

struct ResourceObject {
  static Vtbl bufferVtbl;
  static Vtbl textureVtbl;
  Face face;
  ULONG refs = 1;
  u32 dimension = 0;
  abi11::BufferDesc bufferDesc{};
  abi11::Texture2DDesc textureDesc{};
  std::unique_ptr<Surface> owned;
  Surface *surface = nullptr;
  std::vector<u8> bytes;
  std::shared_ptr<ResourceObject> keeper;
};

enum ViewKind { ViewRenderTarget, ViewShaderResource, ViewDepthStencil };

struct ViewObject {
  static Vtbl renderTargetVtbl;
  static Vtbl shaderResourceVtbl;
  static Vtbl depthStencilVtbl;
  Face face;
  ULONG refs = 1;
  ViewKind kind = ViewRenderTarget;
  std::shared_ptr<ResourceObject> resource;
  std::shared_ptr<ViewObject> keeper;
};

enum StateKind { StateBlend, StateDepthStencil, StateRasterizer, StateSampler };

struct StateObject {
  static Vtbl blendVtbl;
  static Vtbl depthStencilVtbl;
  static Vtbl rasterizerVtbl;
  static Vtbl samplerVtbl;
  Face face;
  ULONG refs = 1;
  StateKind kind = StateBlend;
  std::shared_ptr<StateObject> keeper;
};

struct DeviceObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  u32 flags = 0;
  u32 level = abi11::D3D_FEATURE_LEVEL_11_0;
  ContextObject *context = nullptr;
  Surface target;
  Rasterizer raster;
  DeviceObject() : target(640, 480, PixelFormat::ARGB8888), raster(target) {}
};

struct ContextObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  std::shared_ptr<ResourceObject> vertexBuffer;
  std::shared_ptr<ViewObject> renderTarget;
  u32 stride = 0;
  u32 topology = abi11::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

  explicit ContextObject(DeviceObject *owner) : device(owner) {}
};

struct SwapChainObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi11::SwapChainDesc desc{};
  std::unique_ptr<Surface> front;
  std::shared_ptr<ResourceObject> back;

  SwapChainObject(DeviceObject *owner, const abi11::SwapChainDesc &swapDesc,
                  std::unique_ptr<Surface> frontSurface, std::shared_ptr<ResourceObject> backBuffer)
      : device(owner), desc(swapDesc), front(std::move(frontSurface)),
        back(std::move(backBuffer)) {}
};

constexpr u32 MaxBufferBytes = 16u * 1024u * 1024u;
constexpr u32 MaxTextureDimension = 8192;

DeviceObject *asDevice(void *face) { return static_cast<DeviceObject *>(static_cast<Face *>(face)->object); }
ContextObject *asContext(void *face) { return static_cast<ContextObject *>(static_cast<Face *>(face)->object); }
ResourceObject *asResource(void *face) { return static_cast<ResourceObject *>(static_cast<Face *>(face)->object); }
ViewObject *asView(void *face) { return static_cast<ViewObject *>(static_cast<Face *>(face)->object); }
StateObject *asState(void *face) { return static_cast<StateObject *>(static_cast<Face *>(face)->object); }
SwapChainObject *asSwapChain(void *face) { return static_cast<SwapChainObject *>(static_cast<Face *>(face)->object); }

template <typename T> T *makeObject(u32 dimension) {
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

HRESULT OV_STDCALL deviceCreateBuffer(void *face, const abi11::BufferDesc *desc,
                                      const abi11::SubresourceData *initialData, void **result) {
  (void)face;
  if (!desc || !result)
    return E_INVALIDARG;
  *result = nullptr;
  if (desc->byteWidth == 0 || desc->byteWidth > MaxBufferBytes)
    return E_INVALIDARG;
  ResourceObject *buffer = makeObject<ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_BUFFER);
  buffer->bufferDesc = *desc;
  buffer->bytes.resize(desc->byteWidth);
  if (initialData && initialData->sysMem)
    std::memcpy(buffer->bytes.data(), initialData->sysMem, desc->byteWidth);
  *result = &buffer->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateTexture2D(void *face, const abi11::Texture2DDesc *desc,
                                         const abi11::SubresourceData *initialData, void **result) {
  (void)face;
  if (!desc || !result)
    return E_INVALIDARG;
  *result = nullptr;
  if (desc->width == 0 || desc->height == 0 || desc->width > MaxTextureDimension ||
      desc->height > MaxTextureDimension || desc->mipLevels > 1 || desc->arraySize != 1 ||
      desc->format != abi11::DXGI_FORMAT_R8G8B8A8_UNORM)
    return E_INVALIDARG;
  const size_t rowBytes = static_cast<size_t>(desc->width) * 4;
  const u32 pitch = initialData ? initialData->sysMemPitch : 0;
  if (initialData && initialData->sysMem && pitch && pitch < rowBytes)
    return E_INVALIDARG;
  auto texture = std::unique_ptr<Surface>(new Surface());
  if (!texture->create(static_cast<int>(desc->width), static_cast<int>(desc->height),
                       PixelFormat::ARGB8888))
    return E_OUTOFMEMORY;
  if (initialData && initialData->sysMem) {
    const size_t step = pitch ? pitch : rowBytes;
    const u8 *src = static_cast<const u8 *>(initialData->sysMem);
    for (u32 y = 0; y < desc->height; ++y)
      std::memcpy(texture->row(static_cast<int>(y)), src + static_cast<size_t>(y) * step, rowBytes);
  }
  ResourceObject *resource = makeObject<ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D);
  resource->textureDesc = *desc;
  resource->owned = std::move(texture);
  resource->surface = resource->owned.get();
  *result = &resource->face;
  return S_OK;
}

ResourceObject *textureResource(void *resource, void **result) {
  *result = nullptr;
  if (!resource)
    return nullptr;
  ResourceObject *texture = asResource(resource);
  if (texture->dimension != abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D || !texture->surface)
    return nullptr;
  return texture;
}

HRESULT OV_STDCALL deviceCreateRenderTargetView(void *face, void *resource, void *, void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  ResourceObject *texture = textureResource(resource, result);
  if (!texture)
    return E_INVALIDARG;
  auto *view = new ViewObject();
  view->kind = ViewRenderTarget;
  view->resource = texture->keeper;
  view->face = {&ViewObject::renderTargetVtbl, view};
  view->keeper = std::shared_ptr<ViewObject>(view);
  *result = &view->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateShaderResourceView(void *face, void *resource, void *, void **result) {
  (void)face;
  if (!result)
    return E_INVALIDARG;
  ResourceObject *texture = textureResource(resource, result);
  if (!texture)
    return E_INVALIDARG;
  auto *view = new ViewObject();
  view->kind = ViewShaderResource;
  view->resource = texture->keeper;
  view->face = {&ViewObject::shaderResourceVtbl, view};
  view->keeper = std::shared_ptr<ViewObject>(view);
  *result = &view->face;
  return S_OK;
}

HRESULT OV_STDCALL makeState(void **result, StateKind kind, const Vtbl *vtbl) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto *state = new StateObject();
  state->kind = kind;
  state->face = {vtbl, state};
  state->keeper = std::shared_ptr<StateObject>(state);
  *result = &state->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateBlendState(void *, void *, void **result) {
  return makeState(result, StateBlend, &StateObject::blendVtbl);
}

HRESULT OV_STDCALL deviceCreateDepthStencilState(void *, void *, void **result) {
  return makeState(result, StateDepthStencil, &StateObject::depthStencilVtbl);
}

HRESULT OV_STDCALL deviceCreateRasterizerState(void *, void *, void **result) {
  return makeState(result, StateRasterizer, &StateObject::rasterizerVtbl);
}

HRESULT OV_STDCALL deviceCreateSamplerState(void *, void *, void **result) {
  return makeState(result, StateSampler, &StateObject::samplerVtbl);
}

u32 OV_STDCALL deviceGetFeatureLevel(void *face) { return asDevice(face)->level; }
u32 OV_STDCALL deviceGetCreationFlags(void *face) { return asDevice(face)->flags; }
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

HRESULT OV_STDCALL contextMap(void *face, void *resource, u32, u32 mapType, u32,
                              abi11::MappedSubresource *mapped) {
  (void)face;
  if (!resource || !mapped || (mapType != abi11::D3D11_MAP_READ &&
                               mapType != abi11::D3D11_MAP_WRITE_DISCARD))
    return E_INVALIDARG;
  ResourceObject *object = asResource(resource);
  if (object->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER) {
    mapped->data = object->bytes.empty() ? nullptr : object->bytes.data();
    mapped->rowPitch = static_cast<u32>(object->bytes.size());
    mapped->depthPitch = mapped->rowPitch;
  } else if (object->surface) {
    mapped->data = object->surface->pixels();
    mapped->rowPitch = static_cast<u32>(object->surface->pitch());
    mapped->depthPitch = mapped->rowPitch * static_cast<u32>(object->surface->height());
  } else {
    return E_INVALIDARG;
  }
  return mapped->data ? S_OK : E_INVALIDARG;
}

HRESULT OV_STDCALL contextUnmap(void *, void *resource, u32) {
  return resource ? S_OK : E_INVALIDARG;
}

HRESULT OV_STDCALL contextIASetVertexBuffers(void *face, u32 startSlot, u32 count, void **buffers,
                                             const u32 *strides, const u32 *offsets) {
  ContextObject *context = asContext(face);
  if (startSlot != 0 || count > 1 || !buffers || !buffers[0])
    return E_INVALIDARG;
  if (strides && *strides < sizeof(Vertex))
    return E_INVALIDARG;
  if (offsets && *offsets != 0)
    return E_INVALIDARG;
  ResourceObject *buffer = asResource(buffers[0]);
  if (buffer->dimension != abi11::D3D11_RESOURCE_DIMENSION_BUFFER)
    return E_INVALIDARG;
  context->vertexBuffer = buffer->keeper;
  context->stride = strides ? *strides : static_cast<u32>(sizeof(Vertex));
  return S_OK;
}

HRESULT OV_STDCALL contextIASetPrimitiveTopology(void *face, u32 topology) {
  asContext(face)->topology = topology;
  return S_OK;
}

HRESULT OV_STDCALL contextOMSetRenderTargets(void *face, u32 count, void **views, void *depthView) {
  (void)depthView;
  if (count > 1 || (count && !views))
    return E_INVALIDARG;
  ContextObject *context = asContext(face);
  context->renderTarget.reset();
  if (count && views[0]) {
    ViewObject *view = asView(views[0]);
    if (view->kind != ViewRenderTarget)
      return E_INVALIDARG;
    context->renderTarget = view->keeper;
  }
  return S_OK;
}

HRESULT OV_STDCALL contextRSSetViewports(void *face, u32 count, const abi11::Viewport *viewports) {
  if (count > 16 || !viewports)
    return E_INVALIDARG;
  DeviceObject *device = asContext(face)->device;
  if (!device)
    return E_FAIL;
  if (count == 0)
    return S_OK;
  const abi11::Viewport &vp = viewports[0];
  const int x = static_cast<int>(vp.topLeftX);
  const int y = static_cast<int>(vp.topLeftY);
  const int w = static_cast<int>(vp.width);
  const int h = static_cast<int>(vp.height);
  if (w <= 0 || h <= 0)
    return E_INVALIDARG;
  device->raster.setViewport({x, y, x + w, y + h});
  return S_OK;
}

u8 colorByte(float value) {
  if (!(value > 0.0f))
    return 0;
  if (value >= 1.0f)
    return 255;
  return static_cast<u8>(value * 255.0f + 0.5f);
}

HRESULT OV_STDCALL contextClearRenderTargetView(void *face, void *viewFace, const float *color) {
  if (!viewFace || !color)
    return E_INVALIDARG;
  ViewObject *view = asView(viewFace);
  if (view->kind != ViewRenderTarget || !view->resource || !view->resource->surface)
    return E_INVALIDARG;
  (void)face;
  view->resource->surface->clear({colorByte(color[0]), colorByte(color[1]), colorByte(color[2]),
                                  colorByte(color[3])});
  return S_OK;
}

HRESULT OV_STDCALL contextUpdateSubresource(void *, void *resource, u32, const void *box,
                                            const void *data, u32 rowPitch, u32) {
  (void)box;
  if (!resource || !data)
    return E_INVALIDARG;
  ResourceObject *object = asResource(resource);
  if (object->dimension == abi11::D3D11_RESOURCE_DIMENSION_BUFFER) {
    if (object->bytes.size() < object->bufferDesc.byteWidth)
      return E_INVALIDARG;
    std::memcpy(object->bytes.data(), data, object->bufferDesc.byteWidth);
    return S_OK;
  }
  if (!object->surface)
    return E_INVALIDARG;
  const size_t rowBytes = static_cast<size_t>(object->surface->width()) * 4;
  if (rowPitch < rowBytes)
    return E_INVALIDARG;
  const u8 *src = static_cast<const u8 *>(data);
  for (int y = 0; y < object->surface->height(); ++y)
    std::memcpy(object->surface->row(y), src + static_cast<size_t>(y) * rowPitch, rowBytes);
  return S_OK;
}

HRESULT OV_STDCALL contextDraw(void *face, u32 vertexCount, u32 startVertex) {
  ContextObject *context = asContext(face);
  if (!context->vertexBuffer || !vertexCount || !context->device)
    return abi11::DXGI_ERROR_INVALID_CALL;
  const std::vector<u8> &bytes = context->vertexBuffer->bytes;
  const size_t stride = context->stride;
  if (stride < sizeof(Vertex) || startVertex > bytes.size() / stride ||
      vertexCount > (bytes.size() - static_cast<size_t>(startVertex) * stride) / stride)
    return abi11::DXGI_ERROR_INVALID_CALL;
  std::vector<Vertex> vertices;
  vertices.reserve(vertexCount);
  const u8 *base = bytes.data() + static_cast<size_t>(startVertex) * stride;
  for (u32 i = 0; i < vertexCount; ++i) {
    Vertex vertex;
    std::memcpy(&vertex, base + static_cast<size_t>(i) * stride, sizeof(vertex));
    vertices.push_back(vertex);
  }
  if (context->topology == abi11::D3D_PRIMITIVE_TOPOLOGY_POINTLIST)
    context->device->raster.drawPoints(vertices.data(), vertices.size());
  else if (context->topology == abi11::D3D_PRIMITIVE_TOPOLOGY_LINELIST)
    context->device->raster.drawLines(vertices.data(), vertices.size());
  else
    context->device->raster.drawTriangles(vertices.data(), vertices.size());
  return S_OK;
}

HRESULT OV_STDCALL contextFlush(void *face) {
  (void)face;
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
  if (refs == 0)
    resource->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL resourceGetType(void *face, u32 *dimension) {
  if (!dimension)
    return E_INVALIDARG;
  *dimension = asResource(face)->dimension;
  return S_OK;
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

HRESULT OV_STDCALL stateQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  StateObject *state = asState(face);
  const Guid &specific = state->kind == StateBlend       ? abi11::IID_ID3D11BlendState
                         : state->kind == StateDepthStencil ? abi11::IID_ID3D11DepthStencilState
                         : state->kind == StateRasterizer   ? abi11::IID_ID3D11RasterizerState
                                                            : abi11::IID_ID3D11SamplerState;
  if (iid == IID_IUnknown || iid == abi11::IID_ID3D11DeviceChild || iid == specific) {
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

HRESULT OV_STDCALL swapPresent(void *face, u32, u32) {
  SwapChainObject *swap = asSwapChain(face);
  if (!swap->device || !swap->front)
    return E_FAIL;
  std::swap(swap->device->target, *swap->front);
  return S_OK;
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

u32 selectLevel(const u32 *levels, u32 count) {
  if (!levels || count == 0)
    return abi11::D3D_FEATURE_LEVEL_11_0;
  u32 best = 0;
  for (u32 i = 0; i < count; ++i)
    if (levels[i] <= abi11::D3D_FEATURE_LEVEL_11_0)
      best = std::max(best, levels[i]);
  return best;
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
    2, 0, 0, 3, 2, 3, 4, 2, 2, 3,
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
  set<7>(table, resourceGetType);
}

void initViewVtbl(Vtbl &table) {
  fillStubs(table, viewArity, 9);
  set<0>(table, viewQuery);
  set<1>(table, viewAddRef);
  set<2>(table, viewRelease);
}

void initStateVtbl(Vtbl &table) {
  fillStubs(table, stateArity, 8);
  set<0>(table, stateQuery);
  set<1>(table, stateAddRef);
  set<2>(table, stateRelease);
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
  set<20>(DeviceObject::vtbl, deviceCreateBlendState);
  set<21>(DeviceObject::vtbl, deviceCreateDepthStencilState);
  set<22>(DeviceObject::vtbl, deviceCreateRasterizerState);
  set<23>(DeviceObject::vtbl, deviceCreateSamplerState);
  set<37>(DeviceObject::vtbl, deviceGetFeatureLevel);
  set<38>(DeviceObject::vtbl, deviceGetCreationFlags);
  set<39>(DeviceObject::vtbl, deviceGetDeviceRemovedReason);
  set<40>(DeviceObject::vtbl, deviceGetImmediateContext);

  fillStubs(ContextObject::vtbl, contextArity, 115);
  set<0>(ContextObject::vtbl, contextQuery);
  set<1>(ContextObject::vtbl, contextAddRef);
  set<2>(ContextObject::vtbl, contextRelease);
  set<3>(ContextObject::vtbl, contextGetDevice);
  set<13>(ContextObject::vtbl, contextDraw);
  set<14>(ContextObject::vtbl, contextMap);
  set<15>(ContextObject::vtbl, contextUnmap);
  set<18>(ContextObject::vtbl, contextIASetVertexBuffers);
  set<24>(ContextObject::vtbl, contextIASetPrimitiveTopology);
  set<33>(ContextObject::vtbl, contextOMSetRenderTargets);
  set<44>(ContextObject::vtbl, contextRSSetViewports);
  set<48>(ContextObject::vtbl, contextUpdateSubresource);
  set<50>(ContextObject::vtbl, contextClearRenderTargetView);
  set<111>(ContextObject::vtbl, contextFlush);

  fillStubs(SwapChainObject::vtbl, swapArity, 18);
  set<0>(SwapChainObject::vtbl, swapQuery);
  set<1>(SwapChainObject::vtbl, swapAddRef);
  set<2>(SwapChainObject::vtbl, swapRelease);
  set<3>(SwapChainObject::vtbl, swapGetDevice);
  set<8>(SwapChainObject::vtbl, swapPresent);
  set<9>(SwapChainObject::vtbl, swapGetBuffer);
  set<12>(SwapChainObject::vtbl, swapGetDesc);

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

} // namespace d3d11

extern "C" OV_EXPORT HRESULT OV_STDCALL D3D11CreateDevice(
    void *adapter, u32 driverType, void *software, u32 flags, const u32 *featureLevels,
    u32 levelCount, u32 sdkVersion, void **device, u32 *featureLevel, void **immediateContext) {
  (void)adapter;
  (void)driverType;
  (void)software;
  if (!d3d11::validCreation(sdkVersion, featureLevel, device, immediateContext))
    return E_INVALIDARG;
  const u32 level = d3d11::selectLevel(featureLevels, levelCount);
  if (level == 0)
    return E_INVALIDARG;
  d3d11::initVtables();
  *featureLevel = level;
  auto *object = new d3d11::DeviceObject();
  object->flags = flags;
  object->level = level;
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
  if (!swapChain)
    return E_INVALIDARG;
  *swapChain = nullptr;
  if (!swapChainDesc || swapChainDesc->bufferCount == 0 ||
      swapChainDesc->bufferDesc.width == 0 || swapChainDesc->bufferDesc.height == 0 ||
      swapChainDesc->bufferDesc.width > d3d11::MaxTextureDimension ||
      swapChainDesc->bufferDesc.height > d3d11::MaxTextureDimension)
    return E_INVALIDARG;
  const HRESULT result = D3D11CreateDevice(adapter, driverType, software, flags, featureLevels,
                                           levelCount, sdkVersion, device, featureLevel,
                                           immediateContext);
  if (result != S_OK)
    return result;
  auto *owner = static_cast<d3d11::DeviceObject *>(
      static_cast<d3d11::Face *>(*device)->object);
  const int width = static_cast<int>(swapChainDesc->bufferDesc.width);
  const int height = static_cast<int>(swapChainDesc->bufferDesc.height);
  if (!owner->target.create(width, height, PixelFormat::ARGB8888)) {
    d3d11::destroyFresh(owner,
                        static_cast<d3d11::ContextObject *>(
                            static_cast<d3d11::Face *>(*immediateContext)->object));
    *device = nullptr;
    *immediateContext = nullptr;
    return E_OUTOFMEMORY;
  }
  owner->raster.resize();
  auto front = std::unique_ptr<Surface>(new Surface(width, height, PixelFormat::ARGB8888));
  front->clear(makeColor(0xff000000));
  auto *back = d3d11::makeObject<d3d11::ResourceObject>(abi11::D3D11_RESOURCE_DIMENSION_TEXTURE2D);
  back->textureDesc.width = static_cast<u32>(width);
  back->textureDesc.height = static_cast<u32>(height);
  back->textureDesc.mipLevels = 1;
  back->textureDesc.arraySize = 1;
  back->textureDesc.format = abi11::DXGI_FORMAT_R8G8B8A8_UNORM;
  back->textureDesc.sampleDesc.count = 1;
  back->textureDesc.usage = abi11::D3D11_USAGE_DEFAULT;
  back->textureDesc.bindFlags = abi11::D3D11_BIND_RENDER_TARGET;
  back->surface = &owner->target;
  auto *swap = new d3d11::SwapChainObject(owner, *swapChainDesc, std::move(front), back->keeper);
  swap->face = {&d3d11::SwapChainObject::vtbl, swap};
  owner->refs++; // swapchain holds a device reference
  *swapChain = &swap->face;
  return S_OK;
}

} // namespace ov
