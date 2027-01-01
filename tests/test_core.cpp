#include "ov/backend.h"
#include "ov/compat/com_stubs.h"
#include "ov/compat/d3d10_abi.h"
#include "ov/compat/d3d11_abi.h"
#include "ov/compat/d3d12_abi.h"
#include "ov/compat/d3d_abi.h"
#include "ov/compat/glide_abi.h"
#include "ov/compat/win32_abi.h"
#include "ov/config.h"
#include "ov/ov.h"
#include "ov/rasterizer.h"
#include "ov/surface.h"
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

int failures = 0;

std::filesystem::path tempTestPath(const std::string &prefix) {
  static const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
  static unsigned long long counter = 0;
  return std::filesystem::temp_directory_path() /
         (prefix + "_" + std::to_string(seed) + "_" + std::to_string(counter++));
}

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

ov::compat::Fn vtableSlot(void *face, size_t index) {
  auto **vtable = reinterpret_cast<ov::compat::Fn **>(face);
  return (*vtable)[index];
}

void checkVtable(void *face, size_t filled) {
  CHECK(vtableSlot(face, filled - 1) != nullptr);
  CHECK(vtableSlot(face, filled) == nullptr);
}

void checkStub(void *face, size_t index, int arity) {
  CHECK(vtableSlot(face, index) == ov::compat::stubFor(arity));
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

  // Fully clipped copies are successful no-ops, not huge unsigned memcpy sizes.
  ov::BlitFlags copy;
  CHECK(dst.blit(src, {0, 0, 2, 2}, {10, 0, 12, 2}, copy));
  CHECK(dst.blit(src, {10, 0, 12, 2}, {0, 0, 2, 2}, copy));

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
  const std::string path = tempTestPath("ov_test_config").string() + ".ini";
  ov::Config config;
  config.set("general.width", 1024);
  config.set("general.fullscreen", true);
  config.set("general.backend", std::string("software"));
  CHECK(config.save(path));
  ov::Config loaded(path);
  CHECK(loaded.getInt("general.width", 0) == 1024);
  CHECK(loaded.getBool("general.fullscreen", false));
  CHECK(loaded.getString("general.backend", "") == "software");

  OVConfig *c = ov_config_load(path.c_str());
  CHECK(c != nullptr);
  CHECK(ov_config_has(c, "general.width") == 1);
  CHECK(ov_config_has(c, "general.missing") == 0);
  CHECK(ov_config_get_int(c, "general.width", 0) == 1024);
  ov_config_set_int(c, "general.height", 768);
  CHECK(ov_config_save(c, path.c_str()) == 1);
  ov_config_free(c);
  CHECK(ov::Config(path).getInt("general.height", 0) == 768);
  std::error_code ec;
  std::filesystem::remove(path, ec);

  // save() must group sections deterministically (no duplicate headers).
  const std::string orderPath = tempTestPath("ov_test_config_order").string() + ".ini";
  ov::Config ordered;
  ordered.set("voodoo.width", 640);
  ordered.set("directx.vsync", 1);
  ordered.set("voodoo.height", 480);
  ordered.set("directx.scale", 2);
  CHECK(ordered.has("voodoo.width"));
  CHECK(!ordered.has("voodoo.missing"));
  CHECK(ordered.save(orderPath));
  std::ifstream in(orderPath);
  std::string line;
  int voodooHeaders = 0;
  int directxHeaders = 0;
  while (std::getline(in, line)) {
    if (line == "[voodoo]")
      ++voodooHeaders;
    if (line == "[directx]")
      ++directxHeaders;
  }
  CHECK(voodooHeaders == 1);
  CHECK(directxHeaders == 1);
  const ov::Config reloaded(orderPath);
  CHECK(reloaded.getInt("voodoo.width", 0) == 640);
  CHECK(reloaded.getInt("voodoo.height", 0) == 480);
  CHECK(reloaded.getInt("directx.vsync", 0) == 1);
  CHECK(reloaded.getInt("directx.scale", 0) == 2);
  std::filesystem::remove(orderPath, ec);

  // C API null guards: null path/key/value must not crash.
  CHECK(ov_config_load(nullptr) == nullptr);
  CHECK(ov_config_save(nullptr, path.c_str()) == 0);
  ov::Config tmp;
  tmp.set("general.backend", std::string("software"));
  CHECK(tmp.save(path));
  OVConfig *guard = ov_config_load(path.c_str());
  CHECK(guard != nullptr);
  CHECK(ov_config_save(guard, nullptr) == 0);
  CHECK(ov_config_get_int(guard, nullptr, 42) == 42);
  CHECK(ov_config_get_bool(guard, nullptr, 1) == 1);
  CHECK(std::strcmp(ov_config_get_string(guard, nullptr, "fallback"), "fallback") == 0);
  ov_config_set_int(guard, nullptr, 1);
  ov_config_set_bool(guard, nullptr, 1);
  ov_config_set_string(guard, nullptr, "x");
  ov_config_set_string(guard, "general.backend", nullptr);
  CHECK(ov_config_get_string(guard, "general.backend", "missing")[0] == '\0');
  ov_config_free(guard);
  std::filesystem::remove(path, ec);

  // load() replaces prior contents (no stale keys from previous loads/sets).
  const std::string pathA = tempTestPath("ov_test_config_a").string() + ".ini";
  const std::string pathB = tempTestPath("ov_test_config_b").string() + ".ini";
  ov::Config a;
  a.set("general.width", 800);
  CHECK(a.save(pathA));
  ov::Config b;
  b.set("other.name", std::string("x"));
  CHECK(b.save(pathB));
  CHECK(b.load(pathA));
  CHECK(b.getInt("general.width", 0) == 800);
  CHECK(b.getString("other.name", "gone") == "gone");
  std::filesystem::remove(pathA, ec);
  std::filesystem::remove(pathB, ec);

  OVConfig *n = ov_config_new();
  CHECK(n != nullptr);
  ov_config_set_int(n, "general.width", 320);
  CHECK(ov_config_get_int(n, "general.width", 0) == 320);
  ov_config_clear(n);
  CHECK(ov_config_get_int(n, "general.width", 7) == 7);
  ov_config_free(n);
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
  using SetCooperativeLevel = ov::HRESULT (*)(void *, void *, ov::u32);
  using NoArgs = ov::HRESULT (*)(void *);

  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  void *unknown = nullptr;
  CHECK(method<QueryInterface>(draw, 0)(draw, ov::IID_IUnknown, &unknown) == ov::S_OK);
  CHECK(method<Release>(draw, 2)(draw) == 1);
  CHECK(method<SetCooperativeLevel>(draw, 20)(draw, nullptr, 0) == ov::S_OK);
  CHECK(method<NoArgs>(draw, 26)(draw) == ov::S_OK);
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

  const ov::Rect outside{100, 100, 200, 200};
  ov::abi::SurfaceDesc2 clipped{};
  CHECK(method<Lock>(primary, 25)(primary, const_cast<ov::Rect *>(&outside), &clipped, 0, nullptr) ==
        ov::S_OK);
  CHECK(clipped.surface == nullptr);

  ov::abi::SurfaceDesc2 pal8Desc{};
  pal8Desc.size = sizeof(pal8Desc);
  pal8Desc.flags = ov::abi::DDSD_CAPS | ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT |
                   ov::abi::DDSD_PIXELFORMAT;
  pal8Desc.width = 4;
  pal8Desc.height = 4;
  pal8Desc.pixelFormat.size = sizeof(pal8Desc.pixelFormat);
  pal8Desc.pixelFormat.flags = ov::abi::DDPF_PALETTEINDEXED8;
  pal8Desc.pixelFormat.bitCount = 8;
  void *pal8 = nullptr;
  CHECK(method<CreateSurface>(draw, 6)(draw, &pal8Desc, &pal8, nullptr) == ov::S_OK);
  ov::Rect huge{-5, -5, 100, 100};
  ov::abi::BltFx pal8Fx{};
  pal8Fx.value[20] = 1;
  CHECK(method<Blt>(pal8, 5)(pal8, &huge, nullptr, nullptr, ov::abi::DDBLT_COLORFILL, &pal8Fx) ==
        ov::S_OK);
  CHECK(method<Release>(pal8, 2)(pal8) == 0);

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

  CHECK(method<Release>(back, 2)(back) == 1);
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

void testCapiBreadth() {
  CHECK(std::strcmp(ov_version(), "0.2.0") == 0);

  ov_rasterizer_set_viewport(nullptr, 0, 0, 1, 1);
  ov_rasterizer_set_transform(nullptr, OV_TRANSFORM_WORLD, nullptr);
  ov_rasterizer_set_texture(nullptr, nullptr);
  ov_rasterizer_set_blend(nullptr, OV_BLEND_NONE);
  ov_rasterizer_set_depth_test(nullptr, 0);
  ov_rasterizer_set_fog(nullptr, 0, 0, 0.0f, 1.0f);
  ov_rasterizer_clear(nullptr, 0, 1.0f);
  CHECK(ov_rasterizer_create(nullptr) == nullptr);
  CHECK(ov_surface_width(nullptr) == 0);
  CHECK(ov_surface_height(nullptr) == 0);
  CHECK(ov_surface_pixel(nullptr, 0, 0) == 0);
  ov_surface_clear(nullptr, 0);
  ov_surface_set(nullptr, 0, 0, 0);
  CHECK(ov_surface_blit(nullptr, nullptr, 0, 0, 0, 0, 0, 0, 0, 0, 0) == 0);
  ov_rasterizer_draw_triangles(nullptr, nullptr, 0);
  ov_rasterizer_draw_lines(nullptr, nullptr, 0);

  OVSurface *ts = ov_surface_create(2, 2, OV_FORMAT_ARGB8888);
  OVRasterizer *tr = ov_rasterizer_create(ts);
  float bad[16] = {2,0,0,0, 0,2,0,0, 0,0,2,0, 0,0,0,2};
  ov_rasterizer_set_transform(tr, 99, bad); /* invalid state must be ignored */
  ov_rasterizer_set_transform(tr, OV_TRANSFORM_WORLD, bad);
  ov_rasterizer_clear(tr, 0xff000000, 1.0f);
  ov_rasterizer_destroy(tr);
  ov_surface_destroy(ts);

  OVSurface *sized = ov_surface_create(7, 5, OV_FORMAT_ARGB8888);
  CHECK(sized != nullptr);
  CHECK(ov_surface_width(sized) == 7);
  CHECK(ov_surface_height(sized) == 5);
  CHECK(ov_surface_format(sized) == OV_FORMAT_ARGB8888);
  CHECK(ov_surface_format(nullptr) == OV_FORMAT_ARGB8888);
  ov_surface_clear(sized, 0xff000000);
  ov_surface_set(sized, 2, 1, 0xff00aabb);
  CHECK(ov_surface_pixel(sized, 2, 1) == 0xff00aabb);
  CHECK(ov_surface_pixel(sized, 3, 1) == 0xff000000);
  ov_surface_destroy(sized);

  CHECK(ov_surface_create(4, 4, 999) == nullptr);
  OVSurface *rgb565 = ov_surface_create(2, 2, OV_FORMAT_RGB565);
  CHECK(rgb565 != nullptr);
  CHECK(ov_surface_format(rgb565) == OV_FORMAT_RGB565);
  ov_surface_destroy(rgb565);

  OVSurface *src = ov_surface_create(2, 2, OV_FORMAT_ARGB8888);
  OVSurface *dst = ov_surface_create(4, 4, OV_FORMAT_ARGB8888);
  CHECK(src != nullptr && dst != nullptr);
  ov_surface_clear(src, 0xff000000);
  ov_surface_set(src, 0, 0, 0xffff0000);
  ov_surface_set(src, 1, 1, 0xff00ff00);
  ov_surface_clear(dst, 0xff0000ff);
  CHECK(ov_surface_blit(dst, src, 0, 0, 2, 2, 1, 1, 2, 2, 0) == 1);
  CHECK(ov_surface_pixel(dst, 1, 1) == 0xffff0000);
  CHECK(ov_surface_pixel(dst, 2, 2) == 0xff00ff00);
  CHECK(ov_surface_blit(dst, src, 0, 0, 2, 2, 0, 0, 4, 4, 0) == 0);
  CHECK(ov_surface_blit(dst, src, 0, 0, 0, 0, 0, 0, 0, 0, 0) == 0);
  CHECK(ov_surface_blit(dst, src, 0, 0, 2, 2, 0, 0, 4, 4, 4) == 1);
  CHECK(ov_surface_pixel(dst, 3, 3) == 0xff00ff00);
  ov_surface_destroy(src);
  ov_surface_destroy(dst);

  auto setVertex = [](float *v, float x, float y, float z, ov::u32 argb) {
    v[0] = x;
    v[1] = y;
    v[2] = z;
    v[3] = 1;
    v[4] = 0;
    v[5] = 0;
    v[6] = 1;
    std::memcpy(&v[7], &argb, sizeof(argb));
    v[8] = 0;
    v[9] = 0;
  };
  float line[20];
  setVertex(&line[0], -1, 0, 0, 0xffff0000);
  setVertex(&line[10], 1, 0, 0, 0xffff0000);

  OVSurface *target = ov_surface_create(32, 32, OV_FORMAT_ARGB8888);
  CHECK(target != nullptr);
  OVRasterizer *raster = ov_rasterizer_create(target);
  CHECK(raster != nullptr);
  ov_rasterizer_clear(raster, 0xff000000, 1.0f);
  ov_rasterizer_set_depth_test(raster, 0);
  ov_rasterizer_draw_lines(raster, line, 2);
  CHECK(ov_surface_pixel(target, 16, 16) == 0xffff0000);
  CHECK(ov_surface_pixel(target, 16, 4) == 0xff000000);

  ov_surface_clear(target, 0xff000000);
  ov_rasterizer_set_viewport(raster, 8, 8, 16, 16);
  ov_rasterizer_draw_lines(raster, line, 2);
  CHECK(ov_surface_pixel(target, 16, 16) == 0xffff0000);
  CHECK(ov_surface_pixel(target, 4, 16) == 0xff000000);
  CHECK(ov_surface_pixel(target, 28, 16) == 0xff000000);
  ov_rasterizer_destroy(raster);
  ov_surface_destroy(target);

  float triangle[30];
  setVertex(&triangle[0], -1, -1, 0.8f, 0xffff0000);
  setVertex(&triangle[10], 1, -1, 0.8f, 0xffff0000);
  setVertex(&triangle[20], 0, 1, 0.8f, 0xffff0000);
  target = ov_surface_create(64, 64, OV_FORMAT_ARGB8888);
  CHECK(target != nullptr);
  raster = ov_rasterizer_create(target);
  CHECK(raster != nullptr);
  ov_rasterizer_clear(raster, 0xff000000, 1.0f);
  ov_rasterizer_set_depth_test(raster, 0);
  ov_rasterizer_set_fog(raster, 1, 0xff00ff00, 0.0f, 0.5f);
  ov_rasterizer_draw_triangles(raster, triangle, 3);
  const ov::u32 fogPixel = ov_surface_pixel(target, 32, 32);
  CHECK(((fogPixel >> 8) & 0xff) > 0x80);
  CHECK(((fogPixel >> 16) & 0xff) < 0x40);
  ov_surface_clear(target, 0xff000000);
  ov_rasterizer_set_fog(raster, 0, 0xff00ff00, 0.0f, 0.5f);
  ov_rasterizer_draw_triangles(raster, triangle, 3);
  CHECK(((ov_surface_pixel(target, 32, 32) >> 16) & 0xff) > 0x80);
  ov_rasterizer_destroy(raster);
  ov_surface_destroy(target);

  const std::string path = tempTestPath("ov_test_capi_config").string() + ".ini";
  std::FILE *file = std::fopen(path.c_str(), "w");
  CHECK(file != nullptr);
  if (file != nullptr) {
    std::fputs("[general]\nfullscreen=true\nbackend=software\n", file);
    std::fclose(file);
  }
  OVConfig *config = ov_config_load(path.c_str());
  CHECK(config != nullptr);
  if (config != nullptr) {
    CHECK(ov_config_get_bool(config, "general.fullscreen", 0) == 1);
    CHECK(ov_config_get_bool(config, "general.missing", 1) == 1);
    CHECK(ov_config_get_bool(config, "general.missing", 0) == 0);
    ov_config_set_bool(config, "general.fullscreen", 0);
    CHECK(ov_config_get_bool(config, "general.fullscreen", 1) == 0);
    ov_config_set_bool(config, "general.fullscreen", 1);
    CHECK(ov_config_get_bool(config, "general.fullscreen", 0) == 1);
    CHECK(std::strcmp(ov_config_get_string(config, "general.backend", "fallback"), "software") == 0);
    CHECK(std::strcmp(ov_config_get_string(config, "general.missing", "fallback"), "fallback") == 0);
    ov_config_set_string(config, "general.backend", "vulkan");
    CHECK(std::strcmp(ov_config_get_string(config, "general.backend", "fallback"), "vulkan") == 0);
    ov_config_free(config);
  }
  std::error_code ec;
  std::filesystem::remove(path, ec);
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
  using NoArgs = ov::HRESULT (*)(void *);
  using DrawPrimitive = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using SurfaceDesc8 = ov::HRESULT (*)(void *, ov::abi::D3DSurfaceDesc8 *);
  using SurfaceDesc9 = ov::HRESULT (*)(void *, ov::abi::D3DSurfaceDesc9 *);
  using LockRect = ov::HRESULT (*)(void *, ov::abi::D3DLockedRect *, const ov::Rect *, ov::DWORD);
  using GetTexture = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using SetTexture = ov::HRESULT (*)(void *, ov::DWORD, void *);
  using StageGet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD *);
  using StageSet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using SetVertexShader = ov::HRESULT (*)(void *, ov::DWORD);

  const ov::Guid surface8Literal = {0xb96eebca, 0xb326, 0x4ea5,
                                    {0x88, 0x2f, 0x2f, 0xf5, 0xba, 0xe0, 0x21, 0xdd}};
  CHECK(ov::abi::IID_IDirect3DSurface8 == surface8Literal);
  CHECK(ov::abi::D3DFMT_A8R8G8B8 == 21);
  CHECK(ov::abi::D3DFMT_X8R8G8B8 == 22);

  const float triangle[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};
  float coloredTriangle[12] = {-1, -1, 0, 0, 1, -1, 0, 0, 0, 1, 0, 0};
  const ov::u32 rgbColor = 0xffff0000;
  for (int i = 0; i < 3; ++i)
    std::memcpy(&coloredTriangle[i * 4 + 3], &rgbColor, sizeof(rgbColor));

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
  CHECK(method<NoArgs>(d3d7, 7)(d3d7) == ov::E_NOTIMPL);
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
  void *surface8 = nullptr;
  CHECK(method<Query>(level8, 0)(level8, ov::abi::IID_IDirect3DSurface8, &surface8) == ov::S_OK);
  CHECK(method<Release>(surface8, 2)(surface8) == 2);
  ov::abi::D3DSurfaceDesc8 surfaceDesc8{};
  CHECK(method<SurfaceDesc8>(level8, 8)(level8, &surfaceDesc8) == ov::S_OK);
  CHECK(surfaceDesc8.format == ov::abi::D3DFMT_A8R8G8B8);
  CHECK(surfaceDesc8.type == 1 && surfaceDesc8.usage == 0 && surfaceDesc8.pool == 0);
  CHECK(surfaceDesc8.size == 16 && surfaceDesc8.multiSampleType == 0);
  CHECK(surfaceDesc8.width == 2 && surfaceDesc8.height == 2);
  ov::abi::D3DLockedRect lockedRect{};
  const ov::Rect surfaceRect{0, 0, 2, 2};
  CHECK(method<LockRect>(level8, 9)(level8, &lockedRect, &surfaceRect, 0) == ov::S_OK);
  CHECK(lockedRect.bits != nullptr && lockedRect.pitch == 8);
  const ov::Rect invalidRect{0, 0, 3, 3};
  CHECK(method<LockRect>(level8, 9)(level8, &lockedRect, &invalidRect, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<Release>(level8, 2)(level8) == 1);
  CHECK(method<SetTexture>(device8, 61)(device8, 0, texture8) == ov::S_OK);
  void *boundTexture8 = nullptr;
  CHECK(method<GetTexture>(device8, 60)(device8, 0, &boundTexture8) == ov::S_OK);
  CHECK(boundTexture8 == texture8);
  void *qiTexture8 = nullptr;
  CHECK(method<Query>(boundTexture8, 0)(boundTexture8, ov::abi::IID_IDirect3DTexture8,
                                         &qiTexture8) == ov::S_OK);
  CHECK(qiTexture8 == texture8);
  CHECK(method<Release>(qiTexture8, 2)(qiTexture8) == 3);
  void *baseTexture8 = nullptr;
  CHECK(method<Query>(boundTexture8, 0)(boundTexture8, ov::abi::IID_IDirect3DBaseTexture8,
                                         &baseTexture8) == ov::S_OK);
  CHECK(baseTexture8 == texture8);
  CHECK(method<Release>(baseTexture8, 2)(baseTexture8) == 3);
  CHECK(method<Query>(boundTexture8, 0)(boundTexture8, ov::abi::IID_IDirect3DTexture9,
                                         &baseTexture8) == ov::E_NOINTERFACE);
  CHECK(method<Release>(boundTexture8, 2)(boundTexture8) == 2);
  ov::DWORD stageValue = 0;
  CHECK(method<StageSet>(device8, 63)(device8, 0, 1, 42) == ov::S_OK);
  CHECK(method<StageGet>(device8, 62)(device8, 0, 1, &stageValue) == ov::S_OK);
  CHECK(stageValue == 42);
  CHECK(method<StageGet>(device8, 62)(device8, 16, 1, &stageValue) == ov::S_OK);
  CHECK(stageValue == 0);
  CHECK(method<StageGet>(device8, 62)(device8, 0, ov::abi::D3DTSS_CONSTANT, &stageValue) == ov::S_OK);
  CHECK(stageValue == 0);
  CHECK(method<SetVertexShader>(device8, 76)(device8, ov::abi::D3DFVF_XYZ) == ov::S_OK);
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, triangle, 12) ==
        ov::S_OK);
  CHECK(method<SetTexture>(device8, 61)(device8, 0, nullptr) == ov::S_OK);
  void *buffer8 = nullptr;
  CHECK(method<Buffer8>(device8, 23)(device8, sizeof(coloredTriangle), 0,
                                     ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0,
                                     &buffer8) == ov::S_OK);
  void *bytes8 = nullptr;
  CHECK(method<Lock89>(buffer8, 11)(buffer8, 0, 0, &bytes8, 0) == ov::S_OK);
  CHECK(bytes8 != nullptr);
  CHECK(method<Scene>(device8, 34)(device8) == ov::S_OK);
  CHECK(method<SetStream8>(device8, 83)(device8, 0, buffer8, 16) == ov::S_OK);
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, coloredTriangle, 16) ==
        ov::S_OK);
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, coloredTriangle, 8) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<DrawPrimitive>(device8, 70)(device8, ov::abi::D3DPT_TRIANGLELIST, 3, 1) ==
        ov::abi::D3DERR_INVALIDCALL);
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
  ov::abi::D3DSurfaceDesc9 surfaceDesc9{};
  CHECK(method<SurfaceDesc9>(level9, 12)(level9, &surfaceDesc9) == ov::S_OK);
  CHECK(surfaceDesc9.width == 2 && surfaceDesc9.height == 2);
  CHECK(method<LockRect>(level9, 13)(level9, &lockedRect, &surfaceRect, 0) == ov::S_OK);
  CHECK(lockedRect.bits != nullptr);
  CHECK(method<Release>(level9, 2)(level9) == 1);
  CHECK(method<StageSet>(device9, 67)(device9, 0, 1, 43) == ov::S_OK);
  CHECK(method<StageGet>(device9, 66)(device9, 0, 1, &stageValue) == ov::S_OK);
  CHECK(stageValue == 43);
  CHECK(method<StageSet>(device9, 67)(device9, 0, ov::abi::D3DTSS_CONSTANT, 44) == ov::S_OK);
  CHECK(method<StageGet>(device9, 66)(device9, 0, ov::abi::D3DTSS_CONSTANT, &stageValue) == ov::S_OK);
  CHECK(stageValue == 44);
  void *buffer9 = nullptr;
  CHECK(method<Buffer9>(device9, 26)(device9, sizeof(coloredTriangle), 0,
                                     ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 0, &buffer9,
                                     nullptr) == ov::S_OK);
  CHECK(method<SetStream9>(device9, 100)(device9, 0, buffer9, 0, 16) == ov::S_OK);
  CHECK(method<DrawUp>(device9, 83)(device9, ov::abi::D3DPT_TRIANGLELIST, 1, coloredTriangle, 16) ==
        ov::S_OK);
  CHECK(method<DrawPrimitive>(device9, 81)(device9, ov::abi::D3DPT_TRIANGLELIST, 3, 1) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<Release>(buffer9, 2)(buffer9) == 0);
  CHECK(method<Release>(texture9, 2)(texture9) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testD3d7VertexBuffer() {
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using CreateVB7 = ov::HRESULT (*)(void *, void *, void **, ov::DWORD);
  using Lock7 = ov::HRESULT (*)(void *, ov::DWORD, void **, ov::DWORD *);
  using Unlock7 = ov::HRESULT (*)(void *);
  using DrawVB = ov::HRESULT (*)(void *, ov::DWORD, void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using DrawIndexedVB = ov::HRESULT (*)(void *, ov::DWORD, void *, ov::DWORD, ov::DWORD, ov::u16 *,
                                        ov::DWORD, ov::DWORD);
  using Release = ov::ULONG (*)(void *);

  struct VBDesc7 {
    ov::u32 size;
    ov::u32 caps;
    ov::u32 fvf;
    ov::u32 numVertices;
  };

  void *d3d7 = ov::Direct3DCreate7(0);
  CHECK(d3d7 != nullptr);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);

  VBDesc7 desc{sizeof(VBDesc7), 0, ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE, 3};
  void *vb = nullptr;
  CHECK(method<CreateVB7>(d3d7, 5)(d3d7, &desc, &vb, 0) == ov::S_OK);
  void *bytes = nullptr;
  CHECK(method<Lock7>(vb, 3)(vb, 0, &bytes, nullptr) == ov::S_OK);
  const float triangle[12] = {-1, -1, 0, 0xffff0000, 1, -1, 0, 0xffff0000, 0, 1, 0, 0xffff0000};
  std::memcpy(bytes, triangle, sizeof(triangle));
  CHECK(method<Unlock7>(vb, 4)(vb) == ov::S_OK);

  CHECK(method<DrawVB>(device7, 31)(device7, ov::abi::D3DPT_TRIANGLELIST, vb, 0, 3, 0) == ov::S_OK);
  CHECK(method<DrawVB>(device7, 31)(device7, ov::abi::D3DPT_TRIANGLELIST, vb, 2, 3, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  ov::u16 indices[3] = {0, 1, 2};
  CHECK(method<DrawIndexedVB>(device7, 32)(device7, ov::abi::D3DPT_TRIANGLELIST, vb, 0, 3, indices,
                                           3, 0) == ov::S_OK);
  ov::u16 badIndices[3] = {0, 1, 9};
  CHECK(method<DrawIndexedVB>(device7, 32)(device7, ov::abi::D3DPT_TRIANGLELIST, vb, 0, 3,
                                           badIndices, 3, 0) == ov::abi::D3DERR_INVALIDCALL);

  CHECK(method<Release>(vb, 2)(vb) == 0);
  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);
}

void testD3d7StateBlocks() {
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using BeginStateBlock = ov::HRESULT (*)(void *);
  using EndStateBlock = ov::HRESULT (*)(void *, ov::DWORD *);
  using ApplyStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using CaptureStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using DeleteStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using CreateStateBlock = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using Release = ov::ULONG (*)(void *);

  void *d3d7 = ov::Direct3DCreate7(0);
  CHECK(d3d7 != nullptr);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);

  ov::DWORD value = 0;
  const ov::DWORD state = ov::abi::D3DRS_ZENABLE;
  CHECK(method<SetRenderState>(device7, 20)(device7, state, 7) == ov::S_OK);
  CHECK(method<GetRenderState>(device7, 21)(device7, state, &value) == ov::S_OK);
  CHECK(value == 7);

  CHECK(method<BeginStateBlock>(device7, 22)(device7) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, state, 9) == ov::S_OK);
  ov::DWORD handle = 0;
  CHECK(method<EndStateBlock>(device7, 23)(device7, &handle) == ov::S_OK);
  CHECK(handle != 0);
  ov::DWORD invalidHandle = 123;
  CHECK(method<EndStateBlock>(device7, 23)(device7, &invalidHandle) == ov::E_FAIL);
  CHECK(invalidHandle == 0);
  CHECK(method<SetRenderState>(device7, 20)(device7, state, 3) == ov::S_OK);
  CHECK(method<ApplyStateBlock>(device7, 39)(device7, handle) == ov::S_OK);
  CHECK(method<GetRenderState>(device7, 21)(device7, state, &value) == ov::S_OK);
  CHECK(value == 9);

  CHECK(method<SetRenderState>(device7, 20)(device7, state, 5) == ov::S_OK);
  CHECK(method<CaptureStateBlock>(device7, 40)(device7, handle) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, state, 1) == ov::S_OK);
  CHECK(method<ApplyStateBlock>(device7, 39)(device7, handle) == ov::S_OK);
  CHECK(method<GetRenderState>(device7, 21)(device7, state, &value) == ov::S_OK);
  CHECK(value == 5);

  ov::DWORD other = 0;
  CHECK(method<CreateStateBlock>(device7, 42)(device7, 0, &other) == ov::S_OK);
  CHECK(other != handle);
  CHECK(method<ApplyStateBlock>(device7, 39)(device7, 9999) == ov::E_INVALIDARG);
  CHECK(method<DeleteStateBlock>(device7, 41)(device7, handle) == ov::S_OK);
  CHECK(method<DeleteStateBlock>(device7, 41)(device7, handle) == ov::E_INVALIDARG);
  CHECK(method<ApplyStateBlock>(device7, 39)(device7, handle) == ov::E_INVALIDARG);

  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);
}

void testD3d9StateBlocksAndQueries() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                    ov::abi::D3DPresentParameters *, void **);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using StageSet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using StageGet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD *);
  using SetFVF = ov::HRESULT (*)(void *, ov::DWORD);
  using GetFVF = ov::HRESULT (*)(void *, ov::DWORD *);
  using CreateStateBlock9 = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using EndStateBlock9 = ov::HRESULT (*)(void *, void **);
  using NoArgs = ov::HRESULT (*)(void *);
  using GetDevice = ov::HRESULT (*)(void *, void **);
  using QueryIid = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using CreateQuery9 = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using GetDword = ov::DWORD (*)(void *);
  using Issue = ov::HRESULT (*)(void *, ov::DWORD);
  using GetData = ov::HRESULT (*)(void *, void *, ov::DWORD, ov::DWORD);
  using Release = ov::ULONG (*)(void *);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  CHECK(d3d9 != nullptr);
  ov::abi::D3DPresentParameters pp{};
  void *device9 = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device9) == ov::S_OK);

  const ov::DWORD renderState = ov::abi::D3DRS_ZENABLE;
  const ov::DWORD stageState = 7;
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE;
  ov::DWORD value = 0;
  CHECK(method<SetRenderState>(device9, 57)(device9, renderState, 7) == ov::S_OK);
  CHECK(method<StageSet>(device9, 67)(device9, 0, stageState, 21) == ov::S_OK);
  CHECK(method<SetFVF>(device9, 89)(device9, fvf) == ov::S_OK);

  void *block = nullptr;
  CHECK(method<CreateStateBlock9>(device9, 59)(device9, 1, nullptr) == ov::E_INVALIDARG);
  CHECK(method<CreateStateBlock9>(device9, 59)(device9, 1, &block) == ov::S_OK);
  CHECK(block != nullptr);

  void *alias = nullptr;
  CHECK(method<QueryIid>(block, 0)(block, ov::IID_IUnknown, &alias) == ov::S_OK);
  CHECK(alias == block);
  CHECK(method<Release>(alias, 2)(alias) == 1);
  CHECK(method<QueryIid>(block, 0)(block, ov::abi::IID_IDirect3DStateBlock9, &alias) == ov::S_OK);
  CHECK(alias == block);
  CHECK(method<Release>(alias, 2)(alias) == 1);
  alias = reinterpret_cast<void *>(1);
  CHECK(method<QueryIid>(block, 0)(block, ov::abi::IID_IDirect3DDevice9, &alias) ==
        ov::E_NOINTERFACE);
  CHECK(alias == nullptr);
  CHECK(method<QueryIid>(block, 0)(block, ov::IID_IUnknown, nullptr) == ov::E_INVALIDARG);
  CHECK(method<QueryIid>(device9, 0)(device9, ov::IID_IUnknown, &alias) == ov::S_OK);
  CHECK(alias == device9);
  CHECK(method<Release>(alias, 2)(alias) == 2);

  void *borrowed = nullptr;
  CHECK(method<GetDevice>(block, 3)(block, &borrowed) == ov::S_OK);
  CHECK(borrowed == device9);
  CHECK(method<Release>(borrowed, 2)(borrowed) == 2);
  CHECK(method<GetDevice>(block, 3)(block, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetDevice>(block, 3)(device9, &borrowed) == ov::E_INVALIDARG);
  CHECK(borrowed == nullptr);
  CHECK(method<NoArgs>(block, 4)(device9) == ov::E_INVALIDARG);
  CHECK(method<NoArgs>(block, 5)(device9) == ov::E_INVALIDARG);
  CHECK(method<NoArgs>(block, 2)(device9) == 0);

  CHECK(method<SetRenderState>(device9, 57)(device9, renderState, 3) == ov::S_OK);
  CHECK(method<StageSet>(device9, 67)(device9, 0, stageState, 23) == ov::S_OK);
  CHECK(method<SetFVF>(device9, 89)(device9, 0) == ov::S_OK);
  CHECK(method<NoArgs>(block, 5)(block) == ov::S_OK);
  CHECK(method<GetRenderState>(device9, 58)(device9, renderState, &value) == ov::S_OK);
  CHECK(value == 7);
  CHECK(method<StageGet>(device9, 66)(device9, 0, stageState, &value) == ov::S_OK);
  CHECK(value == 21);
  CHECK(method<GetFVF>(device9, 90)(device9, &value) == ov::S_OK);
  CHECK(value == fvf);

  CHECK(method<SetRenderState>(device9, 57)(device9, renderState, 5) == ov::S_OK);
  CHECK(method<StageSet>(device9, 67)(device9, 0, stageState, 25) == ov::S_OK);
  CHECK(method<NoArgs>(block, 4)(block) == ov::S_OK);
  CHECK(method<SetRenderState>(device9, 57)(device9, renderState, 9) == ov::S_OK);
  CHECK(method<StageSet>(device9, 67)(device9, 0, stageState, 27) == ov::S_OK);
  CHECK(method<NoArgs>(block, 5)(block) == ov::S_OK);
  CHECK(method<GetRenderState>(device9, 58)(device9, renderState, &value) == ov::S_OK);
  CHECK(value == 5);
  CHECK(method<StageGet>(device9, 66)(device9, 0, stageState, &value) == ov::S_OK);
  CHECK(value == 25);

  void *second = reinterpret_cast<void *>(1);
  CHECK(method<EndStateBlock9>(device9, 61)(device9, &second) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(second == nullptr);
  CHECK(method<EndStateBlock9>(device9, 61)(device9, nullptr) == ov::E_INVALIDARG);
  CHECK(method<NoArgs>(device9, 60)(device9) == ov::S_OK);
  CHECK(method<SetRenderState>(device9, 57)(device9, renderState, 11) == ov::S_OK);
  CHECK(method<EndStateBlock9>(device9, 61)(device9, &second) == ov::S_OK);
  CHECK(second != nullptr && second != block);
  void *again = reinterpret_cast<void *>(1);
  CHECK(method<EndStateBlock9>(device9, 61)(device9, &again) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(again == nullptr);

  void *query = nullptr;
  CHECK(method<CreateQuery9>(device9, 118)(device9, 8, nullptr) == ov::E_INVALIDARG);
  CHECK(method<CreateQuery9>(device9, 118)(device9, 8, &query) == ov::S_OK);
  CHECK(query != nullptr);
  CHECK(method<QueryIid>(query, 0)(query, ov::IID_IUnknown, &alias) == ov::S_OK);
  CHECK(alias == query);
  CHECK(method<Release>(alias, 2)(alias) == 1);
  CHECK(method<QueryIid>(query, 0)(query, ov::abi::IID_IDirect3DQuery9, &alias) == ov::S_OK);
  CHECK(alias == query);
  CHECK(method<Release>(alias, 2)(alias) == 1);
  alias = reinterpret_cast<void *>(1);
  CHECK(method<QueryIid>(query, 0)(query, ov::abi::IID_IDirect3DStateBlock9, &alias) ==
        ov::E_NOINTERFACE);
  CHECK(alias == nullptr);
  CHECK(method<QueryIid>(query, 0)(query, ov::IID_IUnknown, nullptr) == ov::E_INVALIDARG);
  CHECK(method<QueryIid>(device9, 0)(device9, ov::abi::IID_IDirect3DQuery9, &alias) ==
        ov::E_NOINTERFACE);
  CHECK(method<GetDword>(query, 4)(query) == 8);
  CHECK(method<GetDword>(query, 5)(query) == 4);
  CHECK(method<GetDword>(query, 4)(device9) == 0);
  CHECK(method<GetDword>(query, 5)(device9) == 0);

  borrowed = nullptr;
  CHECK(method<GetDevice>(query, 3)(query, &borrowed) == ov::S_OK);
  CHECK(borrowed == device9);
  CHECK(method<Release>(borrowed, 2)(borrowed) == 4);
  CHECK(method<GetDevice>(query, 3)(query, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetDevice>(block, 3)(block, nullptr) == ov::E_INVALIDARG);

  ov::DWORD data = 0xffffffffu;
  CHECK(method<GetData>(query, 7)(query, &data, 4, 0) == ov::S_FALSE);
  CHECK(data == 0xffffffffu);
  CHECK(method<GetData>(query, 7)(query, nullptr, 4, 0) == ov::E_INVALIDARG);
  CHECK(method<GetData>(query, 7)(query, &data, 2, 0) == ov::E_INVALIDARG);
  CHECK(method<Issue>(query, 6)(query, 2) == ov::S_OK);
  CHECK(method<GetData>(query, 7)(query, &data, 4, 0) == ov::S_OK);
  CHECK(data == 0);
  CHECK(method<Issue>(query, 6)(device9, 2) == ov::E_INVALIDARG);
  CHECK(method<GetData>(query, 7)(device9, &data, 4, 0) == ov::E_INVALIDARG);
  CHECK(method<GetData>(query, 7)(nullptr, &data, 4, 0) == ov::E_INVALIDARG);

  CHECK(method<Release>(query, 2)(query) == 0);
  CHECK(method<Release>(second, 2)(second) == 0);
  CHECK(method<Release>(block, 2)(block) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void testD3d8StateBlocks() {
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using StageSet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD);
  using StageGet = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, ov::DWORD *);
  using SetVertexShader = ov::HRESULT (*)(void *, ov::DWORD);
  using DrawUp = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD, const void *, ov::DWORD);
  using BeginStateBlock = ov::HRESULT (*)(void *);
  using EndStateBlock = ov::HRESULT (*)(void *, ov::DWORD *);
  using ApplyStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using CaptureStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using DeleteStateBlock = ov::HRESULT (*)(void *, ov::DWORD);
  using CreateStateBlock = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using Release = ov::ULONG (*)(void *);

  void *d3d8 = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  CHECK(d3d8 != nullptr);
  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  void *device8 = nullptr;
  CHECK(method<Create89>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &device8) ==
        ov::S_OK);

  const ov::DWORD state = ov::abi::D3DRS_ZENABLE;
  const ov::DWORD stage = 1;
  CHECK(method<SetRenderState>(device8, 50)(device8, state, 7) == ov::S_OK);
  CHECK(method<StageSet>(device8, 63)(device8, 0, stage, 11) == ov::S_OK);
  CHECK(method<SetVertexShader>(device8, 76)(device8, ov::abi::D3DFVF_XYZ) == ov::S_OK);

  CHECK(method<BeginStateBlock>(device8, 52)(device8) == ov::S_OK);
  CHECK(method<BeginStateBlock>(device8, 52)(device8) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<SetRenderState>(device8, 50)(device8, state, 9) == ov::S_OK);
  CHECK(method<StageSet>(device8, 63)(device8, 0, stage, 22) == ov::S_OK);
  ov::DWORD handle = 0;
  CHECK(method<EndStateBlock>(device8, 53)(device8, &handle) == ov::S_OK);
  CHECK(handle != 0);
  CHECK(method<EndStateBlock>(device8, 53)(device8, nullptr) == ov::abi::D3DERR_INVALIDCALL);
  ov::DWORD invalidHandle = 123;
  CHECK(method<EndStateBlock>(device8, 53)(device8, &invalidHandle) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(invalidHandle == 0);

  CHECK(method<SetRenderState>(device8, 50)(device8, state, 3) == ov::S_OK);
  CHECK(method<StageSet>(device8, 63)(device8, 0, stage, 33) == ov::S_OK);
  CHECK(method<SetVertexShader>(device8, 76)(device8,
                                             ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE) ==
        ov::S_OK);
  CHECK(method<ApplyStateBlock>(device8, 54)(device8, handle) == ov::S_OK);
  CHECK(method<ApplyStateBlock>(device8, 54)(device8, 0) == ov::S_OK);
  ov::DWORD value = 0;
  CHECK(method<GetRenderState>(device8, 51)(device8, state, &value) == ov::S_OK);
  CHECK(value == 9);
  CHECK(method<StageGet>(device8, 62)(device8, 0, stage, &value) == ov::S_OK);
  CHECK(value == 22);
  static const float xyzTriangle[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, xyzTriangle, 12) ==
        ov::S_OK);

  CHECK(method<SetRenderState>(device8, 50)(device8, state, 5) == ov::S_OK);
  CHECK(method<StageSet>(device8, 63)(device8, 0, stage, 44) == ov::S_OK);
  CHECK(method<SetVertexShader>(device8, 76)(device8,
                                             ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_DIFFUSE) ==
        ov::S_OK);
  CHECK(method<CaptureStateBlock>(device8, 55)(device8, handle) == ov::S_OK);
  CHECK(method<SetRenderState>(device8, 50)(device8, state, 1) == ov::S_OK);
  CHECK(method<StageSet>(device8, 63)(device8, 0, stage, 55) == ov::S_OK);
  CHECK(method<SetVertexShader>(device8, 76)(device8, ov::abi::D3DFVF_XYZ) == ov::S_OK);
  CHECK(method<ApplyStateBlock>(device8, 54)(device8, handle) == ov::S_OK);
  CHECK(method<GetRenderState>(device8, 51)(device8, state, &value) == ov::S_OK);
  CHECK(value == 5);
  CHECK(method<StageGet>(device8, 62)(device8, 0, stage, &value) == ov::S_OK);
  CHECK(value == 44);
  CHECK(method<DrawUp>(device8, 72)(device8, ov::abi::D3DPT_TRIANGLELIST, 1, xyzTriangle, 12) ==
        ov::abi::D3DERR_INVALIDCALL);

  ov::DWORD other = 0;
  CHECK(method<CreateStateBlock>(device8, 57)(device8, 0, &other) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(other == 0);
  CHECK(method<CreateStateBlock>(device8, 57)(device8, ov::abi::D3DSBT_ALL, nullptr) ==
        ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<CreateStateBlock>(device8, 57)(device8, ov::abi::D3DSBT_PIXELSTATE, &other) ==
        ov::S_OK);
  CHECK(other != handle && other != 0);
  CHECK(method<BeginStateBlock>(device8, 52)(device8) == ov::S_OK);
  CHECK(method<ApplyStateBlock>(device8, 54)(device8, handle) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<CaptureStateBlock>(device8, 55)(device8, handle) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<CreateStateBlock>(device8, 57)(device8, ov::abi::D3DSBT_VERTEXSTATE, &other) ==
        ov::abi::D3DERR_INVALIDCALL);
  ov::DWORD third = 0;
  CHECK(method<EndStateBlock>(device8, 53)(device8, &third) == ov::S_OK);
  CHECK(third != other);

  CHECK(method<ApplyStateBlock>(device8, 54)(device8, 9999) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<CaptureStateBlock>(device8, 55)(device8, 9999) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<DeleteStateBlock>(device8, 56)(device8, 9999) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<DeleteStateBlock>(device8, 56)(device8, handle) == ov::S_OK);
  CHECK(method<DeleteStateBlock>(device8, 56)(device8, handle) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<ApplyStateBlock>(device8, 54)(device8, handle) == ov::abi::D3DERR_INVALIDCALL);

  CHECK(method<Release>(device8, 2)(device8) == 0);
  CHECK(method<Release>(d3d8, 2)(d3d8) == 0);
}

#if !defined(_WIN32) || defined(_WIN64)
void testD3d12Abi() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using AddRef = ov::ULONG (*)(void *);
  using Release = ov::ULONG (*)(void *);
  using NoArgs = ov::HRESULT (*)(void *);
  using GetNodeCount = ov::UINT (*)(void *);
  using CreateQueue = ov::HRESULT (*)(void *, const ov::abi::D3D12CommandQueueDesc *,
                                      const ov::Guid &, void **);
  using CreateAllocator = ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **);
  using CreateList = ov::HRESULT (*)(void *, ov::UINT, ov::u32, void *, void *, const ov::Guid &,
                                     void **);
  using CreateHeap = ov::HRESULT (*)(void *, const ov::abi::D3D12DescriptorHeapDesc *,
                                     const ov::Guid &, void **);
  using HandleIncrement = ov::UINT (*)(void *, ov::u32);
  using CreateRtv = void (*)(void *, void *, const void *, ov::abi::D3D12CpuDescriptorHandle);
  using CreateResource = ov::HRESULT (*)(void *, const ov::abi::D3D12HeapProperties *, ov::u32,
                                         const ov::abi::D3D12ResourceDesc *, ov::u32,
                                         const void *, const ov::Guid &, void **);
  using Map = ov::HRESULT (*)(void *, ov::UINT, const ov::abi::D3D12Range *, void **);
  using Unmap = void (*)(void *, ov::UINT, const ov::abi::D3D12Range *);
  using GetCpu = ov::abi::D3D12CpuDescriptorHandle (*)(void *);
  using ListReset = ov::HRESULT (*)(void *, void *, void *);
  using Topology = void (*)(void *, ov::u32);
  using Viewports = void (*)(void *, ov::UINT, const ov::abi::D3D12Viewport *);
  using VertexBuffers = void (*)(void *, ov::UINT, ov::UINT,
                                 const ov::abi::D3D12VertexBufferView *);
  using RenderTargets = void (*)(void *, ov::UINT, const ov::abi::D3D12CpuDescriptorHandle *,
                                 ov::BOOL, const ov::abi::D3D12CpuDescriptorHandle *);
  using Clear = void (*)(void *, ov::abi::D3D12CpuDescriptorHandle, const float *, ov::UINT,
                         const ov::Rect *);
  using Draw = void (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::UINT);
  using Execute = void (*)(void *, ov::UINT, void *const *);
  using EnableDebug = void (*)(void *);

  const ov::Guid deviceLiteral = {0x189819f1, 0x1db6, 0x4b57,
                                  {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
  const ov::Guid debugLiteral = {0x344488b7, 0x6846, 0x474b,
                                 {0xb9, 0x89, 0xf0, 0x27, 0x44, 0x82, 0x45, 0xe0}};
  const ov::Guid resourceLiteral = {0x696442be, 0xa72e, 0x4059,
                                    {0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad}};
  const ov::Guid listLiteral = {0x5b160d0f, 0xac1b, 0x4185,
                                {0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55}};
  CHECK(ov::abi::IID_ID3D12Device == deviceLiteral);
  CHECK(ov::abi::IID_ID3D12Debug == debugLiteral);
  CHECK(ov::abi::IID_ID3D12Resource == resourceLiteral);
  CHECK(ov::abi::IID_ID3D12GraphicsCommandList == listLiteral);
  CHECK(ov::abi::D3D12_SDK_VERSION == 617);
  CHECK(ov::abi::DXGI_FORMAT_R8G8B8A8_UNORM == 0x1c);
  CHECK(ov::abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST == 4);
  CHECK(ov::abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV == 2);

  const ov::Guid badIid = {1, 2, 3, {1, 2, 3, 4, 5, 6, 7, 8}};
  void *badDevice = reinterpret_cast<void *>(1);
  CHECK(ov::D3D12CreateDevice(nullptr, ov::abi::D3D12_SDK_VERSION, ov::abi::IID_ID3D12Device,
                              nullptr) == ov::E_INVALIDARG);
  CHECK(ov::D3D12CreateDevice(nullptr, ov::abi::D3D12_SDK_VERSION, badIid, &badDevice) ==
        ov::E_NOINTERFACE);
  CHECK(badDevice == nullptr);
  void *badDebug = reinterpret_cast<void *>(1);
  CHECK(ov::D3D12GetDebugInterface(badIid, &badDebug) == ov::E_NOINTERFACE);
  CHECK(badDebug == nullptr);
  CHECK(ov::D3D12GetDebugInterface(ov::abi::IID_ID3D12Debug, nullptr) == ov::E_INVALIDARG);

  void *device = nullptr;
  CHECK(ov::D3D12CreateDevice(nullptr, ov::abi::D3D12_SDK_VERSION, ov::abi::IID_ID3D12Device,
                              &device) == ov::S_OK);
  void *qi = nullptr;
  CHECK(method<Query>(device, 0)(device, ov::IID_IUnknown, &qi) == ov::S_OK);
  CHECK(qi == device);
  CHECK(method<Release>(qi, 2)(qi) == 1);
  CHECK(method<AddRef>(device, 1)(device) == 2);
  CHECK(method<Release>(device, 2)(device) == 1);
  qi = device;
  CHECK(method<Query>(device, 0)(device, badIid, &qi) == ov::E_NOINTERFACE);
  CHECK(qi == nullptr);
  CHECK(method<Query>(device, 0)(device, ov::IID_IUnknown, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetNodeCount>(device, 7)(device) == 1);
  CHECK(method<NoArgs>(device, 37)(device) == ov::E_NOTIMPL);

  void *debug = nullptr;
  CHECK(ov::D3D12GetDebugInterface(ov::abi::IID_ID3D12Debug, &debug) == ov::S_OK);
  void *debugUnknown = nullptr;
  CHECK(method<Query>(debug, 0)(debug, ov::IID_IUnknown, &debugUnknown) == ov::S_OK);
  CHECK(method<Release>(debugUnknown, 2)(debugUnknown) == 1);
  method<EnableDebug>(debug, 3)(debug);
  CHECK(method<Query>(debug, 0)(debug, ov::abi::IID_ID3D12Device, &debugUnknown) ==
        ov::E_NOINTERFACE);
  CHECK(method<Release>(debug, 2)(debug) == 0);

  ov::abi::D3D12CommandQueueDesc queueDesc{};
  queueDesc.type = ov::abi::D3D12_COMMAND_LIST_TYPE_DIRECT;
  void *queue = nullptr;
  CHECK(method<CreateQueue>(device, 8)(device, &queueDesc, ov::abi::IID_ID3D12CommandQueue,
                                       &queue) == ov::S_OK);
  void *queueQi = nullptr;
  CHECK(method<Query>(queue, 0)(queue, ov::abi::IID_ID3D12Pageable, &queueQi) == ov::S_OK);
  CHECK(method<Release>(queueQi, 2)(queueQi) == 1);
  void *badQueue = reinterpret_cast<void *>(1);
  ov::abi::D3D12CommandQueueDesc badQueueDesc = queueDesc;
  badQueueDesc.type = 1;
  CHECK(method<CreateQueue>(device, 8)(device, &badQueueDesc, ov::abi::IID_ID3D12CommandQueue,
                                       &badQueue) == ov::E_INVALIDARG);
  CHECK(badQueue == nullptr);
  CHECK(method<CreateQueue>(device, 8)(device, nullptr, ov::abi::IID_ID3D12CommandQueue,
                                       &badQueue) == ov::E_INVALIDARG);

  void *allocator = nullptr;
  CHECK(method<CreateAllocator>(device, 9)(device, ov::abi::D3D12_COMMAND_LIST_TYPE_DIRECT,
                                           ov::abi::IID_ID3D12CommandAllocator, &allocator) ==
        ov::S_OK);
  CHECK(method<NoArgs>(allocator, 8)(allocator) == ov::S_OK);

  void *list = nullptr;
  CHECK(method<CreateList>(device, 12)(device, 0, ov::abi::D3D12_COMMAND_LIST_TYPE_DIRECT,
                                       allocator, nullptr,
                                       ov::abi::IID_ID3D12GraphicsCommandList, &list) == ov::S_OK);
  void *listQi = nullptr;
  CHECK(method<Query>(list, 0)(list, ov::abi::IID_ID3D12CommandList, &listQi) == ov::S_OK);
  CHECK(method<Release>(listQi, 2)(listQi) == 1);
  void *badList = reinterpret_cast<void *>(1);
  CHECK(method<CreateList>(device, 12)(device, 0, ov::abi::D3D12_COMMAND_LIST_TYPE_DIRECT,
                                       allocator, nullptr, badIid, &badList) == ov::E_NOINTERFACE);
  CHECK(badList == nullptr);
  CHECK(method<ListReset>(list, 10)(list, nullptr, nullptr) == ov::E_INVALIDARG);
  CHECK(method<ListReset>(list, 10)(list, allocator, nullptr) == ov::S_OK);

  ov::abi::D3D12DescriptorHeapDesc heapDesc{};
  heapDesc.type = ov::abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  heapDesc.numDescriptors = 2;
  void *heap = nullptr;
  CHECK(method<CreateHeap>(device, 14)(device, &heapDesc, ov::abi::IID_ID3D12DescriptorHeap,
                                       &heap) == ov::S_OK);
  const ov::UINT increment = method<HandleIncrement>(device, 15)(
      device, ov::abi::D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  CHECK(increment > 0);
  const ov::abi::D3D12CpuDescriptorHandle cpuStart = method<GetCpu>(heap, 9)(heap);
  CHECK(cpuStart.ptr != 0);
  ov::abi::D3D12CpuDescriptorHandle cpuSecond = cpuStart;
  cpuSecond.ptr += increment;
  void *badHeap = reinterpret_cast<void *>(1);
  heapDesc.numDescriptors = 0;
  CHECK(method<CreateHeap>(device, 14)(device, &heapDesc, ov::abi::IID_ID3D12DescriptorHeap,
                                       &badHeap) == ov::E_INVALIDARG);
  CHECK(badHeap == nullptr);

  ov::abi::D3D12HeapProperties properties{};
  properties.type = ov::abi::D3D12_HEAP_TYPE_DEFAULT;
  ov::abi::D3D12ResourceDesc targetDesc{};
  targetDesc.dimension = ov::abi::D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  targetDesc.width = 64;
  targetDesc.height = 64;
  targetDesc.depthOrArraySize = 1;
  targetDesc.mipLevels = 1;
  targetDesc.format = ov::abi::DXGI_FORMAT_R8G8B8A8_UNORM;
  targetDesc.sampleDesc.count = 1;
  targetDesc.layout = ov::abi::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  targetDesc.flags = ov::abi::D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  void *target = nullptr;
  CHECK(method<CreateResource>(device, 27)(device, &properties, ov::abi::D3D12_HEAP_FLAG_NONE,
                                           &targetDesc, ov::abi::D3D12_RESOURCE_STATE_COMMON,
                                           nullptr, ov::abi::IID_ID3D12Resource, &target) ==
        ov::S_OK);

  ov::abi::D3D12ResourceDesc bufferDesc{};
  bufferDesc.dimension = ov::abi::D3D12_RESOURCE_DIMENSION_BUFFER;
  bufferDesc.width = 30;
  bufferDesc.height = 1;
  bufferDesc.format = ov::abi::DXGI_FORMAT_R8G8B8A8_UNORM;
  bufferDesc.sampleDesc.count = 1;
  bufferDesc.layout = ov::abi::D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  void *vertexBuffer = nullptr;
  CHECK(method<CreateResource>(device, 27)(device, &properties, ov::abi::D3D12_HEAP_FLAG_NONE,
                                           &bufferDesc, ov::abi::D3D12_RESOURCE_STATE_COMMON,
                                           nullptr, ov::abi::IID_ID3D12Resource, &vertexBuffer) ==
        ov::S_OK);
  void *badResource = reinterpret_cast<void *>(1);
  ov::abi::D3D12ResourceDesc badResourceDesc = targetDesc;
  badResourceDesc.format = 0;
  CHECK(method<CreateResource>(device, 27)(device, &properties, ov::abi::D3D12_HEAP_FLAG_NONE,
                                           &badResourceDesc, ov::abi::D3D12_RESOURCE_STATE_COMMON,
                                           nullptr, ov::abi::IID_ID3D12Resource, &badResource) ==
        ov::E_INVALIDARG);
  CHECK(badResource == nullptr);

  void *bytes = nullptr;
  CHECK(method<Map>(vertexBuffer, 8)(vertexBuffer, 0, nullptr, &bytes) == ov::S_OK);
  CHECK(bytes != nullptr);
  float vertices[30] = {-1, -1, 0, 1, 0, 0, 1, 0, 0,  0,
                        1,  -1, 0, 1, 0, 0, 1, 0, 1,  0,
                        0,  1,  0, 1, 0, 0, 1, 0, 0.5f, 1};
  const ov::u32 red = 0xffff0000;
  for (int i = 0; i < 3; ++i)
    std::memcpy(&vertices[i * 10 + 7], &red, sizeof(red));
  std::memcpy(bytes, vertices, sizeof(vertices));
  method<Unmap>(vertexBuffer, 9)(vertexBuffer, 0, nullptr);

  method<CreateRtv>(device, 20)(device, target, nullptr, cpuStart);
  method<Topology>(list, 20)(list, ov::abi::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const ov::abi::D3D12Viewport viewport = {0, 0, 64, 64, 0, 1};
  method<Viewports>(list, 21)(list, 1, &viewport);
  ov::abi::D3D12VertexBufferView view{};
  view.bufferLocation = reinterpret_cast<ov::u64>(bytes);
  view.sizeInBytes = sizeof(vertices);
  view.strideInBytes = 10 * sizeof(float);
  method<VertexBuffers>(list, 44)(list, 0, 1, &view);
  const ov::abi::D3D12CpuDescriptorHandle targets[1] = {cpuStart};
  method<RenderTargets>(list, 46)(list, 1, targets, 0, nullptr);
  const float green[4] = {0, 1, 0, 1};
  method<Clear>(list, 48)(list, cpuStart, green, 0, nullptr);
  method<Draw>(list, 12)(list, 3, 1, 0, 0);
  CHECK(method<NoArgs>(list, 9)(list) == ov::S_OK);
  CHECK(method<NoArgs>(list, 9)(list) == ov::E_FAIL);
  void *lists[1] = {list};
  method<Execute>(queue, 10)(queue, 1, lists);

  void *pixels = nullptr;
  CHECK(method<Map>(target, 8)(target, 0, nullptr, &pixels) == ov::S_OK);
  const auto *words = static_cast<const ov::u32 *>(pixels);
  CHECK(words[32 * 64 + 32] == 0xffff0000);
  CHECK(words[0] == 0xff00ff00);
  CHECK(method<Map>(target, 8)(target, 1, nullptr, &pixels) == ov::E_INVALIDARG);
  CHECK(method<Map>(target, 8)(target, 0, nullptr, nullptr) == ov::E_INVALIDARG);
  method<Unmap>(target, 9)(target, 0, nullptr);

  CHECK(method<Release>(list, 2)(list) == 0);
  CHECK(method<Release>(allocator, 2)(allocator) == 0);
  CHECK(method<Release>(queue, 2)(queue) == 0);
  CHECK(method<Release>(heap, 2)(heap) == 0);
  CHECK(method<Release>(target, 2)(target) == 0);
  CHECK(method<Release>(vertexBuffer, 2)(vertexBuffer) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
}
#endif

void testD3d11Abi() {
  namespace A = ov::abi11;
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using Ref = ov::ULONG (*)(void *);
  using CreateBuffer = ov::HRESULT (*)(void *, const A::BufferDesc *, const A::SubresourceData *, void **);
  using CreateView = ov::HRESULT (*)(void *, void *, void *, void **);
  using CreateState = ov::HRESULT (*)(void *, void *, void **);
  using GetDevice = ov::HRESULT (*)(void *, void **);
  using GetImmediateContext = ov::HRESULT (*)(void *, void **);
  using GetType = ov::HRESULT (*)(void *, ov::u32 *);
  using BufferGetDesc = ov::HRESULT (*)(void *, A::BufferDesc *);
  using TextureGetDesc = ov::HRESULT (*)(void *, A::Texture2DDesc *);
  using Map = ov::HRESULT (*)(void *, void *, ov::u32, ov::u32, ov::u32, A::MappedSubresource *);
  using Unmap = ov::HRESULT (*)(void *, void *, ov::u32);
  using SetVertexBuffers = ov::HRESULT (*)(void *, ov::u32, ov::u32, void **, const ov::u32 *, const ov::u32 *);
  using SetTopology = ov::HRESULT (*)(void *, ov::u32);
  using SetTargets = ov::HRESULT (*)(void *, ov::u32, void **, void *);
  using SetViewports = ov::HRESULT (*)(void *, ov::u32, const A::Viewport *);
  using Update = ov::HRESULT (*)(void *, void *, ov::u32, const void *, const void *, ov::u32, ov::u32);
  using Clear = ov::HRESULT (*)(void *, void *, const float *);
  using Draw = ov::HRESULT (*)(void *, ov::u32, ov::u32);
  using NoArgs = ov::HRESULT (*)(void *);
  using Stub3 = ov::HRESULT (*)(void *, void *, void *, void *);
  using GetU32 = ov::u32 (*)(void *);
  using SwapGetBuffer = ov::HRESULT (*)(void *, ov::u32, const ov::Guid &, void **);
  using SwapGetDesc = ov::HRESULT (*)(void *, A::SwapChainDesc *);
  using SwapPresent = ov::HRESULT (*)(void *, ov::u32, ov::u32);

  CHECK(A::IID_ID3D11Device.data1 == 0xdb6f6ddbu);
  CHECK(A::IID_ID3D11Device.data2 == 0xac77u);
  CHECK(A::IID_ID3D11DeviceContext.data1 == 0xc0bfa96cu);
  CHECK(A::IID_IDXGISwapChain.data1 == 0x310d36a0u);
  CHECK(A::D3D11_SDK_VERSION == 7);
  CHECK(A::DXGI_FORMAT_R8G8B8A8_UNORM == 0x1c);
  CHECK(A::DXGI_ERROR_INVALID_CALL == static_cast<ov::HRESULT>(0x887a0001u));

  const ov::u32 levels[] = {A::D3D_FEATURE_LEVEL_9_1, A::D3D_FEATURE_LEVEL_11_0};
  void *dev = nullptr;
  void *ctx = nullptr;
  ov::u32 level = 0;
  CHECK(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0, levels, 2, 0, &dev,
                              &level, &ctx) == ov::E_INVALIDARG);
  CHECK(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                              A::D3D11_SDK_VERSION, nullptr, &level, &ctx) == ov::E_INVALIDARG);
  const ov::u32 tooNew = 0xc000; // D3D_FEATURE_LEVEL_12_0
  CHECK(ov::D3D11CreateDevice(nullptr, 0, nullptr, 0, &tooNew, 1, A::D3D11_SDK_VERSION, &dev,
                              &level, &ctx) == ov::E_INVALIDARG);
  CHECK(dev == nullptr && ctx == nullptr);
  CHECK(ov::D3D11CreateDevice(nullptr, A::D3D_DRIVER_TYPE_SOFTWARE, nullptr, 0, levels, 2,
                              A::D3D11_SDK_VERSION, &dev, &level, &ctx) == ov::S_OK);
  CHECK(level == A::D3D_FEATURE_LEVEL_11_0);

  void *other = nullptr;
  CHECK(method<Query>(dev, 0)(dev, ov::IID_IUnknown, &other) == ov::S_OK);
  CHECK(other == dev);
  CHECK(method<Ref>(other, 2)(other) == 2);
  CHECK(method<Query>(dev, 0)(dev, A::IID_ID3D11DeviceContext, &other) == ov::E_NOINTERFACE);
  CHECK(other == nullptr);
  CHECK(method<GetU32>(dev, 37)(dev) == A::D3D_FEATURE_LEVEL_11_0);
  CHECK(method<GetU32>(dev, 38)(dev) == 0);
  void *parent = nullptr;
  CHECK(method<GetDevice>(ctx, 3)(ctx, &parent) == ov::S_OK);
  CHECK(parent == dev);
  CHECK(method<Ref>(parent, 2)(parent) == 2);
  void *same = nullptr;
  CHECK(method<GetImmediateContext>(dev, 40)(dev, &same) == ov::S_OK);
  CHECK(same == ctx);
  CHECK(method<Ref>(same, 2)(same) == 1);

  A::BufferDesc bd{};
  bd.byteWidth = static_cast<ov::u32>(3 * sizeof(ov::Vertex));
  bd.usage = A::D3D11_USAGE_DEFAULT;
  bd.bindFlags = A::D3D11_BIND_VERTEX_BUFFER;
  void *vb = nullptr;
  CHECK(method<CreateBuffer>(dev, 3)(dev, &bd, nullptr, &vb) == ov::S_OK);
  CHECK(vb != nullptr);
  ov::u32 dim = 0;
  CHECK(method<GetType>(vb, 7)(vb, &dim) == ov::S_OK);
  CHECK(dim == A::D3D11_RESOURCE_DIMENSION_BUFFER);
  A::BufferDesc got{};
  CHECK(method<BufferGetDesc>(vb, 10)(vb, &got) == ov::S_OK);
  CHECK(got.byteWidth == bd.byteWidth);
  CHECK(method<Query>(vb, 0)(vb, A::IID_ID3D11Buffer, &other) == ov::S_OK);
  CHECK(other == vb);
  CHECK(method<Ref>(other, 2)(other) == 1);
  CHECK(method<Query>(vb, 0)(vb, A::IID_ID3D11Texture2D, &other) == ov::E_NOINTERFACE);
  A::BufferDesc empty{};
  CHECK(method<CreateBuffer>(dev, 3)(dev, &empty, nullptr, &other) == ov::E_INVALIDARG);

  const ov::Vertex tri[] = {vertex(-0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0.75f, -0.75f, 0, 0xffff0000),
                            vertex(0, 0.75f, 0, 0xffff0000)};
  A::MappedSubresource mapped{};
  CHECK(method<Map>(ctx, 14)(ctx, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &mapped) == ov::S_OK);
  CHECK(mapped.data != nullptr);
  std::memcpy(mapped.data, tri, sizeof(tri));
  CHECK(method<Unmap>(ctx, 15)(ctx, vb, 0) == ov::S_OK);
  CHECK(method<Update>(ctx, 48)(ctx, vb, 0, nullptr, tri, bd.byteWidth, 0) == ov::S_OK);
  void *buffers[1] = {vb};
  ov::u32 stride = sizeof(ov::Vertex);
  CHECK(method<SetVertexBuffers>(ctx, 18)(ctx, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
  CHECK(method<SetTopology>(ctx, 24)(ctx, A::D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST) == ov::S_OK);
  CHECK(method<Draw>(ctx, 13)(ctx, 3, 0) == ov::S_OK);
  CHECK(method<Draw>(ctx, 13)(ctx, 0, 0) == A::DXGI_ERROR_INVALID_CALL);
  CHECK(method<NoArgs>(ctx, 111)(ctx) == ov::S_OK);
  CHECK(method<Stub3>(dev, 8)(dev, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);
  CHECK(method<Stub3>(ctx, 7)(ctx, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);
  CHECK(method<Ref>(vb, 2)(vb) == 0);

  void *blend = nullptr;
  void *depth = nullptr;
  void *rasterState = nullptr;
  void *sampler = nullptr;
  CHECK(method<CreateState>(dev, 20)(dev, nullptr, &blend) == ov::S_OK);
  CHECK(method<CreateState>(dev, 21)(dev, nullptr, &depth) == ov::S_OK);
  CHECK(method<CreateState>(dev, 22)(dev, nullptr, &rasterState) == ov::S_OK);
  CHECK(method<CreateState>(dev, 23)(dev, nullptr, &sampler) == ov::S_OK);
  CHECK(method<Query>(blend, 0)(blend, A::IID_ID3D11BlendState, &other) == ov::S_OK);
  CHECK(method<Ref>(other, 2)(other) == 1);
  CHECK(method<Query>(sampler, 0)(sampler, A::IID_ID3D11SamplerState, &other) == ov::S_OK);
  CHECK(method<Ref>(other, 2)(other) == 1);
  CHECK(method<Stub3>(blend, 7)(blend, nullptr, nullptr, nullptr) == ov::E_NOTIMPL);
  CHECK(method<Ref>(blend, 2)(blend) == 0);
  CHECK(method<Ref>(depth, 2)(depth) == 0);
  CHECK(method<Ref>(rasterState, 2)(rasterState) == 0);
  CHECK(method<Ref>(sampler, 2)(sampler) == 0);
  CHECK(method<Ref>(ctx, 2)(ctx) == 0);
  CHECK(method<Ref>(dev, 2)(dev) == 0);

  A::SwapChainDesc sd{};
  sd.bufferDesc.width = 64;
  sd.bufferDesc.height = 64;
  sd.bufferDesc.format = A::DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.sampleDesc.count = 1;
  sd.bufferUsage = 0x20; // DXGI_USAGE_RENDER_TARGET_OUTPUT
  sd.bufferCount = 1;
  sd.windowed = 1;
  sd.swapEffect = A::DXGI_SWAP_EFFECT_DISCARD;
  dev = nullptr;
  ctx = nullptr;
  void *sw = nullptr;
  CHECK(ov::D3D11CreateDeviceAndSwapChain(nullptr, 0, nullptr, 0, nullptr, 0, 0, &sd, &sw, &dev,
                                          &level, &ctx) == ov::E_INVALIDARG);
  CHECK(ov::D3D11CreateDeviceAndSwapChain(nullptr, 0, nullptr, 0, nullptr, 0, A::D3D11_SDK_VERSION,
                                          nullptr, &sw, &dev, &level, &ctx) == ov::E_INVALIDARG);
  sd.bufferDesc.width = 0;
  CHECK(ov::D3D11CreateDeviceAndSwapChain(nullptr, 0, nullptr, 0, nullptr, 0, A::D3D11_SDK_VERSION,
                                          &sd, &sw, &dev, &level, &ctx) == ov::E_INVALIDARG);
  sd.bufferDesc.width = 64;
  CHECK(ov::D3D11CreateDeviceAndSwapChain(nullptr, 0, nullptr, 0, nullptr, 0, A::D3D11_SDK_VERSION,
                                          &sd, &sw, &dev, &level, &ctx) == ov::S_OK);
  CHECK(sw != nullptr && dev != nullptr && ctx != nullptr);

  A::SwapChainDesc described{};
  CHECK(method<SwapGetDesc>(sw, 12)(sw, &described) == ov::S_OK);
  CHECK(described.bufferDesc.width == 64 && described.bufferDesc.height == 64);
  CHECK(method<Query>(sw, 0)(sw, A::IID_IDXGISwapChain, &other) == ov::S_OK);
  CHECK(other == sw);
  CHECK(method<Ref>(other, 2)(other) == 1);
  void *bb = nullptr;
  CHECK(method<SwapGetBuffer>(sw, 9)(sw, 1, A::IID_ID3D11Texture2D, &bb) == A::DXGI_ERROR_INVALID_CALL);
  CHECK(method<SwapGetBuffer>(sw, 9)(sw, 0, A::IID_ID3D11DeviceContext, &bb) == ov::E_NOINTERFACE);
  CHECK(method<SwapGetBuffer>(sw, 9)(sw, 0, A::IID_ID3D11Texture2D, &bb) == ov::S_OK);
  CHECK(method<GetType>(bb, 7)(bb, &dim) == ov::S_OK);
  CHECK(dim == A::D3D11_RESOURCE_DIMENSION_TEXTURE2D);
  A::Texture2DDesc td{};
  CHECK(method<TextureGetDesc>(bb, 10)(bb, &td) == ov::S_OK);
  CHECK(td.width == 64 && td.height == 64);

  void *rtv = nullptr;
  CHECK(method<CreateView>(dev, 9)(dev, bb, nullptr, &rtv) == ov::S_OK);
  CHECK(method<Query>(rtv, 0)(rtv, A::IID_ID3D11RenderTargetView, &other) == ov::S_OK);
  CHECK(method<Ref>(other, 2)(other) == 1);
  void *views[1] = {rtv};
  CHECK(method<SetTargets>(ctx, 33)(ctx, 1, views, nullptr) == ov::S_OK);
  A::Viewport vp{0, 0, 64, 64, 0, 1};
  CHECK(method<SetViewports>(ctx, 44)(ctx, 1, &vp) == ov::S_OK);
  const float red[4] = {1, 0, 0, 1};
  CHECK(method<Clear>(ctx, 50)(ctx, rtv, red) == ov::S_OK);
  ov::BackendKind selectedKind = ov::BackendKind::Software;
  const char *selectedReason = nullptr;
  auto probeBackend = ov::createBestBackend(&selectedKind, &selectedReason);
  (void)probeBackend;
  (void)selectedReason;
  A::MappedSubresource pm{};
  const ov::HRESULT mapHr = method<Map>(ctx, 14)(ctx, bb, 0, A::D3D11_MAP_READ, 0, &pm);
  if (mapHr == ov::S_OK && pm.data) {
    auto *pixels = static_cast<ov::u8 *>(pm.data);
    CHECK(pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 0xff); // ARGB8888 is stored BGRA

    CHECK(method<CreateBuffer>(dev, 3)(dev, &bd, nullptr, &vb) == ov::S_OK);
    CHECK(method<Map>(ctx, 14)(ctx, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &mapped) == ov::S_OK);
    std::memcpy(mapped.data, tri, sizeof(tri));
    CHECK(method<Unmap>(ctx, 15)(ctx, vb, 0) == ov::S_OK);
    buffers[0] = vb;
    CHECK(method<SetVertexBuffers>(ctx, 18)(ctx, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
    CHECK(method<Draw>(ctx, 13)(ctx, 3, 0) == ov::S_OK);
    const size_t center = 32 * static_cast<size_t>(pm.rowPitch) + 32 * 4;
    CHECK(pixels[center + 2] == 0xff);
    CHECK(method<Unmap>(ctx, 15)(ctx, bb, 0) == ov::S_OK);

    CHECK(method<SwapPresent>(sw, 8)(sw, 0, 0) == ov::S_OK);
    CHECK(method<Map>(ctx, 14)(ctx, bb, 0, A::D3D11_MAP_READ, 0, &pm) == ov::S_OK);
    pixels = static_cast<ov::u8 *>(pm.data);
    // Swap-effect discard does not preserve backbuffer contents across Present.
    CHECK(pm.rowPitch >= 256 && pixels != nullptr);
    CHECK(method<Unmap>(ctx, 15)(ctx, bb, 0) == ov::S_OK);
  } else {
    // Vulkan path without CPU readback mirror: skip legacy Map(READ) checks.
    CHECK(selectedKind == ov::BackendKind::Vulkan);
    std::fprintf(stderr,
                 "skip core D3D11 Map(READ) checks: Vulkan backend has no CPU readback mirror\n");
    CHECK(method<CreateBuffer>(dev, 3)(dev, &bd, nullptr, &vb) == ov::S_OK);
    CHECK(method<Map>(ctx, 14)(ctx, vb, 0, A::D3D11_MAP_WRITE_DISCARD, 0, &mapped) == ov::S_OK);
    std::memcpy(mapped.data, tri, sizeof(tri));
    CHECK(method<Unmap>(ctx, 15)(ctx, vb, 0) == ov::S_OK);
    buffers[0] = vb;
    CHECK(method<SetVertexBuffers>(ctx, 18)(ctx, 0, 1, buffers, &stride, nullptr) == ov::S_OK);
    CHECK(method<Draw>(ctx, 13)(ctx, 3, 0) == ov::S_OK);
    CHECK(method<SwapPresent>(sw, 8)(sw, 0, 0) == ov::S_OK);
  }

  CHECK(method<Ref>(vb, 2)(vb) == 0);
  CHECK(method<Ref>(rtv, 2)(rtv) == 0);
  // The immediate context retains bound views. Unbind before checking that the
  // swapchain owns the only remaining backbuffer reference.
  CHECK(method<SetTargets>(ctx, 33)(ctx, 0, nullptr, nullptr) == ov::S_OK);
  CHECK(method<Ref>(bb, 2)(bb) == 1); // swapchain releases the last reference
  CHECK(method<Ref>(sw, 2)(sw) == 0);
  CHECK(method<Ref>(ctx, 2)(ctx) == 0);
  CHECK(method<Ref>(dev, 2)(dev) == 0);
}

void testD3d7DeviceMethods() {
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Release = ov::ULONG (*)(void *);
  using SetTransform = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DMatrix *);
  using GetTransform = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DMatrix *);
  using SetMaterial = ov::HRESULT (*)(void *, const ov::abi::D3DMaterial7 *);
  using GetMaterial = ov::HRESULT (*)(void *, ov::abi::D3DMaterial7 *);
  using SetLight = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DLight7 *);
  using GetLight = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DLight7 *);
  using SetClipStatus = ov::HRESULT (*)(void *, const ov::abi::D3DClipStatus *);
  using GetClipStatus = ov::HRESULT (*)(void *, ov::abi::D3DClipStatus *);
  using DrawStrided = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD,
                                      const ov::abi::D3DDrawPrimitiveStridedData *, ov::DWORD,
                                      ov::DWORD);
  using DrawIndexedStrided =
      ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD,
                      const ov::abi::D3DDrawPrimitiveStridedData *, ov::DWORD, ov::u16 *, ov::DWORD,
                      ov::DWORD);
  using PreLoad = ov::HRESULT (*)(void *, void *);
  using ComputeSphereVisibility = ov::HRESULT (*)(void *, void *, void *, ov::DWORD, ov::DWORD,
                                                  ov::DWORD *);

  void *d3d7 = ov::Direct3DCreate7(0);
  CHECK(d3d7 != nullptr);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);

  ov::abi::D3DMatrix transform{};
  for (int i = 0; i < 4; ++i)
    transform.m[i][i] = 1;
  transform.m[3][0] = 5;
  CHECK(method<SetTransform>(device7, 11)(device7, ov::abi::D3DTS_WORLD, &transform) == ov::S_OK);
  transform.m[3][0] = 2;
  CHECK(method<SetTransform>(device7, 14)(device7, ov::abi::D3DTS_WORLD, &transform) == ov::S_OK);
  ov::abi::D3DMatrix combined{};
  CHECK(method<GetTransform>(device7, 12)(device7, ov::abi::D3DTS_WORLD, &combined) == ov::S_OK);
  CHECK(combined.m[3][0] == 7 && combined.m[0][0] == 1);
  CHECK(method<SetTransform>(device7, 14)(device7, ov::abi::D3DTS_WORLD, nullptr) ==
        ov::E_INVALIDARG);

  ov::abi::D3DMaterial7 material{};
  material.diffuse = {1, 0.5f, 0, 1};
  material.ambient = {0.25f, 0, 0, 1};
  material.specular = {0, 0, 1, 1};
  material.emissive = {0, 1, 0, 1};
  material.power = 3.5f;
  CHECK(method<SetMaterial>(device7, 16)(device7, &material) == ov::S_OK);
  ov::abi::D3DMaterial7 storedMaterial{};
  CHECK(method<GetMaterial>(device7, 17)(device7, &storedMaterial) == ov::S_OK);
  CHECK(storedMaterial.diffuse.r == 1);
  CHECK(storedMaterial.diffuse.g > 0.49f && storedMaterial.diffuse.g < 0.51f);
  CHECK(storedMaterial.ambient.r > 0.24f && storedMaterial.ambient.r < 0.26f);
  CHECK(storedMaterial.specular.b == 1 && storedMaterial.emissive.g == 1);
  CHECK(storedMaterial.power == 3.5f);
  CHECK(method<SetMaterial>(device7, 16)(device7, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetMaterial>(device7, 17)(device7, nullptr) == ov::E_INVALIDARG);

  ov::abi::D3DLight7 light{};
  light.type = ov::abi::D3DLIGHT_DIRECTIONAL;
  light.diffuse = {1, 1, 1, 1};
  light.direction = {0, 0, -1};
  CHECK(method<SetLight>(device7, 18)(device7, 0, &light) == ov::S_OK);
  ov::abi::D3DLight7 storedLight{};
  CHECK(method<GetLight>(device7, 19)(device7, 0, &storedLight) == ov::S_OK);
  CHECK(storedLight.type == ov::abi::D3DLIGHT_DIRECTIONAL);
  CHECK(storedLight.diffuse.r == 1 && storedLight.direction.z == -1);
  CHECK(method<SetLight>(device7, 18)(device7, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<SetLight>(device7, 18)(device7, 8, &light) == ov::abi::D3DERR_INVALIDCALL);
  light.type = ov::abi::D3DLIGHT_SPOT;
  CHECK(method<SetLight>(device7, 18)(device7, 0, &light) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<GetLight>(device7, 19)(device7, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetLight>(device7, 19)(device7, 8, &storedLight) == ov::abi::D3DERR_INVALIDCALL);

  ov::abi::D3DClipStatus clip{};
  clip.flags = ov::abi::D3DCLIPSTATUS_STATUS | ov::abi::D3DCLIPSTATUS_EXTENTS2 |
               ov::abi::D3DCLIPSTATUS_EXTENTS3;
  clip.status = 0x1234;
  clip.minx = 1.5f;
  clip.maxx = 2.5f;
  clip.miny = 3.5f;
  clip.maxy = 4.5f;
  clip.minz = 5.5f;
  clip.maxz = 6.5f;
  CHECK(method<SetClipStatus>(device7, 27)(device7, &clip) == ov::S_OK);
  ov::abi::D3DClipStatus storedClip{};
  CHECK(method<GetClipStatus>(device7, 28)(device7, &storedClip) == ov::S_OK);
  CHECK(storedClip.flags == clip.flags && storedClip.status == 0x1234);
  CHECK(storedClip.minx == 1.5f && storedClip.maxx == 2.5f);
  CHECK(storedClip.miny == 3.5f && storedClip.maxy == 4.5f);
  CHECK(storedClip.minz == 5.5f && storedClip.maxz == 6.5f);
  CHECK(method<SetClipStatus>(device7, 27)(device7, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetClipStatus>(device7, 28)(device7, nullptr) == ov::E_INVALIDARG);

  float positions[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};
  float positionsRhw[12] = {-1, -1, 0, 1, 1, -1, 0, 1, 0, 1, 0, 1};
  float normals[9] = {0, 0, 1, 0, 0, 1, 0, 0, 1};
  ov::u32 colors[3] = {0xffff0000, 0xffff0000, 0xffff0000};
  float uvs[6] = {0, 0, 1, 0, 0.5f, 1};
  ov::u16 indices[3] = {0, 1, 2};
  ov::u16 badIndices[3] = {0, 1, 3};
  ov::abi::D3DDrawPrimitiveStridedData data{};
  data.position = {positions, 12};
  data.normal = {normals, 12};
  data.diffuse = {colors, 4};
  data.specular = {colors, 4};
  data.textureCoords[0] = {uvs, 8};
  const ov::DWORD fvf = ov::abi::D3DFVF_XYZ | ov::abi::D3DFVF_NORMAL |
                        ov::abi::D3DFVF_DIFFUSE | ov::abi::D3DFVF_SPECULAR | ov::abi::D3DFVF_TEX1;
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3, 0) ==
        ov::S_OK);
  CHECK(method<DrawIndexedStrided>(device7, 30)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3,
                                               indices, 3, 0) == ov::S_OK);
  data.position = {positionsRhw, 16};
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST,
                                        ov::abi::D3DFVF_XYZRHW, &data, 3, 0) == ov::S_OK);
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, nullptr, 3, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  data.position = {positions, 8};
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  data.position = {positions, 12};
  data.diffuse = {nullptr, 4};
  CHECK(method<DrawStrided>(device7, 29)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3, 0) ==
        ov::abi::D3DERR_INVALIDCALL);
  data.diffuse = {colors, 4};
  CHECK(method<DrawIndexedStrided>(device7, 30)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3,
                                               badIndices, 3, 0) == ov::abi::D3DERR_INVALIDCALL);
  CHECK(method<DrawIndexedStrided>(device7, 30)(device7, ov::abi::D3DPT_TRIANGLELIST, fvf, &data, 3,
                                               nullptr, 3, 0) == ov::abi::D3DERR_INVALIDCALL);

  CHECK(method<PreLoad>(device7, 24)(device7, nullptr) == ov::E_NOTIMPL);
  CHECK(method<ComputeSphereVisibility>(device7, 33)(device7, nullptr, nullptr, 0, 0, nullptr) ==
        ov::E_NOTIMPL);

  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);
}

void testDraw2345Abi() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using Release = ov::ULONG (*)(void *);
  using AddRef = ov::ULONG (*)(void *);
  using SetDisplayMode5 = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32, ov::u32, ov::u32);
  using GetAvailableVidMem = ov::HRESULT (*)(void *, void *, ov::u32 *, ov::u32 *);
  using GetSurfaceFromDC = ov::HRESULT (*)(void *, void *, void **);
  using NoArgs = ov::HRESULT (*)(void *);
  using GetDeviceIdentifier4 = ov::HRESULT (*)(void *, ov::abi::DeviceIdentifier *, ov::u32);
  using GetCaps = ov::HRESULT (*)(void *, void *, void *);

  // DirectDrawCreateEx can return v2/v3/v4 faces.
  void *dd2 = nullptr;
  CHECK(ov::DirectDrawCreateEx(nullptr, &dd2, ov::abi::IID_IDirectDraw2, nullptr) == ov::S_OK);
  CHECK(dd2 != nullptr);

  void *dd3 = nullptr;
  CHECK(method<Query>(dd2, 0)(dd2, ov::abi::IID_IDirectDraw3, &dd3) == ov::S_OK);
  CHECK(dd3 != nullptr);
  void *dd4 = nullptr;
  CHECK(method<Query>(dd3, 0)(dd3, ov::abi::IID_IDirectDraw4, &dd4) == ov::S_OK);
  CHECK(dd4 != nullptr);
  void *dd7 = nullptr;
  CHECK(method<Query>(dd4, 0)(dd4, ov::IID_IDirectDraw7, &dd7) == ov::S_OK);
  CHECK(dd7 != nullptr);
  void *dd1 = nullptr;
  CHECK(method<Query>(dd7, 0)(dd7, ov::IID_IDirectDraw, &dd1) == ov::S_OK);
  CHECK(dd1 != nullptr);

  // All faces share one object refcount; QI added refs for dd3,dd4,dd7,dd1.
  CHECK(method<AddRef>(dd2, 1)(dd2) == 6);
  CHECK(method<Release>(dd2, 2)(dd2) == 5);

  // v2: SetDisplayMode has 5 args, GetAvailableVidMem exists at slot 23.
  CHECK(method<SetDisplayMode5>(dd2, 21)(dd2, 320, 240, 16, 60, 0) == ov::S_OK);
  ov::u32 total = 0, freeMem = 0;
  CHECK(method<GetAvailableVidMem>(dd2, 23)(dd2, nullptr, &total, &freeMem) == ov::S_OK);
  CHECK(total == 256u * 1024u * 1024u && freeMem == total);

  // v3: GetSurfaceFromDC at slot 24 (unsupported -> E_NOTIMPL, but version-specific slot).
  void *surfaceFromDc = reinterpret_cast<void *>(0x1);
  CHECK(method<GetSurfaceFromDC>(dd3, 24)(dd3, nullptr, &surfaceFromDc) == ov::E_NOTIMPL);
  CHECK(surfaceFromDc == nullptr);
  CHECK(method<GetSurfaceFromDC>(dd3, 24)(dd3, nullptr, nullptr) == ov::E_INVALIDARG);

  // v4: RestoreAllSurfaces/TestCooperativeLevel/GetDeviceIdentifier.
  CHECK(method<NoArgs>(dd4, 25)(dd4) == ov::S_OK);
  CHECK(method<NoArgs>(dd4, 26)(dd4) == ov::S_OK);
  ov::abi::DeviceIdentifier did{};
  CHECK(method<GetDeviceIdentifier4>(dd4, 27)(dd4, &did, 0) == ov::S_OK);
  CHECK(std::strcmp(did.driver, "opencode-ddraw") == 0);
  CHECK(method<GetDeviceIdentifier4>(dd4, 27)(dd4, nullptr, 0) == ov::E_INVALIDARG);

  // QI unknown IID returns E_NOINTERFACE and does not add ref.
  void *bogus = reinterpret_cast<void *>(0x1);
  ov::Guid unknownIid{0x12345678u, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
  CHECK(method<Query>(dd2, 0)(dd2, unknownIid, &bogus) == ov::E_NOINTERFACE);
  CHECK(bogus == nullptr);

  // Release refs acquired by QIs (dd3,dd4,dd7,dd1) + original dd2.
  CHECK(method<Release>(dd1, 2)(dd1) == 4);
  CHECK(method<Release>(dd7, 2)(dd7) == 3);
  CHECK(method<Release>(dd4, 2)(dd4) == 2);
  CHECK(method<Release>(dd3, 2)(dd3) == 1);
  CHECK(method<Release>(dd2, 2)(dd2) == 0);

  // DirectDrawCreateEx error path: unknown IID.
  void *bad = reinterpret_cast<void *>(0x1);
  CHECK(ov::DirectDrawCreateEx(nullptr, &bad, unknownIid, nullptr) == ov::E_NOINTERFACE);
  CHECK(bad == nullptr);

  // DirectDrawCreateEx null out.
  CHECK(ov::DirectDrawCreateEx(nullptr, nullptr, ov::abi::IID_IDirectDraw4, nullptr) ==
        ov::E_INVALIDARG);

  // CreateEx for v4 returns a face that can answer v4 caps query.
  void *dd4c = nullptr;
  CHECK(ov::DirectDrawCreateEx(nullptr, &dd4c, ov::abi::IID_IDirectDraw4, nullptr) == ov::S_OK);
  ov::abi::Caps caps{};
  caps.size = sizeof(caps);
  CHECK(method<GetCaps>(dd4c, 11)(dd4c, &caps, nullptr) == ov::S_OK);
  CHECK(caps.caps != 0);
  CHECK(method<Release>(dd4c, 2)(dd4c) == 0);
}

void testD3d10Abi() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using AddRef = ov::ULONG (*)(void *);
  using Release = ov::ULONG (*)(void *);
  using CreateTexture2D = ov::HRESULT (*)(void *, const ov::abi10::D3D10_TEXTURE2D_DESC *,
                                          const ov::abi10::D3D10_SUBRESOURCE_DATA *, void **);
  using CreateRTV = ov::HRESULT (*)(void *, void *, void *, void **);
  using ClearRTV = void (*)(void *, void *, const float[4]);
  using GetBuffer = ov::HRESULT (*)(void *, ov::UINT, const ov::Guid &, void **);
  using Present = ov::HRESULT (*)(void *, ov::UINT, ov::UINT);
  using MapTex = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, void *);
  using UnmapTex = void (*)(void *, ov::UINT);

  CHECK(ov::abi10::IID_ID3D10Device.data1 == 0x9b7e4c0fu);
  CHECK(ov::abi10::IID_IDXGISwapChain.data1 == 0x310d36a0u);
  CHECK(ov::abi10::D3D10_SDK_VERSION == 29);

  CHECK(ov::D3D10CreateDevice(nullptr, 0, nullptr, 0, ov::abi10::D3D10_SDK_VERSION, nullptr) ==
        ov::E_INVALIDARG);

  void *device = nullptr;
  CHECK(ov::D3D10CreateDevice(nullptr, 0, nullptr, 0, ov::abi10::D3D10_SDK_VERSION, &device) ==
        ov::S_OK);
  CHECK(device != nullptr);

  void *unknown = nullptr;
  CHECK(method<Query>(device, 0)(device, ov::IID_IUnknown, &unknown) == ov::S_OK);
  CHECK(unknown == device);
  CHECK(method<Release>(unknown, 2)(unknown) == 1);
  CHECK(method<AddRef>(device, 1)(device) == 2);
  CHECK(method<Release>(device, 2)(device) == 1);

  void *bad = nullptr;
  CHECK(method<Query>(device, 0)(device, ov::abi10::IID_ID3D10Texture2D, &bad) == ov::E_NOINTERFACE);
  CHECK(bad == nullptr);

  ov::abi10::DXGI_SWAP_CHAIN_DESC scDesc{};
  scDesc.bufferDesc.width = 4;
  scDesc.bufferDesc.height = 4;
  scDesc.bufferDesc.format = ov::abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  scDesc.sampleDesc.count = 1;
  scDesc.bufferCount = 1;
  scDesc.bufferUsage = ov::abi10::DXGI_USAGE_RENDER_TARGET_OUTPUT;
  scDesc.windowed = 1;

  void *swapchain = nullptr;
  void *device2 = nullptr;
  CHECK(ov::D3D10CreateDeviceAndSwapChain(nullptr, 0, nullptr, 0, ov::abi10::D3D10_SDK_VERSION,
                                          &scDesc, &swapchain, &device2) == ov::S_OK);
  CHECK(swapchain != nullptr);
  CHECK(device2 != nullptr);

  void *backBuffer = nullptr;
  CHECK(method<GetBuffer>(swapchain, 9)(swapchain, 0, ov::abi10::IID_ID3D10Texture2D, &backBuffer) ==
        ov::S_OK);
  CHECK(backBuffer != nullptr);

  void *rtv = nullptr;
  CHECK(method<CreateRTV>(device2, 76)(device2, backBuffer, nullptr, &rtv) == ov::S_OK);
  CHECK(rtv != nullptr);

  const float clearColor[4] = {0.0f, 1.0f, 0.0f, 1.0f};
  method<ClearRTV>(device2, 35)(device2, rtv, clearColor);

  ov::abi10::D3D10_MAPPED_TEXTURE2D mapped{};
  CHECK(method<MapTex>(backBuffer, 10)(backBuffer, 0, ov::abi10::D3D10_MAP_READ, 0, &mapped) ==
        ov::S_OK);
  CHECK(mapped.data != nullptr);
  const auto *pixel = static_cast<const ov::u8 *>(mapped.data);
  CHECK(pixel[0] == 0);   // B
  CHECK(pixel[1] == 255); // G
  CHECK(pixel[2] == 0);   // R
  CHECK(pixel[3] == 255); // A
  method<UnmapTex>(backBuffer, 11)(backBuffer, 0);
  CHECK(method<Present>(swapchain, 8)(swapchain, 0, 0) == ov::S_OK);
  // DISCARD allows the backbuffer contents to change after Present. Verify
  // that the same resource remains mappable without assuming old pixels.
  CHECK(method<MapTex>(backBuffer, 10)(backBuffer, 0, ov::abi10::D3D10_MAP_READ, 0, &mapped) ==
        ov::S_OK);
  CHECK(mapped.data != nullptr);
  method<UnmapTex>(backBuffer, 11)(backBuffer, 0);

  ov::abi10::D3D10_TEXTURE2D_DESC texDesc{};
  texDesc.width = 2;
  texDesc.height = 2;
  texDesc.mipLevels = 1;
  texDesc.arraySize = 1;
  texDesc.format = ov::abi10::DXGI_FORMAT_R8G8B8A8_UNORM;
  texDesc.sampleDesc.count = 1;
  void *tex = nullptr;
  CHECK(method<CreateTexture2D>(device2, 73)(device2, &texDesc, nullptr, &tex) == ov::S_OK);
  CHECK(tex != nullptr);
  void *badTex = nullptr;
  CHECK(method<CreateTexture2D>(device2, 73)(device2, nullptr, nullptr, &badTex) == ov::E_INVALIDARG);
  CHECK(badTex == nullptr);
  CHECK(method<CreateRTV>(device2, 76)(device2, nullptr, nullptr, &bad) == ov::E_INVALIDARG);

  CHECK(method<Release>(rtv, 2)(rtv) == 0);
  CHECK(method<Release>(backBuffer, 2)(backBuffer) == 1);
  CHECK(method<Release>(tex, 2)(tex) == 0);
  CHECK(method<Release>(swapchain, 2)(swapchain) == 0);
  CHECK(method<Release>(device2, 2)(device2) == 0);
  CHECK(method<Release>(device, 2)(device) == 0);
}

void testDrawCaps() {
  using GetCaps = ov::HRESULT (*)(void *, void *, void *);
  using Release = ov::ULONG (*)(void *);
  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);

  ov::abi::Caps driver{};
  ov::abi::Caps hel{};
  driver.size = sizeof(driver);
  hel.size = sizeof(hel);
  CHECK(method<GetCaps>(draw, 11)(draw, &driver, &hel) == ov::S_OK);
  CHECK(driver.size == sizeof(driver) && hel.size == sizeof(hel));
  const ov::u32 expected = ov::abi::DDCAPS_3D | ov::abi::DDCAPS_BLT |
                           ov::abi::DDCAPS_BLTSTRETCH | ov::abi::DDCAPS_COLORKEY |
                           ov::abi::DDCAPS_ALPHA | ov::abi::DDCAPS_BLTCOLORFILL |
                           ov::abi::DDCAPS_CANBLTSYSMEM;
  CHECK(driver.caps == expected && hel.caps == expected);
  CHECK(driver.colorKeyCaps == (ov::abi::DDCKEYCAPS_SRCBLT | ov::abi::DDCKEYCAPS_DESTBLT));
  CHECK(driver.vidMemTotal == 256u * 1024u * 1024u && driver.vidMemTotal == driver.vidMemFree);
  CHECK((driver.surfaceCaps.caps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
  CHECK((hel.surfaceCaps.caps & ov::abi::DDSCAPS_3DDEVICE) != 0);
  CHECK(driver.rops[0] == ~0u);

  ov::abi::Caps small{};
  small.size = 16;
  CHECK(method<GetCaps>(draw, 11)(draw, &small, nullptr) == ov::S_OK);
  CHECK(small.size == 16 && small.caps == 0);

  struct GuardedCaps {
    ov::abi::Caps caps;
    unsigned char guard[16];
  } guarded{};
  std::memset(guarded.guard, 0xa5, sizeof(guarded.guard));
  guarded.caps.size = 1024;
  CHECK(method<GetCaps>(draw, 11)(draw, &guarded.caps, nullptr) == ov::S_OK);
  CHECK(guarded.caps.size == 1024);
  for (unsigned char byte : guarded.guard)
    CHECK(byte == 0xa5);

  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testDrawOverlay() {
  using CreateSurface = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc2 *, void **, void *);
  using SetColorKey = ov::HRESULT (*)(void *, ov::u32, ov::abi::ColorKey *);
  using GetColorKey = ov::HRESULT (*)(void *, ov::u32, ov::abi::ColorKey *);
  using SetOverlayPosition = ov::HRESULT (*)(void *, ov::abi::LONG, ov::abi::LONG);
  using GetOverlayPosition = ov::HRESULT (*)(void *, ov::abi::LONG *, ov::abi::LONG *);
  using UpdateOverlay = ov::HRESULT (*)(void *, ov::Rect *, void *, ov::Rect *, ov::u32, void *);
  using Release = ov::ULONG (*)(void *);

  void *draw = nullptr;
  CHECK(DirectDrawCreateEx(nullptr, &draw, ov::IID_IDirectDraw7, nullptr) == ov::S_OK);
  ov::abi::SurfaceDesc2 desc{};
  desc.size = sizeof(desc);
  desc.flags = ov::abi::DDSD_CAPS | ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT |
               ov::abi::DDSD_PIXELFORMAT;
  desc.width = 64;
  desc.height = 64;
  desc.caps.caps = ov::abi::DDSCAPS_OFFSCREENPLAIN;
  desc.pixelFormat.size = sizeof(desc.pixelFormat);
  desc.pixelFormat.flags = ov::abi::DDPF_RGB;
  desc.pixelFormat.bitCount = 32;
  void *overlay = nullptr;
  CHECK(method<CreateSurface>(draw, 6)(draw, &desc, &overlay, nullptr) == ov::S_OK);

  ov::abi::ColorKey key{11, 22};
  CHECK(method<SetColorKey>(overlay, 29)(overlay, ov::abi::DDCKEY_SRCOVERLAY, &key) == ov::S_OK);
  ov::abi::ColorKey readBack{};
  CHECK(method<GetColorKey>(overlay, 16)(overlay, ov::abi::DDCKEY_SRCOVERLAY, &readBack) == ov::S_OK);
  CHECK(readBack.low == 11 && readBack.high == 22);

  CHECK(method<SetOverlayPosition>(overlay, 30)(overlay, 12, 34) == ov::S_OK);
  ov::abi::LONG x = -1;
  ov::abi::LONG y = -1;
  CHECK(method<GetOverlayPosition>(overlay, 19)(overlay, &x, &y) == ov::S_OK);
  CHECK(x == 12 && y == 34);

  ov::Rect src{0, 0, 16, 16};
  ov::Rect dst{8, 8, 24, 24};
  CHECK(method<UpdateOverlay>(overlay, 33)(overlay, &src, nullptr, &dst, ov::abi::DDOVER_SHOW,
                                           nullptr) == ov::S_OK);
  CHECK(method<UpdateOverlay>(overlay, 33)(overlay, nullptr, nullptr, nullptr, ov::abi::DDOVER_HIDE,
                                           nullptr) == ov::S_OK);
  CHECK(method<Release>(overlay, 2)(overlay) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testDrawV1Abi() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using SetDisplayMode1 = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32);
  using NoArgs = ov::HRESULT (*)(void *);
  using Release = ov::ULONG (*)(void *);

  void *draw = nullptr;
  CHECK(ov::DirectDrawCreate(nullptr, &draw, nullptr) == ov::S_OK);
  void *known = nullptr;
  CHECK(method<Query>(draw, 0)(draw, ov::IID_IDirectDraw, &known) == ov::S_OK);
  CHECK(known == draw);
  CHECK(method<Release>(known, 2)(known) == 1);
  CHECK(method<NoArgs>(draw, 3)(draw) == ov::S_OK);
  CHECK(method<SetDisplayMode1>(draw, 21)(draw, 64, 64, 32) == ov::S_OK);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

struct EnumModeState {
  int count = 0;
  ov::u32 width = 0;
  ov::u32 size = 0;
  bool refresh = false;
  int stopAfter = 0;
};

ov::HRESULT OV_STDCALL enumModes1(ov::abi::SurfaceDesc *desc, void *context) {
  auto *state = static_cast<EnumModeState *>(context);
  ++state->count;
  state->width = desc->width;
  state->size = desc->size;
  state->refresh = (desc->flags & ov::abi::DDSD_REFRESHRATE) != 0 && desc->refreshRate == 60;
  return state->stopAfter && state->count >= state->stopAfter ? ov::S_FALSE : ov::S_OK;
}

void testDrawV1Semantics() {
  using NoArgs = ov::HRESULT (*)(void *);
  using Release = ov::ULONG (*)(void *);
  using GetCaps1 = ov::HRESULT (*)(void *, ov::abi::Caps3 *, ov::abi::Caps3 *);
  using GetMode1 = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc *);
  using EnumModes1 = ov::HRESULT (*)(void *, ov::u32, ov::abi::SurfaceDesc *, void *,
                                     ov::HRESULT(OV_STDCALL *)(ov::abi::SurfaceDesc *, void *));
  using U32Out = ov::HRESULT (*)(void *, ov::u32 *);
  using FourCC = ov::HRESULT (*)(void *, ov::u32 *, ov::u32 *);
  using BoolOut = ov::HRESULT (*)(void *, ov::BOOL *);
  using SetCoop1 = ov::HRESULT (*)(void *, void *, ov::u32);
  using SetMode1 = ov::HRESULT (*)(void *, ov::u32, ov::u32, ov::u32);
  using VBlank = ov::HRESULT (*)(void *, ov::u32, void *);
  using Initialize1 = ov::HRESULT (*)(void *, ov::Guid *);
  using GetGDI = ov::HRESULT (*)(void *, void **);
  using CreateSurface1 = ov::HRESULT (*)(void *, ov::abi::SurfaceDesc *, void **, void *);
  using Lock = ov::HRESULT (*)(void *, ov::Rect *, ov::abi::SurfaceDesc2 *, ov::u32, void *);

  void *draw = nullptr;
  CHECK(ov::DirectDrawCreate(nullptr, &draw, nullptr) == ov::S_OK);
  CHECK(method<NoArgs>(draw, 3)(draw) == ov::S_OK);

  ov::abi::Caps3 driver{};
  ov::abi::Caps3 hel{};
  driver.size = sizeof(driver);
  hel.size = sizeof(hel);
  CHECK(sizeof(driver) == 332);
  CHECK(method<GetCaps1>(draw, 11)(draw, &driver, &hel) == ov::S_OK);
  CHECK(driver.size == sizeof(driver) && hel.size == sizeof(hel));
  CHECK((driver.caps & (ov::abi::DDCAPS_BLT | ov::abi::DDCAPS_GDI |
                        ov::abi::DDCAPS_READSCANLINE)) != 0);
  CHECK(driver.colorKeyCaps == (ov::abi::DDCKEYCAPS_SRCBLT | ov::abi::DDCKEYCAPS_DESTBLT));
  CHECK(driver.numFourCCCodes == 0 && driver.rops[0] == ~0u);
  CHECK(driver.vidMemTotal == 256u * 1024u * 1024u && driver.vidMemFree == driver.vidMemTotal);
  CHECK((driver.surfaceCaps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
  ov::abi::Caps3 small{};
  small.size = 16;
  CHECK(method<GetCaps1>(draw, 11)(draw, &small, nullptr) == ov::E_INVALIDARG);
  CHECK(method<GetCaps1>(draw, 11)(draw, nullptr, nullptr) == ov::S_OK);

  EnumModeState state;
  CHECK(method<EnumModes1>(draw, 8)(draw, ov::abi::DDEDM_REFRESHRATES, nullptr, &state,
                                    &enumModes1) == ov::S_OK);
  CHECK(state.count == 3 && state.size == sizeof(ov::abi::SurfaceDesc));
  CHECK(state.width == 1024 && state.refresh);
  EnumModeState filtered;
  ov::abi::SurfaceDesc filter{};
  filter.size = sizeof(filter);
  filter.flags = ov::abi::DDSD_WIDTH;
  filter.width = 800;
  CHECK(method<EnumModes1>(draw, 8)(draw, 0, &filter, &filtered, &enumModes1) == ov::S_OK);
  CHECK(filtered.count == 1 && filtered.width == 800);
  EnumModeState stopped;
  stopped.stopAfter = 1;
  CHECK(method<EnumModes1>(draw, 8)(draw, 0, nullptr, &stopped, &enumModes1) == ov::S_OK);
  CHECK(stopped.count == 1);
  CHECK(method<EnumModes1>(draw, 8)(draw, 0, nullptr, nullptr, nullptr) == ov::E_INVALIDARG);

  CHECK(method<U32Out>(draw, 15)(draw, nullptr) == ov::E_INVALIDARG);
  ov::u32 frequency = 0;
  CHECK(method<U32Out>(draw, 15)(draw, &frequency) == ov::S_OK && frequency == 60);
  CHECK(method<U32Out>(draw, 16)(draw, nullptr) == ov::E_INVALIDARG);
  ov::u32 line = 42;
  CHECK(method<U32Out>(draw, 16)(draw, &line) == ov::S_OK && line == 0);
  CHECK(method<BoolOut>(draw, 17)(draw, nullptr) == ov::E_INVALIDARG);
  ov::BOOL inVBlank = 1;
  CHECK(method<BoolOut>(draw, 17)(draw, &inVBlank) == ov::S_OK && inVBlank == 0);

  ov::u32 codes[4] = {1, 2, 3, 4};
  ov::u32 codeCount = 4;
  CHECK(method<FourCC>(draw, 13)(draw, nullptr, codes) == ov::E_INVALIDARG);
  CHECK(method<FourCC>(draw, 13)(draw, &codeCount, codes) == ov::S_OK && codeCount == 0);

  CHECK(method<SetCoop1>(draw, 20)(draw, nullptr, ov::abi::DDSCL_EXCLUSIVE) == ov::E_INVALIDARG);
  CHECK(method<SetCoop1>(draw, 20)(draw, nullptr,
                                   ov::abi::DDSCL_NORMAL | ov::abi::DDSCL_EXCLUSIVE) ==
        ov::E_INVALIDARG);
  CHECK(method<SetCoop1>(draw, 20)(draw, nullptr, ov::abi::DDSCL_NORMAL) == ov::S_OK);
  int window = 0;
  CHECK(method<SetCoop1>(draw, 20)(draw, &window, ov::abi::DDSCL_EXCLUSIVE) == ov::S_OK);

  CHECK(method<VBlank>(draw, 22)(draw, 0, nullptr) == ov::E_INVALIDARG);
  CHECK(method<VBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKBEGINEVENT, nullptr) ==
        ov::E_INVALIDARG);
  CHECK(method<VBlank>(draw, 22)(draw, 0x80, &window) == ov::E_INVALIDARG);
  CHECK(method<VBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKBEGIN, nullptr) == ov::S_OK);
  CHECK(method<VBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKBEGINEVENT, &window) == ov::S_OK);
  CHECK(method<VBlank>(draw, 22)(draw, ov::abi::DDWAITVB_BLOCKEND, nullptr) == ov::S_OK);
  ov::Guid guid{};
  CHECK(method<Initialize1>(draw, 18)(draw, &guid) == ov::abi::DDERR_ALREADYINITIALIZED);

  ov::abi::SurfaceDesc mode{};
  mode.size = sizeof(mode);
  CHECK(method<GetMode1>(draw, 12)(draw, nullptr) == ov::E_INVALIDARG);
  mode.size = 16;
  CHECK(method<GetMode1>(draw, 12)(draw, &mode) == ov::E_INVALIDARG);
  CHECK(method<SetMode1>(draw, 21)(draw, 320, 240, 7) == ov::E_INVALIDARG);
  CHECK(method<SetMode1>(draw, 21)(draw, 0, 240, 8) == ov::E_INVALIDARG);
  CHECK(method<SetMode1>(draw, 21)(draw, 320, 240, 8) == ov::S_OK);
  mode.size = sizeof(mode);
  CHECK(method<GetMode1>(draw, 12)(draw, &mode) == ov::S_OK);
  CHECK(mode.width == 320 && mode.height == 240 && mode.pitch == 320);
  CHECK(mode.pixelFormat.bitCount == 8 && (mode.caps & ov::abi::DDSCAPS_PRIMARYSURFACE) != 0);
  CHECK(method<NoArgs>(draw, 19)(draw) == ov::S_OK);
  CHECK(method<GetMode1>(draw, 12)(draw, &mode) == ov::S_OK);
  CHECK(mode.width == 640 && mode.height == 480 && mode.pixelFormat.bitCount == 32);

  CHECK(method<GetGDI>(draw, 14)(draw, nullptr) == ov::E_INVALIDARG);
  void *gdiResult = &window;
  CHECK(method<GetGDI>(draw, 14)(draw, &gdiResult) == ov::E_FAIL);
  CHECK(method<NoArgs>(draw, 10)(draw) == ov::E_FAIL);

  ov::abi::SurfaceDesc primaryDesc{};
  primaryDesc.size = sizeof(primaryDesc);
  primaryDesc.flags = ov::abi::DDSD_CAPS | ov::abi::DDSD_WIDTH | ov::abi::DDSD_HEIGHT |
                      ov::abi::DDSD_BACKBUFFERCOUNT | ov::abi::DDSD_PIXELFORMAT;
  primaryDesc.width = 16;
  primaryDesc.height = 16;
  primaryDesc.backBufferCount = 1;
  primaryDesc.caps = ov::abi::DDSCAPS_PRIMARYSURFACE;
  primaryDesc.pixelFormat.size = sizeof(primaryDesc.pixelFormat);
  primaryDesc.pixelFormat.flags = ov::abi::DDPF_RGB;
  primaryDesc.pixelFormat.bitCount = 32;
  void *primary = nullptr;
  CHECK(method<CreateSurface1>(draw, 6)(draw, &primaryDesc, &primary, nullptr) == ov::S_OK);
  void *gdi = nullptr;
  CHECK(method<GetGDI>(draw, 14)(draw, &gdi) == ov::S_OK && gdi == primary);
  CHECK(method<Release>(gdi, 2)(gdi) == 1);

  ov::abi::Caps2 backCaps{};
  backCaps.caps = ov::abi::DDSCAPS_BACKBUFFER;
  using GetAttached = ov::HRESULT (*)(void *, ov::abi::Caps2 *, void **);
  void *back = nullptr;
  CHECK(method<GetAttached>(primary, 12)(primary, &backCaps, &back) == ov::S_OK);
  ov::abi::SurfaceDesc2 frontLocked{};
  ov::abi::SurfaceDesc2 backLocked{};
  CHECK(method<Lock>(primary, 25)(primary, nullptr, &frontLocked, 0, nullptr) == ov::S_OK);
  CHECK(method<Lock>(back, 25)(back, nullptr, &backLocked, 0, nullptr) == ov::S_OK);
  static_cast<ov::u32 *>(frontLocked.surface)[0] = 0xff111111;
  static_cast<ov::u32 *>(backLocked.surface)[0] = 0xff222222;
  CHECK(method<ov::HRESULT (*)(void *, ov::Rect *)>(back, 32)(back, nullptr) == ov::S_OK);
  CHECK(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);
  CHECK(method<NoArgs>(draw, 10)(draw) == ov::S_OK);
  ov::abi::SurfaceDesc2 flipped{};
  CHECK(method<Lock>(primary, 25)(primary, nullptr, &flipped, 0, nullptr) == ov::S_OK);
  CHECK(static_cast<ov::u32 *>(flipped.surface)[0] == 0xff222222);
  CHECK(method<ov::HRESULT (*)(void *, ov::Rect *)>(primary, 32)(primary, nullptr) == ov::S_OK);
  CHECK(method<Release>(back, 2)(back) == 1);
  CHECK(method<Release>(back, 2)(back) == 0);
  CHECK(method<Release>(primary, 2)(primary) == 0);
  CHECK(method<Release>(draw, 2)(draw) == 0);
}

void testGlideAbi() {
  grGlideInit();
  for (FxU32 res = 0; res <= 0xf; ++res)
    CHECK(grSstWinOpen(0, res, 0, 0, 0, 1, 0) == FXTRUE);
  CHECK(grSstWinOpen(0, 0x4000300u, 0, 0, 0, 1, 0) == FXTRUE);
  CHECK(grSstWinOpen(0, 0x7, 0, 0, 0, 1, 0) == FXTRUE);
  CHECK(grColorPackRGBA(0xff, 0x11, 0x22, 0x33) == 0x33ff1122u);
  grVertexLayout(0, 0, 0);
  GrVertex a{};
  GrVertex b{};
  GrVertex c{};
  a.x = 320; a.y = 320; b.x = 400; b.y = 320; c.x = 320; c.y = 400;
  a.r = a.g = a.b = 255; b.r = b.g = b.b = 255; c.r = c.g = c.b = 255;
  a.a = b.a = c.a = 255;
  grDrawPoint(&a);
  grDrawLine(&a, &b);
  grDrawTriangle(&a, &b, &c);
  guDrawTriangleWithClip(&a, &b, &c);

  const GrVertex *pointers[3] = {&a, &b, &c};
  grDrawVertexArray(GR_POINTS, 3, pointers);
  grDrawVertexArray(GR_LINES, 2, pointers);
  grDrawVertexArray(GR_TRIANGLES, 3, pointers);
  grDrawVertexArray(GR_LINE_STRIP, 0, pointers);
  grDrawVertexArray(GR_TRIANGLES, 3, nullptr);

  GrVertex packed[3] = {a, b, c};
  struct PaddedVertex {
    GrVertex vertex;
    unsigned char pad[16];
  };
  PaddedVertex padded[3] = {};
  padded[0].vertex = a;
  padded[1].vertex = b;
  padded[2].vertex = c;
  grDrawVertexArrayLinear(GR_TRIANGLE_STRIP, 3, packed, sizeof(GrVertex));
  grDrawVertexArrayLinear(GR_TRIANGLE_FAN, 3, padded, sizeof(PaddedVertex));
  grDrawVertexArrayLinear(GR_TRIANGLES, 3, packed, sizeof(GrVertex) - 1);
  grDrawVertexArrayLinear(GR_TRIANGLES, 0, packed, sizeof(GrVertex));
  grDrawVertexArrayLinear(GR_TRIANGLES, 3, nullptr, sizeof(GrVertex));
  grSstWinClose();
  grGlideShutdown();
}

void testGlideState() {
  FxI32 params[4] = {};
  CHECK(grGet(GR_VIEWPORT, 4, params) == FXFALSE);
  CHECK(grSstScreenWidth() == 0);
  CHECK(grSstScreenHeight() == 0);
  grViewport(0, 0, 10, 10);
  CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 1, 1, 4, params) == FXFALSE);

  grGlideInit();
  CHECK(grSstWinOpen(0, 0x7, 0, 0, 0, 1, 0) == FXTRUE);
  CHECK(grSstScreenWidth() == 640);
  CHECK(grSstScreenHeight() == 480);
  CHECK(grBufferNumPending() == 0);
  CHECK(grSstIsBusy() == FXFALSE);
  CHECK(grSstVRetraceOn() == FXFALSE);
  CHECK(grSstVideoLine() == 0);
  CHECK(grSstStatus() == 0);
  grFinish();
  grSstIdle();
  grBufferSwap(1);
  grBufferSwap(-1);

  CHECK(grGet(GR_IS_BUSY, 1, params) == FXTRUE && params[0] == 0);
  CHECK(grGet(GR_PENDING_BUFFERSWAPS, 1, params) == FXTRUE && params[0] == 0);
  CHECK(grGet(GR_BITS_DEPTH, 1, params) == FXTRUE && params[0] == 16);
  CHECK(grGet(GR_BITS_RGBA, 1, params) == FXTRUE && params[0] == 32);
  CHECK(grGet(GR_FOG_TABLE_ENTRIES, 1, params) == FXTRUE && params[0] == 64);
  CHECK(grGet(GR_MAX_TEXTURE_SIZE, 1, params) == FXTRUE && params[0] == 256);
  CHECK(grGet(GR_NUM_TMU, 1, params) == FXTRUE && params[0] == 2);
  CHECK(grGet(GR_VIEWPORT, 3, params) == FXFALSE);
  CHECK(grGet(GR_VIEWPORT, 4, nullptr) == FXFALSE);
  CHECK(grGet(0xdeadbeefu, 4, params) == FXFALSE);

  grViewport(100, 100, 200, 150);
  CHECK(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[0] == 100 && params[1] == 100 &&
        params[2] == 200 && params[3] == 150);
  grViewport(600, 400, 100, 100);
  grViewport(-1, 0, 10, 10);
  grViewport(0, 0, 0, 10);
  CHECK(grGet(GR_VIEWPORT, 4, params) == FXTRUE && params[0] == 100 && params[1] == 100 &&
        params[2] == 200 && params[3] == 150);
  grViewport(0, 0, 640, 480);

  const char *vendor = grGetString(GR_VENDOR);
  CHECK(vendor != nullptr && grGetString(GR_VENDOR) == vendor);
  CHECK(grGetString(GR_RENDERER) != nullptr);
  CHECK(grGetString(GR_VERSION) != nullptr);
  CHECK(grGetString(0xffffu) == nullptr);

  grVertexLayout(GR_VERTEX_X_OFFSET, 0, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_X_OFFSET, 0, GR_PARAM_DISABLE);
  grVertexLayout(GR_VERTEX_OOW_TMU1_OFFSET + 1, 0, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_X_OFFSET, -1, GR_PARAM_ENABLE);
  grVertexLayout(GR_VERTEX_X_OFFSET, 0, 99);

  CHECK(guEndianSwapBytes(0x1234) == 0x3412);
  CHECK(guEndianSwapWords(0x11223344u) == 0x44332211u);

  FxU32 probePixel = 0;
  const bool lfbReadback =
      grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 1, 1, 4, &probePixel) == FXTRUE;
  if (!lfbReadback)
    std::fprintf(stderr,
                 "skip core glide LFB readback checks: backend does not expose LFB readback\n");
  auto readPixel = [lfbReadback](FxU32 x, FxU32 y) {
    FxU32 pixel = 0;
    if (!lfbReadback) return 0u;
    CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, x, y, 1, 1, 4, &pixel) == FXTRUE);
    return pixel;
  };
  CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 1, 1, 4, nullptr) == FXFALSE);
  CHECK(grLfbReadRegion(99, 0, 0, 1, 1, 4, params) == FXFALSE);
  CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 640, 0, 1, 1, 4, params) == FXFALSE);
  CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 0, 1, 4, params) == FXFALSE);
  CHECK(grLfbReadRegion(GR_BUFFER_FRONTBUFFER, 0, 0, 2, 1, 4, params) == FXFALSE);

  grBufferClear(0x112233, 0x44, GR_ZDEPTHVALUE_FARTHEST);
  if (lfbReadback) CHECK(readPixel(0, 0) == 0x44112233u);

  auto point = [](float x, float y, float z, float r, float g, float b, float a) {
    GrVertex v{};
    v.x = x;
    v.y = y;
    v.z = z;
    v.r = r;
    v.g = g;
    v.b = b;
    v.a = a;
    return v;
  };
  const GrVertex red = point(320, 320, 0.5f, 255, 0, 0, 255);
  const GrVertex green = point(320, 320, 0.5f, 0, 255, 0, 255);
  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);

  grColorMask(FXFALSE, FXTRUE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&red);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff000000u);
  grFinish();
  grDrawPoint(&red);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff000000u);
  grColorMask(FXTRUE, FXTRUE);
  grDrawPoint(&red);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xffff0000u);

  grClipWindow(300, 300, 340, 340);
  const GrVertex outside = point(400, 400, 0.5f, 255, 255, 0, 255);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&outside);
  if (lfbReadback) CHECK(readPixel(400, 400) == 0xff000000u);
  grDrawPoint(&red);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xffff0000u);
  grClipWindow(10, 10, 5, 5);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&outside);
  if (lfbReadback) CHECK(readPixel(400, 400) == 0xff000000u);
  grClipWindow(0, 0, 640, 480);

  grAlphaTestFunction(GR_CMP_GREATER);
  grAlphaTestReferenceValue(100);
  const GrVertex faint = point(320, 320, 0.5f, 0, 255, 0, 50);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&faint);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff000000u);
  grDrawPoint(&green);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff00ff00u);
  grAlphaTestFunction(99);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&faint);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff000000u);
  grAlphaTestFunction(GR_CMP_ALWAYS);
  grDrawPoint(&faint);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0x3200ff00u);
  grAlphaTestReferenceValue(200);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&faint);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0x3200ff00u);

  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  const GrVertex dim = point(320, 320, 0.5f, 32, 0, 0, 255);
  grBufferClear(0x101010, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&dim);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff200000u);
  grAlphaBlendFunction(GR_BLEND_ONE, GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ZERO);
  grBufferClear(0x101010, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&dim);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff301010u);
  grFinish();
  grBufferClear(0x101010, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&dim);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff301010u);
  grAlphaBlendFunction(99, GR_BLEND_ONE, GR_BLEND_ZERO, GR_BLEND_ZERO);
  grBufferClear(0x101010, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&dim);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff301010u);
  grAlphaBlendFunction(GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO, GR_BLEND_ZERO);

  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  const GrVertex triA = point(300, 300, 0.5f, 255, 0, 0, 255);
  const GrVertex triB = point(340, 300, 0.5f, 255, 0, 0, 255);
  const GrVertex triC = point(300, 340, 0.5f, 255, 0, 0, 255);
  grCullMode(GR_CULL_NEGATIVE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&triA, &triB, &triC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xff000000u);
  grCullMode(GR_CULL_POSITIVE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&triA, &triB, &triC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xffff0000u);
  grCullMode(99);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&triA, &triB, &triC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xffff0000u);

  grDisableAllEffects();
  const GrVertex nearVertex = point(320, 320, 0.2f, 255, 0, 0, 255);
  const GrVertex farVertex = point(320, 320, 0.8f, 0, 0, 255, 255);
  grDepthMask(FXFALSE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);
  grSstIdle();
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);
  grDepthMask(FXTRUE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xffff0000u);
  grDepthBufferFunction(GR_CMP_ALWAYS);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);
  grDepthBufferFunction(99);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);
  grDepthBufferFunction(GR_CMP_LESS);
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);
  grDepthBufferMode(99);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&nearVertex);
  grDrawPoint(&farVertex);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xff0000ffu);

  grDisableAllEffects();
  grDepthBufferMode(GR_DEPTHBUFFER_DISABLE);
  const GrVertex fogA = point(300, 300, 1.0f, 255, 0, 0, 255);
  const GrVertex fogB = point(340, 300, 1.0f, 255, 0, 0, 255);
  const GrVertex fogC = point(300, 340, 1.0f, 255, 0, 0, 255);
  grFogColorValue(0x00ff00);
  grFogMode(GR_FOG_WITH_TABLE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&fogA, &fogB, &fogC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xff00ff00u);
  grFogMode(99);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&fogA, &fogB, &fogC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xff00ff00u);
  grFogMode(GR_FOG_DISABLE);
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawTriangle(&fogA, &fogB, &fogC);
  if (lfbReadback) CHECK(readPixel(305, 305) == 0xffff0000u);

  grTexFilterMode(GR_TMU0, GR_TEXTUREFILTER_POINT_SAMPLED, GR_TEXTUREFILTER_POINT_SAMPLED);
  grTexFilterMode(GR_TMU1, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  grTexFilterMode(GR_TMU2, GR_TEXTUREFILTER_BILINEAR, GR_TEXTUREFILTER_BILINEAR);
  grTexFilterMode(GR_TMU0, 99, GR_TEXTUREFILTER_BILINEAR);
  grTexClampMode(GR_TMU0, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_WRAP);
  grTexClampMode(GR_TMU1, GR_TEXTURECLAMP_WRAP, GR_TEXTURECLAMP_WRAP);
  grTexClampMode(GR_TMU2, GR_TEXTURECLAMP_CLAMP, GR_TEXTURECLAMP_CLAMP);
  grTexClampMode(GR_TMU0, 99, GR_TEXTURECLAMP_WRAP);

  grColorMask(FXFALSE, FXTRUE);
  grDisableAllEffects();
  grBufferClear(0, 255, GR_ZDEPTHVALUE_FARTHEST);
  grDrawPoint(&red);
  if (lfbReadback) CHECK(readPixel(320, 320) == 0xffff0000u);

  grSstWinClose();
  grGlideShutdown();
}

void testAbiLayoutAndVtables() {
  using Query = ov::HRESULT (*)(void *, const ov::Guid &, void **);
  using Release = ov::ULONG (*)(void *);
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using Texture8 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **);
  using Texture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **, void *);
  using GetLevel = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using CreateVB7 = ov::HRESULT (*)(void *, void *, void **, ov::DWORD);
  using Buffer8 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **);
  using Buffer9 = ov::HRESULT (*)(void *, ov::UINT, ov::DWORD, ov::DWORD, ov::DWORD, void **,
                                  void *);

  struct VBDesc7 {
    ov::u32 size;
    ov::u32 caps;
    ov::u32 fvf;
    ov::u32 numVertices;
  };

  static_assert(sizeof(ov::abi::Caps) == 148, "DDCAPS_DX5+ common prefix");
  static_assert(sizeof(ov::abi::D3DPresentParameters) == (sizeof(void *) == 8 ? 64u : 56u),
                "D3DPRESENT_PARAMETERS layout");
  static_assert(offsetof(ov::abi::D3DPresentParameters, deviceWindow) ==
                (sizeof(void *) == 8 ? 32u : 28u));
  static_assert(sizeof(ov::abi::D3DViewport) == 24, "D3DVIEWPORT8 layout");
  static_assert(sizeof(ov::abi::D3DSurfaceDesc9) == 32, "D3DSURFACE_DESC9 layout");
  static_assert(sizeof(ov::abi10::DXGI_MODE_DESC) == 28, "DXGI_MODE_DESC layout");
  static_assert(sizeof(ov::abi10::DXGI_SWAP_CHAIN_DESC) == (sizeof(void *) == 8 ? 72u : 60u),
                "DXGI_SWAP_CHAIN_DESC layout");
  static_assert(offsetof(ov::abi10::DXGI_SWAP_CHAIN_DESC, outputWindow) ==
                (sizeof(void *) == 8 ? 48u : 44u));
  static_assert(sizeof(ov::abi11::SwapChainDesc) == (sizeof(void *) == 8 ? 72u : 60u),
                "D3D11 swap chain desc layout");
  static_assert(sizeof(ov::abi::D3D12ResourceDesc) == 56, "D3D12_RESOURCE_DESC layout");
  static_assert(offsetof(ov::abi::D3D12ResourceDesc, width) == 16);
  static_assert(offsetof(ov::abi::D3D12ResourceDesc, format) == 32);
  static_assert(offsetof(ov::abi::D3D12ResourceDesc, layout) == 44);
  static_assert(sizeof(ov::abi::D3D12Viewport) == 24, "D3D12 viewport layout");

  const ov::Guid d3d7Guid = {0xf5049e77, 0x4861, 0x11d2,
                             {0xa4, 0x07, 0, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};
  const ov::Guid d3d8Guid = {0x1dd9e8da, 0x1c77, 0x4d40,
                             {0xb0, 0xcf, 0x98, 0xfe, 0xfd, 0xff, 0x95, 0x12}};
  const ov::Guid d3d9Guid = {0x81bdcbca, 0x64d4, 0x426d,
                             {0xae, 0x8d, 0xad, 0x01, 0x47, 0xf4, 0x27, 0x5c}};
  const ov::Guid device9Guid = {0xd0223b96, 0xbf7a, 0x43fd,
                                {0x92, 0xbd, 0xa4, 0x3b, 0x0d, 0x82, 0xb9, 0xeb}};
  const ov::Guid d3d11Guid = {0xdb6f6ddb, 0xac77, 0x4e88,
                              {0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40}};
  CHECK(ov::abi::IID_IDirect3D7 == d3d7Guid);
  CHECK(ov::abi::IID_IDirect3D8 == d3d8Guid);
  CHECK(ov::abi::IID_IDirect3D9 == d3d9Guid);
  CHECK(ov::abi::IID_IDirect3DDevice9 == device9Guid);
  CHECK(ov::abi11::IID_ID3D11Device == d3d11Guid);

  void *d3d7 = ov::Direct3DCreate7(0);
  void *d3d8 = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  CHECK(d3d7 != nullptr && d3d8 != nullptr && d3d9 != nullptr);
  checkVtable(d3d7, 8);
  checkVtable(d3d8, 16);
  checkVtable(d3d9, 17);
  checkStub(d3d7, 6, 3);
  CHECK(vtableSlot(d3d8, 11) != nullptr);
  CHECK(vtableSlot(d3d8, 11) != ov::compat::stubFor(5));
  checkStub(d3d9, 11, 6);

  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);
  checkVtable(device7, 49);
  checkStub(device7, 24, 1);

  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;
  void *device8 = nullptr;
  void *device9 = nullptr;
  CHECK(method<Create89>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device8) == ov::S_OK);
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device9) == ov::S_OK);
  checkVtable(device8, 97);
  checkVtable(device9, 119);
  CHECK(vtableSlot(device8, 85) != ov::compat::stubFor(2));
  checkStub(device9, 116, 3);

  void *texture8 = nullptr;
  void *texture9 = nullptr;
  CHECK(method<Texture8>(device8, 20)(device8, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                      &texture8) == ov::S_OK);
  CHECK(method<Texture9>(device9, 23)(device9, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                      &texture9, nullptr) == ov::S_OK);
  checkVtable(texture8, 19);
  checkVtable(texture9, 22);
  CHECK(vtableSlot(texture8, 4) != ov::compat::stubFor(4));
  CHECK(vtableSlot(texture9, 4) != ov::compat::stubFor(4));

  void *level8 = nullptr;
  void *level9 = nullptr;
  CHECK(method<GetLevel>(texture8, 15)(texture8, 0, &level8) == ov::S_OK);
  CHECK(method<GetLevel>(texture9, 18)(texture9, 0, &level9) == ov::S_OK);
  void *surface8 = nullptr;
  void *surface9 = nullptr;
  CHECK(method<Query>(level8, 0)(level8, ov::abi::IID_IDirect3DSurface8, &surface8) == ov::S_OK);
  CHECK(method<Query>(level9, 0)(level9, ov::abi::IID_IDirect3DSurface9, &surface9) == ov::S_OK);
  checkVtable(surface8, 11);
  checkVtable(surface9, 17);
  CHECK(vtableSlot(surface8, 4) != ov::compat::stubFor(4));
  CHECK(vtableSlot(surface9, 4) != ov::compat::stubFor(4));

  VBDesc7 vbDesc{sizeof(VBDesc7), 0, ov::abi::D3DFVF_XYZ, 3};
  void *vb7 = nullptr;
  CHECK(method<CreateVB7>(d3d7, 5)(d3d7, &vbDesc, &vb7, 0) == ov::S_OK);
  void *vb8 = nullptr;
  void *vb9 = nullptr;
  CHECK(method<Buffer8>(device8, 23)(device8, 48, 0, ov::abi::D3DFVF_XYZ, 0, &vb8) == ov::S_OK);
  CHECK(method<Buffer9>(device9, 26)(device9, 48, 0, ov::abi::D3DFVF_XYZ, 0, &vb9, nullptr) ==
        ov::S_OK);
  checkVtable(vb7, 9);
  checkVtable(vb8, 14);
  checkVtable(vb9, 14);
  checkStub(vb7, 5, 7);
  CHECK(vtableSlot(vb8, 4) != ov::compat::stubFor(4));
  CHECK(vtableSlot(vb9, 4) != ov::compat::stubFor(4));

  CHECK(method<Release>(surface9, 2)(surface9) == 2);
  CHECK(method<Release>(surface8, 2)(surface8) == 2);
  CHECK(method<Release>(level9, 2)(level9) == 1);
  CHECK(method<Release>(level8, 2)(level8) == 1);
  CHECK(method<Release>(vb9, 2)(vb9) == 0);
  CHECK(method<Release>(vb8, 2)(vb8) == 0);
  CHECK(method<Release>(vb7, 2)(vb7) == 0);
  CHECK(method<Release>(texture9, 2)(texture9) == 0);
  CHECK(method<Release>(texture8, 2)(texture8) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(device8, 2)(device8) == 0);
  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
  CHECK(method<Release>(d3d8, 2)(d3d8) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);
}

void testD3dStateBlockNonCapture() {
  using Create7 = ov::HRESULT (*)(void *, void *, void *, void **);
  using Create89 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, void *, ov::DWORD,
                                   ov::abi::D3DPresentParameters *, void **);
  using Texture8 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **);
  using Texture9 = ov::HRESULT (*)(void *, ov::UINT, ov::UINT, ov::UINT, ov::DWORD, ov::DWORD,
                                   ov::DWORD, void **, void *);
  using SetTransform = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DMatrix *);
  using GetTransform = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DMatrix *);
  using SetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD);
  using GetRenderState = ov::HRESULT (*)(void *, ov::DWORD, ov::DWORD *);
  using SetLight = ov::HRESULT (*)(void *, ov::DWORD, const ov::abi::D3DLight7 *);
  using GetLight = ov::HRESULT (*)(void *, ov::DWORD, ov::abi::D3DLight7 *);
  using SetTexture = ov::HRESULT (*)(void *, ov::DWORD, void *);
  using GetTexture = ov::HRESULT (*)(void *, ov::DWORD, void **);
  using Begin = ov::HRESULT (*)(void *);
  using EndHandle = ov::HRESULT (*)(void *, ov::DWORD *);
  using EndObject = ov::HRESULT (*)(void *, void **);
  using ApplyHandle = ov::HRESULT (*)(void *, ov::DWORD);
  using ApplyObject = ov::HRESULT (*)(void *);
  using Release = ov::ULONG (*)(void *);

  auto scaled = [](float scale) {
    ov::abi::D3DMatrix matrix{};
    matrix.m[0][0] = scale;
    matrix.m[1][1] = scale;
    matrix.m[2][2] = scale;
    matrix.m[3][3] = 1;
    return matrix;
  };
  auto same = [](const ov::abi::D3DMatrix &a, const ov::abi::D3DMatrix &b) {
    return std::memcmp(&a, &b, sizeof(a)) == 0;
  };
  auto light = [](float red, float blue) {
    ov::abi::D3DLight7 value{};
    value.type = ov::abi::D3DLIGHT_DIRECTIONAL;
    value.diffuse = {red, 0, blue, 1};
    return value;
  };

  void *d3d7 = ov::Direct3DCreate7(0);
  void *device7 = nullptr;
  CHECK(method<Create7>(d3d7, 4)(d3d7, nullptr, nullptr, &device7) == ov::S_OK);
  const ov::abi::D3DMatrix saved7 = scaled(1);
  const ov::abi::D3DMatrix changed7 = scaled(2);
  const ov::abi::D3DLight7 savedLight = light(1, 0);
  const ov::abi::D3DLight7 changedLight = light(0, 1);
  ov::DWORD value = 0;
  ov::DWORD handle7 = 0;
  ov::abi::D3DMatrix matrix{};
  ov::abi::D3DLight7 currentLight{};
  CHECK(method<SetTransform>(device7, 11)(device7, ov::abi::D3DTS_WORLD, &saved7) == ov::S_OK);
  CHECK(method<SetLight>(device7, 18)(device7, 0, &savedLight) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 7) == ov::S_OK);
  CHECK(method<Begin>(device7, 22)(device7) == ov::S_OK);
  CHECK(method<EndHandle>(device7, 23)(device7, &handle7) == ov::S_OK);
  CHECK(method<SetTransform>(device7, 11)(device7, ov::abi::D3DTS_WORLD, &changed7) == ov::S_OK);
  CHECK(method<SetLight>(device7, 18)(device7, 0, &changedLight) == ov::S_OK);
  CHECK(method<SetRenderState>(device7, 20)(device7, ov::abi::D3DRS_ZENABLE, 3) == ov::S_OK);
  CHECK(method<ApplyHandle>(device7, 39)(device7, handle7) == ov::S_OK);
  CHECK(method<GetRenderState>(device7, 21)(device7, ov::abi::D3DRS_ZENABLE, &value) == ov::S_OK);
  CHECK(value == 7);
  CHECK(method<GetTransform>(device7, 12)(device7, ov::abi::D3DTS_WORLD, &matrix) == ov::S_OK);
  CHECK(same(matrix, changed7));
  CHECK(method<GetLight>(device7, 19)(device7, 0, &currentLight) == ov::S_OK);
  CHECK(currentLight.diffuse.r == 0 && currentLight.diffuse.b == 1);
  CHECK(method<Release>(device7, 2)(device7) == 0);
  CHECK(method<Release>(d3d7, 2)(d3d7) == 0);

  ov::abi::D3DPresentParameters pp{};
  pp.backBufferWidth = 64;
  pp.backBufferHeight = 64;
  pp.backBufferFormat = ov::abi::D3DFMT_A8R8G8B8;
  pp.windowed = 1;

  void *d3d8 = ov::Direct3DCreate8(ov::abi::D3D_SDK_VERSION_8);
  void *device8 = nullptr;
  CHECK(method<Create89>(d3d8, 15)(d3d8, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device8) == ov::S_OK);
  void *texture8 = nullptr;
  CHECK(method<Texture8>(device8, 20)(device8, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                      &texture8) == ov::S_OK);
  CHECK(method<SetTransform>(device8, 37)(device8, ov::abi::D3DTS_WORLD, &saved7) == ov::S_OK);
  CHECK(method<SetTexture>(device8, 61)(device8, 0, texture8) == ov::S_OK);
  CHECK(method<SetRenderState>(device8, 50)(device8, ov::abi::D3DRS_ZENABLE, 7) == ov::S_OK);
  CHECK(method<Begin>(device8, 52)(device8) == ov::S_OK);
  ov::DWORD handle8 = 0;
  CHECK(method<EndHandle>(device8, 53)(device8, &handle8) == ov::S_OK);
  CHECK(method<SetTransform>(device8, 37)(device8, ov::abi::D3DTS_WORLD, &changed7) == ov::S_OK);
  CHECK(method<SetTexture>(device8, 61)(device8, 0, nullptr) == ov::S_OK);
  CHECK(method<SetRenderState>(device8, 50)(device8, ov::abi::D3DRS_ZENABLE, 3) == ov::S_OK);
  CHECK(method<ApplyHandle>(device8, 54)(device8, handle8) == ov::S_OK);
  CHECK(method<GetRenderState>(device8, 51)(device8, ov::abi::D3DRS_ZENABLE, &value) == ov::S_OK);
  CHECK(value == 7);
  CHECK(method<GetTransform>(device8, 38)(device8, ov::abi::D3DTS_WORLD, &matrix) == ov::S_OK);
  CHECK(same(matrix, changed7));
  void *bound = reinterpret_cast<void *>(1);
  CHECK(method<GetTexture>(device8, 60)(device8, 0, &bound) == ov::S_OK);
  CHECK(bound == nullptr);
  CHECK(method<Release>(texture8, 2)(texture8) == 0);
  CHECK(method<Release>(device8, 2)(device8) == 0);
  CHECK(method<Release>(d3d8, 2)(d3d8) == 0);

  void *d3d9 = ov::Direct3DCreate9(ov::abi::D3D_SDK_VERSION_9);
  void *device9 = nullptr;
  CHECK(method<Create89>(d3d9, 16)(d3d9, 0, ov::abi::D3DDEVTYPE_HAL, nullptr,
                                   ov::abi::D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp,
                                   &device9) == ov::S_OK);
  void *texture9 = nullptr;
  CHECK(method<Texture9>(device9, 23)(device9, 2, 2, 1, 0, ov::abi::D3DFMT_A8R8G8B8, 0,
                                      &texture9, nullptr) == ov::S_OK);
  CHECK(method<SetTransform>(device9, 44)(device9, ov::abi::D3DTS_WORLD, &saved7) == ov::S_OK);
  CHECK(method<SetTexture>(device9, 65)(device9, 0, texture9) == ov::S_OK);
  CHECK(method<SetRenderState>(device9, 57)(device9, ov::abi::D3DRS_ZENABLE, 7) == ov::S_OK);
  CHECK(method<Begin>(device9, 60)(device9) == ov::S_OK);
  void *block = nullptr;
  CHECK(method<EndObject>(device9, 61)(device9, &block) == ov::S_OK);
  CHECK(method<SetTransform>(device9, 44)(device9, ov::abi::D3DTS_WORLD, &changed7) == ov::S_OK);
  CHECK(method<SetTexture>(device9, 65)(device9, 0, nullptr) == ov::S_OK);
  CHECK(method<SetRenderState>(device9, 57)(device9, ov::abi::D3DRS_ZENABLE, 3) == ov::S_OK);
  CHECK(method<ApplyObject>(block, 5)(block) == ov::S_OK);
  CHECK(method<GetRenderState>(device9, 58)(device9, ov::abi::D3DRS_ZENABLE, &value) == ov::S_OK);
  CHECK(value == 7);
  CHECK(method<GetTransform>(device9, 45)(device9, ov::abi::D3DTS_WORLD, &matrix) == ov::S_OK);
  CHECK(same(matrix, changed7));
  bound = reinterpret_cast<void *>(1);
  CHECK(method<GetTexture>(device9, 64)(device9, 0, &bound) == ov::S_OK);
  CHECK(bound == nullptr);
  CHECK(method<Release>(block, 2)(block) == 0);
  CHECK(method<Release>(texture9, 2)(texture9) == 0);
  CHECK(method<Release>(device9, 2)(device9) == 0);
  CHECK(method<Release>(d3d9, 2)(d3d9) == 0);
}

void setRasterVertex(float *out, float x, float y, ov::u32 argb, float u, float v) {
  out[0] = x;
  out[1] = y;
  out[2] = 0;
  out[3] = 1;
  out[4] = 0;
  out[5] = 0;
  out[6] = 1;
  std::memcpy(&out[7], &argb, sizeof(argb));
  out[8] = u;
  out[9] = v;
}

void testDeterministicPixels() {
  OVSurface *surface = ov_surface_create(64, 64, OV_FORMAT_ARGB8888);
  OVRasterizer *raster = ov_rasterizer_create(surface);
  CHECK(surface != nullptr && raster != nullptr);
  ov_rasterizer_set_depth_test(raster, 0);

  float opaque[30];
  setRasterVertex(opaque, -1, -1, 0xffff0000u, 0, 0);
  setRasterVertex(opaque + 10, 1, -1, 0xffff0000u, 1, 0);
  setRasterVertex(opaque + 20, 0, 1, 0xffff0000u, 0.5f, 1);
  ov_rasterizer_clear(raster, 0xff000000u, 1);
  ov_rasterizer_set_blend(raster, OV_BLEND_NONE);
  ov_rasterizer_draw_triangles(raster, opaque, 3);
  CHECK(ov_surface_pixel(surface, 32, 32) == 0xffff0000u);
  CHECK(ov_surface_pixel(surface, 2, 2) == 0xff000000u);

  float translucent[30];
  setRasterVertex(translucent, -1, -1, 0x80ff0000u, 0, 0);
  setRasterVertex(translucent + 10, 1, -1, 0x80ff0000u, 1, 0);
  setRasterVertex(translucent + 20, 0, 1, 0x80ff0000u, 0.5f, 1);
  ov_rasterizer_clear(raster, 0xff000000u, 1);
  ov_rasterizer_set_blend(raster, OV_BLEND_ALPHA);
  ov_rasterizer_draw_triangles(raster, translucent, 3);
  CHECK(ov_surface_pixel(surface, 32, 32) == 0xff800000u);

  ov_rasterizer_clear(raster, 0xff0000ffu, 1);
  ov_rasterizer_set_blend(raster, OV_BLEND_ADDITIVE);
  ov_rasterizer_draw_triangles(raster, opaque, 3);
  CHECK(ov_surface_pixel(surface, 32, 32) == 0xffff00ffu);

  OVSurface *texture = ov_surface_create(2, 2, OV_FORMAT_ARGB8888);
  CHECK(texture != nullptr);
  ov_surface_clear(texture, 0xff0000ffu);
  float white[30];
  setRasterVertex(white, -1, -1, 0xffffffffu, 0, 0);
  setRasterVertex(white + 10, 1, -1, 0xffffffffu, 1, 0);
  setRasterVertex(white + 20, 0, 1, 0xffffffffu, 0.5f, 1);
  ov_rasterizer_clear(raster, 0xff000000u, 1);
  ov_rasterizer_set_blend(raster, OV_BLEND_NONE);
  ov_rasterizer_set_texture(raster, texture);
  ov_rasterizer_draw_triangles(raster, white, 3);
  CHECK(ov_surface_pixel(surface, 32, 32) == 0xff0000ffu);

  ov_rasterizer_destroy(raster);
  ov_surface_destroy(texture);
  ov_surface_destroy(surface);
}

} // namespace

int main() {
#if UINTPTR_MAX == 0xffffffffu
  static_assert(offsetof(ov::abi::SurfaceDesc2, pixelFormat) == 0x48);
  static_assert(offsetof(ov::abi::SurfaceDesc2, caps) == 0x68);
  static_assert(offsetof(ov::abi::SurfaceDesc2, textureStage) == 0x78);
  static_assert(sizeof(ov::abi::SurfaceDesc2) == 0x7c);
  static_assert(offsetof(ov::abi::SurfaceDesc, caps) == 0x68);
  static_assert(sizeof(ov::abi::SurfaceDesc) == 0x6c);
#else
  static_assert(offsetof(ov::abi::SurfaceDesc2, pixelFormat) == 0x50);
  static_assert(offsetof(ov::abi::SurfaceDesc2, caps) == 0x70);
  static_assert(offsetof(ov::abi::SurfaceDesc2, textureStage) == 0x80);
  static_assert(sizeof(ov::abi::SurfaceDesc2) == 0x88);
  static_assert(offsetof(ov::abi::SurfaceDesc, caps) == 0x70);
  static_assert(sizeof(ov::abi::SurfaceDesc) == 0x78);
#endif
  static_assert(sizeof(ov::abi::Caps3) == 332);
  static_assert(offsetof(ov::abi::Caps3, surfaceCaps) == 132);
  static_assert(sizeof(ov::abi::PaletteEntry) == 4);
  static_assert(offsetof(ov::abi::D3DSurfaceDesc8, format) == 0);
  static_assert(offsetof(ov::abi::D3DSurfaceDesc8, size) == 16);
  static_assert(offsetof(ov::abi::D3DSurfaceDesc8, multiSampleType) == 20);
  static_assert(offsetof(ov::abi::D3DSurfaceDesc8, width) == 24);
  static_assert(sizeof(ov::abi::D3DSurfaceDesc8) == 32);

  testSurface();
  testRasterizer();
  testConfig();
  testDrawAbi();
  testDrawCaps();
  testDrawOverlay();
  testDrawV1Abi();
  testDrawV1Semantics();
  testDraw2345Abi();
  testCapi();
  testCapiBreadth();
  testD3dAbi();
  testD3d7VertexBuffer();
  testD3d7StateBlocks();
  testD3d7DeviceMethods();
  testD3d9StateBlocksAndQueries();
  testD3d8StateBlocks();
#if !defined(_WIN32) || defined(_WIN64)
  testD3d12Abi();
#endif
  testD3d10Abi();
  testD3d11Abi();
  testGlideAbi();
  testGlideState();
  testAbiLayoutAndVtables();
  testD3dStateBlockNonCapture();
  testDeterministicPixels();
  if (failures != 0) {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::puts("all checks passed");
  return 0;
}
