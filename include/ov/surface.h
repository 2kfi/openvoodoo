#pragma once

#include "types.h"
#include <memory>
#include <vector>

namespace ov {

enum class PixelFormat { PAL8, L8, RGB555, RGB565, RGB888, ARGB8888 };

struct Palette {
  Color entries[256] = {};
};

struct BlitFlags {
  bool sourceColorKey = false;
  bool destColorKey = false;
  bool stretch = false;
  bool alphaBlend = false;
  u32 colorKey = 0;
  u8 globalAlpha = 255;
};

class Surface {
public:
  Surface() = default;
  Surface(int width, int height, PixelFormat format);

  bool create(int width, int height, PixelFormat format);
  bool valid() const { return width_ > 0 && height_ > 0 && !pixels_.empty(); }

  int width() const { return width_; }
  int height() const { return height_; }
  size_t pitch() const { return pitch_; }
  PixelFormat format() const { return format_; }
  u8 *pixels() { return pixels_.data(); }
  const u8 *pixels() const { return pixels_.data(); }
  u8 *row(int y) { return pixels_.data() + static_cast<size_t>(y) * pitch_; }
  const u8 *row(int y) const { return pixels_.data() + static_cast<size_t>(y) * pitch_; }

  Color get(int x, int y) const;
  void set(int x, int y, const Color &c, bool blend = false);
  u32 raw(int x, int y) const;

  void clear(const Color &c);
  void fill(const Rect &r, const Color &c);
  bool blit(const Surface &src, const Rect &srcRect, const Rect &dstRect, const BlitFlags &flags = {});

  std::shared_ptr<Palette> palette;

private:
  int width_ = 0;
  int height_ = 0;
  size_t pitch_ = 0;
  PixelFormat format_ = PixelFormat::ARGB8888;
  std::vector<u8> pixels_;
};

u32 mapColor(PixelFormat format, const Color &c);
Color unmapColor(PixelFormat format, u32 raw, const Palette *palette);
size_t bytesPerPixel(PixelFormat format);

} // namespace ov
