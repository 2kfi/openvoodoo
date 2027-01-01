#include "ov/compat/glide_abi.h"
#include "ov/backend.h"
#include "test_loader.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <cstddef>
#include <cstdio>
#include <string.h>
#include <type_traits>

extern "C" {
const char *ov_glideLastError(void);
const char *ov_glideDiagnostics(void);
}

namespace {

// SDK-derived literal values: Glide 2.x cvg glide.h / 3dfx.h (sezero/glide).
static_assert(FXTRUE == 1, "3dfx.h FXTRUE");
static_assert(FXFALSE == 0, "3dfx.h FXFALSE");
static_assert(GR_ZDEPTHVALUE_NEAREST == 0xFFFF, "Glide 2.x GR_ZDEPTHVALUE_NEAREST");
static_assert(GR_ZDEPTHVALUE_FARTHEST == 0x0000, "Glide 2.x GR_ZDEPTHVALUE_FARTHEST");
static_assert(GR_BUFFER_FRONTBUFFER == 0x0, "Glide 2.x GR_BUFFER_FRONTBUFFER");
static_assert(GR_BUFFER_BACKBUFFER == 0x1, "Glide 2.x GR_BUFFER_BACKBUFFER");
static_assert(GR_LFBWRITEMODE_565 == 0x0, "Glide 2.x GR_LFBWRITEMODE_565");
static_assert(GR_LFBWRITEMODE_8888 == 0x5, "Glide 2.x GR_LFBWRITEMODE_8888");
static_assert(GR_ORIGIN_UPPER_LEFT == 0x0, "Glide 2.x GR_ORIGIN_UPPER_LEFT");
static_assert(GR_LFB_SRC_FMT_565 == 0x00, "Glide 2.x GR_LFB_SRC_FMT_565");
static_assert(GR_LFB_SRC_FMT_888 == 0x04, "Glide 2.x GR_LFB_SRC_FMT_888");
static_assert(GR_LFB_SRC_FMT_8888 == 0x05, "Glide 2.x GR_LFB_SRC_FMT_8888");
static_assert(GR_PARAM_XY == 0x01 && GR_PARAM_Z == 0x02 && GR_PARAM_W == 0x03, "Glide 2.x GR_PARAM");
static_assert(GR_PARAM_A == 0x10 && GR_PARAM_RGB == 0x20 && GR_PARAM_ST0 == 0x40, "Glide 2.x GR_PARAM");
static_assert(GR_PARAM_DISABLE == 0x00 && GR_PARAM_ENABLE == 0x01, "Glide 2.x GR_PARAM mode");


// Glide 2.x ABI signatures (sezero/glide glide2x/cvg/glide/src/glide.h, glideutl.h).
static_assert(std::is_same<decltype(&grGlideInit), void (FX_CALL *)(void)>::value, "grGlideInit void (2.x/3.x)");
static_assert(std::is_same<decltype(&grGlideShutdown), void (FX_CALL *)(void)>::value, "grGlideShutdown void");
static_assert(std::is_same<decltype(&grSstWinOpen),
                           FxBool (FX_CALL *)(FxU32, FxU32, FxU32, FxU32, FxU32, int, int)>::value,
              "grSstWinOpen FxBool (2.x)");
static_assert(std::is_same<decltype(&grSstWinClose), void (FX_CALL *)(void)>::value, "grSstWinClose void (2.x)");
static_assert(std::is_same<decltype(&grColorPackRGBA), FxU32 (FX_CALL *)(FxU32, FxU32, FxU32, FxU32)>::value,
              "grColorPackRGBA");
static_assert(std::is_same<decltype(&grVertexLayout), void (FX_CALL *)(FxU32, FxI32, FxU32)>::value,
              "grVertexLayout void(FxU32,FxI32,FxU32) (2.x GLIDE3)");
static_assert(std::is_same<decltype(&grDrawPoint), void (FX_CALL *)(const void *)>::value, "grDrawPoint");
static_assert(std::is_same<decltype(&grDrawLine), void (FX_CALL *)(const void *, const void *)>::value, "grDrawLine");
static_assert(std::is_same<decltype(&grDrawTriangle),
                           void (FX_CALL *)(const void *, const void *, const void *)>::value,
              "grDrawTriangle");
static_assert(std::is_same<decltype(&grDrawVertexArray), void (FX_CALL *)(FxU32, FxU32, void *)>::value,
              "grDrawVertexArray");
static_assert(std::is_same<decltype(&grDrawVertexArrayLinear),
                           void (FX_CALL *)(FxU32, FxU32, void *, FxU32)>::value,
              "grDrawVertexArrayLinear (2.x name)");
static_assert(std::is_same<decltype(&guDrawTriangleWithClip),
                           void (FX_CALL *)(const void *, const void *, const void *)>::value,
              "guDrawTriangleWithClip void (2.x glideutl)");
static_assert(std::is_same<decltype(&grBufferClear), void (FX_CALL *)(GrColor_t, GrAlpha_t, FxU16)>::value,
              "grBufferClear FxU16 depth (2.x)");
static_assert(std::is_same<decltype(&grBufferNumPending), int (FX_CALL *)(void)>::value, "grBufferNumPending");
static_assert(std::is_same<decltype(&grBufferSwap), void (FX_CALL *)(int)>::value, "grBufferSwap int (2.x)");
static_assert(std::is_same<decltype(&grFinish), void (FX_CALL *)(void)>::value, "grFinish");
static_assert(std::is_same<decltype(&grSstIdle), void (FX_CALL *)(void)>::value, "grSstIdle");
static_assert(std::is_same<decltype(&grSstIsBusy), FxBool (FX_CALL *)(void)>::value, "grSstIsBusy");
static_assert(std::is_same<decltype(&grSstVideoLine), FxU32 (FX_CALL *)(void)>::value, "grSstVideoLine");
static_assert(std::is_same<decltype(&grSstVRetraceOn), FxBool (FX_CALL *)(void)>::value, "grSstVRetraceOn");
static_assert(std::is_same<decltype(&grSstScreenHeight), FxU32 (FX_CALL *)(void)>::value, "grSstScreenHeight");
static_assert(std::is_same<decltype(&grSstScreenWidth), FxU32 (FX_CALL *)(void)>::value, "grSstScreenWidth");
static_assert(std::is_same<decltype(&grSstStatus), FxU32 (FX_CALL *)(void)>::value, "grSstStatus");
static_assert(std::is_same<decltype(&grAlphaBlendFunction),
                           void (FX_CALL *)(GrAlphaBlendFnc_t, GrAlphaBlendFnc_t, GrAlphaBlendFnc_t,
                                    GrAlphaBlendFnc_t)>::value,
              "grAlphaBlendFunction");
static_assert(std::is_same<decltype(&grAlphaTestFunction), void (FX_CALL *)(GrCmpFnc_t)>::value, "grAlphaTestFunction");
static_assert(std::is_same<decltype(&grAlphaTestReferenceValue), void (FX_CALL *)(GrAlpha_t)>::value, "grAlphaTestReferenceValue");
static_assert(std::is_same<decltype(&grClipWindow), void (FX_CALL *)(FxU32, FxU32, FxU32, FxU32)>::value, "grClipWindow");
static_assert(std::is_same<decltype(&grColorMask), void (FX_CALL *)(FxBool, FxBool)>::value, "grColorMask");
static_assert(std::is_same<decltype(&grCullMode), void (FX_CALL *)(GrCullMode_t)>::value, "grCullMode");
static_assert(std::is_same<decltype(&grDepthBufferFunction), void (FX_CALL *)(GrCmpFnc_t)>::value, "grDepthBufferFunction");
static_assert(std::is_same<decltype(&grDepthBufferMode), void (FX_CALL *)(GrDepthBufferMode_t)>::value, "grDepthBufferMode");
static_assert(std::is_same<decltype(&grDepthMask), void (FX_CALL *)(FxBool)>::value, "grDepthMask");
static_assert(std::is_same<decltype(&grDisableAllEffects), void (FX_CALL *)(void)>::value, "grDisableAllEffects");
static_assert(std::is_same<decltype(&grFogColorValue), void (FX_CALL *)(GrColor_t)>::value, "grFogColorValue");
static_assert(std::is_same<decltype(&grFogMode), void (FX_CALL *)(GrFogMode_t)>::value, "grFogMode");
static_assert(std::is_same<decltype(&grTexClampMode),
                           void (FX_CALL *)(GrChipID_t, GrTextureClampMode_t, GrTextureClampMode_t)>::value,
              "grTexClampMode");
static_assert(std::is_same<decltype(&grTexFilterMode),
                           void (FX_CALL *)(GrChipID_t, GrTextureFilterMode_t, GrTextureFilterMode_t)>::value,
              "grTexFilterMode");
static_assert(std::is_same<decltype(&grGet), FxBool (FX_CALL *)(FxU32, FxU32, FxI32 *)>::value, "grGet FxBool (2.x)");
static_assert(std::is_same<decltype(&grGetString), const char *(FX_CALL *)(FxU32)>::value, "grGetString");
static_assert(std::is_same<decltype(&grViewport), void (FX_CALL *)(FxI32, FxI32, FxI32, FxI32)>::value, "grViewport");
static_assert(std::is_same<decltype(&grLfbReadRegion),
                           FxBool (FX_CALL *)(GrBuffer_t, FxU32, FxU32, FxU32, FxU32, FxU32, void *)>::value,
              "grLfbReadRegion");
static_assert(std::is_same<decltype(&guEndianSwapBytes), FxU16 (FX_CALL *)(FxU16)>::value, "guEndianSwapBytes");
static_assert(std::is_same<decltype(&guEndianSwapWords), FxU32 (FX_CALL *)(FxU32)>::value, "guEndianSwapWords");
static_assert(std::is_same<decltype(&grLfbLock),
                           FxBool (FX_CALL *)(GrLock_t, GrBuffer_t, GrLfbWriteMode_t, GrOriginLocation_t, FxBool, GrLfbInfo_t *)>::value,
              "grLfbLock (2.x)");
static_assert(std::is_same<decltype(&grLfbUnlock), FxBool (FX_CALL *)(GrLock_t, GrBuffer_t)>::value,
              "grLfbUnlock (2.x)");
static_assert(std::is_same<decltype(&grLfbWriteRegion),
                           FxBool (FX_CALL *)(GrBuffer_t, FxU32, FxU32, GrLfbSrcFmt_t, FxU32, FxU32, FxI32, void *)>::value,
              "grLfbWriteRegion (2.x)");
static_assert(std::is_same<decltype(&grLfbConstantAlpha), void (FX_CALL *)(GrAlpha_t)>::value, "grLfbConstantAlpha");
static_assert(std::is_same<decltype(&grLfbConstantDepth), void (FX_CALL *)(FxU16)>::value, "grLfbConstantDepth");
static_assert(std::is_same<decltype(&grFogTable), void (FX_CALL *)(const GrFog_t *)>::value, "grFogTable");
static_assert(std::is_same<decltype(&grTexCalcMemRequired),
                           FxU32 (FX_CALL *)(GrLOD_t, GrLOD_t, GrAspectRatio_t, GrTextureFormat_t)>::value,
              "grTexCalcMemRequired (2.x)");
static_assert(std::is_same<decltype(&grTexMinAddress), FxU32 (FX_CALL *)(GrChipID_t)>::value, "grTexMinAddress");
static_assert(std::is_same<decltype(&grTexMaxAddress), FxU32 (FX_CALL *)(GrChipID_t)>::value, "grTexMaxAddress");
static_assert(std::is_same<decltype(&grTexDownloadTable), void (FX_CALL *)(GrChipID_t, GrTexTable_t, void *)>::value,
              "grTexDownloadTable (2.x)");
static_assert(std::is_same<decltype(&grTexDownloadMipMap),
                           void (FX_CALL *)(GrChipID_t, FxU32, FxU32, GrTexInfo *)>::value,
              "grTexDownloadMipMap (2.x)");
static_assert(std::is_same<decltype(&grTexSource),
                           void (FX_CALL *)(GrChipID_t, FxU32, FxU32, GrTexInfo *)>::value,
              "grTexSource (2.x)");
static_assert(std::is_same<decltype(&grTexMultibase), void (FX_CALL *)(GrChipID_t, FxBool)>::value, "grTexMultibase");
static_assert(std::is_same<decltype(&grTexLodBiasValue), void (FX_CALL *)(GrChipID_t, float)>::value, "grTexLodBiasValue");
static_assert(std::is_same<decltype(&grLoadGammaTable),
                           void (FX_CALL *)(FxU32, FxU32 *, FxU32 *, FxU32 *)>::value,
              "grLoadGammaTable");
static_assert(std::is_same<decltype(&grChromakeyMode), void (FX_CALL *)(GrChromakeyMode_t)>::value, "grChromakeyMode");
static_assert(std::is_same<decltype(&grChromakeyValue), void (FX_CALL *)(GrColor_t)>::value, "grChromakeyValue");
static_assert(std::is_same<decltype(&ov_glideLastError), const char *(*)()>::value, "ov_glideLastError");
static_assert(std::is_same<decltype(&ov_glideDiagnostics), const char *(*)()>::value, "ov_glideDiagnostics");

// Glide 2.x GrVertex: 15 floats, tmuvtx[2] at offset 36, sizeof 60.
static_assert(sizeof(GrVertex) == 60, "2.x GrVertex sizeof");
static_assert(offsetof(GrVertex, x) == 0 && offsetof(GrVertex, y) == 4 && offsetof(GrVertex, z) == 8,
              "2.x GrVertex xyz offsets");
static_assert(offsetof(GrVertex, r) == 12 && offsetof(GrVertex, g) == 16 && offsetof(GrVertex, b) == 20,
              "2.x GrVertex rgb offsets");
static_assert(offsetof(GrVertex, ooz) == 24 && offsetof(GrVertex, a) == 28 && offsetof(GrVertex, oow) == 32,
              "2.x GrVertex ooz/a/oow offsets");
static_assert(offsetof(GrVertex, tmuvtx) == 36, "2.x GrVertex tmuvtx offset");
static_assert(sizeof(GrTmuVertex) == 12, "2.x GrTmuVertex sizeof");

// Glide 2.x GrTexInfo: {GrLOD_t smallLod; GrLOD_t largeLod; GrAspectRatio_t aspectRatio;
// GrTextureFormat_t format; void *data;} => 4+4+4+4 + pad + 8 = 24 bytes on x64, data@16.
static_assert(offsetof(GrTexInfo, smallLod) == 0, "2.x GrTexInfo.smallLod");
static_assert(offsetof(GrTexInfo, largeLod) == 4, "2.x GrTexInfo.largeLod");
static_assert(offsetof(GrTexInfo, aspectRatio) == 8, "2.x GrTexInfo.aspectRatio");
static_assert(offsetof(GrTexInfo, format) == 12, "2.x GrTexInfo.format");
static_assert(offsetof(GrTexInfo, data) == 16, "2.x GrTexInfo.data offset");
static_assert(sizeof(GrTexInfo) == (sizeof(void *) == 8 ? 24u : 20u), "2.x GrTexInfo sizeof");

// Glide 2.x GrLfbInfo_t: {int size; void *lfbPtr; FxU32 strideInBytes;
// GrLfbWriteMode_t writeMode; GrOriginLocation_t origin;} => ptr@8, sizeof 32 on x64.
static_assert(offsetof(GrLfbInfo_t, size) == 0, "2.x GrLfbInfo_t.size");
static_assert(offsetof(GrLfbInfo_t, lfbPtr) == (sizeof(void *) == 8 ? 8u : 4u), "2.x GrLfbInfo_t.lfbPtr");
static_assert(offsetof(GrLfbInfo_t, strideInBytes) == (sizeof(void *) == 8 ? 16u : 8u), "2.x GrLfbInfo_t.strideInBytes");
static_assert(offsetof(GrLfbInfo_t, writeMode) == (sizeof(void *) == 8 ? 20u : 12u), "2.x GrLfbInfo_t.writeMode");
static_assert(offsetof(GrLfbInfo_t, origin) == (sizeof(void *) == 8 ? 24u : 16u), "2.x GrLfbInfo_t.origin");
static_assert(sizeof(GrLfbInfo_t) == (sizeof(void *) == 8 ? 32u : 20u), "2.x GrLfbInfo_t sizeof");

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
  for (const char *name : names) {
    if (!ovtest::hasExport(name)) {
      std::fprintf(stderr, "Missing expected OpenVoodoo export: %s\n", name);
      assert(false);
    }
  }
  // docs/FEATURE_MATRIX_GLIDE.md lists these as deliberately absent, not stubbed.
  static const char *absent[] = {"grTexDownloadMipMapLevel", "grAlphaCombine", "grLfbGetReadPtr",
                                 "grSstSelect"};
  for (const char *name : absent)
    assert(!ovtest::hasExport(name));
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
  grGlideInit();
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

void assertOnlyReadbackProbeError() {
  if (g_lfbReadback)
    assert(ov_glideLastError() == nullptr);
  else
    assert(ov_glideLastError() != nullptr &&
           has(ov_glideLastError(), "hardware back buffer is not CPU readable"));
}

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
  grColorMask(FXFALSE, FXTRUE);
  grColorMask(FXTRUE, FXTRUE);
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
  grVertexLayout(GR_VERTEX_OOW_TMU1_OFFSET + 1, 0, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_X_OFFSET, -1, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_X_OFFSET, 0, 42);
  // Invalid layout calls are ignored (2.x void API); valid state remains unchanged.
  assert(has(ov_glideDiagnostics(), "depthfunc=4 alpha=6"));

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
  GrTexInfo info{};
  info.smallLod = 0; info.largeLod = 1; info.aspectRatio = 0; info.format = 5; // 2x2, 1:1, ARGB8888 internal encoding
  info.data = const_cast<unsigned char *>(texels);
  assert(grTexCalcMemRequired(0, 1, 0, 5) == 20); /* lod1:2x2 + lod0:1x1, 4 bytes/texel */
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
  GrTexInfo single{};
  single.smallLod = 0; single.largeLod = 0; single.aspectRatio = 0; single.format = 5;
  single.data = const_cast<unsigned char *>(oneTexel);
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
  grVertexLayout(GR_VERTEX_X_OFFSET, 1, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_Y_OFFSET, 0, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_R_OFFSET, 4, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_G_OFFSET, 3, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_B_OFFSET, 2, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_A_OFFSET, 5, GR_PARAM_ENABLE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&compact);
  if (g_lfbReadback) assert(readPixel(44, 55) == 0xffff0000u);
  for (FxU32 param = GR_VERTEX_X_OFFSET; param <= GR_VERTEX_A_OFFSET; ++param)
    grVertexLayout(param, param, GR_PARAM_DISABLE);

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
  grVertexLayout(GR_VERTEX_OOW_OFFSET, GR_VERTEX_OOW_OFFSET, GR_PARAM_ENABLE);
  GrVertex farPoint = vertex(100, 100, 0.5f, 0xff0000);
  GrVertex nearPoint = vertex(100, 100, 0.5f, 0x00ff00);
  farPoint.oow = 0.2f;
  nearPoint.oow = 0.9f;
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&farPoint);
  grDrawPoint(&nearPoint);
  if (g_lfbReadback) assert(readPixel(100, 100) == 0xff00ff00u);
  grVertexLayout(GR_VERTEX_OOW_OFFSET, 0, GR_PARAM_DISABLE);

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
  GrLfbInfo_t info{};
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info) == FXTRUE);
  assert(info.size == static_cast<int>(sizeof(GrLfbInfo_t)));
  assert(info.lfbPtr != nullptr);
  assert(info.strideInBytes == 640 * 4);
  assert(info.writeMode == GR_LFBWRITEMODE_8888);
  assert(info.origin == GR_ORIGIN_UPPER_LEFT);
  // double-lock must fail without clobbering active lock state
  GrLfbInfo_t info2{};
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info2) == FXFALSE);
  // unsupported write mode must be rejected
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXTRUE);
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, static_cast<GrLfbWriteMode_t>(99),
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info) == FXFALSE);
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info) == FXTRUE);
  auto *bytes = static_cast<unsigned char *>(info.lfbPtr);
  bytes[0] = 0x11;
  bytes[1] = 0x22;
  bytes[2] = 0x33;
  bytes[3] = 0x44;
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXTRUE);
  if (g_lfbReadback) assert(readPixel(0, 0) == 0x44332211u);
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXFALSE);
  grLfbConstantAlpha(100);
  grLfbConstantDepth(GR_ZDEPTHVALUE_NEAREST);

  unsigned char rgb565[2] = {0x1f, 0x07};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 5, 5, GR_LFB_SRC_FMT_565, 1, 1, 2, rgb565) == FXTRUE);
  if (g_lfbReadback) assert(readPixel(5, 5) == 0xff00e2ffu);

  GrVertex marker = vertex(300, 300, 0.5f, 0x123456);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&marker);
  const FxU32 before = readPixel(300, 300);
  grBufferSwap(2);
  assert(grBufferNumPending() == 0);
  if (g_lfbReadback) assert(readPixel(300, 300) == before);
  assert(has(ov_glideDiagnostics(), "swaps=1 interval=2"));

  // WinClose must invalidate active LFB lock (no stale unlock after close).
  GrLfbInfo_t lockInfo{};
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &lockInfo) == FXTRUE);
  grSstWinClose();
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXFALSE);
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
  assert(strcmp(grGetString(GR_VERSION), "Glide 2.x compatibility") == 0);
  assert(grColorPackRGBA(0x112, 0x223, 0x334, 0x445) == 0x45122334u);
  assert(guEndianSwapBytes(0x1234) == 0x3412);
  assert(guEndianSwapWords(0x12345678) == 0x78563412u);
  shutdown();
}

void testGlideNullArguments() {
  boot();
  assertOnlyReadbackProbeError();
  grBufferClear(0x112233, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(nullptr);
  grDrawLine(nullptr, nullptr);
  grDrawTriangle(nullptr, nullptr, nullptr);
  grDrawVertexArray(GR_TRIANGLES, 1, nullptr);
  grDrawVertexArrayLinear(GR_TRIANGLES, 1, nullptr, sizeof(GrVertex));
  guDrawTriangleWithClip(nullptr, nullptr, nullptr);
  assertOnlyReadbackProbeError();
  if (g_lfbReadback) {
    assert(readPixel(20, 20) == 0xff112233u);
  } else {
    std::fprintf(stderr, "skip glide null-draw pixel check: LFB readback unavailable\n");
  }

  assert(grGet(GR_VIEWPORT, 4, nullptr) == FXFALSE);
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 1, 1, 4, nullptr) == FXFALSE);
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                    GR_ORIGIN_UPPER_LEFT, FXTRUE, nullptr) == FXFALSE);
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXFALSE);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 0, 0, GR_LFB_SRC_FMT_8888, 1, 1, 4, nullptr) == FXFALSE);
  {
    unsigned char dummy[4] = {0,0,0,0};
    assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 0, 0, (GrLfbSrcFmt_t)99, 1, 1, 4, dummy) == FXFALSE);
  }
  assertOnlyReadbackProbeError();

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

  unsigned char rowPixel[3] = {0x44, 0x55, 0x66};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 10, 11, GR_LFB_SRC_FMT_888, 1, 1, 3, rowPixel) == FXTRUE);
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

  {
    grBufferClear(0x112233, 255, GR_ZDEPTHVALUE_FARTHEST);
    unsigned char fullRow[640 * 4];
    assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, 0, 0, 640, 1, 640 * 4, fullRow) == FXTRUE);
    FxU32 fullPixel = 0;
    memcpy(&fullPixel, fullRow, 4);
    assert(fullPixel == 0xff112233u);
  }

  grBufferClear(0x010203, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrLfbInfo_t info{};
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_8888,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info) == FXTRUE);
  assert(info.lfbPtr != nullptr);
  assert(info.strideInBytes == 640 * 4);
  assert(info.size == static_cast<int>(sizeof(GrLfbInfo_t)));
  auto *bytes = static_cast<unsigned char *>(info.lfbPtr);
  const size_t offset = 30 * info.strideInBytes + 30 * 4;
  bytes[offset + 0] = 0xcc;
  bytes[offset + 1] = 0xbb;
  bytes[offset + 2] = 0xaa;
  bytes[offset + 3] = 0xff;
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXTRUE);
  assert(readPixel(30, 30) == 0xffaabbccu);
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXFALSE);
  assert(has(ov_glideDiagnostics(), "locked=0"));

  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  GrLfbInfo_t info565{};
  assert(grLfbLock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER, GR_LFBWRITEMODE_565,
                   GR_ORIGIN_UPPER_LEFT, FXTRUE, &info565) == FXTRUE);
  assert(info565.lfbPtr != nullptr && info565.strideInBytes == 640 * 2);
  auto *bytes565 = static_cast<unsigned char *>(info565.lfbPtr);
  const size_t offset565 = 40 * info565.strideInBytes + 40 * 2;
  bytes565[offset565 + 0] = 0x00;
  bytes565[offset565 + 1] = 0xf8;
  assert(grLfbUnlock(GR_LFB_WRITE_ONLY, GR_BUFFER_BACKBUFFER) == FXTRUE);
  assert(readPixel(40, 40) == 0xffff0000u);

  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  unsigned char red565[2] = {0x00, 0xf8};
  unsigned char red1555[2] = {0x00, 0xfc};
  unsigned char rgb888[3] = {0x11, 0x22, 0x33};
  unsigned char argb8888[4] = {0x10, 0x20, 0x30, 0x40};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 50, 50, GR_LFB_SRC_FMT_565, 1, 1, 2, red565) == FXTRUE);
  assert(readPixel(50, 50) == 0xffff0000u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 51, 50, GR_LFB_SRC_FMT_1555, 1, 1, 2, red1555) == FXTRUE);
  assert(readPixel(51, 50) == 0xffff0000u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 52, 50, GR_LFB_SRC_FMT_888, 1, 1, 3, rgb888) == FXTRUE);
  assert(readPixel(52, 50) == 0xff112233u);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 53, 50, GR_LFB_SRC_FMT_8888, 1, 1, 4, argb8888) == FXTRUE);
  assert(readPixel(53, 50) == 0x40302010u);

  unsigned char two565[6] = {0x00, 0xf8, 0xee, 0xee, 0x1f, 0x00};
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 60, 60, GR_LFB_SRC_FMT_565, 1, 2, 4, two565) == FXTRUE);
  assert(readPixel(60, 60) == 0xffff0000u);
  assert(readPixel(60, 61) == 0xff0000ffu);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 60, 60, GR_LFB_SRC_FMT_565, 1, 2, 1, two565) == FXFALSE);
  assert(grLfbWriteRegion(static_cast<GrBuffer_t>(99), 60, 60, GR_LFB_SRC_FMT_565, 1, 1, 2, red565) == FXFALSE);
  assert(grLfbWriteRegion(GR_BUFFER_BACKBUFFER, 640, 0, GR_LFB_SRC_FMT_565, 1, 1, 2, red565) == FXFALSE);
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
