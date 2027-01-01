#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/input_backend.h"
#include "ov/surface.h"

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace ov {
namespace d3d {
using BackendFactory = std::unique_ptr<Backend> (*)(BackendKind *, const char **);
Backend *d3d8Backend(void *deviceFace);
void setD3D8BackendFactoryForTests(BackendFactory factory);
const char *d3d8LastMappingReason();
ov::Status d3d8MapPrimitiveForTests(ov::DWORD type, ov::BackendPrimitive *out,
                                    const char **reason);
}
} // namespace ov

namespace {

using Fn = ov::compat::Fn;

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t index) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*vtable)[index]);
}

using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
using AddRef = ov::ULONG (*)(void *);
using Release = ov::ULONG (*)(void *);
using CreateDevice = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                     ov::abi::D3DPresentParameters *, void **);
using NoArgs = ov::HRESULT (*)(void *);
using NoArgsUint = ov::UINT (*)(void *);
using GetAdapterIdentifier8 =
    ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::abi::D3DAdapterIdentifier8 *);
using GetAdapterModeCount8 = ov::UINT (*)(void *, ov::UINT);
using EnumAdapterModes8 =
    ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::abi::D3DDisplayMode *);
using CheckMultiSample8 =
    ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, ov::BOOL, ov::DWORD);
using CheckDepthStencil8 =
    ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD);
using GetAdapterMonitor8 = void *(*)(void *, ov::UINT);
using GetCaps = ov::HRESULT (*)(void *, void *);
using GetCreation = ov::HRESULT (*)(void *, void *);
using Present = ov::HRESULT (*)(void *, const ov::Rect *, const ov::Rect *, void *, const void *);
using GetBackBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, void **);
using GetRasterStatus = ov::HRESULT (*)(void *, void *);
using SetGammaRamp = void (*)(void *, ov::DWORD, const ov::u16 *);
using GetGammaRamp = void (*)(void *, ov::u16 *);
using CreateTexture =
    ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **);
using CreateBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **);
using GetDevice = ov::HRESULT (*)(void *, void **);
using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);
using GetTexture = ov::HRESULT (*)(void *, ov::DWORD, void **);
using SetTexture = ov::HRESULT (*)(void *, ov::DWORD, void *);
using StageGet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD *);
using StageSet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
using Clear = ov::HRESULT (*)(void *, ov::DWORD, void *, ov::DWORD, ov::DWORD, float, ov::DWORD);
using SetTransform = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DMatrix *);
using GetTransform = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DMatrix *);
using SetViewport = ov::HRESULT (*)(void *, const ov::abi::D3DViewport *);
using GetViewport = ov::HRESULT (*)(void *, ov::abi::D3DViewport *);
using SetMaterial = ov::HRESULT (*)(void *, const ov::abi::D3DMaterial7 *);
using GetMaterial = ov::HRESULT (*)(void *, ov::abi::D3DMaterial7 *);
using SetLight = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DLight7 *);
using GetLight = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DLight7 *);
using LightEnable = ov::HRESULT (*)(void *, ov::DWORD, ov::BOOL);
using GetLightEnable = ov::HRESULT (*)(void *, ov::DWORD, ov::BOOL *);
using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
using SetShader = ov::HRESULT (*)(void *, ov::DWORD);
using GetShader = ov::HRESULT (*)(void *, ov::DWORD *);
using Reset = ov::HRESULT (*)(void *, void *);
using GetInfo = ov::HRESULT (*)(void *, ov::DWORD, void *, ov::DWORD);
using StateToken = ov::HRESULT (*)(void *, ov::DWORD *);
using StateHandle = ov::HRESULT (*)(void *, ov::DWORD);
using CreateStateBlock = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
using Draw = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
using DrawIndexed = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD, ov::DWORD,
                                    ov::DWORD);
using DrawUP = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, const void *, ov::DWORD);
using DrawIndexedUP = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD, ov::DWORD,
                                      const void *, ov::DWORD, const void *, ov::DWORD);
using SetStream = ov::HRESULT (*)(void *, ov::UINT, void *, ov::UINT);
using SetIndices = ov::HRESULT (*)(void *, void *, ov::UINT);
using GetStream = ov::HRESULT (*)(void *, ov::UINT, void **, ov::UINT *);
using GetIndices = ov::HRESULT (*)(void *, void **, ov::UINT *);
using Lock89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void **, ov::DWORD);
using Unlock = ov::HRESULT (*)(void *);
using GetBufferType = ov::DWORD (*)(void *);
using GetBufferDesc = ov::HRESULT (*)(void *, void *);
using GetSurfaceDesc = ov::HRESULT (*)(void *, void *);
using SetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, const void *, ov::DWORD, ov::DWORD);
using GetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, void *, ov::DWORD *);

// Literal SDK IIDs, also used as private-data tag values.
const ov::Guid kIidDevice8 = {0x7385e5df, 0x8fe8, 0x41d5, {0x86, 0xb6, 0xd7, 0xb4, 0x85, 0x47, 0xb6, 0xcf}};
const ov::Guid kIidTexture8 = {0xe4cdd575, 0x2866, 0x4f01, {0xb1, 0x2e, 0x7e, 0xec, 0xe1, 0xec, 0x93, 0x58}};
const ov::Guid kIidSurface8 = {0xb96eebca, 0xb326, 0x4ea5, {0x88, 0x2f, 0x2f, 0xf5, 0xba, 0xe0, 0x21, 0xdd}};
const ov::Guid kIidVertexBuffer8 = {0x8aeeeac7, 0x05f9, 0x44d4, {0xb5, 0x91, 0, 0x0b, 0x0d, 0xf1, 0xcb, 0x95}};
constexpr ov::DWORD kD3DSPD_IUNKNOWN = 0x1; // d3d8.h
constexpr ov::DWORD kD3DFMT_D16 = 80;
constexpr ov::DWORD kD3DFMT_D24S8 = 75;
constexpr ov::DWORD kD3DMULTISAMPLE_2_SAMPLES = 2; // d3d8types.h; D3D9 uses 1
constexpr char kSoftwareDriver8[] = "OpenVoodoo software rasterizer";
constexpr char kSoftwareDescription8[] = "OpenVoodoo D3D8 software adapter";

const int d3d8Arity[] = {2, 0, 0, 1, 0, 3, 1, 3, 2, 5, 6, 5, 5, 3, 1, 6};
const int dev8Arity[97] = {
    2, 0, 0, 0, 0, 1, 1, 1, 1, 1,
    3, 3, 1, 2, 1, 4, 3, 1, 2, 1,
    7, 8, 6, 5, 5, 6, 5, 4, 5, 2,
    1, 2, 1, 1, 0, 0, 6, 2, 2, 2,
    1, 1, 1, 1, 2, 2, 2, 2, 2, 2,
    2, 2, 0, 1, 1, 1, 1, 2, 1, 1,
    2, 2, 3, 3, 1, 3, 2, 2, 1, 1,
    3, 5, 4, 8, 5, 4, 1, 1, 1, 3,
    3, 3, 3, 3, 3, 2, 2, 2, 1, 1,
    1, 3, 3, 3, 3, 3, 1};
const int tex8Arity[] = {2, 0, 0, 1, 4, 3, 1, 1, 0, 0, 0, 1, 0, 0, 2, 2, 4, 1, 1};
const int surface8Arity[] = {2, 0, 0, 1, 4, 3, 1, 2, 1, 3, 0};
const int buffer8Arity[] = {2, 0, 0, 1, 4, 3, 1, 1, 0, 0, 0, 4, 0, 1};

void checkVtable(void *face, const int *arity, size_t count, const char *name) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  for (size_t i = 0; i < count; ++i) {
    assert((*vtable)[i] != nullptr && "D3D8 vtable slot must not be null");
    for (int candidate = 0; candidate <= 10; ++candidate) {
      if ((*vtable)[i] != ov::compat::stubFor(candidate))
        continue;
      if (candidate != arity[i])
        std::fprintf(stderr, "%s slot %zu arity %d, expected %d\n", name, i, candidate, arity[i]);
      assert(candidate == arity[i] && "D3D8 stub arity must match the real interface");
      break;
    }
  }
}

void testLayout() {
  const ov::Guid d3d8 = {0x1dd9e8da, 0x1c77, 0x4d40, {0xb0, 0xcf, 0x98, 0xfe, 0xfd, 0xff, 0x95, 0x12}};
  assert(ov::abi::IID_IDirect3D8 == d3d8);
  assert(ov::abi::IID_IDirect3DDevice8 == kIidDevice8);
  assert(ov::abi::IID_IDirect3DTexture8 == kIidTexture8);
  assert(ov::abi::IID_IDirect3DSurface8 == kIidSurface8);
  assert(ov::abi::IID_IDirect3DVertexBuffer8 == kIidVertexBuffer8);
  assert(ov::abi::D3D_SDK_VERSION_8 == 220);
  assert(ov::abi::D3DENUM_NO_WHQL_LEVEL == 2 && ov::abi::D3DMULTISAMPLE_NONE == 0);
  static_assert(sizeof(ov::abi::D3DAdapterIdentifier8) == 1072, "D3DADAPTER_IDENTIFIER8 layout");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, driver) == 0, "driver offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, description) == 512, "description offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, driverVersion) == 1024, "version offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, vendorId) == 1032, "vendor offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, deviceId) == 1036, "device offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, subSysId) == 1040, "subsystem offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, revision) == 1044, "revision offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, deviceIdentifier) == 1048, "GUID offset");
  static_assert(offsetof(ov::abi::D3DAdapterIdentifier8, whqlLevel) == 1064, "WHQL offset");

  assert(sizeof(ov::abi::D3DMatrix) == 64);
  assert(sizeof(ov::abi::D3DViewport) == 24);
  assert(sizeof(ov::abi::D3DMaterial7) == 68);
  assert(sizeof(ov::abi::D3DLight7) == 104);
  assert(sizeof(ov::abi::D3DSurfaceDesc8) == 32);
  assert(sizeof(ov::Rect) == 16);
  assert(sizeof(ov::abi::D3DLockedRect) == (sizeof(void *) == 8 ? 16u : 8u));
  assert(ov::abi::D3DFVF_XYZ == 0x002 && ov::abi::D3DFVF_XYZRHW == 0x004 &&
         ov::abi::D3DFVF_DIFFUSE == 0x040);
  assert(ov::abi::D3DPT_TRIANGLELIST == 4 && ov::abi::D3DPT_TRIANGLESTRIP == 5 &&
         ov::abi::D3DPT_TRIANGLEFAN == 6);
  // d3d_abi.h keeps the D3D7 value; D3D8 calls use the real value locally.
  assert(ov::abi::D3DRS_ALPHAREF == 16);
}

bool zeroTail(const char *text, size_t from) {
  for (size_t i = from; i < 512; ++i)
    if (text[i] != 0)
      return false;
  return true;
}

void testAdapterQueries(void *d3d8) {
  auto **vtable = reinterpret_cast<Fn **>(d3d8);
  const size_t implementedSlots[] = {5, 6, 7, 11, 12, 14};
  for (size_t slot : implementedSlots)
    for (int arity = 0; arity <= 10; ++arity)
      assert((*vtable)[slot] != ov::compat::stubFor(arity) && "adapter query must not be a stub");

  const auto identifier = method<GetAdapterIdentifier8>(d3d8, 5);
  ov::abi::D3DAdapterIdentifier8 id{};
  std::memset(&id, 0xcc, sizeof(id));
  assert(identifier(d3d8, 0, ov::abi::D3DENUM_NO_WHQL_LEVEL, &id) == ov::S_OK);
  assert(std::strcmp(id.driver, kSoftwareDriver8) == 0);
  assert(std::strcmp(id.description, kSoftwareDescription8) == 0);
  assert(zeroTail(id.driver, std::strlen(kSoftwareDriver8)));
  assert(zeroTail(id.description, std::strlen(kSoftwareDescription8)));
  assert(id.driverVersion == 0);
  assert(id.vendorId == 0 && id.deviceId == 0 && id.subSysId == 0 && id.revision == 0);
  assert(id.deviceIdentifier == ov::Guid{} && "no hardware identity");
  assert(id.whqlLevel == 0);
  const ov::u8 *idBytes = reinterpret_cast<const ov::u8 *>(&id);
  for (size_t i = sizeof(ov::abi::D3DAdapterIdentifier8) - 4; i < sizeof(id); ++i)
    assert(idBytes[i] == 0 && "tail padding must be zeroed");

  ov::abi::D3DAdapterIdentifier8 rejected{};
  std::memset(&rejected, 0x5a, sizeof(rejected));
  const ov::abi::D3DAdapterIdentifier8 untouched = rejected;
  assert(identifier(d3d8, 1, 0, &rejected) == ov::abi::D3DERR_INVALIDCALL);
  assert(identifier(d3d8, 0, 1, &rejected) == ov::abi::D3DERR_INVALIDCALL);
  assert(identifier(d3d8, 0, 0, nullptr) == ov::E_INVALIDARG);
  assert(std::memcmp(&rejected, &untouched, sizeof(rejected)) == 0);

  const auto modeCount = method<GetAdapterModeCount8>(d3d8, 6);
  assert(modeCount(d3d8, 0) == 1);
  assert(modeCount(d3d8, 1) == 0);

  const auto enumModes = method<EnumAdapterModes8>(d3d8, 7);
  struct ExpectedMode {
    ov::UINT width;
    ov::UINT height;
    ov::UINT refreshRate;
    ov::DWORD format;
  };
  const ExpectedMode expected[] = {{640, 480, 60, ov::abi::D3DFMT_A8R8G8B8}};
  size_t visits = 0;
  for (ov::UINT index = 0; index < modeCount(d3d8, 0); ++index) {
    ov::abi::D3DDisplayMode mode{0xdeadbeefu, 0xdeadbeefu, 0xdeadbeefu, 0xdeadbeefu};
    assert(enumModes(d3d8, 0, index, &mode) == ov::S_OK);
    assert(visits < sizeof(expected) / sizeof(expected[0]));
    assert(mode.width == expected[visits].width && mode.height == expected[visits].height &&
           mode.refreshRate == expected[visits].refreshRate &&
           mode.format == expected[visits].format);
    ++visits;
  }
  assert(visits == 1 && visits == sizeof(expected) / sizeof(expected[0]));

  ov::abi::D3DDisplayMode rejectedMode{0x5a5a5a5au, 0x5a5a5a5au, 0x5a5a5a5au, 0x5a5a5a5au};
  const ov::abi::D3DDisplayMode untouchedMode = rejectedMode;
  assert(enumModes(d3d8, 0, 1, &rejectedMode) == ov::abi::D3DERR_INVALIDCALL);
  assert(enumModes(d3d8, 1, 0, &rejectedMode) == ov::abi::D3DERR_INVALIDCALL);
  assert(enumModes(d3d8, 0, 0, nullptr) == ov::E_INVALIDARG);
  assert(std::memcmp(&rejectedMode, &untouchedMode, sizeof(rejectedMode)) == 0);

  const auto checkMultiSample = method<CheckMultiSample8>(d3d8, 11);
  assert(checkMultiSample(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_A8R8G8B8, 1,
                          ov::abi::D3DMULTISAMPLE_NONE) == ov::S_OK);
  assert(checkMultiSample(d3d8, 0, ov::abi::D3DDEVTYPE_REF, ov::abi::D3DFMT_X8R8G8B8, 0,
                          ov::abi::D3DMULTISAMPLE_NONE) == ov::S_OK);
  assert(checkMultiSample(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_A8R8G8B8, 1,
                          kD3DMULTISAMPLE_2_SAMPLES) == ov::abi::D3DERR_NOTAVAILABLE);
  assert(checkMultiSample(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_R5G6B5, 0,
                          ov::abi::D3DMULTISAMPLE_NONE) == ov::abi::D3DERR_NOTAVAILABLE);
  assert(checkMultiSample(d3d8, 1, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_A8R8G8B8, 1,
                          ov::abi::D3DMULTISAMPLE_NONE) == ov::abi::D3DERR_INVALIDCALL);
  assert(checkMultiSample(d3d8, 0, 99, ov::abi::D3DFMT_A8R8G8B8, 1,
                          ov::abi::D3DMULTISAMPLE_NONE) == ov::abi::D3DERR_INVALIDCALL);

  const auto checkDepthStencil = method<CheckDepthStencil8>(d3d8, 12);
  assert(checkDepthStencil(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_A8R8G8B8,
                           ov::abi::D3DFMT_A8R8G8B8, kD3DFMT_D16) ==
         ov::abi::D3DERR_NOTAVAILABLE);
  assert(checkDepthStencil(d3d8, 0, ov::abi::D3DDEVTYPE_REF, ov::abi::D3DFMT_X8R8G8B8,
                           ov::abi::D3DFMT_X8R8G8B8, kD3DFMT_D24S8) ==
         ov::abi::D3DERR_NOTAVAILABLE);
  assert(checkDepthStencil(d3d8, 1, ov::abi::D3DDEVTYPE_HAL, ov::abi::D3DFMT_A8R8G8B8,
                           ov::abi::D3DFMT_A8R8G8B8, kD3DFMT_D16) ==
         ov::abi::D3DERR_INVALIDCALL);
  assert(checkDepthStencil(d3d8, 0, 99, ov::abi::D3DFMT_A8R8G8B8, ov::abi::D3DFMT_A8R8G8B8,
                           kD3DFMT_D16) == ov::abi::D3DERR_INVALIDCALL);

  const auto monitor = method<GetAdapterMonitor8>(d3d8, 14);
  assert(monitor(d3d8, 0) == nullptr && "no monitor handle is available");
  assert(monitor(d3d8, 1) == nullptr);
}

struct Vertex {
  float x;
  float y;
  float z;
  ov::u32 color;
};

ov::abi::D3DPresentParameters presentParameters() {
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.backBufferCount = 1;
  pp.windowed = 1;
  return pp;
}

void testBackendAndDevice(void *device) {
  ov::Backend *backend = ov::d3d::d3d8Backend(device);
  assert(backend != nullptr);
  ov::BackendKind expectedKind = ov::BackendKind::Software;
  const char *expectedReason = nullptr;
  auto expected = ov::createBestBackend(&expectedKind, &expectedReason);
  assert(expected != nullptr);
  assert(backend->kind() == expectedKind && backend->kind() == expected->kind());
  assert(backend->available() == expected->available());
  if (expectedKind == ov::BackendKind::Software)
    assert(backend->unavailableReason() != nullptr);
  else
    assert(backend->unavailableReason() == nullptr);
  assert(backend->frontSurface() != nullptr);
  assert(backend->frontSurface()->width() == 64 && backend->frontSurface()->height() == 64);

  assert(method<NoArgs>(device, 3)(device) == ov::S_OK);
  assert(method<NoArgsUint>(device, 4)(device) > 0);

  struct Caps {
    ov::u32 size;
    ov::u8 rest[1020];
  } caps{};
  caps.size = sizeof(Caps);
  assert(method<GetCaps>(device, 7)(device, &caps) == ov::S_OK);
  assert(caps.size == sizeof(Caps));
  for (size_t i = 0; i < sizeof(caps.rest); ++i)
    assert(caps.rest[i] == 0 && "D3D8 caps must not advertise hardware support");

  struct Creation {
    ov::UINT adapter;
    ov::UINT type;
    void *window;
    ov::DWORD flags;
  } creation{};
  assert(method<GetCreation>(device, 9)(device, &creation) == ov::S_OK);
  assert(creation.adapter == 0 && creation.type == ov::abi::D3DDEVTYPE_HAL);
  assert(creation.flags == ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING);

  assert(method<Present>(device, 15)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);
  void *backBuffer = nullptr;
  assert(method<GetBackBuffer>(device, 16)(device, 0, 0, &backBuffer) == ov::S_OK);
  void *backDevice = nullptr;
  assert(method<GetDevice>(backBuffer, 3)(backBuffer, &backDevice) == ov::S_OK);
  assert(backDevice == device);
  assert(method<Release>(backDevice, 2)(backDevice) == 1);
  assert(method<Release>(backBuffer, 2)(backBuffer) == 0);

  struct RasterStatus {
    ov::BOOL inVBlank;
    ov::UINT scanLine;
  } status{};
  assert(method<GetRasterStatus>(device, 17)(device, &status) == ov::S_OK);
  assert(status.inVBlank == 0 && status.scanLine == 0);

  ov::u16 ramp[768];
  ov::u16 readback[768];
  for (size_t i = 0; i < 768; ++i)
    ramp[i] = static_cast<ov::u16>(i);
  method<SetGammaRamp>(device, 18)(device, 0, ramp);
  method<GetGammaRamp>(device, 19)(device, readback);
  assert(std::memcmp(ramp, readback, sizeof(ramp)) == 0);

  ov::DWORD passes = 0;
  assert(method<StateToken>(device, 64)(device, &passes) == ov::S_OK);
  assert(passes == 1);
  ov::u8 info[16];
  std::memset(info, 0xff, sizeof(info));
  assert(method<GetInfo>(device, 65)(device, 0, info, sizeof(info)) == ov::S_OK);
  for (ov::u8 byte : info)
    assert(byte == 0);

  ov::abi::D3DPresentParameters pp = presentParameters();
  assert(method<Reset>(device, 14)(device, &pp) == ov::S_OK);
  assert(ov::d3d::d3d8Backend(device)->frontSurface()->width() == 64);
}

void testResources(void *device) {
  void *texture = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                            &texture) == ov::S_OK);
  assert(texture != nullptr);
  checkVtable(texture, tex8Arity, 19, "IDirect3DTexture8");
  void *surface = nullptr;
  assert(method<Query>(texture, 0)(texture, ov::abi::IID_IDirect3DSurface8, &surface) == ov::S_OK);
  checkVtable(surface, surface8Arity, 11, "IDirect3DSurface8");
  struct SurfaceDesc {
    ov::u32 format;
    ov::u32 type;
    ov::u32 usage;
    ov::u32 pool;
    ov::u32 size;
    ov::u32 multiSampleType;
    ov::u32 width;
    ov::u32 height;
  } desc{};
  assert(method<GetSurfaceDesc>(surface, 8)(surface, &desc) == ov::S_OK);
  assert(desc.format == ov::abi::D3DFMT_A8R8G8B8 && desc.width == 4 && desc.height == 4);
  assert(desc.size == 64);
  assert(method<Release>(surface, 2)(surface) == 1);

  assert(method<GetBufferType>(texture, 10)(texture) == 3);
  assert(method<GetBufferType>(texture, 13)(texture) == 1);

  void *vertices = nullptr;
  assert(method<CreateBuffer>(device, 23)(device, sizeof(Vertex) * 3, 0,
                                          ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0,
                                          &vertices) == ov::S_OK);
  checkVtable(vertices, buffer8Arity, 14, "IDirect3DVertexBuffer8");
  assert(method<GetBufferType>(vertices, 10)(vertices) == 6);
  ov::u32 bufferDesc[6] = {};
  assert(method<GetBufferDesc>(vertices, 13)(vertices, bufferDesc) == ov::S_OK);
  assert(bufferDesc[0] == ov::abi::D3DFMT_A8R8G8B8 && bufferDesc[1] == 6 &&
         bufferDesc[5] == 0x042);
  void *wrongBuffer = nullptr;
  assert(method<Query>(vertices, 0)(vertices, ov::abi::IID_IDirect3DVertexBuffer9, &wrongBuffer) ==
         ov::E_NOINTERFACE);
  assert(wrongBuffer == nullptr);

  void *indices = nullptr;
  assert(method<CreateBuffer>(device, 24)(device, sizeof(ov::u16) * 3, 0, 101, 0, &indices) == ov::S_OK);
  assert(method<GetBufferType>(indices, 10)(indices) == 7);
  ov::u32 indexDesc[5] = {};
  assert(method<GetBufferDesc>(indices, 13)(indices, indexDesc) == ov::S_OK);
  assert(indexDesc[0] == 101 && indexDesc[1] == 7);

  void *invalidTexture = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 4, 4, 2, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &invalidTexture) == ov::abi::D3DERR_NOTAVAILABLE);
  assert(invalidTexture == nullptr);
  void *invalidIndex = nullptr;
  assert(method<CreateBuffer>(device, 24)(device, 6, 0, 999, 0, &invalidIndex) ==
         ov::abi::D3DERR_NOTAVAILABLE);
  assert(invalidIndex == nullptr);

  assert(method<Release>(texture, 2)(texture) == 0);
  assert(method<Release>(vertices, 2)(vertices) == 0);
  assert(method<Release>(indices, 2)(indices) == 0);
}

void clearTarget(void *device) {
  assert(method<Clear>(device, 36)(device, 0, nullptr, 1, 0xff000000, 1.0f, 0) == ov::S_OK);
}

void testDrawing(void *device) {
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  Vertex vertices[3] = {{-1, -1, 0, 0xffff0000}, {1, -1, 0, 0xffff0000}, {0, 1, 0, 0xffff0000}};
  const ov::u16 indices[3] = {0, 1, 2};
  ov::Surface *front = ov::d3d::d3d8Backend(device)->frontSurface();

  assert(method<SetShader>(device, 76)(device, fvf) == ov::S_OK);
  ov::DWORD shader = 0;
  assert(method<GetShader>(device, 77)(device, &shader) == ov::S_OK);
  assert(shader == fvf);

  clearTarget(device);
  assert(method<DrawUP>(device, 72)(device, ov::abi::D3DPT_TRIANGLELIST, 1, vertices,
                                    sizeof(Vertex)) == ov::S_OK);
  assert(front->get(32, 32).r > 0x80);

  clearTarget(device);
  assert(method<DrawIndexedUP>(device, 73)(device, ov::abi::D3DPT_TRIANGLELIST, 0, 3, 1, indices,
                                           101, vertices, sizeof(Vertex)) == ov::S_OK);
  assert(front->get(32, 32).r > 0x80);

  void *vb = nullptr;
  assert(method<CreateBuffer>(device, 23)(device, sizeof(vertices), 0, fvf, 0, &vb) == ov::S_OK);
  void *bytes = nullptr;
  assert(method<Lock89>(vb, 11)(vb, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, vertices, sizeof(vertices));
  assert(method<Unlock>(vb, 12)(vb) == ov::S_OK);
  assert(method<SetStream>(device, 83)(device, 0, vb, sizeof(Vertex)) == ov::S_OK);

  void *bound = nullptr;
  ov::UINT stride = 0;
  assert(method<GetStream>(device, 84)(device, 0, &bound, &stride) == ov::S_OK);
  assert(bound == vb && stride == sizeof(Vertex));
  assert(method<Release>(bound, 2)(bound) == 1);

  clearTarget(device);
  assert(method<Draw>(device, 70)(device, ov::abi::D3DPT_TRIANGLELIST, 0, 1) == ov::S_OK);
  assert(front->get(32, 32).r > 0x80);
  assert(method<Draw>(device, 70)(device, ov::abi::D3DPT_TRIANGLELIST, 1, 1) ==
         ov::abi::D3DERR_INVALIDCALL);

  assert(method<SetStream>(device, 83)(device, 0, nullptr, 0) == ov::S_OK);
  assert(method<Release>(vb, 2)(vb) == 0);
}

void testBoundIndices(void *device) {
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  Vertex vertices[4] = {{-10, -10, 0, 0xffff0000},
                        {-1, -1, 0, 0xffff0000},
                        {1, -1, 0, 0xffff0000},
                        {0, 1, 0, 0xffff0000}};
  const ov::u16 indices[3] = {0, 1, 2};
  ov::Surface *front = ov::d3d::d3d8Backend(device)->frontSurface();

  assert(method<SetShader>(device, 76)(device, fvf) == ov::S_OK);
  void *vb = nullptr;
  assert(method<CreateBuffer>(device, 23)(device, sizeof(vertices), 0, fvf, 0, &vb) == ov::S_OK);
  void *bytes = nullptr;
  assert(method<Lock89>(vb, 11)(vb, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, vertices, sizeof(vertices));
  assert(method<Unlock>(vb, 12)(vb) == ov::S_OK);
  assert(method<SetStream>(device, 83)(device, 0, vb, sizeof(Vertex)) == ov::S_OK);

  void *ib = nullptr;
  assert(method<CreateBuffer>(device, 24)(device, sizeof(indices), 0, 101, 0, &ib) == ov::S_OK);
  assert(method<Lock89>(ib, 11)(ib, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, indices, sizeof(indices));
  assert(method<Unlock>(ib, 12)(ib) == ov::S_OK);
  assert(method<SetIndices>(device, 85)(device, ib, 1) == ov::S_OK);

  const auto drawIndexed = method<DrawIndexed>(device, 71);
  void *bound = nullptr;
  ov::UINT base = 0;
  assert(method<GetIndices>(device, 86)(device, &bound, &base) == ov::S_OK);
  assert(bound == ib && base == 1);
  assert(method<Release>(bound, 2)(bound) == 1);

  ov::DWORD token = 0;
  assert(method<CreateStateBlock>(device, 57)(device, ov::abi::D3DSBT_ALL, &token) == ov::S_OK);
  assert(token != 0);

  clearTarget(device);
  assert(drawIndexed(device, ov::abi::D3DPT_TRIANGLELIST, 1, 3, 0, 1) == ov::S_OK);
  assert(front->get(32, 32).r > 0x80);

  assert(method<SetIndices>(device, 85)(device, vb, 0) == ov::abi::D3DERR_INVALIDCALL);
  bound = nullptr;
  base = 0;
  assert(method<GetIndices>(device, 86)(device, &bound, &base) == ov::S_OK);
  assert(bound == ib && base == 1);
  assert(method<Release>(bound, 2)(bound) == 2);

  assert(method<SetIndices>(device, 85)(device, nullptr, 7) == ov::S_OK);
  bound = ib;
  base = 0;
  assert(method<GetIndices>(device, 86)(device, &bound, &base) == ov::S_OK);
  assert(bound == nullptr && base == 7);
  clearTarget(device);
  assert(drawIndexed(device, ov::abi::D3DPT_TRIANGLELIST, 1, 3, 0, 1) ==
         ov::abi::D3DERR_INVALIDCALL);

  assert(method<StateHandle>(device, 54)(device, token) == ov::S_OK);
  bound = nullptr;
  base = 0;
  assert(method<GetIndices>(device, 86)(device, &bound, &base) == ov::S_OK);
  assert(bound == ib && base == 1);
  assert(method<Release>(bound, 2)(bound) == 2);
  clearTarget(device);
  assert(drawIndexed(device, ov::abi::D3DPT_TRIANGLELIST, 1, 3, 0, 1) == ov::S_OK);
  assert(front->get(32, 32).r > 0x80);

  assert(method<StateHandle>(device, 56)(device, token) == ov::S_OK);
  assert(method<SetStream>(device, 83)(device, 0, nullptr, 0) == ov::S_OK);
  assert(method<SetIndices>(device, 85)(device, nullptr, 0) == ov::S_OK);
  assert(method<Release>(vb, 2)(vb) == 0);
  assert(method<Release>(ib, 2)(ib) == 0);
}

void testStateBlocks(void *device) {
  void *texture = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                            &texture) == ov::S_OK);
  void *vb = nullptr;
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  Vertex vertices[3] = {{-1, -1, 0, 0xffff0000}, {1, -1, 0, 0xffff0000}, {0, 1, 0, 0xffff0000}};
  assert(method<CreateBuffer>(device, 23)(device, sizeof(vertices), 0, fvf, 0, &vb) == ov::S_OK);
  void *bytes = nullptr;
  assert(method<Lock89>(vb, 11)(vb, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, vertices, sizeof(vertices));
  assert(method<Unlock>(vb, 12)(vb) == ov::S_OK);
  ov::abi::D3DMatrix world{};
  world.m[0][0] = 2;
  ov::abi::D3DMatrix view{};
  view.m[1][1] = 3;
  ov::abi::D3DMatrix projection{};
  projection.m[2][2] = 4;
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_WORLD, &world) == ov::S_OK);
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_VIEW, &view) == ov::S_OK);
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_PROJECTION, &projection) == ov::S_OK);
  const ov::abi::D3DViewport savedViewport{1, 2, 16, 17, 0.25f, 0.75f};
  assert(method<SetViewport>(device, 40)(device, &savedViewport) == ov::S_OK);
  ov::abi::D3DMaterial7 material{};
  material.diffuse = {1, 0, 0, 1};
  assert(method<SetMaterial>(device, 42)(device, &material) == ov::S_OK);
  ov::abi::D3DLight7 light{};
  light.type = ov::abi::D3DLIGHT_DIRECTIONAL;
  light.diffuse = {0, 1, 0, 1};
  light.direction = {0, 0, -1};
  assert(method<SetLight>(device, 44)(device, 0, &light) == ov::S_OK);
  assert(method<LightEnable>(device, 46)(device, 0, 1) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 24, 0x80) == ov::S_OK);
  assert(method<StageSet>(device, 63)(device, 0, ov::abi::D3DTSS_CONSTANT, 77) == ov::S_OK);
  assert(method<SetTexture>(device, 61)(device, 0, texture) == ov::S_OK);
  assert(method<SetStream>(device, 83)(device, 0, vb, sizeof(Vertex)) == ov::S_OK);

  ov::DWORD token = 0;
  assert(method<CreateStateBlock>(device, 57)(device, ov::abi::D3DSBT_ALL, &token) == ov::S_OK);
  assert(token != 0);

  const ov::abi::D3DMatrix identity{};
  ov::abi::D3DMatrix mutated = identity;
  mutated.m[0][0] = 9;
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_WORLD, &mutated) == ov::S_OK);
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_VIEW, &mutated) == ov::S_OK);
  assert(method<SetTransform>(device, 37)(device, ov::abi::D3DTS_PROJECTION, &mutated) == ov::S_OK);
  const ov::abi::D3DViewport otherViewport{3, 4, 8, 9, 0, 1};
  assert(method<SetViewport>(device, 40)(device, &otherViewport) == ov::S_OK);
  assert(method<LightEnable>(device, 46)(device, 0, 0) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 24, 0) == ov::S_OK);
  assert(method<StageSet>(device, 63)(device, 0, ov::abi::D3DTSS_CONSTANT, 0) == ov::S_OK);
  assert(method<SetTexture>(device, 61)(device, 0, nullptr) == ov::S_OK);
  assert(method<SetStream>(device, 83)(device, 0, nullptr, 0) == ov::S_OK);
  void *boundNull = texture;
  assert(method<GetTexture>(device, 60)(device, 0, &boundNull) == ov::S_OK);
  assert(boundNull == nullptr);
  void *boundStreamNull = vb;
  ov::UINT nullStride = 99;
  assert(method<GetStream>(device, 84)(device, 0, &boundStreamNull, &nullStride) == ov::S_OK);
  assert(boundStreamNull == nullptr);
  assert(nullStride == 0);

  assert(method<StateHandle>(device, 54)(device, token) == ov::S_OK);

  ov::abi::D3DMatrix readback{};
  assert(method<GetTransform>(device, 38)(device, ov::abi::D3DTS_WORLD, &readback) == ov::S_OK);
  assert(readback.m[0][0] == 2);
  assert(method<GetTransform>(device, 38)(device, ov::abi::D3DTS_VIEW, &readback) == ov::S_OK);
  assert(readback.m[1][1] == 3);
  assert(method<GetTransform>(device, 38)(device, ov::abi::D3DTS_PROJECTION, &readback) == ov::S_OK);
  assert(readback.m[2][2] == 4);

  ov::abi::D3DViewport viewport{};
  assert(method<GetViewport>(device, 41)(device, &viewport) == ov::S_OK);
  assert(viewport.x == savedViewport.x && viewport.y == savedViewport.y &&
         viewport.width == savedViewport.width && viewport.height == savedViewport.height);
  ov::BOOL enabled = 0;
  assert(method<GetLightEnable>(device, 47)(device, 0, &enabled) == ov::S_OK);
  assert(enabled == 1);
  ov::abi::D3DLight7 savedLight{};
  assert(method<GetLight>(device, 45)(device, 0, &savedLight) == ov::S_OK);
  assert(savedLight.diffuse.g == 1);
  ov::DWORD value = 0;
  assert(method<GetRenderState>(device, 51)(device, 24, &value) == ov::S_OK);
  assert(value == 0x80);
  assert(method<StageGet>(device, 62)(device, 0, ov::abi::D3DTSS_CONSTANT, &value) == ov::S_OK);
  assert(value == 77);

  void *boundTexture = nullptr;
  assert(method<GetTexture>(device, 60)(device, 0, &boundTexture) == ov::S_OK);
  assert(boundTexture == texture);
  assert(method<Release>(boundTexture, 2)(boundTexture) == 3);
  void *boundStream = nullptr;
  ov::UINT stride = 0;
  assert(method<GetStream>(device, 84)(device, 0, &boundStream, &stride) == ov::S_OK);
  assert(boundStream == vb && stride == sizeof(Vertex));
  assert(method<Release>(boundStream, 2)(boundStream) == 2);
  void *badStream = reinterpret_cast<void *>(1);
  ov::UINT badStride = 123;
  assert(method<GetStream>(device, 84)(device, 1, &badStream, &badStride) == ov::abi::D3DERR_INVALIDCALL);
  assert(method<SetStream>(device, 83)(device, 1, vb, sizeof(Vertex)) == ov::abi::D3DERR_INVALIDCALL);

  ov::BackendState backendState{};
  assert(ov::d3d::d3d8Backend(device)->saveState(&backendState) == ov::Status::Ok);
  assert(backendState.world.m[0] == 2 && backendState.view.m[5] == 3 &&
         backendState.projection.m[10] == 4);
  assert(backendState.viewport.left == 1 && backendState.viewport.top == 2);
  assert(backendState.lightEnabled[0] && backendState.texture != 0);

  assert(method<StateHandle>(device, 55)(device, token) == ov::S_OK);
  assert(method<GetRenderState>(device, 51)(device, 24, &value) == ov::S_OK);
  assert(value == 0x80);
  assert(method<StateHandle>(device, 56)(device, token) == ov::S_OK);
  assert(method<StateHandle>(device, 56)(device, token) == ov::abi::D3DERR_INVALIDCALL);

  assert(method<SetStream>(device, 83)(device, 0, nullptr, 0) == ov::S_OK);
  assert(method<SetTexture>(device, 61)(device, 0, nullptr) == ov::S_OK);
  assert(method<Release>(texture, 2)(texture) == 0);
  assert(method<Release>(vb, 2)(vb) == 0);
}

ov::ULONG refCount(void *face) {
  const ov::ULONG afterAdd = method<AddRef>(face, 1)(face);
  assert(method<Release>(face, 2)(face) == afterAdd - 1);
  return afterAdd - 1;
}

void testPrivateDataOn(void *face, void *firstInterface, void *secondInterface, const char *name) {
  const auto set = method<SetPrivateData>(face, 4);
  const auto get = method<GetPrivateData>(face, 5);
  const ov::Guid binaryTag = kIidTexture8;
  const ov::Guid interfaceTag = kIidVertexBuffer8;
  const ov::Guid absentTag = kIidSurface8;

  ov::DWORD size = 0;
  assert(get(face, binaryTag, nullptr, &size) == ov::E_FAIL && "absent GUID");
  assert(get(face, binaryTag, nullptr, nullptr) == ov::E_INVALIDARG && "null size");
  assert(set(face, binaryTag, nullptr, 4, 0) == ov::E_INVALIDARG && "null data");

  const ov::u8 payload[] = {0xde, 0xad, 0xbe, 0xef, 0x42};
  ov::u8 output[8];
  std::memset(output, 0xcc, sizeof(output));
  assert(set(face, binaryTag, payload, sizeof(payload), 0) == ov::S_OK);
  assert(get(face, binaryTag, nullptr, &size) == ov::S_OK && size == sizeof(payload));
  size = sizeof(output);
  assert(get(face, binaryTag, output, &size) == ov::S_OK && size == sizeof(payload));
  assert(std::memcmp(output, payload, sizeof(payload)) == 0 && "binary round trip");
  assert(output[sizeof(payload)] == 0xcc && "no overrun");
  size = sizeof(payload) - 1;
  assert(get(face, binaryTag, output, &size) == ov::E_INVALIDARG && size == sizeof(payload));

  const ov::u8 replacement[] = {0x11, 0x22};
  assert(set(face, binaryTag, replacement, sizeof(replacement), 0) == ov::S_OK);
  std::memset(output, 0xcc, sizeof(output));
  size = sizeof(output);
  assert(get(face, binaryTag, output, &size) == ov::S_OK && size == sizeof(replacement));
  assert(std::memcmp(output, replacement, sizeof(replacement)) == 0 && "replacement");
  assert(output[sizeof(replacement)] == 0xcc && "replacement shrinks data");
  assert(set(face, binaryTag, nullptr, 0, 0) == ov::S_OK);
  assert(get(face, binaryTag, nullptr, &size) == ov::E_FAIL && "zero-size clear");
  assert(set(face, binaryTag, payload, sizeof(payload), 0) == ov::S_OK);
  assert(set(face, binaryTag, payload, 0, 0) == ov::S_OK);
  assert(get(face, binaryTag, nullptr, &size) == ov::E_FAIL && "zero-length clear");

  assert(name != nullptr);
  assert(refCount(firstInterface) == 1);
  assert(refCount(secondInterface) == 1);
  void *value = firstInterface;
  assert(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  assert(refCount(firstInterface) == 2 && "SetPrivateData AddRef");
  assert(set(face, interfaceTag, &value, 3, kD3DSPD_IUNKNOWN) == ov::E_INVALIDARG);
  assert(refCount(firstInterface) == 2 && "bad size keeps prior value");
  assert(get(face, absentTag, nullptr, &size) == ov::E_FAIL);

  void *retrieved = nullptr;
  size = sizeof(retrieved);
  assert(get(face, interfaceTag, &retrieved, &size) == ov::S_OK && size == sizeof(void *));
  assert(retrieved == firstInterface && "interface bytes");
  assert(refCount(firstInterface) == 3 && "GetPrivateData AddRef");
  assert(method<Release>(retrieved, 2)(retrieved) == 2);
  assert(refCount(firstInterface) == 2);

  value = secondInterface;
  assert(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  assert(refCount(firstInterface) == 1 && "replacement releases old interface");
  assert(refCount(secondInterface) == 2);
  retrieved = nullptr;
  size = sizeof(retrieved);
  assert(get(face, interfaceTag, &retrieved, &size) == ov::S_OK && retrieved == secondInterface);
  assert(refCount(secondInterface) == 3);
  assert(method<Release>(retrieved, 2)(retrieved) == 2);

  void *nullInterface = nullptr;
  assert(set(face, interfaceTag, &nullInterface, sizeof(nullInterface), kD3DSPD_IUNKNOWN) == ov::S_OK);
  assert(refCount(secondInterface) == 1 && "null interface clears");
  assert(get(face, interfaceTag, nullptr, &size) == ov::E_FAIL);
  value = firstInterface;
  assert(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  assert(set(face, interfaceTag, nullptr, 0, kD3DSPD_IUNKNOWN) == ov::S_OK);
  assert(refCount(firstInterface) == 1 && "zero-size interface clear");
  assert(get(face, interfaceTag, nullptr, &size) == ov::E_FAIL);
}

void testPrivateData() {
  ov::abi::D3DPresentParameters pp = presentParameters();
  void *d3d = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  assert(d3d != nullptr);
  void *device = nullptr;
  assert(method<CreateDevice>(d3d, 15)(d3d, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                       ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                       &device) == ov::S_OK);
  void *texture = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &texture) == ov::S_OK);
  void *surface = nullptr;
  assert(method<Query>(texture, 0)(texture, ov::abi::IID_IDirect3DSurface8, &surface) == ov::S_OK);
  void *buffer = nullptr;
  assert(method<CreateBuffer>(device, 23)(device, 12, 0,
                                          ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0,
                                          &buffer) == ov::S_OK);
  void *first = nullptr;
  void *second = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &first) == ov::S_OK);
  assert(method<CreateTexture>(device, 20)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &second) == ov::S_OK);

  testPrivateDataOn(texture, first, second, "texture");
  testPrivateDataOn(surface, first, second, "surface");
  testPrivateDataOn(buffer, first, second, "buffer");

  assert(method<Release>(surface, 2)(surface) == 1);
  assert(method<Release>(texture, 2)(texture) == 0);
  assert(method<Release>(buffer, 2)(buffer) == 0);
  assert(method<Release>(first, 2)(first) == 0);
  assert(method<Release>(second, 2)(second) == 0);
  assert(method<Release>(device, 2)(device) == 0);
  assert(method<Release>(d3d, 2)(d3d) == 0);
}

struct FakeBackend final : ov::Backend {
  ov::BackendKind kind() const override { return ov::BackendKind::Vulkan; }
  ov::Status initialize(const ov::BackendDesc &) override {
    ++initializeCalls;
    return ov::Status::Ok;
  }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  ov::Status createTexture(int, int, ov::PixelFormat, const void *, ov::u64 *handle) override {
    ++createTextureCalls;
    *handle = nextHandle_++;
    return ov::Status::Ok;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void *, size_t, ov::u64 *handle) override {
    ++createBufferCalls;
    *handle = nextHandle_++;
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(ov::u64, const void *data, size_t bytes) override {
    ++updateBufferCalls;
    if (data && bytes)
      lastBufferBytes.assign(static_cast<const ov::u8 *>(data),
                             static_cast<const ov::u8 *>(data) + bytes);
    else
      lastBufferBytes.clear();
    return ov::Status::Ok;
  }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }

  ov::Status saveState(ov::BackendState *state) const override {
    ++saveStateCalls;
    if (state)
      *state = state_;
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &state) override {
    ++restoreStateCalls;
    state_ = state;
    return ov::Status::Ok;
  }

  ov::Status clear(const ov::Color &, float) override {
    ++clearCalls;
    return ov::Status::Ok;
  }
  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *vertices, size_t count,
                  ov::u64 buffer, const ov::u32 *indices, size_t indexCount) override {
    ++drawCalls;
    lastPrimitive = primitive;
    lastVertexBuffer = buffer;
    lastVertices.clear();
    if (vertices && count)
      lastVertices.assign(vertices, vertices + count);
    lastIndices.clear();
    if (indices && indexCount)
      lastIndices.assign(indices, indices + indexCount);
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++presentCalls;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override { return nullptr; }

  int initializeCalls = 0;
  int createTextureCalls = 0;
  int createBufferCalls = 0;
  int updateBufferCalls = 0;
  int clearCalls = 0;
  int drawCalls = 0;
  int presentCalls = 0;
  mutable int saveStateCalls = 0;
  int restoreStateCalls = 0;
  ov::u64 nextHandle_ = 1;
  ov::BackendState state_{};
  std::vector<ov::u8> lastBufferBytes;
  ov::BackendPrimitive lastPrimitive = ov::BackendPrimitive::PointList;
  ov::u64 lastVertexBuffer = 0;
  std::vector<ov::BackendVertex> lastVertices;
  std::vector<ov::u32> lastIndices;
};

FakeBackend *fakeBackendInstance = nullptr;

std::unique_ptr<ov::Backend> fakeBackendFactory(ov::BackendKind *kind, const char **reason) {
  *kind = ov::BackendKind::Vulkan;
  *reason = nullptr;
  auto backend = std::make_unique<FakeBackend>();
  fakeBackendInstance = backend.get();
  return backend;
}

void testChildMethodsAfterDeviceRelease() {
  using UpdateTexture = ov::HRESULT (*)(void *, void *, void *);
  using AddDirtyRect = ov::HRESULT (*)(void *, const ov::Rect *);

  void *localD3D = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  assert(localD3D != nullptr);
  ov::abi::D3DPresentParameters pp = presentParameters();
  void *owner = nullptr;
  assert(method<CreateDevice>(localD3D, 15)(localD3D, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                            ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                            &owner) == ov::S_OK);
  void *caller = nullptr;
  assert(method<CreateDevice>(localD3D, 15)(localD3D, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                            ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                            &caller) == ov::S_OK);

  void *texture = nullptr;
  assert(method<CreateTexture>(owner, 20)(owner, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                          &texture) == ov::S_OK);
  void *surface = nullptr;
  assert(method<Query>(texture, 0)(texture, ov::abi::IID_IDirect3DSurface8, &surface) == ov::S_OK);
  void *buffer = nullptr;
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  assert(method<CreateBuffer>(owner, 23)(owner, 4, 0, fvf, 0, &buffer) == ov::S_OK);
  assert(method<Release>(owner, 2)(owner) == 0);

  // Children must skip backend calls once the shared alive flag is cleared.
  assert(method<Unlock>(surface, 10)(surface) == ov::S_OK);
  const ov::Rect dirty{0, 0, 4, 4};
  assert(method<AddDirtyRect>(texture, 18)(texture, &dirty) == ov::E_FAIL);
  assert(method<UpdateTexture>(caller, 29)(caller, texture, texture) ==
         ov::abi::D3DERR_INVALIDCALL);

  assert(method<Release>(buffer, 2)(buffer) == 0);
  assert(method<Release>(surface, 2)(surface) == 1);
  assert(method<Release>(texture, 2)(texture) == 0);
  assert(method<Release>(caller, 2)(caller) == 0);
  assert(method<Release>(localD3D, 2)(localD3D) == 0);
}

void testInjectedBackend() {
  fakeBackendInstance = nullptr;
  ov::d3d::setD3D8BackendFactoryForTests(fakeBackendFactory);
  void *localD3D = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  assert(localD3D != nullptr);
  ov::abi::D3DPresentParameters pp = presentParameters();
  void *device = nullptr;
  assert(method<CreateDevice>(localD3D, 15)(localD3D, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                           ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                           &device) == ov::S_OK);
  assert(fakeBackendInstance != nullptr);
  ov::Backend *backend = ov::d3d::d3d8Backend(device);
  assert(backend->kind() == ov::BackendKind::Vulkan);
  assert(backend->available());
  assert(backend->unavailableReason() == nullptr);
  assert(backend->frontSurface() != nullptr);
  assert(fakeBackendInstance->initializeCalls == 1);
  assert(fakeBackendInstance->restoreStateCalls > 0);

  void *texture = nullptr;
  assert(method<CreateTexture>(device, 20)(device, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &texture) == ov::S_OK);
  assert(fakeBackendInstance->createTextureCalls == 1);
  void *vertexBuffer = nullptr;
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  assert(method<CreateBuffer>(device, 23)(device, sizeof(Vertex) * 3, 0, fvf, 0, &vertexBuffer) ==
         ov::S_OK);
  void *indexBuffer = nullptr;
  const ov::u16 indices[3] = {0, 1, 2};
  assert(method<CreateBuffer>(device, 24)(device, sizeof(indices), 0, 101, 0, &indexBuffer) ==
         ov::S_OK);
  assert(fakeBackendInstance->createBufferCalls == 2);

  Vertex vertices[3] = {{-1, -1, 0, 0xffff0000}, {1, -1, 0, 0xffff0000}, {0, 1, 0, 0xffff0000}};
  void *bytes = nullptr;
  assert(method<Lock89>(vertexBuffer, 11)(vertexBuffer, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, vertices, sizeof(vertices));
  assert(method<Unlock>(vertexBuffer, 12)(vertexBuffer) == ov::S_OK);
  assert(fakeBackendInstance->updateBufferCalls == 1);
  assert(fakeBackendInstance->lastBufferBytes.size() == sizeof(vertices));
  assert(std::memcmp(fakeBackendInstance->lastBufferBytes.data(), vertices, sizeof(vertices)) == 0);
  assert(method<Lock89>(indexBuffer, 11)(indexBuffer, 0, 0, &bytes, 0) == ov::S_OK);
  std::memcpy(bytes, indices, sizeof(indices));
  assert(method<Unlock>(indexBuffer, 12)(indexBuffer) == ov::S_OK);
  assert(fakeBackendInstance->updateBufferCalls == 2);
  assert(fakeBackendInstance->lastBufferBytes.size() == sizeof(indices));
  assert(std::memcmp(fakeBackendInstance->lastBufferBytes.data(), indices, sizeof(indices)) == 0);

  // Reject texture objects and index buffers as vertex stream sources.
  assert(method<SetStream>(device, 83)(device, 0, texture, sizeof(Vertex)) ==
         ov::abi::D3DERR_INVALIDCALL);
  assert(method<SetStream>(device, 83)(device, 0, indexBuffer, sizeof(Vertex)) ==
         ov::abi::D3DERR_INVALIDCALL);

  clearTarget(device);
  assert(fakeBackendInstance->clearCalls == 1);

  assert(method<SetShader>(device, 76)(device, fvf) == ov::S_OK);
  assert(method<DrawUP>(device, 72)(device, ov::abi::D3DPT_TRIANGLELIST, 1, vertices,
                                    sizeof(Vertex)) == ov::S_OK);
  assert(fakeBackendInstance->drawCalls == 1);
  assert(fakeBackendInstance->lastPrimitive == ov::BackendPrimitive::TriangleList);
  assert(fakeBackendInstance->lastVertices.size() == 3);
  assert(fakeBackendInstance->lastVertices[0].position.x == -1.0f);
  assert(fakeBackendInstance->lastVertices[0].diffuse.r == 255 &&
         fakeBackendInstance->lastVertices[0].diffuse.a == 255);
  assert(backend->frontSurface()->get(32, 32).r > 0x80);

  assert(method<SetStream>(device, 83)(device, 0, vertexBuffer, sizeof(Vertex)) == ov::S_OK);
  assert(method<SetIndices>(device, 85)(device, indexBuffer, 0) == ov::S_OK);
  assert(method<DrawIndexed>(device, 71)(device, ov::abi::D3DPT_TRIANGLELIST, 0, 3, 0, 1) ==
         ov::S_OK);
  assert(fakeBackendInstance->drawCalls == 2);
  // The adapter expands index-buffer draws before forwarding them to the backend.
  assert(fakeBackendInstance->lastVertices.size() == 3);
  assert(fakeBackendInstance->lastVertices[0].position.x == -1.0f);
  assert(fakeBackendInstance->lastVertices[1].position.x == 1.0f);
  assert(fakeBackendInstance->lastVertices[2].position.x == 0.0f);

  const int restores = fakeBackendInstance->restoreStateCalls;
  assert(method<SetRenderState>(device, 50)(device, 24, 0x80) == ov::S_OK);
  assert(fakeBackendInstance->restoreStateCalls > restores);
  assert(method<SetRenderState>(device, 50)(device, 22, 2) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 27, 1) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 19, 5) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 20, 6) == ov::S_OK);
  // D3DCULL_CW = 2 in published D3D8.
  assert(fakeBackendInstance->state_.cull == ov::CullMode::Clockwise);
  assert(method<SetRenderState>(device, 50)(device, 22, 3) == ov::S_OK);
  assert(fakeBackendInstance->state_.cull == ov::CullMode::CounterClockwise);
  assert(method<SetRenderState>(device, 50)(device, 22, 1) == ov::S_OK);
  assert(fakeBackendInstance->state_.cull == ov::CullMode::None);
  assert(fakeBackendInstance->state_.blend == ov::BlendMode::Alpha);
  // Transient unrepresentable blend pair must not fail SetRenderState.
  assert(method<SetRenderState>(device, 50)(device, 20, 4) == ov::S_OK);
  assert(method<SetRenderState>(device, 50)(device, 20, 6) == ov::S_OK);
  assert(fakeBackendInstance->state_.blend == ov::BlendMode::Alpha);
  assert(method<SetRenderState>(device, 50)(device, 7, 2) == ov::abi::D3DERR_INVALIDCALL);
  assert(std::strcmp(ov::d3d::d3d8LastMappingReason(),
                     ov::input::reasonName(ov::input::Reason::DepthFormatNotRepresentable)) == 0);
  assert(method<SetRenderState>(device, 50)(device, 7, 7) == ov::S_OK);

  ov::BackendPrimitive mapped = ov::BackendPrimitive::PointList;
  const char *reason = nullptr;
  assert(ov::d3d::d3d8MapPrimitiveForTests(ov::abi::D3DPT_LINESTRIP, &mapped, &reason) ==
         ov::Status::Unsupported);
  assert(std::strcmp(reason, ov::input::reasonName(ov::input::Reason::LineStripNotRepresentable)) ==
         0);
  assert(method<DrawUP>(device, 72)(device, ov::abi::D3DPT_LINESTRIP, 1, vertices,
                                    sizeof(Vertex)) == ov::abi::D3DERR_INVALIDCALL);
  assert(std::strcmp(ov::d3d::d3d8LastMappingReason(), reason) == 0);

  const ov::DWORD badFvf = fvf | ov::abi::D3DFVF_SPECULAR;
  constexpr size_t specularStride = sizeof(Vertex) + 4;
  ov::u8 specularData[specularStride * 3] = {};
  for (size_t i = 0; i < 3; ++i)
    std::memcpy(specularData + i * specularStride, vertices + i, sizeof(Vertex));
  assert(method<SetShader>(device, 76)(device, badFvf) == ov::S_OK);
  assert(method<DrawUP>(device, 72)(device, ov::abi::D3DPT_TRIANGLELIST, 1, specularData,
                                    specularStride) == ov::abi::D3DERR_INVALIDCALL);
  assert(std::strcmp(ov::d3d::d3d8LastMappingReason(),
                     ov::input::reasonName(ov::input::Reason::SpecularNotRepresentable)) == 0);
  assert(method<SetShader>(device, 76)(device, fvf) == ov::S_OK);

  assert(method<Present>(device, 15)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);
  assert(fakeBackendInstance->presentCalls == 1);

  assert(method<SetStream>(device, 83)(device, 0, nullptr, 0) == ov::S_OK);
  assert(method<SetIndices>(device, 85)(device, nullptr, 0) == ov::S_OK);
  assert(method<Release>(texture, 2)(texture) == 0);
  assert(method<Release>(vertexBuffer, 2)(vertexBuffer) == 0);
  assert(method<Release>(indexBuffer, 2)(indexBuffer) == 0);
  assert(method<Release>(device, 2)(device) == 0);
  assert(method<Release>(localD3D, 2)(localD3D) == 0);
  ov::d3d::setD3D8BackendFactoryForTests(nullptr);
  fakeBackendInstance = nullptr;
}

} // namespace

int main() {
  testLayout();
  assert(ov::Direct3DCreate8(0) == nullptr);
  assert(ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_9) == nullptr);

  ov::abi::D3DPresentParameters pp = presentParameters();
  void *d3d8 = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  assert(d3d8 != nullptr);
  checkVtable(d3d8, d3d8Arity, 16, "IDirect3D8");
  testAdapterQueries(d3d8);

  void *device = nullptr;
  assert(method<CreateDevice>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                        ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                        &device) == ov::S_OK);
  checkVtable(device, dev8Arity, 97, "IDirect3DDevice8");

  void *refDevice = nullptr;
  assert(method<CreateDevice>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_REF, nullptr,
                                        ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                        &refDevice) == ov::S_OK);
  assert(ov::d3d::d3d8Backend(refDevice)->kind() == ov::d3d::d3d8Backend(device)->kind());
  assert(ov::d3d::d3d8Backend(refDevice)->available() == ov::d3d::d3d8Backend(device)->available());
  assert(method<Release>(refDevice, 2)(refDevice) == 0);

  testBackendAndDevice(device);
  testDrawing(device);
  testBoundIndices(device);
  testStateBlocks(device);
  testResources(device);
  testPrivateData();

  void *orphanBackBuffer = nullptr;
  assert(method<GetBackBuffer>(device, 16)(device, 0, 0, &orphanBackBuffer) == ov::S_OK);
  assert(method<Release>(device, 2)(device) == 0);
  void *deadDevice = reinterpret_cast<void *>(1);
  assert(method<GetDevice>(orphanBackBuffer, 3)(orphanBackBuffer, &deadDevice) == ov::E_FAIL);
  assert(deadDevice == nullptr);
  assert(method<Release>(orphanBackBuffer, 2)(orphanBackBuffer) == 0);
  assert(method<Release>(d3d8, 2)(d3d8) == 0);
  testChildMethodsAfterDeviceRelease();
  testInjectedBackend();
  std::puts("d3d8 tests passed");
  return 0;
}
