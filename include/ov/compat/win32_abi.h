#pragma once

#include "ov/types.h"
#include <functional>

#ifndef OV_EXPORT
#if defined(_WIN32) && defined(OV_BUILDING_SHARED)
#define OV_EXPORT __declspec(dllexport)
#else
#define OV_EXPORT
#endif
#endif

#if defined(_WIN32) && !defined(_WIN64)
#define OV_STDCALL __stdcall
#else
#define OV_STDCALL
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

// DDCAPS_DX3: one-DWORD ddsCaps and 83 DWORDs total; trailing fields stay zero.
struct Caps3 {
  u32 size;
  u32 caps;
  u32 caps2;
  u32 colorKeyCaps;
  u32 fxCaps;
  u32 fxAlphaCaps;
  u32 palCaps;
  u32 stereoCaps;
  u32 alphaBltConstBitDepths;
  u32 alphaBltPixelBitDepths;
  u32 alphaBltSurfaceBitDepths;
  u32 alphaOverlayConstBitDepths;
  u32 alphaOverlayPixelBitDepths;
  u32 alphaOverlaySurfaceBitDepths;
  u32 zBufferBitDepths;
  u32 vidMemTotal;
  u32 vidMemFree;
  u32 maxVisibleOverlays;
  u32 currVisibleOverlays;
  u32 numFourCCCodes;
  u32 alignBoundarySrc;
  u32 alignSizeSrc;
  u32 alignBoundaryDest;
  u32 alignSizeDest;
  u32 alignStrideAlign;
  u32 rops[8];
  u32 surfaceCaps;
  u8 reserved[49 * 4];
};
static_assert(sizeof(Caps3) == 332, "DDCAPS_DX3 layout");

// Common prefix shared by DDCAPS_DX5/6/7; safe to fill for those versions.
struct Caps {
  u32 size;
  u32 caps;
  u32 caps2;
  u32 colorKeyCaps;
  u32 fxCaps;
  u32 fxAlphaCaps;
  u32 palCaps;
  u32 stereoCaps;
  u32 alphaBltConstBitDepths;
  u32 alphaBltPixelBitDepths;
  u32 alphaBltSurfaceBitDepths;
  u32 alphaOverlayConstBitDepths;
  u32 alphaOverlayPixelBitDepths;
  u32 alphaOverlaySurfaceBitDepths;
  u32 zBufferBitDepths;
  u32 vidMemTotal;
  u32 vidMemFree;
  u32 maxVisibleOverlays;
  u32 currVisibleOverlays;
  u32 numFourCCCodes;
  u32 alignBoundarySrc;
  u32 alignSizeSrc;
  u32 alignBoundaryDest;
  u32 alignSizeDest;
  u32 alignStrideAlign;
  u32 rops[8];
  Caps2 surfaceCaps;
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

// DDSURFACEDESC (v1): same prefix as SurfaceDesc2 but one-DWORD ddsCaps.
struct SurfaceDesc {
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
  u32 caps;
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
constexpr u32 DDSD_REFRESHRATE = 0x00040000;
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
constexpr u32 DDCKEY_SRCOVERLAY = 0x00000010;
constexpr u32 DDCKEY_DESTOVERLAY = 0x00000004;
constexpr u32 DDOVER_HIDE = 0x00000200;
constexpr u32 DDOVER_SHOW = 0x00004000;

constexpr u32 DDSCL_NORMAL = 0x00000008;
constexpr u32 DDSCL_FULLSCREEN = 0x00000001;
constexpr u32 DDSCL_EXCLUSIVE = 0x00000010;

constexpr u32 DDEDM_REFRESHRATES = 0x00000001;

constexpr u32 DDWAITVB_BLOCKBEGIN = 0x00000001;
constexpr u32 DDWAITVB_BLOCKBEGINEVENT = 0x00000002;
constexpr u32 DDWAITVB_BLOCKEND = 0x00000004;

constexpr HRESULT DDERR_ALREADYINITIALIZED = static_cast<HRESULT>(0x80060005u);
constexpr u32 DDCAPS_3D = 0x00000001;
constexpr u32 DDCAPS_BLT = 0x00000040;
constexpr u32 DDCAPS_BLTSTRETCH = 0x00000200;
constexpr u32 DDCAPS_GDI = 0x00000400;
constexpr u32 DDCAPS_COLORKEY = 0x00400000;
constexpr u32 DDCAPS_ALPHA = 0x00800000;
constexpr u32 DDCAPS_READSCANLINE = 0x00020000;
constexpr u32 DDCAPS_NOHARDWARE = 0x02000000;
constexpr u32 DDCAPS_BLTCOLORFILL = 0x04000000;
constexpr u32 DDCAPS_CANBLTSYSMEM = 0x80000000;
constexpr u32 DDCKEYCAPS_SRCBLT = 0x00000200;
constexpr u32 DDCKEYCAPS_DESTBLT = 0x00000001;
constexpr u32 DDFXCAPS_BLTALPHA = 0x00000001;
constexpr u32 DDFXCAPS_BLTSTRETCHX = 0x00004000;
constexpr u32 DDFXCAPS_BLTSTRETCHY = 0x00010000;
constexpr u32 DDBD_16 = 0x00000400;
constexpr u32 DDBD_24 = 0x00000200;
constexpr u32 DDBD_32 = 0x00000100;

constexpr int MAX_DDDEVICEID_STRING = 512;

struct DeviceIdentifier {
  char driver[512];
  char description[512];
  int64_t driverVersion;
  u32 vendorId;
  u32 deviceId;
  u32 subSysId;
  u32 revision;
  Guid deviceIdentifier;
};

struct DeviceIdentifier2 {
  char driver[512];
  char description[512];
  int64_t driverVersion;
  u32 vendorId;
  u32 deviceId;
  u32 subSysId;
  u32 revision;
  Guid deviceIdentifier;
  u32 whqlLevel;
};

// Wine ABI reference IIDs for DirectDraw 1-4 (ddraw.h).
constexpr Guid IID_IDirectDraw1 = {0x6c14db80, 0xa733, 0x11ce, {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
constexpr Guid IID_IDirectDraw2 = {0xb3a6f3e0, 0x2b43, 0x11cf, {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56}};
constexpr Guid IID_IDirectDraw3 = {0x618f8ad4, 0x8b7a, 0x11d0, {0x8f, 0xcc, 0x00, 0xc0, 0x4f, 0xd9, 0x18, 0x9d}};
constexpr Guid IID_IDirectDraw4 = {0x9c59509a, 0x39bd, 0x11d1, {0x8c, 0x4a, 0x00, 0xc0, 0x4f, 0xd9, 0x30, 0xc5}};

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
