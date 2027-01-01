#include "ov/rasterizer.h"
#include <algorithm>
#include <cmath>

namespace ov {
namespace {

struct Vec3 {
  float x;
  float y;
  float z;
};

float clampFloat(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }

Vec3 normalize(Vec3 v) {
  const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  if (len < 1e-8f)
    return {0, 0, 0};
  return {v.x / len, v.y / len, v.z / len};
}

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Color addColor(const Color &a, const Color &b) {
  return {static_cast<u8>(std::min(255, static_cast<int>(a.r) + b.r)),
          static_cast<u8>(std::min(255, static_cast<int>(a.g) + b.g)),
          static_cast<u8>(std::min(255, static_cast<int>(a.b) + b.b)),
          static_cast<u8>(std::min(255, static_cast<int>(a.a) + b.a))};
}

Color scaleColor(const Color &c, float s, float alphaScale = 1.0f) {
  return {static_cast<u8>(clampFloat(c.r * s, 0, 255)),
          static_cast<u8>(clampFloat(c.g * s, 0, 255)),
          static_cast<u8>(clampFloat(c.b * s, 0, 255)),
          static_cast<u8>(clampFloat(c.a * alphaScale, 0, 255))};
}

using CV = Rasterizer::ClippedVertex;

CV lerpVertex(const CV &a, const CV &b, float t) {
  CV r;
  auto mix = [t](float x, float y) { return x + (y - x) * t; };
  r.position = {mix(a.position.x, b.position.x), mix(a.position.y, b.position.y),
                mix(a.position.z, b.position.z), mix(a.position.w, b.position.w)};
  r.original = {mix(a.original.x, b.original.x), mix(a.original.y, b.original.y),
                mix(a.original.z, b.original.z), mix(a.original.w, b.original.w)};
  r.color = {static_cast<u8>(mix(a.color.r, b.color.r)), static_cast<u8>(mix(a.color.g, b.color.g)),
             static_cast<u8>(mix(a.color.b, b.color.b)), static_cast<u8>(mix(a.color.a, b.color.a))};
  r.u = mix(a.u, b.u);
  r.v = mix(a.v, b.v);
  r.invW = mix(a.invW, b.invW);
  return r;
}

template <typename ValueFn, typename BoundFn>
std::vector<CV> clipBy(const std::vector<CV> &input, ValueFn value, BoundFn boundary) {
  std::vector<CV> out;
  if (input.empty())
    return out;
  for (size_t i = 0; i < input.size(); ++i) {
    const CV &a = input[i];
    const CV &b = input[(i + 1) % input.size()];
    const float da = value(a) - boundary(a);
    const float db = value(b) - boundary(b);
    const bool inA = da >= 0;
    const bool inB = db >= 0;
    if (inA)
      out.push_back(a);
    if (inA != inB) {
      const float t = da / (da - db);
      out.push_back(lerpVertex(a, b, t));
    }
  }
  return out;
}

float edge(const CV &a, const CV &b, float x, float y) {
  return (b.position.x - a.position.x) * (y - a.position.y) -
         (b.position.y - a.position.y) * (x - a.position.x);
}

} // namespace

Rasterizer::Rasterizer(Surface &target) : target_(target) { resize(); }

void Rasterizer::resize() {
  viewport_ = {0, 0, target_.width(), target_.height()};
  scissor_ = viewport_;
  depth_.assign(static_cast<size_t>(target_.width()) * target_.height(), 1.0f);
}

void Rasterizer::setTransform(TransformState state, const Mat4 &matrix) {
  const size_t i = static_cast<size_t>(state);
  if (i < transforms_.size())
    transforms_[i] = matrix;
}

Mat4 Rasterizer::transform(TransformState state) const {
  const size_t i = static_cast<size_t>(state);
  if (i < transforms_.size())
    return transforms_[i];
  return Mat4::identity();
}

Mat4 Rasterizer::combinedTransform() const {
  return Mat4::multiply(transforms_[2], Mat4::multiply(transforms_[0], transforms_[1]));
}

void Rasterizer::setLight(int index, const Light &light) {
  if (index >= 0 && index < 8) {
    lights_[index] = light;
    lightEnabled_[index] = true;
  }
}

void Rasterizer::disableLight(int index) {
  if (index >= 0 && index < 8)
    lightEnabled_[index] = false;
}

void Rasterizer::setFog(bool enabled, Color color, float start, float end) {
  fogEnabled_ = enabled;
  fogColor_ = color;
  fogStart_ = start;
  fogEnd_ = end;
}

Color Rasterizer::shade(const Vertex &v) const {
  bool anyLight = false;
  for (bool enabled : lightEnabled_)
    anyLight = anyLight || enabled;
  if (!anyLight)
    return v.diffuse;

  Color result = addColor(addColor(ambient_, material_.ambient), material_.emissive);
  const Vec3 n = normalize({v.normal.x, v.normal.y, v.normal.z});
  const Vec3 viewDir = normalize({-v.position.x, -v.position.y, -v.position.z});

  for (int i = 0; i < 8; ++i) {
    if (!lightEnabled_[i])
      continue;
    const Light &light = lights_[i];
    Vec3 dir;
    float attenuation = 1.0f;
    if (light.type == LightType::Directional) {
      dir = normalize({-light.direction.x, -light.direction.y, -light.direction.z});
    } else {
      const Vec3 toLight = {light.position.x - v.position.x, light.position.y - v.position.y,
                            light.position.z - v.position.z};
      const float distance = std::sqrt(dot(toLight, toLight));
      dir = normalize(toLight);
      attenuation = 1.0f / (light.attenuation0 + light.attenuation1 * distance +
                            light.attenuation2 * distance * distance);
      if (light.range > 0 && distance > light.range)
        attenuation = 0;
    }
    const float diffuseTerm = std::max(0.0f, dot(n, dir)) * attenuation;
    result = addColor(result, scaleColor(material_.diffuse, diffuseTerm));
    const Vec3 halfVector = normalize({dir.x + viewDir.x, dir.y + viewDir.y, dir.z + viewDir.z});
    const float specularTerm =
        material_.power > 0 ? std::pow(std::max(0.0f, dot(n, halfVector)), material_.power) * attenuation : 0;
    result = addColor(result, scaleColor(material_.specular, specularTerm));
  }

  result.r = static_cast<u8>(clampFloat(result.r * v.diffuse.r / 255.0f, 0, 255));
  result.g = static_cast<u8>(clampFloat(result.g * v.diffuse.g / 255.0f, 0, 255));
  result.b = static_cast<u8>(clampFloat(result.b * v.diffuse.b / 255.0f, 0, 255));
  result.a = v.diffuse.a;
  return result;
}

Rasterizer::ClippedVertex Rasterizer::clipVertex(const Vertex &v) const {
  CV out;
  if (v.position.w > 0 && v.position.w != 1.0f) {
    const float w = v.position.w;
    out.original = {v.position.x, v.position.y, v.position.z, 1};
    out.position = {v.position.x * w, v.position.y * w, (v.position.z * 2 - 1) * w, w};
  } else {
    out.original = v.position;
    out.position = combinedTransform().transform(v.position);
  }
  out.color = shade(v);
  out.u = v.u;
  out.v = v.v;
  out.invW = 0;
  return out;
}

std::vector<Rasterizer::ClippedVertex> Rasterizer::clipHomogeneous(
    const std::vector<CV> &input) const {
  constexpr float epsilon = 1e-5f;
  return clipBy(input, [](const CV &v) { return v.position.w; },
                [epsilon](const CV &) { return epsilon; });
}

std::vector<Rasterizer::ClippedVertex> Rasterizer::clipScreen(
    const std::vector<CV> &input) const {
  std::vector<CV> result = input;
  result = clipBy(result, [](const CV &v) { return v.position.x; },
                  [this](const CV &) { return static_cast<float>(viewport_.left); });
  result = clipBy(result, [](const CV &v) { return -v.position.x; },
                  [this](const CV &) { return -static_cast<float>(viewport_.right); });
  result = clipBy(result, [](const CV &v) { return v.position.y; },
                  [this](const CV &) { return static_cast<float>(viewport_.top); });
  result = clipBy(result, [](const CV &v) { return -v.position.y; },
                  [this](const CV &) { return -static_cast<float>(viewport_.bottom); });
  result = clipBy(result, [](const CV &v) { return v.position.z; }, [](const CV &) { return 0.0f; });
  result = clipBy(result, [](const CV &v) { return -v.position.z; }, [](const CV &) { return -1.0f; });
  return result;
}

Color Rasterizer::sampleTexture(float u, float v, const Color &vertexColor) const {
  if (!texture_ || !texture_->valid())
    return vertexColor;
  const int w = texture_->width();
  const int h = texture_->height();
  auto coord = [this](float value, int size) {
    if (wrap_ == WrapMode::Clamp)
      return clampFloat(value * size, 0, size - 1);
    float r = std::fmod(value, 1.0f);
    if (r < 0)
      r += 1;
    return r * size;
  };
  const float tx = coord(u, w);
  const float ty = coord(v, h);

  auto fetch = [this](int x, int y) {
    if (wrap_ == WrapMode::Repeat) {
      x = (x % texture_->width() + texture_->width()) % texture_->width();
      y = (y % texture_->height() + texture_->height()) % texture_->height();
    } else {
      x = std::clamp(x, 0, texture_->width() - 1);
      y = std::clamp(y, 0, texture_->height() - 1);
    }
    return texture_->get(x, y);
  };

  Color texel;
  if (filter_ == TextureFilter::Nearest) {
    texel = fetch(static_cast<int>(tx), static_cast<int>(ty));
  } else {
    const int x0 = static_cast<int>(std::floor(tx - 0.5f));
    const int y0 = static_cast<int>(std::floor(ty - 0.5f));
    const float fx = tx - 0.5f - x0;
    const float fy = ty - 0.5f - y0;
    const Color c00 = fetch(x0, y0);
    const Color c10 = fetch(x0 + 1, y0);
    const Color c01 = fetch(x0, y0 + 1);
    const Color c11 = fetch(x0 + 1, y0 + 1);
    auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    texel = {static_cast<u8>(mix(mix(c00.r, c10.r, fx), mix(c01.r, c11.r, fx), fy)),
             static_cast<u8>(mix(mix(c00.g, c10.g, fx), mix(c01.g, c11.g, fx), fy)),
             static_cast<u8>(mix(mix(c00.b, c10.b, fx), mix(c01.b, c11.b, fx), fy)),
             static_cast<u8>(mix(mix(c00.a, c10.a, fx), mix(c01.a, c11.a, fx), fy))};
  }
  return {static_cast<u8>(texel.r * vertexColor.r / 255),
          static_cast<u8>(texel.g * vertexColor.g / 255),
          static_cast<u8>(texel.b * vertexColor.b / 255),
          static_cast<u8>(texel.a * vertexColor.a / 255)};
}

Color Rasterizer::blendPixels(const Color &src, const Color &dst) const {
  switch (blend_) {
  case BlendMode::None:
    return src;
  case BlendMode::Alpha: {
    const float a = src.a / 255.0f;
    return {static_cast<u8>(src.r * a + dst.r * (1 - a)),
            static_cast<u8>(src.g * a + dst.g * (1 - a)),
            static_cast<u8>(src.b * a + dst.b * (1 - a)), 255};
  }
  case BlendMode::Additive:
    return {static_cast<u8>(std::min(255, static_cast<int>(src.r) + dst.r)),
            static_cast<u8>(std::min(255, static_cast<int>(src.g) + dst.g)),
            static_cast<u8>(std::min(255, static_cast<int>(src.b) + dst.b)), 255};
  case BlendMode::Multiply:
    return {static_cast<u8>(src.r * dst.r / 255), static_cast<u8>(src.g * dst.g / 255),
            static_cast<u8>(src.b * dst.b / 255), 255};
  }
  return src;
}

void Rasterizer::putPixel(int x, int y, float depth, const Color &color, float invW) {
  if (x < scissor_.left || x >= scissor_.right || y < scissor_.top || y >= scissor_.bottom)
    return;
  if (x < 0 || y < 0 || x >= target_.width() || y >= target_.height())
    return;
  if (color.a < alphaTest_)
    return;
  const size_t index = static_cast<size_t>(y) * target_.width() + x;
  if (depthTest_ && depth >= depth_[index])
    return;

  (void)invW;
  if (depthWrite_)
    depth_[index] = depth;
  target_.set(x, y, blendPixels(color, target_.get(x, y)));
}

void Rasterizer::rasterTriangle(const CV &a, const CV &b, const CV &c) {
  float area = edge(a, b, c.position.x, c.position.y);
  if (std::abs(area) < 1e-6f)
    return;
  if ((cull_ == CullMode::Clockwise && area > 0) ||
      (cull_ == CullMode::CounterClockwise && area < 0))
    return;
  const float sign = area < 0 ? -1.0f : 1.0f;
  area *= sign;

  const int minX = std::max(static_cast<int>(std::floor(std::min({a.position.x, b.position.x, c.position.x}))), scissor_.left);
  const int maxX = std::min(static_cast<int>(std::ceil(std::max({a.position.x, b.position.x, c.position.x}))), scissor_.right);
  const int minY = std::max(static_cast<int>(std::floor(std::min({a.position.y, b.position.y, c.position.y}))), scissor_.top);
  const int maxY = std::min(static_cast<int>(std::ceil(std::max({a.position.y, b.position.y, c.position.y}))), scissor_.bottom);

  for (int y = minY; y < maxY; ++y) {
    for (int x = minX; x < maxX; ++x) {
      const float px = x + 0.5f;
      const float py = y + 0.5f;
      float w0 = edge(b, c, px, py) * sign;
      float w1 = edge(c, a, px, py) * sign;
      float w2 = edge(a, b, px, py) * sign;
      if (w0 < 0 || w1 < 0 || w2 < 0)
        continue;
      const float l0 = w0 / area;
      const float l1 = w1 / area;
      const float l2 = w2 / area;
      const float invW = l0 * a.invW + l1 * b.invW + l2 * c.invW;
      if (invW <= 0)
        continue;
      const float u = (l0 * a.u * a.invW + l1 * b.u * b.invW + l2 * c.u * c.invW) / invW;
      const float v = (l0 * a.v * a.invW + l1 * b.v * b.invW + l2 * c.v * c.invW) / invW;
      const float depth = (l0 * a.position.z * a.invW + l1 * b.position.z * b.invW +
                           l2 * c.position.z * c.invW) /
                          invW;
      Color vertexColor;
      auto mixChannel = [&](u8 p, u8 q, u8 r) {
        return static_cast<u8>(clampFloat(l0 * p + l1 * q + l2 * r, 0, 255));
      };
      vertexColor.r = mixChannel(a.color.r, b.color.r, c.color.r);
      vertexColor.g = mixChannel(a.color.g, b.color.g, c.color.g);
      vertexColor.b = mixChannel(a.color.b, b.color.b, c.color.b);
      vertexColor.a = mixChannel(a.color.a, b.color.a, c.color.a);

      Color value = sampleTexture(u, v, vertexColor);
      if (fogEnabled_) {
        const float t = clampFloat((depth - fogStart_) / (fogEnd_ - fogStart_), 0, 1);
        value.r = static_cast<u8>(value.r * (1 - t) + fogColor_.r * t);
        value.g = static_cast<u8>(value.g * (1 - t) + fogColor_.g * t);
        value.b = static_cast<u8>(value.b * (1 - t) + fogColor_.b * t);
      }
      if (value.a < alphaTest_)
        continue;
      const size_t index = static_cast<size_t>(y) * target_.width() + x;
      if (depthTest_ && depth >= depth_[index])
        continue;
      if (depthWrite_)
        depth_[index] = depth;
      const Color dst = target_.get(x, y);
      target_.set(x, y, blendPixels(value, dst));
    }
  }
}

void Rasterizer::rasterLine(const CV &a, const CV &b) {
  const int x0 = static_cast<int>(std::round(a.position.x));
  const int y0 = static_cast<int>(std::round(a.position.y));
  const int x1 = static_cast<int>(std::round(b.position.x));
  const int y1 = static_cast<int>(std::round(b.position.y));
  const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
  if (steps == 0) {
    putPixel(x0, y0, a.position.z, a.color, a.invW);
    return;
  }
  for (int i = 0; i <= steps; ++i) {
    const float t = static_cast<float>(i) / steps;
    CV p = lerpVertex(a, b, t);
    putPixel(static_cast<int>(std::round(p.position.x)), static_cast<int>(std::round(p.position.y)),
             p.position.z, p.color, p.invW);
  }
}

void Rasterizer::clear(const Color &color, float depth) {
  const Rect area = {std::max(0, viewport_.left), std::max(0, viewport_.top),
                     std::min(target_.width(), viewport_.right),
                     std::min(target_.height(), viewport_.bottom)};
  for (int y = area.top; y < area.bottom; ++y) {
    for (int x = area.left; x < area.right; ++x) {
      target_.set(x, y, color);
      depth_[static_cast<size_t>(y) * target_.width() + x] = depth;
    }
  }
}

void Rasterizer::drawTriangles(const Vertex *vertices, size_t count) {
  for (size_t i = 0; i + 2 < count; i += 3)
    drawTriangle(vertices[i], vertices[i + 1], vertices[i + 2]);
}

void Rasterizer::drawTriangle(const Vertex &va, const Vertex &vb, const Vertex &vc) {
  std::vector<CV> polygon = {clipVertex(va), clipVertex(vb), clipVertex(vc)};
  polygon = clipHomogeneous(polygon);
  if (polygon.size() < 3)
    return;
  if (shading_ == Shading::Flat)
    for (size_t i = 1; i < polygon.size(); ++i)
      polygon[i].color = polygon[0].color;
  for (CV &v : polygon) {
    const float w = v.position.w;
    const float ndcX = v.position.x / w;
    const float ndcY = v.position.y / w;
    const float ndcZ = v.position.z / w;
    v.position.x = viewport_.left + (ndcX * 0.5f + 0.5f) * (viewport_.right - viewport_.left);
    v.position.y = viewport_.top + (0.5f - ndcY * 0.5f) * (viewport_.bottom - viewport_.top);
    v.position.z = clampFloat(ndcZ * 0.5f + 0.5f, 0, 1);
    v.invW = 1.0f / w;
  }
  polygon = clipScreen(polygon);
  if (polygon.size() < 3)
    return;
  for (size_t i = 1; i + 1 < polygon.size(); ++i)
    rasterTriangle(polygon[0], polygon[i], polygon[i + 1]);
}

void Rasterizer::drawLines(const Vertex *vertices, size_t count) {
  for (size_t i = 0; i + 1 < count; i += 2) {
    std::vector<CV> line = {clipVertex(vertices[i]), clipVertex(vertices[i + 1])};
    line = clipHomogeneous(line);
    if (line.size() < 2)
      continue;
    for (CV &v : line) {
      const float w = v.position.w;
      v.position.x = viewport_.left + (v.position.x / w * 0.5f + 0.5f) * (viewport_.right - viewport_.left);
      v.position.y = viewport_.top + (0.5f - v.position.y / w * 0.5f) * (viewport_.bottom - viewport_.top);
      v.position.z = clampFloat(v.position.z / w * 0.5f + 0.5f, 0, 1);
      v.invW = 1.0f / w;
    }
    line = clipScreen(line);
    if (line.size() >= 2)
      rasterLine(line[0], line[1]);
  }
}

void Rasterizer::drawPoints(const Vertex *vertices, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    CV v = clipVertex(vertices[i]);
    if (v.position.w <= 0)
      continue;
    v.position.x = viewport_.left + (v.position.x / v.position.w * 0.5f + 0.5f) * (viewport_.right - viewport_.left);
    v.position.y = viewport_.top + (0.5f - v.position.y / v.position.w * 0.5f) * (viewport_.bottom - viewport_.top);
    v.position.z = clampFloat(v.position.z / v.position.w * 0.5f + 0.5f, 0, 1);
    v.invW = 1.0f / v.position.w;
    putPixel(static_cast<int>(std::round(v.position.x)), static_cast<int>(std::round(v.position.y)),
             v.position.z, v.color, v.invW);
  }
}

} // namespace ov
