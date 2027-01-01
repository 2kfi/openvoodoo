#include "ov/ov.h"
#include "ov/config.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <cstring>
#include <vector>

namespace {

bool formatFromInt(int format, ov::PixelFormat *out) {
  switch (format) {
  case OV_FORMAT_PAL8:
    *out = ov::PixelFormat::PAL8;
    return true;
  case OV_FORMAT_L8:
    *out = ov::PixelFormat::L8;
    return true;
  case OV_FORMAT_RGB555:
    *out = ov::PixelFormat::RGB555;
    return true;
  case OV_FORMAT_RGB565:
    *out = ov::PixelFormat::RGB565;
    return true;
  case OV_FORMAT_RGB888:
    *out = ov::PixelFormat::RGB888;
    return true;
  case OV_FORMAT_ARGB8888:
    *out = ov::PixelFormat::ARGB8888;
    return true;
  default:
    return false;
  }
}

std::vector<ov::Vertex> decodeVertices(const float *data, int count) {
  std::vector<ov::Vertex> result;
  result.reserve(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    const float *v = data + static_cast<size_t>(i) * 10;
    uint32_t argb = 0;
    std::memcpy(&argb, &v[7], sizeof(argb));
    result.push_back({{v[0], v[1], v[2], v[3]},
                      {v[4], v[5], v[6], 0},
                      ov::makeColor(argb),
                      v[8],
                      v[9]});
  }
  return result;
}

} // namespace

struct OVSurface {
  ov::Surface surface;
};

struct OVRasterizer {
  ov::Rasterizer rasterizer;
  explicit OVRasterizer(ov::Surface &target) : rasterizer(target) {}
};

struct OVConfig {
  ov::Config config;
};

extern "C" const char *ov_version(void) { return "0.2.0"; }

extern "C" OVSurface *ov_surface_create(int width, int height, int format) {
  ov::PixelFormat parsed = ov::PixelFormat::ARGB8888;
  if (!formatFromInt(format, &parsed))
    return nullptr;
  auto *result = new OVSurface();
  if (!result->surface.create(width, height, parsed)) {
    delete result;
    return nullptr;
  }
  return result;
}

extern "C" void ov_surface_destroy(OVSurface *surface) { delete surface; }

extern "C" int ov_surface_width(const OVSurface *surface) { return surface ? surface->surface.width() : 0; }

extern "C" int ov_surface_height(const OVSurface *surface) { return surface ? surface->surface.height() : 0; }

extern "C" int ov_surface_format(const OVSurface *surface) {
  if (!surface)
    return OV_FORMAT_ARGB8888;
  switch (surface->surface.format()) {
  case ov::PixelFormat::PAL8:
    return OV_FORMAT_PAL8;
  case ov::PixelFormat::L8:
    return OV_FORMAT_L8;
  case ov::PixelFormat::RGB555:
    return OV_FORMAT_RGB555;
  case ov::PixelFormat::RGB565:
    return OV_FORMAT_RGB565;
  case ov::PixelFormat::RGB888:
    return OV_FORMAT_RGB888;
  case ov::PixelFormat::ARGB8888:
  default:
    return OV_FORMAT_ARGB8888;
  }
}

extern "C" void ov_surface_clear(OVSurface *surface, uint32_t argb) {
  if (!surface)
    return;
  surface->surface.clear(ov::makeColor(argb));
}

extern "C" uint32_t ov_surface_pixel(const OVSurface *surface, int x, int y) {
  if (!surface)
    return 0;
  // ARGB8888 raw value is already packed AARRGGBB; skip get/unmap/pack round-trip.
  if (surface->surface.format() == ov::PixelFormat::ARGB8888)
    return surface->surface.raw(x, y);
  return ov::packColor(surface->surface.get(x, y));
}

extern "C" void ov_surface_set(OVSurface *surface, int x, int y, uint32_t argb) {
  if (!surface)
    return;
  surface->surface.set(x, y, ov::makeColor(argb));
}

extern "C" int ov_surface_blit(OVSurface *dst, const OVSurface *src, int sx, int sy, int sw, int sh,
                               int dx, int dy, int dw, int dh, int flags) {
  if (!dst || !src)
    return 0;
  ov::BlitFlags blitFlags;
  blitFlags.sourceColorKey = (flags & 1) != 0;
  blitFlags.destColorKey = (flags & 2) != 0;
  blitFlags.stretch = (flags & 4) != 0;
  blitFlags.alphaBlend = (flags & 8) != 0;
  bool ok = dst->surface.blit(src->surface, {sx, sy, sx + sw, sy + sh}, {dx, dy, dx + dw, dy + dh},
                              blitFlags);
  return ok ? 1 : 0;
}

extern "C" OVRasterizer *ov_rasterizer_create(OVSurface *target) {
  if (!target)
    return nullptr;
  return new OVRasterizer(target->surface);
}

extern "C" void ov_rasterizer_destroy(OVRasterizer *rasterizer) { delete rasterizer; }

extern "C" void ov_rasterizer_set_viewport(OVRasterizer *rasterizer, int x, int y, int w, int h) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.setViewport({x, y, x + w, y + h});
  rasterizer->rasterizer.setScissor({x, y, x + w, y + h});
}

extern "C" void ov_rasterizer_set_transform(OVRasterizer *rasterizer, int state,
                                           const float *matrix16) {
  if (!rasterizer || !matrix16)
    return;
  if (state < OV_TRANSFORM_VIEW || state > OV_TRANSFORM_WORLD)
    return;
  ov::Mat4 matrix{};
  std::memcpy(matrix.m, matrix16, sizeof(matrix.m));
  rasterizer->rasterizer.setTransform(static_cast<ov::TransformState>(state), matrix);
}

extern "C" void ov_rasterizer_set_texture(OVRasterizer *rasterizer, const OVSurface *texture) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.setTexture(texture ? &texture->surface : nullptr);
}

extern "C" void ov_rasterizer_set_blend(OVRasterizer *rasterizer, int mode) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.setBlendMode(static_cast<ov::BlendMode>(mode));
}

extern "C" void ov_rasterizer_set_depth_test(OVRasterizer *rasterizer, int enabled) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.setDepthTest(enabled != 0);
}

extern "C" void ov_rasterizer_set_fog(OVRasterizer *rasterizer, int enabled, uint32_t argb,
                                     float start, float end) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.setFog(enabled != 0, ov::makeColor(argb), start, end);
}

extern "C" void ov_rasterizer_clear(OVRasterizer *rasterizer, uint32_t argb, float depth) {
  if (!rasterizer)
    return;
  rasterizer->rasterizer.clear(ov::makeColor(argb), depth);
}

extern "C" void ov_rasterizer_draw_triangles(OVRasterizer *rasterizer, const float *vertices,
                                            int count) {
  if (!rasterizer || !vertices || count <= 0)
    return;
  std::vector<ov::Vertex> decoded = decodeVertices(vertices, count);
  rasterizer->rasterizer.drawTriangles(decoded.data(), decoded.size());
}

extern "C" void ov_rasterizer_draw_lines(OVRasterizer *rasterizer, const float *vertices, int count) {
  if (!rasterizer || !vertices || count <= 0)
    return;
  std::vector<ov::Vertex> decoded = decodeVertices(vertices, count);
  rasterizer->rasterizer.drawLines(decoded.data(), decoded.size());
}

extern "C" OVConfig *ov_config_new(void) { return new OVConfig(); }

extern "C" OVConfig *ov_config_load(const char *path) {
  if (!path)
    return nullptr;
  auto *result = new OVConfig();
  if (!result->config.load(path)) {
    delete result;
    return nullptr;
  }
  return result;
}

extern "C" void ov_config_free(OVConfig *config) { delete config; }

extern "C" void ov_config_clear(OVConfig *config) { config->config.clear(); }

extern "C" int ov_config_has(const OVConfig *config, const char *key) {
  return config->config.has(key) ? 1 : 0;
}

extern "C" int ov_config_get_int(const OVConfig *config, const char *key, int fallback) {
  if (!config || !key)
    return fallback;
  return config->config.getInt(key, fallback);
}

extern "C" int ov_config_get_bool(const OVConfig *config, const char *key, int fallback) {
  if (!config || !key)
    return fallback;
  return config->config.getBool(key, fallback != 0) ? 1 : 0;
}

extern "C" const char *ov_config_get_string(const OVConfig *config, const char *key,
                                           const char *fallback) {
  static thread_local std::string value;
  if (!config || !key) {
    value = fallback ? fallback : "";
    return value.c_str();
  }
  value = config->config.getString(key, fallback ? fallback : "");
  return value.c_str();
}

extern "C" void ov_config_set_int(OVConfig *config, const char *key, int value) {
  if (!config || !key)
    return;
  config->config.set(key, value);
}

extern "C" void ov_config_set_bool(OVConfig *config, const char *key, int value) {
  if (!config || !key)
    return;
  config->config.set(key, value != 0);
}

extern "C" void ov_config_set_string(OVConfig *config, const char *key, const char *value) {
  if (!config || !key)
    return;
  config->config.set(key, std::string(value ? value : ""));
}

extern "C" int ov_config_save(const OVConfig *config, const char *path) {
  if (!config || !path)
    return 0;
  return config->config.save(path) ? 1 : 0;
}
