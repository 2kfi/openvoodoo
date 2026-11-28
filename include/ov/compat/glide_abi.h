#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include "ov/compat/win32_abi.h"
#endif

#ifndef OV_EXPORT
#define OV_EXPORT
#endif

#ifndef OV_STDCALL
#if defined(_WIN32) && !defined(_WIN64)
#define OV_STDCALL __stdcall
#else
#define OV_STDCALL
#endif
#endif

#ifndef FX_CALL
#define FX_CALL OV_STDCALL
#endif

typedef uint8_t FxU8;
typedef uint16_t FxU16;
typedef uint32_t FxU32;
typedef int32_t FxI32;
typedef int FxBool;
typedef float FxFloat;

typedef FxU32 GrColor_t;
typedef FxU8 GrAlpha_t;
typedef FxI32 GrAlphaBlendFnc_t;
typedef FxI32 GrBuffer_t;
typedef FxI32 GrChipID_t;
typedef FxI32 GrCmpFnc_t;
typedef FxI32 GrCullMode_t;
typedef FxI32 GrDepthBufferMode_t;
typedef FxI32 GrFogMode_t;
typedef FxI32 GrTextureClampMode_t;
typedef FxI32 GrTextureFilterMode_t;

typedef struct {
  float sow;
  float tow;
  float oow;
} GrTmuVertex;

typedef struct {
  float x, y, z;
  float r, g, b;
  float ooz;
  float a;
  float oow;
  GrTmuVertex tmuvtx[2];
} GrVertex;

#define GR_NULL_HANDLE ((FxU32)-1)
#define FXTRUE 1
#define FXFALSE 0

#define GR_VERTEX_X_OFFSET 0
#define GR_VERTEX_Y_OFFSET 1
#define GR_VERTEX_Z_OFFSET 2
#define GR_VERTEX_R_OFFSET 3
#define GR_VERTEX_G_OFFSET 4
#define GR_VERTEX_B_OFFSET 5
#define GR_VERTEX_OOZ_OFFSET 6
#define GR_VERTEX_A_OFFSET 7
#define GR_VERTEX_OOW_OFFSET 8
#define GR_VERTEX_SOW_TMU0_OFFSET 9
#define GR_VERTEX_TOW_TMU0_OFFSET 10
#define GR_VERTEX_OOW_TMU0_OFFSET 11
#define GR_VERTEX_SOW_TMU1_OFFSET 12
#define GR_VERTEX_TOW_TMU1_OFFSET 13
#define GR_VERTEX_OOW_TMU1_OFFSET 14

#define GR_POINTS 0
#define GR_LINE_STRIP 1
#define GR_LINES 2
#define GR_POLYGON 3
#define GR_TRIANGLE_STRIP 4
#define GR_TRIANGLE_FAN 5
#define GR_TRIANGLES 6

#define GR_PARAM_DISABLE 0x0
#define GR_PARAM_ENABLE 0x1

#define GR_TMU0 0x0
#define GR_TMU1 0x1
#define GR_TMU2 0x2

#define GR_BUFFER_FRONTBUFFER 0x0
#define GR_BUFFER_BACKBUFFER 0x1

#define GR_BLEND_ZERO 0x0
#define GR_BLEND_SRC_ALPHA 0x1
#define GR_BLEND_SRC_COLOR 0x2
#define GR_BLEND_DST_COLOR GR_BLEND_SRC_COLOR
#define GR_BLEND_ONE 0x4
#define GR_BLEND_ONE_MINUS_SRC_ALPHA 0x5

#define GR_CMP_NEVER 0x0
#define GR_CMP_LESS 0x1
#define GR_CMP_GREATER 0x4
#define GR_CMP_GEQUAL 0x6
#define GR_CMP_ALWAYS 0x7

#define GR_CULL_DISABLE 0x0
#define GR_CULL_NEGATIVE 0x1
#define GR_CULL_POSITIVE 0x2

#define GR_DEPTHBUFFER_DISABLE 0x0
#define GR_DEPTHBUFFER_ZBUFFER 0x1
#define GR_DEPTHBUFFER_WBUFFER 0x2

#define GR_FOG_DISABLE 0x0
#define GR_FOG_WITH_ITERATED_ALPHA 0x1
#define GR_FOG_WITH_TABLE 0x2
#define GR_FOG_WITH_ITERATED_Z 0x3

#define GR_TEXTURECLAMP_WRAP 0x0
#define GR_TEXTURECLAMP_CLAMP 0x1
#define GR_TEXTUREFILTER_POINT_SAMPLED 0x0
#define GR_TEXTUREFILTER_BILINEAR 0x1

#define GR_BITS_DEPTH 0x01
#define GR_BITS_RGBA 0x02
#define GR_FOG_TABLE_ENTRIES 0x04
#define GR_IS_BUSY 0x06
#define GR_MAX_TEXTURE_SIZE 0x08
#define GR_NUM_TMU 0x10
#define GR_PENDING_BUFFERSWAPS 0x11
#define GR_VIEWPORT 0x22
#define GR_RENDERER 0xa2
#define GR_VENDOR 0xa3
#define GR_VERSION 0xa4

#define GR_ZDEPTHVALUE_NEAREST 0xFFFF
#define GR_ZDEPTHVALUE_FARTHEST 0x0000

#ifdef __cplusplus
extern "C" {
#endif

OV_EXPORT FxBool FX_CALL grGlideInit(void);
OV_EXPORT void FX_CALL grGlideShutdown(void);
OV_EXPORT FxBool FX_CALL grSstWinOpen(FxU32 hWnd, FxU32 res, FxU32 refresh, FxU32 color_format,
                                      FxU32 origin, int nColBuffers, int nAuxBuffers);
OV_EXPORT void FX_CALL grSstWinClose(void);
OV_EXPORT FxU32 FX_CALL grColorPackRGBA(FxU32 r, FxU32 g, FxU32 b, FxU32 a);
OV_EXPORT FxBool FX_CALL grVertexLayout(FxU32 param, FxI32 offset, FxI32 mode);
OV_EXPORT void FX_CALL grDrawPoint(const void *a);
OV_EXPORT void FX_CALL grDrawLine(const void *a, const void *b);
OV_EXPORT void FX_CALL grDrawTriangle(const void *a, const void *b, const void *c);
OV_EXPORT void FX_CALL grDrawVertexArray(FxU32 mode, FxU32 count, void *pointers);
OV_EXPORT void FX_CALL grDrawVertexArrayLinear(FxU32 mode, FxU32 count, void *pointers,
                                               FxU32 stride);
OV_EXPORT FxBool FX_CALL guDrawTriangleWithClip(const void *a, const void *b, const void *c);
OV_EXPORT void FX_CALL grBufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth);
OV_EXPORT int FX_CALL grBufferNumPending(void);
OV_EXPORT void FX_CALL grBufferSwap(int swap_interval);
OV_EXPORT void FX_CALL grFinish(void);
OV_EXPORT void FX_CALL grSstIdle(void);
OV_EXPORT FxBool FX_CALL grSstIsBusy(void);
OV_EXPORT FxU32 FX_CALL grSstVideoLine(void);
OV_EXPORT FxBool FX_CALL grSstVRetraceOn(void);
OV_EXPORT FxU32 FX_CALL grSstScreenHeight(void);
OV_EXPORT FxU32 FX_CALL grSstScreenWidth(void);
OV_EXPORT FxU32 FX_CALL grSstStatus(void);
OV_EXPORT void FX_CALL grAlphaBlendFunction(GrAlphaBlendFnc_t rgb_sf, GrAlphaBlendFnc_t rgb_df,
                                            GrAlphaBlendFnc_t alpha_sf,
                                            GrAlphaBlendFnc_t alpha_df);
OV_EXPORT void FX_CALL grAlphaTestFunction(GrCmpFnc_t function);
OV_EXPORT void FX_CALL grAlphaTestReferenceValue(GrAlpha_t value);
OV_EXPORT void FX_CALL grClipWindow(FxU32 minx, FxU32 miny, FxU32 maxx, FxU32 maxy);
OV_EXPORT void FX_CALL grColorMask(FxBool rgb, FxBool a);
OV_EXPORT void FX_CALL grCullMode(GrCullMode_t mode);
OV_EXPORT void FX_CALL grDepthBufferFunction(GrCmpFnc_t function);
OV_EXPORT void FX_CALL grDepthBufferMode(GrDepthBufferMode_t mode);
OV_EXPORT void FX_CALL grDepthMask(FxBool mask);
OV_EXPORT void FX_CALL grDisableAllEffects(void);
OV_EXPORT void FX_CALL grFogColorValue(GrColor_t fogcolor);
OV_EXPORT void FX_CALL grFogMode(GrFogMode_t mode);
OV_EXPORT void FX_CALL grTexClampMode(GrChipID_t tmu, GrTextureClampMode_t s_clampmode,
                                      GrTextureClampMode_t t_clampmode);
OV_EXPORT void FX_CALL grTexFilterMode(GrChipID_t tmu, GrTextureFilterMode_t minfilter_mode,
                                       GrTextureFilterMode_t magfilter_mode);
OV_EXPORT FxBool FX_CALL grGet(FxU32 pname, FxU32 plength, FxI32 *params);
OV_EXPORT const char *FX_CALL grGetString(FxU32 pname);
OV_EXPORT void FX_CALL grViewport(FxI32 x, FxI32 y, FxI32 width, FxI32 height);
OV_EXPORT FxBool FX_CALL grLfbReadRegion(GrBuffer_t src_buffer, FxU32 src_x, FxU32 src_y,
                                         FxU32 src_width, FxU32 src_height, FxU32 dst_stride,
                                         void *dst_data);
OV_EXPORT FxU16 FX_CALL guEndianSwapBytes(FxU16 value);
OV_EXPORT FxU32 FX_CALL guEndianSwapWords(FxU32 value);

#ifdef __cplusplus
}
#endif
