#include "ov/backend.h"
#include "ov/backend_vulkan.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

bool mentionsVulkanUnavailability(const char *reason) {
  const std::string message = reason ? reason : "";
  if (message.find("Vulkan") == std::string::npos)
    return false;
  return message.find("loader") != std::string::npos ||
         message.find("instance") != std::string::npos ||
         message.find("physical device") != std::string::npos ||
         message.find("createInstance") != std::string::npos ||
         message.find("VkResult") != std::string::npos ||
         message.find("device") != std::string::npos;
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

  auto vulkan = ov::createBackend(ov::BackendKind::Vulkan);
  CHECK(vulkan != nullptr);
  if (!vulkan)
    return;
  CHECK(vulkan->kind() == ov::BackendKind::Vulkan);
  CHECK(vulkan->frontSurface() == nullptr);
  const char *why = vulkan->unavailableReason();
  CHECK(why != nullptr);
  if (!vulkan->available()) {
    CHECK(mentionsVulkanUnavailability(why));
    CHECK(vulkan->initialize(desc) == ov::Status::NoDevice);
    CHECK(vulkan->clear(ov::makeColor(0xff000000), 1.0f) != ov::Status::Ok);
    CHECK(vulkan->present() != ov::Status::Ok);
    CHECK(std::string(vulkan->unavailableReason()).find("Vulkan") != std::string::npos);
  } else {
    CHECK(vulkan->initialize(desc) == ov::Status::Ok);
    CHECK(vulkan->available());
  }

  CHECK(ov::createBackend(static_cast<ov::BackendKind>(99)) == nullptr);

  ov::BackendKind selected = ov::BackendKind::Vulkan;
  const char *reason = nullptr;
  auto best = ov::createBestBackend(&selected, &reason);
  CHECK(best != nullptr);
  if (best)
    CHECK(best->kind() == (vulkan->available() ? ov::BackendKind::Vulkan
                                               : ov::BackendKind::Software));
  if (vulkan->available()) {
    CHECK(selected == ov::BackendKind::Vulkan);
    CHECK(reason == nullptr);
  } else {
    CHECK(selected == ov::BackendKind::Software);
    CHECK(reason != nullptr);
    CHECK(mentionsVulkanUnavailability(reason));
  }
  auto bestWithoutOutParams = ov::createBestBackend(nullptr, nullptr);
  CHECK(bestWithoutOutParams != nullptr);
  CHECK(bestWithoutOutParams->kind() ==
        (vulkan->available() ? ov::BackendKind::Vulkan : ov::BackendKind::Software));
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

std::vector<ov::u8> presentPixels(ov::VulkanBackend &backend) {
  std::vector<ov::u8> pixels(64 * 64 * 4);
  CHECK(backend.readPresentImage(pixels.data(), pixels.size()) == ov::Status::Ok);
  return pixels;
}

bool containsColor(const std::vector<ov::u8> &pixels, const ov::Color &expected) {
  for (size_t i = 0; i + 3 < pixels.size(); i += 4)
    if (std::abs(static_cast<int>(pixels[i]) - expected.r) < 30 &&
        std::abs(static_cast<int>(pixels[i + 1]) - expected.g) < 30 &&
        std::abs(static_cast<int>(pixels[i + 2]) - expected.b) < 30)
      return true;
  return false;
}

void testVulkanBackend() {
  auto backend = ov::createBackend(ov::BackendKind::Vulkan);
  CHECK(backend != nullptr);
  if (!backend)
    return;
  if (!backend->available()) {
    ov::u64 handle = 0;
    const ov::u32 texel = 0xff0000ff;
    CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, &texel, &handle) ==
          ov::Status::NoDevice);
    CHECK(backend->createBuffer(&texel, sizeof(texel), &handle) == ov::Status::NoDevice);
    return;
  }

  CHECK(backend->initialize({64, 64, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  auto *hardware = dynamic_cast<ov::VulkanBackend *>(backend.get());
  CHECK(hardware != nullptr);
  if (!hardware)
    return;

  const ov::u32 texels[4] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
  ov::u64 texture = 0;
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &texture) ==
        ov::Status::Ok);
  const ov::BackendState custom = distinctiveState(texture);
  CHECK(backend->restoreState(custom) == ov::Status::Ok);
  ov::BackendState copy{};
  CHECK(backend->saveState(&copy) == ov::Status::Ok);
  CHECK(sameState(copy, custom));
  ov::BackendState bad = custom;
  bad.texture = 9999;
  CHECK(backend->restoreState(bad) == ov::Status::InvalidArgument);

  const ov::u32 red = 0xffff0000;
  CHECK(backend->updateTexture(texture, 1, 1, &red) == ov::Status::Ok);
  const ov::u32 big[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK(backend->updateTexture(texture, 3, 3, big) == ov::Status::InvalidArgument);

  CHECK(backend->destroyResource(texture) == ov::Status::Ok);
  CHECK(backend->saveState(&copy) == ov::Status::Ok);
  CHECK(copy.texture == 0);

  const ov::BackendVertex triangle[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                        makeVertex(1, -1, 0, 0xffff0000),
                                        makeVertex(0, 1, 0, 0xffff0000)};
  CHECK(backend->restoreState(drawState()) == ov::Status::Ok);
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(containsColor(presentPixels(*hardware), {255, 0, 0, 255}));

  const ov::BackendVertex point[] = {makeVertex(0, 0, 0, 0xffff0000)};
  const ov::BackendVertex line[] = {makeVertex(-1, 0, 0, 0xffff0000),
                                    makeVertex(1, 0, 0, 0xffff0000)};
  const ov::BackendVertex strip[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                     makeVertex(1, -1, 0, 0xffff0000),
                                     makeVertex(-1, 1, 0, 0xffff0000),
                                     makeVertex(1, 1, 0, 0xffff0000)};
  const ov::BackendVertex fan[] = {makeVertex(0, 0, 0, 0xffff0000),
                                   makeVertex(-1, -1, 0, 0xffff0000),
                                   makeVertex(1, -1, 0, 0xffff0000),
                                   makeVertex(1, 1, 0, 0xffff0000),
                                   makeVertex(-1, 1, 0, 0xffff0000)};
  const ov::BackendPrimitive primitives[] = {
      ov::BackendPrimitive::PointList, ov::BackendPrimitive::LineList,
      ov::BackendPrimitive::TriangleStrip, ov::BackendPrimitive::TriangleFan};
  const ov::BackendVertex *vertexArrays[] = {point, line, strip, fan};
  const size_t vertexCounts[] = {1, 2, 4, 5};
  for (size_t i = 0; i < 4; ++i) {
    resetFrame(*backend);
    CHECK(backend->draw(primitives[i], vertexArrays[i], vertexCounts[i]) == ov::Status::Ok);
    CHECK(backend->present() == ov::Status::Ok);
    CHECK(containsColor(presentPixels(*hardware), {255, 0, 0, 255}));
  }

  CHECK(backend->draw(static_cast<ov::BackendPrimitive>(99), triangle, 3) ==
        ov::Status::Unsupported);
  const ov::u32 badIndices[3] = {0, 1, 9};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, triangle, 3, 0, badIndices, 3) ==
        ov::Status::InvalidArgument);

  ov::u64 buffer = 0;
  CHECK(backend->createBuffer(triangle, sizeof(triangle), &buffer) == ov::Status::Ok);
  const ov::BackendVertex green[] = {makeVertex(-1, -1, 0, 0xff00ff00),
                                     makeVertex(1, -1, 0, 0xff00ff00),
                                     makeVertex(0, 1, 0, 0xff00ff00)};
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, green, 3, buffer) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  const std::vector<ov::u8> fromBuffer = presentPixels(*hardware);
  CHECK(containsColor(fromBuffer, {255, 0, 0, 255}));
  CHECK(!containsColor(fromBuffer, {0, 255, 0, 255}));

  CHECK(backend->updateBuffer(buffer, triangle, sizeof(triangle) + 4) ==
        ov::Status::InvalidArgument);
  const ov::u32 indices[3] = {0, 1, 2};
  CHECK(backend->updateBuffer(buffer, green, sizeof(green)) == ov::Status::Ok);
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, nullptr, 3, buffer, indices, 3) ==
        ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(containsColor(presentPixels(*hardware), {0, 255, 0, 255}));

  ov::u64 blueTexture = 0;
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, texels, &blueTexture) ==
        ov::Status::Ok);
  ov::BackendState textured = drawState();
  textured.texture = blueTexture;
  CHECK(backend->restoreState(textured) == ov::Status::Ok);
  const ov::BackendVertex white[] = {makeVertex(-1, -1, 0, 0xffffffff, 0, 0),
                                     makeVertex(1, -1, 0, 0xffffffff, 1, 0),
                                     makeVertex(0, 1, 0, 0xffffffff, 0.5f, 1)};
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, white, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(containsColor(presentPixels(*hardware), {0, 0, 255, 255}));

  ov::BackendState culled = drawState();
  culled.cull = ov::CullMode::Clockwise;
  CHECK(backend->restoreState(culled) == ov::Status::Ok);
  const ov::BackendVertex clockwise[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                         makeVertex(0, 1, 0, 0xffff0000),
                                         makeVertex(1, -1, 0, 0xffff0000)};
  resetFrame(*backend);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, clockwise, 3) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);
  CHECK(!containsColor(presentPixels(*hardware), {255, 0, 0, 255}));
}

void testVulkanFrameReuse() {
  auto backend = ov::createBackend(ov::BackendKind::Vulkan);
  CHECK(backend != nullptr);
  if (!backend || !backend->available()) {
    std::puts("vulkan frame reuse test: skipped (no Vulkan device)");
    return;
  }
  std::puts("vulkan frame reuse test: running with Vulkan device");
  CHECK(backend->initialize({64, 64, ov::PixelFormat::ARGB8888}) == ov::Status::Ok);
  auto *hardware = dynamic_cast<ov::VulkanBackend *>(backend.get());
  CHECK(hardware != nullptr);
  if (!hardware)
    return;

  CHECK(backend->restoreState(drawState()) == ov::Status::Ok);
  CHECK(backend->clear(ov::makeColor(0xff000000), 1.0f) == ov::Status::Ok);

  const ov::BackendVertex redTriangle[] = {makeVertex(-1, -1, 0, 0xffff0000),
                                           makeVertex(0, -1, 0, 0xffff0000),
                                           makeVertex(-0.5f, 1, 0, 0xffff0000)};
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, redTriangle, 3) == ov::Status::Ok);

  const ov::u32 blueTexels[4] = {0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff};
  ov::u64 texture = 0;
  CHECK(backend->createTexture(2, 2, ov::PixelFormat::ARGB8888, blueTexels, &texture) ==
        ov::Status::Ok);
  ov::BackendState textured = drawState();
  textured.texture = texture;
  CHECK(backend->restoreState(textured) == ov::Status::Ok);

  const ov::BackendVertex whiteTriangle[] = {makeVertex(0, -1, 0, 0xffffffff, 0, 0),
                                             makeVertex(1, -1, 0, 0xffffffff, 1, 0),
                                             makeVertex(0.5f, 1, 0, 0xffffffff, 0.5f, 1)};
  ov::u64 vertexBuffer = 0;
  CHECK(backend->createBuffer(whiteTriangle, sizeof(whiteTriangle), &vertexBuffer) ==
        ov::Status::Ok);
  CHECK(backend->draw(ov::BackendPrimitive::TriangleList, nullptr, 3, vertexBuffer) ==
        ov::Status::Ok);

  // Both resources are still referenced by the active frame when they are destroyed.
  CHECK(backend->destroyResource(texture) == ov::Status::Ok);
  CHECK(backend->destroyResource(vertexBuffer) == ov::Status::Ok);
  CHECK(backend->present() == ov::Status::Ok);

  const std::vector<ov::u8> pixels = presentPixels(*hardware);
  CHECK(containsColor(pixels, {255, 0, 0, 255}));
  CHECK(containsColor(pixels, {0, 0, 255, 255}));
}

} // namespace

int main() {
  testFactory();
  testVulkanBackend();
  testVulkanFrameReuse();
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
