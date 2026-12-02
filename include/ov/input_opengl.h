#pragma once

#include "ov/backend.h"
#include "ov/compat/win32_abi.h"
#include "ov/input_backend.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace ov {
namespace input {

// Named results for cases the shared input mappers do not describe. Legacy mapper
// failures are reported with ov::input::reasonName() through lastError().
enum class OpenGLReason {
  None,
  InvalidArgument,
  InvalidHandle,
  InvalidSurface,
  NotInitialized,
  BackendUnavailable,
  MissingEntryPoint,
  UnsupportedState,
  UnsupportedPrimitive,
  LegacyMapping,
  GlError
};

const char *openGLReasonName(OpenGLReason reason);

// OpenGL 1.1 compatibility-profile constants. Declared locally so the header needs
// no platform GL SDK.
namespace gl {
constexpr u32 kFalse = 0;
constexpr u32 kTrue = 1;
constexpr u32 kPoints = 0x0000;
constexpr u32 kLines = 0x0001;
constexpr u32 kTriangles = 0x0004;
constexpr u32 kTriangleStrip = 0x0005;
constexpr u32 kTriangleFan = 0x0006;
constexpr u32 kFront = 0x0404;
constexpr u32 kBack = 0x0405;
constexpr u32 kFrontAndBack = 0x0408;
constexpr u32 kCw = 0x0900;
constexpr u32 kCcw = 0x0901;
constexpr u32 kNever = 0x0200;
constexpr u32 kLess = 0x0201;
constexpr u32 kEqual = 0x0202;
constexpr u32 kLEqual = 0x0203;
constexpr u32 kGreater = 0x0204;
constexpr u32 kGEqual = 0x0206;
constexpr u32 kAlways = 0x0207;
constexpr u32 kZero = 0;
constexpr u32 kOne = 1;
constexpr u32 kSrcColor = 0x0300;
constexpr u32 kOneMinusSrcColor = 0x0301;
constexpr u32 kSrcAlpha = 0x0302;
constexpr u32 kOneMinusSrcAlpha = 0x0303;
constexpr u32 kDstColor = 0x0306;
constexpr u32 kFlat = 0x1D00;
constexpr u32 kSmooth = 0x1D01;
constexpr u32 kDepthTest = 0x0B71;
constexpr u32 kCullFace = 0x0B44;
constexpr u32 kBlend = 0x0BE2;
constexpr u32 kScissorTest = 0x0C11;
constexpr u32 kAlphaTest = 0x0BC0;
constexpr u32 kFog = 0x0B60;
constexpr u32 kFogMode = 0x0B65;
constexpr u32 kFogColor = 0x0B66;
constexpr u32 kFogStart = 0x0B63;
constexpr u32 kFogEnd = 0x0B64;
constexpr u32 kLinear = 0x2601;
constexpr u32 kModelView = 0x1700;
constexpr u32 kProjection = 0x1701;
constexpr u32 kTexture2D = 0x0DE1;
constexpr u32 kTextureMinFilter = 0x2801;
constexpr u32 kTextureMagFilter = 0x2800;
constexpr u32 kTextureWrapS = 0x2802;
constexpr u32 kTextureWrapT = 0x2803;
constexpr u32 kUnpackAlignment = 0x0CF5;
constexpr u32 kPackAlignment = 0x0D05;
constexpr u32 kNearest = 0x2600;
constexpr u32 kRepeat = 0x2901;
constexpr u32 kClamp = 0x2900;
constexpr u32 kRgba = 0x1908;
constexpr u32 kUnsignedByte = 0x1401;
constexpr u32 kColorBufferBit = 0x00004000;
constexpr u32 kDepthBufferBit = 0x00000100;
constexpr u32 kNoError = 0;
constexpr u32 kInvalidEnum = 0x0500;
constexpr u32 kInvalidValue = 0x0501;
constexpr u32 kInvalidOperation = 0x0502;
constexpr u32 kOutOfMemory = 0x0505;
} // namespace gl

// Every entry point the translator emits. Tests fill this table with a recording
// sink; loadSystem() fills it from the platform GL library without link-time GL
// dependencies. A complete table means symbols were found, not that a GPU, display
// or current context exists.
struct OpenGLFunctionTable {
  using EnableFn = void (OV_STDCALL *)(u32);
  using DisableFn = void (OV_STDCALL *)(u32);
  using ViewportFn = void (OV_STDCALL *)(i32, i32, i32, i32);
  using ScissorFn = void (OV_STDCALL *)(i32, i32, i32, i32);
  using CullFaceFn = void (OV_STDCALL *)(u32);
  using FrontFaceFn = void (OV_STDCALL *)(u32);
  using MatrixModeFn = void (OV_STDCALL *)(u32);
  using LoadMatrixFn = void (OV_STDCALL *)(const float *);
  using DepthFuncFn = void (OV_STDCALL *)(u32);
  using DepthMaskFn = void (OV_STDCALL *)(u8);
  using BlendFuncFn = void (OV_STDCALL *)(u32, u32);
  using AlphaFuncFn = void (OV_STDCALL *)(u32, float);
  using ShadeModelFn = void (OV_STDCALL *)(u32);
  using Fogif = void (OV_STDCALL *)(u32, i32);
  using Fogff = void (OV_STDCALL *)(u32, float);
  using Fogfvf = void (OV_STDCALL *)(u32, const float *);
  using GenTexturesFn = void (OV_STDCALL *)(i32, u32 *);
  using DeleteTexturesFn = void (OV_STDCALL *)(i32, const u32 *);
  using BindTextureFn = void (OV_STDCALL *)(u32, u32);
  using TexImageFn = void (OV_STDCALL *)(u32, i32, i32, i32, i32, i32, u32, u32, const void *);
  using TexSubImageFn = void (OV_STDCALL *)(u32, i32, i32, i32, i32, i32, u32, u32, const void *);
  using TexParameterFn = void (OV_STDCALL *)(u32, u32, i32);
  using PixelStoreFn = void (OV_STDCALL *)(u32, i32);
  using BeginFn = void (OV_STDCALL *)(u32);
  using EndFn = void (OV_STDCALL *)();
  using Vertex4fFn = void (OV_STDCALL *)(float, float, float, float);
  using Normal3fFn = void (OV_STDCALL *)(float, float, float);
  using Color4ubFn = void (OV_STDCALL *)(u8, u8, u8, u8);
  using TexCoord2fFn = void (OV_STDCALL *)(float, float);
  using ClearColorFn = void (OV_STDCALL *)(float, float, float, float);
  using ClearDepthFn = void (OV_STDCALL *)(double);
  using ClearFn = void (OV_STDCALL *)(u32);
  using FlushFn = void (OV_STDCALL *)();
  using ReadPixelsFn = void (OV_STDCALL *)(i32, i32, i32, i32, u32, u32, void *);
  using GetErrorFn = u32 (OV_STDCALL *)();

  EnableFn enable = nullptr;
  DisableFn disable = nullptr;
  ViewportFn viewport = nullptr;
  ScissorFn scissor = nullptr;
  CullFaceFn cullFace = nullptr;
  FrontFaceFn frontFace = nullptr;
  MatrixModeFn matrixMode = nullptr;
  LoadMatrixFn loadMatrixf = nullptr;
  DepthFuncFn depthFunc = nullptr;
  DepthMaskFn depthMask = nullptr;
  BlendFuncFn blendFunc = nullptr;
  AlphaFuncFn alphaFunc = nullptr;
  ShadeModelFn shadeModel = nullptr;
  Fogif fogi = nullptr;
  Fogff fogf = nullptr;
  Fogfvf fogfv = nullptr;
  GenTexturesFn genTextures = nullptr;
  DeleteTexturesFn deleteTextures = nullptr;
  BindTextureFn bindTexture = nullptr;
  TexImageFn texImage2D = nullptr;
  TexSubImageFn texSubImage2D = nullptr;
  TexParameterFn texParameteri = nullptr;
  PixelStoreFn pixelStorei = nullptr;
  BeginFn begin = nullptr;
  EndFn end = nullptr;
  Vertex4fFn vertex4f = nullptr;
  Normal3fFn normal3f = nullptr;
  Color4ubFn color4ub = nullptr;
  TexCoord2fFn texCoord2f = nullptr;
  ClearColorFn clearColor = nullptr;
  ClearDepthFn clearDepth = nullptr;
  ClearFn clear = nullptr;
  FlushFn flush = nullptr;
  ReadPixelsFn readPixels = nullptr;
  GetErrorFn getError = nullptr;

  bool complete() const;
  static OpenGLFunctionTable loadSystem(const char **reason = nullptr);
};

// Host-side translator from the existing legacy state/vertex inputs to explicit
// OpenGL compatibility commands. It creates no C ABI exports and does not implement
// ov::Backend or touch any existing vtable.
class OpenGLInputBackend {
public:
  explicit OpenGLInputBackend(OpenGLFunctionTable table);
  ~OpenGLInputBackend();

  OpenGLInputBackend(const OpenGLInputBackend &) = delete;
  OpenGLInputBackend &operator=(const OpenGLInputBackend &) = delete;

  Status initialize(int width, int height, PixelFormat format = PixelFormat::ARGB8888,
                    const char **reason = nullptr);
  bool available() const;
  const char *unavailableReason() const;

  Status uploadTexture(const Surface &surface, u64 *handle, const char **reason = nullptr);
  Status uploadVertices(const Vertex *vertices, size_t count, u64 *handle,
                        const char **reason = nullptr);
  Status uploadFvfVertices(const void *data, size_t bytes, size_t stride, u32 fvf, u64 *handle,
                           const char **reason = nullptr);
  Status uploadGrVertices(const GrVertex *vertices, size_t count, int width, int height,
                          u64 *handle, const char **reason = nullptr);
  Status destroyResource(u64 handle, const char **reason = nullptr);

  Status setState(const BackendState &state, Shading shading = Shading::Gouraud,
                  const char **reason = nullptr);
  Status applyRasterizerState(const LegacyRasterizerState &state, const char **reason = nullptr);
  Status applyD3DState(const D3DStateInput &state, const char **reason = nullptr);
  Status applyGlideState(const GlideStateInput &state, const char **reason = nullptr);

  Status clear(const Color &color, float depth = 1.0f, const char **reason = nullptr);
  Status draw(BackendPrimitive primitive, u64 vertexBuffer, size_t count,
              const u32 *indices = nullptr, size_t indexCount = 0,
              const char **reason = nullptr);
  Status drawD3D(u32 primitive, u64 vertexBuffer, size_t startVertex, size_t count,
                 const u32 *indices = nullptr, size_t indexCount = 0,
                 const char **reason = nullptr);
  Status drawGlide(int mode, u64 vertexBuffer, size_t count, const char **reason = nullptr);
  Status present(const char **reason = nullptr);
  Status readback(Surface *dst, const char **reason = nullptr);

  OpenGLReason lastReason() const { return lastReason_; }
  const char *lastError() const { return lastError_.c_str(); }

private:
  struct Texture {
    u32 name = 0;
    int width = 0;
    int height = 0;
  };

  Status fail(Status status, OpenGLReason reason, const char **out) const;
  Status failDetail(Status status, OpenGLReason reason, const std::string &detail,
                    const char **out) const;
  Status legacyFail(Status status, Reason reason, const char **out) const;
  Status ok(const char **out) const;
  Status checkGl(const char **out);
  Status drawRange(BackendPrimitive primitive, u64 handle, size_t start, size_t count,
                   const u32 *indices, size_t indexCount, const char **out);
  void toggle(u32 cap, bool enabled) const;

  OpenGLFunctionTable table_;
  int width_ = 0;
  int height_ = 0;
  bool initialized_ = false;
  BackendState state_{};
  Shading shading_ = Shading::Gouraud;
  std::unordered_map<u64, Texture> textures_;
  std::unordered_map<u64, std::vector<BackendVertex>> buffers_;
  u64 nextHandle_ = 1;
  mutable std::string lastError_;
  mutable OpenGLReason lastReason_ = OpenGLReason::None;
};

} // namespace input
} // namespace ov
