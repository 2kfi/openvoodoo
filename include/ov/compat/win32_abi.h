#pragma once

#include "ov/types.h"
#include <functional>

#if defined(_WIN32) && !defined(_WIN64)
#define OV_STDCALL __stdcall
#define OV_EXPORT __declspec(dllexport)
#else
#define OV_STDCALL
#define OV_EXPORT
#endif

namespace ov {
namespace abi {

using HWND = void *;
using HDC = void *;
using HANDLE = void *;
using LONG = int32_t;

struct PaletteEntry {
  u8 red;
  u8 green;
  u8 blue;
  u8 flags;
};

struct ColorKey {
  u32 low;
  u32 high;
};

struct Caps2 {
  u32 caps;
  u32 caps2;
  u32 caps3;
  u32 caps4;
};

struct PixelFormat {
  u32 size;
  u32 flags;
  u32 fourCC;
  u32 bitCount;
  u32 rMask;
  u32 gMask;
  u32 bMask;
  u32 alphaMask;
};

struct SurfaceDesc2 {
  u32 size;
  u32 flags;
  u32 height;
  u32 width;
  union {
    LONG pitch;
    u32 linearSize;
  };
  union {
    u32 backBufferCount;
    u32 depth;
  };
  union {
    u32 mipMapCount;
    u32 refreshRate;
    u32 srcVBHandle;
  };
  u32 alphaBitDepth;
  u32 reserved;
  void *surface;
  ColorKey destOverlayKey;
  ColorKey destBltKey;
  ColorKey srcOverlayKey;
  ColorKey srcBltKey;
  PixelFormat pixelFormat;
  Caps2 caps;
  u32 textureStage;
};

struct BltFx {
  u32 value[25];
};

constexpr u32 DDPF_ALPHAPIXELS = 0x00000001;
constexpr u32 DDPF_ALPHA = 0x00000002;
constexpr u32 DDPF_FOURCC = 0x00000004;
constexpr u32 DDPF_PALETTEINDEXED8 = 0x00000020;
constexpr u32 DDPF_RGB = 0x00000040;
constexpr u32 DDPF_ZBUFFER = 0x00000400;

constexpr u32 DDSD_CAPS = 0x00000001;
constexpr u32 DDSD_HEIGHT = 0x00000002;
constexpr u32 DDSD_WIDTH = 0x00000004;
constexpr u32 DDSD_PITCH = 0x00000008;
constexpr u32 DDSD_BACKBUFFERCOUNT = 0x00000020;
constexpr u32 DDSD_PIXELFORMAT = 0x00001000;

constexpr u32 DDSCAPS_BACKBUFFER = 0x00000004;
constexpr u32 DDSCAPS_COMPLEX = 0x00000008;
constexpr u32 DDSCAPS_FLIP = 0x00000010;
constexpr u32 DDSCAPS_FRONTBUFFER = 0x00000020;
constexpr u32 DDSCAPS_OFFSCREENPLAIN = 0x00000040;
constexpr u32 DDSCAPS_PALETTE = 0x00000100;
constexpr u32 DDSCAPS_PRIMARYSURFACE = 0x00000200;
constexpr u32 DDSCAPS_TEXTURE = 0x00001000;
constexpr u32 DDSCAPS_3DDEVICE = 0x00002000;
constexpr u32 DDSCAPS_VIDEOMEMORY = 0x00004000;
constexpr u32 DDSCAPS_ZBUFFER = 0x00020000;

constexpr u32 DDPCAPS_4BIT = 0x00000001;
constexpr u32 DDPCAPS_8BIT = 0x00000004;
constexpr u32 DDPCAPS_INITIALIZE = 0x00000008;
constexpr u32 DDPCAPS_1BIT = 0x00000100;
constexpr u32 DDPCAPS_2BIT = 0x00000200;
constexpr u32 DDPCAPS_ALLOW256 = 0x00000040;

constexpr u32 DDBLT_COLORFILL = 0x00000400;
constexpr u32 DDBLT_KEYDEST = 0x00002000;
constexpr u32 DDBLT_KEYSRC = 0x00008000;
constexpr u32 DDBLT_KEYSRCOVERRIDE = 0x00010000;
constexpr u32 DDBLT_ALPHASRCCONSTOVERRIDE = 0x00000040;

constexpr u32 DDBLTFAST_SRCCOLORKEY = 0x00000001;
constexpr u32 DDBLTFAST_DESTCOLORKEY = 0x00000002;

constexpr u32 DDCKEY_SRCBLT = 0x00000008;
constexpr u32 DDCKEY_DESTBLT = 0x00000002;

constexpr u32 DDSCL_NORMAL = 0x00000008;
constexpr u32 DDSCL_FULLSCREEN = 0x00000001;

} // namespace abi

extern "C" {
OV_EXPORT HRESULT OV_STDCALL DirectDrawCreate(Guid *guid, void **result, void *outer);
OV_EXPORT HRESULT OV_STDCALL DirectDrawCreateEx(Guid *guid, void **result, const Guid &iid,
                                                void *outer);
OV_EXPORT HRESULT OV_STDCALL DirectDrawCreateClipper(u32 flags, void **result, void *outer);
}

} // namespace ov

namespace std {
template <> struct hash<ov::Guid> {
  size_t operator()(const ov::Guid &guid) const noexcept {
    size_t value = guid.data1;
    value = value * 31 + guid.data2;
    value = value * 31 + guid.data3;
    for (uint8_t byte : guid.data4)
      value = value * 31 + byte;
    return value;
  }
};
} // namespace std
