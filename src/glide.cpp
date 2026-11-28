#include "ov/compat/glide_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <mutex>

namespace {

struct GlideState {
  ov::Surface target{640, 480, ov::PixelFormat::ARGB8888};
  std::unique_ptr<ov::Rasterizer> raster;
  bool initialized = false;

  GlideState() : raster(new ov::Rasterizer(target)) {}
};

GlideState &state() {
  static GlideState instance;
  return instance;
}

std::mutex &stateMutex() {
  static std::mutex mutex;
  return mutex;
}

struct Size {
  int width;
  int height;
};

Size resolutionSize(FxU32 res) {
  switch (res) {
  case 0x0:
    return {320, 200};
  case 0x7:
    return {640, 480};
  case 0x8:
    return {800, 600};
  case 0xC:
    return {1024, 768};
  default:
    // shortcut: packed (width<<16|height) values work up to 8192 per axis; add other Glide enums if needed
    {
      const int width = static_cast<int>(res >> 16);
      const int height = static_cast<int>(res & 0xffffu);
      if (width > 0 && height > 0 && width <= 8192 && height <= 8192)
        return {width, height};
      return {640, 480};
    }
  }
}

ov::u8 toByte(float value) {
  if (!std::isfinite(value))
    return 0;
  return static_cast<ov::u8>(std::min(255.0f, std::max(0.0f, value)));
}

ov::Vertex toVertex(const GrVertex *v, const ov::Surface &target) {
  ov::Vertex out;
  const float width = static_cast<float>(target.width());
  const float height = static_cast<float>(target.height());
  out.position = {v->x / width * 2.0f - 1.0f, 1.0f - v->y / height * 2.0f, v->z, 1.0f};
  out.diffuse = {toByte(v->r), toByte(v->g), toByte(v->b), toByte(v->a)};
  out.u = v->tmuvtx[0].sow;
  out.v = v->tmuvtx[0].tow;
  return out;
}

void drawTriangleImpl(const void *a, const void *b, const void *c) {
  GlideState &s = state();
  if (!s.initialized || !a || !b || !c)
    return;
  const ov::Vertex va = toVertex(static_cast<const GrVertex *>(a), s.target);
  const ov::Vertex vb = toVertex(static_cast<const GrVertex *>(b), s.target);
  const ov::Vertex vc = toVertex(static_cast<const GrVertex *>(c), s.target);
  s.raster->drawTriangle(va, vb, vc);
}

} // namespace

extern "C" {

FxBool grGlideInit(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().initialized = true;
  return FXTRUE;
}

void grGlideShutdown(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().initialized = false;
}

FxBool grSstWinOpen(FxU32 hWnd, FxU32 res, FxU32 refresh, FxU32 color_format, FxU32 origin,
                    int nColBuffers, int nAuxBuffers) {
  (void)hWnd;
  (void)refresh;
  (void)color_format;
  (void)origin;
  (void)nColBuffers;
  (void)nAuxBuffers;

  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized)
    return FXFALSE;

  const Size size = resolutionSize(res);
  if (size.width != s.target.width() || size.height != s.target.height()) {
    if (!s.target.create(size.width, size.height, ov::PixelFormat::ARGB8888))
      return FXFALSE;
    // the depth buffer is sized in the rasterizer constructor
    s.raster.reset(new ov::Rasterizer(s.target));
  }
  const ov::Rect area{0, 0, size.width, size.height};
  s.raster->setViewport(area);
  s.raster->setScissor(area);
  return FXTRUE;
}

void grSstWinClose(void) {}

FxU32 grColorPackRGBA(FxU32 r, FxU32 g, FxU32 b, FxU32 a) {
  return ((a & 0xffu) << 24) | ((r & 0xffu) << 16) | ((g & 0xffu) << 8) | (b & 0xffu);
}

FxBool grVertexLayout(FxU32 param, FxI32 offset, FxI32 mode) {
  (void)param;
  (void)offset;
  (void)mode;
  return FXTRUE;
}

void grDrawPoint(const void *a) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !a)
    return;
  const ov::Vertex v = toVertex(static_cast<const GrVertex *>(a), s.target);
  s.raster->drawPoints(&v, 1);
}

void grDrawLine(const void *a, const void *b) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !a || !b)
    return;
  const ov::Vertex vertices[2] = {toVertex(static_cast<const GrVertex *>(a), s.target),
                                  toVertex(static_cast<const GrVertex *>(b), s.target)};
  s.raster->drawLines(vertices, 2);
}

void grDrawTriangle(const void *a, const void *b, const void *c) {
  std::lock_guard<std::mutex> lock(stateMutex());
  drawTriangleImpl(a, b, c);
}

FxBool guDrawTriangleWithClip(const void *a, const void *b, const void *c) {
  std::lock_guard<std::mutex> lock(stateMutex());
  drawTriangleImpl(a, b, c);
  return FXTRUE;
}

} // extern "C"
