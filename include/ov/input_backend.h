#pragma once

#include "ov/backend.h"
#include "ov/compat/glide_abi.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ov {
namespace input {

// Stable reason identifiers. Every Status::Unsupported carries one of these through
// reasonName() or InputBackend::lastError(); no mapping is dropped silently.
enum class Reason {
  None,
  InvalidArgument,
  InvalidSurface,
  InvalidFormat,
  DimensionMismatch,
  InvalidHandle,
  InvalidFvf,
  FvfMissingPosition,
  SpecularNotRepresentable,
  MultiTextureNotRepresentable,
  PerspectiveNotRepresentable,
  TexturePerspectiveNotRepresentable,
  ShadingNotRepresentable,
  LineStripNotRepresentable,
  PolygonNotRepresentable,
  UnknownPrimitive,
  UnknownRenderState,
  UnknownTextureStageState,
  TextureStageNotRepresentable,
  DepthFormatNotRepresentable,
  FogModeNotRepresentable,
  FilterMismatch,
  ColorMaskNotRepresentable,
  GlideStateNotRepresentable,
  BlendNotRepresentable,
  NoCpuMirror,
  FallbackPrimitiveNotRepresentable,
  BackendError,
  BackendUnavailable
};

const char *reasonName(Reason reason);
const char *statusName(Status status);

// Rasterizer has setters for most state but no getters. API shims keep the tracked
// values in this struct and pass it to the adapter; captureFromRasterizer() fills the
// fields that can be read back from a Rasterizer instance.
struct LegacyRasterizerState {
  Mat4 world = Mat4::identity();
  Mat4 view = Mat4::identity();
  Mat4 projection = Mat4::identity();
  Rect viewport{0, 0, 0, 0};
  Rect scissor{0, 0, 0, 0};
  CullMode cull = CullMode::None;
  BlendMode blend = BlendMode::None;
  TextureFilter filter = TextureFilter::Nearest;
  WrapMode wrap = WrapMode::Clamp;
  bool depthTest = false;
  bool depthWrite = false;
  u8 alphaTest = 0;
  bool fogEnabled = false;
  Color fogColor{0, 0, 0, 255};
  float fogStart = 0;
  float fogEnd = 1;
  Material material{};
  Color ambient{0, 0, 0, 255};
  std::array<Light, 8> lights{};
  std::array<bool, 8> lightEnabled{};
  Shading shading = Shading::Gouraud;
  u64 texture = 0;
};

void captureFromRasterizer(const Rasterizer &raster, LegacyRasterizerState *state);
Status mapRasterizerState(const LegacyRasterizerState &src, BackendState *dst,
                          Reason *reason = nullptr);

// D3D7/8/9 render-state numbers follow the published D3D ABI, not the numeric
// shortcuts used by the current in-tree shim (see docs/INPUT_BACKEND.md).
namespace d3d {
constexpr u32 RsAlphaBlendEnable = 11;
constexpr u32 RsFogEnable = 28;
constexpr u32 RsFogColor = 34;
constexpr u32 RsFogMode = 38;
constexpr u32 RsFogStart = 39;
constexpr u32 RsFogEnd = 40;
constexpr u32 RsZEnable = 7;
constexpr u32 RsZWriteEnable = 14;
constexpr u32 RsAlphaTestEnable = 15;
constexpr u32 RsAlphaRef = 16;
constexpr u32 RsSrcBlend = 19;
constexpr u32 RsDestBlend = 20;
constexpr u32 RsCullMode = 22;

constexpr u32 TssAddressU = 13;
constexpr u32 TssAddressV = 14;
constexpr u32 TssMinFilter = 17;
constexpr u32 TssMagFilter = 18;

constexpr u32 BlendZero = 1;
constexpr u32 BlendOne = 2;
constexpr u32 BlendSrcColor = 3;
constexpr u32 BlendInvSrcColor = 4;
constexpr u32 BlendSrcAlpha = 5;
constexpr u32 BlendInvSrcAlpha = 6;
constexpr u32 BlendDestAlpha = 7;
constexpr u32 BlendInvDestAlpha = 8;
constexpr u32 BlendDestColor = 9;
constexpr u32 BlendInvDestColor = 10;
constexpr u32 BlendSrcAlphaSat = 11;

constexpr u32 CullNone = 1;
constexpr u32 CullClockwise = 2;
constexpr u32 CullCounterClockwise = 3;

constexpr u32 FogLinear = 3;
constexpr u32 TexturePoint = 1;
constexpr u32 TextureLinear = 2;
constexpr u32 AddressWrap = 1;
constexpr u32 AddressClamp = 3;

constexpr u32 FormatA8R8G8B8 = 21;
constexpr u32 FormatX8R8G8B8 = 22;
constexpr u32 FormatR5G6B5 = 23;
constexpr u32 FormatX1R5G5B5 = 25;

constexpr u32 PointList = 1;
constexpr u32 LineList = 2;
constexpr u32 LineStrip = 3;
constexpr u32 TriangleList = 4;
constexpr u32 TriangleStrip = 5;
constexpr u32 TriangleFan = 6;
} // namespace d3d

struct D3DStateInput {
  LegacyRasterizerState base;
  std::array<u32, 512> render{};
  std::array<std::array<u32, 33>, 8> textureStage{};
  std::array<u64, 8> textures{};
};

Status mapD3DFormat(u32 d3dFormat, PixelFormat *format, Reason *reason = nullptr);
Status mapD3DPrimitive(u32 d3dPrimitive, BackendPrimitive *primitive,
                       Reason *reason = nullptr);
Status mapD3DBlendPair(u32 src, u32 dst, BlendMode *blend, Reason *reason = nullptr);
Status mapD3DState(const D3DStateInput &src, BackendState *dst, Reason *reason = nullptr);

struct GlideStateInput {
  FxI32 cullMode = GR_CULL_DISABLE;
  FxI32 depthMode = GR_DEPTHBUFFER_ZBUFFER;
  FxI32 depthFunction = GR_CMP_LESS;
  bool depthMask = true;
  FxI32 alphaFunction = GR_CMP_ALWAYS;
  GrAlpha_t alphaReference = 0;
  GrColor_t fogColor = 0;
  FxI32 fogMode = GR_FOG_DISABLE;
  FxI32 textureFilter = GR_TEXTUREFILTER_BILINEAR;
  FxI32 textureClamp = GR_TEXTURECLAMP_WRAP;
  FxI32 blendSrc = GR_BLEND_ZERO;
  FxI32 blendDst = GR_BLEND_ZERO;
  bool colorWrite = true;
  bool alphaWrite = true;
  int tmu = GR_TMU0;
  u64 texture = 0;
};

Status mapGlideState(const GlideStateInput &src, BackendState *dst, Reason *reason = nullptr);
Status mapGlidePrimitive(int glideMode, BackendPrimitive *primitive, Reason *reason = nullptr);

Status mapVertex(const Vertex &src, BackendVertex *dst, Reason *reason = nullptr);
Status mapGrVertex(const GrVertex &src, int width, int height, BackendVertex *dst,
                   Reason *reason = nullptr);
Status mapFvfVertices(const void *data, size_t bytes, size_t stride, u32 fvf,
                      std::vector<BackendVertex> *out, Reason *reason = nullptr);

Status convertSurfaceToArgb(const Surface &src, std::vector<u8> *out,
                            Reason *reason = nullptr);
Status convertArgbToSurface(const u8 *argb, int width, int height, Surface *dst,
                            Reason *reason = nullptr);

// Explicit software path: renders BackendVertices through ov::Rasterizer into a CPU
// Surface. It is never chosen implicitly by draw()/drawD3D()/drawGlide().
Status mapBackendStateToRasterizer(const BackendState &state, Shading shading,
                                   const Surface *texture, Rasterizer *target,
                                   Reason *reason = nullptr);
Status drawSoftwareFallback(const BackendState &state, Shading shading,
                            const Surface *texture, BackendPrimitive primitive,
                            const BackendVertex *vertices, size_t count, Surface *target,
                            Reason *reason = nullptr);

struct StateSnapshot {
  BackendState backend;
  Shading shading = Shading::Gouraud;
  bool valid = false;
};

class InputBackend {
public:
  explicit InputBackend(std::unique_ptr<Backend> backend);
  ~InputBackend();

  InputBackend(const InputBackend &) = delete;
  InputBackend &operator=(const InputBackend &) = delete;

  Backend *backend() const { return backend_.get(); }
  BackendKind kind() const;
  const char *pathName() const;

  Status initialize(int width, int height, PixelFormat format = PixelFormat::ARGB8888,
                    const char **reason = nullptr);

  Status createTexture(const Surface &surface, u64 *handle, const char **reason = nullptr);
  Status updateTexture(u64 handle, const Surface &surface, const char **reason = nullptr);
  Status uploadVertices(const Vertex *vertices, size_t count, u64 *handle,
                        const char **reason = nullptr);
  Status uploadFvfVertices(const void *data, size_t bytes, size_t stride, u32 fvf,
                           u64 *handle, const char **reason = nullptr);
  Status uploadGrVertices(const GrVertex *vertices, size_t count, int width, int height,
                          u64 *handle, const char **reason = nullptr);
  Status destroyResource(u64 handle, const char **reason = nullptr);

  Status setState(const BackendState &state, Shading shading = Shading::Gouraud,
                  const char **reason = nullptr);
  Status applyRasterizerState(const LegacyRasterizerState &state,
                              const char **reason = nullptr);
  Status applyD3DState(const D3DStateInput &state, const char **reason = nullptr);
  Status applyGlideState(const GlideStateInput &state, const char **reason = nullptr);
  Status captureState(StateSnapshot *snapshot, const char **reason = nullptr);
  Status restoreState(const StateSnapshot &snapshot, const char **reason = nullptr);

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

  const char *lastError() const { return lastError_.c_str(); }
  size_t textureCount() const { return textures_.size(); }
  size_t bufferVertexCount(u64 handle) const;

private:
  Status fail(Status status, Reason reason, const char **out) const;
  Status forward(Status status, const char **out) const;
  bool validTexture(u64 handle) const;
  bool validBuffer(u64 handle) const;

  std::unique_ptr<Backend> backend_;
  std::unordered_set<u64> textures_;
  std::unordered_map<u64, std::vector<BackendVertex>> buffers_;
  mutable std::string lastError_;
  Shading shading_ = Shading::Gouraud;
};

// Hardware-preferred entry point. These wrappers are inline so callers that only
// use dependency-injected InputBackend do not need to link the backend factory.
// Link the translation unit providing createBackend()/createBestBackend() when
// calling them; createBestBackend() already falls back to software and reports the
// selected kind and reason through its out parameters.
inline std::unique_ptr<InputBackend> createBestInputBackend(BackendKind *selected = nullptr,
                                                            const char **reason = nullptr) {
  auto backend = ov::createBestBackend(selected, reason);
  if (!backend)
    return nullptr;
  return std::unique_ptr<InputBackend>(new InputBackend(std::move(backend)));
}

inline std::unique_ptr<InputBackend> createSoftwareInputBackend() {
  auto backend = ov::createBackend(BackendKind::Software);
  if (!backend)
    return nullptr;
  return std::unique_ptr<InputBackend>(new InputBackend(std::move(backend)));
}

} // namespace input
} // namespace ov
