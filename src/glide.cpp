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
  bool vertexLayout[GR_VERTEX_OOW_TMU1_OFFSET + 1] = {};
  FxI32 blendFunctions[4] = {GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO};
  bool colorRGB = true;
  // shortcut: alpha writes cannot be isolated by the rasterizer; the flag is stored but not applied
  bool colorAlpha = true;
  FxI32 cullMode = GR_CULL_DISABLE;
  FxI32 depthMode = GR_DEPTHBUFFER_ZBUFFER;
  FxI32 depthFunction = GR_CMP_LESS;
  bool depthMask = true;
  FxI32 alphaFunction = GR_CMP_ALWAYS;
  GrAlpha_t alphaReference = 0;
  GrColor_t fogColorValue = 0;
  FxI32 fogMode = GR_FOG_DISABLE;
  FxI32 textureFilter[2] = {GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR};
  FxI32 textureClamp[2] = {GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_WRAP};
  int swapInterval = 0;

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

ov::Color grColor(GrColor_t value, GrAlpha_t alpha) {
  return {static_cast<ov::u8>(value >> 16), static_cast<ov::u8>(value >> 8),
          static_cast<ov::u8>(value), alpha};
}

void applyDepth(GlideState &s) {
  const bool enabled = s.depthMode != GR_DEPTHBUFFER_DISABLE;
  // shortcut: the rasterizer only compares "less"; unsupported functions fall back to less
  s.raster->setDepthTest(enabled && s.depthFunction != GR_CMP_ALWAYS);
  s.raster->setDepthWrite(enabled && s.depthMask);
}

void applyAlphaTest(GlideState &s) {
  const bool enabled = s.alphaFunction == GR_CMP_GREATER || s.alphaFunction == GR_CMP_GEQUAL;
  s.raster->setAlphaTest(enabled ? s.alphaReference : 0);
}

void applyFog(GlideState &s) {
  s.raster->setFog(s.fogMode != GR_FOG_DISABLE, grColor(s.fogColorValue, 255), 0.0f, 1.0f);
}

void applyBlend(GlideState &s) {
  const FxI32 source = s.blendFunctions[0];
  const FxI32 dest = s.blendFunctions[1];
  ov::BlendMode mode = ov::BlendMode::None;
  if (source == GR_BLEND_SRC_ALPHA && dest == GR_BLEND_ONE_MINUS_SRC_ALPHA)
    mode = ov::BlendMode::Alpha;
  else if (source == GR_BLEND_ONE && dest == GR_BLEND_ONE)
    mode = ov::BlendMode::Additive;
  else if (source == GR_BLEND_DST_COLOR && dest == GR_BLEND_ZERO)
    mode = ov::BlendMode::Multiply;
  // shortcut: alpha blend factors share the rasterizer's single RGB blend mode
  s.raster->setBlendMode(mode);
}

void applyCull(GlideState &s) {
  ov::CullMode mode = ov::CullMode::None;
  if (s.cullMode == GR_CULL_NEGATIVE)
    mode = ov::CullMode::Clockwise;
  else if (s.cullMode == GR_CULL_POSITIVE)
    mode = ov::CullMode::CounterClockwise;
  s.raster->setCullMode(mode);
}

void applyTextureState(GlideState &s, GrChipID_t tmu) {
  if (tmu != GR_TMU0)
    return;
  s.raster->setTextureFilter(s.textureFilter[0] == GR_TEXTUREFILTER_POINT_SAMPLED
                                 ? ov::TextureFilter::Nearest
                                 : ov::TextureFilter::Bilinear);
  s.raster->setWrapMode(s.textureClamp[0] == GR_TEXTURECLAMP_WRAP ? ov::WrapMode::Repeat
                                                                  : ov::WrapMode::Clamp);
}

void resetEffects(GlideState &s) {
  s.colorRGB = s.colorAlpha = true;
  s.blendFunctions[0] = s.blendFunctions[1] = s.blendFunctions[2] = s.blendFunctions[3] =
      GR_BLEND_ZERO;
  s.cullMode = GR_CULL_DISABLE;
  s.depthMode = GR_DEPTHBUFFER_ZBUFFER;
  s.depthFunction = GR_CMP_LESS;
  s.depthMask = true;
  s.alphaFunction = GR_CMP_ALWAYS;
  s.alphaReference = 0;
  s.fogColorValue = 0;
  s.fogMode = GR_FOG_DISABLE;
  s.textureFilter[0] = s.textureFilter[1] = GR_TEXTUREFILTER_BILINEAR;
  s.textureClamp[0] = s.textureClamp[1] = GR_TEXTURECLAMP_WRAP;
  applyBlend(s);
  applyCull(s);
  applyDepth(s);
  applyAlphaTest(s);
  applyFog(s);
  applyTextureState(s, GR_TMU0);
}

void drawTriangleImpl(const void *a, const void *b, const void *c) {
  GlideState &s = state();
  if (!s.initialized || !s.colorRGB || !a || !b || !c)
    return;
  const ov::Vertex va = toVertex(static_cast<const GrVertex *>(a), s.target);
  const ov::Vertex vb = toVertex(static_cast<const GrVertex *>(b), s.target);
  const ov::Vertex vc = toVertex(static_cast<const GrVertex *>(c), s.target);
  s.raster->drawTriangle(va, vb, vc);
}

void drawVertexList(FxU32 mode, const std::vector<ov::Vertex> &vertices) {
  if (!state().colorRGB)
    return;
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
  resetEffects(state());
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
  std::lock_guard<std::mutex> lock(stateMutex());
  if (param > GR_VERTEX_OOW_TMU1_OFFSET || offset < 0 ||
      (mode != GR_PARAM_DISABLE && mode != GR_PARAM_ENABLE))
    return FXFALSE;
  // shortcut: layout requests are tracked but vertices keep the fixed classic GrVertex layout
  state().vertexLayout[param] = mode == GR_PARAM_ENABLE;
  return FXTRUE;
}

void grDrawPoint(const void *a) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.colorRGB || !a)
    return;
  const ov::Vertex v = toVertex(static_cast<const GrVertex *>(a), s.target);
  s.raster->drawPoints(&v, 1);
}

void grDrawLine(const void *a, const void *b) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.colorRGB || !a || !b)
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

void grBufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized)
    return;
  const float normalized = 1.0f - static_cast<float>(depth) / 65535.0f;
  s.raster->clear(grColor(color, alpha), normalized);
}

int grBufferNumPending(void) { return 0; }

void grBufferSwap(int swap_interval) {
  std::lock_guard<std::mutex> lock(stateMutex());
  if (state().initialized && swap_interval > 0)
    state().swapInterval = swap_interval;
}

// shortcut: rasterizer draws synchronously, so completion calls have nothing to flush
void grFinish(void) {}

void grSstIdle(void) {}

FxBool grSstIsBusy(void) { return FXFALSE; }

FxU32 grSstVideoLine(void) { return 0; }

FxBool grSstVRetraceOn(void) { return FXFALSE; }

FxU32 grSstScreenHeight(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  return s.initialized ? static_cast<FxU32>(s.target.height()) : 0;
}

FxU32 grSstScreenWidth(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  return s.initialized ? static_cast<FxU32>(s.target.width()) : 0;
}

FxU32 grSstStatus(void) { return 0; }

void grAlphaBlendFunction(GrAlphaBlendFnc_t rgb_sf, GrAlphaBlendFnc_t rgb_df,
                          GrAlphaBlendFnc_t alpha_sf, GrAlphaBlendFnc_t alpha_df) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (rgb_sf > 0xf || rgb_df > 0xf || alpha_sf > 0xf || alpha_df > 0xf)
    return;
  s.blendFunctions[0] = rgb_sf;
  s.blendFunctions[1] = rgb_df;
  s.blendFunctions[2] = alpha_sf;
  s.blendFunctions[3] = alpha_df;
  applyBlend(s);
}

void grAlphaTestFunction(GrCmpFnc_t function) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (function < GR_CMP_NEVER || function > GR_CMP_ALWAYS)
    return;
  s.alphaFunction = function;
  applyAlphaTest(s);
}

void grAlphaTestReferenceValue(GrAlpha_t value) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.alphaReference = value;
  applyAlphaTest(s);
}

void grClipWindow(FxU32 minx, FxU32 miny, FxU32 maxx, FxU32 maxy) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized)
    return;
  const FxU32 width = static_cast<FxU32>(s.target.width());
  const FxU32 height = static_cast<FxU32>(s.target.height());
  if (minx >= width || miny >= height || maxx <= minx || maxy <= miny)
    return;
  const int left = static_cast<int>(minx);
  const int top = static_cast<int>(miny);
  const int right = static_cast<int>(std::min(maxx, width));
  const int bottom = static_cast<int>(std::min(maxy, height));
  s.raster->setScissor({left, top, right, bottom});
}

void grColorMask(FxBool rgb, FxBool a) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().colorRGB = rgb != FXFALSE;
  state().colorAlpha = a != FXFALSE;
}

void grCullMode(GrCullMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_CULL_DISABLE || mode > GR_CULL_POSITIVE)
    return;
  s.cullMode = mode;
  applyCull(s);
}

void grDepthBufferFunction(GrCmpFnc_t function) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (function < GR_CMP_NEVER || function > GR_CMP_ALWAYS)
    return;
  s.depthFunction = function;
  applyDepth(s);
}

void grDepthBufferMode(GrDepthBufferMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_DEPTHBUFFER_DISABLE || mode > GR_DEPTHBUFFER_WBUFFER)
    return;
  s.depthMode = mode;
  applyDepth(s);
}

void grDepthMask(FxBool mask) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.depthMask = mask != FXFALSE;
  applyDepth(s);
}

void grDisableAllEffects(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  resetEffects(state());
}

void grFogColorValue(GrColor_t fogcolor) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.fogColorValue = fogcolor;
  applyFog(s);
}

void grFogMode(GrFogMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_FOG_DISABLE || mode > GR_FOG_WITH_ITERATED_Z)
    return;
  s.fogMode = mode;
  applyFog(s);
}

void grTexClampMode(GrChipID_t tmu, GrTextureClampMode_t s_clampmode,
                    GrTextureClampMode_t t_clampmode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &gs = state();
  if (tmu < GR_TMU0 || tmu > GR_TMU1 || s_clampmode < GR_TEXTURECLAMP_WRAP ||
      s_clampmode > GR_TEXTURECLAMP_CLAMP || t_clampmode < GR_TEXTURECLAMP_WRAP ||
      t_clampmode > GR_TEXTURECLAMP_CLAMP)
    return;
  gs.textureClamp[tmu] = s_clampmode == GR_TEXTURECLAMP_CLAMP ||
                                 t_clampmode == GR_TEXTURECLAMP_CLAMP
                             ? GR_TEXTURECLAMP_CLAMP
                             : GR_TEXTURECLAMP_WRAP;
  applyTextureState(gs, tmu);
}

void grTexFilterMode(GrChipID_t tmu, GrTextureFilterMode_t minfilter_mode,
                     GrTextureFilterMode_t magfilter_mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &gs = state();
  if (tmu < GR_TMU0 || tmu > GR_TMU1 || minfilter_mode < GR_TEXTUREFILTER_POINT_SAMPLED ||
      minfilter_mode > GR_TEXTUREFILTER_BILINEAR || magfilter_mode < GR_TEXTUREFILTER_POINT_SAMPLED ||
      magfilter_mode > GR_TEXTUREFILTER_BILINEAR)
    return;
  gs.textureFilter[tmu] = minfilter_mode == GR_TEXTUREFILTER_POINT_SAMPLED
                              ? GR_TEXTUREFILTER_POINT_SAMPLED
                              : GR_TEXTUREFILTER_BILINEAR;
  applyTextureState(gs, tmu);
}

FxBool grGet(FxU32 pname, FxU32 plength, FxI32 *params) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  if (!s.initialized || !params || plength == 0)
    return FXFALSE;
  switch (pname) {
  case GR_VIEWPORT: {
    if (plength < 4)
      return FXFALSE;
    const ov::Rect area = s.raster->viewport();
    params[0] = area.left;
    params[1] = area.top;
    params[2] = area.right - area.left;
    params[3] = area.bottom - area.top;
    return FXTRUE;
  }
  case GR_IS_BUSY:
  case GR_PENDING_BUFFERSWAPS:
    params[0] = 0;
    return FXTRUE;
  case GR_BITS_DEPTH:
    params[0] = 16;
    return FXTRUE;
  case GR_BITS_RGBA:
    params[0] = 32;
    return FXTRUE;
  case GR_FOG_TABLE_ENTRIES:
    params[0] = 64;
    return FXTRUE;
  case GR_MAX_TEXTURE_SIZE:
    params[0] = 256;
    return FXTRUE;
  case GR_NUM_TMU:
    params[0] = 2;
    return FXTRUE;
  default:
    return FXFALSE;
  }
}

const char *grGetString(FxU32 pname) {
  switch (pname) {
  case GR_VENDOR:
    return "OpenVoodoo";
  case GR_RENDERER:
    return "OpenVoodoo software rasterizer";
  case GR_VERSION:
    return "Glide 2.4 compatibility";
  default:
    return nullptr;
  }
}

void grViewport(FxI32 x, FxI32 y, FxI32 width, FxI32 height) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || x < 0 || y < 0 || width <= 0 || height <= 0 ||
      width > s.target.width() - x || height > s.target.height() - y)
    return;
  s.raster->setViewport({x, y, x + width, y + height});
}

FxBool grLfbReadRegion(GrBuffer_t src_buffer, FxU32 src_x, FxU32 src_y, FxU32 src_width,
                       FxU32 src_height, FxU32 dst_stride, void *dst_data) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !dst_data ||
      (src_buffer != GR_BUFFER_FRONTBUFFER && src_buffer != GR_BUFFER_BACKBUFFER) ||
      src_width == 0 || src_height == 0)
    return FXFALSE;
  const FxU32 width = static_cast<FxU32>(s.target.width());
  const FxU32 height = static_cast<FxU32>(s.target.height());
  if (src_x > width || src_y > height || src_width > width - src_x ||
      src_height > height - src_y)
    return FXFALSE;
  const size_t rowBytes = static_cast<size_t>(src_width) * 4;
  if (static_cast<size_t>(dst_stride) < rowBytes)
    return FXFALSE;
  auto *out = static_cast<unsigned char *>(dst_data);
  for (FxU32 row = 0; row < src_height; ++row) {
    const unsigned char *source = s.target.row(static_cast<int>(src_y + row)) +
                                  static_cast<size_t>(src_x) * 4;
    std::memcpy(out + static_cast<size_t>(row) * dst_stride, source, rowBytes);
  }
  return FXTRUE;
}

FxU16 guEndianSwapBytes(FxU16 value) {
  return static_cast<FxU16>((value >> 8) | (value << 8));
}

FxU32 guEndianSwapWords(FxU32 value) {
  return ((value & 0xffu) << 24) | ((value & 0xff00u) << 8) | ((value >> 8) & 0xff00u) |
         ((value >> 24) & 0xffu);
}

} // extern "C"
