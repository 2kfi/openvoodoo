#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d10_abi.h"
#include "ov/surface.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace ov {
namespace d3d10 {

using Vtbl = compat::Vtbl<128>;
using Fn = compat::Fn;
using compat::fillStubs;
using compat::set;

struct Face {
  const Vtbl *vtbl;
  void *object;
};

struct DeviceObject;
struct SwapChainObject;
struct Texture2DObject;
struct BufferObject;
struct ViewObject;
struct StateObject;

struct DeviceObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
};

struct SwapChainObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::DXGI_SWAP_CHAIN_DESC desc{};
  std::shared_ptr<Texture2DObject> backBuffer;
  Surface front;
};

struct Texture2DObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::D3D10_TEXTURE2D_DESC desc{};
  Surface surface;
  std::shared_ptr<Texture2DObject> keeper;
};

struct BufferObject {
  static Vtbl vtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  abi10::D3D10_BUFFER_DESC desc{};
  std::vector<u8> bytes;
  std::shared_ptr<BufferObject> keeper;
};

enum class ViewKind { RTV, DSV, SRV };

struct ViewObject {
  static Vtbl rtvVtbl;
  static Vtbl dsvVtbl;
  static Vtbl srvVtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  ViewKind kind = ViewKind::RTV;
  std::shared_ptr<Texture2DObject> resource;
  std::shared_ptr<ViewObject> keeper;
};

enum class StateKind { Blend, DepthStencil, Rasterizer, Sampler };

struct StateObject {
  static Vtbl blendVtbl;
  static Vtbl depthStencilVtbl;
  static Vtbl rasterizerVtbl;
  static Vtbl samplerVtbl;
  Face face;
  ULONG refs = 1;
  DeviceObject *device = nullptr;
  StateKind kind = StateKind::Blend;
  std::shared_ptr<StateObject> keeper;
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

HRESULT OV_STDCALL deviceQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DeviceObject *device = asDevice(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Device)
    *result = &device->face;
  if (*result)
    deviceAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL deviceAddRef(void *face) { return ++asDevice(face)->refs; }

ULONG OV_STDCALL deviceRelease(void *face) {
  DeviceObject *device = asDevice(face);
  const ULONG refs = --device->refs;
  if (refs == 0)
    delete device;
  return refs;
}

HRESULT OV_STDCALL swapChainQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (iid == IID_IUnknown || iid == abi10::IID_IDXGISwapChain || iid == abi10::IID_IDXGIDeviceSubObject ||
      iid == abi10::IID_IDXGIObject)
    *result = &sc->face;
  if (*result)
    swapChainAddRef(face);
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
    if (device)
      deviceRelease(&device->face);
  }
  return refs;
}

HRESULT OV_STDCALL textureQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  Texture2DObject *tex = asTexture(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Texture2D || iid == abi10::IID_ID3D10Resource ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &tex->face;
  if (*result)
    textureAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL textureAddRef(void *face) { return ++asTexture(face)->refs; }

ULONG OV_STDCALL textureRelease(void *face) {
  Texture2DObject *tex = asTexture(face);
  const ULONG refs = --tex->refs;
  if (refs == 0)
    tex->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL bufferQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  BufferObject *buf = asBuffer(face);
  if (iid == IID_IUnknown || iid == abi10::IID_ID3D10Buffer || iid == abi10::IID_ID3D10Resource ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &buf->face;
  if (*result)
    bufferAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL bufferAddRef(void *face) { return ++asBuffer(face)->refs; }

ULONG OV_STDCALL bufferRelease(void *face) {
  BufferObject *buf = asBuffer(face);
  const ULONG refs = --buf->refs;
  if (refs == 0)
    buf->keeper.reset();
  return refs;
}

const Guid &viewIid(ViewKind kind) {
  if (kind == ViewKind::DSV)
    return abi10::IID_ID3D10DepthStencilView;
  if (kind == ViewKind::SRV)
    return abi10::IID_ID3D10ShaderResourceView;
  return abi10::IID_ID3D10RenderTargetView;
}

HRESULT OV_STDCALL viewQuery(void *face, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  ViewObject *view = asView(face);
  if (iid == IID_IUnknown || iid == viewIid(view->kind) || iid == abi10::IID_ID3D10View ||
      iid == abi10::IID_ID3D10DeviceChild)
    *result = &view->face;
  if (*result)
    viewAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL viewAddRef(void *face) { return ++asView(face)->refs; }

ULONG OV_STDCALL viewRelease(void *face) {
  ViewObject *view = asView(face);
  const ULONG refs = --view->refs;
  if (refs == 0) {
    view->resource.reset();
    view->keeper.reset();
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
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  StateObject *state = asState(face);
  if (iid == IID_IUnknown || iid == stateIid(state->kind) || iid == abi10::IID_ID3D10DeviceChild)
    *result = &state->face;
  if (*result)
    stateAddRef(face);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL stateAddRef(void *face) { return ++asState(face)->refs; }

ULONG OV_STDCALL stateRelease(void *face) {
  StateObject *state = asState(face);
  const ULONG refs = --state->refs;
  if (refs == 0)
    state->keeper.reset();
  return refs;
}

void OV_STDCALL vstub0(void*){}
#define OV_VSTUB(N, ...) void OV_STDCALL vstub##N(void*, __VA_ARGS__){}
OV_VSTUB(1, void*) OV_VSTUB(2, void*,void*) OV_VSTUB(3, void*,void*,void*)
OV_VSTUB(4, void*,void*,void*,void*) OV_VSTUB(5, void*,void*,void*,void*,void*)
OV_VSTUB(6, void*,void*,void*,void*,void*,void*) OV_VSTUB(7, void*,void*,void*,void*,void*,void*,void*)
OV_VSTUB(8, void*,void*,void*,void*,void*,void*,void*,void*) OV_VSTUB(9, void*,void*,void*,void*,void*,void*,void*,void*,void*)
#undef OV_VSTUB
HRESULT OV_STDCALL hstub0(void*){ return E_NOTIMPL; }
#define OV_HSTUB(N, ...) HRESULT OV_STDCALL hstub##N(void*, __VA_ARGS__){ return E_NOTIMPL; }
OV_HSTUB(1, void*) OV_HSTUB(2, void*,void*) OV_HSTUB(3, void*,void*,void*)
OV_HSTUB(4, void*,void*,void*,void*) OV_HSTUB(5, void*,void*,void*,void*,void*)
OV_HSTUB(6, void*,void*,void*,void*,void*,void*) OV_HSTUB(7, void*,void*,void*,void*,void*,void*,void*)
OV_HSTUB(8, void*,void*,void*,void*,void*,void*,void*,void*) OV_HSTUB(9, void*,void*,void*,void*,void*,void*,void*,void*,void*)
#undef OV_HSTUB
UINT OV_STDCALL ustub0(void*){ return 0; }
#define OV_USTUB(N, ...) UINT OV_STDCALL ustub##N(void*, __VA_ARGS__){ return 0; }
OV_USTUB(1, void*) OV_USTUB(2, void*,void*) OV_USTUB(3, void*,void*,void*)
OV_USTUB(4, void*,void*,void*,void*) OV_USTUB(5, void*,void*,void*,void*,void*)
OV_USTUB(6, void*,void*,void*,void*,void*,void*) OV_USTUB(7, void*,void*,void*,void*,void*,void*,void*)
OV_USTUB(8, void*,void*,void*,void*,void*,void*,void*,void*) OV_USTUB(9, void*,void*,void*,void*,void*,void*,void*,void*,void*)
#undef OV_USTUB

Fn vstubFor(int argc){
  switch(argc){
  case 0:return reinterpret_cast<Fn>(&vstub0); case 1:return reinterpret_cast<Fn>(&vstub1);
  case 2:return reinterpret_cast<Fn>(&vstub2); case 3:return reinterpret_cast<Fn>(&vstub3);
  case 4:return reinterpret_cast<Fn>(&vstub4); case 5:return reinterpret_cast<Fn>(&vstub5);
  case 6:return reinterpret_cast<Fn>(&vstub6); case 7:return reinterpret_cast<Fn>(&vstub7);
  case 8:return reinterpret_cast<Fn>(&vstub8); case 9:return reinterpret_cast<Fn>(&vstub9);
  default:return reinterpret_cast<Fn>(&vstub9);
  }
}
Fn hstubFor(int argc){
  switch(argc){
  case 0:return reinterpret_cast<Fn>(&hstub0); case 1:return reinterpret_cast<Fn>(&hstub1);
  case 2:return reinterpret_cast<Fn>(&hstub2); case 3:return reinterpret_cast<Fn>(&hstub3);
  case 4:return reinterpret_cast<Fn>(&hstub4); case 5:return reinterpret_cast<Fn>(&hstub5);
  case 6:return reinterpret_cast<Fn>(&hstub6); case 7:return reinterpret_cast<Fn>(&hstub7);
  case 8:return reinterpret_cast<Fn>(&hstub8); case 9:return reinterpret_cast<Fn>(&hstub9);
  default:return reinterpret_cast<Fn>(&hstub9);
  }
}
Fn ustubFor(int argc){
  switch(argc){
  case 0:return reinterpret_cast<Fn>(&ustub0); case 1:return reinterpret_cast<Fn>(&ustub1);
  case 2:return reinterpret_cast<Fn>(&ustub2); case 3:return reinterpret_cast<Fn>(&ustub3);
  case 4:return reinterpret_cast<Fn>(&ustub4); case 5:return reinterpret_cast<Fn>(&ustub5);
  case 6:return reinterpret_cast<Fn>(&ustub6); case 7:return reinterpret_cast<Fn>(&ustub7);
  case 8:return reinterpret_cast<Fn>(&ustub8); case 9:return reinterpret_cast<Fn>(&ustub9);
  default:return reinterpret_cast<Fn>(&ustub9);
  }
}

enum RetKind : u8 { RET_HRESULT = 0, RET_VOID = 1, RET_UINT = 2 };
struct Slot { u8 arity; u8 ret; };
void fillSlots(Vtbl &table, const Slot *slots, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (slots[i].ret == RET_VOID)
      table[i] = vstubFor(slots[i].arity);
    else if (slots[i].ret == RET_UINT)
      table[i] = ustubFor(slots[i].arity);
    else
      table[i] = hstubFor(slots[i].arity);
  }
}

const Slot deviceSlots[98] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {3, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {2, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {5, RET_VOID},
  {3, RET_VOID},
  {5, RET_VOID},
  {4, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {2, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {2, RET_VOID},
  {3, RET_VOID},
  {0, RET_VOID},
  {1, RET_VOID},
  {2, RET_VOID},
  {2, RET_VOID},
  {8, RET_VOID},
  {2, RET_VOID},
  {6, RET_VOID},
  {2, RET_VOID},
  {4, RET_VOID},
  {1, RET_VOID},
  {5, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {5, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {1, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {2, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {3, RET_VOID},
  {2, RET_VOID},
  {3, RET_VOID},
  {1, RET_VOID},
  {2, RET_VOID},
  {2, RET_VOID},
  {0, RET_HRESULT},
  {1, RET_HRESULT},
  {0, RET_UINT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {0, RET_VOID},
  {0, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {5, RET_HRESULT},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {6, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {3, RET_HRESULT},
  {1, RET_VOID},
  {9, RET_HRESULT},
  {0, RET_UINT},
  {3, RET_HRESULT},
  {2, RET_VOID},
  {2, RET_VOID},
};
const Slot swapChainSlots[18] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_HRESULT},
  {5, RET_HRESULT},
  {1, RET_HRESULT},
  {1, RET_HRESULT},
  {1, RET_HRESULT},
  {1, RET_HRESULT},
};
const Slot bufferSlots[13] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
  {0, RET_UINT},
  {3, RET_HRESULT},
  {0, RET_VOID},
  {1, RET_VOID},
};
const Slot texture2DSlots[13] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
  {0, RET_UINT},
  {4, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
};
const Slot rtvSlots[9] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
};
const Slot dsvSlots[9] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
};
const Slot srvSlots[9] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
  {1, RET_VOID},
};
const Slot blendSlots[8] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
};
const Slot depthStencilSlots[8] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
};
const Slot rasterizerSlots[8] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
};
const Slot samplerSlots[8] = {
  {2, RET_HRESULT},
  {0, RET_UINT},
  {0, RET_UINT},
  {1, RET_VOID},
  {3, RET_HRESULT},
  {3, RET_HRESULT},
  {2, RET_HRESULT},
  {1, RET_VOID},
};

Texture2DObject *createTexture2D(DeviceObject *device, const abi10::D3D10_TEXTURE2D_DESC *desc) {
  auto *tex = new Texture2DObject();
  tex->device = device;
  if (desc)
    tex->desc = *desc;
  const int w = std::max(1, static_cast<int>(tex->desc.width ? tex->desc.width : 1));
  const int h = std::max(1, static_cast<int>(tex->desc.height ? tex->desc.height : 1));
  tex->desc.width = static_cast<u32>(w);
  tex->desc.height = static_cast<u32>(h);
  if (tex->desc.mipLevels == 0)
    tex->desc.mipLevels = 1;
  if (tex->desc.arraySize == 0)
    tex->desc.arraySize = 1;
  if (tex->desc.format == 0)
    tex->desc.format = abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  if (tex->desc.sampleDesc.count == 0)
    tex->desc.sampleDesc.count = 1;
  tex->surface.create(w, h, PixelFormat::ARGB8888);
  tex->face = {&Texture2DObject::vtbl, tex};
  tex->keeper = std::shared_ptr<Texture2DObject>(tex);
  return tex;
}

BufferObject *createBuffer(DeviceObject *device, const abi10::D3D10_BUFFER_DESC *desc,
                           const abi10::D3D10_SUBRESOURCE_DATA *initialData) {
  auto *buf = new BufferObject();
  buf->device = device;
  if (desc)
    buf->desc = *desc;
  buf->bytes.resize(buf->desc.byteWidth);
  if (initialData && initialData->sysMem && !buf->bytes.empty())
    std::memcpy(buf->bytes.data(), initialData->sysMem, buf->bytes.size());
  buf->face = {&BufferObject::vtbl, buf};
  buf->keeper = std::shared_ptr<BufferObject>(buf);
  return buf;
}

ViewObject *createView(DeviceObject *device, ViewKind kind, Texture2DObject *resource) {
  auto *view = new ViewObject();
  view->device = device;
  view->kind = kind;
  if (resource) {
    view->resource = std::static_pointer_cast<Texture2DObject>(resource->keeper);
  }
  Vtbl *vt = kind == ViewKind::DSV ? &ViewObject::dsvVtbl
             : kind == ViewKind::SRV ? &ViewObject::srvVtbl
                                     : &ViewObject::rtvVtbl;
  view->face = {vt, view};
  view->keeper = std::shared_ptr<ViewObject>(view);
  return view;
}

StateObject *createState(DeviceObject *device, StateKind kind) {
  auto *state = new StateObject();
  state->device = device;
  state->kind = kind;
  Vtbl *vt = kind == StateKind::DepthStencil ? &StateObject::depthStencilVtbl
             : kind == StateKind::Rasterizer ? &StateObject::rasterizerVtbl
             : kind == StateKind::Sampler    ? &StateObject::samplerVtbl
                                             : &StateObject::blendVtbl;
  state->face = {vt, state};
  state->keeper = std::shared_ptr<StateObject>(state);
  return state;
}

void OV_STDCALL textureGetDevice(void *face, void **device) {
  if (!device)
    return;
  Texture2DObject *tex = asTexture(face);
  *device = tex->device ? &tex->device->face : nullptr;
  if (*device)
    deviceAddRef(*device);
}

void OV_STDCALL bufferGetDevice(void *face, void **device) {
  if (!device)
    return;
  BufferObject *buf = asBuffer(face);
  *device = buf->device ? &buf->device->face : nullptr;
  if (*device)
    deviceAddRef(*device);
}

void OV_STDCALL viewGetDevice(void *face, void **device) {
  if (!device)
    return;
  ViewObject *view = asView(face);
  *device = view->device ? &view->device->face : nullptr;
  if (*device)
    deviceAddRef(*device);
}

void OV_STDCALL stateGetDevice(void *face, void **device) {
  if (!device)
    return;
  StateObject *state = asState(face);
  *device = state->device ? &state->device->face : nullptr;
  if (*device)
    deviceAddRef(*device);
}

void OV_STDCALL textureGetDesc(void *face, abi10::D3D10_TEXTURE2D_DESC *desc) {
  if (!desc)
    return;
  *desc = asTexture(face)->desc;
}

HRESULT OV_STDCALL textureMap(void *face, UINT subresource, UINT mapType, UINT, void *mapped) {
  if (!mapped)
    return E_INVALIDARG;
  auto *out = static_cast<abi10::D3D10_MAPPED_TEXTURE2D *>(mapped);
  out->data = nullptr;
  out->rowPitch = 0;
  Texture2DObject *tex = asTexture(face);
  if (subresource != 0)
    return E_INVALIDARG;
  (void)mapType;
  out->rowPitch = static_cast<u32>(tex->surface.pitch());
  out->data = tex->surface.row(0);
  return S_OK;
}

void OV_STDCALL textureUnmap(void *, UINT) {}

void OV_STDCALL bufferGetDesc(void *face, abi10::D3D10_BUFFER_DESC *desc) {
  if (!desc)
    return;
  *desc = asBuffer(face)->desc;
}

HRESULT OV_STDCALL bufferMap(void *face, UINT mapType, UINT, void **data) {
  if (!data)
    return E_INVALIDARG;
  (void)mapType;
  BufferObject *buf = asBuffer(face);
  *data = buf->bytes.empty() ? nullptr : buf->bytes.data();
  return S_OK;
}

void OV_STDCALL bufferUnmap(void *) {}

void OV_STDCALL viewGetResource(void *face, void **resource) {
  if (!resource)
    return;
  ViewObject *view = asView(face);
  *resource = view->resource ? &view->resource->face : nullptr;
  if (*resource)
    textureAddRef(*resource);
}

void OV_STDCALL viewGetDesc(void *, void *) {}

void OV_STDCALL stateGetDesc(void *, void *) {}

void OV_STDCALL deviceClearRenderTargetView(void *face, void *rtvFace, const float colorRGBA[4]) {
  (void)face;
  if (!rtvFace || !colorRGBA)
    return;
  ViewObject *view = asView(rtvFace);
  if (view->kind != ViewKind::RTV || !view->resource)
    return;
  Color c;
  c.r = static_cast<u8>(std::clamp(colorRGBA[0], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.g = static_cast<u8>(std::clamp(colorRGBA[1], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.b = static_cast<u8>(std::clamp(colorRGBA[2], 0.0f, 1.0f) * 255.0f + 0.5f);
  c.a = static_cast<u8>(std::clamp(colorRGBA[3], 0.0f, 1.0f) * 255.0f + 0.5f);
  view->resource->surface.clear(c);
}

void OV_STDCALL deviceClearDepthStencilView(void *, void *, UINT, float, u8) {}

HRESULT OV_STDCALL deviceCreateBuffer(void *face, const abi10::D3D10_BUFFER_DESC *desc,
                                      const abi10::D3D10_SUBRESOURCE_DATA *initialData, void **out) {
  if (!out)
    return E_INVALIDARG;
  *out = nullptr;
  if (!desc)
    return E_INVALIDARG;
  *out = &createBuffer(asDevice(face), desc, initialData)->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateTexture2D(void *face, const abi10::D3D10_TEXTURE2D_DESC *desc,
                                         const abi10::D3D10_SUBRESOURCE_DATA *initialData, void **out) {
  if (!out)
    return E_INVALIDARG;
  *out = nullptr;
  if (!desc)
    return E_INVALIDARG;
  Texture2DObject *tex = createTexture2D(asDevice(face), desc);
  if (initialData && initialData->sysMem) {
    const u8 *src = static_cast<const u8 *>(initialData->sysMem);
    const size_t rowBytes = static_cast<size_t>(tex->surface.width()) * 4;
    const size_t srcPitch = initialData->sysMemPitch ? initialData->sysMemPitch : rowBytes;
    for (int y = 0; y < tex->surface.height(); ++y)
      std::memcpy(tex->surface.row(y), src + static_cast<size_t>(y) * srcPitch,
                  std::min(rowBytes, srcPitch));
  }
  *out = &tex->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRenderTargetView(void *face, void *resource, void *, void **out) {
  if (!out)
    return E_INVALIDARG;
  *out = nullptr;
  if (!resource)
    return E_INVALIDARG;
  *out = &createView(asDevice(face), ViewKind::RTV, asTexture(resource))->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateDepthStencilView(void *face, void *resource, void *, void **out) {
  if (!out)
    return E_INVALIDARG;
  *out = nullptr;
  if (!resource)
    return E_INVALIDARG;
  *out = &createView(asDevice(face), ViewKind::DSV, asTexture(resource))->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateShaderResourceView(void *face, void *resource, void *, void **out) {
  if (!out)
    return E_INVALIDARG;
  *out = nullptr;
  if (!resource)
    return E_INVALIDARG;
  *out = &createView(asDevice(face), ViewKind::SRV, asTexture(resource))->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateBlendState(void *face, void *, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Blend)->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateDepthStencilState(void *face, void *, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::DepthStencil)->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateRasterizerState(void *face, void *, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Rasterizer)->face;
  return S_OK;
}

HRESULT OV_STDCALL deviceCreateSamplerState(void *face, void *, void **out) {
  if (!out) return E_INVALIDARG;
  *out = &createState(asDevice(face), StateKind::Sampler)->face;
  return S_OK;
}

UINT OV_STDCALL deviceGetCreationFlags(void *) { return 0; }
HRESULT OV_STDCALL deviceGetDeviceRemovedReason(void *) { return S_OK; }

HRESULT OV_STDCALL swapChainPresent(void *face, UINT, UINT) {
  SwapChainObject *sc = asSwapChain(face);
  if (!sc->backBuffer)
    return S_OK;
  const Surface &src = sc->backBuffer->surface;
  if (!sc->front.valid() || sc->front.width() != src.width() || sc->front.height() != src.height())
    sc->front.create(src.width(), src.height(), PixelFormat::ARGB8888);
  ov::BlitFlags flags;
  sc->front.blit(src, {0, 0, src.width(), src.height()}, {0, 0, src.width(), src.height()}, flags);
  return S_OK;
}

HRESULT OV_STDCALL swapChainGetBuffer(void *face, UINT bufferIdx, const Guid &riid, void **surface) {
  if (!surface)
    return E_INVALIDARG;
  *surface = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (bufferIdx != 0 || !sc->backBuffer)
    return E_INVALIDARG;
  return textureQuery(&sc->backBuffer->face, riid, surface);
}

HRESULT OV_STDCALL swapChainGetDesc(void *face, abi10::DXGI_SWAP_CHAIN_DESC *desc) {
  if (!desc)
    return E_INVALIDARG;
  *desc = asSwapChain(face)->desc;
  return S_OK;
}

HRESULT OV_STDCALL swapChainGetDevice(void *face, const Guid &riid, void **device) {
  if (!device)
    return E_INVALIDARG;
  *device = nullptr;
  SwapChainObject *sc = asSwapChain(face);
  if (!sc->device)
    return E_NOINTERFACE;
  return deviceQuery(&sc->device->face, riid, device);
}

void initVtables() {
  static bool done = false;
  if (done)
    return;
  done = true;

  fillSlots(DeviceObject::vtbl, deviceSlots, 98);
  set<0>(DeviceObject::vtbl, deviceQuery);
  set<1>(DeviceObject::vtbl, deviceAddRef);
  set<2>(DeviceObject::vtbl, deviceRelease);
  set<35>(DeviceObject::vtbl, deviceClearRenderTargetView);
  set<36>(DeviceObject::vtbl, deviceClearDepthStencilView);
  set<63>(DeviceObject::vtbl, deviceGetDeviceRemovedReason);
  set<71>(DeviceObject::vtbl, deviceCreateBuffer);
  set<73>(DeviceObject::vtbl, deviceCreateTexture2D);
  set<75>(DeviceObject::vtbl, deviceCreateShaderResourceView);
  set<76>(DeviceObject::vtbl, deviceCreateRenderTargetView);
  set<77>(DeviceObject::vtbl, deviceCreateDepthStencilView);
  set<83>(DeviceObject::vtbl, deviceCreateBlendState);
  set<84>(DeviceObject::vtbl, deviceCreateDepthStencilState);
  set<85>(DeviceObject::vtbl, deviceCreateRasterizerState);
  set<86>(DeviceObject::vtbl, deviceCreateSamplerState);
  set<94>(DeviceObject::vtbl, deviceGetCreationFlags);

  fillSlots(SwapChainObject::vtbl, swapChainSlots, 18);
  set<0>(SwapChainObject::vtbl, swapChainQuery);
  set<1>(SwapChainObject::vtbl, swapChainAddRef);
  set<2>(SwapChainObject::vtbl, swapChainRelease);
  set<7>(SwapChainObject::vtbl, swapChainGetDevice);
  set<8>(SwapChainObject::vtbl, swapChainPresent);
  set<9>(SwapChainObject::vtbl, swapChainGetBuffer);
  set<12>(SwapChainObject::vtbl, swapChainGetDesc);

  fillSlots(Texture2DObject::vtbl, texture2DSlots, 13);
  set<0>(Texture2DObject::vtbl, textureQuery);
  set<1>(Texture2DObject::vtbl, textureAddRef);
  set<2>(Texture2DObject::vtbl, textureRelease);
  set<3>(Texture2DObject::vtbl, textureGetDevice);
  set<10>(Texture2DObject::vtbl, textureMap);
  set<11>(Texture2DObject::vtbl, textureUnmap);
  set<12>(Texture2DObject::vtbl, textureGetDesc);

  fillSlots(BufferObject::vtbl, bufferSlots, 13);
  set<0>(BufferObject::vtbl, bufferQuery);
  set<1>(BufferObject::vtbl, bufferAddRef);
  set<2>(BufferObject::vtbl, bufferRelease);
  set<3>(BufferObject::vtbl, bufferGetDevice);
  set<10>(BufferObject::vtbl, bufferMap);
  set<11>(BufferObject::vtbl, bufferUnmap);
  set<12>(BufferObject::vtbl, bufferGetDesc);

  auto setupView = [](Vtbl &vt, const Slot *slots) {
    fillSlots(vt, slots, 9);
    set<0>(vt, viewQuery);
    set<1>(vt, viewAddRef);
    set<2>(vt, viewRelease);
    set<3>(vt, viewGetDevice);
    set<7>(vt, viewGetResource);
    set<8>(vt, viewGetDesc);
  };
  setupView(ViewObject::rtvVtbl, rtvSlots);
  setupView(ViewObject::dsvVtbl, dsvSlots);
  setupView(ViewObject::srvVtbl, srvSlots);

  auto setupState = [](Vtbl &vt, const Slot *slots) {
    fillSlots(vt, slots, 8);
    set<0>(vt, stateQuery);
    set<1>(vt, stateAddRef);
    set<2>(vt, stateRelease);
    set<3>(vt, stateGetDevice);
    set<7>(vt, stateGetDesc);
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
  return device;
}

SwapChainObject *createSwapChain(DeviceObject *device, const abi10::DXGI_SWAP_CHAIN_DESC *desc) {
  initVtables();
  auto *sc = new SwapChainObject();
  sc->face = {&SwapChainObject::vtbl, sc};
  sc->device = device;
  if (device)
    deviceAddRef(&device->face);
  if (desc)
    sc->desc = *desc;
  abi10::D3D10_TEXTURE2D_DESC texDesc{};
  texDesc.width = sc->desc.bufferDesc.width ? sc->desc.bufferDesc.width : 1;
  texDesc.height = sc->desc.bufferDesc.height ? sc->desc.bufferDesc.height : 1;
  texDesc.mipLevels = 1;
  texDesc.arraySize = 1;
  texDesc.format = sc->desc.bufferDesc.format ? sc->desc.bufferDesc.format : abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  texDesc.sampleDesc.count = sc->desc.sampleDesc.count ? sc->desc.sampleDesc.count : 1;
  texDesc.usage = abi10::D3D10_USAGE_DEFAULT;
  texDesc.bindFlags = sc->desc.bufferUsage;
  Texture2DObject *bb = createTexture2D(device, &texDesc);
  sc->backBuffer = bb->keeper;
  sc->front.create(static_cast<int>(texDesc.width), static_cast<int>(texDesc.height), PixelFormat::ARGB8888);
  return sc;
}

} // namespace d3d10

using namespace d3d10;

extern "C" {

OV_EXPORT HRESULT OV_STDCALL D3D10CreateDevice(void *adapter, u32 driverType, void *swrast, u32 flags,
                                               u32 sdkVersion, void **device) {
  (void)adapter;
  (void)driverType;
  (void)swrast;
  (void)flags;
  (void)sdkVersion;
  if (!device)
    return E_INVALIDARG;
  *device = &d3d10::createDevice()->face;
  return S_OK;
}

OV_EXPORT HRESULT OV_STDCALL D3D10CreateDeviceAndSwapChain(void *adapter, u32 driverType, void *swrast,
                                                           u32 flags, u32 sdkVersion,
                                                           abi10::DXGI_SWAP_CHAIN_DESC *swapChainDesc,
                                                           void **swapChain, void **device) {
  (void)adapter;
  (void)driverType;
  (void)swrast;
  (void)flags;
  (void)sdkVersion;
  if (swapChain)
    *swapChain = nullptr;
  if (device)
    *device = nullptr;
  DeviceObject *dev = d3d10::createDevice();
  SwapChainObject *sc = nullptr;
  if (swapChainDesc) {
    sc = d3d10::createSwapChain(dev, swapChainDesc);
  }
  if (device)
    *device = &dev->face;
  else
    d3d10::deviceRelease(&dev->face);
  if (swapChain)
    *swapChain = sc ? &sc->face : nullptr;
  else if (sc)
    d3d10::swapChainRelease(&sc->face);
  return S_OK;
}

} // extern "C"

} // namespace ov
