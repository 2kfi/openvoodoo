#pragma once

#include "win32_abi.h"
#include <cstddef>

namespace ov {
namespace abi {

constexpr Guid IID_IDirect3D7 = {0xf5049e77, 0x4861, 0x11d2, {0xa4, 0x07, 0, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};
constexpr Guid IID_IDirect3D8 = {0x1dd9e8da, 0x1c77, 0x4d40, {0xb0, 0xcf, 0x98, 0xfe, 0xfd, 0xff, 0x95, 0x12}};
constexpr Guid IID_IDirect3D9 = {0x81bdcbca, 0x64d4, 0x426d, {0xae, 0x8d, 0xad, 0x01, 0x47, 0xf4, 0x27, 0x5c}};
constexpr Guid IID_IDirect3DDevice8 = {0x7385e5df, 0x8fe8, 0x41d5, {0x86, 0xb6, 0xd7, 0xb4, 0x85, 0x47, 0xb6, 0xcf}};
constexpr Guid IID_IDirect3DDevice9 = {0xd0223b96, 0xbf7a, 0x43fd, {0x92, 0xbd, 0xa4, 0x3b, 0x0d, 0x82, 0xb9, 0xeb}};
constexpr Guid IID_IDirect3DVertexBuffer7 = {0xf5049e7d, 0x4861, 0x11d2, {0xa4, 0x07, 0, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};
constexpr Guid IID_IDirect3DVertexBuffer8 = {0x8aeeeac7, 0x05f9, 0x44d4, {0xb5, 0x91, 0, 0x0b, 0x0d, 0xf1, 0xcb, 0x95}};
constexpr Guid IID_IDirect3DVertexBuffer9 = {0xb64bb1b5, 0xfd70, 0x4df6, {0xbf, 0x91, 0x19, 0xd0, 0xa1, 0x24, 0x55, 0xe3}};
constexpr Guid IID_IDirect3DTexture8 = {0xe4cdd575, 0x2866, 0x4f01, {0xb1, 0x2e, 0x7e, 0xec, 0xe1, 0xec, 0x93, 0x58}};
constexpr Guid IID_IDirect3DTexture9 = {0x85c31227, 0x3de5, 0x4f00, {0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5}};
constexpr Guid IID_IDirect3DBaseTexture8 = {0xb4211cfa, 0x51b9, 0x4a9f, {0xab, 0x78, 0xdb, 0x99, 0xb2, 0xbb, 0x67, 0x8e}};
constexpr Guid IID_IDirect3DBaseTexture9 = {0x580ca87e, 0x1d3c, 0x4d54, {0x99, 0x1d, 0xb7, 0xd3, 0xe3, 0xc2, 0x98, 0xce}};
constexpr Guid IID_IDirect3DSurface8 = {0xb96eebca, 0xb326, 0x4ea5, {0x88, 0x2f, 0x2f, 0xf5, 0xba, 0xe0, 0x21, 0xdd}};
constexpr Guid IID_IDirect3DSurface9 = {0x0cfbaf3a, 0x9ff6, 0x429a, {0x99, 0xb3, 0xa2, 0x79, 0x6a, 0xf8, 0xb8, 0x9b}};
constexpr Guid IID_IDirect3DStateBlock9 = {0xb07c4fe5, 0x310d, 0x4ba8, {0xa2, 0x3c, 0x4f, 0x0f, 0x20, 0x6f, 0x21, 0x8b}};
constexpr Guid IID_IDirect3DQuery9 = {0xd9771460, 0xa695, 0x4f26, {0xbb, 0xd3, 0x27, 0xb8, 0x40, 0xb5, 0x41, 0xcc}};
constexpr Guid IID_IDirect3DVertexDeclaration9 = {0xdd13c59c, 0x36fa, 0x4098, {0xa8, 0xfb, 0xc7, 0xed, 0x39, 0xdc, 0x85, 0x46}};
constexpr Guid IID_IDirect3DIndexBuffer9 = {0x7c9dd65e, 0xd3f7, 0x4529, {0xac, 0xee, 0x78, 0x58, 0x30, 0xac, 0xde, 0x35}};
constexpr Guid IID_IDirect3DSwapChain9 = {0x794950f2, 0xadfc, 0x458a, {0x90, 0x5e, 0x10, 0xa1, 0x0b, 0x0b, 0x50, 0x3b}};

constexpr u32 D3D_SDK_VERSION_8 = 220;
constexpr u32 D3D_SDK_VERSION_9 = 32;

constexpr u32 D3DFMT_A8R8G8B8 = 21;
constexpr u32 D3DFMT_X8R8G8B8 = 22;
constexpr u32 D3DFMT_R5G6B5 = 23;
constexpr u32 D3DFMT_X1R5G5B5 = 25;
constexpr u32 D3DDEVTYPE_HAL = 1;
constexpr u32 D3DDEVTYPE_REF = 2;
constexpr u32 D3DCREATE_SOFTWARE_VERTEXPROCESSING = 0x00000020;
constexpr u32 D3DENUM_NO_WHQL_LEVEL = 0x00000002;
constexpr u32 D3DMULTISAMPLE_NONE = 0;

constexpr u32 D3DTS_VIEW = 2;
constexpr u32 D3DTS_PROJECTION = 3;
constexpr u32 D3DTS_WORLD = 256;
constexpr u32 D3DRS_ZENABLE = 7;
constexpr u32 D3DRS_ZWRITEENABLE = 14;
constexpr u32 D3DRS_ALPHATESTENABLE = 15;
constexpr u32 D3DRS_ALPHAREF = 16;
constexpr u32 D3DRS_SRCBLEND = 19;
constexpr u32 D3DRS_DESTBLEND = 20;
constexpr u32 D3DRS_CULLMODE = 22;
constexpr u32 D3DTSS_CONSTANT = 32;
constexpr u32 D3DSBT_ALL = 1;
constexpr u32 D3DSBT_PIXELSTATE = 2;
constexpr u32 D3DSBT_VERTEXSTATE = 3;

constexpr u32 D3DFVF_XYZ = 0x002;
constexpr u32 D3DFVF_XYZRHW = 0x004;
constexpr u32 D3DFVF_NORMAL = 0x010;
constexpr u32 D3DFVF_DIFFUSE = 0x040;
constexpr u32 D3DFVF_SPECULAR = 0x080;
constexpr u32 D3DFVF_TEX1 = 0x100;

constexpr u32 D3DPT_POINTLIST = 1;
constexpr u32 D3DPT_LINELIST = 2;
constexpr u32 D3DPT_LINESTRIP = 3;
constexpr u32 D3DPT_TRIANGLELIST = 4;
constexpr u32 D3DPT_TRIANGLESTRIP = 5;
constexpr u32 D3DPT_TRIANGLEFAN = 6;

// Published D3D7/8/9 cull and blend values. Mirrored in ov::input::d3d.
constexpr u32 D3DCULL_NONE = 1;
constexpr u32 D3DCULL_CW = 2;
constexpr u32 D3DCULL_CCW = 3;
constexpr u32 D3DBLEND_ZERO = 1;
constexpr u32 D3DBLEND_ONE = 2;
constexpr u32 D3DBLEND_SRCCOLOR = 3;
constexpr u32 D3DBLEND_INVSRCCOLOR = 4;
constexpr u32 D3DBLEND_SRCALPHA = 5;
constexpr u32 D3DBLEND_INVSRCALPHA = 6;
constexpr u32 D3DBLEND_DESTALPHA = 7;
constexpr u32 D3DBLEND_INVDESTALPHA = 8;
constexpr u32 D3DBLEND_DESTCOLOR = 9;
constexpr u32 D3DBLEND_INVDESTCOLOR = 10;

constexpr u32 D3DLIGHT_POINT = 1;
constexpr u32 D3DLIGHT_SPOT = 2;
constexpr u32 D3DLIGHT_DIRECTIONAL = 3;
constexpr u32 D3DCLIPSTATUS_STATUS = 1;
constexpr u32 D3DCLIPSTATUS_EXTENTS2 = 2;
constexpr u32 D3DCLIPSTATUS_EXTENTS3 = 4;
constexpr u32 D3DDP_MAXTEXCOORD = 8;

constexpr HRESULT D3DERR_INVALIDCALL = static_cast<HRESULT>(0x8876086cu);
constexpr HRESULT D3DERR_NOTAVAILABLE = static_cast<HRESULT>(0x8876086au);

struct D3DDisplayMode {
  u32 width;
  u32 height;
  u32 refreshRate;
  u32 format;
};

// D3DADAPTER_IDENTIFIER8 (MAX_DEVICE_IDENTIFIER_STRING == 512); LARGE_INTEGER is 8-byte aligned on Win32 and Win64.
struct D3DAdapterIdentifier8 {
  char driver[512];
  char description[512];
  alignas(8) u64 driverVersion;
  u32 vendorId;
  u32 deviceId;
  u32 subSysId;
  u32 revision;
  Guid deviceIdentifier;
  u32 whqlLevel;
};
static_assert(sizeof(D3DAdapterIdentifier8) == 1072, "D3DADAPTER_IDENTIFIER8 layout");
static_assert(offsetof(D3DAdapterIdentifier8, driver) == 0, "D3DADAPTER_IDENTIFIER8 driver");
static_assert(offsetof(D3DAdapterIdentifier8, description) == 512, "D3DADAPTER_IDENTIFIER8 description");
static_assert(offsetof(D3DAdapterIdentifier8, driverVersion) == 1024, "D3DADAPTER_IDENTIFIER8 version");
static_assert(offsetof(D3DAdapterIdentifier8, vendorId) == 1032, "D3DADAPTER_IDENTIFIER8 vendor");
static_assert(offsetof(D3DAdapterIdentifier8, deviceId) == 1036, "D3DADAPTER_IDENTIFIER8 device");
static_assert(offsetof(D3DAdapterIdentifier8, subSysId) == 1040, "D3DADAPTER_IDENTIFIER8 subsystem");
static_assert(offsetof(D3DAdapterIdentifier8, revision) == 1044, "D3DADAPTER_IDENTIFIER8 revision");
static_assert(offsetof(D3DAdapterIdentifier8, deviceIdentifier) == 1048, "D3DADAPTER_IDENTIFIER8 GUID");
static_assert(offsetof(D3DAdapterIdentifier8, whqlLevel) == 1064, "D3DADAPTER_IDENTIFIER8 WHQL");

struct D3DViewport {
  u32 x;
  u32 y;
  u32 width;
  u32 height;
  float minZ;
  float maxZ;
};

struct D3DPresentParameters {
  u32 backBufferWidth;
  u32 backBufferHeight;
  u32 backBufferFormat;
  u32 backBufferCount;
  u32 multiSampleType;
  u32 multiSampleQuality;
  u32 swapEffect;
  void *deviceWindow;
  u32 windowed;
  u32 enableAutoDepthStencil;
  u32 autoDepthStencilFormat;
  u32 flags;
  u32 fullScreenRefreshRateHz;
  u32 fullScreenPresentationInterval;
};

struct D3DMatrix {
  float m[4][4];
};

struct D3DSurfaceDesc8 {
  u32 format;
  u32 type;
  u32 usage;
  u32 pool;
  u32 size;
  u32 multiSampleType;
  u32 width;
  u32 height;
};

struct D3DSurfaceDesc9 {
  u32 format;
  u32 type;
  u32 usage;
  u32 pool;
  u32 multiSampleType;
  u32 multiSampleQuality;
  u32 width;
  u32 height;
};

// D3DVERTEXELEMENT9: 2+2+1+1+1+1 bytes, no padding, as declared by the SDK header.
struct D3DVertexElement9 {
  u16 stream;
  u16 offset;
  u8 type;
  u8 method;
  u8 usage;
  u8 usageIndex;
};
static_assert(sizeof(D3DVertexElement9) == 8, "D3DVERTEXELEMENT9 layout");
static_assert(offsetof(D3DVertexElement9, stream) == 0, "D3DVERTEXELEMENT9 stream");
static_assert(offsetof(D3DVertexElement9, offset) == 2, "D3DVERTEXELEMENT9 offset");
static_assert(offsetof(D3DVertexElement9, type) == 4, "D3DVERTEXELEMENT9 type");
static_assert(offsetof(D3DVertexElement9, method) == 5, "D3DVERTEXELEMENT9 method");
static_assert(offsetof(D3DVertexElement9, usage) == 6, "D3DVERTEXELEMENT9 usage");
static_assert(offsetof(D3DVertexElement9, usageIndex) == 7, "D3DVERTEXELEMENT9 usage index");

struct D3DLockedRect {
  LONG pitch;
  void *bits;
};

struct D3DColorValue {
  float r;
  float g;
  float b;
  float a;
};

struct D3DVector {
  float x;
  float y;
  float z;
};

struct D3DMaterial7 {
  D3DColorValue diffuse;
  D3DColorValue ambient;
  D3DColorValue specular;
  D3DColorValue emissive;
  float power;
};

struct D3DLight7 {
  u32 type;
  D3DColorValue diffuse;
  D3DColorValue specular;
  D3DColorValue ambient;
  D3DVector position;
  D3DVector direction;
  float range;
  float falloff;
  float attenuation0;
  float attenuation1;
  float attenuation2;
  float theta;
  float phi;
};

struct D3DClipStatus {
  u32 flags;
  u32 status;
  float minx;
  float maxx;
  float miny;
  float maxy;
  float minz;
  float maxz;
};

struct D3DDPPtrStride {
  void *data;
  u32 stride;
};

struct D3DDrawPrimitiveStridedData {
  D3DDPPtrStride position;
  D3DDPPtrStride normal;
  D3DDPPtrStride diffuse;
  D3DDPPtrStride specular;
  D3DDPPtrStride textureCoords[D3DDP_MAXTEXCOORD];
};

} // namespace abi

extern "C" {
OV_EXPORT void *OV_STDCALL Direct3DCreate7(u32 sdkVersion);
OV_EXPORT void *OV_STDCALL Direct3DCreate8(u32 sdkVersion);
OV_EXPORT void *OV_STDCALL Direct3DCreate9(u32 sdkVersion);
}

} // namespace ov
