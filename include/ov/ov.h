#pragma once

#include <stdint.h>

#ifndef OV_EXPORT
#if defined(_WIN32) && defined(OV_BUILDING_SHARED)
#define OV_EXPORT __declspec(dllexport)
#else
#define OV_EXPORT
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OVSurface OVSurface;
typedef struct OVRasterizer OVRasterizer;
typedef struct OVConfig OVConfig;

enum {
  OV_FORMAT_PAL8 = 0,
  OV_FORMAT_L8 = 1,
  OV_FORMAT_RGB555 = 2,
  OV_FORMAT_RGB565 = 3,
  OV_FORMAT_RGB888 = 4,
  OV_FORMAT_ARGB8888 = 5
};

enum { OV_TRANSFORM_VIEW = 0, OV_TRANSFORM_PROJECTION = 1, OV_TRANSFORM_WORLD = 2 };

enum {
  OV_BLEND_NONE = 0,
  OV_BLEND_ALPHA = 1,
  OV_BLEND_ADDITIVE = 2,
  OV_BLEND_MULTIPLY = 3
};

OV_EXPORT const char *ov_version(void);

OV_EXPORT OVSurface *ov_surface_create(int width, int height, int format);
OV_EXPORT void ov_surface_destroy(OVSurface *surface);
OV_EXPORT int ov_surface_width(const OVSurface *surface);
OV_EXPORT int ov_surface_height(const OVSurface *surface);
OV_EXPORT int ov_surface_format(const OVSurface *surface);
OV_EXPORT void ov_surface_clear(OVSurface *surface, uint32_t argb);
OV_EXPORT uint32_t ov_surface_pixel(const OVSurface *surface, int x, int y);
OV_EXPORT void ov_surface_set(OVSurface *surface, int x, int y, uint32_t argb);
OV_EXPORT int ov_surface_blit(OVSurface *dst, const OVSurface *src, int sx, int sy, int sw, int sh,
                              int dx, int dy, int dw, int dh, int flags);

OV_EXPORT OVRasterizer *ov_rasterizer_create(OVSurface *target);
OV_EXPORT void ov_rasterizer_destroy(OVRasterizer *rasterizer);
OV_EXPORT void ov_rasterizer_set_viewport(OVRasterizer *rasterizer, int x, int y, int w, int h);
OV_EXPORT void ov_rasterizer_set_transform(OVRasterizer *rasterizer, int state, const float *matrix16);
OV_EXPORT void ov_rasterizer_set_texture(OVRasterizer *rasterizer, const OVSurface *texture);
OV_EXPORT void ov_rasterizer_set_blend(OVRasterizer *rasterizer, int mode);
OV_EXPORT void ov_rasterizer_set_depth_test(OVRasterizer *rasterizer, int enabled);
OV_EXPORT void ov_rasterizer_set_fog(OVRasterizer *rasterizer, int enabled, uint32_t argb, float start, float end);
OV_EXPORT void ov_rasterizer_clear(OVRasterizer *rasterizer, uint32_t argb, float depth);
OV_EXPORT void ov_rasterizer_draw_triangles(OVRasterizer *rasterizer, const float *vertices, int count);
OV_EXPORT void ov_rasterizer_draw_lines(OVRasterizer *rasterizer, const float *vertices, int count);

OV_EXPORT OVConfig *ov_config_new(void);
OV_EXPORT OVConfig *ov_config_load(const char *path);
OV_EXPORT void ov_config_free(OVConfig *config);
OV_EXPORT void ov_config_clear(OVConfig *config);
OV_EXPORT int ov_config_has(const OVConfig *config, const char *key);
OV_EXPORT int ov_config_get_int(const OVConfig *config, const char *key, int fallback);
OV_EXPORT int ov_config_get_bool(const OVConfig *config, const char *key, int fallback);
OV_EXPORT const char *ov_config_get_string(const OVConfig *config, const char *key, const char *fallback);
OV_EXPORT void ov_config_set_int(OVConfig *config, const char *key, int value);
OV_EXPORT void ov_config_set_bool(OVConfig *config, const char *key, int value);
OV_EXPORT void ov_config_set_string(OVConfig *config, const char *key, const char *value);
OV_EXPORT int ov_config_save(const OVConfig *config, const char *path);

#ifdef __cplusplus
}
#endif
