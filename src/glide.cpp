#include "ov/compat/glide_abi.h"
#include "ov/backend.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr FxI32 kCmpLEqual = 3;

constexpr FxU32 kTexFmtArgb1555 = 0;
constexpr FxU32 kTexFmtArgb4444 = 1;
constexpr FxU32 kTexFmtIndex8 = 3;
constexpr FxU32 kTexFmtRgb565 = 4;
constexpr FxU32 kTexFmtArgb8888 = 5;
constexpr FxU32 kTexFmtAlIntensity88 = 6;

// SDK 2.x GrLfbWriteMode_t / GrLfbSrcFmt_t numeric values.
constexpr FxU32 kLfbFmt565 = 0;    // GR_LFBWRITEMODE_565 / GR_LFB_SRC_FMT_565
constexpr FxU32 kLfbFmt555 = 1;    // GR_LFBWRITEMODE_555 / GR_LFB_SRC_FMT_555
constexpr FxU32 kLfbFmt1555 = 2;   // GR_LFBWRITEMODE_1555 / GR_LFB_SRC_FMT_1555
constexpr FxU32 kLfbFmt888 = 4;    // GR_LFBWRITEMODE_888 / GR_LFB_SRC_FMT_888
constexpr FxU32 kLfbFmt8888 = 5;   // GR_LFBWRITEMODE_8888 / GR_LFB_SRC_FMT_8888

constexpr int kMaxLayoutOffset = 255;
constexpr size_t kFogEntries = 64;

// Glide 2.x SDK layouts (grGlideInit/guDrawTriangleWithClip return void in 2.x/3.x;
// grSstWinOpen/FxBool, grSstWinClose/void, grGet/FxBool, grBufferClear/FxU16 depth,
// grBufferSwap/int, grVertexLayout void(FxU32,FxI32,FxU32) follow 2.x where 2.x/3.x conflict).
using GrTexInfoLocal = GrTexInfo;
using GrLfbInfoLocal = GrLfbInfo_t;

struct Resource {
  enum class Type { Texture, Buffer };
  Type type = Type::Buffer;
  std::shared_ptr<ov::Surface> texture;
  std::vector<unsigned char> bytes;
};

ov::u8 toByte(float value) {
  if (!std::isfinite(value))
    return 0;
  return static_cast<ov::u8>(std::min(255.0f, std::max(0.0f, value)));
}

ov::Color grColor(GrColor_t value, GrAlpha_t alpha) {
  return {static_cast<ov::u8>(value >> 16), static_cast<ov::u8>(value >> 8),
          static_cast<ov::u8>(value), alpha};
}

ov::Color decodeTexel(FxU32 format, const unsigned char *src, const std::array<FxU32, 256> &palette) {
  auto q555 = [](unsigned v) { return static_cast<ov::u8>(v * 255 / 31); };
  auto q565g = [](unsigned v) { return static_cast<ov::u8>(v * 255 / 63); };
  auto q444 = [](unsigned v) { return static_cast<ov::u8>(v * 17); };
  switch (format) {
  case kTexFmtArgb8888:
    return {src[2], src[1], src[0], src[3]};
  case kTexFmtRgb565: {
    const FxU16 v = static_cast<FxU16>(src[0] | (src[1] << 8));
    return {q555(v >> 11), q565g((v >> 5) & 0x3f), q555(v & 0x1f), 255};
  }
  case kTexFmtArgb1555: {
    const FxU16 v = static_cast<FxU16>(src[0] | (src[1] << 8));
    return {q555((v >> 10) & 0x1f), q555((v >> 5) & 0x1f), q555(v & 0x1f),
            static_cast<ov::u8>(v & 0x8000 ? 255 : 0)};
  }
  case kTexFmtArgb4444: {
    const FxU16 v = static_cast<FxU16>(src[0] | (src[1] << 8));
    return {q444((v >> 8) & 0xf), q444((v >> 4) & 0xf), q444(v & 0xf), q444(v >> 12)};
  }
  case kTexFmtIndex8: {
    const FxU32 packed = palette[src[0]];
    return {static_cast<ov::u8>(packed >> 16), static_cast<ov::u8>(packed >> 8),
            static_cast<ov::u8>(packed), static_cast<ov::u8>(packed >> 24)};
  }
  case kTexFmtAlIntensity88:
    return {src[1], src[1], src[1], src[0]};
  default:
    return {255, 0, 255, 255};
  }
}

size_t bytesPerTexel(FxU32 format) {
  switch (format) {
  case kTexFmtRgb565:
  case kTexFmtArgb1555:
  case kTexFmtArgb4444:
    return 2;
  case kTexFmtIndex8:
    return 1;
  default:
    return 4;
  }
}

void writeLfbPixel(unsigned char *dst, FxU32 format, const ov::Color &c) {
  switch (format) {
  case kLfbFmt565: {
    const FxU16 v = static_cast<FxU16>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
    dst[0] = static_cast<unsigned char>(v);
    dst[1] = static_cast<unsigned char>(v >> 8);
    break;
  }
  case kLfbFmt555:
  case kLfbFmt1555: {
    const FxU16 v = static_cast<FxU16>((c.a >= 128 ? 0x8000 : 0) | ((c.r >> 3) << 10) |
                                       ((c.g >> 3) << 5) | (c.b >> 3));
    dst[0] = static_cast<unsigned char>(v);
    dst[1] = static_cast<unsigned char>(v >> 8);
    break;
  }
  case kLfbFmt888:
    dst[0] = c.r;
    dst[1] = c.g;
    dst[2] = c.b;
    break;
  case kLfbFmt8888:
  default:
    dst[0] = c.b;
    dst[1] = c.g;
    dst[2] = c.r;
    dst[3] = c.a;
    break;
  }
}

ov::Color readLfbPixel(const unsigned char *src, FxU32 format) {
  switch (format) {
  case kLfbFmt565: {
    const FxU16 v = static_cast<FxU16>(src[0] | (src[1] << 8));
    return {static_cast<ov::u8>((v >> 11) * 255 / 31),
            static_cast<ov::u8>(((v >> 5) & 0x3f) * 255 / 63),
            static_cast<ov::u8>((v & 0x1f) * 255 / 31), 255};
  }
  case kLfbFmt555:
  case kLfbFmt1555: {
    const FxU16 v = static_cast<FxU16>(src[0] | (src[1] << 8));
    return {static_cast<ov::u8>(((v >> 10) & 0x1f) * 255 / 31),
            static_cast<ov::u8>(((v >> 5) & 0x1f) * 255 / 31),
            static_cast<ov::u8>((v & 0x1f) * 255 / 31),
            static_cast<ov::u8>(v & 0x8000 ? 255 : 0)};
  }
  case kLfbFmt888:
    return {src[0], src[1], src[2], 255};
  case kLfbFmt8888:
  default:
    return {src[2], src[1], src[0], src[3]};
  }
}

size_t bytesPerLfbPixel(FxU32 format) {
  switch (format) {
  case kLfbFmt565:
  case kLfbFmt555:
  case kLfbFmt1555:
    return 2;
  case kLfbFmt888:
    return 3;
  case kLfbFmt8888:
  default:
    return 4;
  }
}

class SoftwareBackend final : public ov::Backend {
public:
  explicit SoftwareBackend(ov::Surface &surface) : surface_(surface), raster_(surface) {}

  ov::BackendKind kind() const override { return ov::BackendKind::Software; }

  ov::Status initialize(const ov::BackendDesc &desc) override {
    if (desc.width <= 0 || desc.height <= 0)
      return ov::Status::InvalidArgument;
    if (surface_.width() != desc.width || surface_.height() != desc.height ||
        surface_.format() != desc.format)
      if (!surface_.create(desc.width, desc.height, desc.format))
        return ov::Status::OutOfMemory;
    raster_.resize();
    return ov::Status::Ok;
  }

  bool available() const override { return surface_.valid(); }
  const char *unavailableReason() const override { return nullptr; }

  ov::Status createTexture(int width, int height, ov::PixelFormat format, const void *data,
                           ov::u64 *handle) override {
    if (!handle || width <= 0 || height <= 0 || width > 8192 || height > 8192)
      return ov::Status::InvalidArgument;
    auto texture = std::make_shared<ov::Surface>(width, height, format);
    if (!texture->valid())
      return ov::Status::OutOfMemory;
    if (data) {
      const size_t rowBytes = static_cast<size_t>(width) * ov::bytesPerPixel(format);
      const auto *src = static_cast<const unsigned char *>(data);
      for (int y = 0; y < height; ++y)
        std::memcpy(texture->row(y), src + static_cast<size_t>(y) * rowBytes, rowBytes);
    }
    const ov::u64 id = nextHandle_++;
    resources_.emplace(id, Resource{Resource::Type::Texture, std::move(texture), {}});
    *handle = id;
    return ov::Status::Ok;
  }

  ov::Status updateTexture(ov::u64 handle, int width, int height, const void *data) override {
    auto it = resources_.find(handle);
    if (it == resources_.end() || it->second.type != Resource::Type::Texture)
      return ov::Status::InvalidArgument;
    auto &texture = it->second.texture;
    if (texture->width() != width || texture->height() != height)
      if (!texture->create(width, height, texture->format()))
        return ov::Status::OutOfMemory;
    if (data) {
      const size_t rowBytes = static_cast<size_t>(width) * ov::bytesPerPixel(texture->format());
      const auto *src = static_cast<const unsigned char *>(data);
      for (int y = 0; y < height; ++y)
        std::memcpy(texture->row(y), src + static_cast<size_t>(y) * rowBytes, rowBytes);
    }
    return ov::Status::Ok;
  }

  ov::Status createBuffer(const void *data, size_t bytes, ov::u64 *handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    Resource resource;
    resource.type = Resource::Type::Buffer;
    if (data && bytes)
      resource.bytes.assign(static_cast<const unsigned char *>(data),
                            static_cast<const unsigned char *>(data) + bytes);
    const ov::u64 id = nextHandle_++;
    resources_.emplace(id, std::move(resource));
    *handle = id;
    return ov::Status::Ok;
  }

  ov::Status updateBuffer(ov::u64 handle, const void *data, size_t bytes) override {
    auto it = resources_.find(handle);
    if (it == resources_.end() || it->second.type != Resource::Type::Buffer || !data)
      return ov::Status::InvalidArgument;
    it->second.bytes.assign(static_cast<const unsigned char *>(data),
                            static_cast<const unsigned char *>(data) + bytes);
    return ov::Status::Ok;
  }

  ov::Status destroyResource(ov::u64 handle) override {
    return resources_.erase(handle) ? ov::Status::Ok : ov::Status::InvalidArgument;
  }

  ov::Status saveState(ov::BackendState *state) const override {
    if (!state)
      return ov::Status::InvalidArgument;
    ov::BackendState out;
    out.world = world_;
    out.view = view_;
    out.projection = projection_;
    out.viewport = raster_.viewport();
    out.scissor = scissor_;
    out.cull = cull_;
    out.blend = blend_;
    out.filter = filter_;
    out.wrap = wrap_;
    out.depthTest = depthTest_;
    out.depthWrite = depthWrite_;
    out.alphaTest = alphaTest_;
    out.fogEnabled = fog_;
    out.fogColor = fogColor_;
    out.fogStart = fogStart_;
    out.fogEnd = fogEnd_;
    out.texture = texture_;
    *state = out;
    return ov::Status::Ok;
  }

  ov::Status restoreState(const ov::BackendState &state) override {
    world_ = state.world;
    view_ = state.view;
    projection_ = state.projection;
    raster_.setTransform(ov::TransformState::World, world_);
    raster_.setTransform(ov::TransformState::View, view_);
    raster_.setTransform(ov::TransformState::Projection, projection_);
    raster_.setViewport(state.viewport);
    scissor_ = state.scissor;
    raster_.setScissor(scissor_);
    cull_ = state.cull;
    blend_ = state.blend;
    filter_ = state.filter;
    wrap_ = state.wrap;
    depthTest_ = state.depthTest;
    depthWrite_ = state.depthWrite;
    alphaTest_ = state.alphaTest;
    fog_ = state.fogEnabled;
    fogColor_ = state.fogColor;
    fogStart_ = state.fogStart;
    fogEnd_ = state.fogEnd;
    texture_ = state.texture;
    raster_.setCullMode(cull_);
    raster_.setBlendMode(blend_);
    raster_.setTextureFilter(filter_);
    raster_.setWrapMode(wrap_);
    raster_.setDepthTest(depthTest_);
    raster_.setDepthWrite(depthWrite_);
    raster_.setAlphaTest(alphaTest_);
    raster_.setFog(fog_, fogColor_, fogStart_, fogEnd_);
    raster_.setTexture(textureHandleValid(texture_) ? resources_.at(texture_).texture.get()
                                                    : nullptr);
    return ov::Status::Ok;
  }

  ov::Status clear(const ov::Color &color, float depth) override {
    raster_.clear(color, depth);
    return ov::Status::Ok;
  }

  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *vertices, size_t count,
                  ov::u64 vertexBuffer, const ov::u32 *indices, size_t indexCount) override {
    const ov::BackendVertex *input = vertices;
    size_t inputCount = count;
    std::vector<ov::BackendVertex> gathered;
    if (vertexBuffer) {
      const auto it = resources_.find(vertexBuffer);
      if (it == resources_.end() || it->second.type != Resource::Type::Buffer)
        return ov::Status::InvalidArgument;
      gathered.resize(it->second.bytes.size() / sizeof(ov::BackendVertex));
      if (!gathered.empty())
        std::memcpy(gathered.data(), it->second.bytes.data(),
                    gathered.size() * sizeof(ov::BackendVertex));
      input = gathered.data();
      inputCount = gathered.size();
    }
    if (indices && indexCount) {
      if (!input)
        return ov::Status::InvalidArgument;
      gathered.reserve(indexCount);
      for (size_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= inputCount)
          return ov::Status::InvalidArgument;
        gathered.push_back(input[indices[i]]);
      }
      input = gathered.data();
      inputCount = indexCount;
    }
    if (!input || inputCount == 0)
      return ov::Status::InvalidArgument;

    std::vector<ov::Vertex> converted;
    converted.reserve(inputCount);
    for (size_t i = 0; i < inputCount; ++i) {
      const ov::BackendVertex &v = input[i];
      converted.push_back({v.position, v.normal, v.diffuse, v.u, v.v});
    }
    switch (primitive) {
    case ov::BackendPrimitive::PointList:
      raster_.drawPoints(converted.data(), converted.size());
      break;
    case ov::BackendPrimitive::LineList:
      raster_.drawLines(converted.data(), converted.size());
      break;
    case ov::BackendPrimitive::TriangleList:
      raster_.drawTriangles(converted.data(), converted.size());
      break;
    case ov::BackendPrimitive::TriangleStrip:
      for (size_t i = 0; i + 2 < converted.size(); ++i)
        raster_.drawTriangles(&converted[i], 3);
      break;
    case ov::BackendPrimitive::TriangleFan:
      for (size_t i = 1; i + 1 < converted.size(); ++i) {
        const ov::Vertex fan[3] = {converted[0], converted[i], converted[i + 1]};
        raster_.drawTriangles(fan, 3);
      }
      break;
    }
    return ov::Status::Ok;
  }

  ov::Status present() override {
    raster_.flush();
    return ov::Status::Ok;
  }

  ov::Surface *frontSurface() override { return &surface_; }
  ov::Surface *backSurface() const { return &surface_; }

private:
  bool textureHandleValid(ov::u64 handle) const {
    const auto it = resources_.find(handle);
    return it != resources_.end() && it->second.type == Resource::Type::Texture && it->second.texture;
  }

  ov::Surface &surface_;
  ov::Rasterizer raster_;
  std::map<ov::u64, Resource> resources_;
  ov::u64 nextHandle_ = 1;
  ov::Mat4 world_ = ov::Mat4::identity();
  ov::Mat4 view_ = ov::Mat4::identity();
  ov::Mat4 projection_ = ov::Mat4::identity();
  ov::Rect scissor_{0, 0, 0, 0};
  ov::CullMode cull_ = ov::CullMode::None;
  ov::BlendMode blend_ = ov::BlendMode::None;
  ov::TextureFilter filter_ = ov::TextureFilter::Nearest;
  ov::WrapMode wrap_ = ov::WrapMode::Clamp;
  bool depthTest_ = false;
  bool depthWrite_ = false;
  ov::u8 alphaTest_ = 0;
  bool fog_ = false;
  ov::Color fogColor_{0, 0, 0, 255};
  float fogStart_ = 0;
  float fogEnd_ = 1;
  ov::u64 texture_ = 0;
};

struct LayoutField {
  bool overrideEnabled = false;
  FxI32 offset = 0;
};

struct Size {
  int width;
  int height;
};

Size resolutionSize(FxU32 res) {
  switch (res) {
  case 0x0: return {320, 200};
  case 0x1: return {320, 240};
  case 0x2: return {400, 256};
  case 0x3: return {512, 384};
  case 0x4: return {640, 200};
  case 0x5: return {640, 350};
  case 0x6: return {640, 400};
  case 0x7: return {640, 480};
  case 0x8: return {800, 600};
  case 0x9: return {960, 720};
  case 0xa: return {856, 480};
  case 0xb: return {512, 256};
  case 0xC: return {1024, 768};
  case 0xD: return {1280, 1024};
  case 0xE: return {1600, 1200};
  case 0xF: return {400, 300};
  default: {
    // shortcut: packed (width<<16|height) values work up to 8192 per axis; unknown enums fall back to 640x480
    const int width = static_cast<int>(res >> 16);
    const int height = static_cast<int>(res & 0xffffu);
    if (width > 0 && height > 0 && width <= 8192 && height <= 8192)
      return {width, height};
    return {640, 480};
  }
  }
}

struct GlideState {
  GlideState() {
    fogTable.fill(255);
    viewport = {0, 0, target.width(), target.height()};
    scissor = viewport;
  }

  ov::Surface target{640, 480, ov::PixelFormat::ARGB8888};
  std::unique_ptr<ov::Backend> backend;
  ov::BackendKind backendKind = ov::BackendKind::Software;
  std::string backendReason = "backend not initialized";
  std::string lastError;
  bool initialized = false;
  ov::Rect viewport{0, 0, 0, 0};
  ov::Rect scissor{0, 0, 0, 0};
  std::array<LayoutField, GR_VERTEX_OOW_TMU1_OFFSET + 1> layout{};
  FxI32 blendFunctions[4] = {GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO};
  bool colorRGB = true;
  // shortcut: alpha writes cannot be isolated by the rasterizer; the flag is stored but not applied
  bool colorAlpha = true;
  FxI32 cullMode = GR_CULL_DISABLE;
  FxI32 depthMode = GR_DEPTHBUFFER_ZBUFFER;
  FxI32 depthFunction = GR_CMP_LESS;
  bool depthMask = true;
  bool depthInvert = false;
  FxI32 alphaFunction = GR_CMP_ALWAYS;
  GrAlpha_t alphaReference = 0;
  bool alphaInvert = false;
  GrColor_t fogColorValue = 0;
  FxI32 fogMode = GR_FOG_DISABLE;
  float fogStateStart = 0.0f;
  float fogStateEnd = 1.0f;
  std::array<FxU8, kFogEntries> fogTable{};
  bool fogTableSet = false;
  FxI32 textureFilter[2] = {GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR};
  FxI32 textureClamp[2] = {GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_WRAP};
  FxU32 textureAddress[2] = {GR_NULL_HANDLE, GR_NULL_HANDLE};
  ov::u64 textureHandle[2] = {0, 0};
  int activeTmu = GR_TMU0;
  std::map<FxU32, ov::u64> textureByAddress;
  std::array<FxU32, 256> palette{};
  bool multibase[2] = {FXFALSE, FXFALSE};
  float lodBias[2] = {0.0f, 0.0f};
  int swaps = 0;
  int swapInterval = 0;
  GrAlpha_t lfbAlpha = 255;
  FxU16 lfbDepth = GR_ZDEPTHVALUE_FARTHEST;
  bool locked = false;
  GrBuffer_t lockedBuffer = GR_BUFFER_FRONTBUFFER;
  FxU32 lockedFormat = kLfbFmt8888;
  GrLfbInfo_t *lockedInfo = nullptr;
  FxU32 lockedWidth = 0;
  FxU32 lockedHeight = 0;
  std::vector<unsigned char> lockedCopy;
};

GlideState &state() {
  static GlideState instance;
  return instance;
}

std::mutex &stateMutex() {
  static std::mutex mutex;
  return mutex;
}

void setErrorLocked(const char *message) { state().lastError = message; }

ov::BlendMode blendMode(GlideState &s) {
  const FxI32 src = s.blendFunctions[0];
  const FxI32 dst = s.blendFunctions[1];
  if (src == GR_BLEND_SRC_ALPHA && dst == GR_BLEND_ONE_MINUS_SRC_ALPHA)
    return ov::BlendMode::Alpha;
  if (src == GR_BLEND_ONE && dst == GR_BLEND_ONE)
    return ov::BlendMode::Additive;
  if (src == GR_BLEND_DST_COLOR && dst == GR_BLEND_ZERO)
    return ov::BlendMode::Multiply;
  if ((src == GR_BLEND_ZERO && (dst == GR_BLEND_ZERO || dst == GR_BLEND_ONE)) ||
      (src == GR_BLEND_ONE && dst == GR_BLEND_ZERO))
    return ov::BlendMode::None;
  // shortcut: other factor pairs are not representable by the rasterizer and fall back to no blend
  setErrorLocked("unsupported Glide blend factor pair; using no blending");
  return ov::BlendMode::None;
}

void applyFogLocked(GlideState &s) {
  float start = 0.0f;
  float end = 1.0f;
  if (s.fogTableSet) {
    size_t first = kFogEntries;
    size_t last = 0;
    for (size_t i = 0; i < kFogEntries; ++i) {
      if (s.fogTable[i] > 0)
        first = std::min(first, i);
      if (s.fogTable[i] < 255)
        last = i;
    }
    if (first < kFogEntries)
      start = static_cast<float>(first) / static_cast<float>(kFogEntries - 1);
    end = last + 1 == kFogEntries ? 1.0f
                                  : static_cast<float>(last + 1) / static_cast<float>(kFogEntries - 1);
    if (end < start)
      end = start;
  }
  s.fogStateStart = start;
  s.fogStateEnd = end;
}

void syncBackendState(GlideState &s) {
  if (!s.initialized || !s.backend)
    return;
  ov::BackendState stateToApply;
  if (s.backend->saveState(&stateToApply) != ov::Status::Ok)
    setErrorLocked("backend saveState failed; applying Glide state directly");

  stateToApply.viewport = s.viewport;
  stateToApply.scissor = s.scissor;
  stateToApply.cull = s.cullMode == GR_CULL_NEGATIVE
                          ? ov::CullMode::Clockwise
                          : (s.cullMode == GR_CULL_POSITIVE ? ov::CullMode::CounterClockwise
                                                            : ov::CullMode::None);
  stateToApply.blend = blendMode(s);
  const int tmu = s.activeTmu == GR_TMU1 ? 1 : 0;
  stateToApply.filter = s.textureFilter[tmu] == GR_TEXTUREFILTER_POINT_SAMPLED
                            ? ov::TextureFilter::Nearest
                            : ov::TextureFilter::Bilinear;
  stateToApply.wrap = s.textureClamp[tmu] == GR_TEXTURECLAMP_WRAP ? ov::WrapMode::Repeat
                                                                  : ov::WrapMode::Clamp;
  stateToApply.depthTest = s.depthMode != GR_DEPTHBUFFER_DISABLE &&
                           s.depthFunction != GR_CMP_ALWAYS;
  stateToApply.depthWrite = s.depthMode != GR_DEPTHBUFFER_DISABLE && s.depthMask;
  int alphaThreshold = s.alphaFunction == GR_CMP_ALWAYS ? 0 : s.alphaReference;
  if (s.alphaFunction == GR_CMP_GREATER && s.alphaReference < 255)
    alphaThreshold = s.alphaReference + 1;
  if (s.alphaFunction == GR_CMP_LESS && s.alphaReference > 0)
    alphaThreshold = s.alphaReference - 1;
  stateToApply.alphaTest = static_cast<ov::u8>(
      s.alphaInvert ? 255 - alphaThreshold : alphaThreshold);
  stateToApply.fogEnabled = s.fogMode != GR_FOG_DISABLE;
  stateToApply.fogColor = grColor(s.fogColorValue, 255);
  stateToApply.fogStart = s.fogStateStart;
  stateToApply.fogEnd = s.fogStateEnd;
  stateToApply.texture = s.textureHandle[tmu];

  if (s.backend->restoreState(stateToApply) != ov::Status::Ok)
    setErrorLocked("backend restoreState failed");
}

ov::BackendVertex readVertex(const void *ptr, const GlideState &s) {
  ov::BackendVertex out;
  auto word = [ptr](int index) {
    FxU32 bits = 0;
    const auto *bytes = static_cast<const unsigned char *>(ptr);
    std::memcpy(&bits, bytes + static_cast<size_t>(index) * sizeof(FxU32), sizeof(bits));
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  };
  int configuredWords = 0;
  for (const LayoutField &f : s.layout)
    if (f.overrideEnabled)
      configuredWords = std::max(configuredWords, f.offset + 1);
  auto field = [&](int param) {
    const LayoutField &layout = s.layout[static_cast<size_t>(param)];
    const int offset = layout.overrideEnabled ? layout.offset : param;
    // Canonical slots past the configured range are absent from a partial custom vertex.
    if (offset < 0 || offset > kMaxLayoutOffset ||
        (!layout.overrideEnabled && configuredWords != 0 && offset >= configuredWords))
      return 0.0f;
    return word(offset);
  };
  auto enabled = [&](int param) { return s.layout[static_cast<size_t>(param)].overrideEnabled; };

  const float width = static_cast<float>(s.target.width());
  const float height = static_cast<float>(s.target.height());
  out.position.x = field(GR_VERTEX_X_OFFSET) / width * 2.0f - 1.0f;
  out.position.y = 1.0f - field(GR_VERTEX_Y_OFFSET) / height * 2.0f;
  float depth = field(GR_VERTEX_Z_OFFSET);
  if (s.depthMode == GR_DEPTHBUFFER_WBUFFER && enabled(GR_VERTEX_OOW_OFFSET)) {
    const float oow = std::clamp(field(GR_VERTEX_OOW_OFFSET), 0.0f, 1.0f);
    depth = 1.0f - oow;
  }
  if (s.depthInvert)
    depth = 1.0f - depth;
  out.position.z = 2.0f * std::clamp(depth, 0.0f, 1.0f) - 1.0f;
  out.position.w = 1.0f;
  out.diffuse = {toByte(field(GR_VERTEX_R_OFFSET)), toByte(field(GR_VERTEX_G_OFFSET)),
                 toByte(field(GR_VERTEX_B_OFFSET)), toByte(field(GR_VERTEX_A_OFFSET))};
  if (s.alphaInvert)
    out.diffuse.a = static_cast<ov::u8>(255 - out.diffuse.a);

  const int tmu = s.activeTmu == GR_TMU1 ? GR_TMU1 : GR_TMU0;
  const int sowParam = tmu == GR_TMU0 ? GR_VERTEX_SOW_TMU0_OFFSET : GR_VERTEX_SOW_TMU1_OFFSET;
  const int towParam = tmu == GR_TMU0 ? GR_VERTEX_TOW_TMU0_OFFSET : GR_VERTEX_TOW_TMU1_OFFSET;
  const int oowParam = tmu == GR_TMU0 ? GR_VERTEX_OOW_TMU0_OFFSET : GR_VERTEX_OOW_TMU1_OFFSET;
  float divisor = 1.0f;
  if (enabled(oowParam)) {
    const float oow = field(oowParam);
    if (std::isfinite(oow) && std::abs(oow) > 1e-6f)
      divisor = oow;
  }
  out.u = field(sowParam) / divisor;
  out.v = field(towParam) / divisor;
  return out;
}

void submitLocked(GlideState &s, ov::BackendPrimitive primitive,
                  const std::vector<ov::BackendVertex> &vertices, ov::u64 vertexBuffer = 0) {
  if (!s.initialized || !s.backend || !s.colorRGB || vertices.empty() ||
      s.alphaFunction == GR_CMP_NEVER || s.depthFunction == GR_CMP_NEVER ||
      (s.alphaFunction == GR_CMP_LESS && s.alphaReference == 0))
    return;
  syncBackendState(s);
  const ov::BackendVertex *data = vertexBuffer ? nullptr : vertices.data();
  const size_t count = vertexBuffer ? 0 : vertices.size();
  if (s.backend->draw(primitive, data, count, vertexBuffer) != ov::Status::Ok)
    setErrorLocked("backend draw failed");
}

ov::BackendPrimitive primitiveFor(FxU32 mode) {
  switch (mode) {
  case GR_POINTS: return ov::BackendPrimitive::PointList;
  case GR_LINES: return ov::BackendPrimitive::LineList;
  case GR_TRIANGLES: return ov::BackendPrimitive::TriangleList;
  case GR_TRIANGLE_STRIP: return ov::BackendPrimitive::TriangleStrip;
  case GR_TRIANGLE_FAN:
  case GR_POLYGON: return ov::BackendPrimitive::TriangleFan;
  default: return ov::BackendPrimitive::PointList;
  }
}

bool validPrimitive(FxU32 mode) {
  return mode <= GR_TRIANGLES;
}

void drawVertexListLocked(GlideState &s, FxU32 mode, const std::vector<ov::BackendVertex> &vertices) {
  if (!validPrimitive(mode) || vertices.empty())
    return;
  if (mode == GR_LINE_STRIP) {
    for (size_t i = 0; i + 1 < vertices.size(); ++i)
      submitLocked(s, ov::BackendPrimitive::LineList, {vertices[i], vertices[i + 1]});
    return;
  }
  ov::u64 buffer = 0;
  if (s.backend && s.initialized) {
    if (s.backend->createBuffer(vertices.data(), vertices.size() * sizeof(ov::BackendVertex),
                                &buffer) != ov::Status::Ok) {
      setErrorLocked("backend createBuffer failed; submitting vertices directly");
      buffer = 0;
    }
  }
  submitLocked(s, primitiveFor(mode), vertices, buffer);
  if (buffer && s.backend)
    s.backend->destroyResource(buffer);
}

ov::Surface *cpuSurface(GlideState &s, GrBuffer_t buffer) {
  if (!s.backend)
    return nullptr;
  if (auto *software = dynamic_cast<SoftwareBackend *>(s.backend.get()))
    return software->backSurface();
  // hardware back buffers are not CPU readable through Glide; only the front mirror is
  return buffer == GR_BUFFER_FRONTBUFFER ? s.backend->frontSurface() : nullptr;
}

void resetEffectsLocked(GlideState &s) {
  s.colorRGB = s.colorAlpha = true;
  s.blendFunctions[0] = s.blendFunctions[1] = s.blendFunctions[2] = s.blendFunctions[3] =
      GR_BLEND_ZERO;
  s.cullMode = GR_CULL_DISABLE;
  s.depthMode = GR_DEPTHBUFFER_ZBUFFER;
  s.depthFunction = GR_CMP_LESS;
  s.depthInvert = false;
  s.depthMask = true;
  s.alphaFunction = GR_CMP_ALWAYS;
  s.alphaReference = 0;
  s.alphaInvert = false;
  s.fogColorValue = 0;
  s.fogMode = GR_FOG_DISABLE;
  s.textureFilter[0] = s.textureFilter[1] = GR_TEXTUREFILTER_BILINEAR;
  s.textureClamp[0] = s.textureClamp[1] = GR_TEXTURECLAMP_WRAP;
  s.textureAddress[0] = s.textureAddress[1] = GR_NULL_HANDLE;
  s.textureHandle[0] = s.textureHandle[1] = 0;
  s.activeTmu = GR_TMU0;
  s.lodBias[0] = s.lodBias[1] = 0.0f;
  s.multibase[0] = s.multibase[1] = FXFALSE;
  applyFogLocked(s);
  syncBackendState(s);
}

FxU32 textureBytes(FxU8 smallLod, FxU8 largeLod, FxU8 aspect, FxU8 format) {
  if (largeLod > 13 || smallLod > largeLod || aspect > 7)
    return 0;
  FxU32 total = 0;
  for (int lod = static_cast<int>(largeLod); lod >= static_cast<int>(smallLod); --lod) {
    const FxU32 width = 1u << lod;
    const FxU32 height = std::max(1u, width >> std::min<unsigned>(aspect, 4));
    total += width * height * static_cast<FxU32>(bytesPerTexel(format));
  }
  return total;
}

} // namespace

extern "C" {

void FX_CALL grGlideInit(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.backend.reset();
  s.backendKind = ov::BackendKind::Software;
  s.backendReason = "no hardware backend implementation is linked";
  ov::BackendKind selected = ov::BackendKind::Software;
  const char *reason = nullptr;
  std::unique_ptr<ov::Backend> candidate = ov::createBestBackend(&selected, &reason);
  if (reason)
    s.backendReason = reason;
  // Need the internal software backend for its CPU-visible LFB mirror; a
  // factory-provided software backend keeps that mirror private.
  if (candidate && selected != ov::BackendKind::Software && candidate->available()) {
    s.backend = std::move(candidate);
    s.backendKind = selected;
    s.backendReason = reason ? reason : "hardware backend selected";
  }
  if (!s.backend)
    s.backend.reset(new SoftwareBackend(s.target));
  const ov::BackendDesc initialDesc{s.target.width(), s.target.height(),
                                    ov::PixelFormat::ARGB8888};
  if (s.backend->initialize(initialDesc) != ov::Status::Ok) {
    setErrorLocked("backend initialize failed; falling back to software");
    s.backend.reset(new SoftwareBackend(s.target));
    s.backendKind = ov::BackendKind::Software;
    if (s.backend->initialize(initialDesc) != ov::Status::Ok)
      return;
  }
  s.initialized = true;
  s.lastError.clear();
  resetEffectsLocked(s);
}

void FX_CALL grGlideShutdown(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.initialized = false;
  s.locked = false;
  s.lockedInfo = nullptr;
  s.lockedCopy.clear();
  s.lockedWidth = 0;
  s.lockedHeight = 0;
  s.backend.reset();
  s.lastError.clear();
}

FxBool FX_CALL grSstWinOpen(FxU32 hWnd, FxU32 res, FxU32 refresh, FxU32 color_format, FxU32 origin,
                    int nColBuffers, int nAuxBuffers) {
  (void)hWnd;
  (void)refresh;
  (void)color_format;
  (void)origin;
  (void)nColBuffers;
  (void)nAuxBuffers;

  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.backend)
    return FXFALSE;

  const Size size = resolutionSize(res);
  if (size.width != s.target.width() || size.height != s.target.height()) {
    if (!s.target.create(size.width, size.height, ov::PixelFormat::ARGB8888))
      return FXFALSE;
  }
  const ov::BackendDesc desc{size.width, size.height, ov::PixelFormat::ARGB8888};
  if (s.backend->initialize(desc) != ov::Status::Ok) {
    setErrorLocked("backend initialize failed; falling back to software");
    s.backend.reset(new SoftwareBackend(s.target));
    s.backendKind = ov::BackendKind::Software;
    if (s.backend->initialize(desc) != ov::Status::Ok)
      return FXFALSE;
  }
  s.viewport = {0, 0, size.width, size.height};
  s.scissor = s.viewport;
  syncBackendState(s);
  return FXTRUE;
}

void FX_CALL grSstWinClose(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.locked = false;
  s.lockedInfo = nullptr;
  s.lockedCopy.clear();
  s.lockedWidth = 0;
  s.lockedHeight = 0;
}

FxU32 FX_CALL grColorPackRGBA(FxU32 r, FxU32 g, FxU32 b, FxU32 a) {
  return ((a & 0xffu) << 24) | ((r & 0xffu) << 16) | ((g & 0xffu) << 8) | (b & 0xffu);
}

void FX_CALL grVertexLayout(FxU32 param, FxI32 offset, FxU32 mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  if (param > GR_VERTEX_OOW_TMU1_OFFSET || offset < 0 || offset > kMaxLayoutOffset ||
      (mode != GR_PARAM_DISABLE && mode != GR_PARAM_ENABLE))
    return;
  // Classic GrVertex offsets remain the base layout; an enabled override redirects one field.
  state().layout[param].overrideEnabled = mode == GR_PARAM_ENABLE;
  state().layout[param].offset = offset;
}

void FX_CALL grDrawPoint(const void *a) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !a)
    return;
  submitLocked(s, ov::BackendPrimitive::PointList, {readVertex(a, s)});
}

void FX_CALL grDrawLine(const void *a, const void *b) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !a || !b)
    return;
  submitLocked(s, ov::BackendPrimitive::LineList, {readVertex(a, s), readVertex(b, s)});
}

void FX_CALL grDrawTriangle(const void *a, const void *b, const void *c) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !a || !b || !c)
    return;
  submitLocked(s, ov::BackendPrimitive::TriangleList,
               {readVertex(a, s), readVertex(b, s), readVertex(c, s)});
}

void FX_CALL grDrawVertexArray(FxU32 mode, FxU32 count, void *pointers) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !pointers || !validPrimitive(mode) || count == 0 ||
      static_cast<uint64_t>(count) * sizeof(void *) >
          static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
    return;
  std::vector<ov::BackendVertex> vertices;
  vertices.reserve(count);
  const auto *bytes = static_cast<const unsigned char *>(pointers);
  for (FxU32 i = 0; i < count; ++i) {
    const void *vertex = nullptr;
    std::memcpy(&vertex, bytes + static_cast<size_t>(i) * sizeof(vertex), sizeof(vertex));
    if (!vertex)
      return;
    vertices.push_back(readVertex(vertex, s));
  }
  drawVertexListLocked(s, mode, vertices);
}

void FX_CALL grDrawVertexArrayLinear(FxU32 mode, FxU32 count, void *data, FxU32 stride) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !data || !validPrimitive(mode) || count == 0 || stride == 0 ||
      count > std::numeric_limits<size_t>::max() / stride)
    return;
  std::vector<ov::BackendVertex> vertices;
  vertices.reserve(count);
  const auto *bytes = static_cast<const unsigned char *>(data);
  for (FxU32 i = 0; i < count; ++i)
    vertices.push_back(readVertex(bytes + static_cast<size_t>(i) * stride, s));
  drawVertexListLocked(s, mode, vertices);
}

void FX_CALL guDrawTriangleWithClip(const void *a, const void *b, const void *c) {
  grDrawTriangle(a, b, c);
}

void FX_CALL grBufferClear(GrColor_t color, GrAlpha_t alpha, FxU16 depth) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.backend)
    return;
  float normalized = 1.0f - static_cast<float>(depth) / 65535.0f;
  if (s.depthInvert)
    normalized = 1.0f - normalized;
  s.backend->clear(grColor(color, alpha), normalized);
}

int FX_CALL grBufferNumPending(void) { return 0; }

void FX_CALL grBufferSwap(int swap_interval) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.backend)
    return;
  if (swap_interval > 0)
    s.swapInterval = swap_interval;
  if (s.backend->present() == ov::Status::Ok)
    ++s.swaps;
  else
    setErrorLocked("backend present failed");
}

// shortcut: rasterizer draws synchronously, so completion calls have nothing to flush
void FX_CALL grFinish(void) {}

void FX_CALL grSstIdle(void) {}

FxBool FX_CALL grSstIsBusy(void) { return FXFALSE; }

FxU32 FX_CALL grSstVideoLine(void) { return 0; }

FxBool FX_CALL grSstVRetraceOn(void) { return FXFALSE; }

FxU32 FX_CALL grSstScreenHeight(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  return s.initialized ? static_cast<FxU32>(s.target.height()) : 0;
}

FxU32 FX_CALL grSstScreenWidth(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  return s.initialized ? static_cast<FxU32>(s.target.width()) : 0;
}

FxU32 FX_CALL grSstStatus(void) { return 0; }

void FX_CALL grAlphaBlendFunction(GrAlphaBlendFnc_t rgb_sf, GrAlphaBlendFnc_t rgb_df,
                          GrAlphaBlendFnc_t alpha_sf, GrAlphaBlendFnc_t alpha_df) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (rgb_sf > 0xf || rgb_df > 0xf || alpha_sf > 0xf || alpha_df > 0xf)
    return;
  s.blendFunctions[0] = rgb_sf;
  s.blendFunctions[1] = rgb_df;
  s.blendFunctions[2] = alpha_sf;
  s.blendFunctions[3] = alpha_df;
  syncBackendState(s);
}

void FX_CALL grAlphaTestFunction(GrCmpFnc_t function) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (function < GR_CMP_NEVER || function > GR_CMP_ALWAYS)
    return;
  s.alphaFunction = function;
  s.alphaInvert = function == kCmpLEqual || function == GR_CMP_LESS;
  syncBackendState(s);
}

void FX_CALL grAlphaTestReferenceValue(GrAlpha_t value) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.alphaReference = value;
  syncBackendState(s);
}

void FX_CALL grClipWindow(FxU32 minx, FxU32 miny, FxU32 maxx, FxU32 maxy) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized)
    return;
  const FxU32 width = static_cast<FxU32>(s.target.width());
  const FxU32 height = static_cast<FxU32>(s.target.height());
  if (minx >= width || miny >= height || maxx <= minx || maxy <= miny)
    return;
  s.scissor = {static_cast<int>(minx), static_cast<int>(miny),
               static_cast<int>(std::min(maxx, width)), static_cast<int>(std::min(maxy, height))};
  syncBackendState(s);
}

void FX_CALL grColorMask(FxBool rgb, FxBool a) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  s.colorRGB = rgb != FXFALSE;
  s.colorAlpha = a != FXFALSE;
  syncBackendState(s);
}

void FX_CALL grCullMode(GrCullMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_CULL_DISABLE || mode > GR_CULL_POSITIVE)
    return;
  s.cullMode = mode;
  syncBackendState(s);
}

void FX_CALL grDepthBufferFunction(GrCmpFnc_t function) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (function < GR_CMP_NEVER || function > GR_CMP_ALWAYS)
    return;
  s.depthFunction = function;
  s.depthInvert = function == GR_CMP_GREATER || function == GR_CMP_GEQUAL || function == kCmpLEqual;
  syncBackendState(s);
}

void FX_CALL grDepthBufferMode(GrDepthBufferMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_DEPTHBUFFER_DISABLE || mode > GR_DEPTHBUFFER_WBUFFER)
    return;
  s.depthMode = mode;
  syncBackendState(s);
}

void FX_CALL grDepthMask(FxBool mask) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().depthMask = mask != FXFALSE;
  syncBackendState(state());
}

void FX_CALL grDisableAllEffects(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  resetEffectsLocked(state());
}

void FX_CALL grFogColorValue(GrColor_t fogcolor) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().fogColorValue = fogcolor;
  syncBackendState(state());
}

void FX_CALL grFogMode(GrFogMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (mode < GR_FOG_DISABLE || mode > GR_FOG_WITH_ITERATED_Z)
    return;
  s.fogMode = mode;
  syncBackendState(s);
}

void FX_CALL grTexClampMode(GrChipID_t tmu, GrTextureClampMode_t s_clampmode,
                    GrTextureClampMode_t t_clampmode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (tmu < GR_TMU0 || tmu > GR_TMU1 || s_clampmode < GR_TEXTURECLAMP_WRAP ||
      s_clampmode > GR_TEXTURECLAMP_CLAMP || t_clampmode < GR_TEXTURECLAMP_WRAP ||
      t_clampmode > GR_TEXTURECLAMP_CLAMP)
    return;
  s.textureClamp[tmu] = s_clampmode == GR_TEXTURECLAMP_CLAMP ||
                                t_clampmode == GR_TEXTURECLAMP_CLAMP
                            ? GR_TEXTURECLAMP_CLAMP
                            : GR_TEXTURECLAMP_WRAP;
  syncBackendState(s);
}

void FX_CALL grTexFilterMode(GrChipID_t tmu, GrTextureFilterMode_t minfilter_mode,
                     GrTextureFilterMode_t magfilter_mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (tmu < GR_TMU0 || tmu > GR_TMU1 || minfilter_mode < GR_TEXTUREFILTER_POINT_SAMPLED ||
      minfilter_mode > GR_TEXTUREFILTER_BILINEAR || magfilter_mode < GR_TEXTUREFILTER_POINT_SAMPLED ||
      magfilter_mode > GR_TEXTUREFILTER_BILINEAR)
    return;
  s.textureFilter[tmu] = minfilter_mode == GR_TEXTUREFILTER_POINT_SAMPLED
                             ? GR_TEXTUREFILTER_POINT_SAMPLED
                             : GR_TEXTUREFILTER_BILINEAR;
  syncBackendState(s);
}

FxBool FX_CALL grGet(FxU32 pname, FxU32 plength, FxI32 *params) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  if (!s.initialized || !params || plength == 0)
    return FXFALSE;
  switch (pname) {
  case GR_VIEWPORT: {
    if (plength < 4)
      return FXFALSE;
    params[0] = s.viewport.left;
    params[1] = s.viewport.top;
    params[2] = s.viewport.right - s.viewport.left;
    params[3] = s.viewport.bottom - s.viewport.top;
    return FXTRUE;
  }
  case GR_IS_BUSY:
    params[0] = 0;
    return FXTRUE;
  case GR_PENDING_BUFFERSWAPS:
    params[0] = 0;
    return FXTRUE;
  case GR_BITS_DEPTH:
    params[0] = 16;
    return FXTRUE;
  case GR_BITS_RGBA:
    params[0] = 32;
    return FXTRUE;
  case GR_FOG_TABLE_ENTRIES:
    params[0] = static_cast<FxI32>(kFogEntries);
    return FXTRUE;
  case GR_MAX_TEXTURE_SIZE:
    params[0] = 256;
    return FXTRUE;
  case GR_NUM_TMU:
    params[0] = 2;
    return FXTRUE;
  default:
    return FXFALSE;
  }
}

const char *FX_CALL grGetString(FxU32 pname) {
  std::lock_guard<std::mutex> lock(stateMutex());
  static const char *vendor = "OpenVoodoo";
  static const char *software = "OpenVoodoo software rasterizer";
  static const char *hardware = "OpenVoodoo Vulkan backend";
  static const char *version = "Glide 2.x compatibility";
  switch (pname) {
  case GR_VENDOR: return vendor;
  case GR_RENDERER:
    return state().backendKind == ov::BackendKind::Software ? software : hardware;
  case GR_VERSION: return version;
  default: return nullptr;
  }
}

void FX_CALL grViewport(FxI32 x, FxI32 y, FxI32 width, FxI32 height) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || x < 0 || y < 0 || width <= 0 || height <= 0 ||
      width > s.target.width() - x || height > s.target.height() - y)
    return;
  s.viewport = {x, y, x + width, y + height};
  syncBackendState(s);
}

FxBool FX_CALL grLfbReadRegion(GrBuffer_t src_buffer, FxU32 src_x, FxU32 src_y, FxU32 src_width,
                       FxU32 src_height, FxU32 dst_stride, void *dst_data) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !dst_data ||
      (src_buffer != GR_BUFFER_FRONTBUFFER && src_buffer != GR_BUFFER_BACKBUFFER) ||
      src_width == 0 || src_height == 0)
    return FXFALSE;
  const size_t rowBytes = static_cast<size_t>(src_width) * 4;
  const size_t stride = static_cast<size_t>(dst_stride);
  if (stride < rowBytes)
    return FXFALSE;
  if (src_height > 1 && stride > (static_cast<size_t>(-1) / static_cast<size_t>(src_height - 1)))
    return FXFALSE;
  ov::Surface *surface = cpuSurface(s, src_buffer);
  if (!surface) {
    setErrorLocked("hardware back buffer is not CPU readable");
    return FXFALSE;
  }
  const FxU32 width = static_cast<FxU32>(surface->width());
  const FxU32 height = static_cast<FxU32>(surface->height());
  if (src_x > width || src_y > height || src_width > width - src_x ||
      src_height > height - src_y)
    return FXFALSE;
  auto *out = static_cast<unsigned char *>(dst_data);
  if (src_x == 0 && src_width == width && stride == rowBytes) {
    std::memcpy(out, surface->row(static_cast<int>(src_y)), rowBytes * static_cast<size_t>(src_height));
    return FXTRUE;
  }
  for (FxU32 row = 0; row < src_height; ++row)
    std::memcpy(out + static_cast<size_t>(row) * stride,
                surface->row(static_cast<int>(src_y + row)) + static_cast<size_t>(src_x) * 4,
                rowBytes);
  return FXTRUE;
}

FxU16 FX_CALL guEndianSwapBytes(FxU16 value) {
  return static_cast<FxU16>((value >> 8) | (value << 8));
}

FxU32 FX_CALL guEndianSwapWords(FxU32 value) {
  return ((value & 0xffu) << 24) | ((value & 0xff00u) << 8) | ((value >> 8) & 0xff00u) |
         ((value >> 24) & 0xffu);
}

// Glide 2.x LFB ABI. GrLfbInfo_t layout matches 2.x SDK: {int size, void* lfbPtr,
// FxU32 strideInBytes, GrLfbWriteMode_t writeMode, GrOriginLocation_t origin}.

FxBool FX_CALL grLfbLock(GrLock_t type, GrBuffer_t buffer, GrLfbWriteMode_t writeMode,
                 GrOriginLocation_t origin, FxBool pixelPipeline, GrLfbInfo_t *info) {
  (void)type;
  (void)pixelPipeline;
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || s.locked || !info ||
      (buffer != GR_BUFFER_FRONTBUFFER && buffer != GR_BUFFER_BACKBUFFER))
    return FXFALSE;
  if (writeMode != static_cast<GrLfbWriteMode_t>(kLfbFmt565) &&
      writeMode != static_cast<GrLfbWriteMode_t>(kLfbFmt555) &&
      writeMode != static_cast<GrLfbWriteMode_t>(kLfbFmt1555) &&
      writeMode != static_cast<GrLfbWriteMode_t>(kLfbFmt888) &&
      writeMode != static_cast<GrLfbWriteMode_t>(kLfbFmt8888))
    return FXFALSE;
  ov::Surface *surface = cpuSurface(s, buffer);
  if (!surface) {
    setErrorLocked("grLfbLock needs a CPU-visible surface");
    return FXFALSE;
  }
  const FxU32 width = static_cast<FxU32>(surface->width());
  const FxU32 height = static_cast<FxU32>(surface->height());
  const size_t bpp = bytesPerLfbPixel(static_cast<FxU32>(writeMode));
  const FxU32 stride = width * static_cast<FxU32>(bpp);
  s.lockedCopy.assign(static_cast<size_t>(stride) * height, 0);
  if (static_cast<FxU32>(writeMode) == kLfbFmt8888 && surface->format() == ov::PixelFormat::ARGB8888) {
    for (FxU32 y = 0; y < height; ++y)
      std::memcpy(s.lockedCopy.data() + static_cast<size_t>(y) * stride,
                  surface->row(static_cast<int>(y)), static_cast<size_t>(stride));
  } else {
    for (FxU32 y = 0; y < height; ++y)
      for (FxU32 x = 0; x < width; ++x)
        writeLfbPixel(s.lockedCopy.data() + static_cast<size_t>(y) * stride +
                          static_cast<size_t>(x) * bpp,
                      static_cast<FxU32>(writeMode), surface->get(static_cast<int>(x), static_cast<int>(y)));
  }
  info->size = static_cast<int>(sizeof(GrLfbInfo_t));
  info->lfbPtr = s.lockedCopy.data();
  info->strideInBytes = stride;
  info->writeMode = writeMode;
  info->origin = origin;
  s.locked = true;
  s.lockedBuffer = buffer;
  s.lockedFormat = static_cast<FxU32>(writeMode);
  s.lockedInfo = info;
  s.lockedWidth = width;
  s.lockedHeight = height;
  return FXTRUE;
}

FxBool FX_CALL grLfbUnlock(GrLock_t type, GrBuffer_t buffer) {
  (void)type;
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.locked || buffer != s.lockedBuffer || !s.lockedInfo)
    return FXFALSE;
  ov::Surface *surface = cpuSurface(s, buffer);
  if (!surface) {
    setErrorLocked("grLfbUnlock needs a CPU-visible surface");
    return FXFALSE;
  }
  auto *lfb = s.lockedInfo;
  const size_t bpp = bytesPerLfbPixel(s.lockedFormat);
  const FxU32 expectedStride = s.lockedWidth * static_cast<FxU32>(bpp);
  // Use stored stride for the locked copy; ignore caller-mutated strideInBytes to avoid OOB reads.
  const FxU32 stride = expectedStride;
  (void)lfb->strideInBytes;
  if (lfb->lfbPtr == s.lockedCopy.data()) {
    if (s.lockedFormat == kLfbFmt8888 && surface->format() == ov::PixelFormat::ARGB8888) {
      for (FxU32 y = 0; y < s.lockedHeight; ++y) {
        std::memcpy(surface->row(static_cast<int>(y)),
                    static_cast<const unsigned char *>(lfb->lfbPtr) + static_cast<size_t>(y) * expectedStride,
                    static_cast<size_t>(expectedStride));
      }
    } else {
      for (FxU32 y = 0; y < s.lockedHeight; ++y) {
        const unsigned char *srcRow =
            static_cast<const unsigned char *>(lfb->lfbPtr) + static_cast<size_t>(y) * expectedStride;
        for (FxU32 x = 0; x < s.lockedWidth; ++x)
          surface->set(static_cast<int>(x), static_cast<int>(y),
                       readLfbPixel(srcRow + static_cast<size_t>(x) * bpp, s.lockedFormat));
      }
    }
  }
  s.locked = false;
  s.lockedInfo = nullptr;
  s.lockedCopy.clear();
  s.lockedWidth = 0;
  s.lockedHeight = 0;
  return FXTRUE;
}

FxBool FX_CALL grLfbWriteRegion(GrBuffer_t dst_buffer, FxU32 dst_x, FxU32 dst_y, GrLfbSrcFmt_t src_format,
                        FxU32 src_width, FxU32 src_height, FxI32 src_stride, void *src_data) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !src_data || src_width == 0 || src_height == 0 ||
      (dst_buffer != GR_BUFFER_FRONTBUFFER && dst_buffer != GR_BUFFER_BACKBUFFER))
    return FXFALSE;
  if (src_format != static_cast<GrLfbSrcFmt_t>(kLfbFmt565) &&
      src_format != static_cast<GrLfbSrcFmt_t>(kLfbFmt555) &&
      src_format != static_cast<GrLfbSrcFmt_t>(kLfbFmt1555) &&
      src_format != static_cast<GrLfbSrcFmt_t>(kLfbFmt888) &&
      src_format != static_cast<GrLfbSrcFmt_t>(kLfbFmt8888))
    return FXFALSE;
  ov::Surface *surface = cpuSurface(s, dst_buffer);
  if (!surface)
    return FXFALSE;
  if (dst_x > static_cast<FxU32>(surface->width()) ||
      dst_y > static_cast<FxU32>(surface->height()) ||
      src_width > static_cast<FxU32>(surface->width()) - dst_x ||
      src_height > static_cast<FxU32>(surface->height()) - dst_y)
    return FXFALSE;
  const size_t bpp = bytesPerLfbPixel(static_cast<FxU32>(src_format));
  if (src_stride < 0 || static_cast<FxU32>(src_stride) < src_width * static_cast<FxU32>(bpp))
    return FXFALSE;
  const auto *bytes = static_cast<const unsigned char *>(src_data);
  if (static_cast<FxU32>(src_format) == kLfbFmt8888 && surface->format() == ov::PixelFormat::ARGB8888) {
    const size_t rowBytes = static_cast<size_t>(src_width) * 4;
    for (FxU32 y = 0; y < src_height; ++y)
      std::memcpy(surface->row(static_cast<int>(dst_y + y)) + static_cast<size_t>(dst_x) * 4,
                  bytes + static_cast<size_t>(y) * static_cast<FxU32>(src_stride), rowBytes);
    return FXTRUE;
  }
  for (FxU32 y = 0; y < src_height; ++y)
    for (FxU32 x = 0; x < src_width; ++x)
      surface->set(static_cast<int>(dst_x + x), static_cast<int>(dst_y + y),
                   readLfbPixel(bytes + static_cast<size_t>(y) * static_cast<FxU32>(src_stride) +
                                    static_cast<size_t>(x) * bpp,
                                static_cast<FxU32>(src_format)));
  return FXTRUE;
}

void FX_CALL grLfbConstantAlpha(GrAlpha_t alpha) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().lfbAlpha = alpha;
}

void FX_CALL grLfbConstantDepth(FxU16 depth) {
  std::lock_guard<std::mutex> lock(stateMutex());
  state().lfbDepth = depth;
}

void FX_CALL grFogTable(const FxU8 *table) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!table)
    return;
  std::copy(table, table + kFogEntries, s.fogTable.begin());
  s.fogTableSet = true;
  applyFogLocked(s);
  syncBackendState(s);
}

FxU32 FX_CALL grTexCalcMemRequired(GrLOD_t lodmin, GrLOD_t lodmax, GrAspectRatio_t aspect, GrTextureFormat_t fmt) {
  return textureBytes(static_cast<FxU8>(lodmin), static_cast<FxU8>(lodmax),
                      static_cast<FxU8>(aspect), static_cast<FxU8>(fmt));
}

FxU32 FX_CALL grTexMinAddress(GrChipID_t tmu) {
  std::lock_guard<std::mutex> lock(stateMutex());
  return tmu == GR_TMU0 || tmu == GR_TMU1 ? 0 : GR_NULL_HANDLE;
}

FxU32 FX_CALL grTexMaxAddress(GrChipID_t tmu) {
  std::lock_guard<std::mutex> lock(stateMutex());
  (void)tmu;
  return 256u * 256u * 4u;
}

void FX_CALL grTexDownloadTable(GrChipID_t tmu, GrTexTable_t type, void *data) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if ((tmu != GR_TMU0 && tmu != GR_TMU1) || type != 0 || !data) {
    setErrorLocked("grTexDownloadTable supports 256-entry palettes on TMU0/TMU1 only");
    return;
  }
  const auto *entries = static_cast<const FxU32 *>(data);
  std::copy(entries, entries + 256, s.palette.begin());
}

void FX_CALL grTexDownloadMipMap(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info) {
  (void)evenOdd;
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (!s.initialized || !s.backend || (tmu != GR_TMU0 && tmu != GR_TMU1) || !info) {
    setErrorLocked("grTexDownloadMipMap requires an initialized window and TMU0/TMU1");
    return;
  }
  GrTexInfoLocal tex{};
  std::memcpy(&tex, info, sizeof(tex));
  if (!tex.data || tex.smallLod > tex.largeLod || tex.largeLod > 13 || tex.aspectRatio > 7) {
    setErrorLocked("invalid GrTexInfo");
    return;
  }
  const FxU32 width = 1u << tex.largeLod;
  const FxU32 height = std::max(1u, width >> std::min<unsigned>(tex.aspectRatio, 4));
  const size_t texels = static_cast<size_t>(width) * height;
  const size_t bpp = bytesPerTexel(tex.format);
  std::vector<unsigned char> converted(texels * 4);
  const auto *src = static_cast<const unsigned char *>(tex.data);
  for (size_t i = 0; i < texels; ++i) {
    const ov::Color c = decodeTexel(tex.format, src + i * bpp, s.palette);
    converted[i * 4 + 0] = c.b;
    converted[i * 4 + 1] = c.g;
    converted[i * 4 + 2] = c.r;
    converted[i * 4 + 3] = c.a;
  }
  const auto old = s.textureByAddress.find(startAddress);
  if (old != s.textureByAddress.end()) {
    s.backend->destroyResource(old->second);
    s.textureByAddress.erase(old);
  }
  ov::u64 handle = 0;
  if (s.backend->createTexture(static_cast<int>(width), static_cast<int>(height),
                               ov::PixelFormat::ARGB8888, converted.data(),
                               &handle) != ov::Status::Ok) {
    setErrorLocked("backend createTexture failed");
    return;
  }
  s.textureByAddress[startAddress] = handle;
  s.textureAddress[tmu] = startAddress;
  s.textureHandle[tmu] = handle;
}

void FX_CALL grTexSource(GrChipID_t tmu, FxU32 startAddress, FxU32 evenOdd, GrTexInfo *info) {
  (void)evenOdd;
  (void)info;
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (tmu != GR_TMU0 && tmu != GR_TMU1)
    return;
  const auto it = s.textureByAddress.find(startAddress);
  if (it == s.textureByAddress.end()) {
    s.textureAddress[tmu] = GR_NULL_HANDLE;
    s.textureHandle[tmu] = 0;
    setErrorLocked("grTexSource address was not downloaded; texture unbound");
    syncBackendState(s);
    return;
  }
  s.textureAddress[tmu] = startAddress;
  s.textureHandle[tmu] = it->second;
  s.activeTmu = tmu;
  syncBackendState(s);
}

void FX_CALL grTexMultibase(GrChipID_t tmu, FxBool enable) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (tmu != GR_TMU0 && tmu != GR_TMU1)
    return;
  s.multibase[tmu] = enable;
  setErrorLocked("grTexMultibase is tracked but multibase addressing is not implemented");
}

void FX_CALL grTexLodBiasValue(GrChipID_t tmu, float bias) {
  std::lock_guard<std::mutex> lock(stateMutex());
  GlideState &s = state();
  if (tmu != GR_TMU0 && tmu != GR_TMU1)
    return;
  s.lodBias[tmu] = bias;
  setErrorLocked("grTexLodBiasValue is tracked but LOD selection is not implemented");
}

void FX_CALL grLoadGammaTable(FxU32 nentries, FxU32 *red, FxU32 *green, FxU32 *blue) {
  std::lock_guard<std::mutex> lock(stateMutex());
  (void)nentries;
  (void)red;
  (void)green;
  (void)blue;
  setErrorLocked("grLoadGammaTable is unsupported by the backend");
}

void FX_CALL grChromakeyMode(GrChromakeyMode_t mode) {
  std::lock_guard<std::mutex> lock(stateMutex());
  (void)mode;
  setErrorLocked("grChromakeyMode is unsupported by the backend");
}

void FX_CALL grChromakeyValue(GrColor_t value) {
  std::lock_guard<std::mutex> lock(stateMutex());
  (void)value;
  setErrorLocked("grChromakeyValue is unsupported by the backend");
}

OV_EXPORT const char *ov_glideLastError(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  return s.lastError.empty() ? nullptr : s.lastError.c_str();
}

OV_EXPORT const char *ov_glideDiagnostics(void) {
  std::lock_guard<std::mutex> lock(stateMutex());
  const GlideState &s = state();
  static thread_local char buffer[2048];
  std::snprintf(buffer, sizeof(buffer),
                "backend=%s reason=%s error=%s init=%d depth=%d depthfunc=%d alpha=%d aref=%d "
                "fog=%d fogtable=%d tmu0=%d,%d,%u tmu1=%d,%d,%u active=%d blend=%d,%d,%d,%d "
                "swaps=%d interval=%d locked=%d",
                s.backendKind == ov::BackendKind::Software ? "software" : "hardware",
                s.backendReason.c_str(), s.lastError.c_str(), s.initialized ? 1 : 0, s.depthMode,
                s.depthFunction, s.alphaFunction, static_cast<int>(s.alphaReference), s.fogMode,
                s.fogTableSet ? 1 : 0, s.textureFilter[0], s.textureClamp[0],
                s.textureAddress[0], s.textureFilter[1], s.textureClamp[1], s.textureAddress[1],
                s.activeTmu, s.blendFunctions[0], s.blendFunctions[1], s.blendFunctions[2],
                s.blendFunctions[3], s.swaps, s.swapInterval, s.locked ? 1 : 0);
  return buffer;
}

} // extern "C"
