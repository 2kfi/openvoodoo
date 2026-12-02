#include "ov/compat/d3d_abi.h"
#include "ov/input_backend.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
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

u32 floatBits(float value) {
  u32 bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

Color red() { return {255, 0, 0, 255}; }

BackendVertex vertex(float x, float y, float z, const Color &color) {
  return {{x, y, z, 1}, {0, 0, 1, 0}, color, 0, 0};
}

Vertex legacyVertex(float x, float y, float z, const Color &color) {
  return {{x, y, z, 1}, {0, 0, 1, 0}, color, 0, 0};
}

struct FakeBackend final : Backend {
  explicit FakeBackend(BackendKind kind) : kind_(kind) {}

  BackendKind kind() const override { return kind_; }
  Status initialize(const BackendDesc &desc) override {
    lastDesc = desc;
    return initStatus;
  }
  bool available() const override { return available_; }
  const char *unavailableReason() const override { return unavailableReason_.c_str(); }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    if (textureStatus != Status::Ok)
      return textureStatus;
    if (!handle || !data || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    const auto bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    Texture texture;
    texture.width = width;
    texture.height = height;
    texture.format = format;
    const auto *p = static_cast<const u8 *>(data);
    texture.bytes.assign(p, p + bytes);
    const u64 id = nextHandle++;
    textures.emplace(id, std::move(texture));
    *handle = id;
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    const auto it = textures.find(handle);
    if (it == textures.end() || !data)
      return Status::InvalidArgument;
    const auto bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    const auto *p = static_cast<const u8 *>(data);
    it->second.bytes.assign(p, p + bytes);
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    if (bufferStatus != Status::Ok)
      return bufferStatus;
    if (!handle || !data || bytes == 0 || bytes % sizeof(BackendVertex) != 0)
      return Status::InvalidArgument;
    const auto *p = static_cast<const BackendVertex *>(data);
    const u64 id = nextHandle++;
    buffers.emplace(id, std::vector<BackendVertex>(p, p + bytes / sizeof(BackendVertex)));
    *handle = id;
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    const auto it = buffers.find(handle);
    if (it == buffers.end() || !data || bytes % sizeof(BackendVertex) != 0)
      return Status::InvalidArgument;
    const auto *p = static_cast<const BackendVertex *>(data);
    it->second.assign(p, p + bytes / sizeof(BackendVertex));
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    if (textures.erase(handle) != 0)
      return Status::Ok;
    return buffers.erase(handle) != 0 ? Status::Ok : Status::InvalidArgument;
  }

  Status saveState(BackendState *state) const override {
    if (saveStatus != Status::Ok)
      return saveStatus;
    if (!state)
      return Status::InvalidArgument;
    *state = state_;
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    if (restoreStatus != Status::Ok)
      return restoreStatus;
    state_ = state;
    return Status::Ok;
  }

  Status clear(const Color &color, float) override {
    front.clear(color);
    return clearStatus;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer, const u32 *indices, size_t indexCount) override {
    if (drawStatus != Status::Ok)
      return drawStatus;
    if (vertices) {
      lastVertices.assign(vertices, vertices + count);
    } else {
      const auto it = buffers.find(vertexBuffer);
      if (it == buffers.end())
        return Status::InvalidArgument;
      lastVertices = it->second;
      if (count < lastVertices.size())
        lastVertices.resize(count);
    }
    if (indexCount != 0) {
      if (!indices)
        return Status::InvalidArgument;
      std::vector<BackendVertex> indexed;
      indexed.reserve(indexCount);
      for (size_t i = 0; i < indexCount; ++i) {
        if (indices[i] >= lastVertices.size())
          return Status::InvalidArgument;
        indexed.push_back(lastVertices[indices[i]]);
      }
      lastVertices = std::move(indexed);
    }
    if (lastVertices.empty())
      return Status::InvalidArgument;
    lastPrimitive = primitive;
    front.clear({0, 0, 0, 255});
    const int x = primitive == BackendPrimitive::PointList ? 5
                  : primitive == BackendPrimitive::LineList ? 10
                                                            : 32;
    front.set(x, 32, lastVertices.front().diffuse);
    return Status::Ok;
  }

  Status present() override {
    ++presentCount;
    return presentStatus;
  }

  Surface *frontSurface() override { return frontEnabled ? &front : nullptr; }

  struct Texture {
    int width = 0;
    int height = 0;
    PixelFormat format = PixelFormat::ARGB8888;
    std::vector<u8> bytes;
  };

  BackendKind kind_;
  bool available_ = true;
  std::string unavailableReason_ = "available";
  Status initStatus = Status::Ok;
  Status textureStatus = Status::Ok;
  Status bufferStatus = Status::Ok;
  Status drawStatus = Status::Ok;
  Status clearStatus = Status::Ok;
  Status presentStatus = Status::Ok;
  Status saveStatus = Status::Ok;
  Status restoreStatus = Status::Ok;
  bool frontEnabled = true;
  u64 nextHandle = 1;
  BackendDesc lastDesc{};
  BackendState state_{};
  Surface front{64, 64, PixelFormat::ARGB8888};
  std::unordered_map<u64, Texture> textures;
  std::unordered_map<u64, std::vector<BackendVertex>> buffers;
  std::vector<BackendVertex> lastVertices;
  BackendPrimitive lastPrimitive = BackendPrimitive::PointList;
  int presentCount = 0;
};

std::unique_ptr<InputBackend> makeAdapter(BackendKind kind, FakeBackend **out = nullptr) {
  auto backend = std::make_unique<FakeBackend>(kind);
  FakeBackend *raw = backend.get();
  if (out)
    *out = raw;
  return std::make_unique<InputBackend>(std::move(backend));
}

void testReasonNames() {
  static_assert(std::is_same<decltype(createBestInputBackend),
                             std::unique_ptr<InputBackend>(BackendKind *, const char **)>::value,
                "hardware-preferred factory signature changed");
  for (int i = 0; i <= static_cast<int>(Reason::BackendUnavailable); ++i)
    CHECK(reasonName(static_cast<Reason>(i)) != nullptr);
  CHECK(std::strcmp(reasonName(Reason::NoCpuMirror), "backend has no CPU front-surface mirror") == 0);
  CHECK(std::strcmp(statusName(Status::OutOfMemory), "OutOfMemory") == 0);
}

void testSurfaceConversion() {
  for (PixelFormat format : {PixelFormat::ARGB8888, PixelFormat::RGB888, PixelFormat::RGB565,
                             PixelFormat::RGB555, PixelFormat::L8, PixelFormat::PAL8}) {
    Surface source(2, 2, format);
    if (format == PixelFormat::PAL8) {
      source.palette->entries[7] = {10, 20, 30, 255};
      source.set(0, 0, {10, 20, 30, 255});
    } else {
      source.set(0, 0, {200, 100, 50, 255});
    }
    std::vector<u8> argb;
    CHECK(convertSurfaceToArgb(source, &argb) == Status::Ok);
    CHECK(argb.size() == 16);
    CHECK(argb[0] == source.get(0, 0).b);
    CHECK(argb[1] == source.get(0, 0).g);
    CHECK(argb[2] == source.get(0, 0).r);
    CHECK(argb[3] == source.get(0, 0).a);

    Surface copy(2, 2, format);
    if (format == PixelFormat::PAL8)
      copy.palette->entries[7] = {10, 20, 30, 255};
    CHECK(convertArgbToSurface(argb.data(), 2, 2, &copy) == Status::Ok);
    CHECK(copy.get(0, 0).r == source.get(0, 0).r);
    CHECK(copy.get(0, 0).g == source.get(0, 0).g);
    CHECK(copy.get(0, 0).b == source.get(0, 0).b);
  }
  Surface empty;
  std::vector<u8> argb;
  Reason reason = Reason::None;
  CHECK(convertSurfaceToArgb(empty, &argb, &reason) == Status::Unsupported);
  CHECK(reason == Reason::InvalidSurface);
  Surface small(1, 1, PixelFormat::ARGB8888);
  CHECK(convertArgbToSurface(argb.data(), 2, 2, &small, &reason) == Status::Unsupported);
  CHECK(reason == Reason::DimensionMismatch);
}

void testRasterizerMapping() {
  Surface target(64, 48, PixelFormat::ARGB8888);
  Rasterizer raster(target);
  Mat4 projection = Mat4::perspective(1.0f, 1.5f, 0.1f, 100.0f);
  raster.setTransform(TransformState::Projection, projection);
  raster.setViewport({1, 2, 63, 46});

  LegacyRasterizerState state;
  captureFromRasterizer(raster, &state);
  CHECK(state.viewport.left == 1 && state.viewport.bottom == 46);
  CHECK(state.projection.m[0] == projection.m[0]);

  state.scissor = {2, 3, 60, 40};
  state.cull = CullMode::Clockwise;
  state.blend = BlendMode::Additive;
  state.filter = TextureFilter::Bilinear;
  state.wrap = WrapMode::Repeat;
  state.depthTest = true;
  state.depthWrite = true;
  state.alphaTest = 90;
  state.fogEnabled = true;
  state.fogColor = {1, 2, 3, 255};
  state.fogStart = 0.25f;
  state.fogEnd = 0.75f;
  state.material.power = 4;
  state.ambient = {5, 6, 7, 255};
  state.lights[3].type = LightType::Point;
  state.lightEnabled[3] = true;
  state.texture = 77;

  BackendState mapped;
  Reason reason = Reason::None;
  CHECK(mapRasterizerState(state, &mapped, &reason) == Status::Ok);
  CHECK(reason == Reason::None);
  CHECK(mapped.viewport.left == 1 && mapped.scissor.right == 60);
  CHECK(mapped.cull == CullMode::Clockwise && mapped.blend == BlendMode::Additive);
  CHECK(mapped.filter == TextureFilter::Bilinear && mapped.wrap == WrapMode::Repeat);
  CHECK(mapped.depthTest && mapped.depthWrite && mapped.alphaTest == 90);
  CHECK(mapped.fogEnabled && mapped.fogColor.g == 2 && mapped.fogStart == 0.25f);
  CHECK(mapped.fogEnd == 0.75f && mapped.material.power == 4);
  CHECK(mapped.ambient.r == 5 && mapped.lightEnabled[3]);
  CHECK(mapped.lights[3].type == LightType::Point && mapped.texture == 77);
  CHECK(mapped.projection.m[0] == projection.m[0]);

  state.shading = Shading::Flat;
  BackendState untouched = mapped;
  CHECK(mapRasterizerState(state, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::ShadingNotRepresentable);
  CHECK(mapped.material.power == untouched.material.power);
}

void testD3DMapping() {
  PixelFormat format = PixelFormat::ARGB8888;
  Reason reason = Reason::None;
  CHECK(mapD3DFormat(abi::D3DFMT_A8R8G8B8, &format, &reason) == Status::Ok);
  CHECK(format == PixelFormat::ARGB8888);
  CHECK(mapD3DFormat(abi::D3DFMT_R5G6B5, &format) == Status::Ok && format == PixelFormat::RGB565);
  CHECK(mapD3DFormat(abi::D3DFMT_X1R5G5B5, &format) == Status::Ok && format == PixelFormat::RGB555);
  CHECK(mapD3DFormat(d3d::FormatX8R8G8B8, &format) == Status::Ok && format == PixelFormat::RGB888);
  CHECK(mapD3DFormat(999, &format, &reason) == Status::Unsupported);
  CHECK(reason == Reason::InvalidFormat);

  BackendPrimitive primitive = BackendPrimitive::TriangleList;
  CHECK(mapD3DPrimitive(d3d::PointList, &primitive) == Status::Ok && primitive == BackendPrimitive::PointList);
  CHECK(mapD3DPrimitive(d3d::LineList, &primitive) == Status::Ok && primitive == BackendPrimitive::LineList);
  CHECK(mapD3DPrimitive(d3d::TriangleList, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleList);
  CHECK(mapD3DPrimitive(d3d::TriangleStrip, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleStrip);
  CHECK(mapD3DPrimitive(d3d::TriangleFan, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleFan);
  CHECK(mapD3DPrimitive(d3d::LineStrip, &primitive, &reason) == Status::Unsupported);
  CHECK(reason == Reason::LineStripNotRepresentable);
  CHECK(mapD3DPrimitive(100, &primitive, &reason) == Status::Unsupported && reason == Reason::UnknownPrimitive);

  BlendMode blend = BlendMode::None;
  CHECK(mapD3DBlendPair(d3d::BlendSrcAlpha, d3d::BlendInvSrcAlpha, &blend) == Status::Ok && blend == BlendMode::Alpha);
  CHECK(mapD3DBlendPair(d3d::BlendOne, d3d::BlendOne, &blend) == Status::Ok && blend == BlendMode::Additive);
  CHECK(mapD3DBlendPair(d3d::BlendDestColor, d3d::BlendZero, &blend) == Status::Ok && blend == BlendMode::Multiply);
  CHECK(mapD3DBlendPair(d3d::BlendZero, d3d::BlendZero, &blend) == Status::Ok && blend == BlendMode::None);
  CHECK(mapD3DBlendPair(d3d::BlendOne, d3d::BlendZero, &blend) == Status::Ok && blend == BlendMode::None);
  CHECK(mapD3DBlendPair(d3d::BlendSrcAlphaSat, d3d::BlendZero, &blend, &reason) == Status::Unsupported);

  D3DStateInput input;
  input.base.viewport = {4, 5, 60, 40};
  input.render[d3d::RsZEnable] = 1;
  input.render[d3d::RsZWriteEnable] = 1;
  input.render[d3d::RsAlphaTestEnable] = 1;
  input.render[d3d::RsAlphaRef] = 128;
  input.render[d3d::RsCullMode] = d3d::CullClockwise;
  input.render[d3d::RsAlphaBlendEnable] = 1;
  input.render[d3d::RsSrcBlend] = d3d::BlendSrcAlpha;
  input.render[d3d::RsDestBlend] = d3d::BlendInvSrcAlpha;
  input.render[d3d::RsFogEnable] = 1;
  input.render[d3d::RsFogMode] = d3d::FogLinear;
  input.render[d3d::RsFogColor] = 0xffff00ff;
  input.render[d3d::RsFogStart] = floatBits(0.2f);
  input.render[d3d::RsFogEnd] = floatBits(0.8f);
  input.textureStage[0][d3d::TssAddressU] = d3d::AddressClamp;
  input.textureStage[0][d3d::TssAddressV] = d3d::AddressClamp;
  input.textureStage[0][d3d::TssMinFilter] = d3d::TextureLinear;
  input.textureStage[0][d3d::TssMagFilter] = d3d::TextureLinear;
  input.textures[0] = 42;

  BackendState mapped;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Ok);
  CHECK(mapped.viewport.left == 4 && mapped.depthTest && mapped.depthWrite);
  CHECK(mapped.alphaTest == 128 && mapped.cull == CullMode::Clockwise);
  CHECK(mapped.blend == BlendMode::Alpha && mapped.fogEnabled);
  CHECK(mapped.fogColor.r == 255 && mapped.fogColor.b == 255 && mapped.fogColor.a == 255);
  CHECK(mapped.fogStart == 0.2f && mapped.fogEnd == 0.8f);
  CHECK(mapped.wrap == WrapMode::Clamp && mapped.filter == TextureFilter::Bilinear);
  CHECK(mapped.texture == 42);

  input.render[500] = 1;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::UnknownRenderState);
  CHECK(mapped.texture == 42);
  input.render[500] = 0;
  input.render[d3d::RsZEnable] = 2;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::DepthFormatNotRepresentable);
  input.render[d3d::RsZEnable] = 1;
  input.render[d3d::RsFogMode] = 1;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::FogModeNotRepresentable);
  input.render[d3d::RsFogMode] = d3d::FogLinear;
  input.textureStage[0][d3d::TssAddressU] = 4;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::UnknownTextureStageState);
  input.textureStage[0][d3d::TssAddressU] = d3d::AddressClamp;
  input.textureStage[0][d3d::TssMinFilter] = d3d::TexturePoint;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::FilterMismatch);
  input.textureStage[0][d3d::TssMinFilter] = d3d::TextureLinear;
  input.textureStage[0][abi::D3DTSS_CONSTANT] = 1;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::TextureStageNotRepresentable);
  input.textureStage[0][abi::D3DTSS_CONSTANT] = 0;
  input.textures[1] = 7;
  CHECK(mapD3DState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::MultiTextureNotRepresentable);
}

void testGlideMapping() {
  GlideStateInput input;
  input.cullMode = GR_CULL_POSITIVE;
  input.depthMode = GR_DEPTHBUFFER_ZBUFFER;
  input.depthFunction = GR_CMP_LESS;
  input.depthMask = true;
  input.alphaFunction = GR_CMP_GEQUAL;
  input.alphaReference = 100;
  input.fogMode = GR_FOG_WITH_ITERATED_ALPHA;
  input.fogColor = 0x0000ff00;
  input.textureFilter = GR_TEXTUREFILTER_POINT_SAMPLED;
  input.textureClamp = GR_TEXTURECLAMP_CLAMP;
  input.blendSrc = GR_BLEND_ONE;
  input.blendDst = GR_BLEND_ONE;
  input.texture = 7;

  BackendState mapped;
  Reason reason = Reason::None;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Ok);
  CHECK(mapped.cull == CullMode::CounterClockwise && mapped.depthTest && mapped.depthWrite);
  CHECK(mapped.alphaTest == 100 && mapped.fogEnabled && mapped.fogColor.g == 255);
  CHECK(mapped.filter == TextureFilter::Nearest && mapped.wrap == WrapMode::Clamp);
  CHECK(mapped.blend == BlendMode::Additive && mapped.texture == 7);
  CHECK(mapped.fogStart == 0 && mapped.fogEnd == 1);

  input.depthMode = GR_DEPTHBUFFER_WBUFFER;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::DepthFormatNotRepresentable);
  input.depthMode = GR_DEPTHBUFFER_ZBUFFER;
  input.depthFunction = GR_CMP_NEVER;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::GlideStateNotRepresentable);
  input.depthFunction = GR_CMP_LESS;
  input.alphaFunction = GR_CMP_GREATER;
  input.alphaReference = 255;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::GlideStateNotRepresentable);
  input.alphaFunction = GR_CMP_GREATER;
  input.alphaReference = 0;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Ok && mapped.alphaTest == 1);
  input.alphaFunction = GR_CMP_GEQUAL;
  input.alphaReference = 100;
  input.fogMode = GR_FOG_WITH_TABLE;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::FogModeNotRepresentable);
  input.fogMode = GR_FOG_WITH_ITERATED_ALPHA;
  input.alphaWrite = false;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::ColorMaskNotRepresentable);
  input.alphaWrite = true;
  input.tmu = GR_TMU1;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::MultiTextureNotRepresentable);
  input.tmu = GR_TMU0;
  input.blendSrc = GR_BLEND_SRC_ALPHA;
  CHECK(mapGlideState(input, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::GlideStateNotRepresentable);

  BackendPrimitive primitive = BackendPrimitive::TriangleList;
  CHECK(mapGlidePrimitive(GR_POINTS, &primitive) == Status::Ok && primitive == BackendPrimitive::PointList);
  CHECK(mapGlidePrimitive(GR_LINES, &primitive) == Status::Ok && primitive == BackendPrimitive::LineList);
  CHECK(mapGlidePrimitive(GR_TRIANGLES, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleList);
  CHECK(mapGlidePrimitive(GR_TRIANGLE_STRIP, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleStrip);
  CHECK(mapGlidePrimitive(GR_TRIANGLE_FAN, &primitive) == Status::Ok && primitive == BackendPrimitive::TriangleFan);
  CHECK(mapGlidePrimitive(GR_LINE_STRIP, &primitive, &reason) == Status::Unsupported && reason == Reason::LineStripNotRepresentable);
  CHECK(mapGlidePrimitive(GR_POLYGON, &primitive, &reason) == Status::Unsupported && reason == Reason::PolygonNotRepresentable);
}

void testVertexMapping() {
  Vertex source{{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}, 0.25f, 0.75f};
  BackendVertex mapped;
  CHECK(mapVertex(source, &mapped) == Status::Ok);
  CHECK(mapped.position.x == 1 && mapped.position.w == 4);
  CHECK(mapped.normal.y == 6 && mapped.diffuse.b == 11);
  CHECK(mapped.u == 0.25f && mapped.v == 0.75f);

  GrVertex glide{};
  glide.x = 320;
  glide.y = 240;
  glide.z = 0.5f;
  glide.r = 255;
  glide.g = 128;
  glide.b = 64;
  glide.a = 200;
  glide.ooz = 2;
  glide.oow = 4;
  glide.tmuvtx[0] = {0.25f, 0.75f, 4};
  Reason reason = Reason::None;
  CHECK(mapGrVertex(glide, 640, 480, &mapped, &reason) == Status::Ok);
  CHECK(mapped.position.x == 0 && mapped.position.y == 0);
  CHECK(mapped.position.z == 0.5f && mapped.position.w == 0.25f);
  CHECK(mapped.diffuse.r == 255 && mapped.diffuse.g == 128 && mapped.diffuse.a == 200);
  CHECK(mapped.u == 0.25f && mapped.v == 0.75f);
  glide.tmuvtx[1].sow = 1;
  CHECK(mapGrVertex(glide, 640, 480, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::MultiTextureNotRepresentable);
  glide.tmuvtx[1].sow = 0;
  glide.tmuvtx[0].oow = 8;
  CHECK(mapGrVertex(glide, 640, 480, &mapped, &reason) == Status::Unsupported);
  CHECK(reason == Reason::TexturePerspectiveNotRepresentable);

  const u32 fvf = abi::D3DFVF_XYZ | abi::D3DFVF_NORMAL | abi::D3DFVF_DIFFUSE | abi::D3DFVF_TEX1;
  u8 bytes[36] = {};
  const float position[3] = {1, 2, 3};
  const float normal[3] = {0, 1, 0};
  const u32 diffuse = 0xff102030;
  const float uv[2] = {0.5f, 0.25f};
  std::memcpy(bytes, position, 12);
  std::memcpy(bytes + 12, normal, 12);
  std::memcpy(bytes + 24, &diffuse, 4);
  std::memcpy(bytes + 28, uv, 8);
  std::vector<BackendVertex> vertices;
  CHECK(mapFvfVertices(bytes, sizeof(bytes), 0, fvf, &vertices, &reason) == Status::Ok);
  CHECK(vertices.size() == 1);
  CHECK(vertices[0].position.z == 3 && vertices[0].normal.y == 1);
  CHECK(vertices[0].diffuse.a == 255 && vertices[0].diffuse.r == 0x10);
  CHECK(vertices[0].u == 0.5f && vertices[0].v == 0.25f);
  CHECK(mapFvfVertices(bytes, sizeof(bytes), 30, fvf, &vertices, &reason) == Status::Unsupported);
  CHECK(reason == Reason::InvalidFvf);
  CHECK(mapFvfVertices(bytes, sizeof(bytes), 0, abi::D3DFVF_XYZ | abi::D3DFVF_SPECULAR,
                       &vertices, &reason) == Status::Unsupported);
  CHECK(reason == Reason::SpecularNotRepresentable);
  CHECK(mapFvfVertices(bytes, sizeof(bytes), 0, abi::D3DFVF_DIFFUSE, &vertices, &reason) == Status::Unsupported);
  CHECK(reason == Reason::FvfMissingPosition);
  CHECK(mapFvfVertices(bytes, sizeof(bytes), 0, abi::D3DFVF_XYZ | 0x200, &vertices, &reason) == Status::Unsupported);
  CHECK(reason == Reason::MultiTextureNotRepresentable);
}

void testSoftwareFallback() {
  Surface target(64, 64, PixelFormat::ARGB8888);
  target.clear({0, 0, 0, 255});
  BackendState state;
  state.viewport = {0, 0, 64, 64};
  state.scissor = {0, 0, 64, 64};
  const BackendVertex vertices[] = {vertex(-1, -1, 0, red()), vertex(1, -1, 0, red()),
                                    vertex(0, 1, 0, red())};
  Reason reason = Reason::None;
  CHECK(drawSoftwareFallback(state, Shading::Gouraud, nullptr, BackendPrimitive::TriangleList,
                             vertices, 3, &target, &reason) == Status::Ok);
  CHECK(target.get(32, 32).r > 0x80);
  CHECK(drawSoftwareFallback(state, Shading::Gouraud, nullptr, BackendPrimitive::TriangleStrip,
                             vertices, 3, &target, &reason) == Status::Unsupported);
  CHECK(reason == Reason::FallbackPrimitiveNotRepresentable);
  CHECK(drawSoftwareFallback(state, Shading::Gouraud, nullptr, BackendPrimitive::TriangleList,
                             nullptr, 3, &target, &reason) == Status::Unsupported);
  CHECK(reason == Reason::InvalidArgument);

  Rasterizer raster(target);
  state.texture = 9;
  CHECK(mapBackendStateToRasterizer(state, Shading::Flat, nullptr, &raster, &reason) == Status::Unsupported);
  CHECK(reason == Reason::InvalidHandle);
}

void testAdapterLifecycleAndPropagation() {
  FakeBackend *backend = nullptr;
  auto adapter = makeAdapter(BackendKind::Software, &backend);
  CHECK(adapter->kind() == BackendKind::Software);
  CHECK(std::strcmp(adapter->pathName(), "software") == 0);
  const char *reason = nullptr;
  CHECK(adapter->initialize(64, 64) == Status::Ok);
  CHECK(backend->lastDesc.width == 64 && backend->lastDesc.format == PixelFormat::ARGB8888);

  Surface texture(2, 2, PixelFormat::ARGB8888);
  texture.set(0, 0, {10, 20, 30, 255});
  u64 textureHandle = 0;
  CHECK(adapter->createTexture(texture, &textureHandle, &reason) == Status::Ok);
  CHECK(textureHandle != 0 && adapter->textureCount() == 1);
  CHECK(backend->textures.at(textureHandle).format == PixelFormat::ARGB8888);
  CHECK(backend->textures.at(textureHandle).bytes[2] == 10);
  texture.set(0, 0, {40, 50, 60, 255});
  CHECK(adapter->updateTexture(textureHandle, texture, &reason) == Status::Ok);
  CHECK(backend->textures.at(textureHandle).bytes[2] == 40);

  const Vertex legacyVertices[] = {legacyVertex(-1, -1, 0, red()), legacyVertex(1, -1, 0, red()),
                                   legacyVertex(0, 1, 0, red()),
                                   legacyVertex(0, 0, 0, {0, 255, 0, 255})};
  u64 vertexBuffer = 0;
  Status status = adapter->uploadFvfVertices(nullptr, 0, 0, 0, &vertexBuffer, &reason);
  CHECK(status == Status::Unsupported && reason != nullptr);
  status = adapter->uploadVertices(legacyVertices, 4, &vertexBuffer, &reason);
  CHECK(status == Status::Ok && vertexBuffer != 0);
  CHECK(adapter->bufferVertexCount(vertexBuffer) == 4);

  BackendState state;
  state.cull = CullMode::CounterClockwise;
  state.texture = textureHandle;
  CHECK(adapter->setState(state, Shading::Gouraud, &reason) == Status::Ok);
  CHECK(backend->state_.cull == CullMode::CounterClockwise);

  LegacyRasterizerState legacy;
  legacy.blend = BlendMode::Multiply;
  legacy.depthTest = true;
  legacy.texture = textureHandle;
  CHECK(adapter->applyRasterizerState(legacy, &reason) == Status::Ok);
  CHECK(backend->state_.blend == BlendMode::Multiply && backend->state_.depthTest);

  GlideStateInput glide;
  glide.cullMode = GR_CULL_POSITIVE;
  glide.blendSrc = GR_BLEND_ONE;
  glide.blendDst = GR_BLEND_ONE;
  glide.texture = textureHandle;
  CHECK(adapter->applyGlideState(glide, &reason) == Status::Ok);
  CHECK(backend->state_.blend == BlendMode::Additive);

  StateSnapshot snapshot;
  CHECK(adapter->captureState(&snapshot, &reason) == Status::Ok);
  CHECK(snapshot.valid && snapshot.shading == Shading::Gouraud);
  backend->state_.cull = CullMode::Clockwise;
  CHECK(adapter->restoreState(snapshot, &reason) == Status::Ok);
  CHECK(backend->state_.cull == CullMode::CounterClockwise);
  StateSnapshot invalid;
  CHECK(adapter->restoreState(invalid, &reason) == Status::InvalidArgument);

  CHECK(adapter->clear({0, 0, 0, 255}, 1.0f, &reason) == Status::Ok);
  CHECK(adapter->draw(BackendPrimitive::TriangleList, vertexBuffer, 3, nullptr, 0, &reason) == Status::Ok);
  CHECK(backend->lastPrimitive == BackendPrimitive::TriangleList);
  CHECK(adapter->drawD3D(d3d::TriangleList, vertexBuffer, 1, 3, nullptr, 0, &reason) == Status::Ok);
  CHECK(backend->lastVertices[0].diffuse.r == 255 && backend->lastVertices[0].diffuse.g == 0);
  const u32 indices[] = {2, 3, 0};
  CHECK(adapter->drawD3D(d3d::TriangleList, vertexBuffer, 0, 4, indices, 3, &reason) == Status::Ok);
  CHECK(backend->lastVertices[0].diffuse.r == 255 && backend->lastVertices[1].diffuse.g == 255);
  CHECK(adapter->drawGlide(GR_TRIANGLES, vertexBuffer, 3, &reason) == Status::Ok);
  CHECK(adapter->drawGlide(GR_POLYGON, vertexBuffer, 3, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::PolygonNotRepresentable)) == 0);
  CHECK(adapter->present(&reason) == Status::Ok && backend->presentCount == 1);

  Surface readback(64, 64, PixelFormat::ARGB8888);
  CHECK(adapter->readback(&readback, &reason) == Status::Ok);
  CHECK(readback.get(32, 32).r > 0x80);

  CHECK(adapter->destroyResource(textureHandle, &reason) == Status::Ok);
  CHECK(adapter->destroyResource(textureHandle, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, reasonName(Reason::InvalidHandle)) == 0);
  CHECK(adapter->destroyResource(0, &reason) == Status::InvalidArgument);
  CHECK(adapter->updateTexture(textureHandle, texture, &reason) == Status::InvalidArgument);
  CHECK(adapter->draw(BackendPrimitive::TriangleList, 999, 3, nullptr, 0, &reason) == Status::InvalidArgument);
  CHECK(adapter->draw(BackendPrimitive::TriangleList, vertexBuffer, 99, nullptr, 0, &reason) == Status::InvalidArgument);
  CHECK(adapter->destroyResource(vertexBuffer, &reason) == Status::Ok);
}

void testFallbackReportingAndErrors() {
  FakeBackend *backend = nullptr;
  auto adapter = makeAdapter(BackendKind::Vulkan, &backend);
  CHECK(std::strcmp(adapter->pathName(), "hardware:vulkan") == 0);
  backend->available_ = false;
  backend->unavailableReason_ = "no GPU device";
  const char *reason = nullptr;
  CHECK(adapter->initialize(64, 64, PixelFormat::ARGB8888, &reason) == Status::NoDevice);
  CHECK(reason != nullptr && std::strstr(reason, "no GPU device") != nullptr);

  backend->available_ = true;
  CHECK(adapter->initialize(64, 64, PixelFormat::ARGB8888, &reason) == Status::Ok);
  backend->frontEnabled = false;
  Surface readback(64, 64, PixelFormat::ARGB8888);
  CHECK(adapter->readback(&readback, &reason) == Status::Unsupported);
  CHECK(std::strcmp(reason, reasonName(Reason::NoCpuMirror)) == 0);
  CHECK(std::strcmp(adapter->lastError(), reasonName(Reason::NoCpuMirror)) == 0);
  backend->frontEnabled = true;

  Surface texture(2, 2, PixelFormat::ARGB8888);
  u64 handle = 0;
  backend->textureStatus = Status::OutOfMemory;
  CHECK(adapter->createTexture(texture, &handle, &reason) == Status::OutOfMemory);
  CHECK(std::strstr(adapter->lastError(), "OutOfMemory") != nullptr);
  backend->textureStatus = Status::Ok;
  backend->bufferStatus = Status::OutOfMemory;
  const Vertex vertices[] = {legacyVertex(0, 0, 0, red())};
  CHECK(adapter->uploadVertices(vertices, 1, &handle, &reason) == Status::OutOfMemory);
  backend->bufferStatus = Status::Ok;
  backend->saveStatus = Status::RuntimeError;
  StateSnapshot snapshot;
  CHECK(adapter->captureState(&snapshot, &reason) == Status::RuntimeError);
  CHECK(std::strstr(adapter->lastError(), "RuntimeError") != nullptr);
  backend->saveStatus = Status::Ok;
  backend->restoreStatus = Status::Unsupported;
  BackendState state;
  CHECK(adapter->setState(state, Shading::Gouraud, &reason) == Status::Unsupported);
  CHECK(std::strstr(adapter->lastError(), "Unsupported") != nullptr);
}

void testInvalidTextureHandleRejected() {
  FakeBackend *backend = nullptr;
  auto adapter = makeAdapter(BackendKind::Software, &backend);
  const char *reason = nullptr;
  CHECK(adapter->initialize(64, 64, PixelFormat::ARGB8888, &reason) == Status::Ok);

  BackendState state;
  state.texture = 9999;
  CHECK(adapter->setState(state, Shading::Gouraud, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, reasonName(Reason::InvalidHandle)) == 0);

  D3DStateInput d3d;
  d3d.textures[0] = 9999;
  CHECK(adapter->applyD3DState(d3d, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, reasonName(Reason::InvalidHandle)) == 0);

  GlideStateInput glide;
  glide.texture = 9999;
  CHECK(adapter->applyGlideState(glide, &reason) == Status::InvalidArgument);
  CHECK(std::strcmp(reason, reasonName(Reason::InvalidHandle)) == 0);
}

} // namespace

int main() {
  testReasonNames();
  testSurfaceConversion();
  testRasterizerMapping();
  testD3DMapping();
  testGlideMapping();
  testVertexMapping();
  testSoftwareFallback();
  testAdapterLifecycleAndPropagation();
  testFallbackReportingAndErrors();
  testInvalidTextureHandleRejected();
  if (failures != 0) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("input backend tests passed\n");
  return 0;
}
