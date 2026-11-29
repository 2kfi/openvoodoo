#pragma once

#include "win32_abi.h"
#include <cstddef>

namespace ov {
namespace abi {

// GUIDs, enum values, struct field order and vtable slots follow the Wine
// d3d12.idl / d3d12sdklayers.idl definitions and the installed MinGW d3d12.h.
constexpr Guid IID_ID3D12Object = {0xc4fec28f, 0x7966, 0x4e95,
                                   {0x9f, 0x94, 0xf4, 0x31, 0xcb, 0x56, 0xc3, 0xb8}};
constexpr Guid IID_ID3D12DeviceChild = {0x905db94b, 0xa00c, 0x4140,
                                        {0x9d, 0xf5, 0x2b, 0x64, 0xca, 0x9e, 0xa3, 0x57}};
constexpr Guid IID_ID3D12Pageable = {0x63ee58fb, 0x1268, 0x4835,
                                     {0x86, 0xda, 0xf0, 0x08, 0xce, 0x62, 0xf0, 0xd6}};
constexpr Guid IID_ID3D12Resource = {0x696442be, 0xa72e, 0x4059,
                                     {0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad}};
constexpr Guid IID_ID3D12DescriptorHeap = {0x8efb471d, 0x616c, 0x4f49,
                                           {0x90, 0xf7, 0x12, 0x7b, 0xb7, 0x63, 0xfa, 0x51}};
constexpr Guid IID_ID3D12CommandAllocator = {0x6102dee4, 0xaf59, 0x4b09,
                                             {0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24}};
constexpr Guid IID_ID3D12CommandList = {0x7116d91c, 0xe7e4, 0x47ce,
                                        {0xb8, 0xc6, 0xec, 0x81, 0x68, 0xf4, 0x37, 0xe5}};
constexpr Guid IID_ID3D12GraphicsCommandList = {
    0x5b160d0f, 0xac1b, 0x4185, {0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55}};
constexpr Guid IID_ID3D12CommandQueue = {0x0ec870a6, 0x5d7e, 0x4c22,
                                         {0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed}};
constexpr Guid IID_ID3D12Device = {0x189819f1, 0x1db6, 0x4b57,
                                   {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
constexpr Guid IID_ID3D12Debug = {0x344488b7, 0x6846, 0x474b,
                                  {0xb9, 0x89, 0xf0, 0x27, 0x44, 0x82, 0x45, 0xe0}};

constexpr u32 D3D12_SDK_VERSION = 617;
constexpr u32 D3D12_COMMAND_LIST_TYPE_DIRECT = 0;
constexpr u32 D3D12_COMMAND_QUEUE_FLAG_NONE = 0;
constexpr u32 D3D12_HEAP_TYPE_DEFAULT = 1;
constexpr u32 D3D12_HEAP_TYPE_UPLOAD = 2;
constexpr u32 D3D12_HEAP_FLAG_NONE = 0;
constexpr u32 D3D12_RESOURCE_DIMENSION_BUFFER = 1;
constexpr u32 D3D12_RESOURCE_DIMENSION_TEXTURE2D = 3;
constexpr u32 D3D12_TEXTURE_LAYOUT_ROW_MAJOR = 1;
constexpr u32 D3D12_RESOURCE_FLAG_NONE = 0;
constexpr u32 D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET = 1;
constexpr u32 D3D12_RESOURCE_STATE_COMMON = 0;
constexpr u32 D3D12_RESOURCE_STATE_PRESENT = 0;
constexpr u32 D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV = 0;
constexpr u32 D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER = 1;
constexpr u32 D3D12_DESCRIPTOR_HEAP_TYPE_RTV = 2;
constexpr u32 D3D12_DESCRIPTOR_HEAP_TYPE_DSV = 3;
constexpr u32 D3D12_DESCRIPTOR_HEAP_FLAG_NONE = 0;
constexpr u32 D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE = 1;
constexpr u32 DXGI_FORMAT_R8G8B8A8_UNORM = 0x1c;
constexpr u32 D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4;

struct D3D12SampleDesc {
  u32 count;
  u32 quality;
};

struct D3D12CommandQueueDesc {
  u32 type;
  i32 priority;
  u32 flags;
  u32 nodeMask;
};

struct D3D12HeapProperties {
  u32 type;
  u32 cpuPageProperty;
  u32 memoryPoolPreference;
  u32 creationNodeMask;
  u32 visibleNodeMask;
};

struct D3D12ResourceDesc {
  u32 dimension;
  u64 alignment;
  u64 width;
  u32 height;
  u16 depthOrArraySize;
  u16 mipLevels;
  u32 format;
  D3D12SampleDesc sampleDesc;
  u32 layout;
  u32 flags;
};

struct D3D12DescriptorHeapDesc {
  u32 type;
  u32 numDescriptors;
  u32 flags;
  u32 nodeMask;
};

struct D3D12Range {
  size_t begin;
  size_t end;
};

struct D3D12CpuDescriptorHandle {
  size_t ptr;
};

struct D3D12GpuDescriptorHandle {
  u64 ptr;
};

struct D3D12VertexBufferView {
  u64 bufferLocation;
  u32 sizeInBytes;
  u32 strideInBytes;
};

struct D3D12Viewport {
  float topLeftX;
  float topLeftY;
  float width;
  float height;
  float minDepth;
  float maxDepth;
};

} // namespace abi

extern "C" {
OV_EXPORT HRESULT OV_STDCALL D3D12CreateDevice(void *adapter, u32 minimumFeatureLevel,
                                               const Guid &iid, void **device);
OV_EXPORT HRESULT OV_STDCALL D3D12GetDebugInterface(const Guid &iid, void **debug);
}

} // namespace ov
