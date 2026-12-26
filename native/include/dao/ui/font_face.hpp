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
  int advance = 0;    ///< pen movement
  int bearing_x = 0;  ///< offset from the pen to the ink
  int bearing_y = 0;  ///< offset from the baseline up to the ink (positive is up)
};

/// Decodes one UTF-8 scalar from ``text`` at ``index`` and advances the index.
/// Malformed sequences yield U+FFFD; ASCII bytes decode unchanged.
inline std::uint32_t next_utf8_codepoint(std::string_view text, std::size_t& index) {
  if (index >= text.size()) {
    return 0;
  }
  const auto lead = static_cast<unsigned char>(text[index]);
  if (lead < 0x80) {
    ++index;
    return lead;
  }
  const auto continuation = [&](std::size_t offset) -> int {
    if (index + offset >= text.size()) {
      return -1;
    }
    const auto byte = static_cast<unsigned char>(text[index + offset]);
    return (byte >= 0x80 && byte <= 0xBF) ? static_cast<int>(byte & 0x3F) : -1;
  };
  if ((lead & 0xE0) == 0xC0) {
    const int c1 = continuation(1);
    if (c1 >= 0) {
      index += 2;
      return ((lead & 0x1F) << 6) | static_cast<std::uint32_t>(c1);
    }
  } else if ((lead & 0xF0) == 0xE0) {
    const int c1 = continuation(1);
    const int c2 = continuation(2);
    if (c1 >= 0 && c2 >= 0) {
      index += 3;
      return ((lead & 0x0F) << 12) | (static_cast<std::uint32_t>(c1) << 6) |
             static_cast<std::uint32_t>(c2);
    }
  } else if ((lead & 0xF8) == 0xF0) {
    const int c1 = continuation(1);
    const int c2 = continuation(2);
    const int c3 = continuation(3);
    if (c1 >= 0 && c2 >= 0 && c3 >= 0) {
      index += 4;
      return ((lead & 0x07) << 18) | (static_cast<std::uint32_t>(c1) << 12) |
             (static_cast<std::uint32_t>(c2) << 6) | static_cast<std::uint32_t>(c3);
    }
  }
  ++index;
  return 0xFFFD;
}

class FontFace {
 public:
  FontFace();
  ~FontFace();
  FontFace(FontFace&&) noexcept;
  FontFace& operator=(FontFace&&) noexcept;
  FontFace(const FontFace&) = delete;
  FontFace& operator=(const FontFace&) = delete;

  /// Rasterises ASCII 32..126 plus Latin-1, Latin Extended-A/B, Greek,
  /// Cyrillic and common punctuation/Euro at ``pixel_height``. Codepoints the
  /// face does not contain fall back to `?`. Returns null when the face cannot
  /// be loaded (missing file, or a build without FreeType).
  static std::unique_ptr<FontFace> load(const std::string& path, int pixel_height);

  /// Same, from an in-memory TrueType/OpenType payload (the install's gui.erf fonts).
  static std::unique_ptr<FontFace> load_bytes(std::span<const std::byte> data, int pixel_height);

  /// First readable font among the usual system locations; null when there is none.
  static std::unique_ptr<FontFace> load_default(int pixel_height);

  [[nodiscard]] bool valid() const;
  [[nodiscard]] int pixel_height() const;
  [[nodiscard]] int line_height() const;
  [[nodiscard]] int ascent() const;
  [[nodiscard]] int advance(std::uint32_t codepoint) const;
  [[nodiscard]] int text_width(std::string_view text) const;
  [[nodiscard]] const render::Texture& atlas() const;
  [[nodiscard]] const GlyphMetric& glyph(std::uint32_t codepoint) const;

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
