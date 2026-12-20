#include "ov/backend.h"
#include "ov/dxvk.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace {

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

std::filesystem::path tempDir(const std::string &prefix) {
  static const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
  static unsigned long long counter = 0;
  return std::filesystem::temp_directory_path() /
         (prefix + "_" + std::to_string(seed) + "_" + std::to_string(counter++));
}

void writePeDll(const std::filesystem::path &path) {
  std::array<unsigned char, 128> bytes{};
  bytes[0] = 'M';
  bytes[1] = 'Z';
  bytes[0x3c] = 64;
  bytes[64] = 'P';
  bytes[65] = 'E';
  bytes[64 + 4 + 18] = 0x00;
  bytes[64 + 4 + 19] = 0x20; // IMAGE_FILE_DLL
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

bool sameMatrix(const ov::Mat4 &a, const ov::Mat4 &b) {
  for (int i = 0; i < 16; ++i)
    if (a.m[i] != b.m[i])
      return false;
  return true;
}

bool sameRect(const ov::Rect &a, const ov::Rect &b) {
  return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

bool sameColor(const ov::Color &a, const ov::Color &b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool sameLight(const ov::Light &a, const ov::Light &b) {
  return a.type == b.type && a.position.x == b.position.x && a.position.y == b.position.y &&
         a.position.z == b.position.z && a.position.w == b.position.w &&
         a.direction.x == b.direction.x && a.direction.y == b.direction.y &&
         a.direction.z == b.direction.z && a.direction.w == b.direction.w &&
         sameColor(a.diffuse, b.diffuse) && sameColor(a.specular, b.specular) &&
         a.range == b.range && a.attenuation0 == b.attenuation0 &&
         a.attenuation1 == b.attenuation1 && a.attenuation2 == b.attenuation2;
}

bool sameMaterial(const ov::Material &a, const ov::Material &b) {
  return sameColor(a.ambient, b.ambient) && sameColor(a.diffuse, b.diffuse) &&
         sameColor(a.specular, b.specular) && sameColor(a.emissive, b.emissive) &&
         a.power == b.power;
}

bool sameState(const ov::BackendState &a, const ov::BackendState &b) {
  if (!sameMatrix(a.world, b.world) || !sameMatrix(a.view, b.view) ||
      !sameMatrix(a.projection, b.projection) || !sameRect(a.viewport, b.viewport) ||
      !sameRect(a.scissor, b.scissor) || a.cull != b.cull || a.blend != b.blend ||
      a.filter != b.filter || a.wrap != b.wrap || a.depthTest != b.depthTest ||
      a.depthWrite != b.depthWrite || a.alphaTest != b.alphaTest || a.fogEnabled != b.fogEnabled ||
      !sameColor(a.fogColor, b.fogColor) || a.fogStart != b.fogStart || a.fogEnd != b.fogEnd ||
      !sameMaterial(a.material, b.material) || !sameColor(a.ambient, b.ambient) ||
      a.texture != b.texture)
    return false;
  for (size_t i = 0; i < a.lights.size(); ++i)
    if (!sameLight(a.lights[i], b.lights[i]) || a.lightEnabled[i] != b.lightEnabled[i])
      return false;
  return true;
}

ov::BackendState distinctiveState(ov::u64 texture) {
  ov::BackendState state;
  for (int i = 0; i < 16; ++i) {
    state.world.m[i] = static_cast<float>(i + 1);
    state.view.m[i] = static_cast<float>(i * 2 + 1);
    state.projection.m[i] = static_cast<float>(i * 3 + 1);
  }
  state.viewport = {1, 2, 40, 50};
  state.scissor = {3, 4, 30, 45};
  state.cull = ov::CullMode::Clockwise;
  state.blend = ov::BlendMode::Additive;
  state.filter = ov::TextureFilter::Bilinear;
  state.wrap = ov::WrapMode::Repeat;
  state.depthTest = true;
  state.depthWrite = false;
  state.alphaTest = 77;
  state.fogEnabled = true;
  state.fogColor = ov::makeColor(0xff123456);
  state.fogStart = 0.25f;
  state.fogEnd = 0.75f;
  state.material.ambient = ov::makeColor(0xff010203);
  state.material.diffuse = ov::makeColor(0xff040506);
  state.material.specular = ov::makeColor(0xff070809);
  state.material.emissive = ov::makeColor(0xff0a0b0c);
  state.material.power = 12.5f;
  state.ambient = ov::makeColor(0xff111213);
  for (size_t i = 0; i < state.lights.size(); ++i) {
    ov::Light &light = state.lights[i];
    light.type = i % 2 == 0 ? ov::LightType::Directional : ov::LightType::Point;
    light.position = {static_cast<float>(i), 1.5f, 2.5f, 1};
    light.direction = {3.5f, static_cast<float>(i), 5.5f, 0};
    light.diffuse = ov::makeColor(0xff100000 + static_cast<unsigned>(i));
    light.specular = ov::makeColor(0xff000010 + static_cast<unsigned>(i));
    light.range = static_cast<float>(i * 10);
    light.attenuation0 = 0.5f + static_cast<float>(i);
    light.attenuation1 = 0.25f + static_cast<float>(i);
    light.attenuation2 = 0.125f + static_cast<float>(i);
    state.lightEnabled[i] = i % 2 == 0;
  }
  state.texture = texture;
  return state;
}

ov::BackendState drawState() {
  ov::BackendState state;
  state.viewport = {0, 0, 64, 64};
  state.scissor = {0, 0, 64, 64};
  return state;
}

ov::BackendVertex makeVertex(float x, float y, float z, ov::u32 argb, float u = 0,
                             float v = 0) {
  return {{x, y, z, 1}, {0, 0, 1, 0}, ov::makeColor(argb), u, v};
}

bool isRed(const ov::Color &color) {
  return color.r > 200 && color.g < 50 && color.b < 50;
}

bool isGreen(const ov::Color &color) {
  return color.g > 200 && color.r < 50 && color.b < 50;
}

bool isBlue(const ov::Color &color) {
  return color.b > 200 && color.r < 50 && color.g < 50;
}

bool isBlack(const ov::Color &color) {
  return color.r < 50 && color.g < 50 && color.b < 50;
}

class LegacyBackendStub final : public ov::Backend {
public:
  ov::BackendKind kind() const override { return ov::BackendKind::Software; }
  ov::Status initialize(const ov::BackendDesc &) override { return ov::Status::Ok; }
  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }
  ov::Status createTexture(int, int, ov::PixelFormat, const void *, ov::u64 *) override {
    return ov::Status::Unsupported;
  }
  ov::Status updateTexture(ov::u64, int, int, const void *) override {
    return ov::Status::Unsupported;
  }
  ov::Status createBuffer(const void *, size_t, ov::u64 *) override {
    return ov::Status::Unsupported;
  }
  ov::Status updateBuffer(ov::u64, const void *, size_t) override {
    return ov::Status::Unsupported;
  }
  ov::Status destroyResource(ov::u64) override { return ov::Status::Unsupported; }
  ov::Status saveState(ov::BackendState *) const override { return ov::Status::Unsupported; }
  ov::Status restoreState(const ov::BackendState &) override { return ov::Status::Unsupported; }
  ov::Status clear(const ov::Color &, float) override { return ov::Status::Unsupported; }
  ov::Status draw(ov::BackendPrimitive, const ov::BackendVertex *, size_t, ov::u64,
                  const ov::u32 *, size_t) override {
    return ov::Status::Unsupported;
  }
  ov::Status present() override { return ov::Status::Ok; }
  ov::Surface *frontSurface() override { return nullptr; }
};

void resetFrame(ov::Backend &backend) {
  CHECK(backend.clear(ov::makeColor(0xff000000), 1.0f) == ov::Status::Ok);
}

void testFactory() {
  CHECK(std::string(ov::backendKindName(ov::BackendKind::Software)) == "Software");
  CHECK(std::string(ov::backendKindName(ov::BackendKind::Vulkan)) == "Vulkan");
  CHECK(std::string(ov::backendKindName(static_cast<ov::BackendKind>(99))) == "Unknown");

  auto software = ov::createBackend(ov::BackendKind::Software);
  CHECK(software != nullptr);
  if (!software)
    return;
  CHECK(software->kind() == ov::BackendKind::Software);
  CHECK(software->available());
  CHECK(software->unavailableReason() == nullptr);
  CHECK(software->frontSurface() == nullptr);
  ov::BackendState uninitialized{};
  CHECK(software->saveState(&uninitialized) == ov::Status::RuntimeError);
  CHECK(software->clear(ov::makeColor(0xff000000), 1.0f) == ov::Status::RuntimeError);
  const ov::BackendDesc desc{64, 64, ov::PixelFormat::ARGB8888};
  CHECK(software->initialize(desc) == ov::Status::Ok);
  CHECK(software->frontSurface() != nullptr);

  CHECK(ov::createBackend(ov::BackendKind::Vulkan) == nullptr);
  CHECK(ov::createBackend(static_cast<ov::BackendKind>(99)) == nullptr);

  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  auto best = ov::createBestBackend(&selected, &reason);
  CHECK(best != nullptr);
  CHECK(best->kind() == ov::BackendKind::Software);
  CHECK(selected == ov::BackendKind::Software);
  CHECK(reason != nullptr);
  const std::string message = reason ? reason : "";
  CHECK(message.find("Vulkan backend") != std::string::npos);
  CHECK(message.find("Software reference backend") != std::string::npos);
  CHECK(message.find("OV_DXVK_DIR") != std::string::npos);
  CHECK(message.find("[dxvk] directory") != std::string::npos);

  ov::BackendKind secondSelected = ov::BackendKind::Vulkan;
  auto second = ov::createBestBackend(&secondSelected, nullptr);
  CHECK(second != nullptr);
  CHECK(second->kind() == ov::BackendKind::Software);
  CHECK(secondSelected == ov::BackendKind::Software);
  auto bestWithoutOutParams = ov::createBestBackend(nullptr, nullptr);
  CHECK(bestWithoutOutParams != nullptr);
  CHECK(bestWithoutOutParams->kind() == ov::BackendKind::Software);
}

void testBackendContractDefaults() {
  LegacyBackendStub legacy;
  const ov::BackendCapabilities caps = legacy.capabilities();
  CHECK(!caps.hardwareAcceleration);
  CHECK(!caps.windowPresentation);
  CHECK(!caps.offscreenRendering);
  CHECK(!caps.depthBuffer);
  CHECK(!caps.stencilBuffer);
  CHECK(!caps.textureSampling);
  CHECK(!caps.renderTargets);
  CHECK(!caps.readback);
  CHECK(caps.maxTextureWidth == 0);
  CHECK(caps.maxTextureHeight == 0);
  CHECK(caps.maxSamples == 0);

  const ov::BackendDesc desc{16, 16, ov::PixelFormat::ARGB8888};
  CHECK(legacy.initialize(desc) == ov::Status::Ok);
  ov::Backend &backend = legacy;
  CHECK(backend.initialize(desc, ov::BackendWindowDesc{}, ov::BackendPresentationConfig{}) ==
        ov::Status::Ok);
  ov::BackendWindowDesc window;
  window.nativeWindowHandle = 1;
  CHECK(backend.initialize(desc, window, ov::BackendPresentationConfig{}) ==
        ov::Status::Unsupported);
  CHECK(backend.resize(32, 32) == ov::Status::Unsupported);

  ov::u8 pixel[4]{};
  ov::BackendReadbackDesc request;
  request.rect = {0, 0, 1, 1};
  request.destination = pixel;
  request.destinationSize = sizeof(pixel);
  CHECK(backend.readback(request) == ov::Status::Unsupported);
}

void testSoftwareCapabilitiesAndResize() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;

  const ov::BackendCapabilities caps = backend->capabilities();
  CHECK(!caps.hardwareAcceleration);
#ifdef _WIN32
  CHECK(caps.windowPresentation);
#else
  CHECK(!caps.windowPresentation);
#endif
  CHECK(caps.offscreenRendering);
  CHECK(caps.depthBuffer);
  CHECK(!caps.stencilBuffer);
  CHECK(caps.textureSampling);
  CHECK(caps.renderTargets);
  CHECK(caps.readback);
  CHECK(caps.maxTextureWidth > 0);
  CHECK(caps.maxTextureHeight > 0);
  CHECK(caps.maxSamples == 1);

  CHECK(backend->initialize({0, 6, ov::PixelFormat::ARGB8888}) == ov::Status::InvalidArgument);
  CHECK(backend->initialize({std::numeric_limits<int>::max(),
                             std::numeric_limits<int>::max(), ov::PixelFormat::L8}) ==
        ov::Status::InvalidArgument);
  CHECK(backend->initialize({8, 6, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  ov::Surface *front = backend->frontSurface();
  CHECK(front != nullptr);
  if (!front)
    return;
  CHECK(front->width() == 8 && front->height() == 6);

  CHECK(backend->resize(0, 6) == ov::Status::InvalidArgument);
  CHECK(backend->resize(8, -1) == ov::Status::InvalidArgument);
  CHECK(front->width() == 8 && front->height() == 6);

  const ov::BackendVertex triangle[] = {makeVertex(-1, -1, 0, 0xff00ff00),
                                        makeVertex(1, -1, 0, 0xff00ff00),
                                        makeVertex(0, 1, 0, 0xff00ff00)};
  ov::u64 texture = 0;
  const ov::u32 texels[4] = {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &texture) ==
        ov::Status::Ok);
  ov::BackendState state = drawState();
  state.viewport = {0, 0, 8, 6};
  state.scissor = state.viewport;
  state.texture = texture;
  CHECK(backend->restoreState(state) == ov::Status::Ok);

  CHECK(backend->resize(16, 12) == ov::Status::Ok);
  CHECK(front->width() == 16 && front->height() == 12);
  ov::BackendState resizedState{};
  CHECK(backend->saveState(&resizedState) == ov::Status::Ok);
  CHECK(sameRect(resizedState.viewport, {0, 0, 16, 12}));
  CHECK(sameRect(resizedState.scissor, {0, 0, 16, 12}));
  CHECK(backend->updateTexture(texture, 2, 2, texels) == ov::Status::Ok);

  CHECK(backend->clear(ov::makeColor(0xff00ff00), 1.0f) == ov::Status::Ok);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isGreen(front->get(8, 6)));
  CHECK(backend->resize(16, 12) == ov::Status::Ok); // No-op resize is valid.
  CHECK(front->width() == 16 && front->height() == 12);
  CHECK(backend->destroyResource(texture) == ov::Status::Ok);
}

void testSoftwareExplicitRenderTargets() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({32, 32, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);

  const ov::BackendRenderTargetDesc desc{32, 32, ov::PixelFormat::ARGB8888};
  ov::u64 first = 0;
  ov::u64 second = 0;
  CHECK(backend->createRenderTarget(desc, &first) == ov::Status::Ok);
  CHECK(backend->createRenderTarget(desc, &second) == ov::Status::Ok);
  CHECK(first != 0 && second != 0 && first != second);

  ov::Surface *firstSurface = backend->renderTargetSurface(first);
  ov::Surface *secondSurface = backend->renderTargetSurface(second);
  CHECK(firstSurface != nullptr && secondSurface != nullptr && firstSurface != secondSurface);
  if (!firstSurface || !secondSurface)
    return;

  CHECK(backend->clearRenderTarget(first, ov::makeColor(0xffff0000), 1.0f) ==
        ov::Status::Ok);
  CHECK(backend->clearRenderTarget(second, ov::makeColor(0xff0000ff), 1.0f) ==
        ov::Status::Ok);
  CHECK(isRed(firstSurface->get(16, 16)));
  CHECK(isBlue(secondSurface->get(16, 16)));

  ov::BackendState targetState = drawState();
  targetState.viewport = {0, 0, 32, 32};
  targetState.scissor = targetState.viewport;
  CHECK(backend->restoreState(targetState) == ov::Status::Ok);
  const ov::BackendVertex triangle[] = {makeVertex(-1, -1, 0, 0xff00ff00),
                                        makeVertex(1, -1, 0, 0xff00ff00),
                                        makeVertex(0, 1, 0, 0xff00ff00)};
  CHECK(backend->drawRenderTarget(second, ov::BackendPrimitive::TriangleList, triangle, 3) ==
        ov::Status::Ok);
  CHECK(isRed(firstSurface->get(16, 16)));
  CHECK(isGreen(secondSurface->get(16, 16)));

  const ov::u64 multiple[] = {first, second};
  CHECK(backend->drawRenderTargets(multiple, 2, ov::BackendPrimitive::TriangleList,
                                   triangle, 3) == ov::Status::Unsupported);
  CHECK(backend->drawRenderTargets(nullptr, 1, ov::BackendPrimitive::TriangleList,
                                   triangle, 3) == ov::Status::InvalidArgument);

  CHECK(backend->presentRenderTarget(second) == ov::Status::Ok);
  ov::Surface *front = backend->frontSurface();
  CHECK(front != nullptr);
  if (front)
    CHECK(isGreen(front->get(16, 16)));

  const ov::BackendRenderTargetDesc resized{16, 16, ov::PixelFormat::ARGB8888};
  CHECK(backend->resizeRenderTarget(second, resized) == ov::Status::Ok);
  secondSurface = backend->renderTargetSurface(second);
  CHECK(secondSurface != nullptr);
  if (secondSurface) {
    CHECK(secondSurface->width() == 16 && secondSurface->height() == 16);
    CHECK(backend->clearRenderTarget(second, ov::makeColor(0xff00ff00), 1.0f) ==
          ov::Status::Ok);
    CHECK(isGreen(secondSurface->get(8, 8)));
    CHECK(backend->presentRenderTarget(second) == ov::Status::Ok);
    CHECK(front->width() == 16 && front->height() == 16);
    CHECK(isGreen(front->get(8, 8)));
  }

  CHECK(backend->clearRenderTarget(9999, ov::makeColor(0xffff0000), 1.0f) ==
        ov::Status::InvalidArgument);
  CHECK(backend->presentRenderTarget(9999) == ov::Status::InvalidArgument);
  CHECK(backend->resizeRenderTarget(9999, resized) == ov::Status::InvalidArgument);
  CHECK(backend->destroyRenderTarget(first) == ov::Status::Ok);
  CHECK(backend->renderTargetSurface(first) == nullptr);
  CHECK(backend->clearRenderTarget(first, ov::makeColor(0xffff0000), 1.0f) ==
        ov::Status::InvalidArgument);
  CHECK(backend->drawRenderTarget(first, ov::BackendPrimitive::TriangleList, triangle, 3) ==
        ov::Status::InvalidArgument);
  CHECK(backend->destroyRenderTarget(second) == ov::Status::Ok);
}

#ifdef _WIN32
void testSoftwareNativeWindowPresentation() {
  const wchar_t *className = L"OpenVoodooSoftwarePresentationTest";
  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = DefWindowProcW;
  windowClass.hInstance = GetModuleHandleW(nullptr);
  windowClass.lpszClassName = className;
  const ATOM atom = RegisterClassW(&windowClass);
  CHECK(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
  HWND window = CreateWindowExW(0, className, L"OpenVoodoo presentation test", WS_POPUP,
                                0, 0, 64, 64, nullptr, nullptr,
                                windowClass.hInstance, nullptr);
  CHECK(window != nullptr);
  if (!window)
    return;
  ShowWindow(window, SW_SHOWNOACTIVATE);
  UpdateWindow(window);

  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (backend) {
    ov::BackendWindowDesc windowDesc{};
    windowDesc.nativeWindowHandle = reinterpret_cast<std::uintptr_t>(window);
    ov::BackendPresentationConfig presentation{};
    CHECK(backend->initialize({32, 32, ov::PixelFormat::ARGB8888}, windowDesc,
                              presentation) == ov::Status::Ok);
    const ov::BackendCapabilities caps = backend->capabilities();
    CHECK(caps.windowPresentation);
    ov::u64 target = 0;
    CHECK(backend->createRenderTarget({32, 32, ov::PixelFormat::ARGB8888}, &target) ==
          ov::Status::Ok);
    CHECK(backend->clearRenderTarget(target, ov::makeColor(0xffff0000), 1.0f) ==
          ov::Status::Ok);
    CHECK(backend->presentRenderTarget(target) == ov::Status::Ok);
    HDC dc = GetDC(window);
    CHECK(dc != nullptr);
    if (dc) {
      const COLORREF pixel = GetPixel(dc, 32, 32);
      CHECK(GetRValue(pixel) > 200 && GetGValue(pixel) < 50 && GetBValue(pixel) < 50);
      ReleaseDC(window, dc);
    }
    CHECK(backend->destroyRenderTarget(target) == ov::Status::Ok);
  }
  DestroyWindow(window);
  UnregisterClassW(className, windowClass.hInstance);
}
#endif

void testSoftwareReadback() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({4, 4, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  CHECK(backend->clear(ov::makeColor(0xffff0000), 1.0f) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);

  ov::u8 pixels[16]{};
  ov::BackendReadbackDesc request;
  request.rect = {1, 1, 3, 3};
  request.format = ov::PixelFormat::ARGB8888;
  request.destination = pixels;
  request.destinationSize = sizeof(pixels);
  CHECK(backend->readback(request) == ov::Status::Ok);
  for (size_t i = 0; i < sizeof(pixels); i += 4) {
    CHECK(pixels[i] == 0);
    CHECK(pixels[i + 1] == 0);
    CHECK(pixels[i + 2] == 255);
    CHECK(pixels[i + 3] == 255);
  }

  ov::u8 luminance[4]{};
  request.format = ov::PixelFormat::L8;
  request.destination = luminance;
  request.destinationSize = sizeof(luminance);
  CHECK(backend->readback(request) == ov::Status::Ok);
  for (ov::u8 value : luminance)
    CHECK(value == 53);

  request.rect = {-1, 0, 1, 1};
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.rect = {0, 0, 5, 1};
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.rect = {2, 2, 2, 3};
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.rect = {0, 0, 1, 1};
  request.destination = nullptr;
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.destination = luminance;
  request.format = ov::PixelFormat::ARGB8888;
  request.destinationSize = sizeof(luminance) - 1;
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.format = ov::PixelFormat::L8;
  request.destinationSize = 0;
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.destinationSize = sizeof(luminance);
  request.format = static_cast<ov::PixelFormat>(99);
  CHECK(backend->readback(request) == ov::Status::InvalidArgument);
  request.format = ov::PixelFormat::PAL8;
  CHECK(backend->readback(request) == ov::Status::Unsupported);
}

void testStateRoundTrip() {
  const ov::BackendDesc desc{64, 64, ov::PixelFormat::ARGB8888};
  auto first = ov::createBackend(ov::BackendKind::Software);
  auto second = ov::createBackend(ov::BackendKind::Software);
  CHECK(first != nullptr && second != nullptr);
  if (!first || !second)
    return;
  CHECK(first->initialize(desc) == ov::Status::Ok);
  CHECK(second->initialize(desc) == ov::Status::Ok);

  const ov::u32 texels[4] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
  ov::u64 firstTexture = 0;
  ov::u64 secondTexture = 0;
  CHECK(first->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &firstTexture) ==
        ov::Status::Ok);
  CHECK(second->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &secondTexture) ==
        ov::Status::Ok);
  CHECK(firstTexture != 0 && firstTexture == secondTexture);

  const ov::BackendState custom = distinctiveState(firstTexture);
  CHECK(first->restoreState(custom) == ov::Status::Ok);
  ov::BackendState copy{};
  CHECK(first->saveState(&copy) == ov::Status::Ok);
  CHECK(sameState(copy, custom));

  CHECK(second->restoreState(custom) == ov::Status::Ok);
  ov::BackendState restored{};
  CHECK(second->saveState(&restored) == ov::Status::Ok);
  CHECK(sameState(restored, custom));
  CHECK(second->saveState(nullptr) == ov::Status::InvalidArgument);

  ov::BackendState bad = custom;
  bad.texture = 9999;
  CHECK(second->restoreState(bad) == ov::Status::InvalidArgument);
  bad = custom;
  bad.texture = 0;
  CHECK(second->restoreState(bad) == ov::Status::Ok);
}

void testResources() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({8, 8, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);

  const ov::u32 pixel = 0xff123456;
  const ov::u32 texels[4] = {pixel, pixel, pixel, pixel};
  ov::u64 handle = 999;
  CHECK(backend->createTexture(0, 2, ov::PixelFormat::ARGB8888, texels, &handle) ==
        ov::Status::InvalidArgument);
  CHECK(handle == 999);
  CHECK(backend->createTexture(2, 2, static_cast<ov::PixelFormat>(99), texels, &handle) ==
        ov::Status::InvalidArgument);
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, nullptr) ==
        ov::Status::InvalidArgument);
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &handle) == ov::Status::Ok);
  CHECK(handle != 0 && handle != 999);

  ov::u64 buffer = 0;
  CHECK(backend->createBuffer(&pixel, sizeof(pixel), &buffer) == ov::Status::Ok);
  CHECK(buffer != 0 && buffer != handle);
  ov::u64 empty = 0;
  CHECK(backend->createBuffer(&pixel, 0, &empty) == ov::Status::InvalidArgument);
  CHECK(empty == 0);
  CHECK(backend->createBuffer(&pixel, sizeof(pixel), nullptr) == ov::Status::InvalidArgument);
  CHECK(backend->createBuffer(nullptr, sizeof(pixel), &empty) == ov::Status::Ok);
  CHECK(empty != 0 && empty != handle && empty != buffer);

  CHECK(backend->updateTexture(handle, 2, 2, nullptr) == ov::Status::InvalidArgument);
  CHECK(backend->updateTexture(9999, 2, 2, texels) == ov::Status::InvalidArgument);
  CHECK(backend->updateTexture(buffer, 2, 2, texels) == ov::Status::InvalidArgument);
  CHECK(backend->updateTexture(handle, 3, 2, texels) == ov::Status::InvalidArgument);
  CHECK(backend->updateTexture(handle, 2, 2, texels) == ov::Status::Ok);

  CHECK(backend->updateBuffer(9999, &pixel, sizeof(pixel)) == ov::Status::InvalidArgument);
  CHECK(backend->updateBuffer(handle, &pixel, sizeof(pixel)) == ov::Status::InvalidArgument);
  CHECK(backend->updateBuffer(buffer, nullptr, sizeof(pixel)) == ov::Status::InvalidArgument);
  CHECK(backend->updateBuffer(buffer, &pixel, sizeof(pixel) + 1) == ov::Status::InvalidArgument);
  CHECK(backend->updateBuffer(buffer, &pixel, sizeof(pixel)) == ov::Status::Ok);

  CHECK(backend->destroyResource(9999) == ov::Status::InvalidArgument);
  CHECK(backend->destroyResource(handle) == ov::Status::Ok);
  CHECK(backend->destroyResource(handle) == ov::Status::InvalidArgument);
  CHECK(backend->destroyResource(buffer) == ov::Status::Ok);
  CHECK(backend->destroyResource(empty) == ov::Status::Ok);
}

void testPrimitives() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({64, 64, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  CHECK(backend->restoreState(drawState()) == ov::Status::Ok);
  ov::Surface *front = backend->frontSurface();
  CHECK(front != nullptr);
  if (!front)
    return;

  resetFrame(*backend);
  const ov::BackendVertex point[] = {makeVertex(0, 0, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::PointList, point, 1) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 32)));
  CHECK(isBlack(front->get(2, 2)));

  resetFrame(*backend);
  const ov::BackendVertex line[] = {makeVertex(-1, 0, 0, 0xffff0000),
                                    makeVertex(1, 0, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::LineList, line, 2) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 32)));

  resetFrame(*backend);
  const ov::BackendVertex triangle[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                        makeVertex(1, -1, 0, 0xffff0000),
                                        makeVertex(0, 1, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 32)));
  CHECK(isBlack(front->get(2, 2)));

  resetFrame(*backend);
  const ov::BackendVertex strip[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                     makeVertex(1, -1, 0, 0xffff0000),
                                     makeVertex(-1, 1, 0, 0xffff0000),
                                     makeVertex(1, 1, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleStrip, strip, 4) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(16, 48)));
  CHECK(isRed(front->get(48, 16)));

  resetFrame(*backend);
  const ov::BackendVertex fan[] = {makeVertex(0, 0, 0, 0xffff0000),
                                   makeVertex(-1, -1, 0, 0xffff0000),
                                   makeVertex(1, -1, 0, 0xffff0000),
                                   makeVertex(1, 1, 0, 0xffff0000),
                                   makeVertex(-1, 1, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleFan, fan, 5) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 48)));
  CHECK(isRed(front->get(48, 32)));

  CHECK(backend->draw(static_cast<ov::BackendPrimitive>(99), triangle, 3) ==
        ov::Status::InvalidArgument);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, nullptr, 3) ==
        ov::Status::InvalidArgument);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3, 9999) ==
        ov::Status::InvalidArgument);
  const ov::u32 badIndices[3] = {0, 1, 9};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3, 0, badIndices, 3) ==
        ov::Status::InvalidArgument);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3, 0, nullptr, 3) ==
        ov::Status::InvalidArgument);
}

void testTexturedDrawAndBuffers() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({64, 64, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  ov::Surface *front = backend->frontSurface();
  CHECK(front != nullptr);
  if (!front)
    return;

  const ov::u32 texels[4] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
  ov::u64 texture = 0;
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &texture) ==
        ov::Status::Ok);
  ov::BackendState state = drawState();
  state.texture = texture;
  state.filter = ov::TextureFilter::Nearest;
  state.wrap = ov::WrapMode::Clamp;
  CHECK(backend->restoreState(state) == ov::Status::Ok);
  const ov::BackendVertex textured[] = {makeVertex(-1, -1, 0, 0xffffffff, 0, 0),
                                        makeVertex(1, -1, 0, 0xffffffff, 1, 0),
                                        makeVertex(0, 1, 0, 0xffffffff, 0.5f, 1)};
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, textured, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isBlue(front->get(32, 32)));

  CHECK(backend->destroyResource(texture) == ov::Status::Ok);
  ov::BackendState afterDestroy{};
  CHECK(backend->saveState(&afterDestroy) == ov::Status::Ok);
  CHECK(afterDestroy.texture == 0);

  CHECK(backend->restoreState(drawState()) == ov::Status::Ok);
  const ov::BackendVertex redTriangle[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                           makeVertex(1, -1, 0, 0xffff0000),
                                           makeVertex(0, 1, 0, 0xffff0000)};
  ov::u64 buffer = 0;
  CHECK(backend->createBuffer(redTriangle, sizeof(redTriangle), &buffer) == ov::Status::Ok);
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, nullptr, 3, buffer) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 32)));

  const ov::BackendVertex greenTriangle[] = {makeVertex(-1, -1, 0, 0xff00ff00),
                                             makeVertex(1, -1, 0, 0xff00ff00),
                                             makeVertex(0, 1, 0, 0xff00ff00)};
  CHECK(backend->updateBuffer(buffer, greenTriangle, sizeof(greenTriangle)) == ov::Status::Ok);
  const ov::u32 indices[3] = {0, 1, 2};
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, nullptr, 3, buffer, indices, 3) ==
        ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isGreen(front->get(32, 32)));
}

void testCullStateReachesRasterizer() {
  auto backend = ov::createBackend(ov::BackendKind::Software);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  CHECK(backend->initialize({64, 64, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  ov::Surface *front = backend->frontSurface();
  CHECK(front != nullptr);
  if (!front)
    return;

  const ov::BackendVertex clockwise[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                         makeVertex(0, 1, 0, 0xffff0000),
                                         makeVertex(1, -1, 0, 0xffff0000)};
  ov::BackendState state = drawState();
  state.cull = ov::CullMode::Clockwise;
  CHECK(backend->restoreState(state) == ov::Status::Ok);
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, clockwise, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isBlack(front->get(32, 32)));

  state.cull = ov::CullMode::CounterClockwise;
  CHECK(backend->restoreState(state) == ov::Status::Ok);
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, clockwise, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(isRed(front->get(32, 32)));
}

void testDxvkValidation() {
  namespace fs = std::filesystem;
  std::error_code ec;
  CHECK(std::string(ov::dxvkStatusName(ov::DxvkStatus::NotConfigured)) == "NotConfigured");
  CHECK(std::string(ov::dxvkDirectoryEnvVar()) == "OV_DXVK_DIR");
  CHECK(std::string(ov::dxvkDirectoryConfigKey()) == "dxvk.directory");

  const fs::path valid = tempDir("ov_dxvk_valid");
  const fs::path missing = tempDir("ov_dxvk_missing");
  CHECK(fs::create_directory(valid, ec));
  CHECK(!fs::exists(missing, ec));

  const ov::DxvkLayout missingResult = ov::validateDxvkDirectory(missing.string());
  CHECK(missingResult.status == ov::DxvkStatus::MissingDirectory);
  CHECK(!missingResult.error.empty());
  CHECK(missingResult.error.find("does not exist") != std::string::npos);

  const ov::DxvkLayout emptyResult = ov::validateDxvkDirectory(valid.string());
  CHECK(emptyResult.status == ov::DxvkStatus::MissingFile);
  CHECK(emptyResult.error.find("d3d11.dll") != std::string::npos);
  CHECK(emptyResult.error.find("dxgi.dll") != std::string::npos);

  writePeDll(valid / "d3d11.dll");
  const ov::DxvkLayout oneResult = ov::validateDxvkDirectory(valid.string());
  CHECK(oneResult.status == ov::DxvkStatus::MissingFile);
  CHECK(oneResult.error.find("dxgi.dll") != std::string::npos);
  CHECK(oneResult.error.find("d3d11.dll") == std::string::npos);

  writePeDll(valid / "dxgi.dll");
  const ov::DxvkLayout okResult = ov::validateDxvkDirectory(valid.string());
  CHECK(okResult.status == ov::DxvkStatus::Ok);
  CHECK(okResult.error.empty());
  CHECK(okResult.directory == valid.string());
  CHECK(okResult.files.size() == 2);

  writePeDll(valid / "d3d9.dll");
  const ov::DxvkLayout withD3d9 = ov::validateDxvkDirectory(valid.string());
  CHECK(withD3d9.status == ov::DxvkStatus::Ok);
  CHECK(withD3d9.files.size() == 3);

  {
    std::ofstream bad(valid / "d3d9.dll", std::ios::binary | std::ios::trunc);
    bad << "not a PE DLL";
  }
  const ov::DxvkLayout badOptional = ov::validateDxvkDirectory(valid.string());
  CHECK(badOptional.status == ov::DxvkStatus::InvalidFile);
  CHECK(badOptional.error.find("d3d9.dll") != std::string::npos);
  CHECK(badOptional.error.find("not a PE DLL") != std::string::npos);
  writePeDll(valid / "d3d9.dll");

  {
    std::ofstream bad(valid / "d3d11.dll", std::ios::binary | std::ios::trunc);
    bad << "text, not a DLL";
  }
  const ov::DxvkLayout badRequired = ov::validateDxvkDirectory(valid.string());
  CHECK(badRequired.status == ov::DxvkStatus::InvalidFile);
  CHECK(badRequired.error.find("d3d11.dll") != std::string::npos);
  CHECK(badRequired.error.find("No DXVK DLL was loaded or executed") != std::string::npos);
  writePeDll(valid / "d3d11.dll");

  // Validation is inspection only. An executable sibling must never be launched.
  const fs::path marker = valid / "launched.marker";
  {
    std::ofstream script(valid / "launch-me.sh");
    script << "#!/bin/sh\n: > " << marker.string() << "\n";
  }
#ifndef _WIN32
  fs::permissions(valid / "launch-me.sh", fs::perms::owner_exec, ec);
#endif
  const ov::DxvkLayout noLaunch = ov::validateDxvkDirectory(valid.string());
  CHECK(noLaunch.status == ov::DxvkStatus::Ok);
  CHECK(!fs::exists(marker, ec));

  if (std::getenv(ov::dxvkDirectoryEnvVar()) == nullptr) {
    const ov::DxvkLayout unconfigured = ov::resolveDxvkDirectory(nullptr);
    CHECK(unconfigured.status == ov::DxvkStatus::NotConfigured);
    CHECK(unconfigured.error.find("OV_DXVK_DIR") != std::string::npos);

    const fs::path ini = tempDir("ov_dxvk_ini").string() + ".ini";
    {
      std::ofstream file(ini);
      file << "[dxvk]\ndirectory=" << valid.string() << "\n";
    }
    const ov::DxvkLayout fromIni = ov::resolveDxvkDirectory(ini.string().c_str());
    CHECK(fromIni.status == ov::DxvkStatus::Ok);
    CHECK(fromIni.files.size() == 3);
    std::remove(ini.string().c_str());
  }

  fs::remove_all(valid, ec);
  fs::remove_all(missing, ec);
}

void testDxvkOptionalNonRegularFile() {
#ifndef _WIN32
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path dir = tempDir("ov_dxvk_fifo");
  CHECK(fs::create_directory(dir, ec));
  writePeDll(dir / "d3d11.dll");
  writePeDll(dir / "dxgi.dll");
  const fs::path fifo = dir / "d3d9.dll";
  CHECK(::mkfifo(fifo.c_str(), 0600) == 0);

  const ov::DxvkLayout layout = ov::validateDxvkDirectory(dir.string());
  CHECK(layout.status == ov::DxvkStatus::Ok);
  CHECK(layout.error.empty());
  CHECK(layout.files.size() == 2);

  fs::remove_all(dir, ec);
#endif
}

} // namespace

int main() {
  testFactory();
  testBackendContractDefaults();
  testSoftwareCapabilitiesAndResize();
  testSoftwareExplicitRenderTargets();
#ifdef _WIN32
  testSoftwareNativeWindowPresentation();
#endif
  testSoftwareReadback();
  testDxvkValidation();
  testDxvkOptionalNonRegularFile();
  testStateRoundTrip();
  testResources();
  testPrimitives();
  testTexturedDrawAndBuffers();
  testCullStateReachesRasterizer();
  if (failures != 0) {
    std::fprintf(stderr, "%d backend test failure(s)\n", failures);
    return 1;
  }
  std::puts("backend tests passed");
  return 0;
}
