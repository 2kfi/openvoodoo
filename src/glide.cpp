#include "ov/compat/glide_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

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
  case 0x0: return {320, 200};
  case 0x1: return {320, 240};
  case 0x2: return {400, 256};
  case 0x3: return {512, 384};
  case 0x4: return {640, 200};
  case 0x5: return {640, 350};
  case 0x6: return {640, 400};
  case 0x7: return {640, 480};
  case 0x8: return {800, 600};
  case 0x9: return {960, 720};
  case 0xa: return {856, 480};
  case 0xb: return {512, 256};
  case 0xC: return {1024, 768};
  case 0xD: return {1280, 1024};
  case 0xE: return {1600, 1200};
  case 0xF: return {400, 300};
  default:
    // shortcut: packed (width<<16|height) values work up to 8192 per axis; unknown enums fall back to 640x480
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

void drawVertexList(FxU32 mode, const std::vector<ov::Vertex> &vertices) {
  ov::Rasterizer &raster = *state().raster;
  switch (mode) {
  case GR_POINTS:
    raster.drawPoints(vertices.data(), vertices.size());
    break;
  case GR_LINES:
    raster.drawLines(vertices.data(), vertices.size());
    break;
  case GR_LINE_STRIP:
    for (size_t i = 0; i + 1 < vertices.size(); ++i)
      raster.drawLines(&vertices[i], 2);
    break;
  case GR_TRIANGLES:
    raster.drawTriangles(vertices.data(), vertices.size());
    break;
  case GR_TRIANGLE_STRIP:
    for (size_t i = 0; i + 2 < vertices.size(); ++i)
      raster.drawTriangles(&vertices[i], 3);
    break;
  case GR_TRIANGLE_FAN:
  case GR_POLYGON:
    for (size_t i = 1; i + 1 < vertices.size(); ++i) {
      const ov::Vertex triangle[3] = {vertices[0], vertices[i], vertices[i + 1]};
      raster.drawTriangles(triangle, 3);
    }
    break;
  default:
    break;
  }
}

void drawVertexArrayImpl(FxU32 mode, FxU32 count, void *pointers) {
  GlideState &s = state();
  const size_t stride = sizeof(GrVertex *);
  if (!s.initialized || !pointers || count == 0 ||
      static_cast<size_t>(count) > std::numeric_limits<size_t>::max() / stride)
    return;
  std::vector<ov::Vertex> vertices;
  vertices.reserve(count);
  const auto *bytes = static_cast<const unsigned char *>(pointers);
  for (FxU32 i = 0; i < count; ++i) {
    const GrVertex *vertex = nullptr;
    std::memcpy(&vertex, bytes + static_cast<size_t>(i) * stride, sizeof(vertex));
    if (!vertex)
      return;
    GrVertex copy;
    std::memcpy(&copy, vertex, sizeof(copy));
    vertices.push_back(toVertex(&copy, s.target));
  }
  drawVertexList(mode, vertices);
}

void drawLinearVertexArrayImpl(FxU32 mode, FxU32 count, void *data, FxU32 stride) {
  GlideState &s = state();
  if (!s.initialized || !data || count == 0 || stride < sizeof(GrVertex) ||
      static_cast<size_t>(count) > std::numeric_limits<size_t>::max() / stride)
    return;
  std::vector<ov::Vertex> vertices;
  vertices.reserve(count);
  const auto *bytes = static_cast<const unsigned char *>(data);
  for (FxU32 i = 0; i < count; ++i) {
    GrVertex vertex;
    std::memcpy(&vertex, bytes + static_cast<size_t>(i) * stride, sizeof(vertex));
    vertices.push_back(toVertex(&vertex, s.target));
  }
  drawVertexList(mode, vertices);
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
  // shortcut: vertices use the fixed GrVertex layout; remapped GLIDE3 vertex layouts are not honoured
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

void grDrawVertexArray(FxU32 mode, FxU32 count, void *pointers) {
  std::lock_guard<std::mutex> lock(stateMutex());
  drawVertexArrayImpl(mode, count, pointers);
}

void grDrawVertexArrayLinear(FxU32 mode, FxU32 count, void *data, FxU32 stride) {
  std::lock_guard<std::mutex> lock(stateMutex());
  drawLinearVertexArrayImpl(mode, count, data, stride);
}

FxBool guDrawTriangleWithClip(const void *a, const void *b, const void *c) {
  std::lock_guard<std::mutex> lock(stateMutex());
  drawTriangleImpl(a, b, c);
  return FXTRUE;
}

} // extern "C"
