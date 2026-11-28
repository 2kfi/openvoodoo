#include "ov/backend.h"
#include <cstring>
#include <map>
#include <new>
#include <utility>
#include <vector>

namespace ov {
namespace {

struct Resource {
  enum class Type { Texture, Buffer };

  Type type = Type::Buffer;
  Surface texture;
  std::vector<u8> bytes;
};

class SoftwareBackend final : public Backend {
public:
  BackendKind kind() const override { return BackendKind::Software; }

  Status initialize(const BackendDesc &desc) override {
    if (desc.width <= 0 || desc.height <= 0 || bytesPerPixel(desc.format) == 0)
      return Status::InvalidArgument;

    try {
      Surface back(desc.width, desc.height, desc.format);
      Surface front(desc.width, desc.height, desc.format);
      back_ = std::move(back);
      front_ = std::move(front);
      rasterizer_ = std::make_unique<Rasterizer>(back_);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }

    resources_.clear();
    initialized_ = true;
    state_ = BackendState{};
    state_.viewport = {0, 0, desc.width, desc.height};
    state_.scissor = state_.viewport;
    return restoreState(state_);
  }

  bool available() const override { return true; }
  const char *unavailableReason() const override { return nullptr; }

  Status createTexture(int width, int height, PixelFormat format, const void *data,
                       u64 *handle) override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    if (!handle || width <= 0 || height <= 0 || bytesPerPixel(format) == 0)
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

    const Surface *texture = nullptr;
    if (state.texture != 0) {
      Resource *resource = find(state.texture);
      if (!resource || resource->type != Resource::Type::Texture)
        return Status::InvalidArgument;
      texture = &resource->texture;
    }

    rasterizer_->setTransform(TransformState::World, state.world);
    rasterizer_->setTransform(TransformState::View, state.view);
    rasterizer_->setTransform(TransformState::Projection, state.projection);
    rasterizer_->setViewport(state.viewport);
    rasterizer_->setScissor(state.scissor);
    rasterizer_->setCullMode(state.cull);
    rasterizer_->setBlendMode(state.blend);
    rasterizer_->setTextureFilter(state.filter);
    rasterizer_->setWrapMode(state.wrap);
    rasterizer_->setDepthTest(state.depthTest);
    rasterizer_->setDepthWrite(state.depthWrite);
    rasterizer_->setAlphaTest(state.alphaTest);
    rasterizer_->setFog(state.fogEnabled, state.fogColor, state.fogStart, state.fogEnd);
    rasterizer_->setMaterial(state.material);
    rasterizer_->setAmbientLight(state.ambient);
    for (size_t i = 0; i < state.lights.size(); ++i) {
      if (state.lightEnabled[i])
        rasterizer_->setLight(static_cast<int>(i), state.lights[i]);
      else
        rasterizer_->disableLight(static_cast<int>(i));
    }
    rasterizer_->setTexture(texture);
    state_ = state;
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
        converted.push_back(
            {vertex.position, vertex.normal, vertex.diffuse, vertex.u, vertex.v});
      };
      for (size_t i = 0; i < total; ++i)
        append(indices ? indices[i] : i);
    } catch (const std::bad_alloc &) {
      return Status::OutOfMemory;
    }
    if (!validIndex)
      return Status::InvalidArgument;

    switch (primitive) {
    case BackendPrimitive::PointList:
      rasterizer_->drawPoints(converted.data(), converted.size());
      break;
    case BackendPrimitive::LineList:
      rasterizer_->drawLines(converted.data(), converted.size());
      break;
    case BackendPrimitive::TriangleList:
      rasterizer_->drawTriangles(converted.data(), converted.size());
      break;
    case BackendPrimitive::TriangleStrip:
      for (size_t i = 0; i + 2 < converted.size(); ++i) {
        if ((i & 1) == 0)
          rasterizer_->drawTriangle(converted[i], converted[i + 1], converted[i + 2]);
        else
          rasterizer_->drawTriangle(converted[i + 1], converted[i], converted[i + 2]);
      }
      break;
    case BackendPrimitive::TriangleFan:
      for (size_t i = 1; i + 1 < converted.size(); ++i)
        rasterizer_->drawTriangle(converted[0], converted[i], converted[i + 1]);
      break;
    default:
      return Status::InvalidArgument;
    }
    rasterizer_->flush();
    return Status::Ok;
  }

  Status present() override {
    Status status = ready();
    if (status != Status::Ok)
      return status;
    std::swap(back_, front_);
    rasterizer_->resize();
    return restoreState(state_);
  }

  Surface *frontSurface() override { return initialized_ ? &front_ : nullptr; }

private:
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
  u64 nextHandle_ = 1;
};

} // namespace

std::unique_ptr<Backend> createSoftwareBackend() { return std::make_unique<SoftwareBackend>(); }

} // namespace ov
