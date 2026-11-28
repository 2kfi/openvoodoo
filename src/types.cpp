#include "ov/types.h"
#include <cmath>

namespace ov {

Mat4 Mat4::identity() {
  Mat4 r{};
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
  return r;
}

Mat4 Mat4::perspective(float fovy, float aspect, float nearZ, float farZ) {
  Mat4 r{};
  const float f = 1.0f / std::tan(fovy * 0.5f);
  r.m[0] = f / aspect;
  r.m[5] = f;
  r.m[10] = (farZ + nearZ) / (nearZ - farZ);
  r.m[11] = -1.0f;
  r.m[14] = 2.0f * farZ * nearZ / (nearZ - farZ);
  return r;
}

Mat4 Mat4::orthographic(float left, float right, float bottom, float top, float nearZ, float farZ) {
  Mat4 r = identity();
  r.m[0] = 2.0f / (right - left);
  r.m[5] = 2.0f / (top - bottom);
  r.m[10] = 2.0f / (nearZ - farZ);
  r.m[12] = -(right + left) / (right - left);
  r.m[13] = -(top + bottom) / (top - bottom);
  r.m[14] = (farZ + nearZ) / (nearZ - farZ);
  return r;
}

Mat4 Mat4::multiply(const Mat4 &a, const Mat4 &b) {
  Mat4 r{};
  for (int col = 0; col < 4; ++col)
    for (int row = 0; row < 4; ++row) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k)
        sum += a.m[k * 4 + row] * b.m[col * 4 + k];
      r.m[col * 4 + row] = sum;
    }
  return r;
}

Vec4 Mat4::transform(const Vec4 &v) const {
  return {m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12] * v.w,
          m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13] * v.w,
          m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
          m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w};
}

} // namespace ov
