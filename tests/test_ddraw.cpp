#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/win32_abi.h"
#include "ov/surface.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ddrawtest {

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

enum class FactoryMode { Hardware, Software, RealFallback };

FactoryMode mode = FactoryMode::Hardware;

struct Stats {
  int injectedCalls = 0;
  int initialize = 0;
  int createTexture = 0;
  int updateTexture = 0;
  int createBuffer = 0;
  int updateBuffer = 0;
  int destroyResource = 0;
  int saveState = 0;
  int restoreState = 0;
  int clear = 0;
  int draw = 0;
  int present = 0;
};

Stats stats;

void reset() {
  mode = FactoryMode::Hardware;
  stats = Stats{};
}

struct Texture {
  ov::Surface surface;
  ov::PixelFormat format = ov::PixelFormat::ARGB8888;
};

class TrackingBackend final : public ov::Backend {
public:
  TrackingBackend(ov::BackendKind kind, bool fail = false) : kind_(kind), fail_(fail) {}

  ov::BackendKind kind() const override { return kind_; }

  ov::Status initialize(const ov::BackendDesc &desc) override {
    ++stats.initialize;
    if (fail_)
      return ov::Status::Unsupported;
    if (desc.width <= 0 || desc.height <= 0)
      return ov::Status::InvalidArgument;
    front_.create(desc.width, desc.height, desc.format);
    initialized_ = true;
    return ov::Status::Ok;
  }

  bool available() const override { return initialized_ && !fail_; }

  const char *unavailableReason() const override { return "mock backend unavailable"; }

  ov::Status createTexture(int width, int height, ov::PixelFormat format, const void *data,
                           ov::u64 *handle) override {
    ++stats.createTexture;
    if (!initialized_ || !handle || width <= 0 || height <= 0)
      return ov::Status::InvalidArgument;
    Texture texture;
    texture.format = format;
    texture.surface.create(width, height, format);
    if (data)
      std::memcpy(texture.surface.pixels(), data,
                  static_cast<size_t>(width) * static_cast<size_t>(height) *
                      ov::bytesPerPixel(format));
    const ov::u64 id = next_++;
    textures_[id] = std::move(texture);
    *handle = id;
    return ov::Status::Ok;
  }

  ov::Status updateTexture(ov::u64 handle, int width, int height, const void *data) override {
    ++stats.updateTexture;
    auto it = textures_.find(handle);
    if (it == textures_.end() || !data)
      return ov::Status::InvalidArgument;
    const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height) *
                         ov::bytesPerPixel(it->second.format);
    std::memcpy(it->second.surface.pixels(), data, bytes);
    return ov::Status::Ok;
  }

  ov::Status createBuffer(const void *data, size_t bytes, ov::u64 *handle) override {
    ++stats.createBuffer;
    if (!handle)
      return ov::Status::InvalidArgument;
    const ov::u64 id = next_++;
    buffers_[id].assign(static_cast<const unsigned char *>(data),
                        static_cast<const unsigned char *>(data) + bytes);
    *handle = id;
    return ov::Status::Ok;
  }

  ov::Status updateBuffer(ov::u64 handle, const void *data, size_t bytes) override {
    ++stats.updateBuffer;
    auto it = buffers_.find(handle);
    if (it == buffers_.end())
      return ov::Status::InvalidArgument;
    it->second.assign(static_cast<const unsigned char *>(data),
                      static_cast<const unsigned char *>(data) + bytes);
    return ov::Status::Ok;
  }

  ov::Status destroyResource(ov::u64 handle) override {
    ++stats.destroyResource;
    textures_.erase(handle);
    buffers_.erase(handle);
    return ov::Status::Ok;
  }

  ov::Status saveState(ov::BackendState *state) const override {
    ++stats.saveState;
    if (!state)
      return ov::Status::InvalidArgument;
    *state = ov::BackendState{};
    return ov::Status::Ok;
  }

  ov::Status restoreState(const ov::BackendState &) override {
    ++stats.restoreState;
    return ov::Status::Ok;
  }

  ov::Status clear(const ov::Color &color, float depth) override {
    ++stats.clear;
    front_.clear(color);
    (void)depth;
    return ov::Status::Ok;
  }

  ov::Status draw(ov::BackendPrimitive, const ov::BackendVertex *vertices, size_t count,
                  ov::u64, const ov::u32 *, size_t) override {
    ++stats.draw;
    if (count == 0 || (!vertices && count != 4))
      return ov::Status::InvalidArgument;
    return ov::Status::Ok;
  }

  ov::Status present() override {
    ++stats.present;
    return ov::Status::Ok;
  }

  ov::Surface *frontSurface() override { return initialized_ ? &front_ : nullptr; }

private:
  ov::BackendKind kind_;
  bool fail_ = false;
  bool initialized_ = false;
  ov::u64 next_ = 1;
  ov::Surface front_;
  std::map<ov::u64, Texture> textures_;
  std::map<ov::u64, std::vector<unsigned char>> buffers_;
};

} // namespace ddrawtest

#define CHECK(expr) ddrawtest::check(static_cast<bool>(expr), #expr, __LINE__)

namespace ov {
namespace ddraw {

using InjectedBackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **);
void setInjectedBackendForTests(InjectedBackendFactory factory);

} // namespace ddraw
} // namespace ov

namespace ddrawtest {

std::unique_ptr<ov::Backend> injectedBackend(ov::BackendKind *selected, const char **reason) {
  ++stats.injectedCalls;
  if (mode == FactoryMode::Hardware) {
    if (selected)
      *selected = ov::BackendKind::Vulkan;
    if (reason)
      *reason = nullptr;
    return std::make_unique<TrackingBackend>(ov::BackendKind::Vulkan);
  }
  if (mode == FactoryMode::Software) {
    if (selected)
      *selected = ov::BackendKind::Software;
    if (reason)
      *reason = "injected software mirror";
    return std::make_unique<TrackingBackend>(ov::BackendKind::Software);
  }
  return nullptr;
}

} // namespace ddrawtest

namespace {

using Fn = ov::compat::Fn;

// SDK DDSURFACEDESC/DDSURFACEDESC2 sizes; the 32-bit variant has a 4-byte pointer.
static_assert(sizeof(ov::abi::SurfaceDesc) == (sizeof(void *) == 8 ? 120u : 108u),
              "DDSURFACEDESC size");
static_assert(sizeof(ov::abi::SurfaceDesc2) == (sizeof(void *) == 8 ? 136u : 124u),
              "DDSURFACEDESC2 size");
static_assert(ov::abi::DDSCL_NORMAL == 0x00000008u, "DDSCL_NORMAL");
static_assert(ov::abi::DDSCL_EXCLUSIVE == 0x00000010u, "DDSCL_EXCLUSIVE");
static_assert(ov::abi::DDSCL_FULLSCREEN == 0x00000001u, "DDSCL_FULLSCREEN");
static_assert(ov::abi::DDEDM_REFRESHRATES == 0x00000001u, "DDEDM_REFRESHRATES");
static_assert(ov::abi::DDWAITVB_BLOCKBEGIN == 0x00000001u, "DDWAITVB_BLOCKBEGIN");
static_assert(ov::abi::DDWAITVB_BLOCKBEGINEVENT == 0x00000002u, "DDWAITVB_BLOCKBEGINEVENT");
static_assert(ov::abi::DDWAITVB_BLOCKEND == 0x00000004u, "DDWAITVB_BLOCKEND");

using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
using Release = ov::ULONG (*)(void *);
using CreateSurface = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *, void **, void *);
using EnumSurfaces = ov::HRESULT (*)(void *, ov::u32, ov::abi::SurfaceDesc2 *, void *,
                                     ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc2 *, void *));
using EnumModes = ov::HRESULT (*)(void *, ov::u32, ov::abi::SurfaceDesc2 *, void *,
                                  ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc2 *, void *));
using GetSurfaceFromDC = ov::HRESULT (*)(void *, void *, void **);
using GetCaps = ov::HRESULT (*)(void *, void *, void *);
using DeviceId = ov::HRESULT (*)(void *, ov::abi::DeviceIdentifier2 *, ov::u32);
using Lock = ov::HRESULT (*)(void *, ov::Rect *, ov::abi::SurfaceDesc2 *, ov::u32, void *);
using Unlock = ov::HRESULT (*)(void *, ov::Rect *);
using Blt = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, ov::abi::BltFx *);
using BltFast = ov::HRESULT (*)(void *, ov::u32, ov::u32, void *, ov::Rect *, ov::u32);
using Flip = ov::HRESULT (*)(void *, void *, ov::u32);
using Duplicate = ov::HRESULT (*)(void *, void *, void **);
using GetAttached = ov::HRESULT (*)(void *, ov::abi::Caps2 *, void **);
using GetDesc = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *);
using SetColorKey = ov::HRESULT (*)(void *, ov::u32, ov::abi::ColorKey *);
using SetOverlayPosition = ov::HRESULT (*)(void *, ov::abi::LONG, ov::abi::LONG);
using UpdateOverlay = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, void *);
using UpdateOverlayDisplay = ov::HRESULT (*)(void *, ov::u32);
using UpdateOverlayZOrder = ov::HRESULT (*)(void *, ov::u32, void *);
using GetDC = ov::HRESULT (*)(void *, void **);
using ReleaseDC = ov::HRESULT (*)(void *, void *);
using GetClipper = ov::HRESULT (*)(void *, void **);
using SetClipper = ov::HRESULT (*)(void *, void *);
using GetPalette = ov::HRESULT (*)(void *, void **);
using SetPalette = ov::HRESULT (*)(void *, void *);
using PaletteEntries = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::abi::PaletteEntry *);
using GetColorKey = ov::HRESULT (*)(void *, ov::u32, ov::abi::ColorKey *);
using GetCaps3 = ov::HRESULT (*)(void *, ov::abi::Caps3 *, ov::abi::Caps3 *);
using GetVidMem = ov::HRESULT (*)(void *, void *, ov::u32 *, ov::u32 *);
using SurfaceCapsCall = ov::HRESULT (*)(void *, ov::abi::Caps2 *);
using StatusCall = ov::HRESULT (*)(void *, ov::u32);
using GetDDInterface = ov::HRESULT (*)(void *, void **);
using PageCall = ov::HRESULT (*)(void *, ov::u32);
using AddAttached = ov::HRESULT (*)(void *, void *);
using DeleteAttached = ov::HRESULT (*)(void *, ov::u32, void *);
using EnumAttached = ov::HRESULT (*)(void *, void *,
                                     ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc2 *, void *));
using OverlayZOrders = ov::HRESULT (*)(void *, ov::u32, void *,
                                          ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc2 *,
                                                                    void *));
using CreatePalette = ov::HRESULT (*)(void *, ov::u32, ov::abi::PaletteEntry *, void **, void *);
using ClipperSetHWnd = ov::HRESULT (*)(void *, ov::u32, void *);
using ClipperGetHWnd = ov::HRESULT (*)(void *, void **);
using GetPriority = ov::HRESULT (*)(void *, ov::u32 *);
using SetPriority = ov::HRESULT (*)(void *, ov::u32);
using NoArgs = ov::HRESULT (*)(void *);
using U32Out = ov::HRESULT (*)(void *, ov::u32 *);
using GetObject = ov::HRESULT (*)(void *, void **);
using BoolOut = ov::HRESULT (*)(void *, ov::BOOL *);
using Initialize1 = ov::HRESULT (*)(void *, ov::Guid *);
using SetCooperativeLevel = ov::HRESULT (*)(void *, void *, ov::u32);
using SetDisplayMode5 = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::u32, ov::u32);
using GetMode1 = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc *);
using EnumModes1 = ov::HRESULT (*)(void *, ov::u32, ov::abi::SurfaceDesc *, void *,
                                   ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc *, void *));
using WaitForVerticalBlank = ov::HRESULT (*)(void *, ov::u32, void *);

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t index) {
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*reinterpret_cast<Fn **>(face))[index]);
}

Fn *tableOf(void *face) { return *reinterpret_cast<Fn **>(face); }

template <size_t N>
void checkVtbl(void *face, const int (&arity)[N], std::initializer_list<size_t> implemented,
               const char *label) {
  Fn *table = tableOf(face);
  for (size_t i = 0; i < N; ++i) {
    const bool stub = table[i] == ov::compat::stubFor(arity[i]);
    const bool expected = std::find(implemented.begin(), implemented.end(), i) != implemented.end();
    if (stub == expected) {
      std::fprintf(stderr, "FAIL %s slot %zu: stub=%d implemented=%d\n", label, i, stub, expected);
      ++ddrawtest::failures;
    }
  }
}

constexpr ov::u32 DDENUMSURFACES_MATCH = 0x00000002;
constexpr ov::u32 DDENUMSURFACES_DOESEXIST = 0x00000010;
constexpr ov::u32 DDGBS_CANBLT = 0x00000001;
constexpr ov::u32 DDGFS_CANFLIP = 0x00000001;
constexpr ov::u32 DDSCAPS_OVERLAY = 0x00000080;
constexpr ov::HRESULT DDERR_NOTLOCKED = static_cast<ov::HRESULT>(0x88760248u);
constexpr ov::HRESULT DDERR_SURFACEBUSY = static_cast<ov::HRESULT>(0x88760249u);
const ov::Guid unsupportedIid = {0xdeadbeef, 0x1111, 0x2222,
                                 {0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa}};

const ov::Guid surface1Iid = {0x6c14db81, 0xa733, 0x11ce,
                              {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
const ov::Guid surface2Iid = {0x57805885, 0x6eec, 0x11cf,
                              {0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27}};
const ov::Guid surface3Iid = {0xda044e00, 0x69b2, 0x11d0,
                              {0xa1, 0xd5, 0x00, 0xaa, 0x00, 0xb8, 0xdf, 0xbb}};
const ov::Guid surface4Iid = {0x0b2b8630, 0xad35, 0x11d0,
                              {0x8e, 0xa6, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
const ov::Guid surface7Iid = {0x06675a80, 0x3b9b, 0x11d2,
                              {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
const ov::Guid paletteIid = {0x6c14db84, 0xa733, 0x11ce,
                             {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};
const ov::Guid clipperIid = {0x6c14db85, 0xa733, 0x11ce,
                             {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60}};

void *createSurface(void *draw, int width, int height, ov::u32 caps, bool backBuffer = false) {
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  desc.flags = ov::abi::DDSD_CAPS | ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT |
               ov::abi::DDSD_PIXELFORMAT;
  desc.width = static_cast<ov::u32>(width);
  desc.height = static_cast<ov::u32>(height);
  desc.caps.caps = caps;
  desc.pixelFormat.size = sizeof(desc.pixelFormat);
  desc.pixelFormat.flags = ov::abi::DDPF_RGB;
  desc.pixelFormat.bitCount = 32;
  desc.pixelFormat.rMask = 0x00ff0000;
  desc.pixelFormat.gMask = 0x0000ff00;
  desc.pixelFormat.bMask = 0x000000ff;
  if (backBuffer) {
    desc.flags |= ov::abi::DDSD_BACKBUFFERCOUNT;
    desc.backBufferCount = 1;
    desc.caps.caps |= ov::abi::DDSCAPS_COMPLEX | ov::abi::DDSCAPS_FLIP;
  }
  void *surface = nullptr;
  CHECK(method<CreateSurface>(draw, 6)(draw, &desc, &surface, nullptr) == ov::S_OK);
  return surface;
}

ov::u32 readPixel(void *surface, int x, int y) {
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &desc, 0, nullptr) == ov::S_OK);
  const ov::u32 *pixels = static_cast<const ov::u32 *>(desc.surface);
  const ov::u32 value = pixels[static_cast<size_t>(y) * desc.pitch / 4 + x];
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);
  return value;
}

void writePixel(void *surface, int x, int y, ov::u32 value) {
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &desc, 0, nullptr) == ov::S_OK);
  ov::u32 *pixels = static_cast<ov::u32 *>(desc.surface);
  pixels[static_cast<size_t>(y) * desc.pitch / 4 + x] = value;
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);
}

void fillSurface(void *surface, int width, int height, ov::u32 value) {
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &desc, 0, nullptr) == ov::S_OK);
  for (int y = 0; y < height; ++y) {
    auto *row = reinterpret_cast<ov::u32 *>(static_cast<unsigned char *>(desc.surface) +
                                            static_cast<size_t>(y) * desc.pitch);
    for (int x = 0; x < width; ++x)
      row[x] = value;
  }
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);
}

struct EnumContext {
  int count = 0;
  bool primary = false;
};

ov::HRESULT OV_STDCALL countSurfaces(ov::abi::SurfaceDesc2 *desc, void *context) {
  auto *state = static_cast<EnumContext *>(context);
  ++state->count;
  if (desc->caps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE)
    state->primary = true;
  return ov::S_OK;
}

ov::HRESULT OV_STDCALL countModes(ov::abi::SurfaceDesc2 *, void *context) {
  ++*static_cast<int *>(context);
  return ov::S_OK;
}

struct ModeRecord {
  ov::u32 size = 0;
  ov::u32 width = 0;
  ov::u32 height = 0;
  ov::u32 pitch = 0;
  ov::u32 refreshRate = 0;
  ov::u32 bitCount = 0;
  bool refresh = false;
};

struct ModeEnumContext {
  std::vector<ModeRecord> modes;
  int stopAfter = 0;
};

ov::HRESULT OV_STDCALL collectModes(ov::abi::SurfaceDesc2 *desc, void *context) {
  auto *state = static_cast<ModeEnumContext *>(context);
  state->modes.push_back({desc->size, desc->width, desc->height,
                          static_cast<ov::u32>(desc->pitch), desc->refreshRate,
                          desc->pixelFormat.bitCount,
                          (desc->flags & ov::abi::DDSD_REFRESHRATE) != 0});
  return state->stopAfter && static_cast<int>(state->modes.size()) >= state->stopAfter
             ? ov::S_FALSE
             : ov::S_OK;
}

struct ModeEnum1Context {
  std::vector<ov::abi::SurfaceDesc> modes;
  int stopAfter = 0;
};

ov::HRESULT OV_STDCALL collectModes1(ov::abi::SurfaceDesc *desc, void *context) {
  auto *state = static_cast<ModeEnum1Context *>(context);
  state->modes.push_back(*desc);
  return state->stopAfter && static_cast<int>(state->modes.size()) >= state->stopAfter
             ? ov::S_FALSE
             : ov::S_OK;
}

void testDirectDraw1Iid() {
  CHECK(ov::IID_IDirectDraw.data1 == 0x6c14db80u);
  CHECK(ov::IID_IDirectDraw.data2 == 0xa733u);
  CHECK(ov::IID_IDirectDraw.data3 == 0x11ceu);
  CHECK(ov::IID_IDirectDraw.data4[0] == 0xa5u);
  CHECK(ov::IID_IDirectDraw.data4[1] == 0x21u);
  CHECK(ov::IID_IDirectDraw.data4[2] == 0x00u);
  CHECK(ov::IID_IDirectDraw.data4[3] == 0x20u);
  CHECK(ov::IID_IDirectDraw.data4[4] == 0xafu);
  CHECK(ov::IID_IDirectDraw.data4[5] == 0x0bu);
  CHECK(ov::IID_IDirectDraw.data4[6] == 0xe5u);
  CHECK(ov::IID_IDirectDraw.data4[7] == 0x60u);
  CHECK(ov::IID_IDirectDraw == ov::abi::IID_IDirectDraw1);
  CHECK(!(ov::IID_IDirectDraw == ov::abi::IID_IDirectDraw4));

  void *draw = nullptr;
  CHECK(ov::DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw, nullptr) == ov::S_OK);
  void *same = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::IID_IDirectDraw, &same) == ov::S_OK);
  CHECK(same == draw);
  CHECK(method<Release>(same, 2)(same) == 1);
  same = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &same) == ov::S_OK);
  CHECK(same == draw);
  CHECK(method<Release>(same, 2)(same) == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testVtables() {
  const int draw1Arity[23] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 3, 2};
  const int draw2Arity[24] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 5, 2, 3};
  const int draw3Arity[25] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2,
                              1, 2, 1, 1, 1, 1, 1, 0, 2, 5, 2, 3, 2};
  const int draw4Arity[28] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2,
                              1, 1, 1, 1, 1, 0, 2, 5, 2, 3, 2, 0, 0, 2};
  const int draw7Arity[30] = {2, 0, 0, 0, 3, 4, 3, 2, 4, 4, 0, 2, 1, 2, 1,
                              1, 1, 1, 1, 0, 2, 5, 2, 3, 2, 0, 0, 2, 3, 2};
  const int surfaceArity[49] = {
      2, 0, 0, 1, 1, 5, 3, 5, 2, 2, 3, 2, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 2, 0, 4,
      1, 0, 1, 2, 2, 1, 1, 5, 1, 2, 1, 1, 1, 2, 4, 3, 1, 1, 0, 1, 1, 1, 1};

  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *draw1 = nullptr;
  void *draw2 = nullptr;
  void *draw3 = nullptr;
  void *draw4 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &draw1) == ov::S_OK);
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw2, &draw2) == ov::S_OK);
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw3, &draw3) == ov::S_OK);
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw4, &draw4) == ov::S_OK);

  checkVtbl(draw1, draw1Arity, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                17, 18, 19, 20, 21, 22},
            "draw1");
  checkVtbl(draw2, draw2Arity, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                17, 18, 19, 20, 21, 22, 23},
            "draw2");
  checkVtbl(draw3, draw3Arity, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                17, 18, 19, 20, 21, 22, 23, 24},
            "draw3");
  checkVtbl(draw4, draw4Arity, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27},
            "draw4");
  checkVtbl(draw, draw7Arity, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                               17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27},
            "draw7");

  void *surface = createSurface(draw, 8, 8, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  checkVtbl(surface, surfaceArity,
            {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
             24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 40, 41, 45, 46},
            "surface7");

  for (const ov::Guid &iid : {surface1Iid, surface2Iid, surface3Iid, surface4Iid, surface7Iid}) {
    void *other = nullptr;
    CHECK(method<Query>(surface, 0)(surface, iid, &other) == ov::S_OK);
    CHECK(other == surface);
    CHECK(method<Release>(other, 2)(other) == 1);
  }

  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(draw4, 2)(draw4) == 4);
  CHECK(method<Release>(draw3, 2)(draw3) == 3);
  CHECK(method<Release>(draw2, 2)(draw2) == 2);
  CHECK(method<Release>(draw1, 2)(draw1) == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testBackendSelection() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  CHECK(ddrawtest::stats.injectedCalls == 1);
  CHECK(ddrawtest::stats.initialize == 1);
  CHECK(ddrawtest::stats.createBuffer == 1);

  ov::abi::Caps caps{};
  caps.size = sizeof(caps);
  ov::abi::Caps hel{};
  hel.size = sizeof(hel);
  CHECK(method<GetCaps>(draw, 11)(draw, &caps, &hel) == ov::S_OK);
  ov::abi::DeviceIdentifier2 id{};
  CHECK(method<DeviceId>(draw, 27)(draw, &id, 0) == ov::S_OK);
  CHECK(std::strcmp(id.driver, "opencode-ddraw") == 0);
  CHECK(std::strstr(id.description, "Vulkan") != nullptr);
  CHECK(std::strstr(id.description, "accelerated") != nullptr);

  void *surface = createSurface(draw, 16, 16, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  CHECK(ddrawtest::stats.createTexture == 1);
  writePixel(surface, 0, 0, 0xffabcdef);
  CHECK(ddrawtest::stats.updateTexture == 1);
  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(ddrawtest::stats.destroyResource == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
  CHECK(ddrawtest::stats.destroyResource == 2);

  ddrawtest::reset();
  ddrawtest::mode = ddrawtest::FactoryMode::Software;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  CHECK(ddrawtest::stats.injectedCalls == 1);
  CHECK(ddrawtest::stats.initialize == 1);
  CHECK(ddrawtest::stats.createBuffer == 1);
  CHECK(method<DeviceId>(draw, 27)(draw, &id, 0) == ov::S_OK);
  CHECK(std::strstr(id.description, "Software") != nullptr);
  CHECK(std::strstr(id.description, "software mirror") != nullptr);
  surface = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  writePixel(surface, 1, 1, 0xff112233);
  CHECK(readPixel(surface, 1, 1) == 0xff112233);
  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);

  ddrawtest::reset();
  ddrawtest::mode = ddrawtest::FactoryMode::RealFallback;
  ov::BackendKind expectedKind = ov::BackendKind::Software;
  auto probe = ov::createBestBackend(&expectedKind, nullptr);
  CHECK(probe != nullptr);
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  CHECK(ddrawtest::stats.injectedCalls == 1);
  CHECK(method<DeviceId>(draw, 27)(draw, &id, 0) == ov::S_OK);
  CHECK(std::strcmp(id.driver, "opencode-ddraw") == 0);
  CHECK(std::strstr(id.description, ov::backendKindName(expectedKind)) != nullptr);
  if (expectedKind == ov::BackendKind::Software)
    CHECK(std::strstr(id.description, "software mirror") != nullptr);
  else
    CHECK(std::strstr(id.description, "accelerated") != nullptr);
  surface = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  writePixel(surface, 1, 1, 0xff112233);
  CHECK(readPixel(surface, 1, 1) == 0xff112233);
  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testSurfaceBehavior() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *primary = createSurface(draw, 32, 32, ov::abi::DDSCAPS_PRIMARYSURFACE, true);
  void *back = nullptr;
  ov::abi::Caps2 backCaps{};
  backCaps.caps = ov::abi::DDSCAPS_BACKBUFFER;
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);
  CHECK(back != nullptr);

  const int presentBefore = ddrawtest::stats.present;
  ov::abi::BltFx fx{};
  fx.value[20] = 0xff101010;
  ov::Rect fill{0, 0, 32, 32};
  CHECK(method<Blt>(primary, 5)(primary, &fill, nullptr, nullptr, ov::abi::DDBLT_COLORFILL, &fx) ==
        ov::S_OK);
  CHECK(ddrawtest::stats.present > presentBefore);
  CHECK(readPixel(primary, 0, 0) == 0xff101010);

  void *src = createSurface(draw, 8, 8, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  writePixel(src, 0, 0, 0xff000000);
  writePixel(src, 1, 1, 0xffff0000);
  ov::abi::ColorKey key{0xff000000, 0xff000000};
  CHECK(method<SetColorKey>(src, 29)(src, ov::abi::DDCKEY_SRCBLT, &key) == ov::S_OK);
  ov::Rect srcRect{0, 0, 2, 2};
  CHECK(method<BltFast>(primary, 7)(primary, 8, 8, src, &srcRect,
                                    ov::abi::DDBLTFAST_SRCCOLORKEY) == ov::S_OK);
  CHECK(readPixel(primary, 8, 8) == 0xff101010);
  CHECK(readPixel(primary, 9, 9) == 0xffff0000);

  void *duplicate = nullptr;
  CHECK(method<Duplicate>(draw, 7)(draw, src, &duplicate) == ov::S_OK);
  ov::abi::SurfaceDesc2 described{};
  described.size = sizeof(described);
  CHECK(method<GetDesc>(duplicate, 22)(duplicate, &described) == ov::S_OK);
  CHECK(described.width == 8 && described.height == 8);
  CHECK(readPixel(duplicate, 1, 1) == 0xffff0000);
  CHECK(method<Release>(duplicate, 2)(duplicate) == 0);

  EnumContext surfaces{};
  ov::abi::SurfaceDesc2 filter{};
  filter.caps.caps = ov::abi::DDSCAPS_PRIMARYSURFACE;
  CHECK(method<EnumSurfaces>(draw, 9)(draw, DDENUMSURFACES_MATCH | DDENUMSURFACES_DOESEXIST,
                                      &filter, &surfaces, countSurfaces) == ov::S_OK);
  CHECK(surfaces.count >= 1 && surfaces.primary);

  int modes = 0;
  ov::abi::SurfaceDesc2 modeFilter{};
  modeFilter.size = sizeof(modeFilter);
  modeFilter.flags = ov::abi::DDSD_WIDTH;
  modeFilter.width = 640;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, &modeFilter, &modes, countModes) == ov::S_OK);
  CHECK(modes == 1);
  modeFilter.width = 999;
  modes = 0;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, &modeFilter, &modes, countModes) == ov::S_OK);
  CHECK(modes == 0);

  void *dc = nullptr;
  CHECK(method<GetDC>(primary, 17)(primary, &dc) == ov::S_OK);
  void *fromDc = nullptr;
  CHECK(method<GetSurfaceFromDC>(draw, 24)(draw, dc, &fromDc) == ov::S_OK);
  CHECK(fromDc == primary);
  CHECK(method<Release>(fromDc, 2)(fromDc) == 2);
  CHECK(method<ReleaseDC>(primary, 26)(primary, dc) == 1);
  CHECK(method<GetSurfaceFromDC>(draw, 24)(draw, nullptr, &fromDc) == ov::E_NOTIMPL);

  CHECK(method<StatusCall>(primary, 13)(primary, DDGBS_CANBLT) == ov::S_OK);
  CHECK(method<StatusCall>(primary, 18)(primary, DDGFS_CANFLIP) == ov::S_OK);
  CHECK(method<StatusCall>(primary, 13)(primary, 0xffffffffu) == ov::E_INVALIDARG);
  void *ddraw = nullptr;
  CHECK(method<GetDDInterface>(primary, 36)(primary, &ddraw) == ov::S_OK);
  CHECK(ddraw != nullptr);
  CHECK(method<Release>(ddraw, 2)(ddraw) == 1);
  CHECK(method<PageCall>(primary, 37)(primary, 0) == ov::S_OK);
  CHECK(method<PageCall>(primary, 38)(primary, 0) == ov::S_OK);

  void *badPalette = reinterpret_cast<void *>(1);
  CHECK(method<CreatePalette>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_4BIT,
                                        nullptr, &badPalette, nullptr) == ov::E_INVALIDARG);
  void *palette = nullptr;
  ov::abi::PaletteEntry entries[16] = {};
  entries[0] = {1, 2, 3, 0};
  CHECK(method<CreatePalette>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_4BIT,
                                        entries, &palette, nullptr) == ov::S_OK);
  void *paletteOther = nullptr;
  CHECK(method<Query>(palette, 0)(palette, paletteIid, &paletteOther) == ov::S_OK);
  CHECK(paletteOther == palette);
  CHECK(method<Release>(paletteOther, 2)(paletteOther) == 1);
  CHECK(method<SetPalette>(primary, 31)(primary, palette) == ov::S_OK);
  void *readPalette = nullptr;
  CHECK(method<GetPalette>(primary, 20)(primary, &readPalette) == ov::S_OK);
  CHECK(readPalette == palette);
  CHECK(method<Release>(readPalette, 2)(readPalette) == 1);

  void *clipper = nullptr;
  CHECK(ov::DirectDrawCreateClipper(0, &clipper, nullptr) == ov::S_OK);
  void *clipperOther = nullptr;
  CHECK(method<Query>(clipper, 0)(clipper, clipperIid, &clipperOther) == ov::S_OK);
  CHECK(clipperOther == clipper);
  CHECK(method<Release>(clipperOther, 2)(clipperOther) == 1);
  void *fakeWindow = reinterpret_cast<void *>(0x1234);
  CHECK(method<ClipperSetHWnd>(clipper, 8)(clipper, 0, fakeWindow) == ov::S_OK);
  void *window = nullptr;
  CHECK(method<ClipperGetHWnd>(clipper, 4)(clipper, &window) == ov::S_OK);
  CHECK(window == fakeWindow);
  CHECK(method<SetClipper>(primary, 28)(primary, clipper) == ov::S_OK);
  void *readClipper = nullptr;
  CHECK(method<GetClipper>(primary, 15)(primary, &readClipper) == ov::S_OK);
  CHECK(readClipper == clipper);
  CHECK(method<Release>(readClipper, 2)(readClipper) == 2);
  CHECK(method<SetClipper>(primary, 28)(primary, nullptr) == ov::S_OK);
  CHECK(method<Release>(clipper, 2)(clipper) == 0);
  CHECK(method<Release>(palette, 2)(palette) == 0);

  ov::u32 priority = 0;
  CHECK(method<GetPriority>(primary, 46)(primary, &priority) == ov::S_OK);
  CHECK(method<SetPriority>(primary, 45)(primary, 7) == ov::S_OK);
  CHECK(method<GetPriority>(primary, 46)(primary, &priority) == ov::S_OK);
  CHECK(priority == 7);

  EnumContext attached{};
  CHECK(method<EnumAttached>(primary, 9)(primary, &attached, countSurfaces) == ov::S_OK);
  CHECK(attached.count == 1);
  CHECK(method<DeleteAttached>(primary, 8)(primary, 0, back) == ov::S_OK);
  attached.count = 0;
  CHECK(method<EnumAttached>(primary, 9)(primary, &attached, countSurfaces) == ov::S_OK);
  CHECK(attached.count == 0);
  CHECK(method<AddAttached>(primary, 3)(primary, back) == ov::S_OK);
  attached.count = 0;
  CHECK(method<EnumAttached>(primary, 9)(primary, &attached, countSurfaces) == ov::S_OK);
  CHECK(attached.count == 1);

  void *overlay = createSurface(draw, 8, 8, DDSCAPS_OVERLAY);
  writePixel(overlay, 0, 0, 0xff00ff00);
  CHECK(method<SetOverlayPosition>(overlay, 30)(overlay, 4, 4) == ov::S_OK);
  CHECK(method<UpdateOverlay>(overlay, 33)(overlay, nullptr, primary, nullptr,
                                           ov::abi::DDOVER_SHOW, nullptr) == ov::S_OK);
  CHECK(method<UpdateOverlayDisplay>(primary, 34)(primary, 0) == ov::S_OK);
  CHECK(readPixel(primary, 4, 4) == 0xff00ff00);
  EnumContext overlays{};
  CHECK(method<OverlayZOrders>(primary, 10)(primary, 0, &overlays, countSurfaces) == ov::S_OK);
  CHECK(overlays.count >= 1);
  CHECK(method<UpdateOverlayZOrder>(overlay, 35)(overlay, 0, nullptr) == ov::S_OK);
  CHECK(method<UpdateOverlay>(overlay, 33)(overlay, nullptr, primary, nullptr,
                                           ov::abi::DDOVER_HIDE, nullptr) == ov::S_OK);

  CHECK(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);
  CHECK(method<Release>(overlay, 2)(overlay) == 0);
  CHECK(method<Release>(back, 2)(back) == 1);
  CHECK(method<Release>(back, 2)(back) == 0);
  CHECK(method<Release>(src, 2)(src) == 0);
  CHECK(method<Release>(primary, 2)(primary) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testDisplayModeStateAndCooperativeLevel() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);

  ov::abi::SurfaceDesc2 mode{};
  CHECK(method<GetDesc>(draw, 12)(draw, nullptr) == ov::E_INVALIDARG);
  mode.size = sizeof(mode) - 1;
  CHECK(method<GetDesc>(draw, 12)(draw, &mode) == ov::E_INVALIDARG);
  mode = {};
  mode.size = sizeof(mode);
  CHECK(method<GetDesc>(draw, 12)(draw, &mode) == ov::S_OK);
  CHECK(mode.width == 640 && mode.height == 480 && mode.pitch == 640 * 4);
  CHECK(mode.pixelFormat.bitCount == 32 && (mode.caps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE));
  CHECK((mode.flags & ov::abi::DDSD_REFRESHRATE) && mode.refreshRate == 60);

  CHECK(method<SetDisplayMode5>(draw, 21)(draw, 800, 600, 32, 75, 0) == ov::S_OK);
  mode = {};
  mode.size = sizeof(mode);
  CHECK(method<GetDesc>(draw, 12)(draw, &mode) == ov::S_OK);
  CHECK(mode.width == 800 && mode.height == 600 && mode.pitch == 800 * 4);
  CHECK(mode.refreshRate == 75);
  ov::u32 frequency = 0;
  CHECK(method<U32Out>(draw, 15)(draw, nullptr) == ov::E_INVALIDARG);
  CHECK(method<U32Out>(draw, 15)(draw, &frequency) == ov::S_OK && frequency == 75);
  CHECK(method<NoArgs>(draw, 19)(draw) == ov::S_OK);
  frequency = 0;
  CHECK(method<U32Out>(draw, 15)(draw, &frequency) == ov::S_OK && frequency == 60);
  mode = {};
  mode.size = sizeof(mode);
  CHECK(method<GetDesc>(draw, 12)(draw, &mode) == ov::S_OK);
  CHECK(mode.width == 640 && mode.height == 480 && mode.refreshRate == 60);

  void *draw1 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &draw1) == ov::S_OK);
  ov::abi::SurfaceDesc legacy{};
  CHECK(method<GetMode1>(draw1, 12)(draw1, nullptr) == ov::E_INVALIDARG);
  legacy.size = 16;
  CHECK(method<GetMode1>(draw1, 12)(draw1, &legacy) == ov::E_INVALIDARG);
  legacy.size = sizeof(legacy);
  CHECK(method<GetMode1>(draw1, 12)(draw1, &legacy) == ov::S_OK);
  CHECK(legacy.width == 640 && legacy.height == 480 && legacy.pitch == 640 * 4);

  void *window = reinterpret_cast<void *>(0x1234);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr,
                                             ov::abi::DDSCL_NORMAL | ov::abi::DDSCL_EXCLUSIVE) ==
        ov::E_INVALIDARG);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, ov::abi::DDSCL_EXCLUSIVE) ==
        ov::E_INVALIDARG);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, ov::abi::DDSCL_FULLSCREEN) ==
        ov::E_INVALIDARG);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, ov::abi::DDSCL_NORMAL) == ov::S_OK);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, window, ov::abi::DDSCL_EXCLUSIVE) == ov::S_OK);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, 0) == ov::S_OK);
  CHECK(method<SetCooperativeLevel>(draw1, 20)(draw1, nullptr, 0) == ov::E_INVALIDARG);
  CHECK(method<SetCooperativeLevel>(draw1, 20)(draw1, window, ov::abi::DDSCL_EXCLUSIVE) ==
        ov::S_OK);

  ov::Guid guid{};
  CHECK(method<Initialize1>(draw, 18)(draw, &guid) == ov::abi::DDERR_ALREADYINITIALIZED);
  CHECK(method<Initialize1>(draw1, 18)(draw1, &guid) == ov::abi::DDERR_ALREADYINITIALIZED);
  CHECK(method<NoArgs>(draw, 3)(draw) == ov::S_OK);

  ov::u32 line = 42;
  CHECK(method<U32Out>(draw, 16)(draw, nullptr) == ov::E_INVALIDARG);
  CHECK(method<U32Out>(draw, 16)(draw, &line) == ov::S_OK && line == 0);
  ov::BOOL inVBlank = 1;
  CHECK(method<BoolOut>(draw, 17)(draw, nullptr) == ov::E_INVALIDARG);
  CHECK(method<BoolOut>(draw, 17)(draw, &inVBlank) == ov::S_OK && inVBlank == 0);
  CHECK(method<WaitForVerticalBlank>(draw, 22)(draw, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<WaitForVerticalBlank>(draw, 22)(draw, 0x80, window) == ov::E_INVALIDARG);
  CHECK(method<WaitForVerticalBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKBEGINEVENT, nullptr) ==
        ov::E_INVALIDARG);
  CHECK(method<WaitForVerticalBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKBEGIN, nullptr) ==
        ov::S_OK);
  CHECK(method<WaitForVerticalBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKEND, nullptr) ==
        ov::S_OK);

  CHECK(method<Release>(draw1, 2)(draw1) == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testDisplayModeEnumerationShim() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);

  CHECK(method<EnumModes>(draw, 8)(draw, 0, nullptr, nullptr, nullptr) == ov::E_INVALIDARG);
  ov::abi::SurfaceDesc2 bad{};
  bad.size = sizeof(bad) - 1;
  ModeEnumContext rejected;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, &bad, &rejected, collectModes) == ov::E_INVALIDARG);
  CHECK(rejected.modes.empty());

  ModeEnumContext all;
  CHECK(method<EnumModes>(draw, 8)(draw, ov::abi::DDEDM_REFRESHRATES, nullptr, &all,
                                   collectModes) == ov::S_OK);
  CHECK(all.modes.size() == 3);
  const ov::u32 expectedWidths[] = {640, 800, 1024};
  const ov::u32 expectedHeights[] = {480, 600, 768};
  for (size_t i = 0; i < all.modes.size(); ++i) {
    CHECK(all.modes[i].size == sizeof(ov::abi::SurfaceDesc2));
    CHECK(all.modes[i].width == expectedWidths[i]);
    CHECK(all.modes[i].height == expectedHeights[i]);
    CHECK(all.modes[i].pitch == expectedWidths[i] * 4);
    CHECK(all.modes[i].bitCount == 32);
    CHECK(all.modes[i].refresh && all.modes[i].refreshRate == 60);
  }

  ModeEnumContext stopped;
  stopped.stopAfter = 1;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, nullptr, &stopped, collectModes) == ov::S_OK);
  CHECK(stopped.modes.size() == 1 && stopped.modes[0].width == 640);

  ov::abi::SurfaceDesc2 filter{};
  filter.size = sizeof(filter);
  filter.flags = ov::abi::DDSD_WIDTH;
  filter.width = 800;
  ModeEnumContext one;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, &filter, &one, collectModes) == ov::S_OK);
  CHECK(one.modes.size() == 1 && one.modes[0].width == 800);

  filter = {};
  filter.size = sizeof(filter);
  filter.flags = ov::abi::DDSD_PIXELFORMAT;
  filter.pixelFormat.bitCount = 8;
  ModeEnumContext none;
  CHECK(method<EnumModes>(draw, 8)(draw, 0, &filter, &none, collectModes) == ov::S_OK);
  CHECK(none.modes.empty());

  CHECK(method<SetDisplayMode5>(draw, 21)(draw, 640, 480, 32, 75, 0) == ov::S_OK);
  filter = {};
  filter.size = sizeof(filter);
  filter.flags = ov::abi::DDSD_WIDTH;
  filter.width = 640;
  ModeEnumContext faster;
  CHECK(method<EnumModes>(draw, 8)(draw, ov::abi::DDEDM_REFRESHRATES, &filter, &faster,
                                   collectModes) == ov::S_OK);
  CHECK(faster.modes.size() == 1 && faster.modes[0].refreshRate == 75);

  void *draw1 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &draw1) == ov::S_OK);
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, nullptr, nullptr, nullptr) == ov::E_INVALIDARG);
  ov::abi::SurfaceDesc legacyMinimal{};
  legacyMinimal.size = 16;
  ModeEnum1Context legacyMinimalModes;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, &legacyMinimal, &legacyMinimalModes,
                                     collectModes1) == ov::S_OK);
  CHECK(legacyMinimalModes.modes.size() == 3);
  ov::abi::SurfaceDesc legacyTooSmall{};
  legacyTooSmall.size = 15;
  ModeEnum1Context legacyRejected;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, &legacyTooSmall, &legacyRejected,
                                     collectModes1) == ov::E_INVALIDARG);
  CHECK(legacyRejected.modes.empty());
  ModeEnum1Context legacyAll;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, ov::abi::DDEDM_REFRESHRATES, nullptr, &legacyAll,
                                     collectModes1) == ov::S_OK);
  CHECK(legacyAll.modes.size() == 3);
  for (const ov::abi::SurfaceDesc &desc : legacyAll.modes) {
    CHECK(desc.size == sizeof(ov::abi::SurfaceDesc));
    CHECK((desc.flags & ov::abi::DDSD_REFRESHRATE) && desc.refreshRate == 75);
  }
  ov::abi::SurfaceDesc legacyFilter{};
  legacyFilter.size = sizeof(legacyFilter);
  legacyFilter.flags = ov::abi::DDSD_HEIGHT;
  legacyFilter.height = 480;
  ModeEnum1Context legacyOne;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, &legacyFilter, &legacyOne, collectModes1) ==
        ov::S_OK);
  CHECK(legacyOne.modes.size() == 1 && legacyOne.modes[0].width == 640);
  legacyFilter.height = 600;
  ModeEnum1Context otherHeight;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, &legacyFilter, &otherHeight, collectModes1) ==
        ov::S_OK);
  CHECK(otherHeight.modes.size() == 1 && otherHeight.modes[0].width == 800);
  ModeEnum1Context legacyStopped;
  legacyStopped.stopAfter = 1;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, 0, nullptr, &legacyStopped, collectModes1) == ov::S_OK);
  CHECK(legacyStopped.modes.size() == 1);

  CHECK(method<Release>(draw1, 2)(draw1) == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testV1LargerDescriptorCompatibility() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  CHECK(method<SetDisplayMode5>(draw, 21)(draw, 800, 600, 32, 75, 0) == ov::S_OK);
  void *draw1 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &draw1) == ov::S_OK);

  ov::abi::SurfaceDesc2 largeMode{};
  largeMode.size = sizeof(largeMode);
  auto *legacyMode = reinterpret_cast<ov::abi::SurfaceDesc *>(&largeMode);
  CHECK(method<GetMode1>(draw1, 12)(draw1, legacyMode) == ov::S_OK);
  CHECK(largeMode.size == sizeof(largeMode));
  CHECK(legacyMode->width == 800 && legacyMode->height == 600 && legacyMode->pitch == 800 * 4);
  CHECK(legacyMode->pixelFormat.bitCount == 32);
  CHECK((legacyMode->caps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);

  ov::abi::SurfaceDesc2 largeFilter{};
  largeFilter.size = sizeof(largeFilter);
  largeFilter.flags = ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT | ov::abi::DDSD_PIXELFORMAT;
  largeFilter.width = 800;
  largeFilter.height = 600;
  largeFilter.pixelFormat.bitCount = 32;
  auto *legacyFilter = reinterpret_cast<ov::abi::SurfaceDesc *>(&largeFilter);
  ModeEnum1Context matched;
  CHECK(method<EnumModes1>(draw1, 8)(draw1, ov::abi::DDEDM_REFRESHRATES, legacyFilter, &matched,
                                     collectModes1) == ov::S_OK);
  CHECK(matched.modes.size() == 1);
  CHECK(matched.modes[0].size == sizeof(ov::abi::SurfaceDesc));
  CHECK(matched.modes[0].width == 800 && matched.modes[0].height == 600);
  CHECK((matched.modes[0].flags & ov::abi::DDSD_REFRESHRATE) != 0);
  CHECK(matched.modes[0].refreshRate == 75);

  CHECK(method<Release>(draw1, 2)(draw1) == 1);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testDuplicateGdiAndCompact() {
  ddrawtest::reset();
  void *empty = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &empty, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *missing = reinterpret_cast<void *>(0x1234);
  CHECK(method<GetObject>(empty, 14)(empty, &missing) == ov::E_FAIL);
  CHECK(missing == nullptr);
  CHECK(method<NoArgs>(empty, 10)(empty) == ov::E_FAIL);
  CHECK(method<Release>(empty, 2)(empty) == 0);

  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *primary = createSurface(draw, 16, 16, ov::abi::DDSCAPS_PRIMARYSURFACE, true);
  void *back = nullptr;
  ov::abi::Caps2 backCaps{};
  backCaps.caps = ov::abi::DDSCAPS_BACKBUFFER;
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);
  writePixel(primary, 0, 0, 0xff112233);
  writePixel(back, 0, 0, 0xff445566);

  void *duplicate = nullptr;
  CHECK(method<Duplicate>(draw, 7)(draw, nullptr, &duplicate) == ov::E_INVALIDARG);
  CHECK(method<Duplicate>(draw, 7)(draw, primary, nullptr) == ov::E_INVALIDARG);
  CHECK(method<Duplicate>(draw, 7)(draw, primary, &duplicate) == ov::S_OK);
  CHECK(duplicate != nullptr && duplicate != primary);
  ov::abi::SurfaceDesc2 described{};
  described.size = sizeof(described);
  CHECK(method<GetDesc>(duplicate, 22)(duplicate, &described) == ov::S_OK);
  CHECK(described.width == 16 && described.height == 16);
  CHECK((described.caps.caps & ov::abi::DDSCAPS_OFFSCREENPLAIN) != 0);
  CHECK((described.caps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE) == 0);
  CHECK((described.flags & ov::abi::DDSD_BACKBUFFERCOUNT) == 0);
  CHECK(readPixel(duplicate, 0, 0) == 0xff112233);
  CHECK(readPixel(primary, 0, 0) == 0xff112233);
  void *dupOther = nullptr;
  CHECK(method<Query>(duplicate, 0)(duplicate, surface1Iid, &dupOther) == ov::S_OK);
  CHECK(dupOther == duplicate);
  CHECK(method<Release>(dupOther, 2)(dupOther) == 1);
  void *srcOther = nullptr;
  CHECK(method<Query>(primary, 0)(primary, surface7Iid, &srcOther) == ov::S_OK);
  CHECK(srcOther == primary);
  CHECK(method<Release>(srcOther, 2)(srcOther) == 1);
  CHECK(method<Release>(duplicate, 2)(duplicate) == 0);
  CHECK(readPixel(primary, 0, 0) == 0xff112233);

  void *gdi = nullptr;
  CHECK(method<GetObject>(draw, 14)(draw, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetObject>(draw, 14)(draw, &gdi) == ov::S_OK && gdi == primary);
  CHECK(method<Release>(gdi, 2)(gdi) == 1);
  CHECK(method<NoArgs>(draw, 10)(draw) == ov::S_OK);
  CHECK(readPixel(primary, 0, 0) == 0xff445566);
  CHECK(readPixel(back, 0, 0) == 0xff112233);
  gdi = nullptr;
  CHECK(method<GetObject>(draw, 14)(draw, &gdi) == ov::S_OK && gdi == primary);
  CHECK(method<Release>(gdi, 2)(gdi) == 1);

  EnumContext before{};
  ov::abi::SurfaceDesc2 filter{};
  CHECK(method<EnumSurfaces>(draw, 9)(draw, 0, &filter, &before, countSurfaces) == ov::S_OK);
  CHECK(before.count >= 2 && before.primary);
  void *temporary = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  CHECK(method<Release>(temporary, 2)(temporary) == 0);
  CHECK(method<NoArgs>(draw, 3)(draw) == ov::S_OK);
  EnumContext after{};
  CHECK(method<EnumSurfaces>(draw, 9)(draw, 0, &filter, &after, countSurfaces) == ov::S_OK);
  CHECK(after.count == before.count && after.primary);

  CHECK(method<Release>(back, 2)(back) == 1);
  CHECK(method<Release>(back, 2)(back) == 0);
  CHECK(method<Release>(primary, 2)(primary) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testPaletteEntriesAndAccessors() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);

  ov::abi::PaletteEntry seeded[16] = {};
  for (int i = 0; i < 16; ++i)
    seeded[i] = {static_cast<ov::u8>(i + 1), static_cast<ov::u8>(i + 2),
                 static_cast<ov::u8>(i + 11), 0};
  void *palette = nullptr;
  CHECK(method<CreatePalette>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_4BIT,
                                       seeded, &palette, nullptr) == ov::S_OK);

  ov::abi::PaletteEntry read[16] = {};
  CHECK(method<PaletteEntries>(palette, 4)(palette, 0, 0, 16, read) == ov::S_OK);
  for (int i = 0; i < 16; ++i)
    CHECK(read[i].red == i + 1 && read[i].green == i + 2 && read[i].blue == i + 11);

  ov::abi::PaletteEntry update[2] = {{90, 80, 70, 0}, {60, 50, 40, 0}};
  CHECK(method<PaletteEntries>(palette, 6)(palette, 0, 3, 2, update) == ov::S_OK);
  ov::abi::PaletteEntry reread[2] = {};
  CHECK(method<PaletteEntries>(palette, 4)(palette, 0, 3, 2, reread) == ov::S_OK);
  CHECK(reread[0].red == 90 && reread[0].green == 80 && reread[0].blue == 70);
  CHECK(reread[1].red == 60 && reread[1].green == 50 && reread[1].blue == 40);

  ov::abi::PaletteEntry edge{1, 2, 3, 0};
  CHECK(method<PaletteEntries>(palette, 6)(palette, 0, 255, 5, &edge) == ov::S_OK);
  ov::abi::PaletteEntry last{};
  CHECK(method<PaletteEntries>(palette, 4)(palette, 0, 255, 1, &last) == ov::S_OK);
  CHECK(last.red == 1 && last.green == 2 && last.blue == 3);

  CHECK(method<PaletteEntries>(palette, 6)(palette, 0, 0, 1, nullptr) == ov::E_INVALIDARG);
  CHECK(method<PaletteEntries>(palette, 4)(palette, 0, 0, 1, nullptr) == ov::E_INVALIDARG);
  CHECK(method<PaletteEntries>(palette, 6)(palette, 0, 256, 1, &edge) == ov::E_INVALIDARG);
  CHECK(method<PaletteEntries>(palette, 4)(palette, 0, 256, 1, &edge) == ov::E_INVALIDARG);

  // DDPCAPS_1BIT initializes two entries; the rest stay zero.
  ov::abi::PaletteEntry oneBit[2] = {{11, 12, 13, 0}, {21, 22, 23, 0}};
  void *palette1 = nullptr;
  CHECK(method<CreatePalette>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_1BIT,
                                       oneBit, &palette1, nullptr) == ov::S_OK);
  ov::abi::PaletteEntry expanded[4] = {};
  CHECK(method<PaletteEntries>(palette1, 4)(palette1, 0, 0, 4, expanded) == ov::S_OK);
  CHECK(expanded[0].red == 11 && expanded[0].green == 12 && expanded[0].blue == 13);
  CHECK(expanded[1].red == 21 && expanded[1].green == 22 && expanded[1].blue == 23);
  CHECK(expanded[2].red == 0 && expanded[2].green == 0 && expanded[2].blue == 0);
  CHECK(expanded[3].red == 0 && expanded[3].green == 0 && expanded[3].blue == 0);

  void *surface = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  void *attached = nullptr;
  CHECK(method<GetPalette>(surface, 20)(surface, &attached) == ov::E_FAIL);
  CHECK(method<GetPalette>(surface, 20)(surface, nullptr) == ov::E_INVALIDARG);
  CHECK(method<SetPalette>(surface, 31)(surface, nullptr) == ov::E_INVALIDARG);
  CHECK(method<SetPalette>(surface, 31)(surface, palette) == ov::S_OK);
  CHECK(method<GetPalette>(surface, 20)(surface, &attached) == ov::S_OK);
  CHECK(attached == palette);
  CHECK(method<Release>(attached, 2)(attached) == 1);

  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(palette1, 2)(palette1) == 0);
  CHECK(method<Release>(palette, 2)(palette) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testLockUnlockBoundsPitchAndLegacyDesc() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *surface = createSurface(draw, 8, 8, ov::abi::DDSCAPS_OFFSCREENPLAIN);

  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == DDERR_NOTLOCKED);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, nullptr, 0, nullptr) == ov::E_INVALIDARG);

  ov::abi::SurfaceDesc2 full{};
  full.size = sizeof(full);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &full, 0, nullptr) == ov::S_OK);
  CHECK(full.width == 8 && full.height == 8 && full.pitch == 32);
  ov::abi::SurfaceDesc2 busy{};
  busy.size = sizeof(busy);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &busy, 0, nullptr) == DDERR_SURFACEBUSY);
  auto *base = static_cast<unsigned char *>(full.surface);
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);

  ov::Rect area{2, 1, 6, 5};
  ov::abi::SurfaceDesc2 partial{};
  partial.size = sizeof(partial);
  CHECK(method<Lock>(surface, 25)(surface, &area, &partial, 0, nullptr) == ov::S_OK);
  CHECK(partial.width == 8 && partial.height == 8 && partial.pitch == 32);
  CHECK(partial.surface == base + 1 * 32 + 2 * 4);
  auto *pixels = static_cast<ov::u32 *>(partial.surface);
  pixels[0] = 0xff102030;
  pixels[1] = 0xff405060;
  pixels[partial.pitch / 4] = 0xff708090;
  ov::Rect unlockedRect{};
  CHECK(method<Unlock>(surface, 32)(surface, &unlockedRect) == ov::S_OK);
  CHECK(unlockedRect.left == 2 && unlockedRect.top == 1 && unlockedRect.right == 6 &&
        unlockedRect.bottom == 5);
  CHECK(readPixel(surface, 2, 1) == 0xff102030);
  CHECK(readPixel(surface, 3, 1) == 0xff405060);
  CHECK(readPixel(surface, 2, 2) == 0xff708090);
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == DDERR_NOTLOCKED);

  ov::Rect overflow{6, 6, 20, 20};
  ov::abi::SurfaceDesc2 clipped{};
  clipped.size = sizeof(clipped);
  CHECK(method<Lock>(surface, 25)(surface, &overflow, &clipped, 0, nullptr) == ov::S_OK);
  CHECK(clipped.surface == base + 6 * 32 + 6 * 4);
  auto *clippedPixels = static_cast<ov::u32 *>(clipped.surface);
  clippedPixels[0] = 0xffaabbcc;
  clippedPixels[clipped.pitch / 4 + 1] = 0xff010203;
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);
  CHECK(readPixel(surface, 6, 6) == 0xffaabbcc);
  CHECK(readPixel(surface, 7, 7) == 0xff010203);

  ov::abi::SurfaceDesc2 legacyStorage{};
  legacyStorage.size = sizeof(ov::abi::SurfaceDesc);
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &legacyStorage, 0, nullptr) == ov::S_OK);
  auto *legacy = reinterpret_cast<ov::abi::SurfaceDesc *>(&legacyStorage);
  CHECK(legacy->size == sizeof(ov::abi::SurfaceDesc));
  CHECK(legacy->width == 8 && legacy->height == 8 && legacy->pitch == 32);
  CHECK((legacy->flags & ov::abi::DDSD_PITCH) != 0);
  CHECK((legacy->caps & ov::abi::DDSCAPS_OFFSCREENPLAIN) != 0);
  CHECK(legacy->surface != nullptr);
  static_cast<ov::u32 *>(legacy->surface)[0] = 0xff0a0b0c;
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == ov::S_OK);
  CHECK(readPixel(surface, 0, 0) == 0xff0a0b0c);

  // A rejected descriptor must not leave the surface in the locked state.
  ov::abi::SurfaceDesc2 bad{};
  bad.size = 8;
  CHECK(method<Lock>(surface, 25)(surface, nullptr, &bad, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<Unlock>(surface, 32)(surface, nullptr) == DDERR_NOTLOCKED);

  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testBltClippingAndColorKeys() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *dst = createSurface(draw, 8, 8, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  void *src = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  fillSurface(src, 4, 4, 0xff00ff00);
  writePixel(src, 0, 0, 0xff000000);

  ov::abi::ColorKey srcKey{0xff000000, 0xff000000};
  CHECK(method<SetColorKey>(src, 29)(src, ov::abi::DDCKEY_SRCBLT, &srcKey) == ov::S_OK);
  ov::abi::ColorKey readKey{};
  CHECK(method<GetColorKey>(src, 16)(src, ov::abi::DDCKEY_SRCBLT, &readKey) == ov::S_OK);
  CHECK(readKey.low == 0xff000000 && readKey.high == 0xff000000);
  CHECK(method<GetColorKey>(src, 16)(src, ov::abi::DDCKEY_DESTBLT, &readKey) == ov::E_FAIL);

  fillSurface(dst, 8, 8, 0xff202020);
  ov::Rect srcRect{0, 0, 4, 4};
  CHECK(method<BltFast>(dst, 7)(dst, 6, 6, src, &srcRect,
                                ov::abi::DDBLTFAST_SRCCOLORKEY) == ov::S_OK);
  CHECK(readPixel(dst, 6, 6) == 0xff202020);
  CHECK(readPixel(dst, 7, 7) == 0xff00ff00);
  CHECK(method<BltFast>(dst, 7)(dst, 0, 0, nullptr, &srcRect, 0) == ov::E_INVALIDARG);

  fillSurface(dst, 8, 8, 0xff202020);
  ov::Rect dstRect{0, 0, 4, 4};
  CHECK(method<Blt>(dst, 5)(dst, &dstRect, src, &srcRect, ov::abi::DDBLT_KEYSRC, nullptr) ==
        ov::S_OK);
  CHECK(readPixel(dst, 0, 0) == 0xff202020);
  CHECK(readPixel(dst, 1, 1) == 0xff00ff00);

  // DDBLT_KEYSRCOVERRIDE takes the key from the BltFx instead of the surface.
  fillSurface(dst, 8, 8, 0xff202020);
  ov::abi::BltFx overrideFx{};
  overrideFx.value[23] = 0xff00ff00;
  overrideFx.value[24] = 0xff00ff00;
  CHECK(method<Blt>(dst, 5)(dst, &dstRect, src, &srcRect, ov::abi::DDBLT_KEYSRCOVERRIDE,
                           &overrideFx) == ov::S_OK);
  CHECK(readPixel(dst, 0, 0) == 0xff000000);
  CHECK(readPixel(dst, 1, 1) == 0xff202020);

  void *plain = createSurface(draw, 2, 2, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  fillSurface(plain, 2, 2, 0xff00ff00);
  ov::Rect plainRect{0, 0, 2, 2};
  ov::Rect plainDst{0, 0, 2, 2};
  fillSurface(dst, 8, 8, 0xff202020);
  writePixel(dst, 1, 1, 0xff303030);
  ov::abi::ColorKey destKey{0xff202020, 0xff202020};
  CHECK(method<SetColorKey>(dst, 29)(dst, ov::abi::DDCKEY_DESTBLT, &destKey) == ov::S_OK);
  CHECK(method<Blt>(dst, 5)(dst, &plainDst, plain, &plainRect, ov::abi::DDBLT_KEYDEST,
                           nullptr) == ov::S_OK);
  CHECK(readPixel(dst, 0, 0) == 0xff00ff00);
  CHECK(readPixel(dst, 1, 1) == 0xff303030);

  // Stretch: a 2x2 source fills a 4x4 destination in 2x2 blocks.
  void *stretch = createSurface(draw, 2, 2, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  writePixel(stretch, 0, 0, 0xffff0000);
  writePixel(stretch, 1, 0, 0xff00ff00);
  writePixel(stretch, 0, 1, 0xff0000ff);
  writePixel(stretch, 1, 1, 0xffffffff);
  fillSurface(dst, 8, 8, 0xff202020);
  ov::Rect stretchDst{0, 0, 4, 4};
  ov::Rect stretchSrc{0, 0, 2, 2};
  CHECK(method<Blt>(dst, 5)(dst, &stretchDst, stretch, &stretchSrc, 0, nullptr) == ov::S_OK);
  CHECK(readPixel(dst, 0, 0) == 0xffff0000);
  CHECK(readPixel(dst, 3, 0) == 0xff00ff00);
  CHECK(readPixel(dst, 0, 3) == 0xff0000ff);
  CHECK(readPixel(dst, 3, 3) == 0xffffffff);

  // Negative destination coordinates clip instead of wrapping.
  fillSurface(dst, 8, 8, 0xff202020);
  ov::Rect negativeDst{-2, -2, 2, 2};
  CHECK(method<Blt>(dst, 5)(dst, &negativeDst, src, &srcRect, 0, nullptr) == ov::S_OK);
  CHECK(readPixel(dst, 0, 0) == 0xff00ff00);
  CHECK(readPixel(dst, 1, 1) == 0xff00ff00);
  CHECK(readPixel(dst, 2, 2) == 0xff202020);

  CHECK(method<Blt>(dst, 5)(dst, &dstRect, nullptr, &srcRect, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<SetColorKey>(src, 29)(src, ov::abi::DDCKEY_SRCBLT, nullptr) == ov::E_INVALIDARG);
  ov::abi::ColorKey inverted{9, 8};
  CHECK(method<SetColorKey>(src, 29)(src, ov::abi::DDCKEY_SRCBLT, &inverted) == ov::E_INVALIDARG);
  CHECK(method<SetColorKey>(src, 29)(src, 0, &srcKey) == ov::E_INVALIDARG);
  CHECK(method<GetColorKey>(src, 16)(src, 0x1, &readKey) == ov::E_INVALIDARG);
  CHECK(method<GetColorKey>(src, 16)(src, ov::abi::DDCKEY_SRCBLT, nullptr) == ov::E_INVALIDARG);

  CHECK(method<Release>(stretch, 2)(stretch) == 0);
  CHECK(method<Release>(plain, 2)(plain) == 0);
  CHECK(method<Release>(src, 2)(src) == 0);
  CHECK(method<Release>(dst, 2)(dst) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testFlipAndAttachedSurface() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *primary = createSurface(draw, 4, 4, ov::abi::DDSCAPS_PRIMARYSURFACE, true);
  void *back = nullptr;
  ov::abi::Caps2 backCaps{};
  backCaps.caps = ov::abi::DDSCAPS_BACKBUFFER;
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);
  CHECK(back != nullptr);

  void *front = nullptr;
  ov::abi::Caps2 frontCaps{};
  frontCaps.caps = ov::abi::DDSCAPS_FRONTBUFFER;
  CHECK(method<GetAttached>(primary, 12)(primary, &frontCaps, &front) == ov::S_OK);
  CHECK(front == primary);
  CHECK(method<Release>(front, 2)(front) == 1);

  void *absent = reinterpret_cast<void *>(0x1234);
  ov::abi::Caps2 noCaps{};
  CHECK(method<GetAttached>(primary, 12)(primary, &noCaps, &absent) == ov::E_NOTIMPL);
  CHECK(absent == nullptr);
  CHECK(method<GetAttached>(primary, 12)(primary, nullptr, &absent) == ov::E_INVALIDARG);
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, nullptr) == ov::E_INVALIDARG);

  writePixel(primary, 0, 0, 0xff111111);
  writePixel(back, 0, 0, 0xff222222);
  CHECK(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);
  CHECK(readPixel(primary, 0, 0) == 0xff222222);
  CHECK(readPixel(back, 0, 0) == 0xff111111);
  CHECK(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);
  CHECK(readPixel(primary, 0, 0) == 0xff111111);

  ov::abi::Caps2 caps{};
  CHECK(method<SurfaceCapsCall>(primary, 14)(primary, &caps) == ov::S_OK);
  CHECK((caps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
  CHECK((caps.caps & ov::abi::DDSCAPS_FRONTBUFFER) != 0);
  CHECK((caps.caps & ov::abi::DDSCAPS_FLIP) != 0);
  CHECK((caps.caps & ov::abi::DDSCAPS_COMPLEX) != 0);
  CHECK(method<SurfaceCapsCall>(primary, 14)(primary, nullptr) == ov::E_INVALIDARG);

  void *offscreen = createSurface(draw, 2, 2, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  CHECK(method<Flip>(offscreen, 11)(offscreen, nullptr, 0) == ov::E_NOTIMPL);
  CHECK(method<GetAttached>(offscreen, 12)(offscreen, &backCaps, &absent) == ov::E_NOTIMPL);
  CHECK(method<SurfaceCapsCall>(offscreen, 14)(offscreen, &caps) == ov::S_OK);
  CHECK((caps.caps & ov::abi::DDSCAPS_OFFSCREENPLAIN) != 0);

  CHECK(method<Release>(offscreen, 2)(offscreen) == 0);
  CHECK(method<Release>(back, 2)(back) == 1);
  CHECK(method<Release>(back, 2)(back) == 0);
  CHECK(method<Release>(primary, 2)(primary) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testCapsAndVideoMemory() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);

  ov::abi::Caps driver{};
  driver.size = sizeof(driver);
  ov::abi::Caps hel{};
  hel.size = sizeof(hel);
  CHECK(method<GetCaps>(draw, 11)(draw, &driver, &hel) == ov::S_OK);
  for (const ov::abi::Caps *caps : {&driver, &hel}) {
    CHECK((caps->caps & ov::abi::DDCAPS_BLT) != 0);
    CHECK((caps->caps & ov::abi::DDCAPS_COLORKEY) != 0);
    CHECK((caps->caps & ov::abi::DDCAPS_BLTCOLORFILL) != 0);
    CHECK((caps->colorKeyCaps & ov::abi::DDCKEYCAPS_SRCBLT) != 0);
    CHECK((caps->colorKeyCaps & ov::abi::DDCKEYCAPS_DESTBLT) != 0);
    CHECK(caps->vidMemTotal == 256u * 1024u * 1024u);
    CHECK(caps->vidMemFree == caps->vidMemTotal);
    CHECK(caps->maxVisibleOverlays == 8);
    CHECK((caps->surfaceCaps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
    CHECK((caps->surfaceCaps.caps & ov::abi::DDSCAPS_BACKBUFFER) != 0);
    CHECK(caps->rops[0] == ~0u);
  }
  CHECK(method<GetCaps>(draw, 11)(draw, nullptr, nullptr) == ov::S_OK);

  void *draw1 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw1, &draw1) == ov::S_OK);
  ov::abi::Caps3 legacyDriver{};
  legacyDriver.size = sizeof(legacyDriver);
  ov::abi::Caps3 legacyHel{};
  legacyHel.size = sizeof(legacyHel);
  CHECK(method<GetCaps3>(draw1, 11)(draw1, &legacyDriver, &legacyHel) == ov::S_OK);
  CHECK((legacyDriver.caps & ov::abi::DDCAPS_GDI) != 0);
  CHECK((legacyDriver.caps & ov::abi::DDCAPS_READSCANLINE) != 0);
  CHECK((legacyDriver.caps & ov::abi::DDCAPS_BLT) != 0);
  CHECK(legacyDriver.vidMemTotal == 256u * 1024u * 1024u);
  CHECK((legacyDriver.surfaceCaps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
  CHECK((legacyHel.caps & ov::abi::DDCAPS_GDI) != 0);
  ov::abi::Caps3 undersized{};
  undersized.size = sizeof(undersized) - 1;
  CHECK(method<GetCaps3>(draw1, 11)(draw1, &undersized, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetCaps3>(draw1, 11)(draw1, nullptr, nullptr) == ov::S_OK);
  CHECK(method<Release>(draw1, 2)(draw1) == 1);

  void *draw2 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw2, &draw2) == ov::S_OK);
  ov::u32 total = 0;
  ov::u32 free = 0;
  CHECK(method<GetVidMem>(draw2, 23)(draw2, nullptr, &total, &free) == ov::S_OK);
  CHECK(total == 256u * 1024u * 1024u && free == total);
  CHECK(method<GetVidMem>(draw2, 23)(draw2, nullptr, nullptr, nullptr) == ov::S_OK);
  CHECK(method<Release>(draw2, 2)(draw2) == 1);

  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testQueryInterfaceFailures() {
  ddrawtest::reset();
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *rejected = reinterpret_cast<void *>(0x1234);
  CHECK(method<Query>(draw, 0)(draw, unsupportedIid, &rejected) == ov::E_NOINTERFACE);
  CHECK(rejected == nullptr);
  CHECK(method<Query>(draw, 0)(draw, ov::IID_IDirectDraw7, nullptr) == ov::E_INVALIDARG);

  void *draw4 = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::abi::IID_IDirectDraw4, &draw4) == ov::S_OK);
  CHECK(method<Release>(draw4, 2)(draw4) == 1);

  void *surface = createSurface(draw, 4, 4, ov::abi::DDSCAPS_OFFSCREENPLAIN);
  rejected = reinterpret_cast<void *>(0x1234);
  CHECK(method<Query>(surface, 0)(surface, unsupportedIid, &rejected) == ov::E_NOINTERFACE);
  CHECK(rejected == nullptr);
  CHECK(method<Query>(surface, 0)(surface, surface7Iid, nullptr) == ov::E_INVALIDARG);

  void *palette = nullptr;
  ov::abi::PaletteEntry entries[16] = {};
  entries[0] = {1, 2, 3, 0};
  CHECK(method<CreatePalette>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_4BIT,
                                       entries, &palette, nullptr) == ov::S_OK);
  rejected = reinterpret_cast<void *>(0x1234);
  CHECK(method<Query>(palette, 0)(palette, unsupportedIid, &rejected) == ov::E_NOINTERFACE);
  CHECK(rejected == nullptr);
  CHECK(method<Query>(palette, 0)(palette, paletteIid, nullptr) == ov::E_INVALIDARG);

  void *clipper = nullptr;
  CHECK(ov::DirectDrawCreateClipper(0, &clipper, nullptr) == ov::S_OK);
  rejected = reinterpret_cast<void *>(0x1234);
  CHECK(method<Query>(clipper, 0)(clipper, unsupportedIid, &rejected) == ov::E_NOINTERFACE);
  CHECK(rejected == nullptr);
  CHECK(method<Query>(clipper, 0)(clipper, clipperIid, nullptr) == ov::E_INVALIDARG);

  CHECK(method<Release>(clipper, 2)(clipper) == 0);
  CHECK(method<Release>(palette, 2)(palette) == 0);
  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

} // namespace

int main() {
  ov::ddraw::setInjectedBackendForTests(&ddrawtest::injectedBackend);
  testDirectDraw1Iid();
  testVtables();
  testBackendSelection();
  testSurfaceBehavior();
  testDisplayModeStateAndCooperativeLevel();
  testDisplayModeEnumerationShim();
  testV1LargerDescriptorCompatibility();
  testDuplicateGdiAndCompact();
  testPaletteEntriesAndAccessors();
  testLockUnlockBoundsPitchAndLegacyDesc();
  testBltClippingAndColorKeys();
  testFlipAndAttachedSurface();
  testCapsAndVideoMemory();
  testQueryInterfaceFailures();
  if (ddrawtest::failures != 0) {
    std::fprintf(stderr, "%d DirectDraw check(s) failed\n", ddrawtest::failures);
    return 1;
  }
  std::puts("DirectDraw ABI and behavior checks passed");
  return 0;
}
