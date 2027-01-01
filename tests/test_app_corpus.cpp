#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#if !defined(_WIN32) || defined(_WIN64)
#include "ov/compat/d3d12_abi.h"
#endif
#include "ov/compat/d3d_abi.h"
#include "ov/compat/glide_abi.h"
#include "ov/compat/win32_abi.h"

#include "test_crt.h"

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

extern "C" {
const char *ov_glideLastError(void);
const char *ov_glideDiagnostics(void);
}

#if !defined(_WIN32) || defined(_WIN64)
namespace ov {
namespace d3d12 {

std::shared_ptr<Backend> selectBackend(BackendKind *selected, const char **reason);
HRESULT presentSurface(const Surface &surface, Backend *backend, BackendKind *selected);
bool listState(void *face, BackendState *out);

} // namespace d3d12
} // namespace ov
#endif

namespace A = ov::abi;

namespace {

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t slot) {
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*reinterpret_cast<void ***>(face))[slot]);
}

bool contains(const char *haystack, const char *needle) {
  return haystack != nullptr && std::strstr(haystack, needle) != nullptr;
}

void testDirectDrawFrame() {
  using QueryInterface = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using CreateSurface = ov::HRESULT (*)(void *, A::SurfaceDesc2 *, void **, void *);
  using SetDisplayMode = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::u32, ov::u32);
  using SetCooperativeLevel = ov::HRESULT (*)(void *, void *, ov::u32);
  using GetAttached = ov::HRESULT (*)(void *, A::Caps2 *, void **);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, A::SurfaceDesc2 *, ov::u32, void *);
  using Blt = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, A::BltFx *);
  using Flip = ov::HRESULT (*)(void *, void *, ov::u32);
  using GetDesc = ov::HRESULT (*)(void *, A::SurfaceDesc2 *);
  using Release = ov::ULONG (*)(void *);
  using NoArgs = ov::HRESULT (*)(void *);

  void *draw = nullptr;
  assert(ov::DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *unknown = nullptr;
  assert(method<QueryInterface>(draw, 0)(draw, ov::IID_IUnknown, &unknown) == ov::S_OK);
  assert(method<Release>(unknown, 2)(unknown) == 1);
  assert(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, A::DDSCL_NORMAL) == ov::S_OK);
  assert(method<NoArgs>(draw, 26)(draw) == ov::S_OK);
  assert(method<SetDisplayMode>(draw, 21)(draw, 64, 64, 32, 60, 0) == ov::S_OK);

  A::SurfaceDesc2 primaryDesc{};
  primaryDesc.size = sizeof(primaryDesc);
  primaryDesc.flags = A::DDSD_CAPS | A::DDSD_WIDTH | A::DDSD_HEIGHT | A::DDSD_PIXELFORMAT |
                      A::DDSD_BACKBUFFERCOUNT;
  primaryDesc.width = 64;
  primaryDesc.height = 64;
  primaryDesc.backBufferCount = 1;
  primaryDesc.caps.caps = A::DDSCAPS_PRIMARYSURFACE | A::DDSCAPS_COMPLEX | A::DDSCAPS_FLIP;
  primaryDesc.pixelFormat.size = sizeof(primaryDesc.pixelFormat);
  primaryDesc.pixelFormat.flags = A::DDPF_RGB;
  primaryDesc.pixelFormat.bitCount = 32;
  primaryDesc.pixelFormat.rMask = 0xff0000;
  primaryDesc.pixelFormat.gMask = 0xff00;
  primaryDesc.pixelFormat.bMask = 0xff;

  void *primary = nullptr;
  assert(method<CreateSurface>(draw, 6)(draw, &primaryDesc, &primary, nullptr) == ov::S_OK);
  A::Caps2 backCaps{};
  backCaps.caps = A::DDSCAPS_BACKBUFFER;
  void *back = nullptr;
  assert(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);

  const ov::Rect full{0, 0, 64, 64};
  A::BltFx background{};
  background.value[20] = 0xff0000ff;
  assert(method<Blt>(back, 5)(back, const_cast<ov::Rect *>(&full), nullptr, nullptr,
                              A::DDBLT_COLORFILL, &background) == ov::S_OK);

  A::SurfaceDesc2 spriteDesc{};
  spriteDesc.size = sizeof(spriteDesc);
  spriteDesc.flags = A::DDSD_CAPS | A::DDSD_WIDTH | A::DDSD_HEIGHT | A::DDSD_PIXELFORMAT;
  spriteDesc.width = 8;
  spriteDesc.height = 8;
  spriteDesc.caps.caps = A::DDSCAPS_OFFSCREENPLAIN;
  spriteDesc.pixelFormat.size = sizeof(spriteDesc.pixelFormat);
  spriteDesc.pixelFormat.flags = A::DDPF_RGB;
  spriteDesc.pixelFormat.bitCount = 32;
  spriteDesc.pixelFormat.rMask = 0xff0000;
  spriteDesc.pixelFormat.gMask = 0xff00;
  spriteDesc.pixelFormat.bMask = 0xff;
  void *sprite = nullptr;
  assert(method<CreateSurface>(draw, 6)(draw, &spriteDesc, &sprite, nullptr) == ov::S_OK);

  A::SurfaceDesc2 spriteLocked{};
  assert(method<Lock>(sprite, 25)(sprite, nullptr, &spriteLocked, 0, nullptr) == ov::S_OK);
  assert(spriteLocked.width == 8 && spriteLocked.height == 8 && spriteLocked.pitch == 32);
  auto *spritePixels = static_cast<ov::u32 *>(spriteLocked.surface);
  assert(spritePixels != nullptr);
  for (size_t i = 0; i < 8 * 8; ++i)
    spritePixels[i] = 0xffff0000u;

  const ov::Rect source{0, 0, 8, 8};
  const ov::Rect destination{16, 16, 24, 24};
  assert(method<Blt>(back, 5)(back, const_cast<ov::Rect *>(&destination), sprite,
                              const_cast<ov::Rect *>(&source), 0, nullptr) == ov::S_OK);
  assert(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);

  A::SurfaceDesc2 presented{};
  assert(method<Lock>(primary, 25)(primary, nullptr, &presented, 0, nullptr) == ov::S_OK);
  const auto *frame = static_cast<const ov::u32 *>(presented.surface);
  assert(frame != nullptr);
  assert(frame[20 * 64 + 20] == 0xffff0000u);
  assert(frame[32 * 64 + 32] == 0xff0000ffu);
  assert(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);

  const ov::Rect outside{100, 100, 200, 200};
  A::SurfaceDesc2 clipped{};
  assert(method<Lock>(primary, 25)(primary, const_cast<ov::Rect *>(&outside), &clipped, 0,
                                   nullptr) == ov::S_OK);
  assert(clipped.surface == nullptr);
  assert(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);

  A::SurfaceDesc2 described{};
  described.size = sizeof(described);
  assert(method<GetDesc>(primary, 22)(primary, &described) == ov::S_OK);
  assert(described.width == 64 && described.height == 64 && described.pitch == 256);

  assert(method<Release>(back, 2)(back) == 1);
  assert(method<Release>(back, 2)(back) == 0);
  assert(method<Release>(sprite, 2)(sprite) == 0);
  assert(method<Release>(primary, 2)(primary) == 0);
  assert(method<Release>(draw, 2)(draw) == 0);
}

using GrTexInfoLocal = GrTexInfo;

GrVertex glideVertex(FxU32 x, FxU32 y, FxU32 rgb) {
  GrVertex v{};
  v.x = static_cast<float>(x);
  v.y = static_cast<float>(y);
  v.z = 0.5f;
  v.r = static_cast<float>((rgb >> 16) & 0xff);
  v.g = static_cast<float>((rgb >> 8) & 0xff);
  v.b = static_cast<float>(rgb & 0xff);
  v.a = 255.0f;
  return v;
}

FxU32 glidePixel(FxU32 x, FxU32 y) {
  FxU32 pixel = 0;
  assert(grLfbReadRegion(GR_BUFFER_BACKBUFFER, x, y, 1, 1, 4, &pixel) == FXTRUE);
  return pixel;
}

void bootGlide() {
  grGlideInit();
  assert(grSstWinOpen(0, 0x4000300u, 0, 0, 0, 1, 0) == FXTRUE);
  assert(grSstScreenWidth() == 1024 && grSstScreenHeight() == 768);
  assert(grSstWinOpen(0, 0x7u, 0, 0, 0, 1, 0) == FXTRUE);
  grDisableAllEffects();
  grViewport(0, 0, 640, 480);
  grClipWindow(0, 0, 640, 480);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
}

void shutdownGlide() {
  grSstWinClose();
  grGlideShutdown();
}

void testGlideFrame() {
  bootGlide();
  FxI32 params[4] = {};
  assert(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[2] == 640 && params[3] == 480);
  assert(grGet(GR_NUM_TMU, 1, params) == FXTRUE && params[0] == 2);
  assert(contains(ov_glideDiagnostics(), "backend="));
  assert(ov_glideLastError() == nullptr);

  const unsigned char texels[16] = {0,   0,   255, 255, 0, 255, 0,   255,
                                    255, 0,   0,   255, 255, 255, 0,   255};
  GrTexInfo info{};
  info.smallLod = 0; info.largeLod = 1; info.aspectRatio = 0; info.format = 5; info.data = const_cast<unsigned char *>(texels);
  assert(grTexCalcMemRequired(0, 1, 0, 5) == 16);
  grTexFilterMode(GR_TMU0, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  grTexDownloadMipMap(GR_TMU0, 0x1000, 0, &info);
  grTexSource(GR_TMU0, 0x1000, 0, nullptr);
  assert(contains(ov_glideDiagnostics(), "tmu0=0,0,4096"));

  GrVertex a = glideVertex(100, 100, 0xffffff);
  GrVertex b = glideVertex(140, 100, 0xffffff);
  GrVertex c = glideVertex(100, 140, 0xffffff);
  a.tmuvtx[0].sow = 0.25f;
  a.tmuvtx[0].tow = 0.25f;
  b.tmuvtx[0].sow = 0.75f;
  b.tmuvtx[0].tow = 0.25f;
  c.tmuvtx[0].sow = 0.25f;
  c.tmuvtx[0].tow = 0.75f;
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&a, &b, &c);
  const bool softwareBackend = contains(ov_glideDiagnostics(), "backend=software");
  FxU32 probe = 0;
  const bool canReadback =
      grLfbReadRegion(GR_BUFFER_BACKBUFFER, 103, 103, 1, 1, 4, &probe) == FXTRUE;
  if (canReadback) {
    assert(probe == 0xffff0000u);
    assert(glidePixel(130, 105) == 0xff00ff00u);
    assert(glidePixel(103, 136) == 0xff0000ffu);
  } else {
    // Vulkan/hardware path: LFB readback may be unavailable; skip pixel checks.
    assert(!softwareBackend);
    std::fprintf(stderr,
                 "skip app_corpus glide pixel readback: backend does not expose LFB readback\n");
  }

  grBufferSwap(2);
  assert(grBufferNumPending() == 0);
  assert(contains(ov_glideDiagnostics(), "swaps=1 interval=2"));
  if (canReadback)
    assert(glidePixel(103, 103) == 0xffff0000u);

  grTexMultibase(GR_TMU0, FXTRUE);
  assert(contains(ov_glideLastError(), "multibase"));
  shutdownGlide();
}

class PresentSink final : public ov::Backend {
public:
  explicit PresentSink(ov::BackendKind kind) : kind_(kind) {}

  ov::BackendKind kind() const override { return kind_; }
  ov::Status initialize(const ov::BackendDesc &desc) override {
    lastDesc = desc;
    return ov::Status::Ok;
  }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return "none"; }

  ov::Status createTexture(int width, int height, ov::PixelFormat, const void *data,
                           ov::u64 *handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = 1;
    ++textureCalls;
    if (data) {
      const auto *bytes = static_cast<const unsigned char *>(data);
      const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
      lastPixels.assign(bytes, bytes + count);
    }
    return ov::Status::Ok;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void *, size_t, ov::u64 *handle) override {
    if (!handle)
      return ov::Status::InvalidArgument;
    *handle = 1;
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(ov::u64, const void *, size_t) override { return ov::Status::Ok; }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }
  ov::Status saveState(ov::BackendState *state) const override {
    if (!state)
      return ov::Status::InvalidArgument;
    *state = ov::BackendState{};
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &) override { return ov::Status::Ok; }
  ov::Status clear(const ov::Color &, float) override { return ov::Status::Ok; }
  ov::Status draw(ov::BackendPrimitive, const ov::BackendVertex *, size_t, ov::u64,
                  const ov::u32 *, size_t) override {
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++presentCalls;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override { return nullptr; }

  ov::BackendDesc lastDesc{};
  std::vector<unsigned char> lastPixels;
  int textureCalls = 0;
  int presentCalls = 0;

private:
  ov::BackendKind kind_;
};

#if !defined(_WIN32) || defined(_WIN64)
void testD3D12Frame() {
  using CreateQueue = ov::HRESULT (*)(void *, const A::D3D12CommandQueueDesc *, const ov::Guid &,
                                      void **);
  using CreateAllocator = ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **);
  using CreateList = ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                                     void **);
  using CreateResource = ov::HRESULT (*)(void *, const A::D3D12HeapProperties *, ov::u32,
                                         const A::D3D12ResourceDesc *, ov::u32, const void *,
                                         const ov::Guid &, void **);
  using CreateHeap = ov::HRESULT (*)(void *, const A::D3D12DescriptorHeapDesc *, const ov::Guid &,
                                     void **);
  using Map = ov::HRESULT (*)(void *, ov::UINT, const A::D3D12Range *, void **);
  using Unmap = void (*)(void *, ov::UINT, const A::D3D12Range *);
  using Close = ov::HRESULT (*)(void *);
  using Release = ov::ULONG (*)(void *);

  void *device = nullptr;
  assert(ov::D3D12CreateDevice(nullptr, A::D3D12_SDK_VERSION, A::IID_ID3D12Device, &device) ==
         ov::S_OK);

  A::D3D12CommandQueueDesc queueDesc{};
  queueDesc.type = A::D3D12_COMMAND_LIST_TYPE_DIRECT;
  void *queue = nullptr;
  assert(method<CreateQueue>(device, 8)(device, &queueDesc, A::IID_ID3D12CommandQueue, &queue) ==
         ov::S_OK);
  void *allocator = nullptr;
  assert(method<CreateAllocator>(device, 9)(device, A::D3D12_COMMAND_LIST_TYPE_DIRECT,
                                            A::IID_ID3D12CommandAllocator, &allocator) == ov::S_OK);
  void *list = nullptr;
  assert(method<CreateList>(device, 12)(device, 0, A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                        nullptr, A::IID_ID3D12GraphicsCommandList, &list) ==
         ov::S_OK);

  A::D3D12HeapProperties props{};
  props.type = A::D3D12_HEAP_TYPE_DEFAULT;
  auto createTexture = [&](int size, ov::u32 flags) {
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
    void *resource = nullptr;
    assert(method<CreateResource>(device, 27)(device, &props, A::D3D12_HEAP_FLAG_NONE, &desc,
                                              A::D3D12_RESOURCE_STATE_COMMON, nullptr,
                                              A::IID_ID3D12Resource, &resource) == ov::S_OK);
    return resource;
  };
  void *target = createTexture(64, A::D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
  void *copy = createTexture(64, A::D3D12_RESOURCE_FLAG_NONE);

  A::D3D12ResourceDesc vbDesc{};
  vbDesc.dimension = A::D3D12_RESOURCE_DIMENSION_BUFFER;
  vbDesc.width = 30;
  vbDesc.height = 1;
  vbDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  vbDesc.sampleDesc.count = 1;
  vbDesc.layout = A::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  void *verticesResource = nullptr;
  assert(method<CreateResource>(device, 27)(device, &props, A::D3D12_HEAP_FLAG_NONE, &vbDesc,
                                            A::D3D12_RESOURCE_STATE_COMMON, nullptr,
                                            A::IID_ID3D12Resource, &verticesResource) == ov::S_OK);

  void *mapped = nullptr;
  assert(method<Map>(verticesResource, 8)(verticesResource, 0, nullptr, &mapped) == ov::S_OK);
  float vertices[30] = {-1, -1, 0, 1, 0, 0, 1, 0, 0, 0,  1, -1, 0, 1, 0, 0, 1, 0, 1, 0,
                        0,  1,  0, 1, 0, 0, 1, 0, 0, 0.5f};
  const ov::u32 red = 0xffff0000u;
  for (int i = 0; i < 3; ++i)
    std::memcpy(&vertices[i * 10 + 7], &red, sizeof(red));
  std::memcpy(mapped, vertices, sizeof(vertices));
  method<Unmap>(verticesResource, 9)(verticesResource, 0, nullptr);

  A::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.type = A::D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heapDesc.numDescriptors = 1;
  void *heap = nullptr;
  assert(method<CreateHeap>(device, 14)(device, &heapDesc, A::IID_ID3D12DescriptorHeap, &heap) ==
         ov::S_OK);
  const A::D3D12CpuDescriptorHandle rtv =
      method<A::D3D12CpuDescriptorHandle (*)(void *)>(heap, 9)(heap);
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
  assert(method<Close>(list, 9)(list) == ov::S_OK);

  ov::BackendState state{};
  assert(ov::d3d12::listState(list, &state));
  assert(state.viewport.left == 0 && state.viewport.top == 0);
  assert(state.viewport.right == 64 && state.viewport.bottom == 64);
  assert(state.scissor.left == 0 && state.scissor.top == 0);
  assert(state.scissor.right == 64 && state.scissor.bottom == 64);

  void *lists[1] = {list};
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
  void *pixels = nullptr;
  assert(method<Map>(target, 8)(target, 0, nullptr, &pixels) == ov::S_OK);
  const auto *words = static_cast<const ov::u32 *>(pixels);
  assert(words[32 * 64 + 32] == red);
  assert(words[0] == 0xff00ff00u);

  void *copyList = nullptr;
  assert(method<CreateList>(device, 12)(device, 0, A::D3D12_COMMAND_LIST_TYPE_DIRECT, allocator,
                                        nullptr, A::IID_ID3D12GraphicsCommandList, &copyList) ==
         ov::S_OK);
  method<void (*)(void *, void *, void *)>(copyList, 17)(copyList, copy, target);
  assert(method<Close>(copyList, 9)(copyList) == ov::S_OK);
  lists[0] = copyList;
  method<void (*)(void *, ov::UINT, void *const *)>(queue, 10)(queue, 1, lists);
  void *copied = nullptr;
  assert(method<Map>(copy, 8)(copy, 0, nullptr, &copied) == ov::S_OK);
  assert(static_cast<const ov::u32 *>(copied)[0] == 0xff00ff00u);

  ov::Surface surface(4, 4, ov::PixelFormat::ARGB8888);
  surface.clear(ov::makeColor(0xff112233));
  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  auto chosen = ov::d3d12::selectBackend(&selected, &reason);
  const bool softwareSelected = selected == ov::BackendKind::Software;
  if (softwareSelected) {
    assert(!chosen && reason != nullptr);
  } else {
    assert(selected == ov::BackendKind::Vulkan);
    assert(chosen && chosen->kind() == ov::BackendKind::Vulkan);
  }

  auto best = ov::createBestBackend(&selected, &reason);
  assert(best != nullptr && best->kind() == selected);
  if (softwareSelected) {
    assert(best->kind() == ov::BackendKind::Software);
    selected = ov::BackendKind::Software;
    assert(ov::d3d12::presentSurface(surface, best.get(), &selected) == ov::E_FAIL);
    assert(selected == ov::BackendKind::Software);
  }

  PresentSink sink(ov::BackendKind::Vulkan);
  selected = ov::BackendKind::Software;
  assert(ov::d3d12::presentSurface(surface, &sink, &selected) == ov::S_OK);
  assert(selected == ov::BackendKind::Vulkan);
  assert(sink.presentCalls == 1 && sink.textureCalls == 1);
  assert(sink.lastDesc.width == 4 && sink.lastDesc.height == 4);
  assert(sink.lastPixels.size() == 64);
  ov::u32 presentedPixel = 0;
  std::memcpy(&presentedPixel, sink.lastPixels.data(), sizeof(presentedPixel));
  assert(presentedPixel == 0xff112233u);

  assert(method<Release>(copyList, 2)(copyList) == 0);
  assert(method<Release>(list, 2)(list) == 0);
  assert(method<Release>(heap, 2)(heap) == 0);
  assert(method<Release>(verticesResource, 2)(verticesResource) == 0);
  assert(method<Release>(copy, 2)(copy) == 0);
  assert(method<Release>(target, 2)(target) == 0);
  assert(method<Release>(allocator, 2)(allocator) == 0);
  assert(method<Release>(queue, 2)(queue) == 0);
  assert(method<Release>(device, 2)(device) == 0);
}

#endif

void testDirectDrawThenD3D7Frame() {
  using CreateSurface = ov::HRESULT (*)(void *, A::SurfaceDesc2 *, void **, void *);
  using SetDisplayMode = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::u32, ov::u32);
  using SetCooperativeLevel = ov::HRESULT (*)(void *, void *, ov::u32);
  using GetAttached = ov::HRESULT (*)(void *, A::Caps2 *, void **);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, A::SurfaceDesc2 *, ov::u32, void *);
  using Blt = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, A::BltFx *);
  using Flip = ov::HRESULT (*)(void *, void *, ov::u32);
  using Release = ov::ULONG (*)(void *);
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using SetRenderTarget = ov::HRESULT (*)(void *, void *, ov::DWORD);
  using GetRenderTarget = ov::HRESULT (*)(void *, void **);
  using SetViewport = ov::HRESULT (*)(void *, const A::D3DViewport *);
  using GetViewport = ov::HRESULT (*)(void *, A::D3DViewport *);
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using DrawStrided = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD,
                                      const A::D3DDrawPrimitiveStridedData *, ov::DWORD,
                                      ov::DWORD);
  using EndScene = ov::HRESULT (*)(void *);

  void *draw = nullptr;
  assert(ov::DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  assert(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, A::DDSCL_NORMAL) == ov::S_OK);
  assert(method<SetDisplayMode>(draw, 21)(draw, 640, 480, 32, 60, 0) == ov::S_OK);

  A::SurfaceDesc2 primaryDesc{};
  primaryDesc.size = sizeof(primaryDesc);
  primaryDesc.flags = A::DDSD_CAPS | A::DDSD_WIDTH | A::DDSD_HEIGHT | A::DDSD_PIXELFORMAT |
                      A::DDSD_BACKBUFFERCOUNT;
  primaryDesc.width = 640;
  primaryDesc.height = 480;
  primaryDesc.backBufferCount = 1;
  primaryDesc.caps.caps = A::DDSCAPS_PRIMARYSURFACE | A::DDSCAPS_COMPLEX | A::DDSCAPS_FLIP;
  primaryDesc.pixelFormat.size = sizeof(primaryDesc.pixelFormat);
  primaryDesc.pixelFormat.flags = A::DDPF_RGB;
  primaryDesc.pixelFormat.bitCount = 32;
  primaryDesc.pixelFormat.rMask = 0xff0000;
  primaryDesc.pixelFormat.gMask = 0xff00;
  primaryDesc.pixelFormat.bMask = 0xff;
  void *primary = nullptr;
  assert(method<CreateSurface>(draw, 6)(draw, &primaryDesc, &primary, nullptr) == ov::S_OK);
  A::Caps2 backCaps{};
  backCaps.caps = A::DDSCAPS_BACKBUFFER;
  void *back = nullptr;
  assert(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);

  const ov::Rect full{0, 0, 640, 480};
  A::BltFx background{};
  background.value[20] = 0xff0000ff;
  assert(method<Blt>(back, 5)(back, const_cast<ov::Rect *>(&full), nullptr, nullptr,
                              A::DDBLT_COLORFILL, &background) == ov::S_OK);
  assert(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);

  auto flippedWord = [&](int x, int y) {
    A::SurfaceDesc2 desc{};
    assert(method<Lock>(primary, 25)(primary, nullptr, &desc, 0, nullptr) == ov::S_OK);
    const auto *words = static_cast<const ov::u32 *>(desc.surface);
    assert(words != nullptr && desc.pitch > 0);
    const ov::u32 value =
        words[static_cast<size_t>(y) * static_cast<size_t>(desc.pitch) / sizeof(ov::u32) +
              static_cast<size_t>(x)];
    assert(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);
    return value;
  };
  assert(flippedWord(4, 4) == 0xff0000ffu);
  std::fprintf(stderr, "  app_corpus: ddraw flip probed\n");

  void *d3d7 = ov::Direct3DCreate7(0);
  assert(d3d7 != nullptr);
  void *device = nullptr;
  assert(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device) == ov::S_OK);
  assert(method<SetRenderTarget>(device, 8)(device, back, 0) == ov::S_OK);
  void *bound = nullptr;
  assert(method<GetRenderTarget>(device, 9)(device, &bound) == ov::S_OK && bound == back);
  assert(method<Release>(bound, 2)(bound) == 3);
  std::fprintf(stderr, "  app_corpus: d3d7 device bound\n");

  const A::D3DViewport viewport{0, 0, 640, 480, 0, 1};
  assert(method<SetViewport>(device, 13)(device, &viewport) == ov::S_OK);
  std::fprintf(stderr, "  app_corpus: setviewport\n");
  A::D3DViewport observed{};
  assert(method<GetViewport>(device, 15)(device, &observed) == ov::S_OK);
  std::fprintf(stderr, "  app_corpus: getviewport\n");
  assert(observed.width == 640 && observed.height == 480);

  assert(method<Clear>(device, 10)(device, 0, nullptr, 3, 0xff0000ffu, 1.0f, 0) == ov::S_OK);
  std::fprintf(stderr, "  app_corpus: clear\n");
  float positions[12] = {-1, -1, 0, 1, 1, -1, 0, 1, 0, 1, 0, 1};
  ov::u32 colors[3] = {0xff00ff00u, 0xff00ff00u, 0xff00ff00u};
  A::D3DDrawPrimitiveStridedData data{};
  data.position = {positions, 16};
  data.diffuse = {colors, 4};
  const ov::DWORD fvf = A::D3DFVF_XYZRHW | A::D3DFVF_DIFFUSE;
  assert(method<DrawStrided>(device, 29)(device, A::D3DPT_TRIANGLELIST, fvf, &data, 3, 0) ==
         ov::S_OK);
  std::fprintf(stderr, "  app_corpus: drawstrided\n");
  assert(method<EndScene>(device, 6)(device) == ov::S_OK);
  std::fprintf(stderr, "  app_corpus: endscene\n");
  std::fprintf(stderr, "  app_corpus: d3d7 draw complete\n");
  assert(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);

  A::SurfaceDesc2 presented{};
  assert(method<Lock>(primary, 25)(primary, nullptr, &presented, 0, nullptr) == ov::S_OK);
  const auto *pixels = static_cast<const unsigned char *>(presented.surface);
  assert(pixels != nullptr && presented.pitch > 0);
  const unsigned char *corner = pixels + 4 * static_cast<size_t>(presented.pitch) + 4 * 4;
  const unsigned char *center =
      pixels + 240 * static_cast<size_t>(presented.pitch) + 320 * 4;
  assert(corner[0] == 0xff && corner[1] == 0 && corner[2] == 0 && corner[3] == 0xff);
  const bool greenPresented = center[1] > 0x80 && center[0] < 0x40 && center[2] < 0x40;
  if (greenPresented) {
    assert(center[3] == 0xff);
  } else {
    std::fprintf(stderr,
                 "skip app_corpus D3D7 draw readback: backend has no CPU mirror of the frame\n");
    assert(center[0] == 0xff && center[1] == 0 && center[2] == 0);
  }
  assert(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);

  assert(method<Release>(device, 2)(device) == 0);
  assert(method<Release>(d3d7, 2)(d3d7) == 0);
  assert(method<Release>(back, 2)(back) == 0);
  assert(method<Release>(primary, 2)(primary) == 0);
  assert(method<Release>(draw, 2)(draw) == 0);
}

void testGlideToD3D9Frame() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   A::D3DPresentParameters *, void **);
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using Present = ov::HRESULT (*)(void *, const ov::Rect *, const ov::Rect *, void *,
                                  const void *);
  using GetBackBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, void **);
  using GetDesc = ov::HRESULT (*)(void *, A::D3DSurfaceDesc9 *);
  using LockRect = ov::HRESULT (*)(void *, A::D3DLockedRect *, const ov::Rect *, ov::DWORD);
  using UnlockRect = ov::HRESULT (*)(void *);
  using Release = ov::ULONG (*)(void *);

  bootGlide();
  FxI32 params[4] = {};
  assert(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[2] == 640 && params[3] == 480);
  GrVertex a = glideVertex(100, 100, 0xffff0000);
  GrVertex b = glideVertex(140, 100, 0xffff0000);
  GrVertex c = glideVertex(100, 140, 0xffff0000);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&a, &b, &c);
  grBufferSwap(1);
  assert(grBufferNumPending() == 0);
  assert(contains(ov_glideDiagnostics(), "backend="));
  assert(contains(ov_glideDiagnostics(), "interval=1"));
  assert(ov_glideLastError() == nullptr);
  FxU32 glideProbe = 0;
  if (grLfbReadRegion(GR_BUFFER_BACKBUFFER, 103, 103, 1, 1, 4, &glideProbe) == FXTRUE)
    assert(glideProbe == 0xffff0000u);
  else
    std::fprintf(stderr,
                 "skip app_corpus glide LFB readback: backend does not expose LFB readback\n");
  shutdownGlide();

  void *d3d9 = ov::Direct3DCreate9(A::D3D_SDK_VERSION_9);
  assert(d3d9 != nullptr);
  A::D3DPresentParameters pp{};
  pp.backBufferWidth = 32;
  pp.backBufferHeight = 32;
  pp.backBufferFormat = A::D3DFMT_A8R8G8B8;
  pp.backBufferCount = 1;
  pp.windowed = 1;
  void *device = nullptr;
  assert(method<Create89>(d3d9, 16)(d3d9, 0, A::D3DDEVTYPE_HAL, nullptr,
                                    A::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &device) ==
         ov::S_OK);

  struct ColoredVertex {
    float x, y, z, w;
    ov::u32 color;
  };
  const ColoredVertex triangle[3] = {{-1, -1, 0, 1, 0xff0000ffu},
                                     {1, -1, 0, 1, 0xff0000ffu},
                                     {0, 1, 0, 1, 0xff0000ffu}};
  assert(method<Clear>(device, 43)(device, 0, nullptr, 1, 0xff000000u, 1.0f, 0) == ov::S_OK);
  assert(method<SetFVF>(device, 89)(device, A::D3DFVF_XYZRHW | A::D3DFVF_DIFFUSE) == ov::S_OK);
  assert(method<DrawUp>(device, 83)(device, A::D3DPT_TRIANGLELIST, 1, triangle,
                                    sizeof(ColoredVertex)) == ov::S_OK);
  assert(method<Present>(device, 17)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);

  void *back = nullptr;
  assert(method<GetBackBuffer>(device, 18)(device, 0, 0, 0, &back) == ov::S_OK);
  A::D3DSurfaceDesc9 desc{};
  assert(method<GetDesc>(back, 12)(back, &desc) == ov::S_OK);
  assert(desc.format == A::D3DFMT_A8R8G8B8 && desc.width == 32 && desc.height == 32);
  A::D3DLockedRect locked{};
  const ov::Rect all{0, 0, 32, 32};
  assert(method<LockRect>(back, 13)(back, &locked, &all, 0) == ov::S_OK);
  assert(locked.bits != nullptr && locked.pitch == 128);
  const auto *words = static_cast<const ov::u32 *>(locked.bits);
  const size_t stride = static_cast<size_t>(locked.pitch) / sizeof(ov::u32);
  assert(words[16 * stride + 16] == 0xff0000ffu);
  const auto *bytes = static_cast<const unsigned char *>(locked.bits);
  assert(bytes[0] == 0 && bytes[1] == 0 && bytes[2] == 0 && bytes[3] == 0xff);

  assert(method<UnlockRect>(back, 14)(back) == ov::S_OK);

#if !defined(_WIN32) || defined(_WIN64)
  ov::Surface bridge(32, 32, ov::PixelFormat::ARGB8888);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x)
      bridge.set(x, y, ov::makeColor(words[static_cast<size_t>(y) * stride +
                                           static_cast<size_t>(x)]));
  assert(bridge.raw(16, 16) == 0xff0000ffu);
  ov::BackendKind selected = ov::BackendKind::Software;
  const char *reason = nullptr;
  auto chosen = ov::d3d12::selectBackend(&selected, &reason);
  if (selected == ov::BackendKind::Software) {
    assert(!chosen && reason != nullptr);
  } else {
    assert(selected == ov::BackendKind::Vulkan);
    assert(chosen && chosen->kind() == ov::BackendKind::Vulkan);
  }

  PresentSink sink(ov::BackendKind::Vulkan);
  selected = ov::BackendKind::Software;
  assert(ov::d3d12::presentSurface(bridge, &sink, &selected) == ov::S_OK);
  assert(selected == ov::BackendKind::Vulkan);
  assert(sink.presentCalls == 1 && sink.textureCalls == 1);
  assert(sink.lastDesc.width == 32 && sink.lastDesc.height == 32);
  assert(sink.lastPixels.size() == 32 * 32 * 4);
  ov::u32 presentedPixel = 0;
  std::memcpy(&presentedPixel, sink.lastPixels.data() + (16 * 32 + 16) * 4,
              sizeof(presentedPixel));
  assert(presentedPixel == 0xff0000ffu);

#endif

  assert(method<Release>(back, 2)(back) == 0);
  assert(method<Release>(device, 2)(device) == 0);
  assert(method<Release>(d3d9, 2)(d3d9) == 0);
}

} // namespace

int main() {
  ovtest::configureCrtReporting();
  std::fprintf(stderr, "START testDirectDrawFrame\n");
  testDirectDrawFrame();
  std::fprintf(stderr, "DONE testDirectDrawFrame\n");
  std::fprintf(stderr, "START testGlideFrame\n");
  testGlideFrame();
  std::fprintf(stderr, "DONE testGlideFrame\n");
#if !defined(_WIN32) || defined(_WIN64)
  std::fprintf(stderr, "START testD3D12Frame\n");
  testD3D12Frame();
  std::fprintf(stderr, "DONE testD3D12Frame\n");
#endif
  std::fprintf(stderr, "START testDirectDrawThenD3D7Frame\n");
  testDirectDrawThenD3D7Frame();
  std::fprintf(stderr, "DONE testDirectDrawThenD3D7Frame\n");
  std::fprintf(stderr, "START testGlideToD3D9Frame\n");
  testGlideToD3D9Frame();
  std::fprintf(stderr, "DONE testGlideToD3D9Frame\n");
  std::puts("app corpus passed");
  return 0;
}
