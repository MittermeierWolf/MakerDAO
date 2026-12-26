// Real-typeface text for the runtime's overlays.
//
// FreeType is optional: without it (DAO_HAVE_FREETYPE undefined) this compiles to a stub
// that reports an invalid face, and the callers keep drawing with the bitmap font. That
// keeps the headless builds and the CI tests free of a font dependency.

#include "dao/ui/font_face.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

#if defined(DAO_HAVE_FREETYPE)
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

namespace dao::ui {
namespace {

constexpr std::uint32_t kCodepointSlots = 0x2100;  // covers all selected ranges
constexpr std::uint32_t kReplacementCodepoint = '?';
constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 6> kCodepointRanges = {{
    {0x0020, 0x007E},  // ASCII
    {0x00A0, 0x00FF},  // Latin-1 Supplement
    {0x0100, 0x024F},  // Latin Extended-A/B
    {0x0370, 0x04FF},  // Greek and Cyrillic
    {0x2010, 0x2027},  // dashes, quotes, ellipsis
    {0x20AC, 0x20AC},  // Euro sign
}};

[[nodiscard]] bool selected_codepoint(std::uint32_t codepoint) {
  for (const auto& [first, last] : kCodepointRanges) {
    if (codepoint >= first && codepoint <= last) {
      return true;
    }
  }
  return false;
}

/// Where a system font usually lives. FreeType can parse any TrueType/OpenType file, so this
/// is only a search order, not a format limitation.
const char* const kFontCandidates[] = {
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/TTF/LiberationSans-Regular.ttf",
    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
};

}  // namespace

struct FontFace::Impl {
  render::Texture atlas;
  std::vector<GlyphMetric> glyphs = std::vector<GlyphMetric>(kCodepointSlots);
  int pixel_height = 0;
  int line_height = 0;
  int ascent = 0;
};

FontFace::FontFace() = default;
FontFace::~FontFace() = default;
FontFace::FontFace(FontFace&&) noexcept = default;
FontFace& FontFace::operator=(FontFace&&) noexcept = default;

bool FontFace::valid() const { return impl_ != nullptr; }

int FontFace::pixel_height() const { return impl_ != nullptr ? impl_->pixel_height : 0; }
int FontFace::line_height() const { return impl_ != nullptr ? impl_->line_height : 0; }
int FontFace::ascent() const { return impl_ != nullptr ? impl_->ascent : 0; }

const render::Texture& FontFace::atlas() const {
  static const render::Texture empty;
  return impl_ != nullptr ? impl_->atlas : empty;
}

const GlyphMetric& FontFace::glyph(std::uint32_t codepoint) const {
  static const GlyphMetric blank;
  if (impl_ == nullptr || impl_->glyphs.empty()) {
    return blank;
  }
  if (codepoint >= kCodepointSlots || !selected_codepoint(codepoint)) {
    codepoint = kReplacementCodepoint;
  }
  const GlyphMetric& metric = impl_->glyphs[codepoint];
  if (metric.advance == 0 && codepoint != kReplacementCodepoint) {
    return impl_->glyphs[kReplacementCodepoint];
  }
  return metric;
}

int FontFace::advance(std::uint32_t codepoint) const { return glyph(codepoint).advance; }

int FontFace::text_width(std::string_view text) const {
  int width = 0;
  std::size_t index = 0;
  while (index < text.size()) {
    width += advance(next_utf8_codepoint(text, index));
  }
  return width;
}

#if defined(DAO_HAVE_FREETYPE)

std::unique_ptr<FontFace> FontFace::load(const std::string& path, int pixel_height) {
  if (path.empty() || pixel_height <= 0) {
    return nullptr;
  }
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return nullptr;
  }
  std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.empty()) {
    return nullptr;
  }
  return load_bytes(
      std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()),
      pixel_height);
}

std::unique_ptr<FontFace> FontFace::load_bytes(std::span<const std::byte> data, int pixel_height) {
  if (data.empty() || pixel_height <= 0) {
    return nullptr;
  }
  FT_Library library = nullptr;
  if (FT_Init_FreeType(&library) != 0) {
    return nullptr;
  }
  FT_Face face = nullptr;
  // FreeType reads from this buffer for the lifetime of the face; the vector
  // outlives the rasterisation loop below.
  std::vector<FT_Byte> memory(data.size());
  std::memcpy(memory.data(), data.data(), data.size());
  if (FT_New_Memory_Face(library, memory.data(), static_cast<FT_Long>(memory.size()), 0, &face) !=
      0) {
    FT_Done_FreeType(library);
    return nullptr;
  }
  FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(pixel_height));

  auto result = std::make_unique<FontFace>();
  result->impl_ = std::make_unique<Impl>();
  Impl& impl = *result->impl_;
  impl.pixel_height = pixel_height;
  impl.line_height = static_cast<int>(face->size->metrics.height >> 6);
  impl.ascent = static_cast<int>(face->size->metrics.ascender >> 6);
  if (impl.line_height <= 0) {
    impl.line_height = pixel_height;
  }

  // Lay the glyphs out in a simple shelf atlas; the exact packing does not matter, only that
  // the cells do not overlap.
  const int atlas_width = 512;
  int pen_x = 1;
  int pen_y = 1;
  int row_height = 0;
  struct Placement {
    std::uint32_t codepoint = 0;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
  };
  std::vector<Placement> placements;
  std::vector<std::vector<std::uint8_t>> bitmaps;  // one coverage map per glyph

  impl.glyphs.assign(kCodepointSlots, GlyphMetric{});
  for (const auto& [first, last] : kCodepointRanges) {
    for (std::uint32_t codepoint = first; codepoint <= last; ++codepoint) {
      if (FT_Get_Char_Index(face, static_cast<FT_ULong>(codepoint)) == 0) {
        continue;
      }
      if (FT_Load_Char(face, static_cast<FT_ULong>(codepoint), FT_LOAD_RENDER) != 0) {
        continue;
      }
      const FT_GlyphSlot slot = face->glyph;
      GlyphMetric& metric = impl.glyphs[codepoint];
      metric.advance = static_cast<int>(slot->advance.x >> 6);
      metric.bearing_x = slot->bitmap_left;
      metric.bearing_y = slot->bitmap_top;
      metric.width = static_cast<int>(slot->bitmap.width);
      metric.height = static_cast<int>(slot->bitmap.rows);
      if (metric.width == 0 || metric.height == 0) {
        continue;
      }
      if (pen_x + metric.width + 1 > atlas_width) {
        pen_x = 1;
        pen_y += row_height + 1;
        row_height = 0;
      }
      metric.x = pen_x;
      metric.y = pen_y;
      pen_x += metric.width + 1;
      row_height = std::max(row_height, metric.height);
      placements.push_back({codepoint, metric.x, metric.y, metric.width, metric.height});
      bitmaps.emplace_back(slot->bitmap.buffer,
                           slot->bitmap.buffer + slot->bitmap.width * slot->bitmap.rows);
    }
  }
  if (impl.glyphs[kReplacementCodepoint].advance == 0) {
    // A face without even '?' should still have a non-zero fallback advance.
    impl.glyphs[kReplacementCodepoint].advance = std::max(1, pixel_height / 2);
  }
  FT_Done_Face(face);
  FT_Done_FreeType(library);

  impl.atlas.width = atlas_width;
  impl.atlas.height = pen_y + row_height + 1;
  impl.atlas.rgba.assign(static_cast<std::size_t>(impl.atlas.width) * impl.atlas.height * 4, 0);
  for (std::size_t placement_index = 0; placement_index < placements.size(); ++placement_index) {
    const Placement& placement = placements[placement_index];
    const auto& coverage = bitmaps[placement_index];
    for (int row = 0; row < placement.height; ++row) {
      for (int column = 0; column < placement.width; ++column) {
        const std::uint8_t alpha = coverage[static_cast<std::size_t>(row) * placement.width +
                                            static_cast<std::size_t>(column)];
        if (alpha == 0) {
          continue;
        }
        const int x = placement.x + column;
        const int y = placement.y + row;
        auto* texel =
            impl.atlas.rgba.data() + (static_cast<std::size_t>(y) * impl.atlas.width + x) * 4;
        // White ink: the draw's tint decides the colour.
        texel[0] = 255;
        texel[1] = 255;
        texel[2] = 255;
        texel[3] = alpha;
      }
    }
  }
  return result;
}

std::unique_ptr<FontFace> FontFace::load_default(int pixel_height) {
  for (const char* candidate : kFontCandidates) {
    if (std::filesystem::exists(candidate)) {
      if (auto face = load(candidate, pixel_height); face != nullptr) {
        return face;
      }
    }
  }
  return nullptr;
}

#else

std::unique_ptr<FontFace> FontFace::load(const std::string& path, int pixel_height) {
  static_cast<void>(path);
  static_cast<void>(pixel_height);
  return nullptr;
}

std::unique_ptr<FontFace> FontFace::load_bytes(std::span<const std::byte> data, int pixel_height) {
  static_cast<void>(data);
  static_cast<void>(pixel_height);
  return nullptr;
}

std::unique_ptr<FontFace> FontFace::load_default(int pixel_height) {
  static_cast<void>(pixel_height);
  return nullptr;
}

#endif

}  // namespace dao::ui
