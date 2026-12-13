#pragma once

#include <cstdint>
#include <string_view>

namespace dao::ui {

// A 5x7 bitmap font, authored for the runtime: the engine's own glyphs live inside the
// Scaleform movies, which this port cannot execute yet, so the HUD needs letters of its
// own. Each glyph is five columns of seven rows, bit 0 = top row.
inline constexpr int kGlyphWidth = 5;
inline constexpr int kGlyphHeight = 7;
inline constexpr int kGlyphAdvance = 6;  // five columns plus one of spacing

struct Glyph {
  char code;
  std::uint8_t columns[kGlyphWidth];
};

inline constexpr Glyph kGlyphs[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
    {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
    {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
    {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
    {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
    {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
    {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
    {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}},
    {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
    {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
    {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
    {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}},
    {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
    {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
    {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
    {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
    {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
    {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}},
    {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
    {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
    {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
    {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
    {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
    {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}},
    {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
    {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}},
    {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
    {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
    {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
    {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
    {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
    {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
    {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
    {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
    {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
    {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
    {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
    {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
    {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
    {',', {0x00, 0x50, 0x30, 0x00, 0x00}},
    {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
    {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
    {'_', {0x40, 0x40, 0x40, 0x40, 0x40}},
    {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    {'(', {0x00, 0x1C, 0x22, 0x41, 0x00}},
    {')', {0x00, 0x41, 0x22, 0x1C, 0x00}},
    {'%', {0x23, 0x13, 0x08, 0x64, 0x62}},
    {'=', {0x14, 0x14, 0x14, 0x14, 0x14}},
    {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
    {'?', {0x02, 0x01, 0x51, 0x09, 0x06}},
    {'\'', {0x00, 0x07, 0x00, 0x00, 0x00}},
};

inline const Glyph* glyph_for(char code) {
  if (code >= 'a' && code <= 'z') {
    code = static_cast<char>(code - 'a' + 'A');
  }
  for (const auto& glyph : kGlyphs) {
    if (glyph.code == code) {
      return &glyph;
    }
  }
  return nullptr;
}

/// Blit text into an RGBA8 image. Returns the x after the last glyph.
inline int draw_text(std::uint8_t* pixels, int width, int height, int x, int y,
                     std::string_view text, int scale, const std::uint8_t colour[4]) {
  const int right = width;
  const int bottom = height;
  int cursor = x;
  for (const char code : text) {
    if (code == '\n') {
      cursor = x;
      y += (kGlyphHeight + 2) * scale;
      continue;
    }
    const Glyph* glyph = glyph_for(code);
    if (glyph == nullptr) {
      cursor += kGlyphAdvance * scale;
      continue;
    }
    for (int column = 0; column < kGlyphWidth; ++column) {
      const std::uint8_t bits = glyph->columns[column];
      for (int row = 0; row < kGlyphHeight; ++row) {
        if ((bits & (1U << row)) == 0) {
          continue;
        }
        for (int dy = 0; dy < scale; ++dy) {
          for (int dx = 0; dx < scale; ++dx) {
            const int px = cursor + column * scale + dx;
            const int py = y + row * scale + dy;
            if (px < 0 || py < 0 || px >= right || py >= bottom) {
              continue;
            }
            std::uint8_t* target = pixels + (static_cast<std::size_t>(py) * width + px) * 4;
            target[0] = colour[0];
            target[1] = colour[1];
            target[2] = colour[2];
            target[3] = colour[3];
          }
        }
      }
    }
    cursor += kGlyphAdvance * scale;
  }
  return cursor;
}

/// Same, but blended over the image so the HUD stays readable over bright ground.
inline int draw_text_blended(std::uint8_t* pixels, int width, int height, int x, int y,
                             std::string_view text, int scale, const std::uint8_t colour[4]) {
  int cursor = x;
  for (const char code : text) {
    if (code == '\n') {
      cursor = x;
      y += (kGlyphHeight + 2) * scale;
      continue;
    }
    const Glyph* glyph = glyph_for(code);
    if (glyph == nullptr) {
      cursor += kGlyphAdvance * scale;
      continue;
    }
    for (int column = 0; column < kGlyphWidth; ++column) {
      const std::uint8_t bits = glyph->columns[column];
      for (int row = 0; row < kGlyphHeight; ++row) {
        if ((bits & (1U << row)) == 0) {
          continue;
        }
        for (int dy = 0; dy < scale; ++dy) {
          for (int dx = 0; dx < scale; ++dx) {
            const int px = cursor + column * scale + dx;
            const int py = y + row * scale + dy;
            if (px < 0 || py < 0 || px >= width || py >= height) {
              continue;
            }
            std::uint8_t* target = pixels + (static_cast<std::size_t>(py) * width + px) * 4;
            const int alpha = colour[3];
            for (int channel = 0; channel < 3; ++channel) {
              target[channel] = static_cast<std::uint8_t>(
                  (colour[channel] * alpha + target[channel] * (255 - alpha)) / 255);
            }
            target[3] = 255;
          }
        }
      }
    }
    cursor += kGlyphAdvance * scale;
  }
  return cursor;
}

}  // namespace dao::ui
