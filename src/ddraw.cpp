#include "ov/compat/win32_abi.h"
#include "ov/compat/com_stubs.h"
#include "ov/surface.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

namespace ov {
namespace ddraw {

using Vtbl = compat::DrawVtbl;
using compat::fillStubs;
using compat::set;

struct SurfaceObject;
struct DrawObject;
struct PaletteObject;
struct ClipperObject;

struct DrawFace {
  const Vtbl *vtbl;
  DrawObject *object;
};

struct DrawObject {
  static Vtbl vtbl1;
  static Vtbl vtbl2;
  static Vtbl vtbl3;
  static Vtbl vtbl4;
  static Vtbl vtbl7;
  DrawFace face1;
  DrawFace face2;
  DrawFace face3;
  DrawFace face4;
  DrawFace face7;
  ULONG refs = 1;
  int width = 640;
  int height = 480;
  u32 bpp = 32;
  std::shared_ptr<SurfaceObject> primary;
};

struct PaletteFace {
  const Vtbl *vtbl;
  PaletteObject *object;
};

struct PaletteObject : std::enable_shared_from_this<PaletteObject> {
  static Vtbl vtbl;
  PaletteFace face;
  ULONG refs = 1;
  Palette palette;
  std::shared_ptr<PaletteObject> keeper;
};

struct ClipperFace {
  const Vtbl *vtbl;
  ClipperObject *object;
};

struct ClipperObject {
  static Vtbl vtbl;
  ClipperFace face;
  ULONG refs = 1;
  void *window = nullptr;
};

struct SurfaceFace {
  const Vtbl *vtbl;
  SurfaceObject *object;
};

struct SurfaceObject {
  static Vtbl vtbl;
  SurfaceFace face;
  ULONG refs = 1;
  Surface surface;
  abi::ColorKey sourceKey{};
  abi::ColorKey destKey{};
  bool hasSourceKey = false;
  bool hasDestKey = false;
  std::shared_ptr<PaletteObject> palette;
  std::shared_ptr<SurfaceObject> backBuffer;
  std::unordered_map<Guid, std::vector<u8>> privateData;
  u32 priority = 0;
  u32 lod = 0;
  bool primary = false;
  abi::ColorKey sourceOverlayKey{};
  abi::ColorKey destOverlayKey{};
  bool hasSourceOverlayKey = false;
  bool hasDestOverlayKey = false;
  int overlayX = 0;
  int overlayY = 0;
  bool overlayVisible = false;
  std::shared_ptr<SurfaceObject> keeper;
};

namespace {

SurfaceFace *surfaceFace(void *object) { return static_cast<SurfaceFace *>(object); }
DrawFace *drawFace(void *object) { return static_cast<DrawFace *>(object); }
PaletteFace *paletteFace(void *object) { return static_cast<PaletteFace *>(object); }
ClipperFace *clipperFace(void *object) { return static_cast<ClipperFace *>(object); }

Rect fullRect(const Surface &surface) { return {0, 0, surface.width(), surface.height()}; }

Rect clipRect(const Rect &rect, const Surface &surface) {
  const int left = std::max(0, std::min(rect.left, surface.width()));
  const int top = std::max(0, std::min(rect.top, surface.height()));
  return {left, top, std::max(left, std::min(rect.right, surface.width())),
          std::max(top, std::min(rect.bottom, surface.height()))};
}

PixelFormat pixelFormatFromDesc(const abi::SurfaceDesc2 &desc) {
  const abi::PixelFormat &format = desc.pixelFormat;
  if ((format.flags & abi::DDPF_PALETTEINDEXED8) || format.bitCount == 8)
    return PixelFormat::PAL8;
  if (format.flags & abi::DDPF_RGB) {
    if (format.bitCount == 16)
      return format.rMask == 0x7c00 ? PixelFormat::RGB555 : PixelFormat::RGB565;
    if (format.bitCount == 24)
      return PixelFormat::RGB888;
    if (format.bitCount == 32)
      return PixelFormat::ARGB8888;
  }
  return PixelFormat::ARGB8888;
}

void fillPixelFormat(abi::PixelFormat &format, PixelFormat pixelFormat) {
  std::memset(&format, 0, sizeof(format));
  format.size = sizeof(abi::PixelFormat);
  switch (pixelFormat) {
  case PixelFormat::PAL8:
    format.flags = abi::DDPF_PALETTEINDEXED8;
    format.bitCount = 8;
    break;
  case PixelFormat::RGB555:
    format.flags = abi::DDPF_RGB;
    format.bitCount = 16;
    format.rMask = 0x7c00;
    format.gMask = 0x03e0;
    format.bMask = 0x001f;
    break;
  case PixelFormat::RGB565:
    format.flags = abi::DDPF_RGB;
    format.bitCount = 16;
    format.rMask = 0xf800;
    format.gMask = 0x07e0;
    format.bMask = 0x001f;
    break;
  case PixelFormat::RGB888:
    format.flags = abi::DDPF_RGB;
    format.bitCount = 24;
    format.rMask = 0xff0000;
    format.gMask = 0x00ff00;
    format.bMask = 0x0000ff;
    break;
  case PixelFormat::ARGB8888:
    format.flags = abi::DDPF_RGB | abi::DDPF_ALPHAPIXELS;
    format.bitCount = 32;
    format.rMask = 0x00ff0000;
    format.gMask = 0x0000ff00;
    format.bMask = 0x000000ff;
    format.alphaMask = 0xff000000;
    break;
  case PixelFormat::L8:
    format.bitCount = 8;
    break;
  }
}

void fillSurfaceDesc(abi::SurfaceDesc2 &desc, const Surface &surface, u32 extraCaps = 0) {
  std::memset(&desc, 0, sizeof(desc));
  desc.size = sizeof(desc);
  desc.flags = abi::DDSD_CAPS | abi::DDSD_HEIGHT | abi::DDSD_WIDTH | abi::DDSD_PITCH |
               abi::DDSD_PIXELFORMAT;
  desc.width = static_cast<u32>(surface.width());
  desc.height = static_cast<u32>(surface.height());
  desc.pitch = static_cast<abi::LONG>(surface.pitch());
  desc.caps.caps = abi::DDSCAPS_OFFSCREENPLAIN | extraCaps;
  fillPixelFormat(desc.pixelFormat, surface.format());
}

void fillSurfaceDesc1(abi::SurfaceDesc &desc, const Surface &surface, u32 extraCaps = 0) {
  std::memset(&desc, 0, sizeof(desc));
  desc.size = sizeof(desc);
  desc.flags = abi::DDSD_CAPS | abi::DDSD_HEIGHT | abi::DDSD_WIDTH | abi::DDSD_PITCH |
               abi::DDSD_PIXELFORMAT;
  desc.width = static_cast<u32>(surface.width());
  desc.height = static_cast<u32>(surface.height());
  desc.pitch = static_cast<abi::LONG>(surface.pitch());
  desc.caps = abi::DDSCAPS_OFFSCREENPLAIN | extraCaps;
  fillPixelFormat(desc.pixelFormat, surface.format());
}

std::shared_ptr<SurfaceObject> makeSurface(int width, int height, PixelFormat format) {
  auto surface = std::make_shared<SurfaceObject>();
  surface->surface.create(width, height, format);
  surface->face = {&SurfaceObject::vtbl, surface.get()};
  return surface;
}

ULONG OV_STDCALL drawAddRef(void *object);
HRESULT OV_STDCALL surfaceFlip(void *object, void *target, u32 flags);

HRESULT OV_STDCALL drawQuery(void *object, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DrawObject *draw = drawFace(object)->object;
  if (iid == IID_IUnknown || iid == IID_IDirectDraw || iid == abi::IID_IDirectDraw1)
    *result = &draw->face1;
  else if (iid == abi::IID_IDirectDraw2)
    *result = &draw->face2;
  else if (iid == abi::IID_IDirectDraw3)
    *result = &draw->face3;
  else if (iid == abi::IID_IDirectDraw4)
    *result = &draw->face4;
  else if (iid == IID_IDirectDraw7)
    *result = &draw->face7;
  if (*result)
    drawAddRef(object);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL drawAddRef(void *object) { return ++drawFace(object)->object->refs; }

ULONG OV_STDCALL drawRelease(void *object) {
  DrawObject *draw = drawFace(object)->object;
  const ULONG refs = --draw->refs;
  if (refs == 0)
    delete draw;
  return refs;
}

HRESULT OV_STDCALL drawCreateSurface(void *object, abi::SurfaceDesc2 *desc, void **result,
                                     void *outer) {
  (void)outer;
  if (!desc || !result)
    return E_INVALIDARG;
  *result = nullptr;
  DrawObject *draw = drawFace(object)->object;
  const int width = (desc->flags & abi::DDSD_WIDTH) ? static_cast<int>(desc->width) : draw->width;
  const int height = (desc->flags & abi::DDSD_HEIGHT) ? static_cast<int>(desc->height) : draw->height;
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
    return E_INVALIDARG;
  const PixelFormat format = pixelFormatFromDesc(*desc);
  auto surface = makeSurface(width, height, format);
  const u32 backBuffers = (desc->flags & abi::DDSD_BACKBUFFERCOUNT)
                              ? std::min(desc->backBufferCount, 4u)
                              : 0;
  if (desc->caps.caps & abi::DDSCAPS_PRIMARYSURFACE) {
    if (draw->primary)
      return E_FAIL;
    draw->primary = surface;
    surface->primary = true;
    for (u32 i = 0; i < backBuffers; ++i)
      surface->backBuffer = makeSurface(width, height, format);
  }
  surface->keeper = surface;
  surface->face = {&SurfaceObject::vtbl, surface.get()};
  *result = &surface->face;
  return S_OK;
}

HRESULT OV_STDCALL drawGetDisplayMode(void *object, abi::SurfaceDesc2 *desc) {
  if (!desc)
    return E_INVALIDARG;
  DrawObject *draw = drawFace(object)->object;
  Surface dummy(draw->width, draw->height, PixelFormat::RGB888);
  fillSurfaceDesc(*desc, dummy, abi::DDSCAPS_PRIMARYSURFACE);
  return S_OK;
}

HRESULT setDisplayMode(void *object, u32 width, u32 height) {
  DrawObject *draw = drawFace(object)->object;
  if (width == 0 || height == 0)
    return E_INVALIDARG;
  draw->width = static_cast<int>(width);
  draw->height = static_cast<int>(height);
  return S_OK;
}

HRESULT OV_STDCALL drawSetDisplayMode(void *object, u32 width, u32 height, u32, u32, u32) {
  return setDisplayMode(object, width, height);
}

HRESULT OV_STDCALL drawSetDisplayMode1(void *object, u32 width, u32 height, u32 bpp) {
  if (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
    return E_INVALIDARG;
  const HRESULT result = setDisplayMode(object, width, height);
  if (result == S_OK)
    drawFace(object)->object->bpp = bpp;
  return result;
}

HRESULT OV_STDCALL drawGetCaps(void *, void *driver, void *hel) {
  constexpr u32 vidMem = 256u * 1024u * 1024u;
  constexpr u32 caps = abi::DDCAPS_3D | abi::DDCAPS_BLT | abi::DDCAPS_BLTSTRETCH |
                       abi::DDCAPS_COLORKEY | abi::DDCAPS_ALPHA | abi::DDCAPS_BLTCOLORFILL |
                       abi::DDCAPS_CANBLTSYSMEM;
  for (void *memory : {driver, hel}) {
    if (!memory)
      continue;
    auto *out = static_cast<abi::Caps *>(memory);
    const u32 size = out->size;
    std::memset(out, 0, std::min(size, static_cast<u32>(sizeof(abi::Caps))));
    out->size = size;
    if (size < sizeof(abi::Caps))
      continue;
    out->caps = caps;
    out->colorKeyCaps = abi::DDCKEYCAPS_SRCBLT | abi::DDCKEYCAPS_DESTBLT;
    out->fxCaps = abi::DDFXCAPS_BLTALPHA | abi::DDFXCAPS_BLTSTRETCHX | abi::DDFXCAPS_BLTSTRETCHY;
    out->fxAlphaCaps = abi::DDFXCAPS_BLTALPHA;
    out->palCaps = abi::DDPCAPS_8BIT | abi::DDPCAPS_4BIT | abi::DDPCAPS_1BIT |
                   abi::DDPCAPS_2BIT | abi::DDPCAPS_ALLOW256;
    out->zBufferBitDepths = abi::DDBD_16 | abi::DDBD_24 | abi::DDBD_32;
    out->vidMemTotal = vidMem;
    out->vidMemFree = vidMem;
    out->surfaceCaps.caps = abi::DDSCAPS_OFFSCREENPLAIN | abi::DDSCAPS_TEXTURE |
                            abi::DDSCAPS_3DDEVICE | abi::DDSCAPS_PRIMARYSURFACE |
                            abi::DDSCAPS_BACKBUFFER | abi::DDSCAPS_FLIP | abi::DDSCAPS_COMPLEX |
                            abi::DDSCAPS_ZBUFFER | abi::DDSCAPS_PALETTE;
    out->rops[0] = ~0u;
  }
  return S_OK;
}

u32 paletteEntryCount(u32 flags) {
  if (flags & abi::DDPCAPS_1BIT)
    return 2;
  if (flags & abi::DDPCAPS_2BIT)
    return 4;
  if (flags & abi::DDPCAPS_4BIT)
    return 16;
  return 256;
}

HRESULT OV_STDCALL drawCreatePalette(void *, u32 flags, abi::PaletteEntry *entries, void **result,
                                     void *) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto palette = std::make_shared<PaletteObject>();
  if ((flags & abi::DDPCAPS_INITIALIZE) && entries) {
    const u32 count = paletteEntryCount(flags);
    for (u32 i = 0; i < count; ++i)
      palette->palette.entries[i] = {entries[i].red, entries[i].green, entries[i].blue, 255};
  }
  palette->keeper = palette;
  palette->face = {&PaletteObject::vtbl, palette.get()};
  *result = &palette->face;
  return S_OK;
}

HRESULT OV_STDCALL drawCreateClipper(void *, u32, void **result, void *) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto clipper = std::make_unique<ClipperObject>();
  ClipperObject *raw = clipper.release();
  raw->face = {&ClipperObject::vtbl, raw};
  *result = &raw->face;
  return S_OK;
}

HRESULT OV_STDCALL drawEnumDisplayModes(void *, u32, abi::SurfaceDesc2 *, void *context,
                                        HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc2 *, void *)) {
  if (!callback)
    return S_OK;
  const int modes[][2] = {{640, 480}, {800, 600}, {1024, 768}};
  for (const auto &mode : modes) {
    Surface dummy(mode[0], mode[1], PixelFormat::RGB888);
    abi::SurfaceDesc2 desc{};
    fillSurfaceDesc(desc, dummy, abi::DDSCAPS_PRIMARYSURFACE);
    if (callback(&desc, context) != S_OK)
      break;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawGetAvailableVidMem(void *, void *, u32 *total, u32 *free) {
  if (total)
    *total = 256u * 1024u * 1024u;
  if (free)
    *free = 256u * 1024u * 1024u;
  return S_OK;
}

HRESULT OV_STDCALL drawGetSurfaceFromDC(void *, void *, void **surface) {
  if (!surface)
    return E_INVALIDARG;
  *surface = nullptr;
  return E_NOTIMPL;
}

HRESULT OV_STDCALL drawRestoreAllSurfaces(void *) { return S_OK; }

HRESULT OV_STDCALL drawGetDeviceIdentifier4(void *, abi::DeviceIdentifier *id, u32) {
  if (!id)
    return E_INVALIDARG;
  std::memset(id, 0, sizeof(*id));
  std::strncpy(id->driver, "opencode-ddraw", sizeof(id->driver) - 1);
  std::strncpy(id->description, "OpenVoodoo DirectDraw", sizeof(id->description) - 1);
  return S_OK;
}

HRESULT OV_STDCALL drawGetDeviceIdentifier7(void *, abi::DeviceIdentifier2 *id, u32) {
  if (!id)
    return E_INVALIDARG;
  std::memset(id, 0, sizeof(*id));
  std::strncpy(id->driver, "opencode-ddraw", sizeof(id->driver) - 1);
  std::strncpy(id->description, "OpenVoodoo DirectDraw", sizeof(id->description) - 1);
  return S_OK;
}

ULONG OV_STDCALL surfaceAddRef(void *object);

HRESULT OV_STDCALL surfaceQuery(void *object, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  *result = (iid == IID_IUnknown || iid == IID_IDirectDrawSurface7) ? &surface->face : nullptr;
  if (*result)
    surfaceAddRef(object);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL surfaceAddRef(void *object) { return ++surfaceFace(object)->object->refs; }

ULONG OV_STDCALL surfaceRelease(void *object) {
  SurfaceObject *surface = surfaceFace(object)->object;
  const ULONG refs = --surface->refs;
  if (refs == 0)
    surface->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL surfaceBlt(void *object, Rect *dstRect, void *srcObject, Rect *srcRect, u32 flags,
                              abi::BltFx *fx) {
  SurfaceObject *dst = surfaceFace(object)->object;
  const Rect destination = dstRect ? Rect{dstRect->left, dstRect->top, dstRect->right, dstRect->bottom}
                                   : fullRect(dst->surface);
  if (flags & abi::DDBLT_COLORFILL) {
    const u32 color = fx ? fx->value[20] : 0;
    if (dst->surface.format() == PixelFormat::PAL8) {
      const Rect area = clipRect(destination, dst->surface);
      for (int y = area.top; y < area.bottom; ++y)
        std::memset(dst->surface.row(y) + area.left, static_cast<u8>(color),
                    static_cast<size_t>(area.right - area.left));
    } else {
      dst->surface.fill(destination, makeColor(color));
    }
    return S_OK;
  }
  if (!srcObject)
    return E_INVALIDARG;
  SurfaceObject *src = surfaceFace(srcObject)->object;
  const Rect source = srcRect ? Rect{srcRect->left, srcRect->top, srcRect->right, srcRect->bottom}
                              : fullRect(src->surface);
  BlitFlags blit;
  blit.stretch = true;
  blit.sourceColorKey = (flags & abi::DDBLT_KEYSRC) != 0;
  blit.destColorKey = (flags & abi::DDBLT_KEYDEST) != 0;
  if (flags & abi::DDBLT_KEYSRCOVERRIDE) {
    blit.sourceColorKey = true;
    blit.colorKey = fx ? fx->value[23] : 0;
  } else if (dst->hasSourceKey) {
    blit.sourceColorKey = true;
    blit.colorKey = dst->sourceKey.low;
  }
  if (flags & abi::DDBLT_ALPHASRCCONSTOVERRIDE) {
    blit.alphaBlend = true;
    blit.globalAlpha = static_cast<u8>(fx ? std::min(fx->value[19], 255u) : 255);
  }
  return dst->surface.blit(src->surface, source, destination, blit) ? S_OK : E_INVALIDARG;
}

HRESULT OV_STDCALL surfaceBltFast(void *object, u32 x, u32 y, void *srcObject, Rect *srcRect,
                                  u32 flags) {
  if (!srcObject)
    return E_INVALIDARG;
  SurfaceObject *dst = surfaceFace(object)->object;
  SurfaceObject *src = surfaceFace(srcObject)->object;
  const Rect source = srcRect ? Rect{srcRect->left, srcRect->top, srcRect->right, srcRect->bottom}
                              : fullRect(src->surface);
  const int width = source.right - source.left;
  const int height = source.bottom - source.top;
  BlitFlags blit;
  blit.sourceColorKey = (flags & abi::DDBLTFAST_SRCCOLORKEY) != 0;
  blit.destColorKey = (flags & abi::DDBLTFAST_DESTCOLORKEY) != 0;
  blit.colorKey = blit.sourceColorKey && src->hasSourceKey ? src->sourceKey.low : src->destKey.low;
  const bool ok =
      dst->surface.blit(src->surface, source,
                        {static_cast<int>(x), static_cast<int>(y), static_cast<int>(x) + width,
                         static_cast<int>(y) + height},
                        blit);
  return ok ? S_OK : E_INVALIDARG;
}

HRESULT OV_STDCALL surfaceFlip(void *object, void *, u32) {
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->backBuffer)
    return E_NOTIMPL;
  std::swap(surface->surface, surface->backBuffer->surface);
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetAttached(void *object, abi::Caps2 *caps, void **result) {
  if (!caps || !result)
    return E_INVALIDARG;
  *result = nullptr;
  SurfaceObject *surface = surfaceFace(object)->object;
  if ((caps->caps & abi::DDSCAPS_BACKBUFFER) && surface->backBuffer) {
    auto &back = surface->backBuffer;
    *result = &back->face;
    surfaceAddRef(*result);
    return S_OK;
  }
  return E_NOTIMPL;
}

HRESULT OV_STDCALL surfaceGetCaps(void *object, abi::Caps2 *caps) {
  (void)object;
  if (!caps)
    return E_INVALIDARG;
  caps->caps = abi::DDSCAPS_OFFSCREENPLAIN | abi::DDSCAPS_TEXTURE;
  caps->caps2 = caps->caps3 = caps->caps4 = 0;
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetColorKey(void *object, u32 flags, abi::ColorKey *key) {
  if (!key)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (flags & abi::DDCKEY_SRCBLT) {
    *key = surface->sourceKey;
    return surface->hasSourceKey ? S_OK : E_FAIL;
  }
  if (flags & abi::DDCKEY_DESTBLT) {
    *key = surface->destKey;
    return surface->hasDestKey ? S_OK : E_FAIL;
  }
  if (flags & abi::DDCKEY_SRCOVERLAY) {
    *key = surface->sourceOverlayKey;
    return surface->hasSourceOverlayKey ? S_OK : E_FAIL;
  }
  if (flags & abi::DDCKEY_DESTOVERLAY) {
    *key = surface->destOverlayKey;
    return surface->hasDestOverlayKey ? S_OK : E_FAIL;
  }
  return E_INVALIDARG;
}

HRESULT OV_STDCALL surfaceSetColorKey(void *object, u32 flags, abi::ColorKey *key) {
  if (!key)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (flags & abi::DDCKEY_SRCBLT) {
    surface->sourceKey = *key;
    surface->hasSourceKey = true;
  }
  if (flags & abi::DDCKEY_DESTBLT) {
    surface->destKey = *key;
    surface->hasDestKey = true;
  }
  if (flags & abi::DDCKEY_SRCOVERLAY) {
    surface->sourceOverlayKey = *key;
    surface->hasSourceOverlayKey = true;
  }
  if (flags & abi::DDCKEY_DESTOVERLAY) {
    surface->destOverlayKey = *key;
    surface->hasDestOverlayKey = true;
  }
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetOverlayPosition(void *object, abi::LONG *x, abi::LONG *y) {
  if (!x || !y)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  *x = surface->overlayX;
  *y = surface->overlayY;
  return S_OK;
}

HRESULT OV_STDCALL surfaceSetOverlayPosition(void *object, abi::LONG x, abi::LONG y) {
  SurfaceObject *surface = surfaceFace(object)->object;
  surface->overlayX = x;
  surface->overlayY = y;
  return S_OK;
}

HRESULT OV_STDCALL surfaceUpdateOverlay(void *object, Rect *srcRect, void *, Rect *dstRect, u32 flags,
                                        void *) {
  SurfaceObject *surface = surfaceFace(object)->object;
  (void)srcRect;
  (void)dstRect;
  if (flags & abi::DDOVER_SHOW)
    surface->overlayVisible = true;
  if (flags & abi::DDOVER_HIDE)
    surface->overlayVisible = false;
  return S_OK;
}

HRESULT OV_STDCALL surfaceAddOverlayDirtyRect(void *, Rect *) { return S_OK; }
HRESULT OV_STDCALL surfaceUpdateOverlayDisplay(void *) { return S_OK; }
HRESULT OV_STDCALL surfaceUpdateOverlayZOrder(void *, u32, void *) { return S_OK; }

HRESULT OV_STDCALL surfaceGetPalette(void *object, void **result) {
  if (!result)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->palette)
    return E_FAIL;
  *result = &surface->palette->face;
  ++surface->palette->refs;
  return S_OK;
}

HRESULT OV_STDCALL surfaceSetPalette(void *object, void *paletteObject) {
  if (!paletteObject)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  PaletteObject *palette = paletteFace(paletteObject)->object;
  surface->palette = palette->shared_from_this();
  surface->surface.palette = std::make_shared<Palette>(palette->palette);
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetPixelFormat(void *object, abi::PixelFormat *format) {
  if (!format)
    return E_INVALIDARG;
  fillPixelFormat(*format, surfaceFace(object)->object->surface.format());
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDesc(void *object, abi::SurfaceDesc2 *desc) {
  if (!desc)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  fillSurfaceDesc(*desc, surface->surface,
                  surface->primary ? abi::DDSCAPS_PRIMARYSURFACE : 0);
  desc->surface = surface->surface.pixels();
  return S_OK;
}

HRESULT OV_STDCALL surfaceLock(void *object, Rect *rect, abi::SurfaceDesc2 *desc, u32, void *) {
  if (!desc)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  fillSurfaceDesc(*desc, surface->surface);
  Surface &target = surface->surface;
  const Rect area = rect ? clipRect(*rect, target) : fullRect(target);
  desc->surface = area.left < area.right && area.top < area.bottom
                      ? target.row(area.top) + static_cast<size_t>(area.left) * bytesPerPixel(target.format())
                      : nullptr;
  return S_OK;
}

HRESULT OV_STDCALL surfaceIsLost(void *) { return S_OK; }
HRESULT OV_STDCALL surfaceRestore(void *) { return S_OK; }

HRESULT OV_STDCALL surfaceSetPrivateData(void *object, const Guid &tag, void *data, u32 size, u32) {
  SurfaceObject *surface = surfaceFace(object)->object;
  auto &entry = surface->privateData[tag];
  if (!data || size == 0) {
    entry.clear();
  } else {
    const u8 *bytes = static_cast<const u8 *>(data);
    entry.assign(bytes, bytes + size);
  }
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetPrivateData(void *object, const Guid &tag, void *data, u32 *size) {
  if (!size)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  const auto it = surface->privateData.find(tag);
  if (it == surface->privateData.end())
    return E_FAIL;
  if (!data) {
    *size = static_cast<u32>(it->second.size());
    return S_OK;
  }
  const u32 copy = std::min(*size, static_cast<u32>(it->second.size()));
  std::memcpy(data, it->second.data(), copy);
  *size = copy;
  return S_OK;
}

HRESULT OV_STDCALL surfaceSetPriority(void *object, u32 priority) {
  surfaceFace(object)->object->priority = priority;
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetPriority(void *object, u32 *priority) {
  if (!priority)
    return E_INVALIDARG;
  *priority = surfaceFace(object)->object->priority;
  return S_OK;
}

ULONG OV_STDCALL paletteAddRef(void *object);

HRESULT OV_STDCALL paletteQuery(void *object, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  PaletteObject *palette = paletteFace(object)->object;
  *result = (iid == IID_IUnknown) ? &palette->face : nullptr;
  if (*result)
    paletteAddRef(object);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL paletteAddRef(void *object) { return ++paletteFace(object)->object->refs; }

ULONG OV_STDCALL paletteRelease(void *object) {
  PaletteObject *palette = paletteFace(object)->object;
  const ULONG refs = --palette->refs;
  if (refs == 0)
    palette->keeper.reset();
  return refs;
}

HRESULT OV_STDCALL paletteSetEntries(void *object, u32 flags, u32 first, u32 count,
                                     abi::PaletteEntry *entries) {
  PaletteObject *palette = paletteFace(object)->object;
  if (!entries || first >= 256)
    return E_INVALIDARG;
  const u32 end = first + std::min(count, 256u - first);
  for (u32 i = first; i < end; ++i)
    palette->palette.entries[i] = {entries[i - first].red, entries[i - first].green,
                                   entries[i - first].blue, 255};
  (void)flags;
  return S_OK;
}

HRESULT OV_STDCALL paletteGetEntries(void *object, u32 flags, u32 first, u32 count,
                                     abi::PaletteEntry *entries) {
  PaletteObject *palette = paletteFace(object)->object;
  if (!entries || first >= 256)
    return E_INVALIDARG;
  const u32 end = first + std::min(count, 256u - first);
  for (u32 i = first; i < end; ++i)
    entries[i - first] = {palette->palette.entries[i].r, palette->palette.entries[i].g,
                          palette->palette.entries[i].b, 0};
  (void)flags;
  return S_OK;
}

ULONG OV_STDCALL clipperAddRef(void *object);

HRESULT OV_STDCALL clipperQuery(void *object, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  ClipperObject *clipper = clipperFace(object)->object;
  *result = (iid == IID_IUnknown) ? &clipper->face : nullptr;
  if (*result)
    clipperAddRef(object);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL clipperAddRef(void *object) { return ++clipperFace(object)->object->refs; }

ULONG OV_STDCALL clipperRelease(void *object) {
  ClipperObject *clipper = clipperFace(object)->object;
  const ULONG refs = --clipper->refs;
  if (refs == 0)
    delete clipper;
  return refs;
}

HRESULT OV_STDCALL clipperSetHWnd(void *object, u32, void *window) {
  clipperFace(object)->object->window = window;
  return S_OK;
}

HRESULT OV_STDCALL clipperGetHWnd(void *object, void **window) {
  if (!window)
    return E_INVALIDARG;
  *window = clipperFace(object)->object->window;
  return S_OK;
}

HRESULT OV_STDCALL drawSetCooperativeLevel(void *, void *, u32) { return S_OK; }

HRESULT OV_STDCALL drawTestCooperativeLevel(void *) { return S_OK; }

PixelFormat displayFormat(u32 bpp) {
  switch (bpp) {
  case 8: return PixelFormat::PAL8;
  case 16: return PixelFormat::RGB565;
  case 24: return PixelFormat::RGB888;
  default: return PixelFormat::ARGB8888;
  }
}

HRESULT OV_STDCALL drawCompact1(void *) { return S_OK; }

HRESULT OV_STDCALL drawEnumDisplayModes1(void *, u32 flags, abi::SurfaceDesc *filter, void *context,
                                         HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc *, void *)) {
  if (!callback)
    return E_INVALIDARG;
  const int modes[][2] = {{640, 480}, {800, 600}, {1024, 768}};
  for (const auto &mode : modes) {
    if (filter && filter->size >= 16) {
      if ((filter->flags & abi::DDSD_WIDTH) && filter->width != static_cast<u32>(mode[0]))
        continue;
      if ((filter->flags & abi::DDSD_HEIGHT) && filter->height != static_cast<u32>(mode[1]))
        continue;
    }
    Surface dummy(mode[0], mode[1], PixelFormat::RGB888);
    abi::SurfaceDesc desc{};
    fillSurfaceDesc1(desc, dummy, abi::DDSCAPS_PRIMARYSURFACE);
    if (flags & abi::DDEDM_REFRESHRATES) {
      desc.flags |= abi::DDSD_REFRESHRATE;
      desc.refreshRate = 60;
    }
    if (callback(&desc, context) != S_OK)
      break;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawGetCaps1(void *, abi::Caps3 *driver, abi::Caps3 *hel) {
  constexpr u32 vidMem = 256u * 1024u * 1024u;
  constexpr u32 caps = abi::DDCAPS_3D | abi::DDCAPS_BLT | abi::DDCAPS_BLTSTRETCH |
                       abi::DDCAPS_COLORKEY | abi::DDCAPS_ALPHA | abi::DDCAPS_BLTCOLORFILL |
                       abi::DDCAPS_CANBLTSYSMEM | abi::DDCAPS_GDI | abi::DDCAPS_READSCANLINE;
  for (abi::Caps3 *out : {driver, hel}) {
    if (!out)
      continue;
    const u32 size = out->size;
    if (size < sizeof(abi::Caps3))
      return E_INVALIDARG;
    std::memset(out, 0, sizeof(*out));
    out->size = size;
    out->caps = caps;
    out->colorKeyCaps = abi::DDCKEYCAPS_SRCBLT | abi::DDCKEYCAPS_DESTBLT;
    out->fxCaps = abi::DDFXCAPS_BLTALPHA | abi::DDFXCAPS_BLTSTRETCHX | abi::DDFXCAPS_BLTSTRETCHY;
    out->fxAlphaCaps = abi::DDFXCAPS_BLTALPHA;
    out->palCaps = abi::DDPCAPS_8BIT | abi::DDPCAPS_4BIT | abi::DDPCAPS_1BIT |
                   abi::DDPCAPS_2BIT | abi::DDPCAPS_ALLOW256;
    out->zBufferBitDepths = abi::DDBD_16 | abi::DDBD_24 | abi::DDBD_32;
    out->vidMemTotal = vidMem;
    out->vidMemFree = vidMem;
    out->surfaceCaps = abi::DDSCAPS_OFFSCREENPLAIN | abi::DDSCAPS_TEXTURE |
                       abi::DDSCAPS_3DDEVICE | abi::DDSCAPS_PRIMARYSURFACE |
                       abi::DDSCAPS_BACKBUFFER | abi::DDSCAPS_FLIP | abi::DDSCAPS_COMPLEX |
                       abi::DDSCAPS_ZBUFFER | abi::DDSCAPS_PALETTE;
    out->rops[0] = ~0u;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawGetDisplayMode1(void *object, abi::SurfaceDesc *desc) {
  if (!desc || desc->size < sizeof(*desc))
    return E_INVALIDARG;
  DrawObject *draw = drawFace(object)->object;
  Surface dummy(draw->width, draw->height, displayFormat(draw->bpp));
  fillSurfaceDesc1(*desc, dummy, abi::DDSCAPS_PRIMARYSURFACE);
  return S_OK;
}

HRESULT OV_STDCALL drawGetFourCCCodes1(void *, u32 *count, u32 *codes) {
  (void)codes;
  if (!count)
    return E_INVALIDARG;
  *count = 0;
  return S_OK;
}

HRESULT OV_STDCALL drawGetGDISurface1(void *object, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  DrawObject *draw = drawFace(object)->object;
  if (!draw->primary)
    return E_FAIL;
  *result = &draw->primary->face;
  surfaceAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL drawGetMonitorFrequency1(void *, u32 *frequency) {
  if (!frequency)
    return E_INVALIDARG;
  *frequency = 60;
  return S_OK;
}

HRESULT OV_STDCALL drawGetScanLine1(void *, u32 *line) {
  if (!line)
    return E_INVALIDARG;
  *line = 0;
  return S_OK;
}

HRESULT OV_STDCALL drawGetVerticalBlankStatus1(void *, BOOL *status) {
  if (!status)
    return E_INVALIDARG;
  *status = 0;
  return S_OK;
}

HRESULT OV_STDCALL drawInitialize1(void *, ov::Guid *) { return abi::DDERR_ALREADYINITIALIZED; }

HRESULT OV_STDCALL drawRestoreDisplayMode1(void *object) {
  DrawObject *draw = drawFace(object)->object;
  draw->width = 640;
  draw->height = 480;
  draw->bpp = 32;
  return S_OK;
}

HRESULT OV_STDCALL drawSetCooperativeLevel1(void *, void *window, u32 flags) {
  const bool normal = (flags & abi::DDSCL_NORMAL) != 0;
  if (normal && (flags & abi::DDSCL_EXCLUSIVE))
    return E_INVALIDARG;
  if (!normal && !window)
    return E_INVALIDARG;
  return S_OK;
}

HRESULT OV_STDCALL drawWaitForVerticalBlank1(void *, u32 flags, void *event) {
  constexpr u32 supported = abi::DDWAITVB_BLOCKBEGIN | abi::DDWAITVB_BLOCKBEGINEVENT |
                            abi::DDWAITVB_BLOCKEND;
  if (!flags || (flags & ~supported))
    return E_INVALIDARG;
  if ((flags & abi::DDWAITVB_BLOCKBEGINEVENT) && !event)
    return E_INVALIDARG;
  // The software shim has no scanout; a vertical blank is always available.
  return S_OK;
}

HRESULT OV_STDCALL drawFlipToGDISurface1(void *object) {
  DrawObject *draw = drawFace(object)->object;
  if (!draw->primary)
    return E_FAIL;
  return surfaceFlip(&draw->primary->face, nullptr, 0);
}

} // namespace

void initVtables() {
  const int draw1Arity[23] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 3, 2};
  const int draw2Arity[24] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 5, 2, 3};
  const int draw3Arity[25] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 5, 2, 3, 2};
  const int draw4Arity[28] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2,
                              1, 1, 1, 1, 1, 0, 2, 5, 2, 3, 2, 0, 0, 2};
  const int draw7Arity[30] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2, 1,
                              1, 1, 1, 1, 0, 2, 5, 2, 3, 2, 0, 0, 2, 3, 2};
  fillStubs(DrawObject::vtbl1, draw1Arity, 23);
  fillStubs(DrawObject::vtbl2, draw2Arity, 24);
  fillStubs(DrawObject::vtbl3, draw3Arity, 25);
  fillStubs(DrawObject::vtbl4, draw4Arity, 28);
  fillStubs(DrawObject::vtbl7, draw7Arity, 30);
  for (Vtbl *table : {&DrawObject::vtbl1, &DrawObject::vtbl2, &DrawObject::vtbl3,
                      &DrawObject::vtbl4, &DrawObject::vtbl7}) {
    set<0>(*table, drawQuery);
    set<1>(*table, drawAddRef);
    set<2>(*table, drawRelease);
    set<4>(*table, drawCreateClipper);
    set<5>(*table, drawCreatePalette);
    set<6>(*table, drawCreateSurface);
  }
  set<3>(DrawObject::vtbl1, drawCompact1);
  set<8>(DrawObject::vtbl1, drawEnumDisplayModes1);
  set<8>(DrawObject::vtbl7, drawEnumDisplayModes);
  set<10>(DrawObject::vtbl1, drawFlipToGDISurface1);
  set<11>(DrawObject::vtbl1, drawGetCaps1);
  for (Vtbl *table : {&DrawObject::vtbl2, &DrawObject::vtbl3, &DrawObject::vtbl4,
                      &DrawObject::vtbl7})
    set<11>(*table, drawGetCaps);
  set<12>(DrawObject::vtbl1, drawGetDisplayMode1);
  set<12>(DrawObject::vtbl7, drawGetDisplayMode);
  set<13>(DrawObject::vtbl1, drawGetFourCCCodes1);
  set<14>(DrawObject::vtbl1, drawGetGDISurface1);
  set<15>(DrawObject::vtbl1, drawGetMonitorFrequency1);
  set<16>(DrawObject::vtbl1, drawGetScanLine1);
  set<17>(DrawObject::vtbl1, drawGetVerticalBlankStatus1);
  set<18>(DrawObject::vtbl1, drawInitialize1);
  set<19>(DrawObject::vtbl1, drawRestoreDisplayMode1);
  set<20>(DrawObject::vtbl1, drawSetCooperativeLevel1);
  set<20>(DrawObject::vtbl7, drawSetCooperativeLevel);
  set<21>(DrawObject::vtbl1, drawSetDisplayMode1);
  for (Vtbl *table : {&DrawObject::vtbl2, &DrawObject::vtbl3, &DrawObject::vtbl4,
                      &DrawObject::vtbl7})
    set<21>(*table, drawSetDisplayMode);
  set<22>(DrawObject::vtbl1, drawWaitForVerticalBlank1);
  for (Vtbl *table : {&DrawObject::vtbl2, &DrawObject::vtbl3, &DrawObject::vtbl4,
                      &DrawObject::vtbl7})
    set<23>(*table, drawGetAvailableVidMem);
  for (Vtbl *table : {&DrawObject::vtbl3, &DrawObject::vtbl4, &DrawObject::vtbl7})
    set<24>(*table, drawGetSurfaceFromDC);
  for (Vtbl *table : {&DrawObject::vtbl4, &DrawObject::vtbl7}) {
    set<25>(*table, drawRestoreAllSurfaces);
    set<26>(*table, drawTestCooperativeLevel);
  }
  set<27>(DrawObject::vtbl4, drawGetDeviceIdentifier4);
  set<27>(DrawObject::vtbl7, drawGetDeviceIdentifier7);

  const int surfaceArity[49] = {
      2, 0, 0, 1, 1, 5, 3, 5, 2, 2, 3, 2, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 2, 0, 4,
      1, 0, 1, 2, 2, 1, 1, 5, 1, 2, 1, 1, 1, 2, 4, 3, 1, 1, 0, 1, 1, 1, 1};
  fillStubs(SurfaceObject::vtbl, surfaceArity, 49);
  set<0>(SurfaceObject::vtbl, surfaceQuery);
  set<1>(SurfaceObject::vtbl, surfaceAddRef);
  set<2>(SurfaceObject::vtbl, surfaceRelease);
  set<4>(SurfaceObject::vtbl, surfaceAddOverlayDirtyRect);
  set<5>(SurfaceObject::vtbl, surfaceBlt);
  set<7>(SurfaceObject::vtbl, surfaceBltFast);
  set<11>(SurfaceObject::vtbl, surfaceFlip);
  set<12>(SurfaceObject::vtbl, surfaceGetAttached);
  set<14>(SurfaceObject::vtbl, surfaceGetCaps);
  set<16>(SurfaceObject::vtbl, surfaceGetColorKey);
  set<19>(SurfaceObject::vtbl, surfaceGetOverlayPosition);
  set<20>(SurfaceObject::vtbl, surfaceGetPalette);
  set<21>(SurfaceObject::vtbl, surfaceGetPixelFormat);
  set<22>(SurfaceObject::vtbl, surfaceGetDesc);
  set<24>(SurfaceObject::vtbl, surfaceIsLost);
  set<25>(SurfaceObject::vtbl, surfaceLock);
  set<27>(SurfaceObject::vtbl, surfaceRestore);
  set<29>(SurfaceObject::vtbl, surfaceSetColorKey);
  set<30>(SurfaceObject::vtbl, surfaceSetOverlayPosition);
  set<31>(SurfaceObject::vtbl, surfaceSetPalette);
  set<33>(SurfaceObject::vtbl, surfaceUpdateOverlay);
  set<34>(SurfaceObject::vtbl, surfaceUpdateOverlayDisplay);
  set<35>(SurfaceObject::vtbl, surfaceUpdateOverlayZOrder);
  set<40>(SurfaceObject::vtbl, surfaceSetPrivateData);
  set<41>(SurfaceObject::vtbl, surfaceGetPrivateData);
  set<45>(SurfaceObject::vtbl, surfaceSetPriority);
  set<46>(SurfaceObject::vtbl, surfaceGetPriority);

  const int paletteArity[7] = {2, 0, 0, 1, 4, 3, 4};
  fillStubs(PaletteObject::vtbl, paletteArity, 7);
  set<0>(PaletteObject::vtbl, paletteQuery);
  set<1>(PaletteObject::vtbl, paletteAddRef);
  set<2>(PaletteObject::vtbl, paletteRelease);
  set<4>(PaletteObject::vtbl, paletteGetEntries);
  set<6>(PaletteObject::vtbl, paletteSetEntries);

  const int clipperArity[9] = {2, 0, 0, 3, 1, 2, 1, 2, 2};
  fillStubs(ClipperObject::vtbl, clipperArity, 9);
  set<0>(ClipperObject::vtbl, clipperQuery);
  set<1>(ClipperObject::vtbl, clipperAddRef);
  set<2>(ClipperObject::vtbl, clipperRelease);
  set<4>(ClipperObject::vtbl, clipperGetHWnd);
  set<8>(ClipperObject::vtbl, clipperSetHWnd);
}

Vtbl DrawObject::vtbl1{};
Vtbl DrawObject::vtbl2{};
Vtbl DrawObject::vtbl3{};
Vtbl DrawObject::vtbl4{};
Vtbl DrawObject::vtbl7{};
Vtbl SurfaceObject::vtbl{};
Vtbl PaletteObject::vtbl{};
Vtbl ClipperObject::vtbl{};

} // namespace ddraw
} // namespace ov

namespace {

ov::ddraw::DrawObject *createDrawObject() {
  ov::ddraw::initVtables();
  auto *draw = new ov::ddraw::DrawObject();
  draw->face1 = {&ov::ddraw::DrawObject::vtbl1, draw};
  draw->face2 = {&ov::ddraw::DrawObject::vtbl2, draw};
  draw->face3 = {&ov::ddraw::DrawObject::vtbl3, draw};
  draw->face4 = {&ov::ddraw::DrawObject::vtbl4, draw};
  draw->face7 = {&ov::ddraw::DrawObject::vtbl7, draw};
  return draw;
}

} // namespace

extern "C" OV_EXPORT ov::HRESULT OV_STDCALL DirectDrawCreate(ov::Guid *guid, void **result,
                                                         void *outer) {
  (void)guid;
  (void)outer;
  if (!result)
    return ov::E_INVALIDARG;
  *result = nullptr;
  auto *draw = createDrawObject();
  *result = &draw->face1;
  return ov::S_OK;
}

extern "C" OV_EXPORT ov::HRESULT OV_STDCALL DirectDrawCreateEx(ov::Guid *guid, void **result,
                                                           const ov::Guid &iid, void *outer) {
  (void)guid;
  (void)outer;
  if (!result)
    return ov::E_INVALIDARG;
  *result = nullptr;
  auto *draw = createDrawObject();
  if (iid == ov::IID_IDirectDraw7)
    *result = &draw->face7;
  else if (iid == ov::abi::IID_IDirectDraw4)
    *result = &draw->face4;
  else if (iid == ov::abi::IID_IDirectDraw3)
    *result = &draw->face3;
  else if (iid == ov::abi::IID_IDirectDraw2)
    *result = &draw->face2;
  else if (iid == ov::abi::IID_IDirectDraw1 || iid == ov::IID_IDirectDraw)
    *result = &draw->face1;
  else {
    delete draw;
    return ov::E_NOINTERFACE;
  }
  return ov::S_OK;
}

extern "C" OV_EXPORT ov::HRESULT OV_STDCALL DirectDrawCreateClipper(ov::u32 flags, void **result,
                                                                 void *outer) {
  (void)flags;
  (void)outer;
  if (!result)
    return ov::E_INVALIDARG;
  ov::ddraw::initVtables();
  auto *clipper = new ov::ddraw::ClipperObject();
  clipper->face = {&ov::ddraw::ClipperObject::vtbl, clipper};
  *result = &clipper->face;

  return ov::S_OK;
}
