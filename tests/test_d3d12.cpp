#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d12_abi.h"
#include "test_loader.h"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#define CHECK(expr)                                                                                \
  do {                                                                                             \
    if (!(expr)) {                                                                                 \
      std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr);                                 \
      ++failures;                                                                                  \
    }                                                                                              \
  } while (0)

namespace A = ov::abi;

namespace ov {
namespace d3d12 {

using Vtbl = compat::Vtbl<64>;
enum class ObjectKind {
  Device,
  Resource,
  DescriptorHeap,
  CommandAllocator,
  CommandList,
  CommandQueue,
  Debug,
  PipelineState,
  RootSignature,
  Fence,
  QueryHeap,
  NativeHeap
};
const int *arityTable(ObjectKind kind, size_t *count);
const Vtbl *vtblFor(ObjectKind kind);
std::shared_ptr<Backend> selectBackend(BackendKind *selected, const char **reason);
HRESULT presentSurface(const Surface &surface, Backend *backend, BackendKind *selected);
bool listState(void *face, BackendState *out);

} // namespace d3d12
} // namespace ov

namespace {

int failures = 0;

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t slot) {
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*reinterpret_cast<void ***>(face))[slot]);
}

using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
using Ref = ov::ULONG (*)(void *);
using NoArgs = ov::HRESULT (*)(void *);
using GetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, ov::UINT *, void *);
using SetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, ov::UINT, const void *);
using SetPrivateDataInterface = ov::HRESULT (*)(void *, const ov::Guid &, const void *);

ov::ULONG OV_STDCALL fakeAddRef(void *object);
ov::ULONG OV_STDCALL fakeRelease(void *object);

// Minimal IUnknown-shaped interface: the shim calls vtable slots 1 and 2.
struct FakeUnknown {
  using Fn = ov::compat::Fn;
  Fn *vtbl;
  ov::ULONG refs = 1;
  Fn table[3];

  FakeUnknown() : vtbl(table) {
    table[0] = nullptr;
    table[1] = reinterpret_cast<Fn>(&fakeAddRef);
    table[2] = reinterpret_cast<Fn>(&fakeRelease);
  }
};

ov::ULONG OV_STDCALL fakeAddRef(void *object) {
  return ++static_cast<FakeUnknown *>(object)->refs;
}

ov::ULONG OV_STDCALL fakeRelease(void *object) {
  return --static_cast<FakeUnknown *>(object)->refs;
}

class FakeBackend final : public ov::Backend {
public:
  explicit FakeBackend(ov::BackendKind kind) : kind_(kind) {}

  ov::BackendKind kind() const override { return kind_; }
  ov::Status initialize(const ov::BackendDesc &desc) override {
    initialized = true;
    lastDesc = desc;
    return ov::Status::Ok;
  }
  bool available() const override { return availableOverride; }
  const char *unavailableReason() const override { return "none"; }
  ov::Status createTexture(int width, int height, ov::PixelFormat, const void *data,
                           ov::u64 *handle) override {
    ++createTextureCalls;
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = ++nextHandle;
    if (data)
      lastPixels.assign(static_cast<const unsigned char *>(data),
                        static_cast<const unsigned char *>(data) +
                            static_cast<size_t>(width) * height * 4);
    return ov::Status::Ok;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void *data, size_t bytes, ov::u64 *handle) override {
    ++createBufferCalls;
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = ++nextHandle;
    if (data)
      lastPixels.assign(static_cast<const unsigned char *>(data),
                        static_cast<const unsigned char *>(data) + bytes);
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(ov::u64, const void *, size_t) override { return ov::Status::Ok; }
  ov::Status destroyResource(ov::u64 handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    ++destroyCalls;
    return ov::Status::Ok;
  }
  ov::Status saveState(ov::BackendState *state) const override {
    if (!state)
      return ov::Status::InvalidArgument;
    *state = saved;
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &state) override {
    saved = state;
    ++restoreCalls;
    return ov::Status::Ok;
  }
  ov::Status clear(const ov::Color &, float) override { return ov::Status::Ok; }
  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *, size_t count,
                  ov::u64, const ov::u32 *, size_t) override {
    ++drawCalls;
    lastPrimitive = primitive;
    lastCount = count;
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++presentCalls;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override { return nullptr; }

  ov::BackendKind kind_;
  bool availableOverride = true;
  bool initialized = false;
  ov::BackendDesc lastDesc{};
  ov::BackendState saved{};
  std::vector<unsigned char> lastPixels;
  ov::u64 nextHandle = 0;
  int createTextureCalls = 0;
  int createBufferCalls = 0;
  int destroyCalls = 0;
  int restoreCalls = 0;
  int drawCalls = 0;
  int presentCalls = 0;
  ov::BackendPrimitive lastPrimitive = ov::BackendPrimitive::TriangleList;
  size_t lastCount = 0;
};

constexpr ov::u32 D3D12_CULL_BACK_VALUE = 3;
constexpr ov::u32 D3D12_DEPTH_WRITE_ALL_VALUE = 1;
constexpr ov::u32 D3D12_BLEND_SRC_ALPHA_VALUE = 5;
constexpr ov::u32 D3D12_BLEND_INV_SRC_ALPHA_VALUE = 6;
constexpr ov::u32 D3D12_BLEND_OP_ADD_VALUE = 1;
constexpr ov::u32 D3D12_FILL_SOLID_VALUE = 3;
constexpr ov::u32 D3D12_CULL_NONE_VALUE = 1;

const ov::Guid IID_ID3D12PipelineStateForTest = {
    0x765a30f3, 0xf624, 0x4c6f, {0xa8, 0x28, 0xac, 0xe9, 0x48, 0x62, 0x24, 0x45}};
const ov::Guid IID_ID3D12RootSignatureForTest = {
    0xc54a6b66, 0x72df, 0x4ee8, {0x8b, 0xe5, 0xa9, 0x46, 0xa1, 0x42, 0x92, 0x14}};

// Zero-based slots and explicit parameter counts transcribed from Microsoft
// d3d12.h: ID3D12DeviceVtbl and ID3D12GraphicsCommandListVtbl. Struct-return
// methods include the hidden result pointer used by the MinGW vtable.
constexpr size_t deviceSlotGetResourceAllocationInfo = 25;
constexpr size_t deviceSlotGetCustomHeapProperties = 26;
constexpr int deviceGetResourceAllocationInfoParams = 4;
constexpr int deviceGetCustomHeapPropertiesParams = 3;
constexpr size_t listSetComputeRootSignatureSlot = 29;
constexpr size_t listSetGraphicsRootSignatureSlot = 30;
constexpr size_t listSetComputeRootDescriptorTableSlot = 31;
constexpr size_t listSetGraphicsRootDescriptorTableSlot = 32;
constexpr size_t listSetComputeRoot32BitConstantSlot = 33;
constexpr int rootSignatureParams = 1;
constexpr int rootDescriptorTableParams = 2;
constexpr int root32BitConstantParams = 3;

struct RenderTargetBlend {
  ov::u32 blendEnable = 0;
  ov::u32 logicOpEnable = 0;
  ov::u32 srcBlend = 0;
  ov::u32 destBlend = 0;
  ov::u32 blendOp = 0;
  ov::u32 srcBlendAlpha = 0;
  ov::u32 destBlendAlpha = 0;
  ov::u32 blendOpAlpha = 0;
  ov::u32 logicOp = 0;
  ov::u8 writeMask = 0;
  ov::u8 padding[3]{};
};

struct BlendDesc {
  ov::u32 alphaToCoverage = 0;
  ov::u32 independentBlend = 0;
  RenderTargetBlend target[8]{};
};

struct RasterizerDesc {
  ov::u32 fillMode = D3D12_FILL_SOLID_VALUE;
  ov::u32 cullMode = D3D12_CULL_NONE_VALUE;
  ov::u32 frontCounterClockwise = 0;
  ov::i32 depthBias = 0;
  float depthBiasClamp = 0;
  float slopeScaledDepthBias = 0;
  ov::u32 depthClipEnable = 1;
  ov::u32 multisampleEnable = 0;
  ov::u32 antialiasedLineEnable = 0;
  ov::u32 forcedSampleCount = 0;
  ov::u32 conservativeRaster = 0;
};

struct DepthStencilOp {
  ov::u32 failOp = 1;
  ov::u32 depthFailOp = 1;
  ov::u32 passOp = 1;
  ov::u32 func = 3;
};

struct DepthStencilDesc {
  ov::u32 depthEnable = 0;
  ov::u32 depthWriteMask = 0;
  ov::u32 depthFunc = 3;
  ov::u32 stencilEnable = 0;
  ov::u8 stencilReadMask = 0xff;
  ov::u8 stencilWriteMask = 0xff;
  ov::u8 padding[2]{};
  DepthStencilOp front{};
  DepthStencilOp back{};
};

struct ShaderByteCode {
  const void *bytecode = nullptr;
  size_t length = 0;
};

struct StreamOutput {
  const void *declaration = nullptr;
  ov::u32 entryCount = 0;
  ov::u32 padding0 = 0;
  const void *strides = nullptr;
  ov::u32 strideCount = 0;
  ov::u32 rasterizedStream = 0;
};

struct PipelinePrefix {
  const void *rootSignature = nullptr;
  ShaderByteCode vs{};
  ShaderByteCode ps{};
  ShaderByteCode ds{};
  ShaderByteCode hs{};
  ShaderByteCode gs{};
  StreamOutput streamOutput{};
  BlendDesc blend{};
  ov::u32 sampleMask = 0;
  ov::u32 padding0 = 0;
  RasterizerDesc rasterizer{};
  DepthStencilDesc depthStencil{};
};

static_assert(sizeof(PipelinePrefix) == (sizeof(void *) == 8 ? 552u : 500u),
              "pipeline prefix layout");

void testLayoutAndArity() {
  static_assert(sizeof(A::D3D12SampleDesc) == 8, "D3D12_SAMPLE_DESC");
  static_assert(sizeof(A::D3D12CommandQueueDesc) == 16, "D3D12_COMMAND_QUEUE_DESC");
  static_assert(sizeof(A::D3D12HeapProperties) == 20, "D3D12_HEAP_PROPERTIES");
  static_assert(sizeof(A::D3D12ResourceDesc) == 56, "D3D12_RESOURCE_DESC");
  static_assert(sizeof(A::D3D12DescriptorHeapDesc) == 16, "D3D12_DESCRIPTOR_HEAP_DESC");
  static_assert(sizeof(A::D3D12Range) == (sizeof(void *) == 8 ? 16u : 8u), "D3D12_RANGE");
  static_assert(sizeof(A::D3D12CpuDescriptorHandle) == sizeof(void *), "D3D12_CPU_DESCRIPTOR_HANDLE");
  static_assert(sizeof(A::D3D12GpuDescriptorHandle) == 8, "D3D12_GPU_DESCRIPTOR_HANDLE");
  static_assert(sizeof(A::D3D12VertexBufferView) == 16, "D3D12_VERTEX_BUFFER_VIEW");
  static_assert(sizeof(A::D3D12Viewport) == 24, "D3D12_VIEWPORT");
  static_assert(A::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV == 0, "CBV_SRV_UAV heap type");
  static_assert(A::D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER == 1, "SAMPLER heap type");
  static_assert(A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV == 2, "RTV heap type");
  static_assert(A::D3D12_DESCRIPTOR_HEAP_TYPE_DSV == 3, "DSV heap type");
  static_assert(A::D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE == 1, "SHADER_VISIBLE flag");
  static_assert(offsetof(A::D3D12ResourceDesc, dimension) == 0, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, alignment) == 8, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, width) == 16, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, height) == 24, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, depthOrArraySize) == 28, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, mipLevels) == 30, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, format) == 32, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, sampleDesc) == 36, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, layout) == 44, "field order");
  static_assert(offsetof(A::D3D12ResourceDesc, flags) == 48, "field order");
  static_assert(offsetof(A::D3D12VertexBufferView, bufferLocation) == 0, "field order");
  static_assert(offsetof(A::D3D12VertexBufferView, sizeInBytes) == 8, "field order");
  static_assert(offsetof(A::D3D12VertexBufferView, strideInBytes) == 12, "field order");

  const ov::Guid deviceGuid = {0x189819f1, 0x1db6, 0x4b57,
                               {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
  const ov::Guid queueGuid = {0x0ec870a6, 0x5d7e, 0x4c22,
                              {0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed}};
  const ov::Guid resourceGuid = {0x696442be, 0xa72e, 0x4059,
                                 {0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad}};
  const ov::Guid heapGuid = {0x8efb471d, 0x616c, 0x4f49,
                             {0x90, 0xf7, 0x12, 0x7b, 0xb7, 0x63, 0xfa, 0x51}};
  const ov::Guid allocatorGuid = {0x6102dee4, 0xaf59, 0x4b09,
                                  {0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24}};
  const ov::Guid listGuid = {0x5b160d0f, 0xac1b, 0x4185,
                             {0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55}};
  const ov::Guid debugGuid = {0x344488b7, 0x6846, 0x474b,
                              {0xb9, 0x89, 0xf0, 0x27, 0x44, 0x82, 0x45, 0xe0}};
  CHECK(A::IID_ID3D12Device == deviceGuid);
  CHECK(A::IID_ID3D12CommandQueue == queueGuid);
  CHECK(A::IID_ID3D12Resource == resourceGuid);
  CHECK(A::IID_ID3D12DescriptorHeap == heapGuid);
  CHECK(A::IID_ID3D12CommandAllocator == allocatorGuid);
  CHECK(A::IID_ID3D12GraphicsCommandList == listGuid);
  CHECK(A::IID_ID3D12Debug == debugGuid);

  // SDK-derived literals, not a copy of the source's arity table.
  const int deviceExpected[44] = {
      2, 0, 0, 3, 3, 2, 1, 0, 3, 3, 3, 3, 6, 3, 3, 1, 5, 2, 3, 4, 3, 3,
      2, 7, 4, 4, 3, 7, 3, 7, 5, 5, 3, 3, 2, 2, 3, 0, 8, 3, 1, 4, 7, 1};
  const int resourceExpected[15] = {2, 0, 0, 3, 3, 2, 1, 2, 3, 2, 1, 0, 5, 5, 2};
  const int heapExpected[11] = {2, 0, 0, 3, 3, 2, 1, 2, 1, 1, 1};
  const int allocatorExpected[9] = {2, 0, 0, 3, 3, 2, 1, 2, 0};
  const int listExpected[60] = {
      2, 0, 0, 3, 3, 2, 1, 2, 0, 0, 2, 1, 4, 5, 3, 5, 6, 2, 6, 5, 1, 2, 2, 1, 1, 1,
      2, 1, 2, 1, 1, 2, 2, 3, 3, 4, 4, 2, 2, 2, 2, 2, 2, 1, 3, 3, 4, 6, 4, 6,
      6, 2, 3, 3, 6, 3, 3, 3, 0, 6};
  const int queueExpected[19] = {2, 0, 0, 3, 3, 2, 1, 2, 10, 6, 2, 3, 3, 0, 2, 2, 1, 2, 1};
  const int debugExpected[4] = {2, 0, 0, 0};

  struct Table {
    ov::d3d12::ObjectKind kind;
    size_t count;
    const int *expected;
  };
  const Table tables[] = {
      {ov::d3d12::ObjectKind::Device, 44, deviceExpected},
      {ov::d3d12::ObjectKind::Resource, 15, resourceExpected},
      {ov::d3d12::ObjectKind::DescriptorHeap, 11, heapExpected},
      {ov::d3d12::ObjectKind::CommandAllocator, 9, allocatorExpected},
      {ov::d3d12::ObjectKind::CommandList, 60, listExpected},
      {ov::d3d12::ObjectKind::CommandQueue, 19, queueExpected},
      {ov::d3d12::ObjectKind::Debug, 4, debugExpected},
  };
  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);
  for (const Table &table : tables) {
    size_t count = 0;
    const int *arity = ov::d3d12::arityTable(table.kind, &count);
    CHECK(arity != nullptr);
    CHECK(count == table.count);
    const ov::d3d12::Vtbl *vtbl = ov::d3d12::vtblFor(table.kind);
    CHECK(vtbl != nullptr);
    for (size_t i = 0; i < count; ++i) {
      CHECK(arity[i] == table.expected[i]);
      CHECK((*vtbl)[i] != nullptr);
    }
  }

  auto callStub = [](void *face, size_t slot, int arity) {
    switch (arity) {
    case 0: return method<ov::HRESULT (*)(void *)>(face, slot)(face);
    case 1: return method<ov::HRESULT (*)(void *, void *)>(face, slot)(face, nullptr);
    case 2: return method<ov::HRESULT (*)(void *, void *, void *)>(face, slot)(face, nullptr, nullptr);
    case 3: return method<ov::HRESULT (*)(void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr);
    case 4: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr);
    case 5: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr);
    case 6: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    case 7: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    case 8: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    case 9: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    case 10: return method<ov::HRESULT (*)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *)>(face, slot)(face, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    default: return ov::E_INVALIDARG;
    }
  };
  size_t deviceArityCount = 0;
  const int *deviceArity =
      ov::d3d12::arityTable(ov::d3d12::ObjectKind::Device, &deviceArityCount);
  CHECK(deviceArity != nullptr && deviceArityCount == 44);
  const size_t deviceImplemented[] = {0,  1,  2,  3,  4,  5,  7,  8,  9, 10, 12, 14, 15,
                                      16, 17, 18, 19, 20, 21, 22, 23, 24, 27, 28, 36, 39};
  for (size_t slot = 0; slot < 44; ++slot) {
    bool implemented = false;
    for (size_t index : deviceImplemented)
      if (index == slot)
        implemented = true;
    if (!implemented) {
      CHECK(deviceArity != nullptr && slot < deviceArityCount);
      if (deviceArity != nullptr && slot < deviceArityCount)
        CHECK(callStub(device, slot, deviceArity[slot]) == ov::E_NOTIMPL);
    }
  }
  CHECK(method<NoArgs>(device, 37)(device) == ov::E_NOTIMPL);
  const ov::d3d12::Vtbl *deviceVtbl = ov::d3d12::vtblFor(ov::d3d12::ObjectKind::Device);
  CHECK(deviceVtbl != nullptr);
  CHECK((*deviceVtbl)[6] == ov::compat::stubFor(1)); // slot 6 SetName is still a stub
  using SetNameStub = ov::HRESULT (*)(void *, const void *);
  CHECK(method<SetNameStub>(device, 6)(device, nullptr) == ov::E_NOTIMPL);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testDevicePrivateData() {
  const ov::d3d12::Vtbl *vtbl = ov::d3d12::vtblFor(ov::d3d12::ObjectKind::Device);
  CHECK(vtbl != nullptr);
  CHECK((*vtbl)[3] != nullptr && (*vtbl)[4] != nullptr && (*vtbl)[5] != nullptr);
  size_t arityCount = 0;
  const int *arity = ov::d3d12::arityTable(ov::d3d12::ObjectKind::Device, &arityCount);
  CHECK(arity != nullptr && arityCount == 44);
  CHECK(arity[3] == 3 && arity[4] == 3 && arity[5] == 2 && arity[6] == 1);

  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) ==
        ov::S_OK);
  CHECK(device != nullptr);
  const auto get = method<GetPrivateData>(device, 3);
  const auto set = method<SetPrivateData>(device, 4);
  const auto setInterface = method<SetPrivateDataInterface>(device, 5);

  const ov::Guid tag = {0x11111111, 0x2222, 0x3333, {1, 2, 3, 4, 5, 6, 7, 8}};
  const ov::Guid absentTag = {0x99999999, 0xaaaa, 0xbbbb, {9, 8, 7, 6, 5, 4, 3, 2}};
  const ov::u8 payload[5] = {1, 2, 3, 4, 5};

  ov::UINT size = 0;
  CHECK(get(device, absentTag, &size, nullptr) == ov::E_FAIL);

  CHECK(set(device, tag, sizeof(payload), payload) == ov::S_OK);
  size = 0;
  CHECK(get(device, tag, &size, nullptr) == ov::S_OK && size == sizeof(payload));
  ov::u8 out[sizeof(payload)] = {};
  size = sizeof(out);
  CHECK(get(device, tag, &size, out) == ov::S_OK);
  CHECK(size == sizeof(payload) && std::memcmp(out, payload, sizeof(payload)) == 0);

  ov::u8 small[2] = {0xaa, 0xbb};
  size = sizeof(small);
  CHECK(get(device, tag, &size, small) == ov::E_INVALIDARG);
  CHECK(size == sizeof(payload) && small[0] == 0xaa && small[1] == 0xbb);

  const ov::u8 replacement[3] = {9, 8, 7};
  CHECK(set(device, tag, sizeof(replacement), replacement) == ov::S_OK);
  ov::u8 out2[sizeof(replacement)] = {};
  size = sizeof(out2);
  CHECK(get(device, tag, &size, out2) == ov::S_OK && size == sizeof(replacement));
  CHECK(std::memcmp(out2, replacement, sizeof(replacement)) == 0);

  CHECK(set(device, tag, 0, nullptr) == ov::S_OK);
  size = 123;
  CHECK(get(device, tag, &size, nullptr) == ov::E_FAIL);
  CHECK(set(device, absentTag, 1, nullptr) == ov::E_INVALIDARG);
  CHECK(set(device, absentTag, 0, payload) == ov::E_INVALIDARG);
  CHECK(get(device, tag, nullptr, out) == ov::E_INVALIDARG);
  CHECK(get(device, tag, nullptr, nullptr) == ov::E_INVALIDARG);

  FakeUnknown first;
  CHECK(setInterface(device, tag, &first) == ov::S_OK);
  CHECK(first.refs == 2);
  size = 0;
  CHECK(get(device, tag, &size, nullptr) == ov::E_FAIL); // interface is not readable as bytes
  FakeUnknown second;
  CHECK(setInterface(device, tag, &second) == ov::S_OK);
  CHECK(first.refs == 1 && second.refs == 2);
  CHECK(setInterface(device, tag, nullptr) == ov::S_OK);
  CHECK(second.refs == 1);
  CHECK(setInterface(device, tag, &second) == ov::S_OK);
  CHECK(second.refs == 2);
  CHECK(set(device, tag, sizeof(payload), payload) == ov::S_OK);
  CHECK(second.refs == 1);
  CHECK(setInterface(device, tag, &second) == ov::S_OK);
  CHECK(second.refs == 2);
  CHECK(set(device, tag, 0, nullptr) == ov::S_OK);
  CHECK(second.refs == 1);
  CHECK(setInterface(device, absentTag, nullptr) == ov::S_OK);
  CHECK(method<Ref>(device, 2)(device) == 0);

  void *owner = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &owner) ==
        ov::S_OK);
  FakeUnknown held;
  CHECK(method<SetPrivateDataInterface>(owner, 5)(owner, tag, &held) == ov::S_OK);
  CHECK(held.refs == 2);
  CHECK(method<Ref>(owner, 2)(owner) == 0); // final release destroys the device and its store
  CHECK(held.refs == 1);
}

void testResourceLifecycle() {
  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);

  A::D3D12HeapProperties properties{};
  properties.type = A::D3D12_HEAP_TYPE_DEFAULT;
  A::D3D12ResourceDesc desc{};
  desc.dimension = A::D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  desc.width = 8;
  desc.height = 8;
  desc.depthOrArraySize = 1;
  desc.mipLevels = 1;
  desc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.sampleDesc.count = 1;
  desc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

  void *resource = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                               const A::D3D12ResourceDesc *, ov::u32, const void *,
                               const ov::Guid &, void **)>(device, 27)(
            device, &properties, A::D3D12_HEAP_FLAG_NONE, &desc, A::D3D12_RESOURCE_STATE_COMMON,
            nullptr, A::IID_ID3D12Resource, &resource) == ov::S_OK);
  CHECK(resource != nullptr);

  A::D3D12ResourceDesc roundTrip{};
  CHECK(method<ov::HRESULT (*)(void *, A::D3D12ResourceDesc *)>(resource, 10)(resource,
                                                                               &roundTrip) == ov::S_OK);
  CHECK(roundTrip.width == 8 && roundTrip.height == 8 && roundTrip.format == desc.format);

  void *bytes = nullptr;
  using Map = ov::HRESULT (*)(void *, ov::UINT, const A::D3D12Range *, void **);
  CHECK(method<Map>(resource, 8)(resource, 0, nullptr, &bytes) == ov::S_OK);
  CHECK(bytes != nullptr);
  CHECK(method<ov::u64 (*)(void *)>(resource, 11)(resource) == reinterpret_cast<ov::u64>(bytes));
  static_cast<ov::u32 *>(bytes)[0] = 0xff123456;
  method<void (*)(void *, ov::UINT, const A::D3D12Range *)>(resource, 9)(resource, 0, nullptr);
  CHECK(static_cast<ov::u32 *>(bytes)[0] == 0xff123456);

  void *qi = nullptr;
  CHECK(method<Query>(resource, 0)(resource, A::IID_ID3D12Pageable, &qi) == ov::S_OK);
  CHECK(method<Ref>(qi, 2)(qi) == 1);
  CHECK(method<Ref>(resource, 2)(resource) == 0);

  A::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heapDesc.numDescriptors = 2;
  void *heap = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12DescriptorHeapDesc *, const ov::Guid &,
                               void **)>(device, 14)(device, &heapDesc,
                                                     A::IID_ID3D12DescriptorHeap, &heap) == ov::S_OK);
  const auto cpu = method<A::D3D12CpuDescriptorHandle (*)(void *)>(heap, 9)(heap);
  const ov::UINT increment = method<ov::UINT (*)(void *, ov::u32)>(device, 15)(
      device, A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  A::D3D12CpuDescriptorHandle second = cpu;
  second.ptr += increment;
  CHECK(cpu.ptr != 0 && second.ptr > cpu.ptr);
  A::D3D12DescriptorHeapDesc readBack{};
  CHECK(method<ov::HRESULT (*)(void *, A::D3D12DescriptorHeapDesc *)>(heap, 8)(heap, &readBack) ==
        ov::S_OK);
  CHECK(readBack.numDescriptors == 2);
  CHECK(method<Ref>(heap, 2)(heap) == 0);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testCommandReplay() {
  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);

  A::D3D12CommandQueueDesc queueDesc{};
  queueDesc.type = A::D3D12_COMMAND_LIST_TYPE_DIRECT;
  void *queue = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12CommandQueueDesc *, const ov::Guid &,
                               void **)>(device, 8)(device, &queueDesc, A::IID_ID3D12CommandQueue,
                                                    &queue) == ov::S_OK);
  void *allocator = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **)>(device, 9)(
            device, A::D3D12_COMMAND_LIST_TYPE_DIRECT, A::IID_ID3D12CommandAllocator,
            &allocator) == ov::S_OK);
  void *list = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &list) == ov::S_OK);

  A::D3D12HeapProperties props{};
  props.type = A::D3D12_HEAP_TYPE_DEFAULT;
  auto createTexture = [&](int size, ov::u32 flags, void **out) {
    A::D3D12ResourceDesc desc{};
    desc.dimension = A::D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.width = static_cast<ov::u64>(size);
    desc.height = static_cast<ov::u32>(size);
    desc.depthOrArraySize = 1;
    desc.mipLevels = 1;
    desc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.sampleDesc.count = 1;
    desc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.flags = flags;
    return method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                                  const A::D3D12ResourceDesc *, ov::u32, const void *,
                                  const ov::Guid &, void **)>(device, 27)(
        device, &props, A::D3D12_HEAP_FLAG_NONE, &desc, A::D3D12_RESOURCE_STATE_COMMON, nullptr,
        A::IID_ID3D12Resource, out);
  };
  void *target = nullptr;
  void *copy = nullptr;
  CHECK(createTexture(64, A::D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, &target) == ov::S_OK);
  CHECK(createTexture(64, 0, &copy) == ov::S_OK);

  A::D3D12ResourceDesc vbDesc{};
  vbDesc.dimension = A::D3D12_RESOURCE_DIMENSION_BUFFER;
  vbDesc.width = 30;
  vbDesc.height = 1;
  vbDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  vbDesc.sampleDesc.count = 1;
  vbDesc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  void *verticesResource = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                               const A::D3D12ResourceDesc *, ov::u32, const void *,
                               const ov::Guid &, void **)>(device, 27)(
            device, &props, A::D3D12_HEAP_FLAG_NONE, &vbDesc, A::D3D12_RESOURCE_STATE_COMMON,
            nullptr, A::IID_ID3D12Resource, &verticesResource) == ov::S_OK);

  void *mapped = nullptr;
  using Map = ov::HRESULT (*)(void *, ov::UINT, const A::D3D12Range *, void **);
  CHECK(method<Map>(verticesResource, 8)(verticesResource, 0, nullptr, &mapped) == ov::S_OK);
  float vertices[30] = {-1, -1, 0, 1, 0, 0, 1, 0, 0, 0,  1, -1, 0, 1, 0, 0, 1, 0, 1, 0,
                        0,  1,  0, 1, 0, 0, 1, 0, 0, 0.5f};
  const ov::u32 red = 0xffff0000;
  for (int i = 0; i < 3; ++i)
    std::memcpy(&vertices[i * 10 + 7], &red, sizeof(red));
  std::memcpy(mapped, vertices, sizeof(vertices));
  method<void (*)(void *, ov::UINT, const A::D3D12Range *)>(verticesResource, 9)(verticesResource, 0,
                                                                                 nullptr);

  A::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heapDesc.numDescriptors = 1;
  void *heap = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12DescriptorHeapDesc *, const ov::Guid &,
                               void **)>(device, 14)(device, &heapDesc,
                                                     A::IID_ID3D12DescriptorHeap, &heap) == ov::S_OK);
  const auto rtv = method<A::D3D12CpuDescriptorHandle (*)(void *)>(heap, 9)(heap);
  method<void (*)(void *, void *, const void *, A::D3D12CpuDescriptorHandle)>(device, 20)(
      device, target, nullptr, rtv);

  method<void (*)(void *, ov::u32)>(list, 20)(list, A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const A::D3D12Viewport viewport{0, 0, 64, 64, 0, 1};
  method<void (*)(void *, ov::UINT, const A::D3D12Viewport *)>(list, 21)(list, 1, &viewport);
  const ov::Rect scissor{0, 0, 64, 64};
  method<void (*)(void *, ov::UINT, const ov::Rect *)>(list, 22)(list, 1, &scissor);
  A::D3D12VertexBufferView view{};
  view.bufferLocation = reinterpret_cast<ov::u64>(mapped);
  view.sizeInBytes = sizeof(vertices);
  view.strideInBytes = 10 * sizeof(float);
  method<void (*)(void *, ov::UINT, ov::UINT, const A::D3D12VertexBufferView *)>(list, 44)(
      list, 0, 1, &view);
  const A::D3D12CpuDescriptorHandle targets[1] = {rtv};
  method<void (*)(void *, ov::UINT, const A::D3D12CpuDescriptorHandle *, ov::BOOL,
                  const A::D3D12CpuDescriptorHandle *)>(list, 46)(list, 1, targets, 0, nullptr);
  const float green[4] = {0, 1, 0, 1};
  method<void (*)(void *, A::D3D12CpuDescriptorHandle, const float *, ov::UINT,
                  const ov::Rect *)>(list, 48)(list, rtv, green, 0, nullptr);
  method<void (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::UINT)>(list, 12)(list, 3, 1, 0, 0);
  CHECK(method<NoArgs>(list, 9)(list) == ov::S_OK);

  void *lists[1] = {list};
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
  void *pixels = nullptr;
  CHECK(method<Map>(target, 8)(target, 0, nullptr, &pixels) == ov::S_OK);
  const auto *words = static_cast<const ov::u32 *>(pixels);
  CHECK(words[32 * 64 + 32] == red);
  CHECK(words[0] == 0xff00ff00);

  // CopyResource replays through the same queue and mirrors the result.
  void *copyList = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &copyList) == ov::S_OK);
  method<void (*)(void *, void *, void *)>(copyList, 17)(copyList, copy, target);
  CHECK(method<NoArgs>(copyList, 9)(copyList) == ov::S_OK);
  lists[0] = copyList;
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
  void *copied = nullptr;
  CHECK(method<Map>(copy, 8)(copy, 0, nullptr, &copied) == ov::S_OK);
  const auto *copiedWords = static_cast<const ov::u32 *>(copied);
  CHECK(copiedWords[0] == 0xff00ff00);
  CHECK(copiedWords[32 * 64 + 32] == red); // CopyResource covers the whole surface

  // DrawIndexed and CopyBufferRegion replay on the same CPU mirror.
  void *indexResource = nullptr;
  A::D3D12ResourceDesc indexDesc{};
  indexDesc.dimension = A::D3D12_RESOURCE_DIMENSION_BUFFER;
  indexDesc.width = 3;
  indexDesc.height = 1;
  indexDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  indexDesc.sampleDesc.count = 1;
  indexDesc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                               const A::D3D12ResourceDesc *, ov::u32, const void *,
                               const ov::Guid &, void **)>(device, 27)(
            device, &props, A::D3D12_HEAP_FLAG_NONE, &indexDesc, A::D3D12_RESOURCE_STATE_COMMON,
            nullptr, A::IID_ID3D12Resource, &indexResource) == ov::S_OK);
  void *indexBytes = nullptr;
  CHECK(method<Map>(indexResource, 8)(indexResource, 0, nullptr, &indexBytes) == ov::S_OK);
  const ov::u16 indices[3] = {0, 1, 2};
  std::memcpy(indexBytes, indices, sizeof(indices));
  method<void (*)(void *, ov::UINT, const A::D3D12Range *)>(indexResource, 9)(indexResource, 0,
                                                                              nullptr);

  void *indexedList = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &indexedList) == ov::S_OK);
  method<void (*)(void *, ov::u32)>(indexedList, 20)(indexedList,
                                                    A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  method<void (*)(void *, ov::UINT, const A::D3D12Viewport *)>(indexedList, 21)(indexedList, 1,
                                                                               &viewport);
  method<void (*)(void *, ov::UINT, const ov::Rect *)>(indexedList, 22)(indexedList, 1, &scissor);
  method<void (*)(void *, ov::UINT, ov::UINT, const A::D3D12VertexBufferView *)>(indexedList, 44)(
      indexedList, 0, 1, &view);
  const A::D3D12CpuDescriptorHandle indexedTargets[1] = {rtv};
  method<void (*)(void *, ov::UINT, const A::D3D12CpuDescriptorHandle *, ov::BOOL,
                  const A::D3D12CpuDescriptorHandle *)>(indexedList, 46)(indexedList, 1,
                                                                        indexedTargets, 0, nullptr);
  method<void (*)(void *, A::D3D12CpuDescriptorHandle, const float *, ov::UINT,
                  const ov::Rect *)>(indexedList, 48)(indexedList, rtv, green, 0, nullptr);
  // D3D12_INDEX_BUFFER_VIEW: BufferLocation, SizeInBytes, Format (R16_UINT).
  ov::u8 indexViewBytes[16] = {};
  const ov::u64 indexAddress = reinterpret_cast<ov::u64>(indexBytes);
  const ov::u32 indexSize = sizeof(indices);
  const ov::u32 indexFormat = 0x39;
  std::memcpy(indexViewBytes, &indexAddress, sizeof(indexAddress));
  std::memcpy(indexViewBytes + 8, &indexSize, sizeof(indexSize));
  std::memcpy(indexViewBytes + 12, &indexFormat, sizeof(indexFormat));
  method<void (*)(void *, const void *)>(indexedList, 43)(indexedList, indexViewBytes);
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::UINT, ov::UINT)>(
            indexedList, 13)(indexedList, 3, 1, 0, 0, 0) == ov::S_OK);
  CHECK(method<NoArgs>(indexedList, 9)(indexedList) == ov::S_OK);
  void *indexedLists[1] = {indexedList};
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, indexedLists);
  void *indexedPixels = nullptr;
  CHECK(method<Map>(target, 8)(target, 0, nullptr, &indexedPixels) == ov::S_OK);
  CHECK(static_cast<const ov::u32 *>(indexedPixels)[32 * 64 + 32] == red);

  void *byteDest = nullptr;
  A::D3D12ResourceDesc byteDesc = vbDesc;
  byteDesc.width = 1;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                               const A::D3D12ResourceDesc *, ov::u32, const void *,
                               const ov::Guid &, void **)>(device, 27)(
            device, &props, A::D3D12_HEAP_FLAG_NONE, &byteDesc, A::D3D12_RESOURCE_STATE_COMMON,
            nullptr, A::IID_ID3D12Resource, &byteDest) == ov::S_OK);
  void *copyListForBytes = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &copyListForBytes) == ov::S_OK);
  method<void (*)(void *, ov::u64, void *, ov::u64, ov::u64)>(copyListForBytes, 15)(
      copyListForBytes, 0, byteDest, reinterpret_cast<ov::u64>(mapped), sizeof(ov::u32));
  CHECK(method<NoArgs>(copyListForBytes, 9)(copyListForBytes) == ov::S_OK);
  void *byteLists[1] = {copyListForBytes};
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, byteLists);
  void *bytePixels = nullptr;
  CHECK(method<Map>(byteDest, 8)(byteDest, 0, nullptr, &bytePixels) == ov::S_OK);
  ov::u32 copiedWord = 0;
  std::memcpy(&copiedWord, bytePixels, sizeof(copiedWord));
  ov::u32 sourceWord = 0;
  std::memcpy(&sourceWord, mapped, sizeof(sourceWord));
  CHECK(copiedWord == sourceWord && copiedWord != 0);

  CHECK(method<Ref>(byteDest, 2)(byteDest) == 0);
  CHECK(method<Ref>(copyListForBytes, 2)(copyListForBytes) == 0);
  CHECK(method<Ref>(indexResource, 2)(indexResource) == 0);
  CHECK(method<Ref>(indexedList, 2)(indexedList) == 0);
  CHECK(method<Ref>(copyList, 2)(copyList) == 0);
  CHECK(method<Ref>(list, 2)(list) == 0);
  CHECK(method<Ref>(heap, 2)(heap) == 0);
  CHECK(method<Ref>(verticesResource, 2)(verticesResource) == 0);
  CHECK(method<Ref>(copy, 2)(copy) == 0);
  CHECK(method<Ref>(target, 2)(target) == 0);
  CHECK(method<Ref>(allocator, 2)(allocator) == 0);
  CHECK(method<Ref>(queue, 2)(queue) == 0);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testStateRoundTrip() {
  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);

  void *allocator = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **)>(device, 9)(
            device, A::D3D12_COMMAND_LIST_TYPE_DIRECT, A::IID_ID3D12CommandAllocator,
            &allocator) == ov::S_OK);
  void *list = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &list) == ov::S_OK);

  const A::D3D12Viewport viewport{2, 3, 40, 30, 0, 1};
  method<void (*)(void *, ov::UINT, const A::D3D12Viewport *)>(list, 21)(list, 1, &viewport);
  const ov::Rect scissor{4, 5, 24, 20};
  method<void (*)(void *, ov::UINT, const ov::Rect *)>(list, 22)(list, 1, &scissor);
  method<void (*)(void *, ov::u32)>(list, 20)(list, A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  PipelinePrefix prefix{};
  prefix.blend.target[0].blendEnable = 1;
  prefix.blend.target[0].srcBlend = D3D12_BLEND_SRC_ALPHA_VALUE;
  prefix.blend.target[0].destBlend = D3D12_BLEND_INV_SRC_ALPHA_VALUE;
  prefix.blend.target[0].blendOp = D3D12_BLEND_OP_ADD_VALUE;
  prefix.rasterizer.cullMode = D3D12_CULL_BACK_VALUE;
  prefix.depthStencil.depthEnable = 1;
  prefix.depthStencil.depthWriteMask = D3D12_DEPTH_WRITE_ALL_VALUE;
  void *pso = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const void *, const ov::Guid &, void **)>(device, 10)(
            device, &prefix, IID_ID3D12PipelineStateForTest, &pso) == ov::S_OK);
  CHECK(pso != nullptr);
  method<void (*)(void *, void *)>(list, 25)(list, pso);

  ov::BackendState state{};
  CHECK(ov::d3d12::listState(list, &state));
  CHECK(state.viewport.left == 2 && state.viewport.top == 3);
  CHECK(state.viewport.right == 42 && state.viewport.bottom == 33);
  CHECK(state.scissor.left == 4 && state.scissor.top == 5);
  CHECK(state.scissor.right == 24 && state.scissor.bottom == 20);
  CHECK(state.blend == ov::BlendMode::Alpha);
  CHECK(state.cull == ov::CullMode::CounterClockwise);
  CHECK(state.depthTest && state.depthWrite);

  // State translation is verified against a directly injected backend. The
  // real factory is intentionally not replaced: it falls back to Software here.
  FakeBackend backend(ov::BackendKind::Vulkan);
  CHECK(backend.restoreState(state) == ov::Status::Ok);
  ov::BackendState roundTrip{};
  CHECK(backend.saveState(&roundTrip) == ov::Status::Ok);
  CHECK(roundTrip.viewport.left == state.viewport.left);
  CHECK(roundTrip.scissor.right == state.scissor.right);
  CHECK(roundTrip.blend == state.blend);
  CHECK(roundTrip.cull == state.cull);
  CHECK(roundTrip.depthTest == state.depthTest && roundTrip.depthWrite == state.depthWrite);
  CHECK(roundTrip.alphaTest == state.alphaTest && roundTrip.texture == state.texture);
  CHECK(backend.saveState(nullptr) == ov::Status::InvalidArgument);
  CHECK(method<Ref>(pso, 2)(pso) == 0);
  CHECK(method<Ref>(list, 2)(list) == 0);
  CHECK(method<Ref>(allocator, 2)(allocator) == 0);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testSdkRootSlots() {
  static_assert(A::D3D12_SDK_VERSION == 617, "D3D12_SDK_VERSION from Microsoft d3d12.h");

  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);

  const ov::d3d12::Vtbl *deviceVtbl = ov::d3d12::vtblFor(ov::d3d12::ObjectKind::Device);
  CHECK(deviceVtbl != nullptr);
  CHECK((*deviceVtbl)[deviceSlotGetResourceAllocationInfo] ==
        ov::compat::stubFor(deviceGetResourceAllocationInfoParams));
  CHECK((*deviceVtbl)[deviceSlotGetCustomHeapProperties] ==
        ov::compat::stubFor(deviceGetCustomHeapPropertiesParams));
  using AllocationInfoStub = ov::HRESULT (*)(void *, void *, void *, void *, void *);
  using HeapPropertiesStub = ov::HRESULT (*)(void *, void *, void *, void *);
  CHECK(method<AllocationInfoStub>(device, deviceSlotGetResourceAllocationInfo)(
            device, nullptr, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);
  CHECK(method<HeapPropertiesStub>(device, deviceSlotGetCustomHeapProperties)(
            device, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);

  void *allocator = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **)>(device, 9)(
            device, A::D3D12_COMMAND_LIST_TYPE_DIRECT, A::IID_ID3D12CommandAllocator,
            &allocator) == ov::S_OK);
  void *list = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &list) == ov::S_OK);
  const ov::u8 blob[4] = {1, 2, 3, 4};
  void *root = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, const void *, size_t, const ov::Guid &,
                               void **)>(device, 16)(device, 0, blob, sizeof(blob),
                                                     IID_ID3D12RootSignatureForTest,
                                                     &root) == ov::S_OK);

  const ov::d3d12::Vtbl *listVtbl = ov::d3d12::vtblFor(ov::d3d12::ObjectKind::CommandList);
  CHECK(listVtbl != nullptr);
  using RootSignatureFn = void (*)(void *, void *);
  using RootTableFn = void (*)(void *, ov::UINT, A::D3D12GpuDescriptorHandle);
  const auto signature = method<RootSignatureFn>(list, listSetGraphicsRootSignatureSlot);
  const auto table = method<RootTableFn>(list, listSetGraphicsRootDescriptorTableSlot);
  CHECK((*listVtbl)[listSetComputeRootSignatureSlot] == reinterpret_cast<ov::compat::Fn>(signature));
  CHECK((*listVtbl)[listSetGraphicsRootSignatureSlot] == reinterpret_cast<ov::compat::Fn>(signature));
  CHECK((*listVtbl)[listSetComputeRootDescriptorTableSlot] == reinterpret_cast<ov::compat::Fn>(table));
  CHECK((*listVtbl)[listSetGraphicsRootDescriptorTableSlot] == reinterpret_cast<ov::compat::Fn>(table));
  CHECK((*listVtbl)[listSetComputeRoot32BitConstantSlot] == ov::compat::stubFor(root32BitConstantParams));
  CHECK((*listVtbl)[listSetComputeRootSignatureSlot] != ov::compat::stubFor(rootSignatureParams));
  CHECK((*listVtbl)[listSetComputeRootDescriptorTableSlot] != ov::compat::stubFor(rootDescriptorTableParams));

  method<RootSignatureFn>(list, listSetComputeRootSignatureSlot)(list, root);
  method<RootSignatureFn>(list, listSetGraphicsRootSignatureSlot)(list, root);

  // Slots 31/32 share the two-explicit-argument CPU-token table binder; slot 33
  // takes three explicit arguments and stays an arity-correct E_NOTIMPL stub.
  A::D3D12HeapProperties props{};
  props.type = A::D3D12_HEAP_TYPE_DEFAULT;
  A::D3D12ResourceDesc resourceDesc{};
  resourceDesc.dimension = A::D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  resourceDesc.width = 8;
  resourceDesc.height = 8;
  resourceDesc.depthOrArraySize = 1;
  resourceDesc.mipLevels = 1;
  resourceDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  resourceDesc.sampleDesc.count = 1;
  resourceDesc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  void *resource = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                               const A::D3D12ResourceDesc *, ov::u32, const void *,
                               const ov::Guid &, void **)>(device, 27)(
            device, &props, A::D3D12_HEAP_FLAG_NONE, &resourceDesc,
            A::D3D12_RESOURCE_STATE_COMMON, nullptr, A::IID_ID3D12Resource, &resource) == ov::S_OK);
  A::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heapDesc.numDescriptors = 1;
  void *heap = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12DescriptorHeapDesc *, const ov::Guid &,
                               void **)>(device, 14)(device, &heapDesc,
                                                     A::IID_ID3D12DescriptorHeap, &heap) == ov::S_OK);
  const auto cpu = method<A::D3D12CpuDescriptorHandle (*)(void *)>(heap, 9)(heap);
  method<void (*)(void *, void *, const void *, A::D3D12CpuDescriptorHandle)>(device, 18)(
      device, resource, nullptr, cpu);
  const A::D3D12GpuDescriptorHandle gpu{static_cast<ov::u64>(cpu.ptr)};
  ov::BackendState before{};
  CHECK(ov::d3d12::listState(list, &before));
  method<RootTableFn>(list, listSetComputeRootDescriptorTableSlot)(list, 0, gpu);
  ov::BackendState after{};
  CHECK(ov::d3d12::listState(list, &after));
  CHECK(after.viewport.left == before.viewport.left);
  using Stub3 = ov::HRESULT (*)(void *, void *, void *, void *);
  CHECK(method<Stub3>(list, listSetComputeRoot32BitConstantSlot)(
            list, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);

  CHECK(method<Ref>(root, 2)(root) == 0);
  CHECK(method<Ref>(resource, 2)(resource) == 0);
  CHECK(method<Ref>(heap, 2)(heap) == 0);
  CHECK(method<Ref>(list, 2)(list) == 0);
  CHECK(method<Ref>(allocator, 2)(allocator) == 0);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testDescriptorHeapTypes() {
  static_assert(A::D3D12_DESCRIPTOR_HEAP_FLAG_NONE == 0, "NONE heap flag");

  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) == ov::S_OK);

  using CreateHeap = ov::HRESULT (*)(void *, const A::D3D12DescriptorHeapDesc *, const ov::Guid &,
                                     void **);
  using Increment = ov::UINT (*)(void *, ov::u32);
  using CpuStart = A::D3D12CpuDescriptorHandle (*)(void *);
  using CreateResource = ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                                         const A::D3D12ResourceDesc *, ov::u32, const void *,
                                         const ov::Guid &, void **);
  using Map = ov::HRESULT (*)(void *, ov::UINT, const A::D3D12Range *, void **);
  const auto createHeap = method<CreateHeap>(device, 14);
  const auto increment = method<Increment>(device, 15);
  const auto createResource = method<CreateResource>(device, 27);

  const ov::u32 types[] = {A::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
                           A::D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER,
                           A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
                           A::D3D12_DESCRIPTOR_HEAP_TYPE_DSV};
  void *heaps[4] = {};
  A::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.numDescriptors = 2;
  ov::UINT stride = 0;
  for (size_t i = 0; i < 4; ++i) {
    heapDesc.type = types[i];
    CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &heaps[i]) == ov::S_OK);
    CHECK(heaps[i] != nullptr);
    const ov::UINT current = increment(device, types[i]);
    CHECK(current != 0);
    if (i == 0)
      stride = current;
    else
      CHECK(current == stride);
    const auto start = method<CpuStart>(heaps[i], 9)(heaps[i]);
    CHECK(start.ptr != 0);
  }
  CHECK(stride != 0);

  void *invalid = nullptr;
  heapDesc.type = 4;
  CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &invalid) == ov::E_INVALIDARG);
  CHECK(invalid == nullptr);
  heapDesc.type = 0xffffffff;
  CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &invalid) == ov::E_INVALIDARG);
  CHECK(invalid == nullptr);
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  heapDesc.flags = 2;
  CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &invalid) == ov::E_INVALIDARG);
  heapDesc.flags = A::D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  void *visibleCbv = nullptr;
  void *visibleSampler = nullptr;
  CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &visibleCbv) == ov::S_OK);
  CHECK(method<CpuStart>(visibleCbv, 9)(visibleCbv).ptr != 0);
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
  CHECK(createHeap(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &visibleSampler) == ov::S_OK);
  CHECK(method<CpuStart>(visibleSampler, 9)(visibleSampler).ptr != 0);

  A::D3D12HeapProperties props{};
  props.type = A::D3D12_HEAP_TYPE_DEFAULT;
  A::D3D12ResourceDesc resourceDesc{};
  resourceDesc.dimension = A::D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  resourceDesc.width = 4;
  resourceDesc.height = 4;
  resourceDesc.depthOrArraySize = 1;
  resourceDesc.mipLevels = 1;
  resourceDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  resourceDesc.sampleDesc.count = 1;
  resourceDesc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  void *resource = nullptr;
  void *copyTarget = nullptr;
  CHECK(createResource(device, &props, A::D3D12_HEAP_FLAG_NONE, &resourceDesc,
                       A::D3D12_RESOURCE_STATE_COMMON, nullptr, A::IID_ID3D12Resource,
                       &resource) == ov::S_OK);
  CHECK(createResource(device, &props, A::D3D12_HEAP_FLAG_NONE, &resourceDesc,
                       A::D3D12_RESOURCE_STATE_COMMON, nullptr, A::IID_ID3D12Resource,
                       &copyTarget) == ov::S_OK);

  A::D3D12CommandQueueDesc queueDesc{};
  queueDesc.type = A::D3D12_COMMAND_LIST_TYPE_DIRECT;
  void *queue = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, const A::D3D12CommandQueueDesc *, const ov::Guid &,
                               void **)>(device, 8)(device, &queueDesc, A::IID_ID3D12CommandQueue,
                                                    &queue) == ov::S_OK);
  void *allocator = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **)>(device, 9)(
            device, A::D3D12_COMMAND_LIST_TYPE_DIRECT, A::IID_ID3D12CommandAllocator,
            &allocator) == ov::S_OK);
  void *list = nullptr;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                               void **)>(device, 12)(device, 0,
                                                     A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                                     nullptr, A::IID_ID3D12GraphicsCommandList,
                                                     &list) == ov::S_OK);
  using Reset = ov::HRESULT (*)(void *, void *, void *);
  using SetTargets = void (*)(void *, ov::UINT, const A::D3D12CpuDescriptorHandle *, ov::BOOL,
                              const A::D3D12CpuDescriptorHandle *);
  using Clear = void (*)(void *, A::D3D12CpuDescriptorHandle, const float *, ov::UINT,
                         const ov::Rect *);
  const auto reset = method<Reset>(list, 10);
  const auto setTargets = method<SetTargets>(list, 46);
  const auto clear = method<Clear>(list, 48);
  const auto writeRtv = method<void (*)(void *, void *, const void *, A::D3D12CpuDescriptorHandle)>(
      device, 20);

  for (size_t i = 0; i < 4; ++i) {
    const auto start = method<CpuStart>(heaps[i], 9)(heaps[i]);
    const A::D3D12CpuDescriptorHandle second{start.ptr + stride};
    writeRtv(device, resource, nullptr, second);
    CHECK(reset(list, allocator, nullptr) == ov::S_OK);
    const A::D3D12CpuDescriptorHandle targets[1] = {second};
    setTargets(list, 1, targets, 0, nullptr);
    const float red[4] = {1, 0, 0, 1};
    clear(list, second, red, 0, nullptr);
    CHECK(method<NoArgs>(list, 9)(list) == ov::S_OK);
    void *lists[1] = {list};
    method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
    void *pixels = nullptr;
    CHECK(method<Map>(resource, 8)(resource, 0, nullptr, &pixels) == ov::S_OK);
    CHECK(static_cast<const ov::u32 *>(pixels)[0] == 0xffff0000);
  }

  const auto start = method<CpuStart>(heaps[0], 9)(heaps[0]);
  const A::D3D12CpuDescriptorHandle second{start.ptr + stride};
  writeRtv(device, copyTarget, nullptr, start);
  method<void (*)(void *, ov::UINT, A::D3D12CpuDescriptorHandle, A::D3D12CpuDescriptorHandle,
                  ov::u32)>(device, 24)(device, 1, second, start,
                                        A::D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  CHECK(reset(list, allocator, nullptr) == ov::S_OK);
  const A::D3D12CpuDescriptorHandle targets[1] = {second};
  setTargets(list, 1, targets, 0, nullptr);
  const float blue[4] = {0, 0, 1, 1};
  clear(list, second, blue, 0, nullptr);
  CHECK(method<NoArgs>(list, 9)(list) == ov::S_OK);
  void *lists[1] = {list};
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
  void *copied = nullptr;
  CHECK(method<Map>(copyTarget, 8)(copyTarget, 0, nullptr, &copied) == ov::S_OK);
  CHECK(static_cast<const ov::u32 *>(copied)[0] == 0xff0000ff);
  void *original = nullptr;
  CHECK(method<Map>(resource, 8)(resource, 0, nullptr, &original) == ov::S_OK);
  CHECK(static_cast<const ov::u32 *>(original)[0] == 0xffff0000);

  CHECK(method<Ref>(list, 2)(list) == 0);
  CHECK(method<Ref>(allocator, 2)(allocator) == 0);
  CHECK(method<Ref>(queue, 2)(queue) == 0);
  CHECK(method<Ref>(copyTarget, 2)(copyTarget) == 0);
  CHECK(method<Ref>(resource, 2)(resource) == 0);
  CHECK(method<Ref>(visibleSampler, 2)(visibleSampler) == 0);
  CHECK(method<Ref>(visibleCbv, 2)(visibleCbv) == 0);
  for (void *heap : heaps)
    CHECK(method<Ref>(heap, 2)(heap) == 0);
  CHECK(method<Ref>(device, 2)(device) == 0);
}

void testBackendResourceUpload() {
  FakeBackend backend(ov::BackendKind::Vulkan);
  const ov::BackendDesc desc{2, 2, ov::PixelFormat::ARGB8888};
  CHECK(backend.initialize(desc) == ov::Status::Ok);
  CHECK(backend.initialized && backend.lastDesc.width == 2 && backend.lastDesc.height == 2);

  const ov::u32 pixels[4] = {0xff112233u, 0xff445566u, 0xff778899u, 0xffaabbccu};
  ov::u64 texture = 0;
  CHECK(backend.createTexture(2, 2, ov::PixelFormat::ARGB8888, pixels, &texture) ==
        ov::Status::Ok);
  CHECK(texture != 0 && backend.createTextureCalls == 1);
  CHECK(backend.lastPixels.size() == sizeof(pixels));
  CHECK(std::memcmp(backend.lastPixels.data(), pixels, sizeof(pixels)) == 0);
  CHECK(backend.updateTexture(texture, 2, 2, pixels) == ov::Status::Ok);

  const ov::u32 words[2] = {0x12345678u, 0x9abcdef0u};
  ov::u64 buffer = 0;
  CHECK(backend.createBuffer(words, sizeof(words), &buffer) == ov::Status::Ok);
  CHECK(buffer != 0 && backend.createBufferCalls == 1);
  CHECK(backend.lastPixels.size() == sizeof(words));
  CHECK(std::memcmp(backend.lastPixels.data(), words, sizeof(words)) == 0);
  CHECK(backend.updateBuffer(buffer, words, sizeof(words)) == ov::Status::Ok);
  CHECK(backend.createBuffer(words, sizeof(words), nullptr) == ov::Status::InvalidArgument);

  CHECK(backend.destroyResource(texture) == ov::Status::Ok);
  CHECK(backend.destroyResource(buffer) == ov::Status::Ok);
  CHECK(backend.destroyCalls == 2);
  CHECK(backend.destroyResource(0) == ov::Status::InvalidArgument);
  CHECK(backend.destroyCalls == 2);
}

void testPresentSelection() {
  ov::Surface surface(4, 4, ov::PixelFormat::ARGB8888);
  surface.clear(ov::makeColor(0xff112233));

  // Backend selection is environment-dependent: Software fallback when Vulkan
  // is unavailable, Vulkan when a real ICD (e.g. SwiftShader) is present.
  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  auto best = ov::createBestBackend(&selected, &reason);
  CHECK(best != nullptr);
  if (best)
    CHECK(best->kind() == selected);

  selected = ov::BackendKind::Vulkan;
  reason = nullptr;
  auto chosen = ov::d3d12::selectBackend(&selected, &reason);
  if (selected == ov::BackendKind::Software) {
    CHECK(best && best->kind() == ov::BackendKind::Software);
    CHECK(reason != nullptr);
    CHECK(!chosen);
  } else {
    CHECK(selected == ov::BackendKind::Vulkan);
    CHECK(chosen != nullptr);
    CHECK(chosen->kind() == ov::BackendKind::Vulkan);
  }

  auto software = std::make_unique<FakeBackend>(ov::BackendKind::Software);
  selected = ov::BackendKind::Vulkan;
  CHECK(ov::d3d12::presentSurface(surface, software.get(), &selected) == ov::E_FAIL);
  CHECK(selected == ov::BackendKind::Software); // reports the actual backend kind
  CHECK(software->presentCalls == 0);

  FakeBackend unavailable(ov::BackendKind::Vulkan);
  unavailable.availableOverride = false;
  selected = ov::BackendKind::Software;
  CHECK(ov::d3d12::presentSurface(surface, &unavailable, &selected) == ov::E_FAIL);
  CHECK(selected == ov::BackendKind::Vulkan);
  CHECK(unavailable.presentCalls == 0);

  selected = ov::BackendKind::Vulkan;
  CHECK(ov::d3d12::presentSurface(surface, nullptr, &selected) == ov::E_FAIL);
  CHECK(selected == ov::BackendKind::Software);

  // presentSurface already accepts a Backend*, so the injectable path can be
  // exercised without replacing the real factory or adding a source hook.
  FakeBackend hardware(ov::BackendKind::Vulkan);
  ov::Surface invalid;
  selected = ov::BackendKind::Software;
  CHECK(ov::d3d12::presentSurface(invalid, &hardware, &selected) == ov::E_INVALIDARG);
  CHECK(selected == ov::BackendKind::Vulkan);
  CHECK(hardware.presentCalls == 0 && hardware.createTextureCalls == 0);

  selected = ov::BackendKind::Software;
  CHECK(ov::d3d12::presentSurface(surface, &hardware, &selected) == ov::S_OK);
  CHECK(selected == ov::BackendKind::Vulkan);
  CHECK(hardware.presentCalls == 1);
  CHECK(hardware.createTextureCalls == 1 && hardware.destroyCalls == 1);
  CHECK(hardware.lastDesc.width == 4 && hardware.lastDesc.height == 4);
  CHECK(hardware.lastPixels.size() == 64);
  ov::u32 presented = 0;
  std::memcpy(&presented, hardware.lastPixels.data(), sizeof(presented));
  CHECK(presented == 0xff112233u);

  // Real backend presence is environment-dependent; a software ICD is not a GPU.
  auto vulkan = ov::createBackend(ov::BackendKind::Vulkan);
  const char *why = vulkan ? vulkan->unavailableReason() : "no Vulkan backend";
  if (!vulkan || !vulkan->available())
    std::printf("SKIP real Vulkan present: %s\n", why ? why : "unavailable");
  else {
    selected = ov::BackendKind::Software;
    CHECK(ov::d3d12::presentSurface(surface, vulkan.get(), &selected) == ov::S_OK);
    CHECK(selected == ov::BackendKind::Vulkan);
  }
}

void testUnmangledExports() {
  CHECK(&ov::D3D12CreateDevice != nullptr);
  CHECK(&ov::D3D12GetDebugInterface != nullptr);
  CHECK(ovtest::hasExport("D3D12CreateDevice"));
  CHECK(ovtest::hasExport("D3D12GetDebugInterface"));
}

} // namespace

int main() {
  std::fprintf(stderr, "START testLayoutAndArity\n");
  testLayoutAndArity();
  std::fprintf(stderr, "DONE testLayoutAndArity\n");
  std::fprintf(stderr, "START testDevicePrivateData\n");
  testDevicePrivateData();
  std::fprintf(stderr, "DONE testDevicePrivateData\n");
  std::fprintf(stderr, "START testResourceLifecycle\n");
  testResourceLifecycle();
  std::fprintf(stderr, "DONE testResourceLifecycle\n");
  std::fprintf(stderr, "START testCommandReplay\n");
  testCommandReplay();
  std::fprintf(stderr, "DONE testCommandReplay\n");
  std::fprintf(stderr, "START testStateRoundTrip\n");
  testStateRoundTrip();
  std::fprintf(stderr, "DONE testStateRoundTrip\n");
  std::fprintf(stderr, "START testSdkRootSlots\n");
  testSdkRootSlots();
  std::fprintf(stderr, "DONE testSdkRootSlots\n");
  std::fprintf(stderr, "START testDescriptorHeapTypes\n");
  testDescriptorHeapTypes();
  std::fprintf(stderr, "DONE testDescriptorHeapTypes\n");
  std::fprintf(stderr, "START testBackendResourceUpload\n");
  testBackendResourceUpload();
  std::fprintf(stderr, "DONE testBackendResourceUpload\n");
  std::fprintf(stderr, "START testPresentSelection\n");
  testPresentSelection();
  std::fprintf(stderr, "DONE testPresentSelection\n");
  std::fprintf(stderr, "START testUnmangledExports\n");
  testUnmangledExports();
  std::fprintf(stderr, "DONE testUnmangledExports\n");
  if (failures) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("all D3D12 checks passed\n");
  return 0;
}
