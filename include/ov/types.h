#pragma once

#include <cstdint>
#include <cstring>

namespace ov {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i32 = int32_t;

using HRESULT = int32_t;
using ULONG = uint32_t;
using UINT = uint32_t;
using DWORD = uint32_t;
using WORD = uint16_t;
using BYTE = uint8_t;
using BOOL = int32_t;
using LPVOID = void *;

constexpr HRESULT S_OK = 0;
constexpr HRESULT S_FALSE = 1;
constexpr HRESULT E_FAIL = static_cast<HRESULT>(0x80004005u);
constexpr HRESULT E_INVALIDARG = static_cast<HRESULT>(0x80070057u);
constexpr HRESULT E_NOINTERFACE = static_cast<HRESULT>(0x80004002u);
constexpr HRESULT E_OUTOFMEMORY = static_cast<HRESULT>(0x8007000eu);
constexpr HRESULT E_NOTIMPL = static_cast<HRESULT>(0x80004001u);
constexpr HRESULT DDERR_INVALIDPARAMS = static_cast<HRESULT>(0x80070057u);
constexpr HRESULT DDERR_INVALIDOBJECT = static_cast<HRESULT>(0x8007000eu);
constexpr HRESULT DDERR_UNSUPPORTED = E_NOTIMPL;
constexpr HRESULT DDERR_SURFACELOST = static_cast<HRESULT>(0x88010001u);
constexpr HRESULT DDERR_SURFACEBUSY = static_cast<HRESULT>(0x88010004u);

struct Guid {
  u32 data1;
  u16 data2;
  u16 data3;
  u8 data4[8];
};

constexpr Guid IID_IUnknown = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
constexpr Guid IID_IDirectDraw = {0x6c14db80, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
constexpr Guid IID_IDirectDraw7 = {0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0, 0x60, 0x97, 0x97, 0xea, 0x5b}};
constexpr Guid IID_IDirectDrawSurface7 = {0x06675a80, 0x3b9b, 0x11d2, {0xb9, 0x2f, 0, 0x60, 0x97, 0x97, 0xea, 0x5b}};
constexpr Guid IID_IDirect3DDevice7 = {0xf5049e79, 0x4861, 0x11d2, {0xa4, 0x07, 0, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};

inline bool operator==(const Guid &a, const Guid &b) {
  return a.data1 == b.data1 && a.data2 == b.data2 && a.data3 == b.data3 &&
         std::memcmp(a.data4, b.data4, 8) == 0;
}

struct Point {
  i32 x;
  i32 y;
};

struct Rect {
  i32 left;
  i32 top;
  i32 right;
  i32 bottom;
};

struct Color {
  u8 r;
  u8 g;
  u8 b;
  u8 a;
};

constexpr Color makeColor(u32 argb) {
  return {static_cast<u8>(argb >> 16), static_cast<u8>(argb >> 8),
          static_cast<u8>(argb), static_cast<u8>(argb >> 24)};
}

inline u32 packColor(const Color &c) {
  return (static_cast<u32>(c.a) << 24) | (static_cast<u32>(c.r) << 16) |
         (static_cast<u32>(c.g) << 8) | c.b;
}

struct Vec4 {
  float x;
  float y;
  float z;
  float w;
};

struct Mat4 {
  float m[16];

  static Mat4 identity();
  static Mat4 perspective(float fovy, float aspect, float nearZ, float farZ);
  static Mat4 orthographic(float left, float right, float bottom, float top, float nearZ, float farZ);
  static Mat4 multiply(const Mat4 &a, const Mat4 &b);
  Vec4 transform(const Vec4 &v) const;
};

} // namespace ov
