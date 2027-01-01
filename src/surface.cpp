#include "ov/surface.h"
#include <algorithm>
#include <cmath>

namespace ov {

size_t bytesPerPixel(PixelFormat format) {
  switch (format) {
  case PixelFormat::PAL8:
  case PixelFormat::L8:
    return 1;
  case PixelFormat::RGB555:
  case PixelFormat::RGB565:
    return 2;
  case PixelFormat::RGB888:
    return 3;
  case PixelFormat::ARGB8888:
    return 4;
  }
  return 0;
}

u32 mapColor(PixelFormat format, const Color &c) {
  switch (format) {
  case PixelFormat::RGB555:
    return (static_cast<u32>(c.r >> 3) << 10) | (static_cast<u32>(c.g >> 3) << 5) | (c.b >> 3);
  case PixelFormat::RGB565:
    return (static_cast<u32>(c.r >> 3) << 11) | (static_cast<u32>(c.g >> 2) << 5) | (c.b >> 3);
  case PixelFormat::RGB888:
    return (static_cast<u32>(c.r) << 16) | (static_cast<u32>(c.g) << 8) | c.b;
  case PixelFormat::ARGB8888:
    return packColor(c);
  case PixelFormat::L8:
    return (static_cast<u32>(c.r) * 54 + static_cast<u32>(c.g) * 183 + static_cast<u32>(c.b) * 19) / 256;
  case PixelFormat::PAL8:
    return 0;
  }
  return 0;
}

Color unmapColor(PixelFormat format, u32 raw, const Palette *palette) {
  switch (format) {
  case PixelFormat::RGB555:
    return {static_cast<u8>(((raw >> 10) & 31) * 255 / 31),
            static_cast<u8>(((raw >> 5) & 31) * 255 / 31),
            static_cast<u8>((raw & 31) * 255 / 31), 255};
  case PixelFormat::RGB565:
    return {static_cast<u8>(((raw >> 11) & 31) * 255 / 31),
            static_cast<u8>(((raw >> 5) & 63) * 255 / 63),
            static_cast<u8>((raw & 31) * 255 / 31), 255};
  case PixelFormat::RGB888:
    return {static_cast<u8>(raw >> 16), static_cast<u8>(raw >> 8), static_cast<u8>(raw), 255};
  case PixelFormat::ARGB8888:
    return makeColor(raw);
  case PixelFormat::L8: {
    auto l = static_cast<u8>(raw);
    return {l, l, l, 255};
  }
  case PixelFormat::PAL8:
    if (palette && raw < 256)
      return palette->entries[raw];
    return {0, 0, 0, 255};
  }
  return {0, 0, 0, 255};
}

Surface::Surface(int width, int height, PixelFormat format) { create(width, height, format); }

bool Surface::create(int width, int height, PixelFormat format) {
  const size_t bpp = bytesPerPixel(format);
  if (width <= 0 || height <= 0 || bpp == 0)
    return false;
  width_ = width;
  height_ = height;
  format_ = format;
  pitch_ = static_cast<size_t>(width) * bpp;
  pixels_.assign(pitch_ * static_cast<size_t>(height), 0);
  if (format == PixelFormat::PAL8 && !palette)
    palette = std::make_shared<Palette>();
  return true;
}

u32 Surface::raw(int x, int y) const {
  if (!valid() || x < 0 || y < 0 || x >= width_ || y >= height_)
    return 0;
  const u8 *p = row(y) + static_cast<size_t>(x) * bytesPerPixel(format_);
  switch (format_) {
  case PixelFormat::PAL8:
  case PixelFormat::L8:
    return *p;
  case PixelFormat::RGB555:
  case PixelFormat::RGB565:
    return static_cast<u32>(p[0] | (p[1] << 8));
  case PixelFormat::RGB888:
    return (static_cast<u32>(p[0]) << 16) | (static_cast<u32>(p[1]) << 8) | p[2];
  case PixelFormat::ARGB8888:
    return (static_cast<u32>(p[3]) << 24) | (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[1]) << 8) | p[0];
  }
  return 0;
}

Color Surface::get(int x, int y) const {
  return unmapColor(format_, raw(x, y), palette.get());
}

void Surface::set(int x, int y, const Color &c, bool blend) {
  if (!valid() || x < 0 || y < 0 || x >= width_ || y >= height_)
    return;
  Color out = c;
  if (blend && format_ == PixelFormat::ARGB8888 && c.a < 255) {
    const Color dst = get(x, y);
    out.r = static_cast<u8>((c.r * c.a + dst.r * (255 - c.a)) / 255);
    out.g = static_cast<u8>((c.g * c.a + dst.g * (255 - c.a)) / 255);
    out.b = static_cast<u8>((c.b * c.a + dst.b * (255 - c.a)) / 255);
    out.a = static_cast<u8>(c.a + dst.a * (255 - c.a) / 255);
  }
  const u32 value = mapColor(format_, out);
  u8 *p = row(y) + static_cast<size_t>(x) * bytesPerPixel(format_);
  switch (format_) {
  case PixelFormat::PAL8:
  case PixelFormat::L8:
    *p = static_cast<u8>(value);
    break;
  case PixelFormat::RGB555:
  case PixelFormat::RGB565:
    p[0] = static_cast<u8>(value);
    p[1] = static_cast<u8>(value >> 8);
    break;
  case PixelFormat::RGB888:
    p[0] = static_cast<u8>(value >> 16);
    p[1] = static_cast<u8>(value >> 8);
    p[2] = static_cast<u8>(value);
    break;
  case PixelFormat::ARGB8888:
    p[0] = out.b;
    p[1] = out.g;
    p[2] = out.r;
    p[3] = out.a;
    break;
  }
}

void Surface::clear(const Color &c) { fill({0, 0, width_, height_}, c); }

void Surface::fill(const Rect &r, const Color &c) {
  if (!valid())
    return;
  const int x0 = std::max(r.left, 0);
  const int y0 = std::max(r.top, 0);
  const int x1 = std::min(r.right, width_);
  const int y1 = std::min(r.bottom, height_);
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      set(x, y, c);
}

bool Surface::blit(const Surface &src, const Rect &srcRect, const Rect &dstRect, const BlitFlags &flags) {
  if (!valid() || !src.valid() || srcRect.right <= srcRect.left || srcRect.bottom <= srcRect.top)
    return false;
  if (dstRect.right <= dstRect.left || dstRect.bottom <= dstRect.top)
    return false;
  if (!flags.stretch && (dstRect.right - dstRect.left != srcRect.right - srcRect.left ||
                         dstRect.bottom - dstRect.top != srcRect.bottom - srcRect.top))
    return false;

  const int dstW = dstRect.right - dstRect.left;
  const int dstH = dstRect.bottom - dstRect.top;
  const int srcW = srcRect.right - srcRect.left;
  const int srcH = srcRect.bottom - srcRect.top;

  int y0 = 0;
  int y1 = dstH;
  int x0 = 0;
  int x1 = dstW;
  if (!flags.stretch) {
    y0 = std::max(y0, -srcRect.top);
    y0 = std::max(y0, -dstRect.top);
    y1 = std::min(y1, src.height() - srcRect.top);
    y1 = std::min(y1, height_ - dstRect.top);
    x0 = std::max(x0, -srcRect.left);
    x0 = std::max(x0, -dstRect.left);
    x1 = std::min(x1, src.width() - srcRect.left);
    x1 = std::min(x1, width_ - dstRect.left);
  }

  // A fully clipped non-stretch blit is a successful no-op. Check before
  // converting the clipped dimensions to size_t for memcpy.
  if (!flags.stretch && (x0 >= x1 || y0 >= y1))
    return true;

  const bool fastCopy = &src != this && !flags.stretch && !flags.sourceColorKey &&
                        !flags.destColorKey && !flags.alphaBlend && src.format() == format_;
  if (fastCopy) {
    const size_t rowBytes = static_cast<size_t>(x1 - x0) * bytesPerPixel(format_);
    for (int y = y0; y < y1; ++y) {
      const int sy = srcRect.top + y;
      const int dy = dstRect.top + y;
      const std::uint8_t *srcRow = src.row(sy) + static_cast<size_t>(srcRect.left + x0) * bytesPerPixel(format_);
      std::uint8_t *dstRow = row(dy) + static_cast<size_t>(dstRect.left + x0) * bytesPerPixel(format_);
      std::memcpy(dstRow, srcRow, rowBytes);
    }
    return true;
  }

  for (int y = y0; y < y1; ++y) {
    const int sy = srcRect.top + (flags.stretch ? y * srcH / dstH : y);
    if (flags.stretch && (sy < 0 || sy >= src.height()))
      continue;
    const int dy = dstRect.top + y;
    if (flags.stretch && (dy < 0 || dy >= height_))
      continue;
    for (int x = x0; x < x1; ++x) {
      const int sx = srcRect.left + (flags.stretch ? x * srcW / dstW : x);
      if (flags.stretch && (sx < 0 || sx >= src.width()))
        continue;
      const int dx = dstRect.left + x;
      if (flags.stretch && (dx < 0 || dx >= width_))
        continue;
      const u32 srcPixel = src.raw(sx, sy);
      if (flags.sourceColorKey && srcPixel == flags.colorKey)
        continue;
      if (flags.destColorKey && raw(dx, dy) != flags.colorKey)
        continue;
      Color c = src.get(sx, sy);
      if (flags.alphaBlend && flags.globalAlpha < 255)
        c.a = static_cast<u8>(c.a * flags.globalAlpha / 255);
      set(dx, dy, c, flags.alphaBlend);
    }
  }
  return true;
}

} // namespace ov
