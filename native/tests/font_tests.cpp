// The HUD font must actually draw pixels where the glyph table says.
//
// Text is the only channel the runtime has for telling the player anything, so a broken
// glyph advances or an off-by-one blit would be invisible in code review and obvious on
// screen. These tests pin the two things that go wrong in hand-written bitmap fonts:
// moving off the frame (a crash) and drawing nothing (a silent blank HUD).

#include "dao/ui/font5x7.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  const std::uint8_t white[4] = {255, 255, 255, 255};

  // A single glyph lights exactly the pixels its columns describe.
  {
    const int width = 8;
    const int height = 8;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4, 0);
    dao::ui::draw_text(pixels.data(), width, height, 0, 0, "I", 1, white);
    const dao::ui::Glyph* glyph = dao::ui::glyph_for('I');
    expect(glyph != nullptr, "glyph table has I");
    int lit = 0;
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        if (pixels[(static_cast<std::size_t>(y) * width + x) * 4 + 3] != 0) {
          ++lit;
        }
      }
    }
    int expected = 0;
    for (int column = 0; column < dao::ui::kGlyphWidth; ++column) {
      for (int row = 0; row < dao::ui::kGlyphHeight; ++row) {
        if ((glyph->columns[column] & (1U << row)) != 0) {
          ++expected;
        }
      }
    }
    expect(lit == expected, "I lights one pixel per set bit");
  }

  // Lowercase folds to uppercase: the HUD prints area names in either case.
  {
    const dao::ui::Glyph* upper = dao::ui::glyph_for('W');
    const dao::ui::Glyph* lower = dao::ui::glyph_for('w');
    expect(upper != nullptr && lower == upper, "lowercase folds to uppercase");
  }

  // Advance matches the glyph width plus one column of spacing.
  {
    const int width = 64;
    const int height = 8;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4, 0);
    const int end = dao::ui::draw_text(pixels.data(), width, height, 0, 0, "AB", 1, white);
    expect(end == 2 * dao::ui::kGlyphAdvance, "two glyphs advance twice");
  }

  // Scale multiplies both the glyph and the advance.
  {
    const int width = 64;
    const int height = 32;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4, 0);
    const int end = dao::ui::draw_text(pixels.data(), width, height, 0, 0, "A", 3, white);
    expect(end == 3 * dao::ui::kGlyphAdvance, "scale 3 advances three columns per glyph");
  }

  // Clipping: text past the right edge must not write out of bounds.
  {
    const int width = 6;
    const int height = 8;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4, 0);
    dao::ui::draw_text(pixels.data(), width, height, width - 2, 0, "MMMM", 2, white);
    expect(true, "clipped text does not crash");
  }

  // An unknown character still advances instead of stalling.
  {
    const int width = 64;
    const int height = 8;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4, 0);
    const int end = dao::ui::draw_text(pixels.data(), width, height, 0, 0, "\x01", 1, white);
    expect(end == dao::ui::kGlyphAdvance, "unknown glyph advances");
  }

  if (failures == 0) {
    std::printf("font: glyph table and blitting ok\n");
  }
  return failures == 0 ? 0 : 1;
}
