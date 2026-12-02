#include "ov/input_backend.h"
#include "ov/compat/d3d_abi.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace ov {
namespace input {

// Prove the adapter's published D3D tokens match include/ov/compat/d3d_abi.h.
static_assert(d3d::CullNone == abi::D3DCULL_NONE);
static_assert(d3d::CullClockwise == abi::D3DCULL_CW);
static_assert(d3d::CullCounterClockwise == abi::D3DCULL_CCW);
static_assert(d3d::BlendZero == abi::D3DBLEND_ZERO);
static_assert(d3d::BlendOne == abi::D3DBLEND_ONE);
static_assert(d3d::BlendSrcColor == abi::D3DBLEND_SRCCOLOR);
static_assert(d3d::BlendInvSrcColor == abi::D3DBLEND_INVSRCCOLOR);
static_assert(d3d::BlendSrcAlpha == abi::D3DBLEND_SRCALPHA);
static_assert(d3d::BlendInvSrcAlpha == abi::D3DBLEND_INVSRCALPHA);
static_assert(d3d::BlendDestAlpha == abi::D3DBLEND_DESTALPHA);
static_assert(d3d::BlendInvDestAlpha == abi::D3DBLEND_INVDESTALPHA);
static_assert(d3d::BlendDestColor == abi::D3DBLEND_DESTCOLOR);
static_assert(d3d::BlendInvDestColor == abi::D3DBLEND_INVDESTCOLOR);

namespace {

template <typename T>
Status unsupported(Reason reason, T *value, Reason *out) {
  if (out)
    *out = reason;
  (void)value;
  return Status::Unsupported;
}

template <typename T>
Status ok(T *value, Reason *out) {
  if (out)
    *out = Reason::None;
  (void)value;
  return Status::Ok;
}

float floatBits(u32 value) {
  float out = 0;
  std::memcpy(&out, &value, sizeof(out));
  return out;
}

u8 colorByte(float value) {
  if (!std::isfinite(value))
    return 0;
  return static_cast<u8>(std::min(255.0f, std::max(0.0f, value)));
}

Color glideColor(GrColor_t value, GrAlpha_t alpha) {
  return {static_cast<u8>(value >> 16), static_cast<u8>(value >> 8),
          static_cast<u8>(value), alpha};
}

size_t fvfStride(u32 fvf, Reason *reason) {
  constexpr u32 known = abi::D3DFVF_XYZ | abi::D3DFVF_XYZRHW | abi::D3DFVF_NORMAL |
                        abi::D3DFVF_DIFFUSE | abi::D3DFVF_SPECULAR | 0x700u;
  if ((fvf & ~known) != 0) {
    if (reason)
      *reason = Reason::InvalidFvf;
    return 0;
  }
  if ((fvf & abi::D3DFVF_XYZ) && (fvf & abi::D3DFVF_XYZRHW)) {
    if (reason)
      *reason = Reason::InvalidFvf;
    return 0;
  }
  if (!(fvf & (abi::D3DFVF_XYZ | abi::D3DFVF_XYZRHW))) {
    if (reason)
      *reason = Reason::FvfMissingPosition;
    return 0;
  }
  if (fvf & abi::D3DFVF_SPECULAR) {
    if (reason)
      *reason = Reason::SpecularNotRepresentable;
    return 0;
  }
  const u32 texCount = (fvf >> 8) & 7u;
  if (texCount > 1) {
    if (reason)
      *reason = Reason::MultiTextureNotRepresentable;
    return 0;
  }
  size_t stride = 12;
  if (fvf & abi::D3DFVF_XYZRHW)
    stride += 4;
  if (fvf & abi::D3DFVF_NORMAL)
    stride += 12;
  if (fvf & abi::D3DFVF_DIFFUSE)
    stride += 4;
  if (texCount)
    stride += 8;
  return stride;
}

bool finite(float value) { return std::isfinite(value); }

} // namespace

const char *reasonName(Reason reason) {
  switch (reason) {
  case Reason::None: return "none";
  case Reason::InvalidArgument: return "invalid argument";
  case Reason::InvalidSurface: return "invalid surface";
  case Reason::InvalidFormat: return "invalid pixel format";
  case Reason::DimensionMismatch: return "surface dimension mismatch";
  case Reason::InvalidHandle: return "invalid resource handle";
  case Reason::InvalidFvf: return "invalid FVF";
  case Reason::FvfMissingPosition: return "FVF has no position";
  case Reason::SpecularNotRepresentable: return "specular color is not representable";
  case Reason::MultiTextureNotRepresentable: return "multiple texture coordinates are not representable";
  case Reason::PerspectiveNotRepresentable: return "perspective value is not representable";
  case Reason::TexturePerspectiveNotRepresentable: return "per-TMU perspective is not representable";
  case Reason::ShadingNotRepresentable: return "flat shading is not representable";
  case Reason::LineStripNotRepresentable: return "line strips are not representable";
  case Reason::PolygonNotRepresentable: return "polygons are not representable";
  case Reason::UnknownPrimitive: return "unknown primitive type";
  case Reason::UnknownRenderState: return "unknown render state";
  case Reason::UnknownTextureStageState: return "unknown texture-stage state";
  case Reason::TextureStageNotRepresentable: return "texture-stage state is not representable";
  case Reason::DepthFormatNotRepresentable: return "W-buffer depth format is not representable";
  case Reason::FogModeNotRepresentable: return "fog mode is not representable";
  case Reason::FilterMismatch: return "minification and magnification filters differ";
  case Reason::ColorMaskNotRepresentable: return "color write masks are not representable";
  case Reason::GlideStateNotRepresentable: return "Glide state is not representable";
  case Reason::BlendNotRepresentable: return "blend factor pair is not representable";
  case Reason::NoCpuMirror: return "backend has no CPU front-surface mirror";
  case Reason::FallbackPrimitiveNotRepresentable: return "primitive is not representable by the software fallback";
  case Reason::BackendError: return "backend returned an error";
  case Reason::BackendUnavailable: return "backend is unavailable";
  }
  return "unknown reason";
}

const char *statusName(Status status) {
  switch (status) {
  case Status::Ok: return "Ok";
  case Status::Unsupported: return "Unsupported";
  case Status::NoDevice: return "NoDevice";
  case Status::InvalidArgument: return "InvalidArgument";
  case Status::OutOfMemory: return "OutOfMemory";
  case Status::RuntimeError: return "RuntimeError";
  }
  return "UnknownStatus";
}

void captureFromRasterizer(const Rasterizer &raster, LegacyRasterizerState *state) {
  if (!state)
    return;
  state->world = raster.transform(TransformState::World);
  state->view = raster.transform(TransformState::View);
  state->projection = raster.transform(TransformState::Projection);
  state->viewport = raster.viewport();
  // texture, scissor, shading and the remaining setters have no public getter.
}

Status mapRasterizerState(const LegacyRasterizerState &src, BackendState *dst, Reason *reason) {
  if (!dst)
    return unsupported(Reason::InvalidArgument, dst, reason);
  if (src.shading != Shading::Gouraud)
    return unsupported(Reason::ShadingNotRepresentable, dst, reason);
  BackendState out;
  out.world = src.world;
  out.view = src.view;
  out.projection = src.projection;
  out.viewport = src.viewport;
  out.scissor = src.scissor;
  out.cull = src.cull;
  out.blend = src.blend;
  out.filter = src.filter;
  out.wrap = src.wrap;
  out.depthTest = src.depthTest;
  out.depthWrite = src.depthWrite;
  out.alphaTest = src.alphaTest;
  out.fogEnabled = src.fogEnabled;
  out.fogColor = src.fogColor;
  out.fogStart = src.fogStart;
  out.fogEnd = src.fogEnd;
  out.material = src.material;
  out.ambient = src.ambient;
  out.lights = src.lights;
  out.lightEnabled = src.lightEnabled;
  out.texture = src.texture;
  *dst = out;
  return ok(dst, reason);
}

Status mapD3DFormat(u32 d3dFormat, PixelFormat *format, Reason *reason) {
  if (!format)
    return unsupported(Reason::InvalidArgument, format, reason);
  switch (d3dFormat) {
  case d3d::FormatA8R8G8B8: *format = PixelFormat::ARGB8888; break;
  case d3d::FormatX8R8G8B8: *format = PixelFormat::RGB888; break;
  case d3d::FormatR5G6B5: *format = PixelFormat::RGB565; break;
  case d3d::FormatX1R5G5B5: *format = PixelFormat::RGB555; break;
  default: return unsupported(Reason::InvalidFormat, format, reason);
  }
  return ok(format, reason);
}

Status mapD3DPrimitive(u32 d3dPrimitive, BackendPrimitive *primitive, Reason *reason) {
  if (!primitive)
    return unsupported(Reason::InvalidArgument, primitive, reason);
  switch (d3dPrimitive) {
  case d3d::PointList: *primitive = BackendPrimitive::PointList; break;
  case d3d::LineList: *primitive = BackendPrimitive::LineList; break;
  case d3d::TriangleList: *primitive = BackendPrimitive::TriangleList; break;
  case d3d::TriangleStrip: *primitive = BackendPrimitive::TriangleStrip; break;
  case d3d::TriangleFan: *primitive = BackendPrimitive::TriangleFan; break;
  case d3d::LineStrip: return unsupported(Reason::LineStripNotRepresentable, primitive, reason);
  default: return unsupported(Reason::UnknownPrimitive, primitive, reason);
  }
  return ok(primitive, reason);
}

Status mapGlidePrimitive(int glideMode, BackendPrimitive *primitive, Reason *reason) {
  if (!primitive)
    return unsupported(Reason::InvalidArgument, primitive, reason);
  switch (glideMode) {
  case GR_POINTS: *primitive = BackendPrimitive::PointList; break;
  case GR_LINES: *primitive = BackendPrimitive::LineList; break;
  case GR_TRIANGLES: *primitive = BackendPrimitive::TriangleList; break;
  case GR_TRIANGLE_STRIP: *primitive = BackendPrimitive::TriangleStrip; break;
  case GR_TRIANGLE_FAN: *primitive = BackendPrimitive::TriangleFan; break;
  case GR_LINE_STRIP: return unsupported(Reason::LineStripNotRepresentable, primitive, reason);
  case GR_POLYGON: return unsupported(Reason::PolygonNotRepresentable, primitive, reason);
  default: return unsupported(Reason::UnknownPrimitive, primitive, reason);
  }
  return ok(primitive, reason);
}

Status mapD3DBlendPair(u32 src, u32 dst, BlendMode *blend, Reason *reason) {
  if (!blend)
    return unsupported(Reason::InvalidArgument, blend, reason);
  if ((src == d3d::BlendSrcAlpha && dst == d3d::BlendInvSrcAlpha) ||
      (src == d3d::BlendZero && dst == d3d::BlendSrcColor))
    *blend = BlendMode::Alpha;
  else if (src == d3d::BlendOne && dst == d3d::BlendOne)
    *blend = BlendMode::Additive;
  else if ((src == d3d::BlendSrcColor && dst == d3d::BlendZero) ||
           (src == d3d::BlendDestColor && dst == d3d::BlendZero))
    *blend = BlendMode::Multiply;
  else if ((src == d3d::BlendOne && dst == d3d::BlendZero) ||
           (src == d3d::BlendZero && dst == d3d::BlendZero))
    *blend = BlendMode::None;
  else
    return unsupported(Reason::BlendNotRepresentable, blend, reason);
  return ok(blend, reason);
}

Status mapD3DState(const D3DStateInput &src, BackendState *dst, Reason *reason) {
  if (!dst)
    return unsupported(Reason::InvalidArgument, dst, reason);
  Reason local = Reason::None;
  BackendState out;
  Status status = mapRasterizerState(src.base, &out, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = local;
    return status;
  }

  for (size_t i = 0; i < src.render.size(); ++i) {
    const u32 value = src.render[i];
    if (value == 0)
      continue;
    switch (static_cast<u32>(i)) {
    case d3d::RsZEnable:
      if (value == 2)
        return unsupported(Reason::DepthFormatNotRepresentable, dst, reason);
      if (value != 1)
        return unsupported(Reason::UnknownRenderState, dst, reason);
      out.depthTest = true;
      break;
    case d3d::RsZWriteEnable:
      out.depthWrite = true;
      break;
    case d3d::RsAlphaTestEnable:
      break;
    case d3d::RsAlphaRef:
      if (value > 255)
        return unsupported(Reason::UnknownRenderState, dst, reason);
      out.alphaTest = static_cast<u8>(value);
      break;
    case d3d::RsSrcBlend:
    case d3d::RsDestBlend:
      break;
    case d3d::RsCullMode:
      if (value == d3d::CullNone)
        out.cull = CullMode::None;
      else if (value == d3d::CullClockwise)
        out.cull = CullMode::Clockwise;
      else if (value == d3d::CullCounterClockwise)
        out.cull = CullMode::CounterClockwise;
      else
        return unsupported(Reason::UnknownRenderState, dst, reason);
      break;
    case d3d::RsAlphaBlendEnable:
    case d3d::RsFogEnable:
    case d3d::RsFogColor:
    case d3d::RsFogStart:
    case d3d::RsFogEnd:
      break;
    case d3d::RsFogMode:
      if (value != d3d::FogLinear)
        return unsupported(Reason::FogModeNotRepresentable, dst, reason);
      break;
    default:
      return unsupported(Reason::UnknownRenderState, dst, reason);
    }
  }

  out.depthTest = src.render[d3d::RsZEnable] == 1;
  out.depthWrite = src.render[d3d::RsZWriteEnable] != 0;
  out.alphaTest = src.render[d3d::RsAlphaTestEnable] != 0
                      ? static_cast<u8>(src.render[d3d::RsAlphaRef])
                      : 0;
  if (src.render[d3d::RsAlphaBlendEnable] == 0) {
    out.blend = BlendMode::None;
  } else {
    Reason blendReason = Reason::None;
    status = mapD3DBlendPair(src.render[d3d::RsSrcBlend], src.render[d3d::RsDestBlend],
                             &out.blend, &blendReason);
    if (status != Status::Ok) {
      if (reason)
        *reason = blendReason;
      return status;
    }
  }

  if (src.render[d3d::RsFogEnable] != 0) {
    if (src.render[d3d::RsFogMode] == 0)
      return unsupported(Reason::FogModeNotRepresentable, dst, reason);
    Color fog = makeColor(src.render[d3d::RsFogColor]);
    fog.a = 255;
    out.fogColor = fog;
    out.fogStart = floatBits(src.render[d3d::RsFogStart]);
    out.fogEnd = floatBits(src.render[d3d::RsFogEnd]);
    if (!finite(out.fogStart) || !finite(out.fogEnd) || out.fogEnd <= out.fogStart)
      return unsupported(Reason::InvalidArgument, dst, reason);
    out.fogEnabled = true;
  } else {
    out.fogEnabled = false;
  }

  for (size_t stage = 0; stage < src.textureStage.size(); ++stage) {
    for (size_t i = 0; i < src.textureStage[stage].size(); ++i) {
      const u32 value = src.textureStage[stage][i];
      if (value == 0)
        continue;
      if (stage != 0)
        return unsupported(Reason::MultiTextureNotRepresentable, dst, reason);
      switch (i) {
      case d3d::TssAddressU:
      case d3d::TssAddressV:
        if (value == d3d::AddressWrap)
          out.wrap = WrapMode::Repeat;
        else if (value == d3d::AddressClamp)
          out.wrap = WrapMode::Clamp;
        else
          return unsupported(Reason::UnknownTextureStageState, dst, reason);
        break;
      case d3d::TssMinFilter:
      case d3d::TssMagFilter:
        if (value == d3d::TexturePoint)
          out.filter = TextureFilter::Nearest;
        else if (value == d3d::TextureLinear)
          out.filter = TextureFilter::Bilinear;
        else
          return unsupported(Reason::UnknownTextureStageState, dst, reason);
        break;
      case abi::D3DTSS_CONSTANT:
        return unsupported(Reason::TextureStageNotRepresentable, dst, reason);
      default:
        return unsupported(Reason::UnknownTextureStageState, dst, reason);
      }
    }
  }
  if (src.textureStage[0][d3d::TssMinFilter] != 0 &&
      src.textureStage[0][d3d::TssMinFilter] != src.textureStage[0][d3d::TssMagFilter])
    return unsupported(Reason::FilterMismatch, dst, reason);
  for (size_t stage = 1; stage < src.textures.size(); ++stage) {
    if (src.textures[stage] != 0)
      return unsupported(Reason::MultiTextureNotRepresentable, dst, reason);
  }
  if (src.textures[0] != 0)
    out.texture = src.textures[0];
  *dst = out;
  return ok(dst, reason);
}

Status mapGlideState(const GlideStateInput &src, BackendState *dst, Reason *reason) {
  if (!dst)
    return unsupported(Reason::InvalidArgument, dst, reason);
  if (!src.colorWrite || !src.alphaWrite)
    return unsupported(Reason::ColorMaskNotRepresentable, dst, reason);
  if (src.tmu != GR_TMU0)
    return unsupported(Reason::MultiTextureNotRepresentable, dst, reason);

  BackendState out;
  switch (src.cullMode) {
  case GR_CULL_DISABLE: out.cull = CullMode::None; break;
  case GR_CULL_NEGATIVE: out.cull = CullMode::Clockwise; break;
  case GR_CULL_POSITIVE: out.cull = CullMode::CounterClockwise; break;
  default: return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  }

  if (src.depthMode == GR_DEPTHBUFFER_WBUFFER)
    return unsupported(Reason::DepthFormatNotRepresentable, dst, reason);
  if (src.depthMode != GR_DEPTHBUFFER_DISABLE && src.depthMode != GR_DEPTHBUFFER_ZBUFFER)
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  if (src.depthFunction == GR_CMP_LESS)
    out.depthTest = src.depthMode != GR_DEPTHBUFFER_DISABLE;
  else if (src.depthFunction == GR_CMP_ALWAYS)
    out.depthTest = false;
  else
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  out.depthWrite = src.depthMask && src.depthMode != GR_DEPTHBUFFER_DISABLE;

  if (src.alphaFunction == GR_CMP_ALWAYS) {
    out.alphaTest = 0;
  } else if (src.alphaFunction == GR_CMP_GEQUAL) {
    out.alphaTest = src.alphaReference;
  } else if (src.alphaFunction == GR_CMP_GREATER) {
    if (src.alphaReference == 255)
      return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
    out.alphaTest = static_cast<u8>(src.alphaReference + 1);
  } else {
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  }

  if (src.fogMode != GR_FOG_DISABLE && src.fogMode != GR_FOG_WITH_ITERATED_ALPHA)
    return unsupported(Reason::FogModeNotRepresentable, dst, reason);
  out.fogEnabled = src.fogMode != GR_FOG_DISABLE;
  out.fogColor = glideColor(src.fogColor, 255);
  out.fogStart = 0;
  out.fogEnd = 1;

  if (src.blendSrc == GR_BLEND_ZERO && src.blendDst == GR_BLEND_ZERO)
    out.blend = BlendMode::None;
  else if (src.blendSrc == GR_BLEND_SRC_ALPHA && src.blendDst == GR_BLEND_ONE_MINUS_SRC_ALPHA)
    out.blend = BlendMode::Alpha;
  else if (src.blendSrc == GR_BLEND_ONE && src.blendDst == GR_BLEND_ONE)
    out.blend = BlendMode::Additive;
  else if (src.blendDst == GR_BLEND_ZERO &&
           (src.blendSrc == GR_BLEND_SRC_COLOR || src.blendSrc == GR_BLEND_DST_COLOR))
    out.blend = BlendMode::Multiply;
  else
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);

  out.filter = src.textureFilter == GR_TEXTUREFILTER_POINT_SAMPLED ? TextureFilter::Nearest
                                                                   : TextureFilter::Bilinear;
  if (src.textureFilter != GR_TEXTUREFILTER_POINT_SAMPLED &&
      src.textureFilter != GR_TEXTUREFILTER_BILINEAR)
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  out.wrap = src.textureClamp == GR_TEXTURECLAMP_WRAP ? WrapMode::Repeat : WrapMode::Clamp;
  if (src.textureClamp != GR_TEXTURECLAMP_WRAP && src.textureClamp != GR_TEXTURECLAMP_CLAMP)
    return unsupported(Reason::GlideStateNotRepresentable, dst, reason);
  out.texture = src.texture;
  *dst = out;
  return ok(dst, reason);
}

Status mapVertex(const Vertex &src, BackendVertex *dst, Reason *reason) {
  if (!dst)
    return unsupported(Reason::InvalidArgument, dst, reason);
  dst->position = src.position;
  dst->normal = src.normal;
  dst->diffuse = src.diffuse;
  dst->u = src.u;
  dst->v = src.v;
  return ok(dst, reason);
}

Status mapGrVertex(const GrVertex &src, int width, int height, BackendVertex *dst,
                   Reason *reason) {
  if (!dst || width <= 0 || height <= 0)
    return unsupported(Reason::InvalidArgument, dst, reason);
  if (src.tmuvtx[1].sow != 0 || src.tmuvtx[1].tow != 0 || src.tmuvtx[1].oow != 0)
    return unsupported(Reason::MultiTextureNotRepresentable, dst, reason);
  if (finite(src.tmuvtx[0].oow) && src.tmuvtx[0].oow != 0 &&
      std::fabs(src.tmuvtx[0].oow - src.oow) > 1e-6f)
    return unsupported(Reason::TexturePerspectiveNotRepresentable, dst, reason);

  BackendVertex out;
  out.position = {src.x / static_cast<float>(width) * 2.0f - 1.0f,
                  1.0f - src.y / static_cast<float>(height) * 2.0f,
                  finite(src.ooz) && src.ooz > 0 ? 1.0f / src.ooz : src.z,
                  finite(src.oow) && src.oow > 0 ? 1.0f / src.oow : 1.0f};
  out.normal = {0, 0, 1, 0};
  out.diffuse = {colorByte(src.r), colorByte(src.g), colorByte(src.b), colorByte(src.a)};
  out.u = src.tmuvtx[0].sow;
  out.v = src.tmuvtx[0].tow;
  *dst = out;
  return ok(dst, reason);
}

Status mapFvfVertices(const void *data, size_t bytes, size_t stride, u32 fvf,
                      std::vector<BackendVertex> *out, Reason *reason) {
  if (!out || !data)
    return unsupported(Reason::InvalidArgument, out, reason);
  Reason local = Reason::None;
  const size_t required = fvfStride(fvf, &local);
  if (required == 0)
    return unsupported(local, out, reason);
  const size_t step = stride ? stride : required;
  if (step < required)
    return unsupported(Reason::InvalidFvf, out, reason);
  const size_t count = bytes / step;
  if (count == 0 || count > std::numeric_limits<size_t>::max() / step)
    return unsupported(Reason::InvalidArgument, out, reason);
  out->clear();
  out->reserve(count);
  const auto *base = static_cast<const u8 *>(data);
  const bool rhw = (fvf & abi::D3DFVF_XYZRHW) != 0;
  const bool normal = (fvf & abi::D3DFVF_NORMAL) != 0;
  const bool diffuse = (fvf & abi::D3DFVF_DIFFUSE) != 0;
  const bool tex = ((fvf >> 8) & 7u) != 0;
  for (size_t i = 0; i < count; ++i) {
    const u8 *p = base + i * step;
    BackendVertex v;
    size_t offset = 0;
    auto loadFloat = [&]() {
      float value = 0;
      std::memcpy(&value, p + offset, sizeof(value));
      offset += sizeof(value);
      return value;
    };
    v.position.x = loadFloat();
    v.position.y = loadFloat();
    v.position.z = loadFloat();
    v.position.w = rhw ? loadFloat() : 1.0f;
    if (normal) {
      v.normal.x = loadFloat();
      v.normal.y = loadFloat();
      v.normal.z = loadFloat();
    }
    if (diffuse) {
      u32 color = 0;
      std::memcpy(&color, p + offset, sizeof(color));
      offset += sizeof(color);
      v.diffuse = makeColor(color);
    }
    if (tex) {
      v.u = loadFloat();
      v.v = loadFloat();
    }
    out->push_back(v);
  }
  return ok(out, reason);
}

Status convertSurfaceToArgb(const Surface &src, std::vector<u8> *out, Reason *reason) {
  if (!out || !src.valid())
    return unsupported(Reason::InvalidSurface, out, reason);
  out->resize(static_cast<size_t>(src.width()) * static_cast<size_t>(src.height()) * 4);
  for (int y = 0; y < src.height(); ++y) {
    for (int x = 0; x < src.width(); ++x) {
      const u32 argb = packColor(src.get(x, y));
      u8 *p = out->data() + (static_cast<size_t>(y) * src.width() + x) * 4;
      p[0] = static_cast<u8>(argb);
      p[1] = static_cast<u8>(argb >> 8);
      p[2] = static_cast<u8>(argb >> 16);
      p[3] = static_cast<u8>(argb >> 24);
    }
  }
  return ok(out, reason);
}

Status convertArgbToSurface(const u8 *argb, int width, int height, Surface *dst,
                            Reason *reason) {
  if (!argb || !dst || !dst->valid() || dst->width() != width || dst->height() != height)
    return unsupported(Reason::DimensionMismatch, dst, reason);
  const PixelFormat format = dst->format();
  const size_t bpp = bytesPerPixel(format);
  if (bpp == 0)
    return unsupported(Reason::InvalidFormat, dst, reason);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const u8 *p = argb + (static_cast<size_t>(y) * width + x) * 4;
      const u32 raw = static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) |
                      (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24);
      const Color color = makeColor(raw);
      u8 *q = dst->row(y) + static_cast<size_t>(x) * bpp;
      if (format == PixelFormat::PAL8) {
        const Palette *palette = dst->palette.get();
        int best = 0;
        int bestDistance = std::numeric_limits<int>::max();
        if (palette) {
          for (int i = 0; i < 256; ++i) {
            const Color &entry = palette->entries[i];
            const int dr = static_cast<int>(entry.r) - color.r;
            const int dg = static_cast<int>(entry.g) - color.g;
            const int db = static_cast<int>(entry.b) - color.b;
            const int distance = dr * dr + dg * dg + db * db;
            if (distance < bestDistance) {
              bestDistance = distance;
              best = i;
            }
          }
        }
        *q = static_cast<u8>(best);
        continue;
      }
      const u32 mapped = mapColor(format, color);
      if (format == PixelFormat::ARGB8888) {
        q[0] = p[0];
        q[1] = p[1];
        q[2] = p[2];
        q[3] = p[3];
      } else if (bpp == 1) {
        *q = static_cast<u8>(mapped);
      } else if (bpp == 2) {
        q[0] = static_cast<u8>(mapped);
        q[1] = static_cast<u8>(mapped >> 8);
      } else {
        q[0] = static_cast<u8>(mapped >> 16);
        q[1] = static_cast<u8>(mapped >> 8);
        q[2] = static_cast<u8>(mapped);
      }
    }
  }
  return ok(dst, reason);
}

Status mapBackendStateToRasterizer(const BackendState &state, Shading shading,
                                   const Surface *texture, Rasterizer *target,
                                   Reason *reason) {
  if (!target)
    return unsupported(Reason::InvalidArgument, target, reason);
  if (state.texture != 0 && !texture)
    return unsupported(Reason::InvalidHandle, target, reason);
  target->setTransform(TransformState::World, state.world);
  target->setTransform(TransformState::View, state.view);
  target->setTransform(TransformState::Projection, state.projection);
  target->setViewport(state.viewport);
  target->setScissor(state.scissor);
  target->setCullMode(state.cull);
  target->setBlendMode(state.blend);
  target->setTextureFilter(state.filter);
  target->setWrapMode(state.wrap);
  target->setDepthTest(state.depthTest);
  target->setDepthWrite(state.depthWrite);
  target->setAlphaTest(state.alphaTest);
  target->setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
  target->setMaterial(state.material);
  target->setAmbientLight(state.ambient);
  for (size_t i = 0; i < state.lights.size(); ++i) {
    if (state.lightEnabled[i])
      target->setLight(static_cast<int>(i), state.lights[i]);
    else
      target->disableLight(static_cast<int>(i));
  }
  target->setShading(shading);
  target->setTexture(texture);
  return ok(target, reason);
}

Status drawSoftwareFallback(const BackendState &state, Shading shading,
                            const Surface *texture, BackendPrimitive primitive,
                            const BackendVertex *vertices, size_t count, Surface *target,
                            Reason *reason) {
  if (!target || !vertices || count == 0)
    return unsupported(Reason::InvalidArgument, target, reason);
  if (primitive != BackendPrimitive::PointList && primitive != BackendPrimitive::LineList &&
      primitive != BackendPrimitive::TriangleList)
    return unsupported(Reason::FallbackPrimitiveNotRepresentable, target, reason);
  Rasterizer raster(*target);
  Status status = mapBackendStateToRasterizer(state, shading, texture, &raster, reason);
  if (status != Status::Ok)
    return status;
  std::vector<Vertex> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    converted.push_back({vertices[i].position, vertices[i].normal, vertices[i].diffuse,
                         vertices[i].u, vertices[i].v});
  }
  if (primitive == BackendPrimitive::PointList)
    raster.drawPoints(converted.data(), converted.size());
  else if (primitive == BackendPrimitive::LineList)
    raster.drawLines(converted.data(), converted.size());
  else
    raster.drawTriangles(converted.data(), converted.size());
  return ok(target, reason);
}

InputBackend::InputBackend(std::unique_ptr<Backend> backend) : backend_(std::move(backend)) {
  if (!backend_)
    throw std::invalid_argument("InputBackend requires a backend");
}

InputBackend::~InputBackend() {
  for (u64 handle : textures_)
    backend_->destroyResource(handle);
  for (const auto &entry : buffers_)
    backend_->destroyResource(entry.first);
}

BackendKind InputBackend::kind() const { return backend_->kind(); }

const char *InputBackend::pathName() const {
  if (backend_->kind() == BackendKind::Software)
    return "software";
  if (backend_->kind() == BackendKind::Vulkan)
    return "hardware:vulkan";
  return "unknown";
}

Status InputBackend::fail(Status status, Reason reason, const char **out) const {
  lastError_ = reasonName(reason);
  if (out)
    *out = lastError_.c_str();
  return status;
}

Status InputBackend::forward(Status status, const char **out) const {
  if (status == Status::Ok) {
    lastError_.clear();
    if (out)
      *out = nullptr;
    return status;
  }
  lastError_ = std::string("backend: ") + statusName(status);
  if (out)
    *out = lastError_.c_str();
  return status;
}

bool InputBackend::validTexture(u64 handle) const {
  return handle != 0 && textures_.find(handle) != textures_.end();
}

bool InputBackend::validBuffer(u64 handle) const {
  return handle != 0 && buffers_.find(handle) != buffers_.end();
}

size_t InputBackend::bufferVertexCount(u64 handle) const {
  const auto it = buffers_.find(handle);
  return it == buffers_.end() ? 0 : it->second.size();
}

Status InputBackend::initialize(int width, int height, PixelFormat format,
                                const char **reason) {
  if (width <= 0 || height <= 0 || bytesPerPixel(format) == 0)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  if (!backend_->available()) {
    lastError_ = std::string("backend unavailable: ") +
                 (backend_->unavailableReason() ? backend_->unavailableReason() : reasonName(Reason::BackendUnavailable));
    if (reason)
      *reason = lastError_.c_str();
    return Status::NoDevice;
  }
  return forward(backend_->initialize({width, height, format}), reason);
}

Status InputBackend::createTexture(const Surface &surface, u64 *handle,
                                   const char **reason) {
  if (!handle)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  Reason local = Reason::None;
  std::vector<u8> argb;
  Status status = convertSurfaceToArgb(surface, &argb, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  u64 created = 0;
  status = backend_->createTexture(surface.width(), surface.height(), PixelFormat::ARGB8888,
                                   argb.data(), &created);
  if (status != Status::Ok)
    return forward(status, reason);
  if (created == 0)
    return fail(Status::RuntimeError, Reason::BackendError, reason);
  textures_.insert(created);
  *handle = created;
  return forward(Status::Ok, reason);
}

Status InputBackend::updateTexture(u64 handle, const Surface &surface,
                                   const char **reason) {
  if (!validTexture(handle))
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  Reason local = Reason::None;
  std::vector<u8> argb;
  Status status = convertSurfaceToArgb(surface, &argb, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  return forward(backend_->updateTexture(handle, surface.width(), surface.height(), argb.data()),
                 reason);
}

Status InputBackend::uploadVertices(const Vertex *vertices, size_t count, u64 *handle,
                                    const char **reason) {
  if (!handle || !vertices || count == 0)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  std::vector<BackendVertex> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    BackendVertex vertex;
    Status status = mapVertex(vertices[i], &vertex);
    if (status != Status::Ok)
      return fail(status, Reason::InvalidArgument, reason);
    converted.push_back(vertex);
  }
  u64 created = 0;
  Status status = backend_->createBuffer(converted.data(), converted.size() * sizeof(BackendVertex),
                                         &created);
  if (status != Status::Ok)
    return forward(status, reason);
  if (created == 0)
    return fail(Status::RuntimeError, Reason::BackendError, reason);
  buffers_.emplace(created, std::move(converted));
  *handle = created;
  return forward(Status::Ok, reason);
}

Status InputBackend::uploadFvfVertices(const void *data, size_t bytes, size_t stride, u32 fvf,
                                       u64 *handle, const char **reason) {
  if (!handle)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  Reason local = Reason::None;
  std::vector<BackendVertex> converted;
  Status status = mapFvfVertices(data, bytes, stride, fvf, &converted, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  u64 created = 0;
  status = backend_->createBuffer(converted.data(), converted.size() * sizeof(BackendVertex),
                                  &created);
  if (status != Status::Ok)
    return forward(status, reason);
  if (created == 0)
    return fail(Status::RuntimeError, Reason::BackendError, reason);
  buffers_.emplace(created, std::move(converted));
  *handle = created;
  return forward(Status::Ok, reason);
}

Status InputBackend::uploadGrVertices(const GrVertex *vertices, size_t count, int width,
                                      int height, u64 *handle, const char **reason) {
  if (!handle || !vertices || count == 0 || width <= 0 || height <= 0)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  std::vector<BackendVertex> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    BackendVertex vertex;
    Status status = mapGrVertex(vertices[i], width, height, &vertex);
    if (status != Status::Ok)
      return fail(status, Reason::InvalidArgument, reason);
    converted.push_back(vertex);
  }
  u64 created = 0;
  Status status = backend_->createBuffer(converted.data(), converted.size() * sizeof(BackendVertex),
                                         &created);
  if (status != Status::Ok)
    return forward(status, reason);
  if (created == 0)
    return fail(Status::RuntimeError, Reason::BackendError, reason);
  buffers_.emplace(created, std::move(converted));
  *handle = created;
  return forward(Status::Ok, reason);
}

Status InputBackend::destroyResource(u64 handle, const char **reason) {
  if (handle == 0)
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  const auto texture = textures_.find(handle);
  if (texture != textures_.end()) {
    textures_.erase(texture);
    return forward(backend_->destroyResource(handle), reason);
  }
  const auto buffer = buffers_.find(handle);
  if (buffer != buffers_.end()) {
    buffers_.erase(buffer);
    return forward(backend_->destroyResource(handle), reason);
  }
  return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
}

Status InputBackend::setState(const BackendState &state, Shading shading,
                              const char **reason) {
  if (state.texture != 0 && !validTexture(state.texture))
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  Status status = backend_->restoreState(state);
  if (status != Status::Ok)
    return forward(status, reason);
  shading_ = shading;
  lastError_.clear();
  if (reason)
    *reason = nullptr;
  return Status::Ok;
}

Status InputBackend::applyRasterizerState(const LegacyRasterizerState &state,
                                          const char **reason) {
  Reason local = Reason::None;
  BackendState mapped;
  Status status = mapRasterizerState(state, &mapped, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  return setState(mapped, state.shading, reason);
}

Status InputBackend::applyD3DState(const D3DStateInput &state, const char **reason) {
  Reason local = Reason::None;
  BackendState mapped;
  Status status = mapD3DState(state, &mapped, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  return setState(mapped, state.base.shading, reason);
}

Status InputBackend::applyGlideState(const GlideStateInput &state, const char **reason) {
  Reason local = Reason::None;
  BackendState mapped;
  Status status = mapGlideState(state, &mapped, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  return setState(mapped, Shading::Gouraud, reason);
}

Status InputBackend::captureState(StateSnapshot *snapshot, const char **reason) {
  if (!snapshot)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  Status status = backend_->saveState(&snapshot->backend);
  if (status != Status::Ok)
    return forward(status, reason);
  snapshot->shading = shading_;
  snapshot->valid = true;
  return forward(Status::Ok, reason);
}

Status InputBackend::restoreState(const StateSnapshot &snapshot, const char **reason) {
  if (!snapshot.valid)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  return setState(snapshot.backend, snapshot.shading, reason);
}

Status InputBackend::clear(const Color &color, float depth, const char **reason) {
  return forward(backend_->clear(color, depth), reason);
}

Status InputBackend::draw(BackendPrimitive primitive, u64 vertexBuffer, size_t count,
                          const u32 *indices, size_t indexCount, const char **reason) {
  if (!validBuffer(vertexBuffer))
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  if (count == 0 || count > bufferVertexCount(vertexBuffer) || (indexCount != 0 && !indices))
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  if (indexCount != 0) {
    for (size_t i = 0; i < indexCount; ++i) {
      if (indices[i] >= count)
        return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
    }
    return forward(backend_->draw(primitive, nullptr, count, vertexBuffer, indices, indexCount),
                   reason);
  }
  return forward(backend_->draw(primitive, nullptr, count, vertexBuffer, nullptr, 0), reason);
}

Status InputBackend::drawD3D(u32 primitive, u64 vertexBuffer, size_t startVertex, size_t count,
                            const u32 *indices, size_t indexCount, const char **reason) {
  BackendPrimitive mapped = BackendPrimitive::TriangleList;
  Reason local = Reason::None;
  Status status = mapD3DPrimitive(primitive, &mapped, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  if (!validBuffer(vertexBuffer))
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  const auto &vertices = buffers_.find(vertexBuffer)->second;
  if (startVertex > vertices.size() || count > vertices.size() - startVertex ||
      (indexCount != 0 && !indices))
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  if (indexCount == 0 && count == 0)
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  if (indexCount == 0) {
    if (startVertex == 0)
      return forward(backend_->draw(mapped, nullptr, count, vertexBuffer, nullptr, 0), reason);
    return forward(backend_->draw(mapped, vertices.data() + startVertex, count, 0, nullptr, 0),
                   reason);
  }
  std::vector<u32> adjusted(indexCount);
  for (size_t i = 0; i < indexCount; ++i) {
    if (indices[i] >= count)
      return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
    adjusted[i] = static_cast<u32>(startVertex + indices[i]);
  }
  return forward(backend_->draw(mapped, vertices.data(), vertices.size(), 0, adjusted.data(),
                                adjusted.size()),
                 reason);
}

Status InputBackend::drawGlide(int mode, u64 vertexBuffer, size_t count,
                               const char **reason) {
  BackendPrimitive mapped = BackendPrimitive::TriangleList;
  Reason local = Reason::None;
  Status status = mapGlidePrimitive(mode, &mapped, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  if (!validBuffer(vertexBuffer))
    return fail(Status::InvalidArgument, Reason::InvalidHandle, reason);
  if (count == 0 || count > bufferVertexCount(vertexBuffer))
    return fail(Status::InvalidArgument, Reason::InvalidArgument, reason);
  return forward(backend_->draw(mapped, nullptr, count, vertexBuffer, nullptr, 0), reason);
}

Status InputBackend::present(const char **reason) {
  return forward(backend_->present(), reason);
}

Status InputBackend::readback(Surface *dst, const char **reason) {
  if (!dst || !dst->valid())
    return fail(Status::InvalidArgument, Reason::InvalidSurface, reason);
  Surface *front = backend_->frontSurface();
  if (!front)
    return fail(Status::Unsupported, Reason::NoCpuMirror, reason);
  Reason local = Reason::None;
  std::vector<u8> argb;
  Status status = convertSurfaceToArgb(*front, &argb, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  status = convertArgbToSurface(argb.data(), front->width(), front->height(), dst, &local);
  if (status != Status::Ok) {
    if (reason)
      *reason = reasonName(local);
    return status;
  }
  return forward(Status::Ok, reason);
}

} // namespace input
} // namespace ov
