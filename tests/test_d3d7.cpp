#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/ov.h"

#include "test_crt.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>

// Declared here because the D3D7 introspection hook is intentionally private
// to src/d3d.cpp; no factory symbols are defined in this test.
namespace ov {
namespace d3d7 {
struct BackendInfo {
  BackendKind kind = BackendKind::Software;
  bool vulkanDeviceDetected = false;
  const char *reason = nullptr;
};
BackendInfo backendInfo(void *deviceFace);
bool vulkanDriverPresent();
using BackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **, void *);
void setBackendFactoryForTests(BackendFactory factory, void *context);
} // namespace d3d7
} // namespace ov

namespace {

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

using Fn = ov::compat::Fn;

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t index) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*vtable)[index]);
}

ov::compat::Fn slot(void *face, size_t index) {
  auto **vtable = reinterpret_cast<ov::compat::Fn **>(face);
  return (*vtable)[index];
}

ov::ULONG releaseFace(void *face) {
  return method<ov::ULONG (*)(void *)>(face, 2)(face);
}

// Synthetic backend used only through the D3D7 test hook. It records that the
// selected backend actually receives state, resource, draw and present calls;
// reporting Vulkan here is a test double, not a hardware claim.
struct FakeBackend : ov::Backend {
  struct Counters {
    int initialize = 0;
    int restoreState = 0;
    int createBuffer = 0;
    int draw = 0;
    int present = 0;
  };

  explicit FakeBackend(Counters *counters) : counters_(counters) {}

  ov::BackendKind kind() const override { return ov::BackendKind::Vulkan; }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  ov::Status initialize(const ov::BackendDesc &desc) override {
    ++counters_->initialize;
    surface_.create(desc.width, desc.height, desc.format);
    return ov::Status::Ok;
  }
  ov::Status createTexture(int, int, ov::PixelFormat, const void *, ov::u64 *handle) override {
    *handle = 1;
    return ov::Status::Ok;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void *, size_t, ov::u64 *handle) override {
    ++counters_->createBuffer;
    *handle = 2;
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(ov::u64, const void *, size_t) override { return ov::Status::Ok; }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }
  ov::Status saveState(ov::BackendState *state) const override {
    *state = state_;
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &state) override {
    ++counters_->restoreState;
    state_ = state;
    return ov::Status::Ok;
  }
  ov::Status clear(const ov::Color &color, float) override {
    surface_.clear(color);
    return ov::Status::Ok;
  }
  ov::Status draw(ov::BackendPrimitive, const ov::BackendVertex *, size_t, ov::u64,
                  const ov::u32 *, size_t) override {
    ++counters_->draw;
    if (surface_.valid())
      surface_.set(surface_.width() / 2, surface_.height() / 2, ov::makeColor(0xffff0000));
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++counters_->present;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override { return &surface_; }

private:
  Counters *counters_;
  ov::BackendState state_{};
  ov::Surface surface_;
};

FakeBackend::Counters fakeCounters{};

std::unique_ptr<ov::Backend> fakeFactory(ov::BackendKind *selected, const char **reason,
                                         void *context) {
  *selected = ov::BackendKind::Vulkan;
  *reason = nullptr;
  *static_cast<FakeBackend::Counters *>(context) = FakeBackend::Counters{};
  return std::make_unique<FakeBackend>(static_cast<FakeBackend::Counters *>(context));
}

std::unique_ptr<ov::Backend> nullFactory(ov::BackendKind *selected, const char **reason, void *) {
  *selected = ov::BackendKind::Vulkan;
  *reason = "injected factory returned null";
  return nullptr;
}

static_assert(sizeof(ov::abi::D3DMatrix) == 64, "D3DMATRIX is four by four floats");
static_assert(offsetof(ov::abi::D3DLight7, diffuse) == 4, "D3DLIGHT7 diffuse offset");
static_assert(offsetof(ov::abi::D3DLight7, position) == 52, "D3DLIGHT7 position offset");
static_assert(sizeof(ov::abi::D3DLight7) == 104, "D3DLIGHT7 layout");
static_assert(sizeof(ov::abi::D3DViewport) == 24, "D3DVIEWPORT7/8 layout");
static_assert(ov::abi::D3DTS_WORLD == 256, "D3DTS_WORLD numbering");
static_assert(ov::abi::D3DPT_LINESTRIP == 3, "D3DPT_LINESTRIP numbering");

void testAbi() {
  CHECK(ov::abi::IID_IDirect3D7.data1 == 0xf5049e77u);
  CHECK(ov::abi::IID_IDirect3D7.data2 == 0x4861u);
  CHECK(ov::abi::IID_IDirect3D7.data3 == 0x11d2u);
  CHECK(ov::abi::IID_IDirect3D7.data4[0] == 0xa4 && ov::abi::IID_IDirect3D7.data4[1] == 0x07);
  CHECK(ov::IID_IDirect3DDevice7.data1 == 0xf5049e79u);
  CHECK(ov::abi::IID_IDirect3DVertexBuffer7.data1 == 0xf5049e7du);
}

void testVtables(void *d3d7, void *device7) {
  const int d3d7Arity[8] = {2, 0, 0, 2, 3, 3, 3, 0};
  for (size_t i = 0; i < 8; ++i) {
    CHECK(slot(d3d7, i) != nullptr);
    // Slot 6 (EnumZBufferFormats) is intentionally unimplemented.
    if (i == 6)
      CHECK(slot(d3d7, i) == ov::compat::stubFor(d3d7Arity[i]));
    else
      CHECK(slot(d3d7, i) != ov::compat::stubFor(d3d7Arity[i]));
  }
  CHECK(slot(d3d7, 8) == nullptr);

  const int dev7Arity[49] = {
      2, 0, 0, 1, 2, 0, 0, 1, 2, 1, 6, 2, 2, 1, 2, 1, 1, 1, 2, 2, 2, 2, 0, 1, 1, 5,
      7, 1, 1, 5, 7, 5, 7, 5, 2, 2, 3, 3, 1, 1, 1, 1, 2, 5, 2, 2, 2, 2, 3};
  for (size_t i = 0; i < 49; ++i) {
    CHECK(slot(device7, i) != nullptr);
    // Slots 24 (PreLoad) and 43 (Load) are intentionally unimplemented.
    if (i == 24 || i == 43)
      CHECK(slot(device7, i) == ov::compat::stubFor(dev7Arity[i]));
    else
      CHECK(slot(device7, i) != ov::compat::stubFor(dev7Arity[i]));
  }
  CHECK(slot(device7, 49) == nullptr);
  CHECK(slot(device7, 10) != slot(device7, 25));
  CHECK(slot(device7, 11) != slot(device7, 14));
}

int enumDevicesCalls = 0;
int enumFormatsCalls = 0;

ov::HRESULT OV_STDCALL enumDevices(char *description, char *name, void *descriptor, void *context) {
  ++enumDevicesCalls;
  CHECK(std::strcmp(description, "OpenVoodoo D3D7 software device") == 0);
  CHECK(std::strcmp(name, "Software rasterizer") == 0);
  CHECK(descriptor != nullptr);
  CHECK(context == &enumDevicesCalls);
  return ov::S_OK;
}

ov::HRESULT OV_STDCALL enumFormats(ov::abi::PixelFormat *format, void *context) {
  ++enumFormatsCalls;
  CHECK(format != nullptr && format->size == sizeof(*format));
  CHECK(format->bitCount == 32);
  CHECK(context == &enumFormatsCalls);
  return ov::S_OK;
}

void testEnumeration(void *d3d7, void *device7) {
  using EnumDevices = ov::HRESULT (*)(void *, void *, void *);
  using EnumFormats = ov::HRESULT (*)(void *, void *, void *);
  using Evict = ov::HRESULT (*)(void *);

  CHECK(method<EnumDevices>(d3d7, 3)(d3d7, reinterpret_cast<void *>(&enumDevices),
                                      &enumDevicesCalls) == ov::S_OK);
  CHECK(enumDevicesCalls == 1);
  CHECK(method<Evict>(d3d7, 7)(d3d7) == ov::E_NOTIMPL);
  CHECK(method<EnumFormats>(device7, 4)(device7, reinterpret_cast<void *>(&enumFormats),
                                        &enumFormatsCalls) == ov::S_OK);
  CHECK(enumFormatsCalls == 1);
}

void testStateBlocks(void *device7) {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using Release = ov::ULONG (*)(void *);
  using GetRenderTarget = ov::HRESULT (*)(void *, void **);
  using SetTransform = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DMatrix *);
  using SetViewport = ov::HRESULT (*)(void *, const ov::abi::D3DViewport *);
  using GetViewport = ov::HRESULT (*)(void *, ov::abi::D3DViewport *);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using SetTexture = ov::HRESULT (*)(void *, ov::DWORD, void *);
  using GetTexture = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using BeginBlock = ov::HRESULT (*)(void *);
  using EndBlock = ov::HRESULT (*)(void *, ov::DWORD *);
  using CaptureBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using ApplyBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using DeleteBlock = ov::HRESULT (*)(void *, ov::DWORD);

  void *found = nullptr;
  CHECK(method<Query>(device7, 0)(device7, ov::IID_IDirect3DDevice7, &found) == ov::S_OK);
  CHECK(found == device7);
  CHECK(method<Release>(device7, 2)(found) == 1);

  void *target = nullptr;
  CHECK(method<GetRenderTarget>(device7, 9)(device7, &target) == ov::S_OK);
  CHECK(target != nullptr);
  CHECK(method<SetTexture>(device7, 35)(device7, 0, target) == ov::S_OK);
  void *bound = nullptr;
  CHECK(method<GetTexture>(device7, 34)(device7, 0, &bound) == ov::S_OK && bound == target);
  CHECK(releaseFace(bound) == 3);
  std::fprintf(stderr, "  d3d7: query and render target\n");

  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 7) == ov::S_OK);
  ov::abi::D3DViewport viewport{10, 20, 100, 120, 0, 1};
  CHECK(method<SetViewport>(device7, 13)(device7, &viewport) == ov::S_OK);

  CHECK(method<BeginBlock>(device7, 22)(device7) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 8) == ov::S_OK);
  ov::DWORD block = 0;
  CHECK(method<EndBlock>(device7, 23)(device7, &block) == ov::S_OK && block != 0);
  std::fprintf(stderr, "  d3d7: begin/end block\n");

  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 3) == ov::S_OK);
  ov::abi::D3DViewport other{0, 0, 50, 50, 0, 1};
  CHECK(method<SetViewport>(device7, 13)(device7, &other) == ov::S_OK);
  CHECK(method<SetTexture>(device7, 35)(device7, 0, nullptr) == ov::S_OK);
  void *unbound = reinterpret_cast<void *>(1);
  CHECK(method<GetTexture>(device7, 34)(device7, 0, &unbound) == ov::S_OK);
  CHECK(unbound == nullptr);

  CHECK(method<ApplyBlock>(device7, 39)(device7, block) == ov::S_OK);
  ov::DWORD value = 0;
  CHECK(method<GetRenderState>(device7, 21)(device7, ov::abi::D3DRS_ZENABLE, &value) == ov::S_OK);
  CHECK(value == 8);
  ov::abi::D3DViewport restoredViewport{};
  CHECK(method<GetViewport>(device7, 15)(device7, &restoredViewport) == ov::S_OK);
  CHECK(restoredViewport.x == 10 && restoredViewport.y == 20 && restoredViewport.width == 100 &&
        restoredViewport.height == 120);
  bound = nullptr;
  CHECK(method<GetTexture>(device7, 34)(device7, 0, &bound) == ov::S_OK && bound == target);
  CHECK(releaseFace(bound) == 3);
  std::fprintf(stderr, "  d3d7: apply block\n");

  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 5) == ov::S_OK);
  CHECK(method<CaptureBlock>(device7, 40)(device7, block) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 9) == ov::S_OK);
  CHECK(method<ApplyBlock>(device7, 39)(device7, block) == ov::S_OK);
  CHECK(method<GetRenderState>(device7, 21)(device7, ov::abi::D3DRS_ZENABLE, &value) == ov::S_OK);
  CHECK(value == 5);
  CHECK(method<DeleteBlock>(device7, 41)(device7, block) == ov::S_OK);

  std::fprintf(stderr, "  d3d7: capture/delete block\n");
  // Leave the device with identity transforms and a full viewport for the pixel test.
  ov::abi::D3DMatrix identity{};
  for (int i = 0; i < 4; ++i)
    identity.m[i][i] = 1;
  CHECK(method<SetTransform>(device7, 11)(device7, ov::abi::D3DTS_WORLD, &identity) == ov::S_OK);
  ov::abi::D3DViewport full{0, 0, 640, 480, 0, 1};
  CHECK(method<SetViewport>(device7, 13)(device7, &full) == ov::S_OK);
  CHECK(method<SetTexture>(device7, 35)(device7, 0, nullptr) == ov::S_OK);
  CHECK(releaseFace(target) == 1);
}

void testDrawPixels(void *device7) {
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using GetRenderTarget = ov::HRESULT (*)(void *, void **);
  using GetDesc = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, ov::abi::SurfaceDesc2 *, ov::u32, void *);
  using Unlock = ov::HRESULT (*)(void *);
  using EndScene = ov::HRESULT (*)(void *);
  using DrawStrided = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD,
                                      const ov::abi::D3DDrawPrimitiveStridedData *, ov::DWORD,
                                      ov::DWORD);

  CHECK(method<Clear>(device7, 10)(device7, 0, nullptr, 3, 0xff000000, 1.0f, 0) == ov::S_OK);

  float positions[12] = {-1, -1, 0, 1, 1, -1, 0, 1, 0, 1, 0, 1};
  ov::u32 colors[3] = {0xffff0000, 0xffff0000, 0xffff0000};
  ov::abi::D3DDrawPrimitiveStridedData data{};
  data.position = {positions, 16};
  data.diffuse = {colors, 4};
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZRHW | ov::abi::D3DFVF_DIFFUSE;
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3, 0) ==
        ov::S_OK);
  // Only the software path mirrors the presented frame into CPU-readable pixels.
  CHECK(method<EndScene>(device7, 6)(device7) == ov::S_OK);

  void *target = nullptr;
  CHECK(method<GetRenderTarget>(device7, 9)(device7, &target) == ov::S_OK);
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  CHECK(method<GetDesc>(target, 22)(target, &desc) == ov::S_OK);
  CHECK(desc.width == 640 && desc.height == 480);
  CHECK(method<Lock>(target, 25)(target, nullptr, &desc, 0, nullptr) == ov::S_OK);
  const ov::BackendKind selected = ov::d3d7::backendInfo(device7).kind;
  if (selected == ov::BackendKind::Software) {
    const ov::u8 *center = static_cast<const ov::u8 *>(desc.surface) +
                           static_cast<size_t>(240) * static_cast<size_t>(desc.pitch) + 320 * 4;
    CHECK(center[2] > 0x80); // ARGB8888 is stored little endian: B,G,R,A.
    CHECK(center[1] < 0x40 && center[0] < 0x40);
  } else {
    CHECK(selected == ov::BackendKind::Vulkan);
    std::fprintf(stderr, "skip d3d7 CPU mirror pixel checks: Vulkan backend has no CPU "
                         "front-surface readback\n");
  }
  CHECK(method<Unlock>(target, 26)(target) == ov::S_OK);
  CHECK(releaseFace(target) == 1);
}

void testBackendSelection(void *device7) {
  const ov::d3d7::BackendInfo info = ov::d3d7::backendInfo(device7);
  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  std::unique_ptr<ov::Backend> backend = ov::createBestBackend(&selected, &reason);
  CHECK(backend != nullptr);
  CHECK(backend->available());
  CHECK(info.kind == selected);
  CHECK(info.kind == backend->kind());
  if (selected == ov::BackendKind::Software)
    CHECK(reason != nullptr && info.reason != nullptr); // truthful ICD-less fallback
  CHECK(!ov::d3d7::vulkanDriverPresent() || selected != ov::BackendKind::Software ||
        reason != nullptr);
  CHECK(!info.vulkanDeviceDetected || info.kind != ov::BackendKind::Software ||
        info.reason != nullptr);
}

void testInjectedBackend() {
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Ref = ov::ULONG (*)(void *);
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using EndScene = ov::HRESULT (*)(void *);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, ov::abi::SurfaceDesc2 *, ov::u32, void *);
  using Unlock = ov::HRESULT (*)(void *);
  using GetRenderTarget = ov::HRESULT (*)(void *, void **);
  using DrawStrided = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD,
                                      const ov::abi::D3DDrawPrimitiveStridedData *, ov::DWORD,
                                      ov::DWORD);

  ov::d3d7::setBackendFactoryForTests(&fakeFactory, &fakeCounters);
  void *d3d = ov::Direct3DCreate7(0);
  void *device = nullptr;
  CHECK(method<Create7>(d3d, 4)(d3d, nullptr, nullptr, &device) == ov::S_OK);
  const ov::d3d7::BackendInfo info = ov::d3d7::backendInfo(device);
  CHECK(info.kind == ov::BackendKind::Vulkan); // synthetic test double, not a hardware claim
  CHECK(fakeCounters.initialize == 1);
  CHECK(fakeCounters.restoreState > 0);

  float positions[12] = {-1, -1, 0, 1, 1, -1, 0, 1, 0, 1, 0, 1};
  ov::abi::D3DDrawPrimitiveStridedData data{};
  data.position = {positions, 16};
  CHECK(method<Clear>(device, 10)(device, 0, nullptr, 3, 0xff000000, 1.0f, 0) == ov::S_OK);
  CHECK(method<DrawStrided>(device, 29)(device, ov::abi::D3DPT_TRIANGLELIST,
                                        ov::abi::D3DFVF_XYZRHW, &data, 3, 0) == ov::S_OK);
  CHECK(fakeCounters.draw == 1);
  CHECK(method<EndScene>(device, 6)(device) == ov::S_OK);
  CHECK(fakeCounters.present == 1);

  void *target = nullptr;
  CHECK(method<GetRenderTarget>(device, 9)(device, &target) == ov::S_OK);
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  CHECK(method<Lock>(target, 25)(target, nullptr, &desc, 0, nullptr) == ov::S_OK);
  const ov::u8 *center = static_cast<const ov::u8 *>(desc.surface) +
                         static_cast<size_t>(240) * static_cast<size_t>(desc.pitch) + 320 * 4;
  CHECK(center[2] > 0x80); // Present copied the selected backend's CPU mirror.
  CHECK(method<Unlock>(target, 26)(target) == ov::S_OK);
  CHECK(releaseFace(target) == 1);
  CHECK(method<Ref>(device, 2)(device) == 0);
  CHECK(method<Ref>(d3d, 2)(d3d) == 0);

  // A null factory must fall back to the local software backend with a reason.
  ov::d3d7::setBackendFactoryForTests(&nullFactory, nullptr);
  void *fallbackD3d = ov::Direct3DCreate7(0);
  void *fallbackDevice = nullptr;
  CHECK(method<Create7>(fallbackD3d, 4)(fallbackD3d, nullptr, nullptr, &fallbackDevice) == ov::S_OK);
  const ov::d3d7::BackendInfo fallbackInfo = ov::d3d7::backendInfo(fallbackDevice);
  CHECK(fallbackInfo.kind == ov::BackendKind::Software);
  CHECK(fallbackInfo.reason != nullptr);
  CHECK(method<Ref>(fallbackDevice, 2)(fallbackDevice) == 0);
  CHECK(method<Ref>(fallbackD3d, 2)(fallbackD3d) == 0);
  ov::d3d7::setBackendFactoryForTests(nullptr, nullptr);
}

} // namespace

int main() {
  ovtest::configureCrtReporting();
  std::fprintf(stderr, "START testAbi()\n");
  testAbi();
  std::fprintf(stderr, "DONE testAbi()\n");
  void *d3d7 = ov::Direct3DCreate7(0);
  CHECK(d3d7 != nullptr);
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Ref = ov::ULONG (*)(void *);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);
  CHECK(device7 != nullptr);

  std::fprintf(stderr, "START testVtables(d\n");
  testVtables(d3d7, device7);
  std::fprintf(stderr, "DONE testVtables(d\n");
  std::fprintf(stderr, "START testEnumeration(d\n");
  testEnumeration(d3d7, device7);
  std::fprintf(stderr, "DONE testEnumeration(d\n");
  std::fprintf(stderr, "START testStateBlocks(d\n");
  testStateBlocks(device7);
  std::fprintf(stderr, "DONE testStateBlocks(d\n");
  std::fprintf(stderr, "START testDrawPixels(d\n");
  testDrawPixels(device7);
  std::fprintf(stderr, "DONE testDrawPixels(d\n");
  std::fprintf(stderr, "START testBackendSelection(d\n");
  testBackendSelection(device7);
  std::fprintf(stderr, "DONE testBackendSelection(d\n");
  std::fprintf(stderr, "START testInjectedBackend()\n");
  testInjectedBackend();
  std::fprintf(stderr, "DONE testInjectedBackend()\n");

  CHECK(method<Ref>(device7, 2)(device7) == 0);
  CHECK(method<Ref>(d3d7, 2)(d3d7) == 0);
  if (failures) {
    std::fprintf(stderr, "d3d7: %d check(s) failed\n", failures);
    return 1;
  }
  std::puts("d3d7: all checks passed");
  return 0;
}
