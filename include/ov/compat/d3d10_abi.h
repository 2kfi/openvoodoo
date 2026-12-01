#pragma once

#include "win32_abi.h"

// ABI/signature reference only: mingw-w64 d3d10.h, d3d10misc.h, dxgi.h, dxgitype.h,
// dxgicommon.h, dxgiformat.h. No upstream code copied.

namespace ov {
namespace abi10 {

using HWND = ov::abi::HWND;

constexpr Guid IID_ID3D10DeviceChild = {0x9b7e4c00, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10Resource = {0x9b7e4c01, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10Buffer = {0x9b7e4c02, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10Texture2D = {0x9b7e4c04, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10View = {0xc902b03f, 0x60a7, 0x49ba, {0x99, 0x36, 0x2a, 0x3a, 0xb3, 0x7a, 0x7e, 0x33}};
constexpr Guid IID_ID3D10ShaderResourceView = {0x9b7e4c07, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10RenderTargetView = {0x9b7e4c08, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10DepthStencilView = {0x9b7e4c09, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10BlendState = {0xedad8d19, 0x8a35, 0x4d6d, {0x85, 0x66, 0x2e, 0xa2, 0x76, 0xcd, 0xe1, 0x61}};
constexpr Guid IID_ID3D10DepthStencilState = {0x2b4b1cc8, 0xa4ad, 0x41f8, {0x83, 0x22, 0xca, 0x86, 0xfc, 0x3e, 0xc6, 0x75}};
constexpr Guid IID_ID3D10RasterizerState = {0xa2a07292, 0x89af, 0x4345, {0xbe, 0x2e, 0xc5, 0x3d, 0x9f, 0xbb, 0x6e, 0x9f}};
constexpr Guid IID_ID3D10SamplerState = {0x9b7e4c0c, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};
constexpr Guid IID_ID3D10Device = {0x9b7e4c0f, 0x342c, 0x4106, {0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0}};

constexpr Guid IID_IDXGIObject = {0xaec22fb8, 0x76f3, 0x4639, {0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e}};
constexpr Guid IID_IDXGIDeviceSubObject = {0x3d3e0379, 0xf9de, 0x4d58, {0xbb, 0x6c, 0x18, 0xd6, 0x29, 0x92, 0xf1, 0xa6}};
constexpr Guid IID_IDXGIAdapter = {0x2411e7e1, 0x12ac, 0x4ccf, {0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0}};
constexpr Guid IID_IDXGISwapChain = {0x310d36a0, 0xd2e7, 0x4c0a, {0xaa, 0x04, 0x6a, 0x9d, 0x23, 0xb8, 0x88, 0x6a}};
constexpr Guid IID_IDXGIFactory = {0x7b7166ec, 0x21c7, 0x44ae, {0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69}};
constexpr Guid IID_IDXGIDevice = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}};

constexpr u32 D3D10_SDK_VERSION = 29;
constexpr u32 D3D10_DRIVER_TYPE_UNKNOWN = 0;
constexpr u32 D3D10_DRIVER_TYPE_HARDWARE = 1;

constexpr u32 D3D10_USAGE_DEFAULT = 0;
constexpr u32 D3D10_USAGE_IMMUTABLE = 1;
constexpr u32 D3D10_USAGE_DYNAMIC = 2;
constexpr u32 D3D10_USAGE_STAGING = 3;

constexpr u32 D3D10_MAP_READ = 1;
constexpr u32 D3D10_MAP_WRITE = 2;
constexpr u32 D3D10_MAP_READ_WRITE = 3;
constexpr u32 D3D10_MAP_WRITE_DISCARD = 4;
constexpr u32 D3D10_MAP_WRITE_NO_OVERWRITE = 5;

constexpr u32 D3D10_CLEAR_DEPTH = 0x1;
constexpr u32 D3D10_CLEAR_STENCIL = 0x2;

constexpr u32 DXGI_FORMAT_UNKNOWN = 0;
constexpr u32 DXGI_FORMAT_R8G8B8A8_UNORM = 28;
constexpr u32 DXGI_USAGE_RENDER_TARGET_OUTPUT = 0x20;
constexpr u32 DXGI_PRESENT_TEST = 0x1;
constexpr HRESULT DXGI_ERROR_INVALID_CALL = static_cast<HRESULT>(0x887a0001u);
constexpr HRESULT DXGI_ERROR_UNSUPPORTED = static_cast<HRESULT>(0x887a0004u);

struct DXGI_RATIONAL {
  u32 numerator;
  u32 denominator;
};

struct DXGI_SAMPLE_DESC {
  u32 count;
  u32 quality;
};

struct DXGI_MODE_DESC {
  u32 width;
  u32 height;
  DXGI_RATIONAL refreshRate;
  u32 format;
  u32 scanlineOrdering;
  u32 scaling;
};

struct DXGI_SWAP_CHAIN_DESC {
  DXGI_MODE_DESC bufferDesc;
  DXGI_SAMPLE_DESC sampleDesc;
  u32 bufferUsage;
  u32 bufferCount;
  HWND outputWindow;
  int32_t windowed;
  u32 swapEffect;
  u32 flags;
};

struct D3D10_BUFFER_DESC {
  u32 byteWidth;
  u32 usage;
  u32 bindFlags;
  u32 cpuAccessFlags;
  u32 miscFlags;
};

struct D3D10_TEXTURE2D_DESC {
  u32 width;
  u32 height;
  u32 mipLevels;
  u32 arraySize;
  u32 format;
  DXGI_SAMPLE_DESC sampleDesc;
  u32 usage;
  u32 bindFlags;
  u32 cpuAccessFlags;
  u32 miscFlags;
};

struct D3D10_SUBRESOURCE_DATA {
  const void *sysMem;
  u32 sysMemPitch;
  u32 sysMemSlicePitch;
};

struct D3D10_MAPPED_TEXTURE2D {
  void *data;
  u32 rowPitch;
};

struct D3D10_VIEWPORT {
  int32_t topLeftX;
  int32_t topLeftY;
  u32 width;
  u32 height;
  float minDepth;
  float maxDepth;
};

struct D3D10_BOX {
  u32 left;
  u32 top;
  u32 front;
  u32 right;
  u32 bottom;
  u32 back;
};

} // namespace abi10

extern "C" {
OV_EXPORT HRESULT OV_STDCALL D3D10CreateDevice(void *adapter, u32 driverType, void *swrast, u32 flags,
                                               u32 sdkVersion, void **device);
OV_EXPORT HRESULT OV_STDCALL D3D10CreateDeviceAndSwapChain(void *adapter, u32 driverType, void *swrast,
                                                           u32 flags, u32 sdkVersion,
                                                           abi10::DXGI_SWAP_CHAIN_DESC *swapChainDesc,
                                                           void **swapChain, void **device);
}

} // namespace ov
