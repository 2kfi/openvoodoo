#include "ov/compat/d3d_abi.h"
#include "ov/input_opengl.h"

#include <algorithm>
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace ov;
using namespace ov::input;

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

std::vector<std::string> gLog;
u32 gError = gl::kNoError;
u32 gNextTexture = 1;
u32 gMatrixMode = 0;
float gProjectionMatrix[16] = {};
float gModelViewMatrix[16] = {};
Color gReadPixelsBottom{255, 0, 0, 255};
Color gReadPixelsTop{0, 255, 0, 255};

struct TexImageRecord {
  int width = 0;
  int height = 0;
  u32 format = 0;
  u32 type = 0;
  std::vector<u8> bytes;
};
TexImageRecord gLastTexImage;

void logf(const char *format, ...) {
  char buffer[256];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  gLog.emplace_back(buffer);
}

bool logged(const char *entry) {
  return std::find(gLog.begin(), gLog.end(), entry) != gLog.end();
}

int indexOf(const char *entry) {
  for (size_t i = 0; i < gLog.size(); ++i)
    if (gLog[i] == entry)
      return static_cast<int>(i);
  return -1;
}

void reset() {
  gLog.clear();
  gError = gl::kNoError;
  gNextTexture = 1;
  gMatrixMode = 0;
  std::memset(gProjectionMatrix, 0, sizeof(gProjectionMatrix));
  std::memset(gModelViewMatrix, 0, sizeof(gModelViewMatrix));
  gLastTexImage = TexImageRecord{};
}

void OV_STDCALL fakeEnable(u32 cap) { logf("enable(0x%04x)", cap); }
void OV_STDCALL fakeDisable(u32 cap) { logf("disable(0x%04x)", cap); }
void OV_STDCALL fakeViewport(i32 x, i32 y, i32 w, i32 h) {
  logf("viewport(%d,%d,%d,%d)", x, y, w, h);
}
void OV_STDCALL fakeScissor(i32 x, i32 y, i32 w, i32 h) {
  logf("scissor(%d,%d,%d,%d)", x, y, w, h);
}
void OV_STDCALL fakeCullFace(u32 mode) { logf("cullFace(0x%04x)", mode); }
void OV_STDCALL fakeFrontFace(u32 mode) { logf("frontFace(0x%04x)", mode); }
void OV_STDCALL fakeMatrixMode(u32 mode) {
  gMatrixMode = mode;
  logf("matrixMode(0x%04x)", mode);
}
void OV_STDCALL fakeLoadMatrixf(const float *m) {
  logf("loadMatrixf(%.3f,%.3f,%.3f,%.3f)", m[0], m[1], m[2], m[3]);
  if (gMatrixMode == gl::kProjection)
    std::memcpy(gProjectionMatrix, m, sizeof(gProjectionMatrix));
  else if (gMatrixMode == gl::kModelView)
    std::memcpy(gModelViewMatrix, m, sizeof(gModelViewMatrix));
}
void OV_STDCALL fakeDepthFunc(u32 func) { logf("depthFunc(0x%04x)", func); }
void OV_STDCALL fakeDepthMask(u8 mask) { logf("depthMask(%u)", mask); }
void OV_STDCALL fakeBlendFunc(u32 src, u32 dst) { logf("blendFunc(0x%04x,0x%04x)", src, dst); }
void OV_STDCALL fakeAlphaFunc(u32 func, float ref) { logf("alphaFunc(0x%04x,%.3f)", func, ref); }
void OV_STDCALL fakeShadeModel(u32 mode) { logf("shadeModel(0x%04x)", mode); }
void OV_STDCALL fakeFogi(u32 pname, i32 value) {
  logf("fogi(0x%04x,0x%04x)", pname, static_cast<unsigned>(value));
}
void OV_STDCALL fakeFogf(u32 pname, float value) { logf("fogf(0x%04x,%.3f)", pname, value); }
void OV_STDCALL fakeFogfv(u32 pname, const float *value) {
  logf("fogfv(0x%04x,%.3f,%.3f,%.3f,%.3f)", pname, value[0], value[1], value[2], value[3]);
}
void OV_STDCALL fakeGenTextures(i32 count, u32 *names) {
  for (i32 i = 0; i < count; ++i)
    names[i] = gNextTexture++;
  logf("genTextures(%d)", count);
}
void OV_STDCALL fakeDeleteTextures(i32 count, const u32 *names) {
  logf("deleteTextures(%d,%u)", count, names[0]);
}
void OV_STDCALL fakeBindTexture(u32 target, u32 name) {
  logf("bindTexture(0x%04x,%u)", target, name);
}
void OV_STDCALL fakeTexImage2D(u32 target, i32 level, i32 internal, i32 width, i32 height,
                               i32 border, u32 format, u32 type, const void *pixels) {
  logf("texImage2D(%d,%d,0x%04x,0x%04x)", width, height, internal, format);
  (void)target;
  (void)level;
  (void)border;
  gLastTexImage.width = width;
  gLastTexImage.height = height;
  gLastTexImage.format = format;
  gLastTexImage.type = type;
  const auto *bytes = static_cast<const u8 *>(pixels);
  gLastTexImage.bytes.assign(bytes, bytes + static_cast<size_t>(width) * height * 4);
}
void OV_STDCALL fakeTexSubImage2D(u32, i32, i32, i32, i32, i32, u32, u32, const void *) {
  logf("texSubImage2D");
}
void OV_STDCALL fakeTexParameteri(u32 target, u32 pname, i32 value) {
  logf("texParameteri(0x%04x,0x%04x,%d)", target, pname, value);
}
void OV_STDCALL fakePixelStorei(u32 pname, i32 value) {
  logf("pixelStorei(0x%04x,%d)", pname, value);
}
void OV_STDCALL fakeBegin(u32 mode) { logf("begin(0x%04x)", mode); }
void OV_STDCALL fakeEnd() { logf("end()"); }
void OV_STDCALL fakeVertex4f(float x, float y, float z, float w) {
  logf("vertex4f(%.3f,%.3f,%.3f,%.3f)", x, y, z, w);
}
void OV_STDCALL fakeNormal3f(float x, float y, float z) {
  logf("normal3f(%.3f,%.3f,%.3f)", x, y, z);
}
void OV_STDCALL fakeColor4ub(u8 r, u8 g, u8 b, u8 a) {
  logf("color4ub(%u,%u,%u,%u)", r, g, b, a);
}
void OV_STDCALL fakeTexCoord2f(float s, float t) { logf("texCoord2f(%.3f,%.3f)", s, t); }
void OV_STDCALL fakeClearColor(float r, float g, float b, float a) {
  logf("clearColor(%.3f,%.3f,%.3f,%.3f)", r, g, b, a);
}
void OV_STDCALL fakeClearDepth(double depth) { logf("clearDepth(%.3f)", depth); }
void OV_STDCALL fakeClear(u32 mask) { logf("clear(0x%04x)", mask); }
void OV_STDCALL fakeFlush() { logf("flush()"); }
void OV_STDCALL fakeReadPixels(i32 x, i32 y, i32 width, i32 height, u32 format, u32 type,
                               void *pixels) {
  logf("readPixels(%d,%d,%d,%d,0x%04x,0x%04x)", x, y, width, height, format, type);
  auto *bytes = static_cast<u8 *>(pixels);
  for (i32 row = 0; row < height; ++row) {
    const Color &color = row == 0 ? gReadPixelsBottom : gReadPixelsTop;
    for (i32 col = 0; col < width; ++col) {
      u8 *p = bytes + (static_cast<size_t>(row) * width + col) * 4;
      p[0] = color.r;
      p[1] = color.g;
      p[2] = color.b;
      p[3] = color.a;
    }
  }
}
u32 OV_STDCALL fakeGetError() {
  const u32 error = gError;
  gError = gl::kNoError;
  return error;
}

OpenGLFunctionTable fakeTable() {
  OpenGLFunctionTable table;
  table.enable = fakeEnable;
  table.disable = fakeDisable;
  table.viewport = fakeViewport;
  table.scissor = fakeScissor;
  table.cullFace = fakeCullFace;
  table.frontFace = fakeFrontFace;
  table.matrixMode = fakeMatrixMode;
  table.loadMatrixf = fakeLoadMatrixf;
  table.depthFunc = fakeDepthFunc;
  table.depthMask = fakeDepthMask;
  table.blendFunc = fakeBlendFunc;
  table.alphaFunc = fakeAlphaFunc;
  table.shadeModel = fakeShadeModel;
  table.fogi = fakeFogi;
  table.fogf = fakeFogf;
  table.fogfv = fakeFogfv;
  table.genTextures = fakeGenTextures;
  table.deleteTextures = fakeDeleteTextures;
  table.bindTexture = fakeBindTexture;
  table.texImage2D = fakeTexImage2D;
  table.texSubImage2D = fakeTexSubImage2D;
  table.texParameteri = fakeTexParameteri;
  table.pixelStorei = fakePixelStorei;
  table.begin = fakeBegin;
  table.end = fakeEnd;
  table.vertex4f = fakeVertex4f;
  table.normal3f = fakeNormal3f;
  table.color4ub = fakeColor4ub;
  table.texCoord2f = fakeTexCoord2f;
  table.clearColor = fakeClearColor;
  table.clearDepth = fakeClearDepth;
  table.clear = fakeClear;
  table.flush = fakeFlush;
  table.readPixels = fakeReadPixels;
  table.getError = fakeGetError;
  return table;
}

std::unique_ptr<OpenGLInputBackend> makeBackend(const char **reason = nullptr) {
  auto backend = std::make_unique<OpenGLInputBackend>(fakeTable());
  CHECK(backend->initialize(2, 2, PixelFormat::ARGB8888, reason) == Status::Ok);
  return backend;
}

std::unique_ptr<OpenGLInputBackend> makeBackendSized(int width, int height) {
  auto backend = std::make_unique<OpenGLInputBackend>(fakeTable());
  CHECK(backend->initialize(width, height, PixelFormat::ARGB8888) == Status::Ok);
  return backend;
}

u32 floatBits(float value) {
  u32 bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

u64 uploadTriangle(OpenGLInputBackend &backend) {
  const Vertex vertices[] = {{{-1, -1, 0, 1}, {0, 0, 1, 0}, {255, 0, 0, 255}, 0, 0},
                             {{1, -1, 0, 1}, {0, 0, 1, 0}, {0, 255, 0, 255}, 1, 0},
                             {{0, 1, 0, 1}, {0, 0, 1, 0}, {0, 0, 255, 255}, 0.5f, 1}};
  u64 handle = 0;
  CHECK(backend.uploadVertices(vertices, 3, &handle) == Status::Ok);
  return handle;
}

void testAvailability() {
  reset();
  CHECK(!OpenGLFunctionTable().complete());
  OpenGLFunctionTable incomplete = fakeTable();
  incomplete.end = nullptr;
  OpenGLInputBackend missing(incomplete);
  const char *reason = nullptr;
  CHECK(missing.initialize(2, 2, PixelFormat::ARGB8888, &reason) == Status::NoDevice);
  CHECK(std::strcmp(reason, openGLReasonName(OpenGLReason::MissingEntryPoint)) == 0);
  CHECK(missing.lastReason() == OpenGLReason::MissingEntryPoint);
  CHECK(!missing.available());
  CHECK(std::strstr(missing.unavailableReason(), "entry point") != nullptr);

  auto backend = makeBackend(&reason);
  CHECK(backend->available());
  CHECK(std::strstr(backend->unavailableReason(), "no GPU") != nullptr);
  CHECK(backend->initialize(0, 2, PixelFormat::ARGB8888, &reason) == Status::InvalidArgument);
  CHECK(backend->lastReason() == OpenGLReason::InvalidArgument);
}

void testUploads() {
  reset();
  auto backend = makeBackend();
  const char *reason = nullptr;

  Surface surface(1, 1, PixelFormat::ARGB8888);
  surface.set(0, 0, {255, 0, 0, 255});
  u64 texture = 0;
  CHECK(backend->uploadTexture(surface, &texture, &reason) == Status::Ok);
  CHECK(texture != 0);
  CHECK(gLastTexImage.width == 1 && gLastTexImage.height == 1);
  CHECK(gLastTexImage.format == gl::kRgba && gLastTexImage.type == gl::kUnsignedByte);
  CHECK(gLastTexImage.bytes == std::vector<u8>({255, 0, 0, 255}));
  CHECK(logged("bindTexture(0x0de1,1)"));
  CHECK(logged("texImage2D(1,1,0x1908,0x1908)"));
  CHECK(indexOf("pixelStorei(0x0cf5,1)") >= 0);
  CHECK(indexOf("pixelStorei(0x0cf5,1)") + 1 == indexOf("texImage2D(1,1,0x1908,0x1908)"));

  gLog.clear();
  gError = gl::kInvalidValue;
  gNextTexture = 42;
  u64 failedTexture = 0;
  CHECK(backend->uploadTexture(surface, &failedTexture, &reason) == Status::RuntimeError);
  CHECK(backend->lastReason() == OpenGLReason::GlError);
  CHECK(failedTexture == 0);
  CHECK(logged("deleteTextures(1,42)"));

  Surface invalid;
  CHECK(backend->uploadTexture(invalid, &texture, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, openGLReasonName(OpenGLReason::InvalidSurface)) == 0);

  const u64 vertices = uploadTriangle(*backend);
  CHECK(vertices != 0);

  struct FvfVertex {
    float x, y, z;
    u32 color;
  };
  const FvfVertex raw[] = {{0, 0, 0, 0xff0000ffu}};
  u64 fvf = 0;
  CHECK(backend->uploadFvfVertices(raw, sizeof(raw), sizeof(raw[0]),
                                   abi::D3DFVF_XYZ | abi::D3DFVF_DIFFUSE, &fvf, &reason) ==
        Status::Ok);
  CHECK(fvf != 0);
  CHECK(backend->uploadFvfVertices(raw, sizeof(raw), sizeof(raw[0]),
                                   abi::D3DFVF_XYZ | abi::D3DFVF_SPECULAR, &fvf, &reason) ==
        Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::SpecularNotRepresentable)) == 0);

  GrVertex gr{};
  gr.x = 10;
  gr.y = 10;
  gr.r = 255;
  gr.a = 255;
  gr.oow = 0;
  gr.tmuvtx[0].sow = 0.5f;
  gr.tmuvtx[0].tow = 0.5f;
  u64 grHandle = 0;
  CHECK(backend->uploadGrVertices(&gr, 1, 20, 20, &grHandle, &reason) == Status::Ok);
  CHECK(grHandle != 0);

  CHECK(backend->destroyResource(vertices, &reason) == Status::Ok);
  CHECK(backend->destroyResource(texture, &reason) == Status::Ok);
  CHECK(logged("deleteTextures(1,1)"));
  CHECK(backend->destroyResource(vertices, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, openGLReasonName(OpenGLReason::InvalidHandle)) == 0);
}

void testD3DStateTranslation() {
  reset();
  auto backend = makeBackendSized(64, 64);
  Surface surface(1, 1, PixelFormat::ARGB8888);
  surface.set(0, 0, {1, 2, 3, 255});
  u64 texture = 0;
  CHECK(backend->uploadTexture(surface, &texture) == Status::Ok);

  D3DStateInput state;
  state.base.viewport = {0, 0, 64, 64};
  state.render[d3d::RsZEnable] = 1;
  state.render[d3d::RsZWriteEnable] = 1;
  state.render[d3d::RsAlphaBlendEnable] = 1;
  state.render[d3d::RsSrcBlend] = d3d::BlendSrcAlpha;
  state.render[d3d::RsDestBlend] = d3d::BlendInvSrcAlpha;
  state.render[d3d::RsCullMode] = d3d::CullClockwise;
  state.render[d3d::RsFogEnable] = 1;
  state.render[d3d::RsFogMode] = d3d::FogLinear;
  state.render[d3d::RsFogColor] = packColor(Color{10, 20, 30, 255});
  state.render[d3d::RsFogStart] = floatBits(0.25f);
  state.render[d3d::RsFogEnd] = floatBits(0.75f);
  state.textureStage[0][d3d::TssMinFilter] = d3d::TextureLinear;
  state.textureStage[0][d3d::TssMagFilter] = d3d::TextureLinear;
  state.textureStage[0][d3d::TssAddressU] = d3d::AddressWrap;
  state.textureStage[0][d3d::TssAddressV] = d3d::AddressWrap;
  state.textures[0] = texture;

  const char *reason = nullptr;
  CHECK(backend->applyD3DState(state, &reason) == Status::Ok);
  CHECK(logged("enable(0x0b71)"));
  CHECK(logged("blendFunc(0x0302,0x0303)"));
  CHECK(logged("cullFace(0x0405)"));
  CHECK(logged("frontFace(0x0901)"));
  CHECK(logged("fogi(0x0b65,0x2601)"));
  CHECK(logged("fogfv(0x0b66,0.039,0.078,0.118,1.000)"));
  CHECK(logged("viewport(0,0,64,64)"));

  state.render[d3d::RsZEnable] = 2;
  CHECK(backend->applyD3DState(state, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::DepthFormatNotRepresentable)) == 0);
}

void testGlideStateTranslation() {
  reset();
  auto backend = makeBackend();
  GlideStateInput state;
  state.cullMode = GR_CULL_NEGATIVE;
  state.depthMode = GR_DEPTHBUFFER_ZBUFFER;
  state.depthFunction = GR_CMP_LESS;
  state.depthMask = true;
  state.blendSrc = GR_BLEND_SRC_ALPHA;
  state.blendDst = GR_BLEND_ONE_MINUS_SRC_ALPHA;
  state.alphaFunction = GR_CMP_ALWAYS;
  state.fogMode = GR_FOG_DISABLE;
  state.textureFilter = GR_TEXTUREFILTER_BILINEAR;
  state.textureClamp = GR_TEXTURECLAMP_WRAP;
  const char *reason = nullptr;
  CHECK(backend->applyGlideState(state, &reason) == Status::Ok);
  CHECK(logged("enable(0x0b71)"));
  CHECK(logged("blendFunc(0x0302,0x0303)"));
  CHECK(logged("cullFace(0x0405)"));
  CHECK(logged("shadeModel(0x1d01)"));

  state.blendSrc = GR_BLEND_ZERO;
  state.blendDst = GR_BLEND_ONE;
  CHECK(backend->applyGlideState(state, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::GlideStateNotRepresentable)) == 0);
}

void testDrawTranslation() {
  reset();
  auto backend = makeBackend();
  const u64 vertices = uploadTriangle(*backend);
  const char *reason = nullptr;

  BackendState state;
  state.viewport = {0, 0, 2, 2};
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Ok);
  CHECK(logged("viewport(0,0,2,2)"));
  CHECK(logged("matrixMode(0x1701)"));
  CHECK(logged("shadeModel(0x1d01)"));

  gLog.clear();
  CHECK(backend->drawD3D(d3d::TriangleList, vertices, 0, 3, nullptr, 0, &reason) == Status::Ok);
  CHECK(logged("begin(0x0004)"));
  CHECK(logged("vertex4f(-1.000,-1.000,0.000,1.000)"));
  CHECK(logged("color4ub(255,0,0,255)"));
  CHECK(logged("texCoord2f(0.500,1.000)"));
  CHECK(logged("end()"));

  gLog.clear();
  CHECK(backend->drawGlide(GR_TRIANGLE_STRIP, vertices, 3, &reason) == Status::Ok);
  CHECK(logged("begin(0x0005)"));

  gLog.clear();
  const u32 indices[] = {2, 0, 1};
  CHECK(backend->draw(BackendPrimitive::TriangleList, vertices, 3, indices, 3, &reason) ==
        Status::Ok);
  CHECK(gLog.size() >= 4);
  bool firstVertexIsIndexTwo = false;
  for (size_t i = 0; i + 1 < gLog.size(); ++i) {
    if (gLog[i] == "begin(0x0004)" && gLog[i + 1] == "texCoord2f(0.500,1.000)") {
      firstVertexIsIndexTwo = true;
      break;
    }
  }
  CHECK(firstVertexIsIndexTwo);
  const u32 badIndices[] = {3};
  CHECK(backend->draw(BackendPrimitive::TriangleList, vertices, 3, badIndices, 1, &reason) ==
        Status::InvalidArgument);
  CHECK(backend->drawD3D(d3d::LineStrip, vertices, 0, 3, nullptr, 0, &reason) ==
        Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::LineStripNotRepresentable)) == 0);
  CHECK(backend->drawGlide(GR_POLYGON, vertices, 3, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::PolygonNotRepresentable)) == 0);
  CHECK(backend->draw(BackendPrimitive::TriangleList, 0, 3, nullptr, 0, &reason) ==
        Status::InvalidArgument);
  CHECK(std::strcmp(reason, openGLReasonName(OpenGLReason::InvalidHandle)) == 0);

  gLog.clear();
  gError = gl::kInvalidOperation;
  CHECK(backend->drawD3D(d3d::TriangleList, vertices, 0, 3, nullptr, 0, &reason) ==
        Status::RuntimeError);
  CHECK(backend->lastReason() == OpenGLReason::GlError);
  CHECK(std::strstr(reason, "GL_INVALID_OPERATION") != nullptr);

  gLog.clear();
  CHECK(backend->present(&reason) == Status::Ok);
  CHECK(logged("flush()"));
}

void testMatrixOrderAndRectangles() {
  reset();
  auto backend = makeBackendSized(100, 100);
  const char *reason = nullptr;

  BackendState state;
  state.world = Mat4::identity();
  state.world.m[12] = 2.0f; // translate x by +2
  state.view = Mat4::identity();
  state.view.m[0] = 3.0f; // scale x by 3
  state.view.m[5] = 5.0f; // scale y by 5
  state.projection = Mat4::identity();
  state.projection.m[0] = 7.0f;
  state.projection.m[10] = -1.0f;
  state.viewport = {10, 20, 40, 60};
  state.scissor = {5, 10, 25, 40};

  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Ok);

  CHECK(std::memcmp(gProjectionMatrix, state.projection.m, sizeof(gProjectionMatrix)) == 0);
  // view * world scales after translating, so x' = 3 * (x + 2) and m[12] is 6.
  CHECK(gModelViewMatrix[0] == 3.0f);
  CHECK(gModelViewMatrix[5] == 5.0f);
  CHECK(gModelViewMatrix[12] == 6.0f);
  CHECK(gModelViewMatrix[12] != 2.0f); // world * view would translate by only 2

  CHECK(logged("matrixMode(0x1701)"));
  CHECK(logged("matrixMode(0x1700)"));
  CHECK(logged("viewport(10,40,30,40)")); // 100 - (20 + 40)
  CHECK(logged("scissor(5,60,20,30)"));   // 100 - 40
}

void testTextureDrawSequence() {
  reset();
  auto backend = makeBackend();
  const char *reason = nullptr;
  Surface surface(1, 1, PixelFormat::ARGB8888);
  surface.set(0, 0, {1, 2, 3, 255});
  u64 texture = 0;
  CHECK(backend->uploadTexture(surface, &texture, &reason) == Status::Ok);
  const u64 vertices = uploadTriangle(*backend);

  BackendState state;
  state.viewport = {0, 0, 2, 2};
  state.texture = texture;
  state.filter = TextureFilter::Bilinear;
  state.wrap = WrapMode::Repeat;
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Ok);

  gLog.clear();
  CHECK(backend->draw(BackendPrimitive::TriangleList, vertices, 3, nullptr, 0, &reason) ==
        Status::Ok);
  const int bind = indexOf("bindTexture(0x0de1,1)");
  const int enable = indexOf("enable(0x0de1)");
  const int minFilter = indexOf("texParameteri(0x0de1,0x2801,9729)");
  const int magFilter = indexOf("texParameteri(0x0de1,0x2800,9729)");
  const int wrapS = indexOf("texParameteri(0x0de1,0x2802,10497)");
  const int begin = indexOf("begin(0x0004)");
  const int end = indexOf("end()");
  const int disable = indexOf("disable(0x0de1)");
  const int unbind = indexOf("bindTexture(0x0de1,0)");
  CHECK(bind >= 0);
  CHECK(enable > bind);
  CHECK(minFilter > enable);
  CHECK(magFilter > minFilter);
  CHECK(wrapS > magFilter);
  CHECK(begin > wrapS);
  CHECK(end > begin);
  CHECK(disable > end);
  CHECK(unbind > disable);

  // An untextured draw disables GL_TEXTURE_2D so host state cannot leak into it.
  BackendState plain;
  plain.viewport = {0, 0, 2, 2};
  CHECK(backend->setState(plain, Shading::Gouraud, &reason) == Status::Ok);
  gLog.clear();
  CHECK(backend->draw(BackendPrimitive::TriangleList, vertices, 3, nullptr, 0, &reason) ==
        Status::Ok);
  CHECK(indexOf("disable(0x0de1)") >= 0);
  CHECK(indexOf("enable(0x0de1)") == -1);
}

void testGrTextureNormalization() {
  reset();
  auto backend = makeBackendSized(20, 20);
  const char *reason = nullptr;
  GrVertex gr{};
  gr.x = 10;
  gr.y = 10;
  gr.oow = 2.0f;
  gr.ooz = 2.0f;
  gr.r = gr.g = gr.b = gr.a = 255;
  gr.tmuvtx[0].oow = 2.0f;
  gr.tmuvtx[0].sow = 0.5f;
  gr.tmuvtx[0].tow = 0.25f;
  u64 handle = 0;
  CHECK(backend->uploadGrVertices(&gr, 1, 20, 20, &handle, &reason) == Status::Ok);

  BackendState state;
  state.viewport = {0, 0, 20, 20};
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Ok);
  gLog.clear();
  CHECK(backend->drawGlide(GR_TRIANGLE_STRIP, handle, 1, &reason) == Status::Ok);
  // s = sow / oow = 0.25, t = tow / oow = 0.125; w = 1 / oow = 0.5.
  CHECK(logged("texCoord2f(0.250,0.125)"));
  CHECK(logged("vertex4f(0.000,0.000,0.500,0.500)"));
}

void testUnsupportedState() {
  reset();
  auto backend = makeBackend();
  const char *reason = nullptr;
  gLog.clear();

  BackendState state;
  state.material.diffuse = {1, 2, 3, 255};
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Unsupported);
  CHECK(backend->lastReason() == OpenGLReason::UnsupportedState);
  CHECK(gLog.empty());

  state = BackendState{};
  state.lightEnabled[0] = true;
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::Unsupported);
  CHECK(std::strstr(reason, "lights") != nullptr);

  state = BackendState{};
  state.texture = 99;
  CHECK(backend->setState(state, Shading::Gouraud, &reason) == Status::InvalidArgument);
  CHECK(backend->lastReason() == OpenGLReason::InvalidHandle);

  LegacyRasterizerState legacy;
  legacy.shading = Shading::Flat;
  CHECK(backend->applyRasterizerState(legacy, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::ShadingNotRepresentable)) == 0);
}

void testReadback() {
  reset();
  auto backend = makeBackend();
  const char *reason = nullptr;
  Surface dst(2, 2, PixelFormat::ARGB8888);
  CHECK(backend->readback(&dst, &reason) == Status::Ok);
  CHECK(logged("readPixels(0,0,2,2,0x1908,0x1401)"));
  CHECK(indexOf("pixelStorei(0x0d05,1)") >= 0);
  CHECK(indexOf("pixelStorei(0x0d05,1)") + 1 == indexOf("readPixels(0,0,2,2,0x1908,0x1401)"));
  const Color top = dst.get(0, 0);
  const Color bottom = dst.get(0, 1);
  CHECK(top.r == 0 && top.g == 255);
  CHECK(bottom.r == 255 && bottom.g == 0);

  Surface wrong(1, 1, PixelFormat::ARGB8888);
  CHECK(backend->readback(&wrong, &reason) == Status::InvalidArgument);
  CHECK(std::strstr(reason, "dimensions") != nullptr);

  gError = gl::kInvalidValue;
  CHECK(backend->readback(&dst, &reason) == Status::RuntimeError);
  CHECK(std::strstr(reason, "GL_INVALID_VALUE") != nullptr);
}

void testOptionalSystemLoader() {
  const char *reason = nullptr;
  const OpenGLFunctionTable system = OpenGLFunctionTable::loadSystem(&reason);
  if (!system.complete()) {
    std::printf("SKIP real OpenGL loader check: %s\n",
                reason ? reason : openGLReasonName(OpenGLReason::MissingEntryPoint));
    return;
  }
  CHECK(system.complete());
  std::printf("SKIP GPU validation: OpenGL entry points resolved, no context created\n");
}

} // namespace

int main() {
  testAvailability();
  testUploads();
  testD3DStateTranslation();
  testGlideStateTranslation();
  testDrawTranslation();
  testMatrixOrderAndRectangles();
  testTextureDrawSequence();
  testGrTextureNormalization();
  testUnsupportedState();
  testReadback();
  testOptionalSystemLoader();
  if (failures != 0) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("OpenGL input tests passed\n");
  return 0;
}
