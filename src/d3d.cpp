#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/rasterizer.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <unordered_map>

namespace ov {
namespace d3d {

using Vtbl = compat::Vtbl<128>;
using compat::fillStubs;
using compat::set;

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
  std::shared_ptr<BufferObject> keeper;
};

struct SavedState {
  DWORD states[512];
  DWORD stageStates[16][33];
  DWORD fvf;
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

HRESULT OV_STDCALL deviceSetLight(void *face, DWORD index, const abi::D3DLight7 *light) {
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
  return drawVertices(device, data, 0, primitiveType, count, fvf, available)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawPrimitiveVB(void *face, DWORD primitiveType, void *vbFace,
                                         DWORD startVertex, DWORD count, DWORD) {
  if (!vbFace || !count)
    return abi::D3DERR_INVALIDCALL;
  BufferObject *buffer = asBuffer(vbFace);
  const size_t stride = fvfStride(buffer->fvf);
  if (stride == 0 || startVertex > buffer->bytes.size() / stride)
    return abi::D3DERR_INVALIDCALL;
  const size_t offset = static_cast<size_t>(startVertex) * stride;
  return drawVertices(asDevice(face), buffer->bytes.data() + offset, stride, primitiveType, count,
                      buffer->fvf, buffer->bytes.size() - offset)
             ? S_OK
             : abi::D3DERR_INVALIDCALL;
}

HRESULT OV_STDCALL deviceDrawIndexedPrimitiveVB(void *face, DWORD primitiveType, void *vbFace,
                                                DWORD startVertex, DWORD count, u16 *indices,
                                                DWORD indexCount, DWORD) {
  if (!vbFace || !indices || !indexCount)
    return abi::D3DERR_INVALIDCALL;
  BufferObject *buffer = asBuffer(vbFace);
  const size_t stride = fvfStride(buffer->fvf);
  if (stride == 0)
    return abi::D3DERR_INVALIDCALL;
  const size_t total = buffer->bytes.size() / stride;
  if (startVertex > total || count > total - startVertex)
    return abi::D3DERR_INVALIDCALL;
  const u8 *base = buffer->bytes.data() + static_cast<size_t>(startVertex) * stride;
  std::vector<Vertex> vertices;
  vertices.reserve(indexCount);
  for (DWORD i = 0; i < indexCount; ++i) {
    if (indices[i] >= count)
      return abi::D3DERR_INVALIDCALL;
    vertices.push_back(decodeFvfVertex(base + static_cast<size_t>(indices[i]) * stride, buffer->fvf));
  }
  DeviceObject *device = asDevice(face);
  if (primitiveType == abi::D3DPT_POINTLIST || primitiveType == abi::D3DPT_LINELIST ||
      primitiveType == abi::D3DPT_LINESTRIP)
    device->raster.drawLines(vertices.data(), vertices.size());
  else
    device->raster.drawTriangles(vertices.data(), vertices.size());
  return S_OK;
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
  if (vertices.empty())
    return;
  if (primitiveType == abi::D3DPT_POINTLIST || primitiveType == abi::D3DPT_LINELIST ||
      primitiveType == abi::D3DPT_LINESTRIP)
    device->raster.drawLines(vertices.data(), vertices.size());
  else
    device->raster.drawTriangles(vertices.data(), vertices.size());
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

const int d3d7Arity[8] = {
    2, 0, 0, 2, 3, 3, 3, 0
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
  set<4>(D3DObject::vtbl7, d3dCreateDevice7);
  set<5>(D3DObject::vtbl7, d3dCreateVertexBuffer7);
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

  fillStubs(DeviceObject::vtbl7, dev7Arity, 49);
  fillStubs(DeviceObject::vtbl8, dev8Arity, 97);
  fillStubs(DeviceObject::vtbl9, dev9Arity, 119);
  for (Vtbl *table : {&DeviceObject::vtbl7, &DeviceObject::vtbl8, &DeviceObject::vtbl9}) {
    set<0>(*table, deviceQuery);
    set<1>(*table, deviceAddRef);
    set<2>(*table, deviceRelease);
  }
  set<3>(DeviceObject::vtbl7, deviceGetCaps);
  set<5>(DeviceObject::vtbl7, deviceBegin);
  set<6>(DeviceObject::vtbl7, deviceEnd);
  set<7>(DeviceObject::vtbl7, deviceGetD3D);
  set<10>(DeviceObject::vtbl7, deviceClear);
  set<11>(DeviceObject::vtbl7, deviceSetTransform);
  set<12>(DeviceObject::vtbl7, deviceGetTransform);
  set<13>(DeviceObject::vtbl7, deviceSetViewport);
  set<14>(DeviceObject::vtbl7, deviceMultiplyTransform);
  set<15>(DeviceObject::vtbl7, deviceGetViewport);
  set<16>(DeviceObject::vtbl7, deviceSetMaterial);
  set<17>(DeviceObject::vtbl7, deviceGetMaterial);
  set<18>(DeviceObject::vtbl7, deviceSetLight);
  set<19>(DeviceObject::vtbl7, deviceGetLight);
  set<20>(DeviceObject::vtbl7, deviceSetRenderState);
  set<21>(DeviceObject::vtbl7, deviceGetRenderState);
  set<22>(DeviceObject::vtbl7, deviceBeginStateBlock);
  set<23>(DeviceObject::vtbl7, deviceEndStateBlock);
  set<25>(DeviceObject::vtbl7, deviceDrawPrimitive7);
  set<27>(DeviceObject::vtbl7, deviceSetClipStatus);
  set<28>(DeviceObject::vtbl7, deviceGetClipStatus);
  set<29>(DeviceObject::vtbl7, deviceDrawPrimitiveStrided);
  set<30>(DeviceObject::vtbl7, deviceDrawIndexedPrimitiveStrided);
  set<31>(DeviceObject::vtbl7, deviceDrawPrimitiveVB);
  set<32>(DeviceObject::vtbl7, deviceDrawIndexedPrimitiveVB);
  set<34>(DeviceObject::vtbl7, deviceGetTexture);
  set<35>(DeviceObject::vtbl7, deviceSetTexture);
  set<39>(DeviceObject::vtbl7, deviceApplyStateBlock);
  set<40>(DeviceObject::vtbl7, deviceCaptureStateBlock);
  set<41>(DeviceObject::vtbl7, deviceDeleteStateBlock);
  set<42>(DeviceObject::vtbl7, deviceCreateStateBlock);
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
