#include "ov/compat/win32_abi.h"
#include "ov/compat/com_stubs.h"
#include "ov/backend.h"
#include "ov/surface.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <string>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace ov {
namespace ddraw {

using Vtbl = compat::DrawVtbl;
using compat::fillStubs;
using compat::set;

// Tests can inject a backend before the real factories are consulted.
using InjectedBackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **);
void setInjectedBackendForTests(InjectedBackendFactory factory);

namespace {
InjectedBackendFactory injectedBackend = nullptr;
}

void setInjectedBackendForTests(InjectedBackendFactory factory) { injectedBackend = factory; }

struct SurfaceObject;
struct DrawObject;
struct PaletteObject;
struct ClipperObject;
struct DrawState;

constexpr u32 DDBLT_KEYDESTOVERRIDE = 0x00004000;
constexpr u32 DDOVER_KEYDEST = 0x00000400;
constexpr u32 DDOVER_KEYDESTOVERRIDE = 0x00000800;
constexpr u32 DDOVER_KEYSRC = 0x00001000;
constexpr u32 DDOVER_KEYSRCOVERRIDE = 0x00002000;
constexpr u32 DDENUMSURFACES_MATCH = 0x00000002;
constexpr u32 DDENUMSURFACES_NOMATCH = 0x00000004;
constexpr u32 DDENUMSURFACES_CANBECREATED = 0x00000008;
constexpr u32 DDGBS_CANBLT = 0x00000001;
constexpr u32 DDGBS_ISBLTDONE = 0x00000002;
constexpr u32 DDGFS_CANFLIP = 0x00000001;
constexpr u32 DDGFS_ISFLIPDONE = 0x00000002;
constexpr u32 DDSCAPS_OVERLAY = 0x00000080;
constexpr u32 DDSCAPS_FRONTBUFFER = 0x00000020;
constexpr HRESULT DDERR_NOTLOCKED = static_cast<HRESULT>(0x88760248u);
constexpr HRESULT DDERR_SURFACEBUSY = static_cast<HRESULT>(0x88760249u);

constexpr Guid IID_IDirectDrawSurface = {0x6c14db81, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
constexpr Guid IID_IDirectDrawSurface2 = {0x57805885, 0x6eec, 0x11cf, {0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27}};
constexpr Guid IID_IDirectDrawSurface3 = {0xda044e00, 0x69b2, 0x11d0, {0xa1, 0xd5, 0x00, 0xaa, 0x00, 0xb8, 0xdf, 0xbb}};
constexpr Guid IID_IDirectDrawSurface4 = {0x0b2b8630, 0xad35, 0x11d0, {0x8e, 0xa6, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
constexpr Guid IID_IDirectDrawPalette = {0x6c14db84, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
constexpr Guid IID_IDirectDrawClipper = {0x6c14db85, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};

struct DrawFace {
  const Vtbl *vtbl;
  DrawObject *object;
};

struct DrawState {
  std::shared_ptr<Backend> backend;
  BackendKind kind = BackendKind::Software;
  const char *reason = nullptr;
  bool backendInitialized = false;
  bool hardwareUsable = false;
  u64 quadBuffer = 0;
  int width = 640;
  int height = 480;
  u32 bpp = 32;
  u32 refreshRate = 60;
  u32 coopFlags = abi::DDSCL_NORMAL;
  void *coopWindow = nullptr;
  DrawObject *drawObject = nullptr;
  std::vector<std::weak_ptr<SurfaceObject>> surfaces;
  std::unordered_map<void *, std::weak_ptr<SurfaceObject>> dcs;

  ~DrawState() {
    if (backend && quadBuffer)
      backend->destroyResource(quadBuffer);
  }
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
  std::shared_ptr<DrawState> state;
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

struct ClipperObject : std::enable_shared_from_this<ClipperObject> {
  static Vtbl vtbl;
  ClipperFace face;
  ULONG refs = 1;
  void *window = nullptr;
  bool hasClip = false;
  Rect clip{};
  std::shared_ptr<ClipperObject> keeper;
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
  int overlayZ = 0;
  Rect overlaySrc{};
  Rect overlayDst{};
  u32 overlayFlags = 0;
  bool hasOverlaySrc = false;
  bool hasOverlayDst = false;
  std::shared_ptr<ClipperObject> clipper;
  std::weak_ptr<DrawState> state;
  std::shared_ptr<Backend> backend;
  u64 texture = 0;
  bool textureValid = false;
  bool locked = false;
  Rect lockedRect{};
  std::shared_ptr<SurfaceObject> keeper;

  ~SurfaceObject() {
    if (backend && textureValid)
      backend->destroyResource(texture);
  }
};

namespace {

struct SoftwareMode {
  u32 width;
  u32 height;
};

constexpr SoftwareMode softwareModes[] = {{640, 480}, {800, 600}, {1024, 768}};

SurfaceFace *surfaceFace(void *object) { return static_cast<SurfaceFace *>(object); }
DrawFace *drawFace(void *object) { return static_cast<DrawFace *>(object); }
PaletteFace *paletteFace(void *object) { return static_cast<PaletteFace *>(object); }
ClipperFace *clipperFace(void *object) { return static_cast<ClipperFace *>(object); }

PixelFormat displayFormat(u32 bpp);

bool modeFormatMatches(u32 bitCount, PixelFormat format) {
  return bitCount == 0 || bitCount == bytesPerPixel(format) * 8u;
}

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

void fillSurfaceDesc(abi::SurfaceDesc2 &desc, int width, int height, PixelFormat format,
                      u32 extraCaps = 0) {
  std::memset(&desc, 0, sizeof(desc));
  desc.size = sizeof(desc);
  desc.flags = abi::DDSD_CAPS | abi::DDSD_HEIGHT | abi::DDSD_WIDTH | abi::DDSD_PITCH |
               abi::DDSD_PIXELFORMAT;
  desc.width = static_cast<u32>(width);
  desc.height = static_cast<u32>(height);
  desc.pitch = static_cast<abi::LONG>(width * bytesPerPixel(format));
  desc.caps.caps = abi::DDSCAPS_OFFSCREENPLAIN | extraCaps;
  fillPixelFormat(desc.pixelFormat, format);
}

void fillSurfaceDesc(abi::SurfaceDesc2 &desc, const Surface &surface, u32 extraCaps = 0) {
  fillSurfaceDesc(desc, surface.width(), surface.height(), surface.format(), extraCaps);
}

void fillSurfaceDesc1(abi::SurfaceDesc &desc, int width, int height, PixelFormat format,
                       u32 extraCaps = 0) {
  std::memset(&desc, 0, sizeof(desc));
  desc.size = sizeof(desc);
  desc.flags = abi::DDSD_CAPS | abi::DDSD_HEIGHT | abi::DDSD_WIDTH | abi::DDSD_PITCH |
               abi::DDSD_PIXELFORMAT;
  desc.width = static_cast<u32>(width);
  desc.height = static_cast<u32>(height);
  desc.pitch = static_cast<abi::LONG>(width * bytesPerPixel(format));
  desc.caps = abi::DDSCAPS_OFFSCREENPLAIN | extraCaps;
  fillPixelFormat(desc.pixelFormat, format);
}

void fillSurfaceDesc1(abi::SurfaceDesc &desc, const Surface &surface, u32 extraCaps = 0) {
  fillSurfaceDesc1(desc, surface.width(), surface.height(), surface.format(), extraCaps);
}

u32 surfaceCaps(const SurfaceObject *surface) {
  u32 caps = abi::DDSCAPS_TEXTURE;
  if (surface->primary) {
    caps |= abi::DDSCAPS_PRIMARYSURFACE | DDSCAPS_FRONTBUFFER;
    if (surface->backBuffer)
      caps |= abi::DDSCAPS_FLIP | abi::DDSCAPS_COMPLEX;
  } else if (surface->backBuffer) {
    caps |= abi::DDSCAPS_BACKBUFFER;
  } else {
    caps |= abi::DDSCAPS_OFFSCREENPLAIN;
  }
  if (surface->overlayVisible)
    caps |= DDSCAPS_OVERLAY;
  return caps;
}

bool backendReady(const DrawState &state) {
  return state.backend && state.backendInitialized && state.backend->available();
}

bool hardwareReady(const DrawState &state) {
  return backendReady(state) && state.hardwareUsable && state.kind != BackendKind::Software;
}

u32 visibleOverlays(const std::shared_ptr<DrawState> &state) {
  if (!state)
    return 0;
  u32 count = 0;
  for (const auto &weak : state->surfaces) {
    auto surface = weak.lock();
    if (surface && surface->overlayVisible)
      ++count;
  }
  return count;
}

u32 driverCaps(const std::shared_ptr<DrawState> &state) {
  (void)state;
  // Keep the legacy advertised bit set stable; backend status is reported by
  // the device description so old callers do not see new capability bits.
  return abi::DDCAPS_3D | abi::DDCAPS_BLT | abi::DDCAPS_BLTSTRETCH | abi::DDCAPS_COLORKEY |
         abi::DDCAPS_ALPHA | abi::DDCAPS_BLTCOLORFILL | abi::DDCAPS_CANBLTSYSMEM;
}

void uploadSurface(SurfaceObject *surface) {
  if (surface && surface->textureValid && surface->backend)
    surface->backend->updateTexture(surface->texture, surface->surface.width(),
                                    surface->surface.height(), surface->surface.pixels());
}

const char *kindName(BackendKind kind) { return backendKindName(kind); }

std::array<BackendVertex, 4> fullQuad() {
  std::array<BackendVertex, 4> quad{};
  quad[0] = {{-1, -1, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, 0, 1};
  quad[1] = {{1, -1, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, 1, 1};
  quad[2] = {{-1, 1, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, 0, 0};
  quad[3] = {{1, 1, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, 1, 0};
  return quad;
}

std::array<BackendVertex, 4> quadFor(const Rect &src, const Surface &texture, const Rect &dst,
                                     int displayWidth, int displayHeight) {
  const float u0 = static_cast<float>(src.left) / static_cast<float>(texture.width());
  const float u1 = static_cast<float>(src.right) / static_cast<float>(texture.width());
  const float v0 = static_cast<float>(src.top) / static_cast<float>(texture.height());
  const float v1 = static_cast<float>(src.bottom) / static_cast<float>(texture.height());
  const float left = static_cast<float>(dst.left) * 2.0f / static_cast<float>(displayWidth) - 1.0f;
  const float right = static_cast<float>(dst.right) * 2.0f / static_cast<float>(displayWidth) - 1.0f;
  const float top = 1.0f - static_cast<float>(dst.top) * 2.0f / static_cast<float>(displayHeight);
  const float bottom = 1.0f - static_cast<float>(dst.bottom) * 2.0f / static_cast<float>(displayHeight);
  std::array<BackendVertex, 4> quad{};
  quad[0] = {{left, top, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, u0, v0};
  quad[1] = {{right, top, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, u1, v0};
  quad[2] = {{left, bottom, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, u0, v1};
  quad[3] = {{right, bottom, 0, 1}, {0, 0, 1, 0}, {255, 255, 255, 255}, u1, v1};
  return quad;
}

bool presentFromTexture(DrawState &state, SurfaceObject *surface, const Rect &src, const Rect &dst) {
  if (!backendReady(state) || !surface || !surface->textureValid)
    return false;
  Backend &backend = *state.backend;
  BackendState saved{};
  if (backend.saveState(&saved) != Status::Ok)
    return false;
  BackendState next = saved;
  next.texture = surface->texture;
  next.filter = TextureFilter::Nearest;
  next.wrap = WrapMode::Clamp;
  next.blend = BlendMode::None;
  next.depthTest = false;
  next.depthWrite = false;
  next.viewport = next.scissor = {0, 0, state.width, state.height};
  if (backend.restoreState(next) != Status::Ok) {
    backend.restoreState(saved);
    return false;
  }
  auto quad = quadFor(src, surface->surface, dst, state.width, state.height);
  const Status drawn = backend.draw(BackendPrimitive::TriangleStrip,
                                    state.quadBuffer ? nullptr : quad.data(), 4, state.quadBuffer);
  const Status shown = drawn == Status::Ok ? backend.present() : Status::RuntimeError;
  backend.restoreState(saved);
  if (shown != Status::Ok) {
    state.backendInitialized = false;
    state.hardwareUsable = false;
    state.reason = "backend draw or present failed";
  }
  return shown == Status::Ok;
}

void blitPixels(Surface &dst, const Surface &src, const Rect &srcRect, const Rect &dstRect,
                bool stretch, bool alphaBlend, u8 globalAlpha, bool useSourceKey,
                const abi::ColorKey &sourceKey, bool useDestKey, const abi::ColorKey &destKey) {
  const int dstW = dstRect.right - dstRect.left;
  const int dstH = dstRect.bottom - dstRect.top;
  const int srcW = srcRect.right - srcRect.left;
  const int srcH = srcRect.bottom - srcRect.top;
  if (dstW <= 0 || dstH <= 0 || srcW <= 0 || srcH <= 0)
    return;
  for (int y = 0; y < dstH; ++y) {
    const int sy = srcRect.top + (stretch ? y * srcH / dstH : y);
    if (sy < 0 || sy >= src.height())
      continue;
    for (int x = 0; x < dstW; ++x) {
      const int sx = srcRect.left + (stretch ? x * srcW / dstW : x);
      if (sx < 0 || sx >= src.width())
        continue;
      const u32 pixel = src.raw(sx, sy);
      if (useSourceKey && pixel >= sourceKey.low && pixel <= sourceKey.high)
        continue;
      const int dx = dstRect.left + x;
      const int dy = dstRect.top + y;
      if (dx < 0 || dx >= dst.width() || dy < 0 || dy >= dst.height())
        continue;
      if (useDestKey) {
        const u32 target = dst.raw(dx, dy);
        if (target < destKey.low || target > destKey.high)
          continue;
      }
      Color color = src.get(sx, sy);
      if (alphaBlend && globalAlpha < 255)
        color.a = static_cast<u8>(color.a * globalAlpha / 255);
      dst.set(dx, dy, color, alphaBlend);
    }
  }
}

void compositeOverlays(DrawState &state, SurfaceObject &primary);

void presentSurfaceChange(SurfaceObject *surface) {
  uploadSurface(surface);
  if (surface && surface->primary) {
    if (auto state = surface->state.lock())
      compositeOverlays(*state, *surface);
  }
}

void compositeBlit(Surface &dst, const Surface &src, const Rect &srcRect, const Rect &dstRect,
                   bool useSourceKey, const abi::ColorKey &sourceKey, bool useDestKey,
                   const abi::ColorKey &destKey) {
  blitPixels(dst, src, srcRect, dstRect, true, false, 255, useSourceKey, sourceKey, useDestKey,
             destKey);
}

void compositeOverlays(DrawState &state, SurfaceObject &primary) {
  std::vector<std::shared_ptr<SurfaceObject>> overlays;
  for (const auto &weak : state.surfaces) {
    auto overlay = weak.lock();
    if (overlay && overlay->overlayVisible && overlay.get() != &primary)
      overlays.push_back(overlay);
  }
  std::stable_sort(overlays.begin(), overlays.end(),
                   [](const auto &a, const auto &b) { return a->overlayZ < b->overlayZ; });
  for (const auto &overlay : overlays) {
    const Rect source = overlay->hasOverlaySrc ? overlay->overlaySrc : fullRect(overlay->surface);
    Rect target = overlay->hasOverlayDst ? overlay->overlayDst
                                         : Rect{overlay->overlayX, overlay->overlayY,
                                                overlay->overlayX + (source.right - source.left),
                                                overlay->overlayY + (source.bottom - source.top)};
    target = clipRect(target, primary.surface);
    compositeBlit(primary.surface, overlay->surface, source, target,
                  overlay->hasSourceOverlayKey, overlay->sourceOverlayKey,
                  overlay->hasDestOverlayKey, overlay->destOverlayKey);
  }
  uploadSurface(&primary);
  presentFromTexture(state, &primary, fullRect(primary.surface), fullRect(primary.surface));
}

std::shared_ptr<SurfaceObject> makeSurface(int width, int height, PixelFormat format,
                                           const std::shared_ptr<DrawState> &state) {
  auto surface = std::make_shared<SurfaceObject>();
  surface->surface.create(width, height, format);
  surface->face = {&SurfaceObject::vtbl, surface.get()};
  surface->state = state;
  if (state) {
    surface->backend = state->backend;
    if (backendReady(*state) && surface->backend) {
      u64 handle = 0;
      if (surface->backend->createTexture(width, height, format, surface->surface.pixels(),
                                          &handle) == Status::Ok) {
        surface->texture = handle;
        surface->textureValid = true;
      }
    }
    state->surfaces.push_back(surface);
  }
  return surface;
}

Rect applyClipper(const SurfaceObject *surface, const Rect &rect) {
  if (!surface->clipper || !surface->clipper->hasClip)
    return rect;
  return {std::max(rect.left, surface->clipper->clip.left),
          std::max(rect.top, surface->clipper->clip.top),
          std::min(rect.right, surface->clipper->clip.right),
          std::min(rect.bottom, surface->clipper->clip.bottom)};
}

HRESULT blitInto(SurfaceObject *dst, SurfaceObject *src, const Rect &source, const Rect &destination,
                 const BlitFlags &blit) {
  blitPixels(dst->surface, src->surface, source, destination, blit.stretch, blit.alphaBlend,
             blit.globalAlpha, blit.sourceColorKey, {blit.colorKey, blit.colorKey},
             blit.destColorKey, {blit.colorKey, blit.colorKey});
  presentSurfaceChange(dst);
  return S_OK;
}

ULONG OV_STDCALL drawAddRef(void *object);
ULONG OV_STDCALL surfaceAddRef(void *object);
ULONG OV_STDCALL surfaceRelease(void *object);
ULONG OV_STDCALL clipperAddRef(void *object);
ULONG OV_STDCALL clipperRelease(void *object);
HRESULT OV_STDCALL surfaceGetDesc(void *object, abi::SurfaceDesc2 *desc);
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
  if (refs == 0) {
    if (draw->state)
      draw->state->drawObject = nullptr;
    delete draw;
  }
  return refs;
}

HRESULT OV_STDCALL drawCreateSurface(void *object, abi::SurfaceDesc2 *desc, void **result,
                                     void *outer) {
  (void)outer;
  if (!desc || !result)
    return E_INVALIDARG;
  *result = nullptr;
  DrawObject *draw = drawFace(object)->object;
  if (!draw->state)
    return E_FAIL;
  const int width = (desc->flags & abi::DDSD_WIDTH) ? static_cast<int>(desc->width)
                                                    : draw->state->width;
  const int height = (desc->flags & abi::DDSD_HEIGHT) ? static_cast<int>(desc->height)
                                                      : draw->state->height;
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
    return E_INVALIDARG;
  const PixelFormat format = pixelFormatFromDesc(*desc);
  auto surface = makeSurface(width, height, format, draw->state);
  const u32 backBuffers = (desc->flags & abi::DDSD_BACKBUFFERCOUNT)
                              ? std::min(desc->backBufferCount, 4u)
                              : 0;
  if (desc->caps.caps & abi::DDSCAPS_PRIMARYSURFACE) {
    if (draw->primary)
      return E_FAIL;
    draw->primary = surface;
    surface->primary = true;
    for (u32 i = 0; i < backBuffers; ++i) {
      surface->backBuffer = makeSurface(width, height, format, draw->state);
      surface->backBuffer->keeper = surface->backBuffer;
    }
  }
  surface->keeper = surface;
  surface->face = {&SurfaceObject::vtbl, surface.get()};
  *result = &surface->face;
  return S_OK;
}

template <typename Desc, typename Callback>
HRESULT enumSurfacesImpl(DrawState &state, u32 flags, u32 requestedCaps, void *context,
                         Callback callback) {
  if (!callback)
    return E_INVALIDARG;
  if (flags & DDENUMSURFACES_CANBECREATED)
    return S_OK;
  for (const auto &weak : state.surfaces) {
    auto surface = weak.lock();
    if (!surface)
      continue;
    const u32 caps = surfaceCaps(surface.get());
    if ((flags & DDENUMSURFACES_MATCH) && (caps & requestedCaps) != requestedCaps)
      continue;
    if ((flags & DDENUMSURFACES_NOMATCH) && (caps & requestedCaps) != 0)
      continue;
    Desc desc{};
    if constexpr (std::is_same_v<Desc, abi::SurfaceDesc>)
      fillSurfaceDesc1(desc, surface->surface, surfaceCaps(surface.get()));
    else
      fillSurfaceDesc(desc, surface->surface, surfaceCaps(surface.get()));
    if (callback(&desc, context) != S_OK)
      break;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawDuplicateSurface(void *object, void *srcObject, void **result) {
  if (!srcObject || !result)
    return E_INVALIDARG;
  *result = nullptr;
  abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  const HRESULT described = surfaceGetDesc(srcObject, &desc);
  if (described != S_OK)
    return described;
  // A duplicate is an independent offscreen surface: it never inherits a
  // primary surface or a flip chain from the source.
  desc.flags &= ~(abi::DDSD_BACKBUFFERCOUNT | abi::DDSD_REFRESHRATE);
  desc.backBufferCount = 0;
  desc.caps.caps = abi::DDSCAPS_OFFSCREENPLAIN | abi::DDSCAPS_TEXTURE;
  desc.caps.caps2 = desc.caps.caps3 = desc.caps.caps4 = 0;
  desc.surface = nullptr;
  const HRESULT created = drawCreateSurface(object, &desc, result, nullptr);
  if (created != S_OK)
    return created;
  SurfaceObject *source = surfaceFace(srcObject)->object;
  SurfaceObject *duplicate = surfaceFace(*result)->object;
  BlitFlags blit;
  blit.stretch = false;
  const HRESULT copied =
      blitInto(duplicate, source, fullRect(source->surface), fullRect(duplicate->surface), blit);
  if (copied != S_OK)
    return copied;
  duplicate->palette = source->palette;
  duplicate->surface.palette = source->surface.palette;
  duplicate->sourceKey = source->sourceKey;
  duplicate->destKey = source->destKey;
  duplicate->hasSourceKey = source->hasSourceKey;
  duplicate->hasDestKey = source->hasDestKey;
  duplicate->priority = source->priority;
  duplicate->lod = source->lod;
  duplicate->privateData = source->privateData;
  return S_OK;
}

HRESULT OV_STDCALL drawEnumSurfaces1(void *object, u32 flags, abi::SurfaceDesc *filter,
                                     void *context,
                                     HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc *, void *)) {
  if (!filter)
    return E_INVALIDARG;
  return enumSurfacesImpl<abi::SurfaceDesc>(*drawFace(object)->object->state, flags, filter->caps,
                                            context, callback);
}

HRESULT OV_STDCALL drawEnumSurfaces(void *object, u32 flags, abi::SurfaceDesc2 *filter,
                                    void *context,
                                    HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc2 *, void *)) {
  if (!filter)
    return E_INVALIDARG;
  return enumSurfacesImpl<abi::SurfaceDesc2>(*drawFace(object)->object->state, flags,
                                             filter->caps.caps, context, callback);
}

HRESULT OV_STDCALL drawGetDisplayMode(void *object, abi::SurfaceDesc2 *desc) {
  if (!desc || desc->size < sizeof(*desc))
    return E_INVALIDARG;
  DrawObject *draw = drawFace(object)->object;
  fillSurfaceDesc(*desc, draw->state->width, draw->state->height,
                  displayFormat(draw->state->bpp), abi::DDSCAPS_PRIMARYSURFACE);
  desc->flags |= abi::DDSD_REFRESHRATE;
  desc->refreshRate = draw->state->refreshRate;
  return S_OK;
}

HRESULT setDisplayMode(void *object, u32 width, u32 height) {
  DrawObject *draw = drawFace(object)->object;
  if (width == 0 || height == 0)
    return E_INVALIDARG;
  draw->state->width = static_cast<int>(width);
  draw->state->height = static_cast<int>(height);
  if (draw->state->backendInitialized && draw->state->backend) {
    BackendDesc desc{draw->state->width, draw->state->height,
                     displayFormat(draw->state->bpp)};
    if (draw->state->backend->initialize(desc) != Status::Ok)
      draw->state->backendInitialized = false;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawSetDisplayMode(void *object, u32 width, u32 height, u32, u32 refreshRate,
                                      u32) {
  const HRESULT result = setDisplayMode(object, width, height);
  if (result == S_OK)
    drawFace(object)->object->state->refreshRate = refreshRate ? refreshRate : 60;
  return result;
}

HRESULT OV_STDCALL drawSetDisplayMode1(void *object, u32 width, u32 height, u32 bpp) {
  if (bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
    return E_INVALIDARG;
  const HRESULT result = setDisplayMode(object, width, height);
  if (result == S_OK)
    drawFace(object)->object->state->bpp = bpp;
  return result;
}

HRESULT OV_STDCALL drawGetCaps(void *object, void *driver, void *hel) {
  constexpr u32 vidMem = 256u * 1024u * 1024u;
  const u32 caps = driverCaps(drawFace(object)->object->state);
  const u32 overlays = visibleOverlays(drawFace(object)->object->state);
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
    out->maxVisibleOverlays = 8;
    out->currVisibleOverlays = overlays;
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
  if ((flags & abi::DDPCAPS_INITIALIZE) && !entries)
    return E_INVALIDARG;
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
  auto clipper = std::make_shared<ClipperObject>();
  clipper->keeper = clipper;
  clipper->face = {&ClipperObject::vtbl, clipper.get()};
  *result = &clipper->face;
  return S_OK;
}

HRESULT OV_STDCALL drawEnumDisplayModes(void *object, u32 flags, abi::SurfaceDesc2 *desc,
                                         void *context,
                                         HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc2 *, void *)) {
  if (!callback)
    return E_INVALIDARG;
  if (desc && desc->size < sizeof(*desc))
    return E_INVALIDARG;
  DrawObject *draw = drawFace(object)->object;
  const PixelFormat format = displayFormat(draw->state->bpp);
  for (const SoftwareMode &mode : softwareModes) {
    if (desc) {
      if ((desc->flags & abi::DDSD_WIDTH) && desc->width != mode.width)
        continue;
      if ((desc->flags & abi::DDSD_HEIGHT) && desc->height != mode.height)
        continue;
      if ((desc->flags & abi::DDSD_PIXELFORMAT) &&
          !modeFormatMatches(desc->pixelFormat.bitCount, format))
        continue;
    }
    abi::SurfaceDesc2 result{};
    fillSurfaceDesc(result, static_cast<int>(mode.width), static_cast<int>(mode.height), format,
                    abi::DDSCAPS_PRIMARYSURFACE);
    if (flags & abi::DDEDM_REFRESHRATES) {
      result.flags |= abi::DDSD_REFRESHRATE;
      result.refreshRate = draw->state->refreshRate;
    }
    if (callback(&result, context) != S_OK)
      break;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawGetAvailableVidMem(void *object, void *, u32 *total, u32 *free) {
  (void)object;
  if (total)
    *total = 256u * 1024u * 1024u;
  if (free)
    *free = 256u * 1024u * 1024u;
  return S_OK;
}

HRESULT OV_STDCALL drawGetSurfaceFromDC(void *object, void *dc, void **surface) {
  if (!surface)
    return E_INVALIDARG;
  *surface = nullptr;
  auto state = drawFace(object)->object->state;
  if (!state || !dc)
    return E_NOTIMPL;
  const auto it = state->dcs.find(dc);
  if (it == state->dcs.end())
    return E_FAIL;
  auto owner = it->second.lock();
  if (!owner) {
    state->dcs.erase(it);
    return E_FAIL;
  }
  *surface = &owner->face;
  surfaceAddRef(*surface);
  return S_OK;
}

HRESULT OV_STDCALL drawRestoreAllSurfaces(void *) { return S_OK; }

HRESULT OV_STDCALL drawGetDeviceIdentifier4(void *object, abi::DeviceIdentifier *id, u32) {
  if (!id)
    return E_INVALIDARG;
  std::memset(id, 0, sizeof(*id));
  auto state = drawFace(object)->object->state;
  std::strncpy(id->driver, "opencode-ddraw", sizeof(id->driver) - 1);
  std::string description = std::string("OpenVoodoo DirectDraw (") + kindName(state->kind) +
                            (hardwareReady(*state) ? ", accelerated" : ", software mirror") + ")";
  std::strncpy(id->description, description.c_str(), sizeof(id->description) - 1);
  return S_OK;
}

HRESULT OV_STDCALL drawGetDeviceIdentifier7(void *object, abi::DeviceIdentifier2 *id, u32) {
  if (!id)
    return E_INVALIDARG;
  std::memset(id, 0, sizeof(*id));
  auto state = drawFace(object)->object->state;
  std::strncpy(id->driver, "opencode-ddraw", sizeof(id->driver) - 1);
  std::string description = std::string("OpenVoodoo DirectDraw (") + kindName(state->kind) +
                            (hardwareReady(*state) ? ", accelerated" : ", software mirror") + ")";
  std::strncpy(id->description, description.c_str(), sizeof(id->description) - 1);
  return S_OK;
}

ULONG OV_STDCALL surfaceAddRef(void *object);

HRESULT OV_STDCALL surfaceQuery(void *object, const Guid &iid, void **result) {
  if (!result)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  *result = (iid == IID_IUnknown || iid == IID_IDirectDrawSurface ||
             iid == IID_IDirectDrawSurface2 || iid == IID_IDirectDrawSurface3 ||
             iid == IID_IDirectDrawSurface4 || iid == IID_IDirectDrawSurface7)
                ? &surface->face
                : nullptr;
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
  const Rect destination = applyClipper(dst, dstRect ? Rect{dstRect->left, dstRect->top,
                                                            dstRect->right, dstRect->bottom}
                                                     : fullRect(dst->surface));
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
    presentSurfaceChange(dst);
    return S_OK;
  }
  if (!srcObject)
    return E_INVALIDARG;
  SurfaceObject *src = surfaceFace(srcObject)->object;
  const Rect source = srcRect ? Rect{srcRect->left, srcRect->top, srcRect->right, srcRect->bottom}
                              : fullRect(src->surface);
  const bool sourceKey = (flags & (abi::DDBLT_KEYSRC | abi::DDBLT_KEYSRCOVERRIDE)) != 0;
  const bool destKey = (flags & (abi::DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE)) != 0;
  const abi::ColorKey srcKeyValue =
      (flags & abi::DDBLT_KEYSRCOVERRIDE) && fx ? abi::ColorKey{fx->value[23], fx->value[24]}
                                               : src->sourceKey;
  const abi::ColorKey dstKeyValue =
      (flags & DDBLT_KEYDESTOVERRIDE) && fx ? abi::ColorKey{fx->value[21], fx->value[22]}
                                           : dst->destKey;
  const bool alpha = (flags & abi::DDBLT_ALPHASRCCONSTOVERRIDE) != 0;
  const u8 globalAlpha =
      alpha && fx ? static_cast<u8>(std::min(fx->value[19], 255u)) : static_cast<u8>(255);
  blitPixels(dst->surface, src->surface, source, destination, true, alpha, globalAlpha, sourceKey,
             srcKeyValue, destKey, dstKeyValue);
  presentSurfaceChange(dst);
  return S_OK;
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
  const bool sourceKey = (flags & abi::DDBLTFAST_SRCCOLORKEY) != 0;
  const bool destKey = (flags & abi::DDBLTFAST_DESTCOLORKEY) != 0;
  const Rect destination = applyClipper(dst, {static_cast<int>(x), static_cast<int>(y),
                                               static_cast<int>(x) + width,
                                               static_cast<int>(y) + height});
  blitPixels(dst->surface, src->surface, source, destination, false, false, 255, sourceKey,
             src->sourceKey, destKey, dst->destKey);
  presentSurfaceChange(dst);
  return S_OK;
}

HRESULT OV_STDCALL surfaceFlip(void *object, void *, u32) {
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->backBuffer)
    return E_NOTIMPL;
  std::swap(surface->surface, surface->backBuffer->surface);
  std::swap(surface->texture, surface->backBuffer->texture);
  std::swap(surface->textureValid, surface->backBuffer->textureValid);
  uploadSurface(surface);
  uploadSurface(surface->backBuffer.get());
  if (surface->primary)
    presentSurfaceChange(surface);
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
  if ((caps->caps & DDSCAPS_FRONTBUFFER) && surface->primary) {
    *result = &surface->face;
    surfaceAddRef(*result);
    return S_OK;
  }
  return E_NOTIMPL;
}

HRESULT OV_STDCALL surfaceGetCaps(void *object, abi::Caps2 *caps) {
  if (!caps)
    return E_INVALIDARG;
  caps->caps = surfaceCaps(surfaceFace(object)->object);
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
  if (!key || key->low > key->high)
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
  if (!(flags & (abi::DDCKEY_SRCBLT | abi::DDCKEY_DESTBLT | abi::DDCKEY_SRCOVERLAY |
                 abi::DDCKEY_DESTOVERLAY)))
    return E_INVALIDARG;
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
  surface->hasOverlayDst = false;
  return S_OK;
}

HRESULT OV_STDCALL surfaceUpdateOverlay(void *object, Rect *srcRect, void *, Rect *dstRect, u32 flags,
                                        void *) {
  SurfaceObject *surface = surfaceFace(object)->object;
  if (srcRect) {
    surface->overlaySrc = *srcRect;
    surface->hasOverlaySrc = true;
  }
  if (dstRect) {
    surface->overlayDst = *dstRect;
    surface->hasOverlayDst = true;
  }
  if (flags & (DDOVER_KEYSRC | DDOVER_KEYSRCOVERRIDE))
    surface->hasSourceOverlayKey = true;
  if (flags & (DDOVER_KEYDEST | DDOVER_KEYDESTOVERRIDE))
    surface->hasDestOverlayKey = true;
  surface->overlayFlags = flags;
  if (flags & abi::DDOVER_SHOW)
    surface->overlayVisible = true;
  if (flags & abi::DDOVER_HIDE)
    surface->overlayVisible = false;
  return S_OK;
}

HRESULT OV_STDCALL surfaceAddOverlayDirtyRect(void *, Rect *rect) {
  return rect ? S_OK : E_INVALIDARG;
}

HRESULT OV_STDCALL surfaceUpdateOverlayDisplay(void *object, u32 flags) {
  (void)flags;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->primary)
    return S_OK;
  if (auto state = surface->state.lock())
    compositeOverlays(*state, *surface);
  return S_OK;
}

HRESULT OV_STDCALL surfaceUpdateOverlayZOrder(void *object, u32, void *reference) {
  SurfaceObject *surface = surfaceFace(object)->object;
  surface->overlayZ = reference ? surfaceFace(reference)->object->overlayZ + 1 : 0;
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetPalette(void *object, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->palette)
    return E_FAIL;
  *result = &surface->palette->face;
  surface->palette->refs++;
  return S_OK;
}

HRESULT OV_STDCALL surfaceSetPalette(void *object, void *paletteObject) {
  if (!paletteObject)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  PaletteObject *palette = paletteFace(paletteObject)->object;
  surface->palette = palette->shared_from_this();
  surface->surface.palette = std::make_shared<Palette>(palette->palette);
  uploadSurface(surface);
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetPixelFormat(void *object, abi::PixelFormat *format) {
  if (!format || format->size < sizeof(*format))
    return E_INVALIDARG;
  fillPixelFormat(*format, surfaceFace(object)->object->surface.format());
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDesc(void *object, abi::SurfaceDesc2 *desc) {
  if (!desc)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  const u32 descSize = desc->size ? desc->size : static_cast<u32>(sizeof(abi::SurfaceDesc2));
  if (descSize == sizeof(abi::SurfaceDesc)) {
    abi::SurfaceDesc legacy{};
    fillSurfaceDesc1(legacy, surface->surface, surfaceCaps(surface));
    legacy.surface = surface->surface.pixels();
    std::memcpy(desc, &legacy, sizeof(legacy));
    return S_OK;
  }
  if (descSize < sizeof(abi::SurfaceDesc2))
    return E_INVALIDARG;
  fillSurfaceDesc(*desc, surface->surface, surfaceCaps(surface));
  desc->surface = surface->surface.pixels();
  if (surface->backBuffer) {
    desc->flags |= abi::DDSD_BACKBUFFERCOUNT;
    desc->backBufferCount = 1;
  }
  return S_OK;
}

HRESULT OV_STDCALL surfaceLock(void *object, Rect *rect, abi::SurfaceDesc2 *desc, u32, void *) {
  if (!desc)
    return E_INVALIDARG;
  const u32 descSize = desc->size ? desc->size : static_cast<u32>(sizeof(abi::SurfaceDesc2));
  if (descSize != sizeof(abi::SurfaceDesc) && descSize < sizeof(abi::SurfaceDesc2))
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (surface->locked)
    return DDERR_SURFACEBUSY;
  Surface &target = surface->surface;
  const Rect area = rect ? clipRect(*rect, target) : fullRect(target);
  surface->locked = true;
  surface->lockedRect = area;
  if (descSize == sizeof(abi::SurfaceDesc)) {
    abi::SurfaceDesc legacy{};
    fillSurfaceDesc1(legacy, target, surfaceCaps(surface));
    legacy.surface = area.left < area.right && area.top < area.bottom
                         ? target.row(area.top) + static_cast<size_t>(area.left) *
                                                      bytesPerPixel(target.format())
                         : nullptr;
    std::memcpy(desc, &legacy, sizeof(legacy));
    return S_OK;
  }
  fillSurfaceDesc(*desc, target, surfaceCaps(surface));
  desc->surface = area.left < area.right && area.top < area.bottom
                      ? target.row(area.top) + static_cast<size_t>(area.left) *
                                                   bytesPerPixel(target.format())
                      : nullptr;
  return S_OK;
}

HRESULT OV_STDCALL surfaceUnlock(void *object, Rect *rect) {
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->locked)
    return DDERR_NOTLOCKED;
  if (rect)
    *rect = surface->lockedRect;
  surface->locked = false;
  uploadSurface(surface);
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDC(void *object, void **dc) {
  if (!dc)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  *dc = &surface->face;
  if (auto state = surface->state.lock())
    state->dcs[*dc] = surface->keeper;
  surfaceAddRef(object);
  return S_OK;
}

HRESULT OV_STDCALL surfaceReleaseDC(void *object, void *dc) {
  if (auto state = surfaceFace(object)->object->state.lock()) {
    const auto it = state->dcs.find(dc);
    if (it != state->dcs.end())
      state->dcs.erase(it);
  }
  return surfaceRelease(object);
}

HRESULT OV_STDCALL surfaceGetClipper(void *object, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!surface->clipper)
    return E_FAIL;
  *result = &surface->clipper->face;
  clipperAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL surfaceSetClipper(void *object, void *clipperObject) {
  SurfaceObject *surface = surfaceFace(object)->object;
  if (!clipperObject) {
    if (surface->clipper) {
      auto previous = surface->clipper;
      surface->clipper.reset();
      clipperRelease(&previous->face);
    }
    return S_OK;
  }
  auto clipper = clipperFace(clipperObject)->object->shared_from_this();
  if (surface->clipper)
    clipperRelease(&surface->clipper->face);
  surface->clipper = clipper;
  clipperAddRef(clipperObject);
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetBltStatus(void *, u32 flags) {
  if (!flags || (flags & ~(DDGBS_CANBLT | DDGBS_ISBLTDONE)))
    return E_INVALIDARG;
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetFlipStatus(void *, u32 flags) {
  if (!flags || (flags & ~(DDGFS_CANFLIP | DDGFS_ISFLIPDONE)))
    return E_INVALIDARG;
  return S_OK;
}

HRESULT OV_STDCALL surfaceGetDDInterface(void *object, void **result) {
  if (!result)
    return E_INVALIDARG;
  *result = nullptr;
  auto state = surfaceFace(object)->object->state.lock();
  if (!state || !state->drawObject)
    return E_FAIL;
  *result = &state->drawObject->face1;
  drawAddRef(*result);
  return S_OK;
}

HRESULT OV_STDCALL surfacePageLock(void *, u32) { return S_OK; }
HRESULT OV_STDCALL surfacePageUnlock(void *, u32) { return S_OK; }

HRESULT OV_STDCALL surfaceAddAttached(void *object, void *attachment) {
  if (!attachment)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  SurfaceObject *other = surfaceFace(attachment)->object;
  if (surface->backBuffer || other->primary)
    return E_FAIL;
  surface->backBuffer = other->keeper;
  return S_OK;
}

HRESULT OV_STDCALL surfaceDeleteAttached(void *object, u32, void *attachment) {
  if (!attachment)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (surface->backBuffer && surfaceFace(attachment)->object == surface->backBuffer.get()) {
    surface->backBuffer.reset();
    return S_OK;
  }
  return E_FAIL;
}

HRESULT OV_STDCALL surfaceEnumAttached(void *object, void *context,
                                       HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc2 *, void *)) {
  if (!callback)
    return E_INVALIDARG;
  SurfaceObject *surface = surfaceFace(object)->object;
  if (surface->backBuffer) {
    abi::SurfaceDesc2 desc{};
    fillSurfaceDesc(desc, surface->backBuffer->surface, abi::DDSCAPS_BACKBUFFER);
    if (callback(&desc, context) != S_OK)
      return S_OK;
  }
  return S_OK;
}

HRESULT OV_STDCALL surfaceEnumOverlayZOrders(void *object, u32, void *context,
                                             HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc2 *,
                                                                           void *)) {
  if (!callback)
    return E_INVALIDARG;
  auto state = surfaceFace(object)->object->state.lock();
  if (!state)
    return S_OK;
  for (const auto &weak : state->surfaces) {
    auto surface = weak.lock();
    if (!surface || !surface->overlayVisible)
      continue;
    abi::SurfaceDesc2 desc{};
    fillSurfaceDesc(desc, surface->surface, DDSCAPS_OVERLAY);
    if (callback(&desc, context) != S_OK)
      break;
  }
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
  *result = (iid == IID_IUnknown || iid == IID_IDirectDrawPalette) ? &palette->face : nullptr;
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
  *result = (iid == IID_IUnknown || iid == IID_IDirectDrawClipper) ? &clipper->face : nullptr;
  if (*result)
    clipperAddRef(object);
  return *result ? S_OK : E_NOINTERFACE;
}

ULONG OV_STDCALL clipperAddRef(void *object) { return ++clipperFace(object)->object->refs; }

ULONG OV_STDCALL clipperRelease(void *object) {
  ClipperObject *clipper = clipperFace(object)->object;
  const ULONG refs = --clipper->refs;
  if (refs == 0)
    clipper->keeper.reset();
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

HRESULT setCooperativeLevel(void *object, void *window, u32 flags) {
  DrawObject *draw = drawFace(object)->object;
  if (!draw->state)
    return E_FAIL;
  const bool normal = (flags & abi::DDSCL_NORMAL) != 0;
  const bool exclusive = (flags & abi::DDSCL_EXCLUSIVE) != 0;
  if (normal && exclusive)
    return E_INVALIDARG;
  if ((exclusive || (flags & abi::DDSCL_FULLSCREEN)) && !window)
    return E_INVALIDARG;
  draw->state->coopFlags = flags;
  draw->state->coopWindow = window;
  return S_OK;
}

HRESULT OV_STDCALL drawSetCooperativeLevel(void *object, void *window, u32 flags) {
  return setCooperativeLevel(object, window, flags);
}

HRESULT OV_STDCALL drawTestCooperativeLevel(void *) { return S_OK; }

PixelFormat displayFormat(u32 bpp) {
  switch (bpp) {
  case 8: return PixelFormat::PAL8;
  case 16: return PixelFormat::RGB565;
  case 24: return PixelFormat::RGB888;
  default: return PixelFormat::ARGB8888;
  }
}

HRESULT OV_STDCALL drawCompact1(void *object) {
  auto state = drawFace(object)->object->state;
  if (!state)
    return E_FAIL;
  state->surfaces.erase(
      std::remove_if(state->surfaces.begin(), state->surfaces.end(),
                     [](const std::weak_ptr<SurfaceObject> &surface) { return surface.expired(); }),
      state->surfaces.end());
  for (auto it = state->dcs.begin(); it != state->dcs.end();) {
    if (it->second.expired())
      it = state->dcs.erase(it);
    else
      ++it;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawEnumDisplayModes1(void *object, u32 flags, abi::SurfaceDesc *filter,
                                         void *context,
                                         HRESULT(OV_STDCALL *callback)(abi::SurfaceDesc *, void *)) {
  if (!callback)
    return E_INVALIDARG;
  if (filter && filter->size < 16)
    return E_INVALIDARG;
  DrawObject *draw = drawFace(object)->object;
  const PixelFormat format = displayFormat(draw->state->bpp);
  for (const SoftwareMode &mode : softwareModes) {
    if (filter) {
      if ((filter->flags & abi::DDSD_WIDTH) && filter->width != mode.width)
        continue;
      if ((filter->flags & abi::DDSD_HEIGHT) && filter->height != mode.height)
        continue;
      if (filter->size >= sizeof(*filter) && (filter->flags & abi::DDSD_PIXELFORMAT) &&
          !modeFormatMatches(filter->pixelFormat.bitCount, format))
        continue;
    }
    abi::SurfaceDesc desc{};
    fillSurfaceDesc1(desc, static_cast<int>(mode.width), static_cast<int>(mode.height), format,
                     abi::DDSCAPS_PRIMARYSURFACE);
    if (flags & abi::DDEDM_REFRESHRATES) {
      desc.flags |= abi::DDSD_REFRESHRATE;
      desc.refreshRate = draw->state->refreshRate;
    }
    if (callback(&desc, context) != S_OK)
      break;
  }
  return S_OK;
}

HRESULT OV_STDCALL drawGetCaps1(void *object, abi::Caps3 *driver, abi::Caps3 *hel) {
  constexpr u32 vidMem = 256u * 1024u * 1024u;
  const u32 caps = driverCaps(drawFace(object)->object->state) | abi::DDCAPS_GDI |
                   abi::DDCAPS_READSCANLINE;
  const u32 overlays = visibleOverlays(drawFace(object)->object->state);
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
    out->maxVisibleOverlays = 8;
    out->currVisibleOverlays = overlays;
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
  const u32 size = desc->size;
  DrawObject *draw = drawFace(object)->object;
  fillSurfaceDesc1(*desc, draw->state->width, draw->state->height,
                   displayFormat(draw->state->bpp), abi::DDSCAPS_PRIMARYSURFACE);
  desc->size = size;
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

HRESULT OV_STDCALL drawGetMonitorFrequency1(void *object, u32 *frequency) {
  if (!frequency)
    return E_INVALIDARG;
  *frequency = drawFace(object)->object->state->refreshRate;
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
  draw->state->bpp = 32;
  draw->state->refreshRate = 60;
  return setDisplayMode(object, 640, 480);
}

HRESULT OV_STDCALL drawSetCooperativeLevel1(void *object, void *window, u32 flags) {
  // DirectDraw 1 rejects a missing HWND unless DDSCL_NORMAL was requested.
  if (!(flags & abi::DDSCL_NORMAL) && !window)
    return E_INVALIDARG;
  return setCooperativeLevel(object, window, flags);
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
    set<3>(*table, drawCompact1);
    set<4>(*table, drawCreateClipper);
    set<5>(*table, drawCreatePalette);
    set<6>(*table, drawCreateSurface);
    set<7>(*table, drawDuplicateSurface);
    set<10>(*table, drawFlipToGDISurface1);
    set<13>(*table, drawGetFourCCCodes1);
    set<14>(*table, drawGetGDISurface1);
    set<15>(*table, drawGetMonitorFrequency1);
    set<16>(*table, drawGetScanLine1);
    set<17>(*table, drawGetVerticalBlankStatus1);
    set<18>(*table, drawInitialize1);
    set<19>(*table, drawRestoreDisplayMode1);
    set<22>(*table, drawWaitForVerticalBlank1);
  }
  for (Vtbl *table : {&DrawObject::vtbl1, &DrawObject::vtbl2, &DrawObject::vtbl3})
    set<8>(*table, drawEnumDisplayModes1);
  for (Vtbl *table : {&DrawObject::vtbl4, &DrawObject::vtbl7})
    set<8>(*table, drawEnumDisplayModes);
  for (Vtbl *table : {&DrawObject::vtbl1, &DrawObject::vtbl2, &DrawObject::vtbl3})
    set<9>(*table, drawEnumSurfaces1);
  for (Vtbl *table : {&DrawObject::vtbl4, &DrawObject::vtbl7})
    set<9>(*table, drawEnumSurfaces);
  set<10>(DrawObject::vtbl1, drawFlipToGDISurface1);
  set<11>(DrawObject::vtbl1, drawGetCaps1);
  for (Vtbl *table : {&DrawObject::vtbl2, &DrawObject::vtbl3, &DrawObject::vtbl4,
                      &DrawObject::vtbl7})
    set<11>(*table, drawGetCaps);
  for (Vtbl *table : {&DrawObject::vtbl1, &DrawObject::vtbl2, &DrawObject::vtbl3})
    set<12>(*table, drawGetDisplayMode1);
  for (Vtbl *table : {&DrawObject::vtbl4, &DrawObject::vtbl7})
    set<12>(*table, drawGetDisplayMode);
  for (Vtbl *table : {&DrawObject::vtbl1, &DrawObject::vtbl2, &DrawObject::vtbl3})
    set<20>(*table, drawSetCooperativeLevel1);
  for (Vtbl *table : {&DrawObject::vtbl4, &DrawObject::vtbl7})
    set<20>(*table, drawSetCooperativeLevel);
  set<21>(DrawObject::vtbl1, drawSetDisplayMode1);
  for (Vtbl *table : {&DrawObject::vtbl2, &DrawObject::vtbl3, &DrawObject::vtbl4,
                      &DrawObject::vtbl7})
    set<21>(*table, drawSetDisplayMode);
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
  set<3>(SurfaceObject::vtbl, surfaceAddAttached);
  set<4>(SurfaceObject::vtbl, surfaceAddOverlayDirtyRect);
  set<5>(SurfaceObject::vtbl, surfaceBlt);
  set<7>(SurfaceObject::vtbl, surfaceBltFast);
  set<8>(SurfaceObject::vtbl, surfaceDeleteAttached);
  set<9>(SurfaceObject::vtbl, surfaceEnumAttached);
  set<10>(SurfaceObject::vtbl, surfaceEnumOverlayZOrders);
  set<11>(SurfaceObject::vtbl, surfaceFlip);
  set<12>(SurfaceObject::vtbl, surfaceGetAttached);
  set<13>(SurfaceObject::vtbl, surfaceGetBltStatus);
  set<14>(SurfaceObject::vtbl, surfaceGetCaps);
  set<15>(SurfaceObject::vtbl, surfaceGetClipper);
  set<16>(SurfaceObject::vtbl, surfaceGetColorKey);
  set<17>(SurfaceObject::vtbl, surfaceGetDC);
  set<18>(SurfaceObject::vtbl, surfaceGetFlipStatus);
  set<19>(SurfaceObject::vtbl, surfaceGetOverlayPosition);
  set<20>(SurfaceObject::vtbl, surfaceGetPalette);
  set<21>(SurfaceObject::vtbl, surfaceGetPixelFormat);
  set<22>(SurfaceObject::vtbl, surfaceGetDesc);
  set<24>(SurfaceObject::vtbl, surfaceIsLost);
  set<25>(SurfaceObject::vtbl, surfaceLock);
  set<26>(SurfaceObject::vtbl, surfaceReleaseDC);
  set<27>(SurfaceObject::vtbl, surfaceRestore);
  set<28>(SurfaceObject::vtbl, surfaceSetClipper);
  set<29>(SurfaceObject::vtbl, surfaceSetColorKey);
  set<30>(SurfaceObject::vtbl, surfaceSetOverlayPosition);
  set<31>(SurfaceObject::vtbl, surfaceSetPalette);
  set<32>(SurfaceObject::vtbl, surfaceUnlock);
  set<33>(SurfaceObject::vtbl, surfaceUpdateOverlay);
  set<34>(SurfaceObject::vtbl, surfaceUpdateOverlayDisplay);
  set<35>(SurfaceObject::vtbl, surfaceUpdateOverlayZOrder);
  set<36>(SurfaceObject::vtbl, surfaceGetDDInterface);
  set<37>(SurfaceObject::vtbl, surfacePageLock);
  set<38>(SurfaceObject::vtbl, surfacePageUnlock);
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
  auto state = std::make_shared<ov::ddraw::DrawState>();
  const ov::BackendDesc desc{state->width, state->height, ov::PixelFormat::ARGB8888};
  auto tryBackend = [&](std::unique_ptr<ov::Backend> candidate, ov::BackendKind candidateKind,
                        const char *candidateReason) {
    if (!candidate)
      return false;
    if (candidate->initialize(desc) != ov::Status::Ok || !candidate->available()) {
      const char *failure = candidate->unavailableReason();
      state->reason = failure ? failure : candidateReason;
      return false;
    }
    state->backend = std::move(candidate);
    state->kind = candidateKind;
    state->backendInitialized = true;
    state->hardwareUsable = candidateKind != ov::BackendKind::Software;
    if (!state->hardwareUsable)
      state->reason = candidateReason;
    return true;
  };
  const char *reason = nullptr;
  if (ov::ddraw::injectedBackend) {
    ov::BackendKind injectedKind = ov::BackendKind::Software;
    const char *injectedReason = nullptr;
    auto injected = ov::ddraw::injectedBackend(&injectedKind, &injectedReason);
    tryBackend(std::move(injected), injectedKind, injectedReason);
  }
  if (!state->backendInitialized) {
    ov::BackendKind selected = ov::BackendKind::Software;
    reason = nullptr;
    auto preferred = ov::createBestBackend(&selected, &reason);
    tryBackend(std::move(preferred), selected, reason);
  }
  if (!state->backendInitialized) {
    auto fallback = ov::createBackend(ov::BackendKind::Software);
    tryBackend(std::move(fallback), ov::BackendKind::Software, reason ? reason : "software fallback");
  }
  if (state->backendInitialized && state->backend) {
    auto quad = ov::ddraw::fullQuad();
    ov::u64 buffer = 0;
    if (state->backend->createBuffer(quad.data(), quad.size() * sizeof(ov::BackendVertex),
                                     &buffer) == ov::Status::Ok)
      state->quadBuffer = buffer;
  }
  state->drawObject = draw;
  draw->state = state;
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
  auto clipper = std::make_shared<ov::ddraw::ClipperObject>();
  clipper->keeper = clipper;
  clipper->face = {&ov::ddraw::ClipperObject::vtbl, clipper.get()};
  *result = &clipper->face;

  return ov::S_OK;
}
