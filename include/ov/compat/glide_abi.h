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

typedef uint32_t FxU32;
typedef int32_t FxI32;
typedef int FxBool;
typedef float FxFloat;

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

#ifdef __cplusplus
}
#endif
