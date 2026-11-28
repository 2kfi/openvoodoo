#pragma once

#include "surface.h"
#include <array>
#include <vector>

namespace ov {

enum class CullMode { None, Clockwise, CounterClockwise };
enum class BlendMode { None, Alpha, Additive, Multiply };
enum class TextureFilter { Nearest, Bilinear };
enum class WrapMode { Repeat, Clamp };
enum class Shading { Flat, Gouraud };
enum class LightType { Directional, Point };

struct Vertex {
  Vec4 position{0, 0, 0, 1};
  Vec4 normal{0, 0, 1, 0};
  Color diffuse{255, 255, 255, 255};
  float u = 0;
  float v = 0;
};

struct Material {
  Color ambient{0, 0, 0, 255};
  Color diffuse{255, 255, 255, 255};
  Color specular{0, 0, 0, 255};
  Color emissive{0, 0, 0, 255};
  float power = 0;
};

struct Light {
  LightType type = LightType::Directional;
  Vec4 position{0, 0, 1, 0};
  Vec4 direction{0, 0, -1, 0};
  Color diffuse{255, 255, 255, 255};
  Color specular{0, 0, 0, 255};
  float range = 0;
  float attenuation0 = 1;
  float attenuation1 = 0;
  float attenuation2 = 0;
};

enum class TransformState { View, Projection, World };

class Rasterizer {
public:
  explicit Rasterizer(Surface &target);

  void resize();
  void setViewport(const Rect &r) { viewport_ = r; }
  Rect viewport() const { return viewport_; }
  void setScissor(const Rect &r) { scissor_ = r; }

  void setTransform(TransformState state, const Mat4 &matrix);
  Mat4 transform(TransformState state) const;
  Mat4 combinedTransform() const;

  void setTexture(const Surface *texture) { texture_ = texture; }
  const Surface *texture() const { return texture_; }
  void setTextureFilter(TextureFilter filter) { filter_ = filter; }
  void setWrapMode(WrapMode mode) { wrap_ = mode; }

  void setCullMode(CullMode mode) { cull_ = mode; }
  void setBlendMode(BlendMode mode) { blend_ = mode; }
  void setShading(Shading shading) { shading_ = shading; }
  void setDepthTest(bool enabled) { depthTest_ = enabled; }
  void setDepthWrite(bool enabled) { depthWrite_ = enabled; }
  void setAlphaTest(u8 threshold) { alphaTest_ = threshold; }
  void setFog(bool enabled, Color color = {}, float start = 0, float end = 1);

  void setMaterial(const Material &m) { material_ = m; }
  void setAmbientLight(const Color &c) { ambient_ = c; }
  void setLight(int index, const Light &light);
  void disableLight(int index);

  void clear(const Color &color, float depth = 1.0f);
  void drawTriangles(const Vertex *vertices, size_t count);
  void drawTriangle(const Vertex &a, const Vertex &b, const Vertex &c);
  void drawLines(const Vertex *vertices, size_t count);
  void drawPoints(const Vertex *vertices, size_t count);
  void flush() {}

  Surface &target() { return target_; }
  const std::vector<float> &depthBuffer() const { return depth_; }

public:
  struct ClippedVertex {
    Vec4 position;
    Vec4 original;
    Color color;
    float u;
    float v;
    float invW;
  };

private:
  Color shade(const Vertex &v) const;
  ClippedVertex clipVertex(const Vertex &v) const;
  void rasterTriangle(const ClippedVertex &a, const ClippedVertex &b, const ClippedVertex &c);
  void rasterLine(const ClippedVertex &a, const ClippedVertex &b);
  void putPixel(int x, int y, float depth, const Color &color, float invW);
  Color sampleTexture(float u, float v, const Color &vertexColor) const;
  Color blendPixels(const Color &src, const Color &dst) const;
  std::vector<ClippedVertex> clipHomogeneous(const std::vector<ClippedVertex> &input) const;
  std::vector<ClippedVertex> clipScreen(const std::vector<ClippedVertex> &input) const;

  Surface &target_;
  std::vector<float> depth_;
  Rect viewport_{0, 0, 0, 0};
  Rect scissor_{0, 0, 0, 0};
  std::array<Mat4, 3> transforms_{Mat4::identity(), Mat4::identity(), Mat4::identity()};
  const Surface *texture_ = nullptr;
  TextureFilter filter_ = TextureFilter::Bilinear;
  WrapMode wrap_ = WrapMode::Repeat;
  CullMode cull_ = CullMode::None;
  BlendMode blend_ = BlendMode::None;
  Shading shading_ = Shading::Gouraud;
  bool depthTest_ = true;
  bool depthWrite_ = true;
  u8 alphaTest_ = 0;
  bool fogEnabled_ = false;
  Color fogColor_{0, 0, 0, 255};
  float fogStart_ = 0;
  float fogEnd_ = 1;
  Material material_;
  Color ambient_{0, 0, 0, 255};
  std::array<Light, 8> lights_{};
  std::array<bool, 8> lightEnabled_{};
};

} // namespace ov
