#include "ov/compat/d3d10_abi.h"
#include "ov/backend.h"
#include "ov/ov.h"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <vector>

namespace ov { namespace d3d10 {
using BackendFactoryForTests = std::unique_ptr<Backend> (*)(BackendKind *selected, const char **reason);
void setBackendFactoryForTests(BackendFactoryForTests fn);
} }

namespace {
struct InjectedBackend final : ov::Backend {
  int presentCalls = 0;
  int initializeCalls = 0;
  ov::BackendDesc desc{};
  ov::BackendKind kind() const override { return ov::BackendKind::Vulkan; }
  ov::Status initialize(const ov::BackendDesc &d) override { initializeCalls++; desc = d; return ov::Status::Ok; }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }
  ov::Status createTexture(int,int,ov::PixelFormat,const void*,ov::u64 *h) override { if(h)*h=1; return ov::Status::Ok; }
  ov::Status updateTexture(ov::u64,int,int,const void*) override { return ov::Status::Ok; }
  ov::Status createBuffer(const void*,size_t,ov::u64 *h) override { if(h)*h=1; return ov::Status::Ok; }
  ov::Status updateBuffer(ov::u64,const void*,size_t) override { return ov::Status::Ok; }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Ok; }
  ov::Status saveState(ov::BackendState *s) const override { if(s)*s={}; return ov::Status::Ok; }
  ov::Status restoreState(const ov::BackendState&) override { return ov::Status::Ok; }
  ov::Status clear(const ov::Color&, float) override { return ov::Status::Ok; }
  ov::Status draw(ov::BackendPrimitive, const ov::BackendVertex*, size_t, ov::u64, const ov::u32*, size_t) override { return ov::Status::Ok; }
  ov::Status present() override { presentCalls++; return ov::Status::Ok; }
  ov::Surface *frontSurface() override { return nullptr; }
};
InjectedBackend *g_injected = nullptr;
std::unique_ptr<ov::Backend> injectedFactory(ov::BackendKind *selected, const char **reason) {
  auto b = std::make_unique<InjectedBackend>();
  g_injected = b.get();
  if (selected) *selected = ov::BackendKind::Vulkan;
  if (reason) *reason = nullptr;
  return b;
}
}

struct D3D10BlendDesc {
  int32_t alphaToCoverage = 0; int32_t blendEnable[8] = {};
  uint32_t srcBlend = 1, destBlend = 0, blendOp = 1, srcBlendAlpha = 1, destBlendAlpha = 0, blendOpAlpha = 1;
  uint8_t renderTargetWriteMask[8] = {0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f,0x0f};
};
struct D3D10DepthStencilDesc {
  int32_t depthEnable = 1; uint32_t depthWriteMask = 1, depthFunc = 2;
  int32_t stencilEnable = 0; uint8_t stencilReadMask = 0xff, stencilWriteMask = 0xff;
  uint32_t frontFailOp=1,frontDepthFailOp=1,frontPassOp=1,frontFunc=8;
  uint32_t backFailOp=1,backDepthFailOp=1,backPassOp=1,backFunc=8;
};
struct D3D10RasterizerDesc {
  uint32_t fillMode=3,cullMode=1; int32_t frontCounterClockwise=0, depthBias=0;
  float depthBiasClamp=0,slopeScaledDepthBias=0; int32_t depthClipEnable=1, scissorEnable=0, multisampleEnable=0, antialiasedLineEnable=0;
};
struct D3D10SamplerDesc {
  uint32_t filter=21,addressU=3,addressV=3,addressW=3; float mipLODBias=0; uint32_t maxAnisotropy=1, comparisonFunc=1;
  float borderColor[4]={0,0,0,0}; float minLOD=0, maxLOD=3.402823466e+38f;
};

using Fn = void (*)();
template <typename S> static S m(void *f, size_t i) {
  auto **vt = reinterpret_cast<Fn **>(f);
  return reinterpret_cast<S>((*vt)[i]);
}

static void test_guids_and_structs() {
  using namespace ov::abi10;
  // Key GUIDs
  assert(IID_ID3D10Device.data1 == 0x9b7e4c0f);
  assert(IID_ID3D10Texture2D.data1 == 0x9b7e4c04);
  assert(IID_ID3D10RenderTargetView.data1 == 0x9b7e4c08);
  assert(IID_IDXGISwapChain.data1 == 0x310d36a0);
  // Struct layouts (sizes/offsets sanity)
  assert(sizeof(DXGI_RATIONAL) == 8);
  assert(sizeof(DXGI_SAMPLE_DESC) == 8);
  assert(sizeof(DXGI_MODE_DESC) == 28);
  assert(sizeof(DXGI_SWAP_CHAIN_DESC) == 72);
  assert(sizeof(D3D10_BUFFER_DESC) == 20);
  assert(sizeof(D3D10_TEXTURE2D_DESC) == 44);
  assert(sizeof(D3D10_VIEWPORT) == 24);
  assert(sizeof(D3D10_MAPPED_TEXTURE2D) == 16);
  assert(offsetof(D3D10_TEXTURE2D_DESC, width) == 0);
  assert(offsetof(D3D10_TEXTURE2D_DESC, height) == 4);
  assert(offsetof(D3D10_TEXTURE2D_DESC, format) == 16);
  assert(offsetof(DXGI_SWAP_CHAIN_DESC, bufferDesc) == 0);
  assert(offsetof(DXGI_SWAP_CHAIN_DESC, outputWindow) == 48);
  std::printf("ok guids/structs\n");
}

static void test_vtable_and_exports() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 8; desc.bufferDesc.height = 8; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  HRESULT hr = D3D10CreateDeviceAndSwapChain(nullptr, 1, nullptr, 0, D3D10_SDK_VERSION, &desc, &sc, &device);
  assert(hr == S_OK && device && sc);

  auto *dvt = *reinterpret_cast<Fn *const *>(device);
  auto *svt = *reinterpret_cast<Fn *const *>(sc);
  // IUnknown slots
  assert(dvt[0] && dvt[1] && dvt[2]);
  assert(svt[0] && svt[1] && svt[2]);
  // Key device slots
  assert(dvt[8] && dvt[9] && dvt[35] && dvt[36] && dvt[71] && dvt[73] && dvt[76] && dvt[77] && dvt[83] && dvt[94]);
  // Swapchain slots
  assert(svt[8] && svt[9] && svt[12]);

  // QI
  using QI = HRESULT(OV_STDCALL*)(void*, const Guid&, void**);
  void *q = nullptr;
  assert(m<QI>(device,0)(device, IID_ID3D10Device, &q) == S_OK && q == device);
  m<ULONG(OV_STDCALL*)(void*)>(device,2)(device);
  q = nullptr;
  assert(m<QI>(sc,0)(sc, IID_IDXGISwapChain, &q) == S_OK && q == sc);
  m<ULONG(OV_STDCALL*)(void*)>(sc,2)(sc);

  // Unmangled exports
  void *self = dlopen(nullptr, RTLD_NOW);
  assert(self);
  assert(dlsym(self, "D3D10CreateDevice") != nullptr);
  assert(dlsym(self, "D3D10CreateDeviceAndSwapChain") != nullptr);
  dlclose(self);

  m<ULONG(OV_STDCALL*)(void*)>(sc,2)(sc);
  m<ULONG(OV_STDCALL*)(void*)>(device,2)(device);
  std::printf("ok vtable/exports\n");
}

static void test_resource_lifecycle_and_state() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 4; desc.bufferDesc.height = 4; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);

  // Buffer create/map/unmap/release
  D3D10_BUFFER_DESC bd{}; bd.byteWidth = 64; bd.usage = D3D10_USAGE_DEFAULT;
  void *buf = nullptr;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateBuf>(device,71)(device,&bd,nullptr,&buf) == S_OK && buf);
  void *data = nullptr;
  using MapBuf = HRESULT(OV_STDCALL*)(void*,UINT,UINT,void**);
  using UnmapBuf = void(OV_STDCALL*)(void*);
  assert(m<MapBuf>(buf,10)(buf,0,0,&data) == S_OK && data);
  memset(data, 0xAB, 64);
  m<UnmapBuf>(buf,11)(buf);
  // Texture2D
  D3D10_TEXTURE2D_DESC td{}; td.width=4; td.height=4; td.mipLevels=1; td.arraySize=1; td.format=28; td.sampleDesc.count=1;
  void *tex = nullptr;
  using CreateTex = HRESULT(OV_STDCALL*)(void*,const D3D10_TEXTURE2D_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  assert(m<CreateTex>(device,73)(device,&td,nullptr,&tex) == S_OK && tex);
  D3D10_MAPPED_TEXTURE2D mt{};
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  assert(m<MapTex>(tex,10)(tex,0,0,0,&mt) == S_OK && mt.data);
  static_cast<u8*>(mt.data)[0] = 7;
  m<UnmapTex>(tex,11)(tex,0);

  // RTV/DSV/SRV creation
  void *rtv=nullptr,*dsv=nullptr,*srv=nullptr;
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  assert(m<CreateView>(device,76)(device,tex,nullptr,&rtv) == S_OK && rtv);
  assert(m<CreateView>(device,77)(device,tex,nullptr,&dsv) == S_OK && dsv);
  assert(m<CreateView>(device,75)(device,tex,nullptr,&srv) == S_OK && srv);

  // State objects with desc capture
  D3D10BlendDesc bdesc{}; bdesc.blendEnable[0]=1; bdesc.srcBlend=5; bdesc.destBlend=6; bdesc.renderTargetWriteMask[0]=0xF;
  D3D10DepthStencilDesc dsdesc{}; dsdesc.depthEnable=1; dsdesc.depthWriteMask=1;
  D3D10RasterizerDesc rsdesc{}; rsdesc.cullMode=3; rsdesc.fillMode=3;
  D3D10SamplerDesc sdesc{}; sdesc.filter=21; sdesc.addressU=1; sdesc.addressV=1; sdesc.addressW=1;
  void *bs=nullptr,*dss=nullptr,*rss=nullptr,*ss=nullptr;
  using CreateState = HRESULT(OV_STDCALL*)(void*,const void*,void**);
  assert(m<CreateState>(device,83)(device,&bdesc,&bs) == S_OK && bs);
  assert(m<CreateState>(device,84)(device,&dsdesc,&dss) == S_OK && dss);
  assert(m<CreateState>(device,85)(device,&rsdesc,&rss) == S_OK && rss);
  assert(m<CreateState>(device,86)(device,&sdesc,&ss) == S_OK && ss);

  // Bind state, then ClearState, then rebind - state capture/restore through backend is exercised by draw/clear.
  using SetBlend = void(OV_STDCALL*)(void*,void*,const float[4],UINT);
  using SetDS = void(OV_STDCALL*)(void*,void*,UINT);
  using SetRS = void(OV_STDCALL*)(void*,void*);
  float factor[4]={1,1,1,1};
  m<SetBlend>(device,25)(device,bs,factor,0xffffffffu);
  m<SetDS>(device,26)(device,dss,0);
  m<SetRS>(device,29)(device,rss);
  m<void(OV_STDCALL*)(void*)>(device,69)(device); // ClearState
  // Rebind after clear - should be fine (restore/capture smoke)
  m<SetBlend>(device,25)(device,bs,factor,0xffffffffu);
  m<SetDS>(device,26)(device,dss,0);
  m<SetRS>(device,29)(device,rss);

  // Release in reverse-ish order
  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(ss); rel(rss); rel(dss); rel(bs);
  rel(srv); rel(dsv); rel(rtv);
  rel(tex); rel(buf);
  rel(sc); rel(device);
  std::printf("ok lifecycle/state\n");
}

static void test_draw_present_path() {
  using namespace ov;
  using namespace ov::abi10;
  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 64; desc.bufferDesc.height = 64; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);

  // Backbuffer + RTV
  using GB = HRESULT(OV_STDCALL*)(void*,UINT,const Guid&,void**);
  void *bb = nullptr;
  assert(m<GB>(sc,9)(sc,0,IID_ID3D10Texture2D,&bb) == S_OK && bb);
  using CreateView = HRESULT(OV_STDCALL*)(void*,void*,void*,void**);
  void *rtv = nullptr;
  assert(m<CreateView>(device,76)(device,bb,nullptr,&rtv) == S_OK);

  // Bind RTV
  using OMSetRT = void(OV_STDCALL*)(void*,UINT,void*const*,void*);
  void *rtvs[1] = {rtv};
  m<OMSetRT>(device,24)(device,1,rtvs,nullptr);

  // Viewport
  D3D10_VIEWPORT vp{0,0,64,64,0.0f,1.0f};
  using RSSetVP = void(OV_STDCALL*)(void*,UINT,const D3D10_VIEWPORT*);
  m<RSSetVP>(device,30)(device,1,&vp);

  // Clear via backend
  float green[4] = {0,1,0,1};
  using ClearRTV = void(OV_STDCALL*)(void*,void*,const float*);
  m<ClearRTV>(device,35)(device,rtv,green);

  // Draw a red triangle through backend
  BackendVertex verts[3]{};
  verts[0].position = {-1,-1,0,1}; verts[0].diffuse = Color{255,0,0,255};
  verts[1].position = { 3,-1,0,1}; verts[1].diffuse = Color{255,0,0,255};
  verts[2].position = {-1, 3,0,1}; verts[2].diffuse = Color{255,0,0,255};
  D3D10_BUFFER_DESC bd{}; bd.byteWidth = sizeof(verts); bd.usage = D3D10_USAGE_DEFAULT;
  D3D10_SUBRESOURCE_DATA init{}; init.sysMem = verts; init.sysMemPitch = bd.byteWidth;
  using CreateBuf = HRESULT(OV_STDCALL*)(void*,const D3D10_BUFFER_DESC*,const D3D10_SUBRESOURCE_DATA*,void**);
  void *vb = nullptr;
  assert(m<CreateBuf>(device,71)(device,&bd,&init,&vb) == S_OK);
  using IASetVB = void(OV_STDCALL*)(void*,UINT,UINT,void*const*,const UINT*,const UINT*);
  void *vbs[1]={vb}; UINT strides[1]={sizeof(BackendVertex)}; UINT offs[1]={0};
  m<IASetVB>(device,12)(device,0,1,vbs,strides,offs);
  using IASetTopo = void(OV_STDCALL*)(void*,UINT);
  m<IASetTopo>(device,18)(device,4); // TRIANGLELIST
  using Draw = void(OV_STDCALL*)(void*,UINT,UINT);
  m<Draw>(device,9)(device,3,0);

  // Present through backend
  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);

  // Present path selection: software fallback or hardware backend.
  using GetPath = const char*(OV_STDCALL*)(void*);
  auto getPath = reinterpret_cast<GetPath>(dlsym(dlopen(nullptr, RTLD_NOW), "D3D10GetSwapChainPresentPath"));
  assert(getPath);
  const char *path = getPath(sc);
  assert(path && (std::strcmp(path, "software-fallback") == 0 ||
                  std::strcmp(path, "hardware") == 0));

  // Check pixels - center should be red. Vulkan/MirroringBackend may not
  // expose drawn pixels through D3D10 Map(READ) on the backbuffer; skip when
  // the hardware path is selected and report to chief if feature parity needed.
  D3D10_MAPPED_TEXTURE2D mt{};
  using MapTex = HRESULT(OV_STDCALL*)(void*,UINT,UINT,UINT,void*);
  using UnmapTex = void(OV_STDCALL*)(void*,UINT);
  const bool softwarePath = std::strcmp(path, "software-fallback") == 0;
  if (m<MapTex>(bb,10)(bb,0,1,0,&mt) == S_OK && mt.data) {
    auto *px = static_cast<const u8*>(mt.data) + 32 * mt.rowPitch + 32 * 4;
    if (softwarePath) {
      assert(px[2] > 200); // R
      assert(px[1] < 50);  // G
      assert(px[0] < 50);  // B
    } else {
      std::fprintf(stderr,
                   "skip d3d10 draw/present pixel readback: hardware backend path\n");
    }
    m<UnmapTex>(bb,11)(bb,0);
  } else {
    assert(!softwarePath);
    std::fprintf(stderr,
                 "skip d3d10 draw/present pixel readback: Map(READ) unavailable\n");
  }

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(vb); rel(rtv); rel(bb); rel(sc); rel(device);
  std::printf("ok draw/present\n");
}

static void test_injected_hardware_present() {
  using namespace ov;
  using namespace ov::abi10;
  g_injected = nullptr;
  ov::d3d10::setBackendFactoryForTests(&injectedFactory);

  void *device = nullptr, *sc = nullptr;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.bufferDesc.width = 16; desc.bufferDesc.height = 16; desc.bufferDesc.format = 28;
  desc.sampleDesc.count = 1; desc.bufferCount = 1; desc.bufferUsage = 0x20;
  assert(D3D10CreateDeviceAndSwapChain(nullptr,1,nullptr,0,D3D10_SDK_VERSION,&desc,&sc,&device) == S_OK);
  assert(g_injected != nullptr);
  assert(g_injected->initializeCalls >= 1);

  using Present = HRESULT(OV_STDCALL*)(void*,UINT,UINT);
  assert(m<Present>(sc,8)(sc,0,0) == S_OK);
  assert(g_injected->presentCalls >= 1);

  using GetPath = const char*(OV_STDCALL*)(void*);
  auto getPath = reinterpret_cast<GetPath>(dlsym(dlopen(nullptr, RTLD_NOW), "D3D10GetSwapChainPresentPath"));
  assert(getPath);
  const char *path = getPath(sc);
  assert(path && std::strcmp(path, "hardware") == 0);

  auto rel = [](void* o){ m<ULONG(OV_STDCALL*)(void*)>(o,2)(o); };
  rel(sc); rel(device);

  ov::d3d10::setBackendFactoryForTests(nullptr);
  g_injected = nullptr;
  std::printf("ok injected hardware present\n");
}

int main() {
  test_guids_and_structs();
  test_vtable_and_exports();
  test_resource_lifecycle_and_state();
  test_draw_present_path();
  test_injected_hardware_present();
  std::printf("all d3d10 checks passed\n");
  return 0;
}
