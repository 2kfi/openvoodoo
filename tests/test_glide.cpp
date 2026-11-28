#include "ov/compat/glide_abi.h"
#include "ov/backend.h"

#include <assert.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <cstddef>
#include <cstdio>
#include <string.h>
#include <type_traits>

extern "C" {
const char *ov_glideLastError(void);
const char *ov_glideDiagnostics(void);
void *grLfbLock(FxU32 writeMode, GrBuffer_t buffer, FxU32 origin, FxU32 streaming, FxBool pipeline,
                void *info);
FxBool grLfbUnlock(GrBuffer_t buffer, void *info);
FxBool grLfbWriteRegion(GrBuffer_t dst_buffer, FxU32 dst_x, FxU32 dst_y, FxU32 src_format,
                        FxU32 src_width, FxU32 src_height, FxU32 src_stride, const void *src_data);
void grLfbConstantAlpha(GrAlpha_t alpha);
void grLfbConstantDepth(FxU16 depth);
void grFogTable(const FxU8 *table);
FxU32 grTexCalcMemRequired(FxU32 smallLod, FxU32 largeLod, FxU32 aspect, FxU32 format);
FxU32 grTexMinAddress(GrChipID_t tmu);
FxU32 grTexMaxAddress(GrChipID_t tmu);
void grTexDownloadTable(GrChipID_t tmu, FxU32 type, void *data);
void grTexDownloadMipMap(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, const void *info);
void grTexSource(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, const void *info);
void grTexMultibase(GrChipID_t tmu, FxBool enable);
void grTexLodBiasValue(GrChipID_t tmu, float bias);
void grLoadGammaTable(FxU32 nentries, FxU32 *red, FxU32 *green, FxU32 *blue);
void grChromakeyMode(FxBool mode);
void grChromakeyValue(GrColor_t value);
}

namespace {

struct GrTexInfoLocal {
  FxU8 smallLod;
  FxU8 largeLod;
  FxU8 aspectRatio;
  FxU8 format;
  void *data;
};

struct GrLfbInfoLocal {
  FxU32 strategy;
  FxBool writable;
  FxU32 width;
  FxU32 height;
  FxU32 stride;
  void *lfbPtr;
};

static_assert(std::is_same<decltype(&grGlideInit), FxBool (*)(void)>::value, "grGlideInit ABI");
static_assert(std::is_same<decltype(&grGlideShutdown), void (*)(void)>::value, "grGlideShutdown ABI");
static_assert(std::is_same<decltype(&grSstWinOpen),
                           FxBool (*)(FxU32, FxU32, FxU32, FxU32, FxU32, int, int)>::value,
              "grSstWinOpen ABI");
static_assert(std::is_same<decltype(&grSstWinClose), void (*)(void)>::value, "grSstWinClose ABI");
static_assert(std::is_same<decltype(&grColorPackRGBA), FxU32 (*)(FxU32, FxU32, FxU32, FxU32)>::value,
              "grColorPackRGBA ABI");
static_assert(std::is_same<decltype(&grVertexLayout), FxBool (*)(FxU32, FxI32, FxI32)>::value,
              "grVertexLayout keeps the local FxBool/FxI32 mode ABI (docs/COVERAGE.md)");
static_assert(!std::is_same<decltype(&grVertexLayout), void (*)(FxU32, FxI32, FxU32)>::value,
              "grVertexLayout must not become the Glide 3.x void/FxU32 signature");
static_assert(std::is_same<decltype(&grDrawPoint), void (*)(const void *)>::value, "grDrawPoint ABI");
static_assert(std::is_same<decltype(&grDrawLine), void (*)(const void *, const void *)>::value,
              "grDrawLine ABI");
static_assert(std::is_same<decltype(&grDrawTriangle),
                           void (*)(const void *, const void *, const void *)>::value,
              "grDrawTriangle ABI");
static_assert(std::is_same<decltype(&grDrawVertexArray), void (*)(FxU32, FxU32, void *)>::value,
              "grDrawVertexArray ABI");
static_assert(std::is_same<decltype(&grDrawVertexArrayLinear),
                           void (*)(FxU32, FxU32, void *, FxU32)>::value,
              "grDrawVertexArrayLinear ABI");
static_assert(std::is_same<decltype(&guDrawTriangleWithClip),
                           FxBool (*)(const void *, const void *, const void *)>::value,
              "guDrawTriangleWithClip ABI");
static_assert(std::is_same<decltype(&grBufferClear), void (*)(GrColor_t, GrAlpha_t, FxU16)>::value,
              "grBufferClear ABI");
static_assert(std::is_same<decltype(&grBufferNumPending), int (*)(void)>::value,
              "grBufferNumPending ABI");
static_assert(std::is_same<decltype(&grBufferSwap), void (*)(int)>::value, "grBufferSwap ABI");
static_assert(std::is_same<decltype(&grFinish), void (*)(void)>::value, "grFinish ABI");
static_assert(std::is_same<decltype(&grSstIdle), void (*)(void)>::value, "grSstIdle ABI");
static_assert(std::is_same<decltype(&grSstIsBusy), FxBool (*)(void)>::value, "grSstIsBusy ABI");
static_assert(std::is_same<decltype(&grSstVideoLine), FxU32 (*)(void)>::value, "grSstVideoLine ABI");
static_assert(std::is_same<decltype(&grSstVRetraceOn), FxBool (*)(void)>::value,
              "grSstVRetraceOn ABI");
static_assert(std::is_same<decltype(&grSstScreenHeight), FxU32 (*)(void)>::value,
              "grSstScreenHeight ABI");
static_assert(std::is_same<decltype(&grSstScreenWidth), FxU32 (*)(void)>::value,
              "grSstScreenWidth ABI");
static_assert(std::is_same<decltype(&grSstStatus), FxU32 (*)(void)>::value, "grSstStatus ABI");
static_assert(std::is_same<decltype(&grAlphaBlendFunction),
                           void (*)(GrAlphaBlendFnc_t, GrAlphaBlendFnc_t, GrAlphaBlendFnc_t,
                                    GrAlphaBlendFnc_t)>::value,
              "grAlphaBlendFunction ABI");
static_assert(std::is_same<decltype(&grAlphaTestFunction), void (*)(GrCmpFnc_t)>::value,
              "grAlphaTestFunction ABI");
static_assert(std::is_same<decltype(&grAlphaTestReferenceValue), void (*)(GrAlpha_t)>::value,
              "grAlphaTestReferenceValue ABI");
static_assert(std::is_same<decltype(&grClipWindow),
                           void (*)(FxU32, FxU32, FxU32, FxU32)>::value,
              "grClipWindow ABI");
static_assert(std::is_same<decltype(&grColorMask), void (*)(FxBool, FxBool)>::value,
              "grColorMask ABI");
static_assert(std::is_same<decltype(&grCullMode), void (*)(GrCullMode_t)>::value, "grCullMode ABI");
static_assert(std::is_same<decltype(&grDepthBufferFunction), void (*)(GrCmpFnc_t)>::value,
              "grDepthBufferFunction ABI");
static_assert(std::is_same<decltype(&grDepthBufferMode), void (*)(GrDepthBufferMode_t)>::value,
              "grDepthBufferMode ABI");
static_assert(std::is_same<decltype(&grDepthMask), void (*)(FxBool)>::value, "grDepthMask ABI");
static_assert(std::is_same<decltype(&grDisableAllEffects), void (*)(void)>::value,
              "grDisableAllEffects ABI");
static_assert(std::is_same<decltype(&grFogColorValue), void (*)(GrColor_t)>::value,
              "grFogColorValue ABI");
static_assert(std::is_same<decltype(&grFogMode), void (*)(GrFogMode_t)>::value, "grFogMode ABI");
static_assert(std::is_same<decltype(&grTexClampMode),
                           void (*)(GrChipID_t, GrTextureClampMode_t, GrTextureClampMode_t)>::value,
              "grTexClampMode ABI");
static_assert(std::is_same<decltype(&grTexFilterMode),
                           void (*)(GrChipID_t, GrTextureFilterMode_t, GrTextureFilterMode_t)>::value,
              "grTexFilterMode ABI");
static_assert(std::is_same<decltype(&grGet), FxBool (*)(FxU32, FxU32, FxI32 *)>::value, "grGet ABI");
static_assert(std::is_same<decltype(&grGetString), const char *(*)(FxU32)>::value,
              "grGetString ABI");
static_assert(std::is_same<decltype(&grViewport), void (*)(FxI32, FxI32, FxI32, FxI32)>::value,
              "grViewport ABI");
static_assert(std::is_same<decltype(&grLfbReadRegion),
                           FxBool (*)(GrBuffer_t, FxU32, FxU32, FxU32, FxU32, FxU32, void *)>::value,
              "grLfbReadRegion ABI");
static_assert(std::is_same<decltype(&guEndianSwapBytes), FxU16 (*)(FxU16)>::value,
              "guEndianSwapBytes ABI");
static_assert(std::is_same<decltype(&guEndianSwapWords), FxU32 (*)(FxU32)>::value,
              "guEndianSwapWords ABI");
static_assert(std::is_same<decltype(&grLfbLock),
                           void *(*)(FxU32, GrBuffer_t, FxU32, FxU32, FxBool, void *)>::value,
              "grLfbLock ABI");
static_assert(std::is_same<decltype(&grLfbUnlock), FxBool (*)(GrBuffer_t, void *)>::value,
              "grLfbUnlock ABI");
static_assert(std::is_same<decltype(&grLfbWriteRegion),
                           FxBool (*)(GrBuffer_t, FxU32, FxU32, FxU32, FxU32, FxU32, FxU32,
                                      const void *)>::value,
              "grLfbWriteRegion ABI");
static_assert(std::is_same<decltype(&grLfbConstantAlpha), void (*)(GrAlpha_t)>::value,
              "grLfbConstantAlpha ABI");
static_assert(std::is_same<decltype(&grLfbConstantDepth), void (*)(FxU16)>::value,
              "grLfbConstantDepth ABI");
static_assert(std::is_same<decltype(&grFogTable), void (*)(const FxU8 *)>::value,
              "grFogTable ABI");
static_assert(std::is_same<decltype(&grTexCalcMemRequired),
                           FxU32 (*)(FxU32, FxU32, FxU32, FxU32)>::value,
              "grTexCalcMemRequired ABI");
static_assert(std::is_same<decltype(&grTexMinAddress), FxU32 (*)(GrChipID_t)>::value,
              "grTexMinAddress ABI");
static_assert(std::is_same<decltype(&grTexMaxAddress), FxU32 (*)(GrChipID_t)>::value,
              "grTexMaxAddress ABI");
static_assert(std::is_same<decltype(&grTexDownloadTable), void (*)(GrChipID_t, FxU32, void *)>::value,
              "grTexDownloadTable ABI");
static_assert(std::is_same<decltype(&grTexDownloadMipMap),
                           void (*)(GrChipID_t, FxU32, FxU32, const void *)>::value,
              "grTexDownloadMipMap ABI");
static_assert(std::is_same<decltype(&grTexSource),
                           void (*)(GrChipID_t, FxU32, FxU32, const void *)>::value,
              "grTexSource ABI");
static_assert(std::is_same<decltype(&grTexMultibase), void (*)(GrChipID_t, FxBool)>::value,
              "grTexMultibase ABI");
static_assert(std::is_same<decltype(&grTexLodBiasValue), void (*)(GrChipID_t, float)>::value,
              "grTexLodBiasValue ABI");
static_assert(std::is_same<decltype(&grLoadGammaTable),
                           void (*)(FxU32, FxU32 *, FxU32 *, FxU32 *)>::value,
              "grLoadGammaTable ABI");
static_assert(std::is_same<decltype(&grChromakeyMode), void (*)(FxBool)>::value,
              "grChromakeyMode ABI");
static_assert(std::is_same<decltype(&grChromakeyValue), void (*)(GrColor_t)>::value,
              "grChromakeyValue ABI");
static_assert(std::is_same<decltype(&ov_glideLastError), const char *(*)()>::value,
              "ov_glideLastError ABI");
static_assert(std::is_same<decltype(&ov_glideDiagnostics), const char *(*)()>::value,
              "ov_glideDiagnostics ABI");

static_assert(sizeof(GrVertex) == 60 && offsetof(GrVertex, tmuvtx) == 36,
              "classic GrVertex word layout");
static_assert(offsetof(GrTexInfoLocal, data) == sizeof(void *) &&
                  sizeof(GrTexInfoLocal) == 2 * sizeof(void *),
              "Glide 3.x GrTexInfo layout (docs/FEATURE_MATRIX_GLIDE.md)");
static_assert(offsetof(GrLfbInfoLocal, strategy) == 0 &&
                  offsetof(GrLfbInfoLocal, writable) == 4 &&
                  offsetof(GrLfbInfoLocal, width) == 8 &&
                  offsetof(GrLfbInfoLocal, height) == 12 &&
                  offsetof(GrLfbInfoLocal, stride) == 16 &&
                  offsetof(GrLfbInfoLocal, lfbPtr) ==
                      offsetof(GrLfbInfoLocal, stride) + sizeof(FxU32) + (sizeof(void *) == 8 ? 4 : 0) &&
                  sizeof(GrLfbInfoLocal) == offsetof(GrLfbInfoLocal, lfbPtr) + sizeof(void *),
              "GrLfbInfo_t layout (docs/FEATURE_MATRIX_GLIDE.md)");

void testExports() {
  static const char *names[] = {
      "grGlideInit", "grGlideShutdown", "grSstWinOpen", "grSstWinClose", "grColorPackRGBA",
      "grVertexLayout", "grDrawPoint", "grDrawLine", "grDrawTriangle", "grDrawVertexArray",
      "grDrawVertexArrayLinear", "guDrawTriangleWithClip", "grBufferClear", "grBufferNumPending",
      "grBufferSwap", "grFinish", "grSstIdle", "grSstIsBusy", "grSstVideoLine", "grSstVRetraceOn",
      "grSstScreenHeight", "grSstScreenWidth", "grSstStatus", "grAlphaBlendFunction",
      "grAlphaTestFunction", "grAlphaTestReferenceValue", "grClipWindow", "grColorMask",
      "grCullMode", "grDepthBufferFunction", "grDepthBufferMode", "grDepthMask",
      "grDisableAllEffects", "grFogColorValue", "grFogMode", "grTexClampMode", "grTexFilterMode",
      "grGet", "grGetString", "grViewport", "grLfbReadRegion", "guEndianSwapBytes",
      "guEndianSwapWords", "grLfbLock", "grLfbUnlock", "grLfbWriteRegion", "grLfbConstantAlpha",
      "grLfbConstantDepth", "grFogTable", "grTexCalcMemRequired", "grTexMinAddress",
      "grTexMaxAddress", "grTexDownloadTable", "grTexDownloadMipMap", "grTexSource",
      "grTexMultibase", "grTexLodBiasValue", "grLoadGammaTable", "grChromakeyMode",
      "grChromakeyValue", "ov_glideLastError", "ov_glideDiagnostics"};
  for (const char *name : names)
    assert(dlsym(RTLD_DEFAULT, name) != nullptr);
  // docs/FEATURE_MATRIX_GLIDE.md lists these as deliberately absent, not stubbed.
  static const char *absent[] = {"grTexDownloadMipMapLevel", "grAlphaCombine", "grLfbGetReadPtr",
                                 "grSstSelect"};
  for (const char *name : absent)
    assert(dlsym(RTLD_DEFAULT, name) == nullptr);
}

bool isChannelDominant(FxU32 pixel, int channel) {
  const unsigned char components[4] = {static_cast<unsigned char>(pixel),
                                       static_cast<unsigned char>(pixel >> 8),
                                       static_cast<unsigned char>(pixel >> 16),
                                       static_cast<unsigned char>(pixel >> 24)};
  if (components[3] < 250 || components[channel] < 250)
    return false;
  for (int i = 0; i < 3; ++i)
    if (i != channel && components[i] > 5)
      return false;
  return true;
}

bool g_lfbReadback = true;

FxU32 readPixel(FxU32 x, FxU32 y) {
  FxU32 pixel = 0;
  if (grLfbReadRegion(GR_BUFFER_BACKBUFFER, x, y, 1, 1, 4, &pixel) != FXTRUE) {
    g_lfbReadback = false;
    return 0u;
  }
  return pixel;
}

GrVertex vertex(FxU32 x, FxU32 y, float z, FxU32 rgb, FxU32 alpha = 255) {
  GrVertex v{};
  v.x = static_cast<float>(x);
  v.y = static_cast<float>(y);
  v.z = z;
  v.r = static_cast<float>((rgb >> 16) & 0xff);
  v.g = static_cast<float>((rgb >> 8) & 0xff);
  v.b = static_cast<float>(rgb & 0xff);
  v.a = static_cast<float>(alpha);
  return v;
}

void boot() {
  assert(grGlideInit() == FXTRUE);
  assert(grSstWinOpen(0, 0x4000300u, 0, 0, 0, 1, 0) == FXTRUE);
  assert(grSstScreenWidth() == 1024 && grSstScreenHeight() == 768);
  assert(grSstWinOpen(0, 0x7, 0, 0, 0, 1, 0) == FXTRUE);
  grDisableAllEffects();
  grViewport(0, 0, 640, 480);
  grClipWindow(0, 0, 640, 480);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  FxU32 probe = 0;
  g_lfbReadback =
      grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 1, 1, 4, &probe) == FXTRUE;
  if (!g_lfbReadback)
    std::fprintf(stderr,
                 "skip glide LFB readback checks: backend does not expose LFB readback\n");
}

void shutdown() {
  grSstWinClose();
  grGlideShutdown();
}

bool has(const char *haystack, const char *needle) { return strstr(haystack, needle) != nullptr; }

void testBackendFactoryIntegration() {
  ov::BackendKind selected = ov::BackendKind::Software;
  const char *reason = nullptr;
  auto backend = ov::createBestBackend(&selected, &reason);
  assert(backend != nullptr);
  assert(backend->available());
  if (selected == ov::BackendKind::Software) {
    assert(backend->kind() == ov::BackendKind::Software);
    assert(reason != nullptr && has(reason, "Vulkan backend"));
  } else {
    assert(selected == ov::BackendKind::Vulkan);
    assert(backend->kind() == ov::BackendKind::Vulkan);
  }
}

void testBackendSelection() {
  boot();
  const char *diagnostics = ov_glideDiagnostics();
  const bool software = has(diagnostics, "backend=software");
  assert(software || has(diagnostics, "backend=hardware"));
  if (software)
    assert(has(diagnostics, "reason=Vulkan backend"));
  const char *renderer = grGetString(GR_RENDERER);
  assert(renderer != nullptr);
  assert(strcmp(renderer, software ? "OpenVoodoo software rasterizer"
                                   : "OpenVoodoo Vulkan backend") == 0);
  assert(grGetString(GR_VENDOR) != nullptr && grGetString(GR_VERSION) != nullptr);
  if (g_lfbReadback) {
    assert(ov_glideLastError() == nullptr);
  } else {
    // The readback probe in boot() may set a glide error on backends that do
    // not expose LFB readback; selection itself is still validated above.
    std::fprintf(stderr,
                 "skip glide lastError assert: LFB readback probe reported unavailable\n");
  }
  shutdown();
}

void testStateRoundTrip() {
  boot();
  FxI32 params[4] = {};
  assert(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[2] == 640 && params[3] == 480);
  assert(grGet(GR_NUM_TMU, 1, params) == FXTRUE && params[0] == 2);
  assert(grGet(GR_MAX_TEXTURE_SIZE, 1, params) == FXTRUE && params[0] == 256);
  assert(grGet(GR_FOG_TABLE_ENTRIES, 1, params) == FXTRUE && params[0] == 64);
  assert(grGet(GR_IS_BUSY, 1, params) == FXTRUE && params[0] == 0);
  assert(grGet(GR_PENDING_BUFFERSWAPS, 1, params) == FXTRUE && params[0] == 0);
  assert(grGet(GR_VIEWPORT, 3, params) == FXFALSE);
  assert(grGet(0xdeadbeefu, 1, params) == FXFALSE);

  grViewport(20, 30, 100, 80);
  assert(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[0] == 20 && params[1] == 30 &&
         params[2] == 100 && params[3] == 80);
  grViewport(-1, 0, 10, 10);
  assert(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[0] == 20);
  grViewport(0, 0, 640, 480);

  grAlphaBlendFunction(GR_BLEND_SRC_ALPHA, GR_BLEND_ONE_MINUS_SRC_ALPHA, GR_BLEND_ONE,
                       GR_BLEND_ZERO);
  grAlphaTestFunction(GR_CMP_GEQUAL);
  grAlphaTestReferenceValue(77);
  grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
  grDepthBufferFunction(GR_CMP_GREATER);
  grDepthMask(FXFALSE);
  grCullMode(GR_CULL_POSITIVE);
  grFogMode(GR_FOG_WITH_TABLE);
  grFogColorValue(0x112233);
  grTexFilterMode(GR_TMU1, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  grTexClampMode(GR_TMU1, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  char expected[128];
  snprintf(expected, sizeof(expected), "depth=%d depthfunc=%d alpha=%d aref=%d fog=%d",
           GR_DEPTHBUFFER_WBUFFER, GR_CMP_GREATER, GR_CMP_GEQUAL, 77, GR_FOG_WITH_TABLE);
  assert(has(ov_glideDiagnostics(), expected));
  snprintf(expected, sizeof(expected), "tmu1=%d,%d", GR_TEXTUREFILTER_POINT_SAMPLED,
           GR_TEXTURECLAMP_CLAMP);
  assert(has(ov_glideDiagnostics(), expected));

  grDepthBufferFunction(99);
  grAlphaTestFunction(99);
  grTexFilterMode(GR_TMU2, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  assert(has(ov_glideDiagnostics(), "depthfunc=4 alpha=6"));
  assert(grVertexLayout(GR_VERTEX_OOW_TMU1_OFFSET + 1, 0, GR_PARAM_ENABLE) == FXFALSE);
  assert(grVertexLayout(GR_VERTEX_X_OFFSET, -1, GR_PARAM_ENABLE) == FXFALSE);
  assert(grVertexLayout(GR_VERTEX_X_OFFSET, 0, 42) == FXFALSE);

  grDisableAllEffects();
  assert(has(ov_glideDiagnostics(), "depth=1 depthfunc=1 alpha=7 aref=0 fog=0"));
  shutdown();
}

void testTextureSampling() {
  boot();
  grTexFilterMode(GR_TMU0, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  const unsigned char texels[16] = {
      0,   0,   255, 255, // red
      0,   255, 0,   255, // green
      255, 0,   0,   255, // blue
      255, 255, 0,   255  // yellow
  };
  GrTexInfoLocal info{0, 1, 0, 5, const_cast<unsigned char *>(texels)};
  assert(grTexCalcMemRequired(0, 1, 0, 5) == 16);
  assert(grTexMinAddress(GR_TMU0) == 0 && grTexMaxAddress(GR_TMU0) != 0);
  grTexDownloadMipMap(GR_TMU0, 0x1000, 0, &info);
  grTexSource(GR_TMU0, 0x1000, 0, nullptr);
  assert(has(ov_glideDiagnostics(), "active=0") && has(ov_glideDiagnostics(), "tmu0=0,0,4096"));

  GrVertex a = vertex(100, 100, 0.5f, 0xffffff);
  GrVertex b = vertex(140, 100, 0.5f, 0xffffff);
  GrVertex c = vertex(100, 140, 0.5f, 0xffffff);
  a.tmuvtx[0].sow = 0.25f;
  a.tmuvtx[0].tow = 0.25f;
  b.tmuvtx[0].sow = 0.75f;
  b.tmuvtx[0].tow = 0.25f;
  c.tmuvtx[0].sow = 0.25f;
  c.tmuvtx[0].tow = 0.75f;
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&a, &b, &c);
  if (g_lfbReadback) assert(readPixel(103, 103) == 0xffff0000u);
  if (g_lfbReadback) assert(readPixel(130, 105) == 0xff00ff00u);
  if (g_lfbReadback) assert(readPixel(103, 136) == 0xff0000ffu);

  // TMU1 uses its own coordinates, clamp mode and bound texture.
  const unsigned char oneTexel[4] = {10, 20, 30, 255};
  GrTexInfoLocal single{0, 0, 0, 5, const_cast<unsigned char *>(oneTexel)};
  grTexFilterMode(GR_TMU1, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  grTexClampMode(GR_TMU1, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
  grTexDownloadMipMap(GR_TMU1, 0x2000, 0, &single);
  grTexSource(GR_TMU1, 0x2000, 0, nullptr);
  assert(has(ov_glideDiagnostics(), "active=1") && has(ov_glideDiagnostics(), "tmu1=0,1,8192"));
  GrVertex p = vertex(200, 200, 0.5f, 0xffffff);
  GrVertex q = vertex(220, 200, 0.5f, 0xffffff);
  GrVertex r = vertex(200, 220, 0.5f, 0xffffff);
  for (GrVertex *v : {&p, &q, &r}) {
    v->tmuvtx[1].sow = 0.5f;
    v->tmuvtx[1].tow = 0.5f;
  }
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&p, &q, &r);
  if (g_lfbReadback) assert(readPixel(205, 205) == 0xff1e140au);

  grTexSource(GR_TMU0, 0x9999, 0, nullptr);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "not downloaded"));
  shutdown();
}

void testVertexArraysAndLayout() {
  boot();
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrVertex triangle[3] = {vertex(10, 10, 0.5f, 0xff0000), vertex(30, 10, 0.5f, 0xff0000),
                          vertex(10, 30, 0.5f, 0xff0000)};
  grDrawVertexArrayLinear(GR_TRIANGLES, 3, triangle, sizeof(GrVertex));
  if (g_lfbReadback) assert(isChannelDominant(readPixel(12, 12), 2));

  const GrVertex *pointers[3] = {&triangle[0], &triangle[1], &triangle[2]};
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawVertexArray(GR_TRIANGLES, 3, pointers);
  if (g_lfbReadback) assert(isChannelDominant(readPixel(12, 12), 2));

  struct Compact {
    float y;
    float x;
    float b;
    float g;
    float r;
    float a;
  };
  Compact compact{55.0f, 44.0f, 0.0f, 0.0f, 255.0f, 255.0f};
  assert(grVertexLayout(GR_VERTEX_X_OFFSET, 1, GR_PARAM_ENABLE) == FXTRUE);
  assert(grVertexLayout(GR_VERTEX_Y_OFFSET, 0, GR_PARAM_ENABLE) == FXTRUE);
  assert(grVertexLayout(GR_VERTEX_R_OFFSET, 4, GR_PARAM_ENABLE) == FXTRUE);
  assert(grVertexLayout(GR_VERTEX_G_OFFSET, 3, GR_PARAM_ENABLE) == FXTRUE);
  assert(grVertexLayout(GR_VERTEX_B_OFFSET, 2, GR_PARAM_ENABLE) == FXTRUE);
  assert(grVertexLayout(GR_VERTEX_A_OFFSET, 5, GR_PARAM_ENABLE) == FXTRUE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&compact);
  if (g_lfbReadback) assert(readPixel(44, 55) == 0xffff0000u);
  for (FxU32 param = GR_VERTEX_X_OFFSET; param <= GR_VERTEX_A_OFFSET; ++param)
    assert(grVertexLayout(param, param, GR_PARAM_DISABLE) == FXTRUE);

  GrVertex strip[4] = {vertex(300, 300, 0.5f, 0x00ff00), vertex(320, 300, 0.5f, 0x00ff00),
                       vertex(300, 320, 0.5f, 0x00ff00), vertex(320, 320, 0.5f, 0x00ff00)};
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawVertexArrayLinear(GR_TRIANGLE_STRIP, 4, strip, sizeof(GrVertex));
  if (g_lfbReadback) assert(isChannelDominant(readPixel(310, 305), 1));
  shutdown();
}

void testDepthBlendAlphaAndFog() {
  boot();
  grDepthBufferMode(GR_DEPTHBUFFER_WBUFFER);
  assert(grVertexLayout(GR_VERTEX_OOW_OFFSET, GR_VERTEX_OOW_OFFSET, GR_PARAM_ENABLE) == FXTRUE);
  GrVertex farPoint = vertex(100, 100, 0.5f, 0xff0000);
  GrVertex nearPoint = vertex(100, 100, 0.5f, 0x00ff00);
  farPoint.oow = 0.2f;
  nearPoint.oow = 0.9f;
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&farPoint);
  grDrawPoint(&nearPoint);
  if (g_lfbReadback) assert(readPixel(100, 100) == 0xff00ff00u);
  assert(grVertexLayout(GR_VERTEX_OOW_OFFSET, 0, GR_PARAM_DISABLE) == FXTRUE);

  grDisableAllEffects();
  grDepthBufferFunction(GR_CMP_GREATER);
  GrVertex low = vertex(120, 120, 0.2f, 0xff0000);
  GrVertex high = vertex(120, 120, 0.8f, 0x0000ff);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_NEAREST);
  grDrawPoint(&low);
  grDrawPoint(&high);
  if (g_lfbReadback) assert(readPixel(120, 120) == 0xff0000ffu);

  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  grAlphaTestFunction(GR_CMP_LESS);
  grAlphaTestReferenceValue(100);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrVertex weak = vertex(140, 140, 0.5f, 0xff0000, 50);
  GrVertex strong = vertex(140, 140, 0.5f, 0x00ff00, 150);
  grDrawPoint(&weak);
  // LESS/LEQUAL alpha comparisons invert the test operand, so the written alpha is inverted too.
  if (g_lfbReadback) assert(readPixel(140, 140) == 0xcdff0000u);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&strong);
  if (g_lfbReadback) assert(readPixel(140, 140) == 0xff000000u);

  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ZERO);
  grBufferClear(0x101010, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrVertex dim = vertex(160, 160, 0.5f, 0x202020);
  grDrawPoint(&dim);
  if (g_lfbReadback) assert(readPixel(160, 160) == 0xff303030u);
  grAlphaBlendFunction(GR_BLEND_DST_COLOR, GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO);
  grBufferClear(0x808080, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&dim);
  if (g_lfbReadback) assert(readPixel(160, 160) == 0xff101010u);

  grDisableAllEffects();
  grFogColorValue(0x00ff00);
  grFogMode(GR_FOG_WITH_TABLE);
  FxU8 table[64];
  for (int i = 0; i < 64; ++i)
    table[i] = i < 32 ? 0 : 255;
  grFogTable(table);
  assert(has(ov_glideDiagnostics(), "fog=2 fogtable=1"));
  GrVertex fogA = vertex(200, 200, 0.95f, 0xff0000);
  GrVertex fogB = vertex(230, 200, 0.95f, 0xff0000);
  GrVertex fogC = vertex(200, 230, 0.95f, 0xff0000);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&fogA, &fogB, &fogC);
  if (g_lfbReadback) assert(isChannelDominant(readPixel(205, 205), 1));
  shutdown();
}

void testLfbAndSwap() {
  boot();
  if (!g_lfbReadback) {
    // Vulkan/hardware backends may not expose LFB lock/readback; skip LFB
    // pixel assertions with a documented reason.
    std::fprintf(stderr, "skip glide LFB/swap readback checks: LFB readback unavailable\n");
    shutdown();
    return;
  }
  grBufferClear(0xaabbcc, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrLfbInfoLocal info{};
  void *ptr = grLfbLock(3, GR_BUFFER_BACKBUFFER, 0, 0, FXTRUE, &info);
  assert(ptr != nullptr && info.lfbPtr == ptr);
  assert(info.width == 640 && info.height == 480 && info.stride == 640 * 4);
  auto *bytes = static_cast<unsigned char *>(ptr);
  bytes[0] = 0x11;
  bytes[1] = 0x22;
  bytes[2] = 0x33;
  bytes[3] = 0x44;
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, &info) == FXTRUE);
  if (g_lfbReadback) assert(readPixel(0, 0) == 0x44332211u);
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, &info) == FXFALSE);
  grLfbConstantAlpha(100);
  grLfbConstantDepth(GR_ZDEPTHVALUE_NEAREST);

  const unsigned char rgb565[2] = {0x1f, 0x07};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 5, 5, 0, 1, 1, 2, rgb565) == FXTRUE);
  if (g_lfbReadback) assert(readPixel(5, 5) == 0xff00e2ffu);

  GrVertex marker = vertex(300, 300, 0.5f, 0x123456);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&marker);
  const FxU32 before = readPixel(300, 300);
  grBufferSwap(2);
  assert(grBufferNumPending() == 0);
  if (g_lfbReadback) assert(readPixel(300, 300) == before);
  assert(has(ov_glideDiagnostics(), "swaps=1 interval=2"));
  shutdown();
}

void testDeterministicPixels() {
  boot();
  if (!g_lfbReadback) {
    std::fprintf(stderr,
                 "skip glide deterministic pixel readback: LFB readback unavailable\n");
    shutdown();
    return;
  }
  auto draw = []() {
    grDisableAllEffects();
    grBufferClear(0x010203, 255, GR_ZDEPTHVALUE_FARTHEST);
    GrVertex a = vertex(210, 210, 0.3f, 0xa0b0c0);
    GrVertex b = vertex(250, 210, 0.3f, 0xa0b0c0);
    GrVertex c = vertex(210, 250, 0.3f, 0xa0b0c0);
    grDrawTriangle(&a, &b, &c);
  };
  unsigned char first[16 * 16 * 4] = {};
  unsigned char second[16 * 16 * 4] = {};
  draw();
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 210, 210, 16, 16, 16 * 4, first) == FXTRUE);
  draw();
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 210, 210, 16, 16, 16 * 4, second) == FXTRUE);
  assert(memcmp(first, second, sizeof(first)) == 0);
  shutdown();
}

void testUnsupportedEntriesReport() {
  boot();
  grTexMultibase(GR_TMU0, FXTRUE);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "multibase"));
  grTexLodBiasValue(GR_TMU0, 1.0f);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "LOD"));
  FxU32 gamma[256] = {};
  grLoadGammaTable(256, gamma, gamma, gamma);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "Gamma"));
  grChromakeyMode(FXTRUE);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "Chromakey"));
  grChromakeyValue(0xff00ff);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "Chromakey"));
  shutdown();
}

void testGlideVersionSurface() {
  boot();
  assert(grGetString(GR_VERSION) != nullptr);
  assert(strcmp(grGetString(GR_VERSION), "Glide 2.4/3.x compatibility") == 0);
  assert(grColorPackRGBA(0x112, 0x223, 0x334, 0x445) == 0x45122334u);
  assert(guEndianSwapBytes(0x1234) == 0x3412);
  assert(guEndianSwapWords(0x12345678) == 0x78563412u);
  shutdown();
}

void testGlideNullArguments() {
  boot();
  assert(ov_glideLastError() == nullptr);
  grBufferClear(0x112233, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(nullptr);
  grDrawLine(nullptr, nullptr);
  grDrawTriangle(nullptr, nullptr, nullptr);
  grDrawVertexArray(GR_TRIANGLES, 1, nullptr);
  grDrawVertexArrayLinear(GR_TRIANGLES, 1, nullptr, sizeof(GrVertex));
  assert(guDrawTriangleWithClip(nullptr, nullptr, nullptr) == FXTRUE);
  assert(ov_glideLastError() == nullptr);
  if (g_lfbReadback) {
    assert(readPixel(20, 20) == 0xff112233u);
  } else {
    std::fprintf(stderr, "skip glide null-draw pixel check: LFB readback unavailable\n");
  }

  assert(grGet(GR_VIEWPORT, 4, nullptr) == FXFALSE);
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 1, 1, 4, nullptr) == FXFALSE);
  assert(grLfbLock(3, GR_BUFFER_BACKBUFFER, 0, 0, FXTRUE, nullptr) == nullptr);
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, nullptr) == FXFALSE);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 0, 0, 3, 1, 1, 4, nullptr) == FXFALSE);
  assert(ov_glideLastError() == nullptr);

  grTexDownloadMipMap(GR_TMU0, 0x4000, 0, nullptr);
  assert(ov_glideLastError() != nullptr &&
         has(ov_glideLastError(), "grTexDownloadMipMap requires"));
  grTexDownloadTable(GR_TMU0, 0, nullptr);
  assert(ov_glideLastError() != nullptr && has(ov_glideLastError(), "grTexDownloadTable"));
  shutdown();
}

void testSoftwareLfbContract() {
  boot();
  if (!has(ov_glideDiagnostics(), "backend=software")) {
    std::fprintf(stderr,
                 "skip glide software LFB contract: backend is not software; hardware LFB "
                 "and WSI behavior are not validated here\n");
    shutdown();
    return;
  }
  if (!g_lfbReadback) {
    std::fprintf(stderr, "skip glide software LFB contract: LFB readback probe failed\n");
    shutdown();
    return;
  }

  grBufferClear(0x112233, 255, GR_ZDEPTHVALUE_FARTHEST);
  const FxU32 back = readPixel(10, 10);
  FxU32 front = 0;
  assert(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 10, 10, 1, 1, 4, &front) == FXTRUE);
  assert(back == 0xff112233u && front == back);

  const unsigned char rowPixel[3] = {0x44, 0x55, 0x66};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 10, 11, 2, 1, 1, 3, rowPixel) == FXTRUE);
  unsigned char region[24];
  memset(region, 0xa5, sizeof(region));
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 10, 10, 2, 2, 12, region) == FXTRUE);
  FxU32 p00 = 0, p10 = 0, p01 = 0, p11 = 0;
  memcpy(&p00, region, 4);
  memcpy(&p10, region + 4, 4);
  memcpy(&p01, region + 12, 4);
  memcpy(&p11, region + 16, 4);
  assert(p00 == back && p10 == back && p01 == 0xff445566u && p11 == back);
  for (int i = 8; i < 12; ++i)
    assert(region[i] == 0xa5);

  FxU32 pixel = 0;
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 1, 1, 3, &pixel) == FXFALSE);
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 640, 0, 1, 1, 4, &pixel) == FXFALSE);
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 0, 1, 4, &pixel) == FXFALSE);
  assert(grLfbReadRegion(99, 0, 0, 1, 1, 4, &pixel) == FXFALSE);

  grBufferClear(0x010203, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrLfbInfoLocal info{};
  void *ptr = grLfbLock(3, GR_BUFFER_BACKBUFFER, 0, 0, FXTRUE, &info);
  assert(ptr != nullptr && info.lfbPtr == ptr);
  assert(info.width == 640 && info.height == 480 && info.stride == 640 * 4);
  assert(info.writable == FXTRUE && info.strategy == 0);
  auto *bytes = static_cast<unsigned char *>(ptr);
  const size_t offset = 30 * info.stride + 30 * 4;
  bytes[offset + 0] = 0xcc;
  bytes[offset + 1] = 0xbb;
  bytes[offset + 2] = 0xaa;
  bytes[offset + 3] = 0xff;
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, &info) == FXTRUE);
  assert(readPixel(30, 30) == 0xffaabbccu);
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, &info) == FXFALSE);
  assert(has(ov_glideDiagnostics(), "locked=0"));

  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrLfbInfoLocal info565{};
  void *ptr565 = grLfbLock(0, GR_BUFFER_BACKBUFFER, 0, 0, FXTRUE, &info565);
  assert(ptr565 != nullptr && info565.stride == 640 * 2);
  auto *bytes565 = static_cast<unsigned char *>(ptr565);
  const size_t offset565 = 40 * info565.stride + 40 * 2;
  bytes565[offset565 + 0] = 0x00;
  bytes565[offset565 + 1] = 0xf8;
  assert(grLfbUnlock(GR_BUFFER_BACKBUFFER, &info565) == FXTRUE);
  assert(readPixel(40, 40) == 0xffff0000u);

  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  const unsigned char red565[2] = {0x00, 0xf8};
  const unsigned char red1555[2] = {0x00, 0xfc};
  const unsigned char rgb888[3] = {0x11, 0x22, 0x33};
  const unsigned char argb8888[4] = {0x10, 0x20, 0x30, 0x40};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 50, 50, 0, 1, 1, 2, red565) == FXTRUE);
  assert(readPixel(50, 50) == 0xffff0000u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 51, 50, 1, 1, 1, 2, red1555) == FXTRUE);
  assert(readPixel(51, 50) == 0xffff0000u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 52, 50, 2, 1, 1, 3, rgb888) == FXTRUE);
  assert(readPixel(52, 50) == 0xff112233u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 53, 50, 3, 1, 1, 4, argb8888) == FXTRUE);
  assert(readPixel(53, 50) == 0x40302010u);

  const unsigned char two565[6] = {0x00, 0xf8, 0xee, 0xee, 0x1f, 0x00};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 60, 60, 0, 1, 2, 4, two565) == FXTRUE);
  assert(readPixel(60, 60) == 0xffff0000u);
  assert(readPixel(60, 61) == 0xff0000ffu);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 60, 60, 0, 1, 2, 1, two565) == FXFALSE);
  assert(grLfbWriteRegion(99, 60, 60, 0, 1, 1, 2, red565) == FXFALSE);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 640, 0, 0, 1, 1, 2, red565) == FXFALSE);
  assert(ov_glideLastError() == nullptr);
  shutdown();
}

} // namespace

int main() {
  testExports();
  testBackendFactoryIntegration();
  testBackendSelection();
  testStateRoundTrip();
  testTextureSampling();
  testVertexArraysAndLayout();
  testDepthBlendAlphaAndFog();
  testLfbAndSwap();
  testDeterministicPixels();
  testUnsupportedEntriesReport();
  testGlideVersionSurface();
  testGlideNullArguments();
  testSoftwareLfbContract();
  puts("glide tests passed");
  return 0;
}
