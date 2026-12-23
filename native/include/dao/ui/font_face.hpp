#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "dao/render/render.hpp"

namespace dao::ui {

// A real typeface for the on-screen text.
//
// The 5x7 bitmap font is fine for debug labels but unreadable at 1080p: scaling pixels makes
// blocks, not letters. When FreeType is available this rasterises a TrueType face once into
// an atlas at the size the frame actually needs, and the HUD draws those glyphs instead.
// Builds without FreeType, or without a font file, keep the bitmap font.

struct GlyphMetric {
  int x = 0;  ///< atlas rect
  int y = 0;
  int width = 0;
  int height = 0;
  int advance = 0;   ///< pen movement
  int bearing_x = 0; ///< offset from the pen to the ink
  int bearing_y = 0; ///< offset from the baseline up to the ink (positive is up)
};

class FontFace {
 public:
  FontFace();
  ~FontFace();
  FontFace(FontFace&&) noexcept;
  FontFace& operator=(FontFace&&) noexcept;
  FontFace(const FontFace&) = delete;
  FontFace& operator=(const FontFace&) = delete;

  /// Rasterises ASCII 32..126 at ``pixel_height``. Returns null when the face cannot be
  /// loaded (missing file, or a build without FreeType).
  static std::unique_ptr<FontFace> load(const std::string& path, int pixel_height);

  /// Same, from an in-memory TrueType/OpenType payload (the install's gui.erf fonts).
  static std::unique_ptr<FontFace> load_bytes(std::span<const std::byte> data,
                                              int pixel_height);

  /// First readable font among the usual system locations; null when there is none.
  static std::unique_ptr<FontFace> load_default(int pixel_height);

  [[nodiscard]] bool valid() const;
  [[nodiscard]] int pixel_height() const;
  [[nodiscard]] int line_height() const;
  [[nodiscard]] int ascent() const;
  [[nodiscard]] int advance(char character) const;
  [[nodiscard]] int text_width(std::string_view text) const;
  [[nodiscard]] const render::Texture& atlas() const;
  [[nodiscard]] const GlyphMetric& glyph(char character) const;

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
