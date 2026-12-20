#include "ov/backend.h"
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <map>
#include <new>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ov {
namespace {

bool validSurfaceDimensions(int width, int height, PixelFormat format) {
  if (width <= 0 || height <= 0)
    return false;
  const size_t bpp = bytesPerPixel(format);
  if (bpp == 0)
    return false;
  const size_t maxSize = std::numeric_limits<size_t>::max();
  const size_t w = static_cast<size_t>(width);
  const size_t h = static_cast<size_t>(height);
  if (w > maxSize / bpp)
    return false;
  const size_t rowBytes = w * bpp;
  return rowBytes != 0 && h <= maxSize / rowBytes;
}

bool validRenderTargetDimensions(int width, int height, PixelFormat format) {
  if (!validSurfaceDimensions(width, height, format))
    return false;

  const size_t maxSize = std::numeric_limits<size_t>::max();
  const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
  if (pixels > maxSize / sizeof(float))
    return false;

  // Initialization allocates two color surfaces and one float depth value per
  // pixel. Validate the combined footprint so individually representable
  // allocations cannot overflow the process address-space size.
  const size_t depthBytes = pixels * sizeof(float);
  const size_t surfaceBytes = pixels * bytesPerPixel(format);
  return surfaceBytes <= (maxSize - depthBytes) / 2;
}

bool isFullSurfaceRect(const Rect &rect, int width, int height) {
  return rect.left == 0 && rect.top == 0 && rect.right == width && rect.bottom == height;
}

void storeReadbackPixel(u8 *destination, PixelFormat format, const Color &color) {
  const u32 packed = mapColor(format, color);
  switch (format) {
  case PixelFormat::PAL8:
    // Palette-index selection needs a destination palette, which this contract
    // intentionally does not imply.
    break;
  case PixelFormat::L8:
    destination[0] = static_cast<u8>(packed);
    break;
  case PixelFormat::RGB555:
  case PixelFormat::RGB565:
    destination[0] = static_cast<u8>(packed);
    destination[1] = static_cast<u8>(packed >> 8);
    break;
  case PixelFormat::RGB888:
    destination[0] = color.r;
    destination[1] = color.g;
    destination[2] = color.b;
    break;
  case PixelFormat::ARGB8888:
    // Match Surface's packed in-memory BGRA byte order.
    destination[0] = color.b;
    destination[1] = color.g;
    destination[2] = color.r;
    destination[3] = color.a;
    break;
  }
}

struct Resource {
  enum class Type { Texture, Buffer };

  Type type = Type::Buffer;
  Surface texture;
  std::vector<u8> bytes;
};

struct SoftwareRenderTarget {
  Surface surface;
  std::unique_ptr<Rasterizer> rasterizer;
};

class SoftwareBackend final : public Backend {
public:
  BackendKind kind() const override { return BackendKind::Software; }

  Status initialize(const BackendDesc &desc) override {
    if (!validRenderTargetDimensions(desc.width, desc.height, desc.format))
      return Status::InvalidArgument;

    try {
      Surface back(desc.width, desc.height, desc.format);
      Surface front(desc.width, desc.height, desc.format);
      back_ = std::move(back);
      front_ = std::move(front);
      rasterizer_ = std::make_unique<Rasterizer>(back_);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      return Status::InvalidArgument;
    }

    resources_.clear();
    renderTargets_.clear();
    window_ = {};
    presentation_ = {};
    initialized_ = true;
    state_ = BackendState{};
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    return restoreState(state_);
  }

  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  Status initialize(const BackendDesc &desc, const BackendWindowDesc &window,
                    const BackendPresentationConfig &presentation) override {
    Status status = initialize(desc);
    if (status != Status::Ok)
      return status;
    if (window.nativeWindowHandle != 0 || window.nativeInstanceHandle != 0) {
#ifdef _WIN32
      HWND hwnd = reinterpret_cast<HWND>(window.nativeWindowHandle);
      if (!hwnd || !IsWindow(hwnd))
        return Status::NoDevice;
#else
      return Status::Unsupported;
#endif
    }
    window_ = window;
    presentation_ = presentation;
    return Status::Ok;
  }

  BackendCapabilities capabilities() const override {
    BackendCapabilities result;
    result.offscreenRendering = true;
#ifdef _WIN32
    result.windowPresentation = true;
#endif
    result.depthBuffer = true;
    result.textureSampling = true;
    result.renderTargets = true;
    result.readback = true;
    const size_t maxByAllocation =
        std::numeric_limits<size_t>::max() / bytesPerPixel(PixelFormat::ARGB8888);
    const size_t maxByApi = static_cast<size_t>(std::numeric_limits<int>::max());
    const u32 maxTextureDimension =
        static_cast<u32>(maxByAllocation < maxByApi ? maxByAllocation : maxByApi);
    result.maxTextureWidth = maxTextureDimension;
    result.maxTextureHeight = maxTextureDimension;
    result.maxSamples = 1;
    return result;
  }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || !validSurfaceDimensions(width, height, format))
      return Status::InvalidArgument;

    Resource resource;
    resource.type = Resource::Type::Texture;
    try {
      if (!resource.texture.create(width, height, format))
        return Status::InvalidArgument;
      if (data) {
        const size_t rowBytes = static_cast<size_t>(width) * bytesPerPixel(format);
        const u8 *source = static_cast<const u8 *>(data);
        for (int y = 0; y < height; ++y)
          std::memcpy(resource.texture.row(y), source + static_cast<size_t>(y) * rowBytes, rowBytes);
      }
      const u64 id = nextHandle_++;
      if (!resources_.emplace(id, std::move(resource)).second)
        return Status::RuntimeError;
      *handle = id;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      return Status::InvalidArgument;
    }
    return Status::Ok;
  }

  Status updateTexture(u64 handle, int width, int height, const void *data) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!data || width <= 0 || height <= 0)
      return Status::InvalidArgument;
    Resource *resource = find(handle);
    if (!resource || resource->type != Resource::Type::Texture)
      return Status::InvalidArgument;
    Surface &texture = resource->texture;
    if (width > texture.width() || height > texture.height())
      return Status::InvalidArgument;

    const size_t rowBytes = static_cast<size_t>(width) * bytesPerPixel(texture.format());
    const u8 *source = static_cast<const u8 *>(data);
    for (int y = 0; y < height; ++y)
      std::memcpy(texture.row(y), source + static_cast<size_t>(y) * rowBytes, rowBytes);
    return Status::Ok;
  }

  Status createBuffer(const void *data, size_t bytes, u64 *handle) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || bytes == 0)
      return Status::InvalidArgument;

    Resource resource;
    try {
      if (data) {
        const u8 *source = static_cast<const u8 *>(data);
        resource.bytes.assign(source, source + bytes);
      } else {
        resource.bytes.assign(bytes, 0);
      }
      const u64 id = nextHandle_++;
      if (!resources_.emplace(id, std::move(resource)).second)
        return Status::RuntimeError;
      *handle = id;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    return Status::Ok;
  }

  Status updateBuffer(u64 handle, const void *data, size_t bytes) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!data || bytes == 0)
      return Status::InvalidArgument;
    Resource *resource = find(handle);
    if (!resource || resource->type != Resource::Type::Buffer || bytes > resource->bytes.size())
      return Status::InvalidArgument;

    std::memcpy(resource->bytes.data(), data, bytes);
    return Status::Ok;
  }

  Status destroyResource(u64 handle) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    Resource *resource = find(handle);
    if (!resource)
      return Status::InvalidArgument;
    if (state_.texture == handle) {
      rasterizer_->setTexture(nullptr);
      state_.texture = 0;
    }
    resources_.erase(handle);
    return Status::Ok;
  }

  Status saveState(BackendState *state) const override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!state)
      return Status::InvalidArgument;
    *state = state_;
    return Status::Ok;
  }

  Status restoreState(const BackendState &state) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;

    if (state.texture != 0) {
      Resource *resource = find(state.texture);
      if (!resource || resource->type != Resource::Type::Texture)
        return Status::InvalidArgument;
    }
    state_ = state;
    applyStateTo(*rasterizer_, state_);
    return Status::Ok;
  }

  Status clear(const Color &color, float depth) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    rasterizer_->clear(color, depth);
    return Status::Ok;
  }

  Status draw(BackendPrimitive primitive, const BackendVertex *vertices, size_t count,
              u64 vertexBuffer = 0, const u32 *indices = nullptr,
              size_t indexCount = 0) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    return drawTo(*rasterizer_, primitive, vertices, count, vertexBuffer, indices, indexCount);
  }

  Status createRenderTarget(const BackendRenderTargetDesc &desc, u64 *handle) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || !validRenderTargetDimensions(desc.width, desc.height, desc.format))
      return Status::InvalidArgument;
    try {
      auto target = std::make_unique<SoftwareRenderTarget>();
      if (!target->surface.create(desc.width, desc.height, desc.format))
        return Status::OutOfMemory;
      target->rasterizer = std::make_unique<Rasterizer>(target->surface);
      const u64 id = nextHandle_++;
      if (!renderTargets_.emplace(id, std::move(target)).second)
        return Status::RuntimeError;
      *handle = id;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      return Status::InvalidArgument;
    }
    return Status::Ok;
  }

  Status destroyRenderTarget(u64 target) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (target == 0 || renderTargets_.erase(target) == 0)
      return Status::InvalidArgument;
    return Status::Ok;
  }

  Status clearRenderTarget(u64 target, const Color &color, float depth) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (target == 0)
      return clear(color, depth);
    auto it = renderTargets_.find(target);
    if (it == renderTargets_.end())
      return Status::InvalidArgument;
    applyStateTo(*it->second->rasterizer, state_);
    it->second->rasterizer->clear(color, depth);
    return Status::Ok;
  }

  Status drawRenderTarget(u64 target, BackendPrimitive primitive,
                          const BackendVertex *vertices, size_t count, u64 vertexBuffer,
                          const u32 *indices, size_t indexCount) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (target == 0)
      return draw(primitive, vertices, count, vertexBuffer, indices, indexCount);
    auto it = renderTargets_.find(target);
    if (it == renderTargets_.end())
      return Status::InvalidArgument;
    return drawTo(*it->second->rasterizer, primitive, vertices, count, vertexBuffer, indices,
                  indexCount);
  }

  Status drawRenderTargets(const u64 *targets, size_t targetCount,
                           BackendPrimitive primitive, const BackendVertex *vertices,
                           size_t count, u64 vertexBuffer, const u32 *indices,
                           size_t indexCount) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!targets || targetCount == 0)
      return Status::InvalidArgument;
    if (targetCount != 1)
      return Status::Unsupported;
    return drawRenderTarget(targets[0], primitive, vertices, count, vertexBuffer, indices,
                            indexCount);
  }

  Surface *renderTargetSurface(u64 target) override {
    if (!initialized_)
      return nullptr;
    if (target == 0)
      return &back_;
    auto it = renderTargets_.find(target);
    return it == renderTargets_.end() ? nullptr : &it->second->surface;
  }

  Status resizeRenderTarget(u64 target, const BackendRenderTargetDesc &desc) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (target == 0 || !validRenderTargetDimensions(desc.width, desc.height, desc.format))
      return Status::InvalidArgument;
    auto it = renderTargets_.find(target);
    if (it == renderTargets_.end())
      return Status::InvalidArgument;
    Surface next;
    try {
      if (!next.create(desc.width, desc.height, desc.format))
        return Status::OutOfMemory;
      it->second->surface = std::move(next);
      it->second->rasterizer->resize();
      applyStateTo(*it->second->rasterizer, state_);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      return Status::InvalidArgument;
    }
    return Status::Ok;
  }

  Status presentRenderTarget(u64 target) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    auto it = renderTargets_.find(target);
    if (target == 0 || it == renderTargets_.end())
      return target == 0 ? present() : Status::InvalidArgument;
    Surface &source = it->second->surface;
    if (front_.width() != source.width() || front_.height() != source.height() ||
        front_.format() != source.format()) {
      Surface next;
      try {
        if (!next.create(source.width(), source.height(), source.format()))
          return Status::OutOfMemory;
      } catch (const std::bad_alloc &) {
        return Status::OutOfMemory;
      }
      front_ = std::move(next);
    }
    // Keep the target Surface object at a stable address for resource views and
    // Rasterizer references, while exchanging its pixels with the presented
    // front buffer. The next frame therefore renders to the previous front.
    std::swap(front_, source);
    it->second->rasterizer->resize();
    applyStateTo(*it->second->rasterizer, state_);
    return presentNative(front_);
  }

  Status present() override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    std::swap(back_, front_);
    rasterizer_->resize();
    status = restoreState(state_);
    return status == Status::Ok ? presentNative(front_) : status;
  }

  Surface *frontSurface() override { return initialized_ ? &front_ : nullptr; }

  Status resize(int width, int height) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!validRenderTargetDimensions(width, height, back_.format()))
      return Status::InvalidArgument;
    if (width == back_.width() && height == back_.height())
      return Status::Ok;

    Surface nextBack;
    Surface nextFront;
    try {
      if (!nextBack.create(width, height, back_.format()) ||
          !nextFront.create(width, height, front_.format()))
        return Status::InvalidArgument;
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      return Status::InvalidArgument;
    }

    const int oldWidth = back_.width();
    const int oldHeight = back_.height();
    const BackendState oldState = state_;
    BackendState nextState = state_;
    if (isFullSurfaceRect(state_.viewport, oldWidth, oldHeight))
      nextState.viewport = {0, 0, width, height};
    if (isFullSurfaceRect(state_.scissor, oldWidth, oldHeight))
      nextState.scissor = {0, 0, width, height};

    // Keep the Surface objects themselves at stable addresses: Rasterizer holds
    // a reference to back_, so replacing its contents is safe but replacing the
    // object would leave that reference dangling.
    Surface previousBack = std::move(back_);
    Surface previousFront = std::move(front_);
    back_ = std::move(nextBack);
    front_ = std::move(nextFront);

    auto rollback = [&]() {
      back_ = std::move(previousBack);
      front_ = std::move(previousFront);
      state_ = oldState;
      try {
        rasterizer_->resize();
        if (restoreState(oldState) != Status::Ok)
          initialized_ = false;
      } catch (...) {
        initialized_ = false;
      }
    };

    try {
      rasterizer_->resize();
      status = restoreState(nextState);
      if (status != Status::Ok) {
        rollback();
        return status;
      }
    } catch (const std::bad_alloc &) {
      rollback();
      return Status::OutOfMemory;
    } catch (const std::length_error &) {
      rollback();
      return Status::InvalidArgument;
    }
    return Status::Ok;
  }

  Status readback(const BackendReadbackDesc &request) const override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!request.destination)
      return Status::InvalidArgument;
    if (request.format == PixelFormat::PAL8)
      return Status::Unsupported;

    const size_t bpp = bytesPerPixel(request.format);
    if (bpp == 0)
      return Status::InvalidArgument;
    const Rect &rect = request.rect;
    if (rect.left < 0 || rect.top < 0 || rect.right <= rect.left ||
        rect.bottom <= rect.top || rect.right > front_.width() ||
        rect.bottom > front_.height())
      return Status::InvalidArgument;

    const size_t width = static_cast<size_t>(rect.right - rect.left);
    const size_t height = static_cast<size_t>(rect.bottom - rect.top);
    const size_t maxSize = std::numeric_limits<size_t>::max();
    if (width > maxSize / bpp)
      return Status::InvalidArgument;
    const size_t rowBytes = width * bpp;
    if (rowBytes == 0 || height > maxSize / rowBytes)
      return Status::InvalidArgument;
    const size_t requiredBytes = rowBytes * height;
    if (request.destinationSize < requiredBytes)
      return Status::InvalidArgument;

    u8 *destination = static_cast<u8 *>(request.destination);
    for (int y = rect.top; y < rect.bottom; ++y) {
      u8 *row = destination + static_cast<size_t>(y - rect.top) * rowBytes;
      for (int x = rect.left; x < rect.right; ++x) {
        const size_t column = static_cast<size_t>(x - rect.left);
        storeReadbackPixel(row + column * bpp, request.format, front_.get(x, y));
      }
    }
    return Status::Ok;
  }

private:
  void applyStateTo(Rasterizer &rasterizer, const BackendState &state) {
    const Surface *texture = nullptr;
    if (state.texture != 0) {
      auto it = resources_.find(state.texture);
      if (it != resources_.end() && it->second.type == Resource::Type::Texture)
        texture = &it->second.texture;
    }
    rasterizer.setTransform(TransformState::World, state.world);
    rasterizer.setTransform(TransformState::View, state.view);
    rasterizer.setTransform(TransformState::Projection, state.projection);
    rasterizer.setViewport(state.viewport);
    rasterizer.setScissor(state.scissor);
    rasterizer.setCullMode(state.cull);
    rasterizer.setBlendMode(state.blend);
    rasterizer.setTextureFilter(state.filter);
    rasterizer.setWrapMode(state.wrap);
    rasterizer.setDepthTest(state.depthTest);
    rasterizer.setDepthWrite(state.depthWrite);
    rasterizer.setAlphaTest(state.alphaTest);
    rasterizer.setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
    rasterizer.setMaterial(state.material);
    rasterizer.setAmbientLight(state.ambient);
    for (size_t i = 0; i < state.lights.size(); ++i) {
      if (state.lightEnabled[i])
        rasterizer.setLight(static_cast<int>(i), state.lights[i]);
      else
        rasterizer.disableLight(static_cast<int>(i));
    }
    rasterizer.setTexture(texture);
  }

  Status drawTo(Rasterizer &target, BackendPrimitive primitive, const BackendVertex *vertices,
                size_t count, u64 vertexBuffer, const u32 *indices, size_t indexCount) {
    if (count == 0 || (indices != nullptr && indexCount == 0) ||
        (indices == nullptr && indexCount != 0))
      return Status::InvalidArgument;
    const u8 *raw = nullptr;
    if (vertexBuffer != 0) {
      Resource *resource = find(vertexBuffer);
      if (!resource || resource->type != Resource::Type::Buffer ||
          count > resource->bytes.size() / sizeof(BackendVertex))
        return Status::InvalidArgument;
      raw = resource->bytes.data();
    } else if (!vertices) {
      return Status::InvalidArgument;
    }
    std::vector<Vertex> converted;
    bool validIndex = true;
    try {
      const size_t total = indices ? indexCount : count;
      converted.reserve(total);
      auto append = [&](size_t index) {
        if (index >= count) {
          validIndex = false;
          return;
        }
        BackendVertex vertex{};
        if (raw)
          std::memcpy(&vertex, raw + index * sizeof(BackendVertex), sizeof(vertex));
        else
          vertex = vertices[index];
        converted.push_back({vertex.position, vertex.normal, vertex.diffuse, vertex.u, vertex.v});
      };
      for (size_t i = 0; i < total; ++i)
        append(indices ? indices[i] : i);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    if (!validIndex)
      return Status::InvalidArgument;
    applyStateTo(target, state_);
    switch (primitive) {
    case BackendPrimitive::PointList: target.drawPoints(converted.data(), converted.size()); break;
    case BackendPrimitive::LineList: target.drawLines(converted.data(), converted.size()); break;
    case BackendPrimitive::TriangleList: target.drawTriangles(converted.data(), converted.size()); break;
    case BackendPrimitive::TriangleStrip:
      for (size_t i = 0; i + 2 < converted.size(); ++i) {
        if ((i & 1) == 0)
          target.drawTriangle(converted[i], converted[i + 1], converted[i + 2]);
        else
          target.drawTriangle(converted[i + 1], converted[i], converted[i + 2]);
      }
      break;
    case BackendPrimitive::TriangleFan:
      for (size_t i = 1; i + 1 < converted.size(); ++i)
        target.drawTriangle(converted[0], converted[i], converted[i + 1]);
      break;
    default:
      return Status::InvalidArgument;
    }
    target.flush();
    return Status::Ok;
  }

  Status presentNative(const Surface &surface) {
    if (window_.nativeWindowHandle == 0)
      return Status::Ok;
#ifdef _WIN32
    HWND hwnd = reinterpret_cast<HWND>(window_.nativeWindowHandle);
    if (!hwnd || !IsWindow(hwnd))
      return Status::NoDevice;
    RECT client{};
    if (!GetClientRect(hwnd, &client))
      return Status::RuntimeError;
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0)
      return Status::Ok;
    HDC dc = GetDC(hwnd);
    if (!dc)
      return Status::NoDevice;
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = surface.width();
    bitmap.bmiHeader.biHeight = -surface.height();
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    const int copied = StretchDIBits(dc, 0, 0, width, height, 0, 0, surface.width(),
                                     surface.height(), surface.pixels(), &bitmap,
                                     DIB_RGB_COLORS, SRCCOPY);
    const BOOL flushed = GdiFlush();
    ReleaseDC(hwnd, dc);
    return copied == GDI_ERROR || !flushed ? Status::RuntimeError : Status::Ok;
#else
    (void)surface;
    return Status::Unsupported;
#endif
  }

  Resource *find(u64 handle) {
    auto it = resources_.find(handle);
    return it == resources_.end() ? nullptr : &it->second;
  }

  Status ready() const { return initialized_ ? Status::Ok : Status::RuntimeError; }

  bool initialized_ = false;
  Surface back_;
  Surface front_;
  std::unique_ptr<Rasterizer> rasterizer_;
  BackendState state_;
  std::map<u64, Resource> resources_;
  std::map<u64, std::unique_ptr<SoftwareRenderTarget>> renderTargets_;
  BackendWindowDesc window_{};
  BackendPresentationConfig presentation_{};
  u64 nextHandle_ = 1;
};

} // namespace

std::unique_ptr<Backend> createSoftwareBackend() { return std::make_unique<SoftwareBackend>(); }

} // namespace ov
