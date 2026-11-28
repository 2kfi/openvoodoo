#include "ov/compat/d3d_abi.h"
#include "ov/compat/glide_abi.h"
#include "ov/compat/win32_abi.h"
#include "ov/config.h"
#include "ov/ov.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace {

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

using Fn = void (*)();

template <typename Signature> Signature method(void *face, size_t index) {
  auto **vtable = reinterpret_cast<Fn **>(face);
  return reinterpret_cast<Signature>((*vtable)[index]);
}

ov::Vertex vertex(float x, float y, float z, ov::u32 argb, float u = 0, float v = 0,
                  float nx = 0, float ny = 0, float nz = 1) {
  return {{x, y, z, 1}, {nx, ny, nz, 0}, ov::makeColor(argb), u, v};
}

void testSurface() {
  ov::Surface surface(4, 4, ov::PixelFormat::ARGB8888);
  surface.clear(ov::makeColor(0xff101010));
  CHECK(surface.get(0, 0).r == 0x10);
  surface.set(1, 2, ov::makeColor(0xff00ff00));
  CHECK(surface.get(1, 2).g == 0xff);

  ov::Surface paletteSurface(2, 2, ov::PixelFormat::PAL8);
  paletteSurface.palette->entries[1] = {10, 20, 30, 255};
  paletteSurface.set(0, 0, {0, 0, 0, 255});
  CHECK(paletteSurface.get(0, 0).r == 0);

  ov::Surface src(2, 2, ov::PixelFormat::ARGB8888);
  src.clear(ov::makeColor(0xffff0000));
  src.set(0, 0, ov::makeColor(0xff000000));
  ov::Surface dst(4, 4, ov::PixelFormat::ARGB8888);
  dst.clear(ov::makeColor(0xff0000ff));
  ov::BlitFlags flags;
  flags.sourceColorKey = true;
  flags.colorKey = 0xff000000;
  CHECK(dst.blit(src, {0, 0, 2, 2}, {1, 1, 3, 3}, flags));
  CHECK(dst.get(1, 1).b == 0xff);
  CHECK(dst.get(2, 2).r == 0xff);

  ov::BlitFlags stretch;
  stretch.stretch = true;
  CHECK(dst.blit(src, {0, 0, 2, 2}, {0, 0, 4, 4}, stretch));
  CHECK(dst.get(3, 3).r == 0xff);
}

void testRasterizer() {
  ov::Surface target(64, 64, ov::PixelFormat::ARGB8888);
  ov::Rasterizer raster(target);
  raster.setDepthTest(false);
  raster.clear(ov::makeColor(0xff000000));
  raster.setBlendMode(ov::BlendMode::None);
  const ov::Vertex triangle[] = {vertex(-1, -1, 0, 0xffff0000), vertex(1, -1, 0, 0xffff0000),
                                 vertex(0, 1, 0, 0xffff0000)};
  raster.drawTriangles(triangle, 3);
  CHECK(target.get(32, 32).r > 0x80);
  CHECK(target.get(2, 2).r == 0);

  target.clear(ov::makeColor(0xff000000));
  raster.setDepthTest(true);
  const ov::Vertex nearTriangle[] = {vertex(-1, -1, -0.5f, 0xffff0000),
                                     vertex(1, -1, -0.5f, 0xffff0000),
                                     vertex(0, 1, -0.5f, 0xffff0000)};
  const ov::Vertex farTriangle[] = {vertex(-1, -1, 0.5f, 0xff0000ff),
                                    vertex(1, -1, 0.5f, 0xff0000ff),
                                    vertex(0, 1, 0.5f, 0xff0000ff)};
  raster.drawTriangles(farTriangle, 3);
  raster.drawTriangles(nearTriangle, 3);
  CHECK(target.get(32, 32).r > 0x80);

  ov::Surface texture(2, 2, ov::PixelFormat::ARGB8888);
  texture.set(0, 0, ov::makeColor(0xff0000ff));
  texture.set(1, 0, ov::makeColor(0xff0000ff));
  texture.set(0, 1, ov::makeColor(0xff0000ff));
  texture.set(1, 1, ov::makeColor(0xff0000ff));
  raster.setTexture(&texture);
  raster.setTextureFilter(ov::TextureFilter::Nearest);
  target.clear(ov::makeColor(0xff000000));
  raster.setDepthTest(false);
  const ov::Vertex textured[] = {vertex(-1, -1, 0, 0xffffffff, 0, 0),
                                 vertex(1, -1, 0, 0xffffffff, 1, 0),
                                 vertex(0, 1, 0, 0xffffffff, 0.5f, 1)};
  raster.drawTriangles(textured, 3);
  CHECK(target.get(32, 32).b > 0x80);
  raster.setTexture(nullptr);

  target.clear(ov::makeColor(0xff000000));
  ov::Light light;
  light.type = ov::LightType::Directional;
  light.direction = {0, 0, -1, 0};
  light.diffuse = ov::makeColor(0xffffffff);
  raster.setLight(0, light);
  ov::Material material;
  material.diffuse = ov::makeColor(0xffffffff);
  raster.setMaterial(material);
  raster.drawTriangles(triangle, 3);
  CHECK(target.get(32, 32).r > 0x80);
  raster.disableLight(0);

  target.clear(ov::makeColor(0xff000000));
  raster.setFog(true, ov::makeColor(0xff00ff00), 0.4f, 0.6f);
  const ov::Vertex fogTriangle[] = {vertex(-1, -1, 0.8f, 0xffff0000),
                                    vertex(1, -1, 0.8f, 0xffff0000),
                                    vertex(0, 1, 0.8f, 0xffff0000)};
  raster.drawTriangles(fogTriangle, 3);
  CHECK(target.get(32, 32).g > 0x80);
  raster.setFog(false);
}

void testConfig() {
  const char *path = "/tmp/opencode/ov_test_config.ini";
  ov::Config config;
  config.set("general.width", 1024);
  config.set("general.fullscreen", true);
  config.set("general.backend", std::string("software"));
  CHECK(config.save(path));
  ov::Config loaded(path);
  CHECK(loaded.getInt("general.width", 0) == 1024);
  CHECK(loaded.getBool("general.fullscreen", false));
  CHECK(loaded.getString("general.backend", "") == "software");

  OVConfig *c = ov_config_load(path);
  CHECK(c != nullptr);
  CHECK(ov_config_get_int(c, "general.width", 0) == 1024);
  ov_config_set_int(c, "general.height", 768);
  CHECK(ov_config_save(c, path) == 1);
  ov_config_free(c);
  CHECK(ov::Config(path).getInt("general.height", 0) == 768);
}

void testDrawAbi() {
  using QueryInterface = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using CreateSurface = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *, void **, void *);
  using SetDisplayMode = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::u32, ov::u32);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, ov::abi::SurfaceDesc2 *, ov::u32, void *);
  using Blt = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, ov::abi::BltFx *);
  using Flip = ov::HRESULT (*)(void *, void *, ov::u32);
  using GetAttached = ov::HRESULT (*)(void *, ov::abi::Caps2 *, void **);
  using GetDesc = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *);
  using Release = ov::ULONG (*)(void *);
  using ColorFill = ov::HRESULT (*)(void *, ov::u32, ov::abi::PaletteEntry *, void **, void *);
  using SetEntries = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::abi::PaletteEntry *);
  using GetEntries = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::abi::PaletteEntry *);
  using SetPalette = ov::HRESULT (*)(void *, void *);
  using SetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, void *, ov::u32, ov::u32);
  using GetPrivateData = ov::HRESULT (*)(void *, const ov::Guid &, void *, ov::u32 *);

  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *unknown = nullptr;
  CHECK(method<QueryInterface>(draw, 0)(draw, ov::IID_IUnknown, &unknown) == ov::S_OK);
  CHECK(method<Release>(draw, 2)(draw) == 1);
  CHECK(method<SetDisplayMode>(draw, 21)(draw, 64, 64, 32, 60, 0) == ov::S_OK);

  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  desc.flags = ov::abi::DDSD_CAPS | ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT |
               ov::abi::DDSD_PIXELFORMAT | ov::abi::DDSD_BACKBUFFERCOUNT;
  desc.width = 64;
  desc.height = 64;
  desc.backBufferCount = 1;
  desc.caps.caps = ov::abi::DDSCAPS_PRIMARYSURFACE | ov::abi::DDSCAPS_COMPLEX | ov::abi::DDSCAPS_FLIP;
  desc.pixelFormat.size = sizeof(desc.pixelFormat);
  desc.pixelFormat.flags = ov::abi::DDPF_RGB;
  desc.pixelFormat.bitCount = 32;
  desc.pixelFormat.rMask = 0xff0000;
  desc.pixelFormat.gMask = 0xff00;
  desc.pixelFormat.bMask = 0xff;

  void *primary = nullptr;
  CHECK(method<CreateSurface>(draw, 6)(draw, &desc, &primary, nullptr) == ov::S_OK);

  void *back = nullptr;
  ov::abi::Caps2 backCaps{};
  backCaps.caps = ov::abi::DDSCAPS_BACKBUFFER;
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);

  ov::abi::SurfaceDesc2 locked{};
  CHECK(method<Lock>(back, 25)(back, nullptr, &locked, 0, nullptr) == ov::S_OK);
  CHECK(locked.width == 64 && locked.height == 64);
  CHECK(locked.pitch == 256);
  auto *pixels = static_cast<ov::u32 *>(locked.surface);
  pixels[32 * 64 + 32] = 0xff00ff00;

  ov::Rect source{0, 0, 16, 16};
  ov::Rect destination{8, 8, 24, 24};
  CHECK(method<Blt>(primary, 5)(primary, &destination, back, &source, 0, nullptr) == ov::S_OK);

  ov::abi::BltFx fx{};
  fx.value[20] = 0xff0000ff;
  ov::Rect fill{0, 0, 8, 8};
  CHECK(method<Blt>(primary, 5)(primary, &fill, nullptr, nullptr, ov::abi::DDBLT_COLORFILL, &fx) ==
        ov::S_OK);
  CHECK(method<Flip>(primary, 11)(primary, nullptr, 0) == ov::S_OK);

  void *palette = nullptr;
  ov::abi::PaletteEntry entries[16] = {};
  entries[0] = {1, 2, 3, 0};
  CHECK(method<ColorFill>(draw, 5)(draw, ov::abi::DDPCAPS_INITIALIZE | ov::abi::DDPCAPS_4BIT,
                                   entries, &palette, nullptr) == ov::S_OK);
  CHECK(method<SetPalette>(primary, 31)(primary, palette) == ov::S_OK);
  ov::abi::PaletteEntry readBack[1] = {};
  CHECK(method<GetEntries>(palette, 4)(palette, 0, 0, 1, readBack) == ov::S_OK);
  CHECK(readBack[0].red == 1 && readBack[0].green == 2 && readBack[0].blue == 3);
  CHECK(method<SetEntries>(palette, 6)(palette, 0, 0, 1, entries) == ov::S_OK);

  const ov::Guid tag{1, 2, 3, {4, 5, 6, 7, 8, 9, 10, 11}};
  ov::u32 value = 0x12345678;
  CHECK(method<SetPrivateData>(primary, 40)(primary, tag, &value, sizeof(value), 0) == ov::S_OK);
  ov::u32 result = 0;
  ov::u32 size = sizeof(result);
  CHECK(method<GetPrivateData>(primary, 41)(primary, tag, &result, &size) == ov::S_OK);
  CHECK(result == value);

  ov::abi::SurfaceDesc2 described{};
  described.size = sizeof(described);
  CHECK(method<GetDesc>(primary, 22)(primary, &described) == ov::S_OK);
  CHECK(described.width == 64 && described.pitch == 256);

  CHECK(method<Release>(back, 2)(back) == 0);
  CHECK(method<Release>(primary, 2)(primary) == 0);
  CHECK(method<Release>(palette, 2)(palette) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testCapi() {
  OVSurface *surface = ov_surface_create(32, 32, OV_FORMAT_ARGB8888);
  CHECK(surface != nullptr);
  ov_surface_clear(surface, 0xff123456);
  CHECK(ov_surface_pixel(surface, 0, 0) == 0xff123456);
  OVRasterizer *raster = ov_rasterizer_create(surface);
  CHECK(raster != nullptr);
  const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  ov_rasterizer_set_transform(raster, OV_TRANSFORM_WORLD, identity);
  ov_rasterizer_set_depth_test(raster, 0);
  ov_rasterizer_clear(raster, 0xff000000, 1.0f);
  const ov::u32 rgbColor = 0xffff0000;
  float vertices[30] = {-1, -1, 0, 1, 0, 0, 1, 0, 0, 0, 1, -1, 0, 1, 0, 0, 1, 0, 0, 0,
                              0,  1,  0, 1, 0, 0, 1, 0, 0, 0};
  for (int i = 0; i < 3; ++i)
    std::memcpy(&vertices[i * 10 + 7], &rgbColor, sizeof(rgbColor));
  ov_rasterizer_draw_triangles(raster, vertices, 3);
  CHECK((ov_surface_pixel(surface, 16, 16) & 0xffffff) == 0xff0000);
  ov_rasterizer_destroy(raster);
  ov_surface_destroy(surface);
}

void testD3dAbi() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using Release = ov::ULONG (*)(void *);
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using GetCaps = ov::HRESULT (*)(void *, void *);
  using Scene = ov::HRESULT (*)(void *);
  using Clear = ov::HRESULT (*)(void *, ov::DWORD, ov::Rect *, ov::DWORD, ov::DWORD, float,
                                ov::DWORD);
  using Draw7 = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, const void *, ov::DWORD, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::UINT, const void *, ov::UINT);
  using SetStream8 = ov::HRESULT (*)(void *, ov::UINT, void *, ov::UINT);
  using SetStream9 = ov::HRESULT (*)(void *, ov::UINT, void *, ov::UINT, ov::UINT);
  using Texture8 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **);
  using Texture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **, void *);
  using Buffer8 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **);
  using Buffer9 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **,
                                  void *);
  using Lock89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void **, ov::DWORD);
  using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);

  const float triangle[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};

  void *d3d7 = ov::Direct3DCreate7(0);
  CHECK(d3d7 != nullptr);
  void *unknown = nullptr;
  CHECK(method<Query>(d3d7, 0)(d3d7, ov::IID_IUnknown, &unknown) == ov::S_OK);
  CHECK(method<Release>(unknown, 2)(unknown) == 1);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);
  CHECK(method<GetCaps>(device7, 3)(device7, nullptr) == ov::E_INVALIDARG);
  CHECK(method<Scene>(device7, 5)(device7) == ov::S_OK);
  CHECK(method<Clear>(device7, 10)(device7, 0, nullptr, 0, 0xff000000, 1.0f, 0) == ov::S_OK);
  CHECK(method<Draw7>(device7, 25)(device7, ov::abi::D3DPT_TRIANGLELIST, ov::abi::D3DFVF_XYZ,
                                   static_cast<const void *>(triangle), 3, 0) == ov::S_OK);
  CHECK(method<Scene>(device7, 6)(device7) == ov::S_OK);
  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);

  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;

  void *d3d8 = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  CHECK(d3d8 != nullptr);
  void *device8 = nullptr;
  CHECK(method<Create89>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device8) == ov::S_OK);
  void *texture8 = nullptr;
  CHECK(method<Texture8>(device8, 20)(device8, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                      &texture8) == ov::S_OK);
  void *level8 = nullptr;
  CHECK(method<GetLevel>(texture8, 15)(texture8, 0, &level8) == ov::S_OK);
  CHECK(method<Release>(level8, 2)(level8) == 1);
  void *buffer8 = nullptr;
  CHECK(method<Buffer8>(device8, 23)(device8, sizeof(triangle) + 12, 0,
                                     ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0,
                                     &buffer8) == ov::S_OK);
  void *bytes8 = nullptr;
  CHECK(method<Lock89>(buffer8, 11)(buffer8, 0, 0, &bytes8, 0) == ov::S_OK);
  CHECK(bytes8 != nullptr);
  CHECK(method<Scene>(device8, 34)(device8) == ov::S_OK);
  CHECK(method<SetStream8>(device8, 83)(device8, 0, buffer8, 0) == ov::S_OK);
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, triangle, 12) ==
        ov::S_OK);
  CHECK(method<Scene>(device8, 35)(device8) == ov::S_OK);
  CHECK(method<Release>(buffer8, 2)(buffer8) == 0);
  CHECK(method<Release>(texture8, 2)(texture8) == 0);
  CHECK(method<Release>(device8, 2)(device8) == 0);
  CHECK(method<Release>(d3d8, 2)(d3d8) == 0);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  CHECK(d3d9 != nullptr);
  void *device9 = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device9) == ov::S_OK);
  void *texture9 = nullptr;
  CHECK(method<Texture9>(device9, 23)(device9, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0, &texture9,
                                      nullptr) == ov::S_OK);
  void *level9 = nullptr;
  CHECK(method<GetLevel>(texture9, 18)(texture9, 0, &level9) == ov::S_OK);
  CHECK(method<Release>(level9, 2)(level9) == 1);
  void *buffer9 = nullptr;
  CHECK(method<Buffer9>(device9, 26)(device9, sizeof(triangle), 0,
                                     ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0, &buffer9,
                                     nullptr) == ov::S_OK);
  CHECK(method<SetStream9>(device9, 100)(device9, 0, buffer9, 0, 12) == ov::S_OK);
  CHECK(method<DrawUp>(device9, 83)(device9, ov::abi::D3DPT_TRIANGLELIST, 1, triangle, 12) ==
        ov::S_OK);
  CHECK(method<Release>(buffer9, 2)(buffer9) == 0);
  CHECK(method<Release>(texture9, 2)(texture9) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testGlideAbi() {
  CHECK(grGlideInit() == FXTRUE);
  CHECK(grSstWinOpen(0, 0x7, 0, 0, 0, 1, 0) == FXTRUE);
  CHECK(grColorPackRGBA(0xff, 0x11, 0x22, 0x33) == 0x33ff1122u);
  CHECK(grVertexLayout(0, 0, 0) == FXTRUE);
  GrVertex a{};
  GrVertex b{};
  GrVertex c{};
  a.x = 320; a.y = 320; b.x = 400; b.y = 320; c.x = 320; c.y = 400;
  a.r = a.g = a.b = 255; b.r = b.g = b.b = 255; c.r = c.g = c.b = 255;
  a.a = b.a = c.a = 255;
  grDrawPoint(&a);
  grDrawLine(&a, &b);
  grDrawTriangle(&a, &b, &c);
  CHECK(guDrawTriangleWithClip(&a, &b, &c) == FXTRUE);
  grSstWinClose();
  grGlideShutdown();
}

} // namespace

int main() {
#if UINTPTR_MAX == 0xffffffffu
  static_assert(offsetof(ov::abi::SurfaceDesc2, pixelFormat) == 0x48);
  static_assert(offsetof(ov::abi::SurfaceDesc2, caps) == 0x68);
  static_assert(offsetof(ov::abi::SurfaceDesc2, textureStage) == 0x78);
  static_assert(sizeof(ov::abi::SurfaceDesc2) == 0x7c);
#else
  static_assert(offsetof(ov::abi::SurfaceDesc2, pixelFormat) == 0x50);
  static_assert(offsetof(ov::abi::SurfaceDesc2, caps) == 0x70);
  static_assert(offsetof(ov::abi::SurfaceDesc2, textureStage) == 0x80);
  static_assert(sizeof(ov::abi::SurfaceDesc2) == 0x88);
#endif
  static_assert(sizeof(ov::abi::PaletteEntry) == 4);

  testSurface();
  testRasterizer();
  testConfig();
  testDrawAbi();
  testCapi();
  testD3dAbi();
  testGlideAbi();
  if (failures != 0) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::puts("all checks passed");
  return 0;
}
