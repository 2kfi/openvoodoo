#pragma once

#include "win32_abi.h"

namespace ov {
namespace abi11 {

// GUIDs and enum values below are transcribed from the MinGW-w64 headers under
// /usr/x86_64-w64-mingw32/include (d3d11.h, dxgi.h, d3dcommon.h, dxgiformat.h).
constexpr Guid IID_ID3D11Device = {0xdb6f6ddb, 0xac77, 0x4e88, {0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40}};
constexpr Guid IID_ID3D11DeviceContext = {0xc0bfa96c, 0xe089, 0x44fb, {0x8e, 0xaf, 0x26, 0xf8, 0x79, 0x61, 0x90, 0xda}};
constexpr Guid IID_ID3D11DeviceChild = {0x1841e5c8, 0x16b0, 0x489b, {0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae}};
constexpr Guid IID_ID3D11Resource = {0xdc8e63f3, 0xd12b, 0x4952, {0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d}};
constexpr Guid IID_ID3D11View = {0x839d1216, 0xbb2e, 0x412b, {0xb7, 0xf4, 0xa9, 0xdb, 0xeb, 0xe0, 0x8e, 0xd1}};
constexpr Guid IID_ID3D11Buffer = {0x48570b85, 0xd1ee, 0x4fcd, {0xa2, 0x50, 0xeb, 0x35, 0x07, 0x22, 0xb0, 0x37}};
constexpr Guid IID_ID3D11Texture2D = {0x6f15aaf2, 0xd208, 0x4e89, {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};
constexpr Guid IID_ID3D11RenderTargetView = {0xdfdba067, 0x0b8d, 0x4865, {0x87, 0x5b, 0xd7, 0xb4, 0x51, 0x6c, 0xc1, 0x64}};
constexpr Guid IID_ID3D11ShaderResourceView = {0xb0e06fe0, 0x8192, 0x4e1a, {0xb1, 0xca, 0x36, 0xd7, 0x41, 0x47, 0x10, 0xb2}};
constexpr Guid IID_ID3D11DepthStencilView = {0x9fdac92a, 0x1876, 0x48c3, {0xaf, 0xad, 0x25, 0xb9, 0x4f, 0x84, 0xa9, 0xb6}};
constexpr Guid IID_ID3D11BlendState = {0x75b68faa, 0x347d, 0x4159, {0x8f, 0x45, 0xa0, 0x64, 0x0f, 0x01, 0xcd, 0x9a}};
constexpr Guid IID_ID3D11DepthStencilState = {0x03823efb, 0x8d8f, 0x4e1c, {0x9a, 0xa2, 0xf6, 0x4b, 0xb2, 0xcb, 0xfd, 0xf1}};
constexpr Guid IID_ID3D11RasterizerState = {0x9bb4ab81, 0xab1a, 0x4d8f, {0xb5, 0x06, 0xfc, 0x04, 0x20, 0x0b, 0x6e, 0xe7}};
constexpr Guid IID_ID3D11SamplerState = {0xda6fea51, 0x564c, 0x4487, {0x98, 0x10, 0xf0, 0xd0, 0xf9, 0xb4, 0xe3, 0xa5}};
constexpr Guid IID_IDXGIObject = {0xaec22fb8, 0x76f3, 0x4639, {0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e}};
constexpr Guid IID_IDXGIDeviceSubObject = {0x3d3e0379, 0xf9de, 0x4d58, {0xbb, 0x6c, 0x18, 0xd6, 0x29, 0x92, 0xf1, 0xa6}};
constexpr Guid IID_IDXGISwapChain = {0x310d36a0, 0xd2e7, 0x4c0a, {0xaa, 0x04, 0x6a, 0x9d, 0x23, 0xb8, 0x88, 0x6a}};

constexpr u32 D3D11_SDK_VERSION = 7;
constexpr u32 D3D_DRIVER_TYPE_UNKNOWN = 0;
constexpr u32 D3D_DRIVER_TYPE_HARDWARE = 1;
constexpr u32 D3D_DRIVER_TYPE_SOFTWARE = 4;
constexpr u32 D3D_FEATURE_LEVEL_9_1 = 0x9100;
constexpr u32 D3D_FEATURE_LEVEL_9_3 = 0x9300;
constexpr u32 D3D_FEATURE_LEVEL_10_0 = 0xa000;
constexpr u32 D3D_FEATURE_LEVEL_10_1 = 0xa100;
constexpr u32 D3D_FEATURE_LEVEL_11_0 = 0xb000;
constexpr u32 D3D11_CREATE_DEVICE_SINGLETHREADED = 0x1;
constexpr u32 DXGI_FORMAT_R8G8B8A8_UNORM = 0x1c;
constexpr u32 DXGI_FORMAT_R32_UINT = 0x2a;
constexpr u32 DXGI_USAGE_RENDER_TARGET_OUTPUT = 0x20;
constexpr u32 DXGI_PRESENT_TEST = 0x1;
constexpr u32 DXGI_SWAP_EFFECT_DISCARD = 0;
constexpr u32 D3D11_USAGE_DEFAULT = 0;
constexpr u32 D3D11_BIND_VERTEX_BUFFER = 0x1;
constexpr u32 D3D11_BIND_INDEX_BUFFER = 0x2;
constexpr u32 D3D11_BIND_SHADER_RESOURCE = 0x8;
constexpr u32 D3D11_BIND_RENDER_TARGET = 0x20;
constexpr u32 D3D11_CPU_ACCESS_WRITE = 0x10000;
constexpr u32 D3D11_RESOURCE_DIMENSION_BUFFER = 1;
constexpr u32 D3D11_RESOURCE_DIMENSION_TEXTURE2D = 3;
constexpr u32 D3D11_MAP_READ = 1;
constexpr u32 D3D11_MAP_WRITE_DISCARD = 4;
constexpr u32 D3D11_CLEAR_DEPTH = 0x1;
constexpr u32 D3D11_CLEAR_STENCIL = 0x2;
constexpr u32 D3D_PRIMITIVE_TOPOLOGY_POINTLIST = 1;
constexpr u32 D3D_PRIMITIVE_TOPOLOGY_LINELIST = 2;
constexpr u32 D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4;

constexpr HRESULT DXGI_ERROR_INVALID_CALL = static_cast<HRESULT>(0x887a0001u);
constexpr HRESULT DXGI_ERROR_UNSUPPORTED = static_cast<HRESULT>(0x887a0004u);

struct DxgiSampleDesc {
  u32 count;
  u32 quality;
};

struct DxgiRational {
  u32 numerator;
  u32 denominator;
};

struct DxgiModeDesc {
  u32 width;
  u32 height;
  DxgiRational refreshRate;
  u32 format;
  u32 scanlineOrdering;
  u32 scaling;
};

struct SwapChainDesc {
  DxgiModeDesc bufferDesc;
  DxgiSampleDesc sampleDesc;
  u32 bufferUsage;
  u32 bufferCount;
  void *outputWindow;
  BOOL windowed;
  u32 swapEffect;
  u32 flags;
};

struct BufferDesc {
  u32 byteWidth;
  u32 usage;
  u32 bindFlags;
  u32 cpuAccessFlags;
  u32 miscFlags;
  u32 structureByteStride;
};

struct Texture2DDesc {
  u32 width;
  u32 height;
  u32 mipLevels;
  u32 arraySize;
  u32 format;
  DxgiSampleDesc sampleDesc;
  u32 usage;
  u32 bindFlags;
  u32 cpuAccessFlags;
  u32 miscFlags;
};

struct SubresourceData {
  const void *sysMem;
  u32 sysMemPitch;
  u32 sysMemSlicePitch;
};

struct Viewport {
  float topLeftX;
  float topLeftY;
  float width;
  float height;
  float minDepth;
  float maxDepth;
};

struct MappedSubresource {
  void *data;
  u32 rowPitch;
  u32 depthPitch;
};

} // namespace abi11

extern "C" {
OV_EXPORT HRESULT OV_STDCALL D3D11CreateDevice(void *adapter, u32 driverType, void *software,
                                               u32 flags, const u32 *featureLevels, u32 levelCount,
                                               u32 sdkVersion, void **device, u32 *featureLevel,
                                               void **immediateContext);
OV_EXPORT HRESULT OV_STDCALL D3D11CreateDeviceAndSwapChain(
    void *adapter, u32 driverType, void *software, u32 flags, const u32 *featureLevels,
    u32 levelCount, u32 sdkVersion, const abi11::SwapChainDesc *swapChainDesc, void **swapChain,
    void **device, u32 *featureLevel, void **immediateContext);
}

} // namespace ov
