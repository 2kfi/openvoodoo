#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d_abi.h"
#include "ov/ov.h"
#include "ov/surface.h"

#include "test_crt.h"

#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace ov {
namespace d3d {
BackendKind d3d9SelectedBackend();
const char *d3d9BackendReason();
BackendKind d3d9DeviceBackendKind(void *deviceFace);
const char *d3d9DeviceBackendReason(void *deviceFace);
const char *d3d9LastInputReason(void *deviceFace);
Surface *d3d9FrontSurface(void *deviceFace);
void d3d9SetBackendFactoryForTests(std::unique_ptr<Backend> (*)(BackendKind *, const char **));
} // namespace d3d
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
using AddRef = ov::ULONG (*)(void *);
using Release = ov::ULONG (*)(void *);
using SetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, const void *, ov::DWORD, ov::DWORD);
using GetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, void *, ov::DWORD *);

// Literal SDK IIDs, also used as private-data tag values.
const ov::Guid kIidTexture9 = {0x85c31227, 0x3de5, 0x4f00,
                               {0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5}};
const ov::Guid kIidSurface9 = {0x0cfbaf3a, 0x9ff6, 0x429a,
                               {0x99, 0xb3, 0xa2, 0x79, 0x6a, 0xf8, 0xb8, 0x9b}};
const ov::Guid kIidVertexBuffer9 = {0xb64bb1b5, 0xfd70, 0x4df6,
                                    {0xbf, 0x91, 0x19, 0xd0, 0xa1, 0x24, 0x55, 0xe3}};
constexpr ov::DWORD kD3DSPD_IUNKNOWN = 0x1; // d3d9.h

template <typename Signature> ov::compat::StdcallFunctionT<Signature> method(void *face, size_t index) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  return reinterpret_cast<ov::compat::StdcallFunctionT<Signature>>((*vtable)[index]);
}

ov::compat::Fn slot(void *face, size_t index) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  return (*vtable)[index];
}

void checkStub(void *face, size_t index, int arity) {
  CHECK(slot(face, index) == ov::compat::stubFor(arity));
}

ov::u32 floatBits(float value) {
  ov::u32 bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

bool reasonContains(void *device, const char *needle) {
  const char *reason = ov::d3d::d3d9LastInputReason(device);
  return reason != nullptr && std::strstr(reason, needle) != nullptr;
}

bool matrixEqual(const ov::abi::D3DMatrix &a, const ov::abi::D3DMatrix &b) {
  return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
}

bool colorValueEqual(const ov::abi::D3DColorValue &a, const ov::abi::D3DColorValue &b) {
  const float epsilon = 1.0f / 255.0f;
  return std::fabs(a.r - b.r) <= epsilon && std::fabs(a.g - b.g) <= epsilon &&
         std::fabs(a.b - b.b) <= epsilon && std::fabs(a.a - b.a) <= epsilon;
}

bool lightEqual(const ov::abi::D3DLight7 &a, const ov::abi::D3DLight7 &b) {
  return a.type == b.type && colorValueEqual(a.diffuse, b.diffuse) &&
         colorValueEqual(a.specular, b.specular) && std::fabs(a.position.x - b.position.x) <= 0.001f &&
         std::fabs(a.direction.z - b.direction.z) <= 0.001f && a.range == b.range &&
         a.attenuation0 == b.attenuation0;
}

// Wine d3d9.h argument counts, excluding the implicit `this` pointer.
const int device9Arity[119] = {
    2, 0, 0, 0, 0, 0, 1, 1, 2, 1, 3, 3, 1, 2, 2, 0, 1, 4, 4, 2,
    1, 3, 2, 8, 9, 7, 6, 6, 8, 8, 4, 2, 2, 2, 5, 3, 6, 2, 2, 1,
    1, 0, 0, 6, 2, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    0, 1, 1, 1, 2, 2, 3, 3, 3, 3, 1, 2, 2, 1, 1, 1, 1, 1, 0, 1,
    0, 3, 6, 4, 8, 6, 2, 1, 1, 1, 1, 2, 1, 1, 3, 3, 3, 3, 3, 3,
    4, 4, 2, 2, 1, 1, 2, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 1, 2};
static_assert(sizeof(device9Arity) / sizeof(device9Arity[0]) == 119);
const int d3d9ObjectArity[17] = {2, 0, 0, 1, 0, 3, 2, 4, 2, 5, 6, 6, 5, 4, 3, 1, 6};
const int texture9Arity[22] = {2, 0, 0, 1, 4, 3, 1, 1, 0, 0, 0, 1,
                               0, 0, 1, 0, 0, 2, 2, 4, 1, 1};
const int surface9Arity[17] = {2, 0, 0, 1, 4, 3, 1, 1, 0, 0, 0, 2, 1, 3, 0, 1, 1};
const int stateBlock9Arity[6] = {2, 0, 0, 1, 0, 0};
const int query9Arity[8] = {2, 0, 0, 1, 0, 0, 1, 3};
const int buffer89Arity[14] = {2, 0, 0, 1, 4, 3, 1, 1, 0, 0, 0, 4, 0, 1};

bool inSlots(size_t index, const int *slots, size_t count) {
  for (size_t i = 0; i < count; ++i)
    if (static_cast<size_t>(slots[i]) == index)
      return true;
  return false;
}

void testAbiLayout() {
  const ov::Guid d3d9Guid = {0x81bdcbca, 0x64d4, 0x426d,
                             {0xae, 0x8d, 0xad, 0x01, 0x47, 0xf4, 0x27, 0x5c}};
  const ov::Guid device9Guid = {0xd0223b96, 0xbf7a, 0x43fd,
                                {0x92, 0xbd, 0xa4, 0x3b, 0x0d, 0x82, 0xb9, 0xeb}};
  const ov::Guid texture9Guid = {0x85c31227, 0x3de5, 0x4f00,
                                 {0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5}};
  const ov::Guid surface9Guid = {0x0cfbaf3a, 0x9ff6, 0x429a,
                                 {0x99, 0xb3, 0xa2, 0x79, 0x6a, 0xf8, 0xb8, 0x9b}};
  const ov::Guid stateBlockGuid = {0xb07c4fe5, 0x310d, 0x4ba8,
                                   {0xa2, 0x3c, 0x4f, 0x0f, 0x20, 0x6f, 0x21, 0x8b}};
  const ov::Guid queryGuid = {0xd9771460, 0xa695, 0x4f26,
                              {0xbb, 0xd3, 0x27, 0xb8, 0x40, 0xb5, 0x41, 0xcc}};
  const ov::Guid vertexBufferGuid = {0xb64bb1b5, 0xfd70, 0x4df6,
                                     {0xbf, 0x91, 0x19, 0xd0, 0xa1, 0x24, 0x55, 0xe3}};
  const ov::Guid vertexDeclarationGuid = {0xdd13c59c, 0x36fa, 0x4098,
                                          {0xa8, 0xfb, 0xc7, 0xed, 0x39, 0xdc, 0x85, 0x46}};
  const ov::Guid indexBufferGuid = {0x7c9dd65e, 0xd3f7, 0x4529,
                                    {0xac, 0xee, 0x78, 0x58, 0x30, 0xac, 0xde, 0x35}};
  const ov::Guid swapChainGuid = {0x794950f2, 0xadfc, 0x458a,
                                  {0x90, 0x5e, 0x10, 0xa1, 0x0b, 0x0b, 0x50, 0x3b}};
  CHECK(ov::abi::IID_IDirect3D9 == d3d9Guid);
  CHECK(ov::abi::IID_IDirect3DDevice9 == device9Guid);
  CHECK(ov::abi::IID_IDirect3DTexture9 == texture9Guid);
  CHECK(ov::abi::IID_IDirect3DSurface9 == surface9Guid);
  CHECK(ov::abi::IID_IDirect3DStateBlock9 == stateBlockGuid);
  CHECK(ov::abi::IID_IDirect3DQuery9 == queryGuid);
  CHECK(ov::abi::IID_IDirect3DVertexBuffer9 == vertexBufferGuid);
  CHECK(ov::abi::IID_IDirect3DVertexDeclaration9 == vertexDeclarationGuid);
  CHECK(ov::abi::IID_IDirect3DIndexBuffer9 == indexBufferGuid);
  CHECK(ov::abi::IID_IDirect3DSwapChain9 == swapChainGuid);

  CHECK(sizeof(ov::abi::D3DVertexElement9) == 8);
  CHECK(offsetof(ov::abi::D3DVertexElement9, stream) == 0);
  CHECK(offsetof(ov::abi::D3DVertexElement9, offset) == 2);
  CHECK(offsetof(ov::abi::D3DVertexElement9, type) == 4);
  CHECK(offsetof(ov::abi::D3DVertexElement9, method) == 5);
  CHECK(offsetof(ov::abi::D3DVertexElement9, usage) == 6);
  CHECK(offsetof(ov::abi::D3DVertexElement9, usageIndex) == 7);

  CHECK(sizeof(ov::Guid) == 16);
  CHECK(sizeof(ov::abi::D3DMatrix) == 64);
  CHECK(sizeof(ov::abi::D3DViewport) == 24);
  CHECK(sizeof(ov::abi::D3DSurfaceDesc9) == 32);
  CHECK(sizeof(ov::abi::D3DLight7) == 104);
  CHECK(offsetof(ov::abi::D3DPresentParameters, deviceWindow) >= 7 * sizeof(ov::u32));
  CHECK(offsetof(ov::abi::D3DPresentParameters, deviceWindow) % sizeof(void *) == 0);
  CHECK(offsetof(ov::abi::D3DLockedRect, bits) >= sizeof(ov::abi::LONG));
}

std::unique_ptr<ov::Backend> nullBackendFactory9(ov::BackendKind *, const char **) {
  return nullptr;
}

void testVtableLayout() {
  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  CHECK(d3d9 != nullptr);
  CHECK(slot(d3d9, 16) != nullptr);
  CHECK(slot(d3d9, 17) == nullptr);
  {
    const int explicitSlots[] = {0, 1, 2, 4, 8, 9, 10, 14, 16};
    for (size_t i = 0; i < 17; ++i) {
      CHECK(slot(d3d9, i) != nullptr);
      if (inSlots(i, explicitSlots, sizeof(explicitSlots) / sizeof(explicitSlots[0])))
        CHECK(slot(d3d9, i) != ov::compat::stubFor(d3d9ObjectArity[i]));
      else
        checkStub(d3d9, i, d3d9ObjectArity[i]);
    }
  }

  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  void *device9 = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device9) == ov::S_OK);
  std::fprintf(stderr, "  d3d9: device created\n");
  CHECK(slot(device9, 118) != nullptr);
  CHECK(slot(device9, 119) == nullptr);
  {
    const int explicitSlots[] = {
        0,  1,  2,  3,  4,  5,  6,  7,  8,  16, 17, 18, 19, 20, 23, 24, 25, 26, 27, 28,
        29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
        49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68,
        69, 70, 75, 76, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96,
        97, 98, 99, 100, 101, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
        115, 117, 118};
    for (size_t i = 0; i < 119; ++i) {
      CHECK(slot(device9, i) != nullptr);
      if (inSlots(i, explicitSlots, sizeof(explicitSlots) / sizeof(explicitSlots[0])))
        CHECK(slot(device9, i) != ov::compat::stubFor(device9Arity[i]));
      else
        checkStub(device9, i, device9Arity[i]);
    }
  }
  std::fprintf(stderr, "  d3d9: device slots checked\n");
  // IDirect3DDevice9::DrawTriPatch takes handle, segment counts and patch info, so the
  // shared stub pops three arguments; passing two leaves ESP unbalanced on Win32.
  using DrawTriPatch = ov::HRESULT (*)(void *, void *, void *, void *);
  CHECK(method<DrawTriPatch>(device9, 116)(device9, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);

  using CreateTexture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD,
                                         ov::DWORD, ov::DWORD, void **, void *);
  void *texture9 = nullptr;
  CHECK(method<CreateTexture9>(device9, 23)(device9, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                            &texture9, nullptr) == ov::S_OK);
  CHECK(slot(texture9, 21) != nullptr);
  CHECK(slot(texture9, 22) == nullptr);
  {
    const int explicitSlots[] = {0, 1, 2, 3, 4, 5, 17, 18, 19, 20, 21};
    for (size_t i = 0; i < 22; ++i) {
      CHECK(slot(texture9, i) != nullptr);
      if (inSlots(i, explicitSlots, sizeof(explicitSlots) / sizeof(explicitSlots[0])))
        CHECK(slot(texture9, i) != ov::compat::stubFor(texture9Arity[i]));
      else
        checkStub(texture9, i, texture9Arity[i]);
    }
  }

  using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);
  void *surface9 = nullptr;
  CHECK(method<GetLevel>(texture9, 18)(texture9, 0, &surface9) == ov::S_OK);
  CHECK(slot(surface9, 16) != nullptr);
  CHECK(slot(surface9, 17) == nullptr);
  {
    const int explicitSlots[] = {0, 1, 2, 3, 4, 5, 12, 13, 14};
    for (size_t i = 0; i < 17; ++i) {
      CHECK(slot(surface9, i) != nullptr);
      if (inSlots(i, explicitSlots, sizeof(explicitSlots) / sizeof(explicitSlots[0])))
        CHECK(slot(surface9, i) != ov::compat::stubFor(surface9Arity[i]));
      else
        checkStub(surface9, i, surface9Arity[i]);
    }
  }

  using CreateBuffer9 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD,
                                        void **, void *);
  void *buffer9 = nullptr;
  CHECK(method<CreateBuffer9>(device9, 26)(device9, 16, 0, ov::abi::D3DFVF_XYZ, 0, &buffer9,
                                           nullptr) == ov::S_OK);
  CHECK(slot(buffer9, 13) != nullptr);
  CHECK(slot(buffer9, 14) == nullptr);
  for (size_t i = 0; i < 14; ++i) {
    CHECK(slot(buffer9, i) != nullptr);
    if (i == 0 || i == 1 || i == 2 || i == 4 || i == 5 || i == 11 || i == 12)
      CHECK(slot(buffer9, i) != ov::compat::stubFor(buffer89Arity[i]));
    else
      checkStub(buffer9, i, buffer89Arity[i]);
  }

  using CreateStateBlock9 = ov::HRESULT (*)(void *, ov::DWORD, void **);
  void *block9 = nullptr;
  CHECK(method<CreateStateBlock9>(device9, 59)(device9, ov::abi::D3DSBT_ALL, &block9) == ov::S_OK);
  CHECK(slot(block9, 5) != nullptr);
  CHECK(slot(block9, 6) == nullptr);
  for (size_t i = 0; i < 6; ++i)
    CHECK(slot(block9, i) != ov::compat::stubFor(stateBlock9Arity[i]));

  std::fprintf(stderr, "  d3d9: texture/surface/buffer/stateblock checked\n");
  using CreateQuery9 = ov::HRESULT (*)(void *, ov::DWORD, void **);
  void *query9 = nullptr;
  CHECK(method<CreateQuery9>(device9, 118)(device9, 8, &query9) == ov::S_OK);
  CHECK(slot(query9, 7) != nullptr);
  CHECK(slot(query9, 8) == nullptr);
  for (size_t i = 0; i < 8; ++i)
    CHECK(slot(query9, i) != ov::compat::stubFor(query9Arity[i]));

  using Release = ov::ULONG (*)(void *);
  CHECK(method<Release>(block9, 2)(block9) == 0);
  std::fprintf(stderr, "  d3d9: query checked\n");
  CHECK(method<Release>(query9, 2)(query9) == 0);
  CHECK(method<Release>(surface9, 2)(surface9) == 1);
  CHECK(method<Release>(buffer9, 2)(buffer9) == 0);
  CHECK(method<Release>(texture9, 2)(texture9) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testBackendSelection() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using Release = ov::ULONG (*)(void *);
  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 32;
  pp.backBufferHeight = 32;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;

  ov::BackendKind selectedKind = ov::BackendKind::Software;
  const char *selectedReason = nullptr;
  std::unique_ptr<ov::Backend> backend = ov::createBestBackend(&selectedKind, &selectedReason);
  CHECK(backend != nullptr);
  CHECK(backend->available());
  CHECK(backend->kind() == selectedKind);

  void *device = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device) == ov::S_OK);
  CHECK(ov::d3d::d3d9DeviceBackendKind(device) == selectedKind);
  CHECK(ov::d3d::d3d9DeviceBackendReason(device) != nullptr);
  CHECK(ov::d3d::d3d9DeviceBackendReason(device)[0] != '\0');
  CHECK(ov::d3d::d3d9SelectedBackend() == selectedKind);
  if (selectedKind == ov::BackendKind::Software)
    CHECK(selectedReason != nullptr); // truthful ICD-less fallback
  else
    CHECK(selectedKind == ov::BackendKind::Vulkan);
  CHECK(ov::d3d::d3d9FrontSurface(device) != nullptr);

  ov::d3d::d3d9SetBackendFactoryForTests(nullBackendFactory9);
  void *fallbackDevice = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &fallbackDevice) == ov::S_OK);
  CHECK(ov::d3d::d3d9DeviceBackendKind(fallbackDevice) == ov::BackendKind::Software);
  const char *reason = ov::d3d::d3d9DeviceBackendReason(fallbackDevice);
  CHECK(reason != nullptr);
  CHECK(std::strstr(reason, "fallback") != nullptr);
  ov::d3d::d3d9SetBackendFactoryForTests(nullptr);

  CHECK(method<Release>(fallbackDevice, 2)(fallbackDevice) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

// Test double only: no Vulkan device or VkResult is involved in this process.
struct CountingBackend final : ov::Backend {
  int restores = 0;
  int draws = 0;
  int presents = 0;
  int textures = 0;
  int buffers = 0;
  int textureUpdates = 0;
  int bufferUpdates = 0;
  size_t drawVertices = 0;
  size_t drawIndices = 0;
  ov::PixelFormat textureFormat = ov::PixelFormat::PAL8;
  ov::BackendPrimitive lastPrimitive = ov::BackendPrimitive::PointList;
  ov::u64 nextHandle = 1;
  ov::Surface front;

  ov::BackendKind kind() const override { return ov::BackendKind::Vulkan; }
  ov::Status initialize(const ov::BackendDesc &desc) override {
    front.create(desc.width, desc.height, desc.format);
    return front.width() > 0 ? ov::Status::Ok : ov::Status::RuntimeError;
  }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }
  ov::Status createTexture(int, int, ov::PixelFormat format, const void *,
                           ov::u64 *handle) override {
    ++textures;
    textureFormat = format;
    *handle = nextHandle++;
    return ov::Status::Ok;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override {
    ++textureUpdates;
    return ov::Status::Ok;
  }
  ov::Status createBuffer(const void *, size_t, ov::u64 *handle) override {
    ++buffers;
    *handle = nextHandle++;
    return ov::Status::Ok;
  }
  ov::Status updateBuffer(ov::u64, const void *, size_t) override {
    ++bufferUpdates;
    return ov::Status::Ok;
  }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }
  ov::Status saveState(ov::BackendState *state) const override {
    *state = saved;
    return ov::Status::Ok;
  }
  ov::Status restoreState(const ov::BackendState &state) override {
    ++restores;
    saved = state;
    return ov::Status::Ok;
  }
  ov::Status clear(const ov::Color &, float) override { return ov::Status::Ok; }
  ov::Status draw(ov::BackendPrimitive primitive, const ov::BackendVertex *, size_t count, ov::u64,
                  const ov::u32 *, size_t indexCount) override {
    ++draws;
    drawVertices = count;
    drawIndices = indexCount;
    lastPrimitive = primitive;
    return ov::Status::Ok;
  }
  ov::Status present() override {
    ++presents;
    return ov::Status::Ok;
  }
  ov::Surface *frontSurface() override { return &front; }
  const ov::BackendState &savedState() const { return saved; }

private:
  ov::BackendState saved;
};

CountingBackend *fakeBackend = nullptr;

std::unique_ptr<ov::Backend> fakeBackendFactory(ov::BackendKind *kind, const char **reason) {
  *kind = ov::BackendKind::Vulkan;
  *reason = "injected test backend";
  auto backend = std::make_unique<CountingBackend>();
  fakeBackend = backend.get();
  return backend;
}

void testInjectedBackendRouting() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using Present = ov::HRESULT (*)(void *, const ov::Rect *, const ov::Rect *, void *, const void *);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 32;
  pp.backBufferHeight = 32;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  ov::d3d::d3d9SetBackendFactoryForTests(fakeBackendFactory);
  void *device = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device) == ov::S_OK);
  CHECK(fakeBackend != nullptr);
  CHECK(ov::d3d::d3d9DeviceBackendKind(device) == ov::BackendKind::Vulkan);
  const char *reason = ov::d3d::d3d9DeviceBackendReason(device);
  CHECK(reason != nullptr && std::strstr(reason, "injected") != nullptr);

  struct ColoredVertex {
    float x, y, z, w;
    ov::u32 color;
  };
  const ColoredVertex triangle[] = {{-1, -1, 0, 1, 0xffff0000u},
                                    {1, -1, 0, 1, 0xffff0000u},
                                    {0, 1, 0, 1, 0xffff0000u}};
  CHECK(method<SetFVF>(device, 89)(device, ov::abi::D3DFVF_XYZRHW | ov::abi::D3DFVF_DIFFUSE) ==
        ov::S_OK);
  CHECK(method<DrawUp>(device, 83)(device, ov::abi::D3DPT_TRIANGLELIST, 1, triangle,
                                   sizeof(ColoredVertex)) == ov::S_OK);
  CHECK(method<Present>(device, 17)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);
  CHECK(fakeBackend->restores > 0);
  CHECK(fakeBackend->draws == 1);
  CHECK(fakeBackend->drawVertices == 3);
  CHECK(fakeBackend->presents == 1);
  fakeBackend = nullptr;
  ov::d3d::d3d9SetBackendFactoryForTests(nullptr);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testInjectedBackendInputMapping() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using Release = ov::ULONG (*)(void *);
  using CreateTexture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD,
                                         ov::DWORD, ov::DWORD, void **, void *);
  using CreateBuffer9 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD,
                                        void **, void *);
  using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using SurfaceLock = ov::HRESULT (*)(void *, ov::abi::D3DLockedRect *, const ov::Rect *,
                                      ov::DWORD);
  using SurfaceUnlock = ov::HRESULT (*)(void *);
  using BufferLock = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void **, ov::DWORD);
  using BufferUnlock = ov::HRESULT (*)(void *);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using SetStreamSource9 = ov::HRESULT (*)(void *, ov::UINT, void *, ov::UINT, ov::UINT);
  using GetStreamSource9 = ov::HRESULT (*)(void *, ov::UINT, void **, ov::UINT *, ov::UINT *);
  using SetIndices9 = ov::HRESULT (*)(void *, void *);
  using DrawIndexedPrimitive9 = ov::HRESULT (*)(void *, ov::DWORD, int, ov::UINT, ov::UINT,
                                                ov::UINT, ov::UINT);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using Present = ov::HRESULT (*)(void *, const ov::Rect *, const ov::Rect *, void *, const void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 32;
  pp.backBufferHeight = 32;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  fakeBackend = nullptr;
  ov::d3d::d3d9SetBackendFactoryForTests(fakeBackendFactory);
  void *device = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device) == ov::S_OK);
  CHECK(fakeBackend != nullptr);

  void *texture = nullptr;
  CHECK(method<CreateTexture9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &texture, nullptr) == ov::S_OK);
  CHECK(fakeBackend->textures == 1);
  CHECK(fakeBackend->textureFormat == ov::PixelFormat::ARGB8888);
  void *level = nullptr;
  CHECK(method<GetLevel>(texture, 18)(texture, 0, &level) == ov::S_OK);
  ov::abi::D3DLockedRect locked{};
  CHECK(method<SurfaceLock>(level, 13)(level, &locked, nullptr, 0) == ov::S_OK);
  CHECK(method<SurfaceUnlock>(level, 14)(level) == ov::S_OK);
  CHECK(method<Release>(level, 2)(level) == 1);
  CHECK(fakeBackend->textureUpdates == 1);

  struct ColoredVertex {
    float x, y, z, w;
    ov::u32 color;
  };
  const ColoredVertex triangle[] = {{-1, -1, 0, 1, 0xffff0000u},
                                    {1, -1, 0, 1, 0xff00ff00u},
                                    {0, 1, 0, 1, 0xff0000ffu}};
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZRHW | ov::abi::D3DFVF_DIFFUSE;
  void *vb = nullptr;
  CHECK(method<CreateBuffer9>(device, 26)(device, sizeof(triangle), 0, fvf, 0, &vb, nullptr) ==
        ov::S_OK);
  CHECK(fakeBackend->buffers == 1);
  void *bits = nullptr;
  CHECK(method<BufferLock>(vb, 11)(vb, 0, 0, &bits, 0) == ov::S_OK);
  CHECK(bits != nullptr);
  std::memcpy(bits, triangle, sizeof(triangle));
  CHECK(method<BufferUnlock>(vb, 12)(vb) == ov::S_OK);
  CHECK(fakeBackend->bufferUpdates == 1);

  constexpr ov::DWORD kIndex32 = 102; // shim-internal D3DFMT_INDEX32 token
  void *ib = nullptr;
  CHECK(method<CreateBuffer9>(device, 27)(device, 3 * sizeof(ov::u32), 0, kIndex32, 0, &ib,
                                          nullptr) == ov::S_OK);
  CHECK(fakeBackend->buffers == 2);
  const ov::u32 indices[] = {0, 1, 2};
  CHECK(method<BufferLock>(ib, 11)(ib, 0, 0, &bits, 0) == ov::S_OK);
  CHECK(bits != nullptr);
  std::memcpy(bits, indices, sizeof(indices));
  CHECK(method<BufferUnlock>(ib, 12)(ib) == ov::S_OK);
  CHECK(fakeBackend->bufferUpdates == 2);

  CHECK(method<SetRenderState>(device, 57)(device, 7, 1) == ov::S_OK);
  CHECK(fakeBackend->restores > 0);
  CHECK(method<SetFVF>(device, 89)(device, fvf) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 22, 2) == ov::S_OK);
  CHECK(fakeBackend->savedState().cull == ov::CullMode::Clockwise);
  CHECK(method<SetRenderState>(device, 57)(device, 22, 3) == ov::S_OK);
  CHECK(fakeBackend->savedState().cull == ov::CullMode::CounterClockwise);
  CHECK(method<SetRenderState>(device, 57)(device, 22, 1) == ov::S_OK);
  CHECK(fakeBackend->savedState().cull == ov::CullMode::None);
  // Transient unrepresentable blend pair must not fail SetRenderState.
  CHECK(method<SetRenderState>(device, 57)(device, 11, 1) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 19, 5) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 20, 6) == ov::S_OK);
  CHECK(fakeBackend->savedState().blend == ov::BlendMode::Alpha);
  // Wrong-type/wrong-kind objects must not be accepted as vertex stream source.
  CHECK(method<SetStreamSource9>(device, 100)(device, 0, texture, 0, sizeof(ColoredVertex)) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<SetStreamSource9>(device, 100)(device, 0, ib, 0, sizeof(ColoredVertex)) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<SetStreamSource9>(device, 100)(device, 0, vb, 0, sizeof(ColoredVertex)) == ov::S_OK);
  // Wrong-type object must not be accepted as an index buffer.
  CHECK(method<SetIndices9>(device, 104)(device, texture) == ov::abi::D3DERR_INVALIDCALL);
  {
    void *got = nullptr;
    ov::UINT offset = 99;
    ov::UINT stride = 0;
    CHECK(method<GetStreamSource9>(device, 101)(device, 0, &got, &offset, &stride) == ov::S_OK);
    CHECK(got == vb);
    CHECK(offset == 0);
    CHECK(stride == sizeof(ColoredVertex));
    CHECK(method<Release>(got, 2)(got) == 1);

    // Invalid stride must fail without corrupting the existing binding.
    CHECK(method<SetStreamSource9>(device, 100)(device, 0, vb, 0, 1) == ov::abi::D3DERR_INVALIDCALL);
    got = nullptr;
    offset = 99;
    stride = 0;
    CHECK(method<GetStreamSource9>(device, 101)(device, 0, &got, &offset, &stride) == ov::S_OK);
    CHECK(got == vb);
    CHECK(offset == 0);
    CHECK(stride == sizeof(ColoredVertex));
    CHECK(method<Release>(got, 2)(got) == 1);

    // API hardening: null offset out-pointer is rejected.
    CHECK(method<GetStreamSource9>(device, 101)(device, 0, &got, nullptr, &stride) == ov::E_INVALIDARG);
  }
  CHECK(method<SetIndices9>(device, 104)(device, ib) == ov::S_OK);
  CHECK(method<DrawIndexedPrimitive9>(device, 82)(device, ov::abi::D3DPT_TRIANGLELIST, 0, 0, 3, 0,
                                                  1) == ov::S_OK);
  CHECK(fakeBackend->draws == 1);
  CHECK(fakeBackend->drawVertices == 3);
  CHECK(fakeBackend->drawIndices == 3);
  CHECK(fakeBackend->lastPrimitive == ov::BackendPrimitive::TriangleList);
  CHECK(method<Present>(device, 17)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);
  CHECK(fakeBackend->presents == 1);

  CHECK(method<SetFVF>(device, 89)(device, fvf | ov::abi::D3DFVF_SPECULAR) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(reasonContains(device, "specular"));
  CHECK(method<SetFVF>(device, 89)(device, fvf) == ov::S_OK);
  const int drawsBeforeStrip = fakeBackend->draws;
  CHECK(method<DrawUp>(device, 83)(device, ov::abi::D3DPT_LINESTRIP, 1, triangle,
                                   sizeof(ColoredVertex)) == ov::S_OK);
  CHECK(fakeBackend->draws == drawsBeforeStrip + 1);
  CHECK(fakeBackend->lastPrimitive == ov::BackendPrimitive::LineList);
  CHECK(fakeBackend->drawVertices == 4);
  CHECK(ov::d3d::d3d9LastInputReason(device) == nullptr);

  void *badTexture = nullptr;
  CHECK(method<CreateTexture9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_R5G6B5, 0,
                                           &badTexture, nullptr) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(badTexture == nullptr);
  CHECK(reasonContains(device, "invalid pixel format"));

  CHECK(method<Release>(ib, 2)(ib) == 0);
  CHECK(method<Release>(vb, 2)(vb) == 0);
  CHECK(method<Release>(texture, 2)(texture) == 0);
  fakeBackend = nullptr;
  ov::d3d::d3d9SetBackendFactoryForTests(nullptr);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void *makeDevice9(void *d3d9, ov::UINT width = 64, ov::UINT height = 64) {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = width;
  pp.backBufferHeight = height;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  void *device = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device) == ov::S_OK);
  return device;
}

void testStateBlockRoundTrip() {
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using SetTransform = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DMatrix *);
  using GetTransform = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DMatrix *);
  using SetViewport = ov::HRESULT (*)(void *, const ov::abi::D3DViewport *);
  using GetViewport = ov::HRESULT (*)(void *, ov::abi::D3DViewport *);
  using SetLight = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DLight7 *);
  using GetLight = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DLight7 *);
  using LightEnable = ov::HRESULT (*)(void *, ov::DWORD, int);
  using GetLightEnable = ov::HRESULT (*)(void *, ov::DWORD, int *);
  using StageSet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using StageGet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD *);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using GetFVF = ov::HRESULT (*)(void *, ov::DWORD *);
  using SetTexture = ov::HRESULT (*)(void *, ov::DWORD, void *);
  using GetTexture = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using SetScissor = ov::HRESULT (*)(void *, const ov::Rect *);
  using GetScissor = ov::HRESULT (*)(void *, ov::Rect *);
  using CreateStateBlock = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using NoArgs = ov::HRESULT (*)(void *);
  using CreateTexture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD,
                                         ov::DWORD, ov::DWORD, void **, void *);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  void *device = makeDevice9(d3d9);

  ov::abi::D3DMatrix world{};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      world.m[i][j] = static_cast<float>(i * 4 + j + 1);
  const ov::abi::D3DViewport viewport{3, 4, 40, 44, 0.25f, 0.75f};
  ov::abi::D3DLight7 light{};
  light.type = ov::abi::D3DLIGHT_DIRECTIONAL;
  light.diffuse = {0.25f, 0.5f, 0.75f, 1.0f};
  light.specular = {0.5f, 0.25f, 0.75f, 1.0f};
  light.position = {1.0f, 2.0f, 3.0f};
  light.direction = {0.0f, 0.0f, 1.0f};
  light.range = 12.5f;
  light.attenuation0 = 0.5f;
  const ov::Rect scissor{5, 6, 33, 40};
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  void *texture = nullptr;
  CHECK(method<CreateTexture9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &texture, nullptr) == ov::S_OK);

  CHECK(method<SetTransform>(device, 44)(device, ov::abi::D3DTS_WORLD, &world) == ov::S_OK);
  CHECK(method<SetViewport>(device, 47)(device, &viewport) == ov::S_OK);
  CHECK(method<SetLight>(device, 51)(device, 2, &light) == ov::S_OK);
  CHECK(method<LightEnable>(device, 53)(device, 2, 1) == ov::S_OK);
  CHECK(method<StageSet>(device, 67)(device, 0, 7, 41) == ov::S_OK);
  CHECK(method<StageSet>(device, 67)(device, 0, ov::abi::D3DTSS_CONSTANT, 42) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 1, 3) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 24, 77) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 28, 1) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 34, 0xff123456u) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 36, floatBits(2.5f)) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 37, floatBits(8.5f)) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 139, 0xff654321u) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 174, 1) == ov::S_OK);
  CHECK(method<SetScissor>(device, 75)(device, &scissor) == ov::S_OK);
  CHECK(method<SetFVF>(device, 89)(device, fvf) == ov::S_OK);
  CHECK(method<SetTexture>(device, 65)(device, 0, texture) == ov::S_OK);

  void *block = nullptr;
  CHECK(method<CreateStateBlock>(device, 59)(device, ov::abi::D3DSBT_ALL, &block) == ov::S_OK);
  CHECK(block != nullptr);

  ov::abi::D3DMatrix otherWorld{};
  otherWorld.m[0][0] = 9.0f;
  const ov::abi::D3DViewport otherViewport{0, 0, 16, 16, 0, 1};
  ov::abi::D3DLight7 otherLight{};
  otherLight.type = ov::abi::D3DLIGHT_POINT;
  const ov::Rect otherScissor{0, 0, 8, 8};
  CHECK(method<SetTransform>(device, 44)(device, ov::abi::D3DTS_WORLD, &otherWorld) == ov::S_OK);
  CHECK(method<SetViewport>(device, 47)(device, &otherViewport) == ov::S_OK);
  CHECK(method<SetLight>(device, 51)(device, 2, &otherLight) == ov::S_OK);
  CHECK(method<LightEnable>(device, 53)(device, 2, 0) == ov::S_OK);
  CHECK(method<StageSet>(device, 67)(device, 0, 7, 99) == ov::S_OK);
  CHECK(method<StageSet>(device, 67)(device, 0, ov::abi::D3DTSS_CONSTANT, 98) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 1, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 24, 1) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 28, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 34, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 36, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 37, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 139, 0) == ov::S_OK);
  CHECK(method<SetRenderState>(device, 57)(device, 174, 0) == ov::S_OK);
  CHECK(method<SetScissor>(device, 75)(device, &otherScissor) == ov::S_OK);
  CHECK(method<SetFVF>(device, 89)(device, 0) == ov::S_OK);
  CHECK(method<SetTexture>(device, 65)(device, 0, nullptr) == ov::S_OK);
  void *boundNull = texture;
  CHECK(method<GetTexture>(device, 64)(device, 0, &boundNull) == ov::S_OK);
  CHECK(boundNull == nullptr);
  void *boundStream = texture;
  ov::UINT streamOffset = 99;
  ov::UINT streamStride = 99;
  CHECK(method<ov::HRESULT (*)(void *, ov::UINT, void **, ov::UINT *, ov::UINT *)>(device, 101)(
            device, 0, &boundStream, &streamOffset, &streamStride) == ov::S_OK);
  CHECK(boundStream == nullptr);
  CHECK(streamOffset == 0);
  CHECK(streamStride == 0);

  CHECK(method<NoArgs>(block, 5)(block) == ov::S_OK);

  ov::abi::D3DMatrix gotWorld{};
  ov::abi::D3DViewport gotViewport{};
  ov::abi::D3DLight7 gotLight{};
  ov::Rect gotScissor{};
  ov::DWORD value = 0;
  int enabled = -1;
  void *boundTexture = nullptr;
  CHECK(method<GetTransform>(device, 45)(device, ov::abi::D3DTS_WORLD, &gotWorld) == ov::S_OK);
  CHECK(matrixEqual(gotWorld, world));
  CHECK(method<GetViewport>(device, 48)(device, &gotViewport) == ov::S_OK);
  CHECK(gotViewport.x == viewport.x && gotViewport.y == viewport.y &&
        gotViewport.width == viewport.width && gotViewport.height == viewport.height);
  CHECK(method<GetLight>(device, 52)(device, 2, &gotLight) == ov::S_OK);
  CHECK(lightEqual(gotLight, light));
  CHECK(method<GetLightEnable>(device, 54)(device, 2, &enabled) == ov::S_OK);
  CHECK(enabled == 1);
  CHECK(method<StageGet>(device, 66)(device, 0, 7, &value) == ov::S_OK);
  CHECK(value == 41);
  CHECK(method<StageGet>(device, 66)(device, 0, ov::abi::D3DTSS_CONSTANT, &value) == ov::S_OK);
  CHECK(value == 42);
  CHECK(method<GetRenderState>(device, 58)(device, 1, &value) == ov::S_OK);
  CHECK(value == 3);
  CHECK(method<GetRenderState>(device, 58)(device, 24, &value) == ov::S_OK);
  CHECK(value == 77);
  CHECK(method<GetRenderState>(device, 58)(device, 28, &value) == ov::S_OK);
  CHECK(value == 1);
  CHECK(method<GetRenderState>(device, 58)(device, 34, &value) == ov::S_OK);
  CHECK(value == 0xff123456u);
  CHECK(method<GetRenderState>(device, 58)(device, 36, &value) == ov::S_OK);
  CHECK(value == floatBits(2.5f));
  CHECK(method<GetRenderState>(device, 58)(device, 37, &value) == ov::S_OK);
  CHECK(value == floatBits(8.5f));
  CHECK(method<GetRenderState>(device, 58)(device, 139, &value) == ov::S_OK);
  CHECK(value == 0xff654321u);
  CHECK(method<GetRenderState>(device, 58)(device, 174, &value) == ov::S_OK);
  CHECK(value == 1);
  CHECK(method<GetScissor>(device, 76)(device, &gotScissor) == ov::S_OK);
  CHECK(gotScissor.left == scissor.left && gotScissor.top == scissor.top &&
        gotScissor.right == scissor.right && gotScissor.bottom == scissor.bottom);
  CHECK(method<GetFVF>(device, 90)(device, &value) == ov::S_OK);
  CHECK(value == fvf);
  CHECK(method<GetTexture>(device, 64)(device, 0, &boundTexture) == ov::S_OK);
  CHECK(boundTexture == texture);
  if (boundTexture)
    CHECK(method<Release>(boundTexture, 2)(boundTexture) == 1);

  CHECK(method<NoArgs>(block, 4)(block) == ov::S_OK);
  CHECK(method<NoArgs>(block, 5)(block) == ov::S_OK);

  CHECK(method<Release>(block, 2)(block) == 0);
  CHECK(method<Release>(texture, 2)(texture) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testQueries() {
  using CreateQuery = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using GetDword = ov::DWORD (*)(void *);
  using Issue = ov::HRESULT (*)(void *, ov::DWORD);
  using GetData = ov::HRESULT (*)(void *, void *, ov::DWORD, ov::DWORD);
  using GetDevice = ov::HRESULT (*)(void *, void **);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  void *device = makeDevice9(d3d9);
  void *query = nullptr;
  CHECK(method<CreateQuery>(device, 118)(device, 7, &query) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(query == nullptr);
  CHECK(method<CreateQuery>(device, 118)(device, 8, &query) == ov::S_OK);
  CHECK(method<GetDword>(query, 4)(query) == 8);
  CHECK(method<GetDword>(query, 5)(query) == 4);

  void *owner = nullptr;
  CHECK(method<GetDevice>(query, 3)(query, &owner) == ov::S_OK);
  CHECK(owner == device);
  CHECK(method<Release>(owner, 2)(owner) == 2);

  ov::DWORD data = 0xffffffffu;
  CHECK(method<GetData>(query, 7)(query, &data, 4, 0) == ov::S_FALSE);
  CHECK(data == 0xffffffffu);
  CHECK(method<GetData>(query, 7)(query, &data, 2, 0) == ov::E_INVALIDARG);
  CHECK(method<GetData>(query, 7)(query, &data, 4, 2) == ov::E_INVALIDARG);

  struct ColoredVertex {
    float x, y, z, w;
    ov::u32 color;
  };
  const ColoredVertex triangle[] = {{-1, -1, 0, 1, 0xffff0000u},
                                    {1, -1, 0, 1, 0xffff0000u},
                                    {0, 1, 0, 1, 0xffff0000u}};
  CHECK(method<SetFVF>(device, 89)(device, ov::abi::D3DFVF_XYZRHW | ov::abi::D3DFVF_DIFFUSE) ==
        ov::S_OK);
  CHECK(method<Issue>(query, 6)(query, 0) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<Issue>(query, 6)(query, 1) == ov::S_OK);
  CHECK(method<GetData>(query, 7)(query, &data, 4, 0) == ov::S_FALSE);
  CHECK(method<DrawUp>(device, 83)(device, ov::abi::D3DPT_TRIANGLELIST, 1, triangle,
                                   sizeof(ColoredVertex)) == ov::S_OK);
  CHECK(method<Issue>(query, 6)(query, 2) == ov::S_OK);
  data = 0;
  CHECK(method<GetData>(query, 7)(query, &data, 4, 0) == ov::S_OK);
  CHECK(data == 1);
  CHECK(method<Release>(query, 2)(query) == 0);

  void *other = nullptr;
  CHECK(method<CreateQuery>(device, 118)(device, 6, &other) == ov::S_OK);
  CHECK(method<GetDword>(other, 5)(other) == 8);
  CHECK(method<Issue>(other, 6)(other, 2) == ov::S_OK);
  data = 0;
  CHECK(method<GetData>(other, 7)(other, &data, 8, 0) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<Release>(other, 2)(other) == 0);

  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testDrawPresentAndUnsupported() {
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using Present = ov::HRESULT (*)(void *, const ov::Rect *, const ov::Rect *, void *, const void *);
  using CreateSurface = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                        void **, void *);
  using GetFrontBuffer = ov::HRESULT (*)(void *, ov::UINT, void *);
  using LockRect = ov::HRESULT (*)(void *, ov::abi::D3DLockedRect *, const ov::Rect *, ov::DWORD);
  using UnlockRect = ov::HRESULT (*)(void *);
  using GetBackBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, void **);
  using QueryInterface = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using GetDevice = ov::HRESULT (*)(void *, void **);
  using GetDesc = ov::HRESULT (*)(void *, ov::abi::D3DSurfaceDesc9 *);
  using GetRasterStatus = ov::HRESULT (*)(void *, ov::UINT, void *);
  using CreateIndexBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD,
                                            void **, void *);
  using SetRenderTarget = ov::HRESULT (*)(void *, ov::DWORD, void *);
  using GetRenderTarget = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using SetDepthStencil = ov::HRESULT (*)(void *, void *);
  using SetDialogBoxMode = ov::HRESULT (*)(void *, int);
  using CreateVertexDeclaration = ov::HRESULT (*)(void *, const void *, void **);
  using SetVertexDeclaration = ov::HRESULT (*)(void *, void *);
  using GetVertexDeclaration = ov::HRESULT (*)(void *, void **);
  using CreateShader = ov::HRESULT (*)(void *, const ov::DWORD *, void **);
  using SetShader = ov::HRESULT (*)(void *, void *);
  using GetShader = ov::HRESULT (*)(void *, void **);
  using ProcessVertices = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, void *, void *,
                                          ov::DWORD);
  using ShaderConstants = ov::HRESULT (*)(void *, ov::UINT, const void *, ov::UINT);
  using DeletePatch = ov::HRESULT (*)(void *, ov::UINT);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  void *device = makeDevice9(d3d9);

  struct ColoredVertex {
    float x, y, z, w;
    ov::u32 color;
  };
  const ColoredVertex triangle[] = {{-1, -1, 0, 1, 0xffff0000u},
                                    {1, -1, 0, 1, 0xffff0000u},
                                    {0, 1, 0, 1, 0xffff0000u}};
  CHECK(method<Clear>(device, 43)(device, 0, nullptr, 1, 0xff000000u, 1.0f, 0) == ov::S_OK);
  CHECK(method<SetFVF>(device, 89)(device, ov::abi::D3DFVF_XYZRHW | ov::abi::D3DFVF_DIFFUSE) ==
        ov::S_OK);
  CHECK(method<DrawUp>(device, 83)(device, ov::abi::D3DPT_TRIANGLELIST, 1, triangle,
                                   sizeof(ColoredVertex)) == ov::S_OK);
  CHECK(method<Present>(device, 17)(device, nullptr, nullptr, nullptr, nullptr) == ov::S_OK);

  const ov::Color pixel = ov::d3d::d3d9FrontSurface(device)->get(32, 32);
  CHECK(pixel.r == 0xff && pixel.g == 0 && pixel.b == 0 && pixel.a == 0xff);

  void *surface = nullptr;
  CHECK(method<CreateSurface>(device, 36)(device, 64, 64, ov::abi::D3DFMT_A8R8G8B8, 0, &surface,
                                          nullptr) == ov::S_OK);
  CHECK(method<GetFrontBuffer>(device, 33)(device, 0, surface) == ov::S_OK);
  ov::abi::D3DLockedRect locked{};
  const ov::Rect area{32, 32, 33, 33};
  CHECK(method<LockRect>(surface, 13)(surface, &locked, &area, 0) == ov::S_OK);
  CHECK(locked.bits != nullptr);
  const auto *bytes = static_cast<const unsigned char *>(locked.bits);
  CHECK(bytes[2] == 0xff && bytes[1] == 0 && bytes[0] == 0 && bytes[3] == 0xff);
  CHECK(method<UnlockRect>(surface, 14)(surface) == ov::S_OK);
  // D3D9 lock contract: unlock-when-not-locked and double-lock are invalid.
  CHECK(method<UnlockRect>(surface, 14)(surface) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<LockRect>(surface, 13)(surface, &locked, &area, 0) == ov::S_OK);
  CHECK(method<LockRect>(surface, 13)(surface, &locked, &area, 0) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<UnlockRect>(surface, 14)(surface) == ov::S_OK);
  // Texture uses a separate unlock path; guard it too.
  using CreateTex9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                     ov::DWORD, void **, void *);
  using TexLock = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DLockedRect *, const ov::Rect *,
                                  ov::DWORD);
  using TexUnlock = ov::HRESULT (*)(void *, ov::DWORD);
  void *tex = nullptr;
  CHECK(method<CreateTex9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0, &tex,
                                       nullptr) == ov::S_OK);
  ov::abi::D3DLockedRect texLocked{};
  CHECK(method<TexUnlock>(tex, 20)(tex, 0) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<TexLock>(tex, 19)(tex, 0, &texLocked, nullptr, 0) == ov::S_OK);
  CHECK(method<TexLock>(tex, 19)(tex, 0, &texLocked, nullptr, 0) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<TexUnlock>(tex, 20)(tex, 0) == ov::S_OK);
  CHECK(method<Release>(tex, 2)(tex) == 0);

  void *out = reinterpret_cast<void *>(1);
  CHECK(method<GetBackBuffer>(device, 18)(device, 0, 0, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetBackBuffer>(device, 18)(device, 1, 0, 0, &out) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(out == nullptr);
  out = reinterpret_cast<void *>(1);
  CHECK(method<GetBackBuffer>(device, 18)(device, 0, 1, 0, &out) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(out == nullptr);
  out = reinterpret_cast<void *>(1);
  CHECK(method<GetBackBuffer>(device, 18)(device, 0, 0, 1, &out) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(out == nullptr);
  CHECK(method<GetBackBuffer>(device, 18)(device, 0, 0, 0, &out) == ov::S_OK);
  CHECK(out != nullptr);
  CHECK(method<AddRef>(out, 1)(out) == 2);
  CHECK(method<Release>(out, 2)(out) == 1);

  void *queried = nullptr;
  CHECK(method<QueryInterface>(out, 0)(out, ov::abi::IID_IDirect3DSurface9, &queried) == ov::S_OK);
  CHECK(queried == out);
  CHECK(method<Release>(queried, 2)(queried) == 1);

  void *owner = nullptr;
  CHECK(method<GetDevice>(out, 3)(out, &owner) == ov::S_OK);
  CHECK(owner == device);
  CHECK(method<Release>(owner, 2)(owner) == 1);

  ov::abi::D3DSurfaceDesc9 desc{};
  CHECK(method<GetDesc>(out, 12)(out, &desc) == ov::S_OK);
  CHECK(desc.format == ov::abi::D3DFMT_A8R8G8B8);
  CHECK(desc.width == 64 && desc.height == 64);

  ov::abi::D3DLockedRect backLocked{};
  CHECK(method<LockRect>(out, 13)(out, &backLocked, &area, 0) == ov::S_OK);
  CHECK(backLocked.bits != nullptr);
  const auto *backBytes = static_cast<const unsigned char *>(backLocked.bits);
  CHECK(backBytes[2] == 0xff && backBytes[1] == 0 && backBytes[0] == 0 && backBytes[3] == 0xff);
  CHECK(method<UnlockRect>(out, 14)(out) == ov::S_OK);
  const ov::Rect outside{0, 0, 65, 65};
  CHECK(method<LockRect>(out, 13)(out, &backLocked, &outside, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<Release>(out, 2)(out) == 0);

  CHECK(method<GetRasterStatus>(device, 19)(device, 0, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<CreateIndexBuffer>(device, 27)(device, 16, 0, 101, 0, &out, nullptr) == ov::S_OK);
  CHECK(method<Release>(out, 2)(out) == 0);
  out = reinterpret_cast<void *>(1);
  CHECK(method<CreateIndexBuffer>(device, 27)(device, 16, 0, 99, 0, &out, nullptr) ==
        ov::E_INVALIDARG);
  CHECK(out == nullptr);
  out = reinterpret_cast<void *>(1);
  CHECK(method<CreateIndexBuffer>(device, 27)(device, 0, 0, 101, 0, &out, nullptr) ==
        ov::E_INVALIDARG);
  CHECK(out == nullptr);
  CHECK(method<SetRenderTarget>(device, 37)(device, 0, surface) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<GetRenderTarget>(device, 38)(device, 0, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<SetDepthStencil>(device, 39)(device, surface) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<SetDialogBoxMode>(device, 20)(device, 1) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<ProcessVertices>(device, 85)(device, 0, 0, 0, nullptr, nullptr, 0) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<CreateVertexDeclaration>(device, 86)(device, nullptr, &out) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<SetVertexDeclaration>(device, 87)(device, nullptr) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<GetVertexDeclaration>(device, 88)(device, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<CreateShader>(device, 91)(device, nullptr, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<SetShader>(device, 92)(device, nullptr) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<GetShader>(device, 93)(device, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<ShaderConstants>(device, 94)(device, 0, nullptr, 0) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<CreateShader>(device, 106)(device, nullptr, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<SetShader>(device, 107)(device, nullptr) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<GetShader>(device, 108)(device, &out) == ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<ShaderConstants>(device, 109)(device, 0, nullptr, 0) ==
        ov::abi::D3DERR_NOTAVAILABLE);
  CHECK(method<DeletePatch>(device, 117)(device, 1) == ov::abi::D3DERR_NOTAVAILABLE);

  CHECK(method<Release>(surface, 2)(surface) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testBackBufferOutlivesDevice() {
  using GetBackBuffer = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::DWORD, void **);
  using GetDevice = ov::HRESULT (*)(void *, void **);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  void *device = makeDevice9(d3d9);
  void *backBuffer = nullptr;
  CHECK(method<GetBackBuffer>(device, 18)(device, 0, 0, 0, &backBuffer) == ov::S_OK);
  CHECK(backBuffer != nullptr);
  CHECK(method<Release>(device, 2)(device) == 0);

  void *owner = reinterpret_cast<void *>(1);
  CHECK(method<GetDevice>(backBuffer, 3)(backBuffer, &owner) == ov::E_FAIL);
  CHECK(owner == nullptr);
  CHECK(method<Release>(backBuffer, 2)(backBuffer) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

ov::ULONG refCount(void *face) {
  const ov::ULONG afterAdd = method<AddRef>(face, 1)(face);
  CHECK(method<Release>(face, 2)(face) == afterAdd - 1);
  return afterAdd - 1;
}

void testPrivateDataOn(void *face, void *firstInterface, void *secondInterface) {
  const auto set = method<SetPrivateData>(face, 4);
  const auto get = method<GetPrivateData>(face, 5);
  const ov::Guid binaryTag = kIidTexture9;
  const ov::Guid interfaceTag = kIidVertexBuffer9;
  const ov::Guid absentTag = kIidSurface9;

  ov::DWORD size = 0;
  CHECK(get(face, binaryTag, nullptr, &size) == ov::E_FAIL);
  CHECK(get(face, binaryTag, nullptr, nullptr) == ov::E_INVALIDARG);
  CHECK(set(face, binaryTag, nullptr, 4, 0) == ov::E_INVALIDARG);

  const ov::u8 payload[] = {0xde, 0xad, 0xbe, 0xef, 0x42};
  ov::u8 output[8];
  std::memset(output, 0xcc, sizeof(output));
  CHECK(set(face, binaryTag, payload, sizeof(payload), 0) == ov::S_OK);
  CHECK(get(face, binaryTag, nullptr, &size) == ov::S_OK && size == sizeof(payload));
  size = sizeof(output);
  CHECK(get(face, binaryTag, output, &size) == ov::S_OK && size == sizeof(payload));
  CHECK(std::memcmp(output, payload, sizeof(payload)) == 0);
  CHECK(output[sizeof(payload)] == 0xcc);
  size = sizeof(payload) - 1;
  CHECK(get(face, binaryTag, output, &size) == ov::E_INVALIDARG && size == sizeof(payload));

  const ov::u8 replacement[] = {0x11, 0x22};
  CHECK(set(face, binaryTag, replacement, sizeof(replacement), 0) == ov::S_OK);
  std::memset(output, 0xcc, sizeof(output));
  size = sizeof(output);
  CHECK(get(face, binaryTag, output, &size) == ov::S_OK && size == sizeof(replacement));
  CHECK(std::memcmp(output, replacement, sizeof(replacement)) == 0);
  CHECK(output[sizeof(replacement)] == 0xcc);
  CHECK(set(face, binaryTag, nullptr, 0, 0) == ov::S_OK);
  CHECK(get(face, binaryTag, nullptr, &size) == ov::E_FAIL);
  CHECK(set(face, binaryTag, payload, sizeof(payload), 0) == ov::S_OK);
  CHECK(set(face, binaryTag, payload, 0, 0) == ov::S_OK);
  CHECK(get(face, binaryTag, nullptr, &size) == ov::E_FAIL);

  CHECK(refCount(firstInterface) == 1);
  CHECK(refCount(secondInterface) == 1);
  void *value = firstInterface;
  CHECK(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  CHECK(refCount(firstInterface) == 2);
  CHECK(set(face, interfaceTag, &value, 3, kD3DSPD_IUNKNOWN) == ov::E_INVALIDARG);
  CHECK(refCount(firstInterface) == 2);
  CHECK(get(face, absentTag, nullptr, &size) == ov::E_FAIL);

  void *retrieved = nullptr;
  size = sizeof(retrieved);
  CHECK(get(face, interfaceTag, &retrieved, &size) == ov::S_OK && size == sizeof(void *));
  CHECK(retrieved == firstInterface);
  CHECK(refCount(firstInterface) == 3);
  CHECK(method<Release>(retrieved, 2)(retrieved) == 2);
  CHECK(refCount(firstInterface) == 2);

  value = secondInterface;
  CHECK(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  CHECK(refCount(firstInterface) == 1);
  CHECK(refCount(secondInterface) == 2);
  retrieved = nullptr;
  size = sizeof(retrieved);
  CHECK(get(face, interfaceTag, &retrieved, &size) == ov::S_OK && retrieved == secondInterface);
  CHECK(refCount(secondInterface) == 3);
  CHECK(method<Release>(retrieved, 2)(retrieved) == 2);

  void *nullInterface = nullptr;
  CHECK(set(face, interfaceTag, &nullInterface, sizeof(nullInterface), kD3DSPD_IUNKNOWN) == ov::S_OK);
  CHECK(refCount(secondInterface) == 1);
  CHECK(get(face, interfaceTag, nullptr, &size) == ov::E_FAIL);
  value = firstInterface;
  CHECK(set(face, interfaceTag, &value, sizeof(value), kD3DSPD_IUNKNOWN) == ov::S_OK);
  CHECK(set(face, interfaceTag, nullptr, 0, kD3DSPD_IUNKNOWN) == ov::S_OK);
  CHECK(refCount(firstInterface) == 1);
  CHECK(get(face, interfaceTag, nullptr, &size) == ov::E_FAIL);
}

void testPrivateData() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using CreateTexture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD,
                                         ov::DWORD, ov::DWORD, void **, void *);
  using CreateBuffer9 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD,
                                        void **, void *);
  using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);

  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  CHECK(d3d9 != nullptr);
  void *device = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device) == ov::S_OK);

  void *texture = nullptr;
  CHECK(method<CreateTexture9>(device, 23)(device, 4, 4, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &texture, nullptr) == ov::S_OK);
  void *surface = nullptr;
  CHECK(method<GetLevel>(texture, 18)(texture, 0, &surface) == ov::S_OK);
  void *buffer = nullptr;
  CHECK(method<CreateBuffer9>(device, 26)(device, 16, 0, ov::abi::D3DFVF_XYZ, 0, &buffer,
                                          nullptr) == ov::S_OK);
  void *first = nullptr;
  void *second = nullptr;
  CHECK(method<CreateTexture9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &first, nullptr) == ov::S_OK);
  CHECK(method<CreateTexture9>(device, 23)(device, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                           &second, nullptr) == ov::S_OK);

  testPrivateDataOn(texture, first, second);
  testPrivateDataOn(surface, first, second);
  testPrivateDataOn(buffer, first, second);

  CHECK(method<Release>(surface, 2)(surface) == 1);
  CHECK(method<Release>(texture, 2)(texture) == 0);
  CHECK(method<Release>(buffer, 2)(buffer) == 0);
  CHECK(method<Release>(first, 2)(first) == 0);
  CHECK(method<Release>(second, 2)(second) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

} // namespace

int main() {
  ovtest::configureCrtReporting();
  std::fprintf(stderr, "START testAbiLayout\n");
  testAbiLayout();
  std::fprintf(stderr, "DONE testAbiLayout\n");
  std::fprintf(stderr, "START testVtableLayout\n");
  testVtableLayout();
  std::fprintf(stderr, "DONE testVtableLayout\n");
  std::fprintf(stderr, "START testBackendSelection\n");
  testBackendSelection();
  std::fprintf(stderr, "DONE testBackendSelection\n");
  std::fprintf(stderr, "START testInjectedBackendRouting\n");
  testInjectedBackendRouting();
  std::fprintf(stderr, "DONE testInjectedBackendRouting\n");
  std::fprintf(stderr, "START testInjectedBackendInputMapping\n");
  testInjectedBackendInputMapping();
  std::fprintf(stderr, "DONE testInjectedBackendInputMapping\n");
  std::fprintf(stderr, "START testStateBlockRoundTrip\n");
  testStateBlockRoundTrip();
  std::fprintf(stderr, "DONE testStateBlockRoundTrip\n");
  std::fprintf(stderr, "START testQueries\n");
  testQueries();
  std::fprintf(stderr, "DONE testQueries\n");
  std::fprintf(stderr, "START testDrawPresentAndUnsupported\n");
  testDrawPresentAndUnsupported();
  std::fprintf(stderr, "DONE testDrawPresentAndUnsupported\n");
  std::fprintf(stderr, "START testBackBufferOutlivesDevice\n");
  testBackBufferOutlivesDevice();
  std::fprintf(stderr, "DONE testBackBufferOutlivesDevice\n");
  std::fprintf(stderr, "START testPrivateData\n");
  testPrivateData();
  std::fprintf(stderr, "DONE testPrivateData\n");
  if (failures != 0)
    std::fprintf(stderr, "D3D9 tests failed: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
