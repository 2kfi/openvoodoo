#include "ov/input_opengl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ov {
namespace input {
namespace {

#define OV_GL_TABLE(X)                              \
  X(enable, "glEnable")                             \
  X(disable, "glDisable")                           \
  X(viewport, "glViewport")                         \
  X(scissor, "glScissor")                           \
  X(cullFace, "glCullFace")                         \
  X(frontFace, "glFrontFace")                       \
  X(matrixMode, "glMatrixMode")                     \
  X(loadMatrixf, "glLoadMatrixf")                   \
  X(depthFunc, "glDepthFunc")                       \
  X(depthMask, "glDepthMask")                       \
  X(blendFunc, "glBlendFunc")                       \
  X(alphaFunc, "glAlphaFunc")                       \
  X(shadeModel, "glShadeModel")                     \
  X(fogi, "glFogi")                                 \
  X(fogf, "glFogf")                                 \
  X(fogfv, "glFogfv")                               \
  X(genTextures, "glGenTextures")                   \
  X(deleteTextures, "glDeleteTextures")             \
  X(bindTexture, "glBindTexture")                   \
  X(texImage2D, "glTexImage2D")                     \
  X(texSubImage2D, "glTexSubImage2D")               \
  X(texParameteri, "glTexParameteri")               \
  X(pixelStorei, "glPixelStorei")                   \
  X(begin, "glBegin")                               \
  X(end, "glEnd")                                   \
  X(vertex4f, "glVertex4f")                         \
  X(normal3f, "glNormal3f")                         \
  X(color4ub, "glColor4ub")                         \
  X(texCoord2f, "glTexCoord2f")                     \
  X(clearColor, "glClearColor")                     \
  X(clearDepth, "glClearDepth")                     \
  X(clear, "glClear")                               \
  X(flush, "glFlush")                               \
  X(readPixels, "glReadPixels")                     \
  X(getError, "glGetError")

bool same(const Color &a, const Color &b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool defaultMaterial(const Material &m) {
  return same(m.ambient, Color{0, 0, 0, 255}) && same(m.diffuse, Color{255, 255, 255, 255}) &&
         same(m.specular, Color{0, 0, 0, 255}) && same(m.emissive, Color{0, 0, 0, 255}) &&
         m.power == 0;
}

bool representableState(const BackendState &state, std::string *detail) {
  if (!defaultMaterial(state.material)) {
    *detail = "material state is not representable by the OpenGL input translator";
    return false;
  }
  if (!same(state.ambient, Color{0, 0, 0, 255})) {
    *detail = "ambient light is not representable by the OpenGL input translator";
    return false;
  }
  if (std::any_of(state.lightEnabled.begin(), state.lightEnabled.end(),
                  [](bool enabled) { return enabled; })) {
    *detail = "enabled lights are not representable by the OpenGL input translator";
    return false;
  }
  return true;
}

u32 glPrimitive(BackendPrimitive primitive) {
  switch (primitive) {
  case BackendPrimitive::PointList: return gl::kPoints;
  case BackendPrimitive::LineList: return gl::kLines;
  case BackendPrimitive::TriangleList: return gl::kTriangles;
  case BackendPrimitive::TriangleStrip: return gl::kTriangleStrip;
  case BackendPrimitive::TriangleFan: return gl::kTriangleFan;
  }
  return gl::kTriangles;
}

void blendFactors(BlendMode blend, u32 *src, u32 *dst) {
  switch (blend) {
  case BlendMode::Alpha: *src = gl::kSrcAlpha; *dst = gl::kOneMinusSrcAlpha; break;
  case BlendMode::Additive: *src = gl::kOne; *dst = gl::kOne; break;
  case BlendMode::Multiply: *src = gl::kDstColor; *dst = gl::kZero; break;
  case BlendMode::None:
  default: *src = gl::kOne; *dst = gl::kZero; break;
  }
}

std::vector<u8> surfaceToRgba(const Surface &surface) {
  std::vector<u8> bytes(static_cast<size_t>(surface.width()) * surface.height() * 4);
  for (int y = 0; y < surface.height(); ++y) {
    for (int x = 0; x < surface.width(); ++x) {
      const Color color = surface.get(x, y);
      u8 *p = bytes.data() + (static_cast<size_t>(y) * surface.width() + x) * 4;
      p[0] = color.r;
      p[1] = color.g;
      p[2] = color.b;
      p[3] = color.a;
    }
  }
  return bytes;
}

const char *glErrorName(u32 error) {
  switch (error) {
  case gl::kNoError: return "GL_NO_ERROR";
  case gl::kInvalidEnum: return "GL_INVALID_ENUM";
  case gl::kInvalidValue: return "GL_INVALID_VALUE";
  case gl::kInvalidOperation: return "GL_INVALID_OPERATION";
  case gl::kOutOfMemory: return "GL_OUT_OF_MEMORY";
  default: return nullptr;
  }
}

} // namespace

const char *openGLReasonName(OpenGLReason reason) {
  switch (reason) {
  case OpenGLReason::None: return "none";
  case OpenGLReason::InvalidArgument: return "invalid argument";
  case OpenGLReason::InvalidHandle: return "invalid resource handle";
  case OpenGLReason::InvalidSurface: return "invalid surface";
  case OpenGLReason::NotInitialized: return "OpenGL translator is not initialized";
  case OpenGLReason::BackendUnavailable: return "OpenGL backend is unavailable";
  case OpenGLReason::MissingEntryPoint: return "OpenGL function table is missing a required entry point";
  case OpenGLReason::UnsupportedState: return "state is not representable by the OpenGL input translator";
  case OpenGLReason::UnsupportedPrimitive: return "primitive is not representable by the OpenGL input translator";
  case OpenGLReason::LegacyMapping: return "legacy input mapping failed";
  case OpenGLReason::GlError: return "OpenGL reported an error";
  }
  return "unknown OpenGL reason";
}

bool OpenGLFunctionTable::complete() const {
#define OV_GL_REQUIRED(member, name) if (!member) return false;
  OV_GL_TABLE(OV_GL_REQUIRED)
#undef OV_GL_REQUIRED
  return true;
}

OpenGLFunctionTable OpenGLFunctionTable::loadSystem(const char **reason) {
  static thread_local std::string loadError;
  loadError.clear();
  if (reason)
    *reason = nullptr;

  OpenGLFunctionTable table;
#if defined(_WIN32)
  HMODULE library = LoadLibraryA("opengl32.dll");
  if (!library) {
    loadError = "OpenGL library not found: LoadLibraryA(\"opengl32.dll\") failed";
    if (reason)
      *reason = loadError.c_str();
    return table;
  }
  auto resolve = [library](const char *name) -> void * {
    return reinterpret_cast<void *>(GetProcAddress(library, name));
  };
#else
  // Kept resident for the process lifetime: the resolved pointers stay valid.
  void *library = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    const char *error = dlerror();
    loadError = "OpenGL library not found: dlopen(\"libGL.so.1\") failed";
    if (error)
      loadError += std::string(": ") + error;
    if (reason)
      *reason = loadError.c_str();
    return table;
  }
  auto resolve = [library](const char *name) -> void * { return dlsym(library, name); };
#endif

#define OV_GL_LOAD(member, name) \
  table.member = reinterpret_cast<decltype(table.member)>(resolve(name));
  OV_GL_TABLE(OV_GL_LOAD)
#undef OV_GL_LOAD
#define OV_GL_MISSING(member, name)                                             \
  if (!table.member) {                                                          \
    loadError = std::string("OpenGL entry point not found: ") + name;            \
    if (reason)                                                                 \
      *reason = loadError.c_str();                                              \
    return table;                                                               \
  }
  OV_GL_TABLE(OV_GL_MISSING)
#undef OV_GL_MISSING
  return table;
}

OpenGLInputBackend::OpenGLInputBackend(OpenGLFunctionTable table) : table_(std::move(table)) {}

OpenGLInputBackend::~OpenGLInputBackend() {
  if (!table_.deleteTextures)
    return;
  for (const auto &entry : textures_) {
    const u32 name = entry.second.name;
    table_.deleteTextures(1, &name);
  }
}

Status OpenGLInputBackend::fail(Status status, OpenGLReason reason, const char **out) const {
  return failDetail(status, reason, openGLReasonName(reason), out);
}

Status OpenGLInputBackend::failDetail(Status status, OpenGLReason reason,
                                      const std::string &detail, const char **out) const {
  lastReason_ = reason;
  lastError_ = detail;
  if (out)
    *out = lastError_.c_str();
  return status;
}

Status OpenGLInputBackend::legacyFail(Status status, Reason reason, const char **out) const {
  return failDetail(status, OpenGLReason::LegacyMapping, reasonName(reason), out);
}

Status OpenGLInputBackend::ok(const char **out) const {
  lastReason_ = OpenGLReason::None;
  lastError_.clear();
  if (out)
    *out = nullptr;
  return Status::Ok;
}

Status OpenGLInputBackend::checkGl(const char **out) {
  if (!table_.getError)
    return ok(out);
  const u32 error = table_.getError();
  if (error == gl::kNoError)
    return ok(out);
  const char *name = glErrorName(error);
  if (name)
    return failDetail(Status::RuntimeError, OpenGLReason::GlError,
                      std::string("OpenGL error: ") + name, out);
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "OpenGL error 0x%04x", error);
  return failDetail(Status::RuntimeError, OpenGLReason::GlError, buffer, out);
}

Status OpenGLInputBackend::initialize(int width, int height, PixelFormat format,
                                      const char **reason) {
  if (width <= 0 || height <= 0 || bytesPerPixel(format) == 0)
    return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  if (!table_.complete())
    return fail(Status::NoDevice, OpenGLReason::MissingEntryPoint, reason);
  width_ = width;
  height_ = height;
  initialized_ = true;
  return ok(reason);
}

bool OpenGLInputBackend::available() const { return initialized_ && table_.complete(); }

const char *OpenGLInputBackend::unavailableReason() const {
  if (!table_.complete())
    return openGLReasonName(OpenGLReason::MissingEntryPoint);
  if (!initialized_)
    return openGLReasonName(OpenGLReason::NotInitialized);
  return "ready; no GPU, display or current context was validated";
}

Status OpenGLInputBackend::uploadTexture(const Surface &surface, u64 *handle,
                                         const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  if (!handle || !surface.valid())
    return fail(Status::InvalidArgument, OpenGLReason::InvalidSurface, reason);

  const std::vector<u8> rgba = surfaceToRgba(surface);
  u32 name = 0;
  table_.genTextures(1, &name);
  if (name == 0)
    return fail(Status::RuntimeError, OpenGLReason::BackendUnavailable, reason);
  table_.bindTexture(gl::kTexture2D, name);
  table_.texParameteri(gl::kTexture2D, gl::kTextureMinFilter, static_cast<i32>(gl::kLinear));
  table_.texParameteri(gl::kTexture2D, gl::kTextureMagFilter, static_cast<i32>(gl::kLinear));
  table_.texParameteri(gl::kTexture2D, gl::kTextureWrapS, static_cast<i32>(gl::kClamp));
  table_.texParameteri(gl::kTexture2D, gl::kTextureWrapT, static_cast<i32>(gl::kClamp));
  // The host may have left a row alignment other than 1; the pixel rows are tightly packed.
  table_.pixelStorei(gl::kUnpackAlignment, 1);
  table_.texImage2D(gl::kTexture2D, 0, static_cast<i32>(gl::kRgba), surface.width(),
                    surface.height(), 0, gl::kRgba, gl::kUnsignedByte, rgba.data());
  const Status status = checkGl(reason);
  if (status != Status::Ok) {
    table_.deleteTextures(1, &name);
    return status;
  }
  const u64 id = nextHandle_++;
  textures_.emplace(id, Texture{name, surface.width(), surface.height()});
  *handle = id;
  return ok(reason);
}

Status OpenGLInputBackend::uploadVertices(const Vertex *vertices, size_t count, u64 *handle,
                                          const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  if (!handle || !vertices || count == 0)
    return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  std::vector<BackendVertex> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    BackendVertex vertex;
    const Status status = mapVertex(vertices[i], &vertex);
    if (status != Status::Ok)
      return legacyFail(status, Reason::InvalidArgument, reason);
    converted.push_back(vertex);
  }
  const u64 id = nextHandle_++;
  buffers_.emplace(id, std::move(converted));
  *handle = id;
  return ok(reason);
}

Status OpenGLInputBackend::uploadFvfVertices(const void *data, size_t bytes, size_t stride,
                                             u32 fvf, u64 *handle, const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  if (!handle)
    return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  Reason mappedReason = Reason::None;
  std::vector<BackendVertex> converted;
  const Status status = mapFvfVertices(data, bytes, stride, fvf, &converted, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  const u64 id = nextHandle_++;
  buffers_.emplace(id, std::move(converted));
  *handle = id;
  return ok(reason);
}

Status OpenGLInputBackend::uploadGrVertices(const GrVertex *vertices, size_t count, int width,
                                            int height, u64 *handle, const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  if (!handle || !vertices || count == 0 || width <= 0 || height <= 0)
    return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  std::vector<BackendVertex> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    BackendVertex vertex;
    const Status status = mapGrVertex(vertices[i], width, height, &vertex);
    if (status != Status::Ok)
      return legacyFail(status, Reason::InvalidArgument, reason);
    // Glide stores s/w and t/w; GL applies its own perspective correction using the
    // vertex w, so hand it the normalized s = sow/oow and t = tow/oow instead.
    const float oow = vertices[i].tmuvtx[0].oow;
    if (std::isfinite(oow) && oow > 0.0f) {
      vertex.u /= oow;
      vertex.v /= oow;
    }
    converted.push_back(vertex);
  }
  const u64 id = nextHandle_++;
  buffers_.emplace(id, std::move(converted));
  *handle = id;
  return ok(reason);
}

Status OpenGLInputBackend::destroyResource(u64 handle, const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  const auto texture = textures_.find(handle);
  if (texture != textures_.end()) {
    const u32 name = texture->second.name;
    table_.deleteTextures(1, &name);
    textures_.erase(texture);
    return checkGl(reason);
  }
  if (buffers_.erase(handle) != 0)
    return ok(reason);
  return fail(Status::InvalidArgument, OpenGLReason::InvalidHandle, reason);
}

void OpenGLInputBackend::toggle(u32 cap, bool enabled) const {
  if (enabled)
    table_.enable(cap);
  else
    table_.disable(cap);
}

Status OpenGLInputBackend::setState(const BackendState &state, Shading shading,
                                    const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  std::string detail;
  if (!representableState(state, &detail))
    return failDetail(Status::Unsupported, OpenGLReason::UnsupportedState, detail, reason);
  if (state.texture != 0 && textures_.find(state.texture) == textures_.end())
    return failDetail(Status::InvalidArgument, OpenGLReason::InvalidHandle,
                      "state references an unknown texture handle", reason);

  state_ = state;
  shading_ = shading;

  table_.matrixMode(gl::kProjection);
  table_.loadMatrixf(state.projection.m);
  table_.matrixMode(gl::kModelView);
  const Mat4 modelView = Mat4::multiply(state.view, state.world);
  table_.loadMatrixf(modelView.m);

  if (state.viewport.right > state.viewport.left && state.viewport.bottom > state.viewport.top) {
    const int width = state.viewport.right - state.viewport.left;
    const int height = state.viewport.bottom - state.viewport.top;
    table_.viewport(state.viewport.left, height_ - (state.viewport.top + height), width, height);
  }

  const bool scissor = state.scissor.right > state.scissor.left &&
                       state.scissor.bottom > state.scissor.top;
  toggle(gl::kScissorTest, scissor);
  if (scissor)
    table_.scissor(state.scissor.left, height_ - state.scissor.bottom,
                   state.scissor.right - state.scissor.left,
                   state.scissor.bottom - state.scissor.top);

  if (state.cull == CullMode::None) {
    table_.disable(gl::kCullFace);
  } else {
    table_.enable(gl::kCullFace);
    table_.cullFace(gl::kBack);
    table_.frontFace(state.cull == CullMode::Clockwise ? gl::kCcw : gl::kCw);
  }

  u32 src = gl::kOne;
  u32 dst = gl::kZero;
  blendFactors(state.blend, &src, &dst);
  toggle(gl::kBlend, state.blend != BlendMode::None);
  table_.blendFunc(src, dst);

  toggle(gl::kDepthTest, state.depthTest);
  if (state.depthTest)
    table_.depthFunc(gl::kLess);
  table_.depthMask(state.depthWrite ? gl::kTrue : gl::kFalse);

  toggle(gl::kAlphaTest, state.alphaTest != 0);
  if (state.alphaTest != 0)
    table_.alphaFunc(gl::kGEqual, static_cast<float>(state.alphaTest) / 255.0f);

  toggle(gl::kFog, state.fogEnabled);
  if (state.fogEnabled) {
    const float color[4] = {static_cast<float>(state.fogColor.r) / 255.0f,
                            static_cast<float>(state.fogColor.g) / 255.0f,
                            static_cast<float>(state.fogColor.b) / 255.0f,
                            static_cast<float>(state.fogColor.a) / 255.0f};
    table_.fogi(gl::kFogMode, static_cast<i32>(gl::kLinear));
    table_.fogf(gl::kFogStart, state.fogStart);
    table_.fogf(gl::kFogEnd, state.fogEnd);
    table_.fogfv(gl::kFogColor, color);
  }
  table_.shadeModel(shading == Shading::Flat ? gl::kFlat : gl::kSmooth);
  return checkGl(reason);
}

Status OpenGLInputBackend::applyRasterizerState(const LegacyRasterizerState &state,
                                                const char **reason) {
  Reason mappedReason = Reason::None;
  BackendState mapped;
  const Status status = mapRasterizerState(state, &mapped, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  return setState(mapped, state.shading, reason);
}

Status OpenGLInputBackend::applyD3DState(const D3DStateInput &state, const char **reason) {
  Reason mappedReason = Reason::None;
  BackendState mapped;
  const Status status = mapD3DState(state, &mapped, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  return setState(mapped, state.base.shading, reason);
}

Status OpenGLInputBackend::applyGlideState(const GlideStateInput &state, const char **reason) {
  Reason mappedReason = Reason::None;
  BackendState mapped;
  const Status status = mapGlideState(state, &mapped, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  return setState(mapped, Shading::Gouraud, reason);
}

Status OpenGLInputBackend::clear(const Color &color, float depth, const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  table_.clearColor(static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                    static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f);
  table_.clearDepth(static_cast<double>(depth));
  table_.depthMask(gl::kTrue);
  table_.clear(gl::kColorBufferBit | gl::kDepthBufferBit);
  table_.depthMask(state_.depthWrite ? gl::kTrue : gl::kFalse);
  return checkGl(reason);
}

Status OpenGLInputBackend::drawRange(BackendPrimitive primitive, u64 handle, size_t start,
                                     size_t count, const u32 *indices, size_t indexCount,
                                     const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  const auto buffer = buffers_.find(handle);
  if (buffer == buffers_.end())
    return fail(Status::InvalidArgument, OpenGLReason::InvalidHandle, reason);
  const std::vector<BackendVertex> &vertices = buffer->second;
  if (start > vertices.size() || count > vertices.size() - start ||
      (indexCount != 0 && !indices) || (count == 0 && indexCount == 0))
    return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  for (size_t i = 0; i < indexCount; ++i) {
    if (static_cast<size_t>(indices[i]) >= count)
      return fail(Status::InvalidArgument, OpenGLReason::InvalidArgument, reason);
  }

  const auto texture = state_.texture != 0 ? textures_.find(state_.texture) : textures_.end();
  if (state_.texture != 0 && texture == textures_.end())
    return fail(Status::InvalidArgument, OpenGLReason::InvalidHandle, reason);
  if (texture != textures_.end()) {
    table_.bindTexture(gl::kTexture2D, texture->second.name);
    table_.enable(gl::kTexture2D);
    const i32 filter = state_.filter == TextureFilter::Nearest
                           ? static_cast<i32>(gl::kNearest)
                           : static_cast<i32>(gl::kLinear);
    const i32 wrap = state_.wrap == WrapMode::Repeat ? static_cast<i32>(gl::kRepeat)
                                                     : static_cast<i32>(gl::kClamp);
    table_.texParameteri(gl::kTexture2D, gl::kTextureMinFilter, filter);
    table_.texParameteri(gl::kTexture2D, gl::kTextureMagFilter, filter);
    table_.texParameteri(gl::kTexture2D, gl::kTextureWrapS, wrap);
    table_.texParameteri(gl::kTexture2D, gl::kTextureWrapT, wrap);
  } else {
    table_.disable(gl::kTexture2D);
  }

  table_.begin(glPrimitive(primitive));
  if (indexCount != 0) {
    for (size_t i = 0; i < indexCount; ++i) {
      const BackendVertex &vertex = vertices[start + indices[i]];
      table_.texCoord2f(vertex.u, vertex.v);
      table_.color4ub(vertex.diffuse.r, vertex.diffuse.g, vertex.diffuse.b, vertex.diffuse.a);
      table_.normal3f(vertex.normal.x, vertex.normal.y, vertex.normal.z);
      table_.vertex4f(vertex.position.x, vertex.position.y, vertex.position.z, vertex.position.w);
    }
  } else {
    for (size_t i = 0; i < count; ++i) {
      const BackendVertex &vertex = vertices[start + i];
      table_.texCoord2f(vertex.u, vertex.v);
      table_.color4ub(vertex.diffuse.r, vertex.diffuse.g, vertex.diffuse.b, vertex.diffuse.a);
      table_.normal3f(vertex.normal.x, vertex.normal.y, vertex.normal.z);
      table_.vertex4f(vertex.position.x, vertex.position.y, vertex.position.z, vertex.position.w);
    }
  }
  table_.end();
  if (texture != textures_.end()) {
    table_.disable(gl::kTexture2D);
    table_.bindTexture(gl::kTexture2D, 0);
  }
  return checkGl(reason);
}

Status OpenGLInputBackend::draw(BackendPrimitive primitive, u64 vertexBuffer, size_t count,
                                const u32 *indices, size_t indexCount, const char **reason) {
  return drawRange(primitive, vertexBuffer, 0, count, indices, indexCount, reason);
}

Status OpenGLInputBackend::drawD3D(u32 primitive, u64 vertexBuffer, size_t startVertex,
                                   size_t count, const u32 *indices, size_t indexCount,
                                   const char **reason) {
  BackendPrimitive mapped = BackendPrimitive::TriangleList;
  Reason mappedReason = Reason::None;
  const Status status = mapD3DPrimitive(primitive, &mapped, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  return drawRange(mapped, vertexBuffer, startVertex, count, indices, indexCount, reason);
}

Status OpenGLInputBackend::drawGlide(int mode, u64 vertexBuffer, size_t count,
                                     const char **reason) {
  BackendPrimitive mapped = BackendPrimitive::TriangleList;
  Reason mappedReason = Reason::None;
  const Status status = mapGlidePrimitive(mode, &mapped, &mappedReason);
  if (status != Status::Ok)
    return legacyFail(status, mappedReason, reason);
  return drawRange(mapped, vertexBuffer, 0, count, nullptr, 0, reason);
}

Status OpenGLInputBackend::present(const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  table_.flush();
  return checkGl(reason);
}

Status OpenGLInputBackend::readback(Surface *dst, const char **reason) {
  if (!initialized_)
    return fail(Status::NoDevice, OpenGLReason::NotInitialized, reason);
  if (!dst || !dst->valid() || dst->width() != width_ || dst->height() != height_)
    return failDetail(Status::InvalidArgument, OpenGLReason::InvalidSurface,
                      "readback surface dimensions must match the framebuffer", reason);
  std::vector<u8> rgba(static_cast<size_t>(width_) * height_ * 4);
  // Rows in the supplied buffer are tightly packed, independent of any host alignment.
  table_.pixelStorei(gl::kPackAlignment, 1);
  table_.readPixels(0, 0, width_, height_, gl::kRgba, gl::kUnsignedByte, rgba.data());
  const Status status = checkGl(reason);
  if (status != Status::Ok)
    return status;
  for (int y = 0; y < height_; ++y) {
    const u8 *row = rgba.data() + static_cast<size_t>(height_ - 1 - y) * width_ * 4;
    for (int x = 0; x < width_; ++x) {
      const u8 *p = row + static_cast<size_t>(x) * 4;
      dst->set(x, y, Color{p[0], p[1], p[2], p[3]});
    }
  }
  return ok(reason);
}

} // namespace input
} // namespace ov
