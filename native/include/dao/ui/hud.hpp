#pragma once

#include <cstddef>
#include <string_view>

#include "dao/render/render.hpp"
#include "dao/ui/font5x7.hpp"

namespace dao::ui {

// Screen-space text built for the render backend instead of blended into the frame on
// the CPU: a glyph atlas plus a mesh of quads in clip space. That is what lets the HUD
// exist on the GPU path, where the frame never comes back to host memory.

inline constexpr int kCellWidth = 8;
inline constexpr int kCellHeight = 8;
inline constexpr int kAtlasColumns = 16;

inline int glyph_count() { return static_cast<int>(sizeof(kGlyphs) / sizeof(kGlyphs[0])); }

/// White glyphs on transparent cells; colour comes from the draw's tint.
[[nodiscard]] inline const render::Texture& glyph_atlas() {
  static const render::Texture atlas = [] {
    const int rows = (glyph_count() + kAtlasColumns - 1) / kAtlasColumns;
    render::Texture texture;
    texture.width = kAtlasColumns * kCellWidth;
    texture.height = rows * kCellHeight;
    texture.rgba.assign(static_cast<std::size_t>(texture.width) * texture.height * 4, 0);
    for (int index = 0; index < glyph_count(); ++index) {
      const Glyph& glyph = kGlyphs[index];
      const int cell_x = (index % kAtlasColumns) * kCellWidth;
      const int cell_y = (index / kAtlasColumns) * kCellHeight;
      for (int column = 0; column < kGlyphWidth; ++column) {
        const std::uint8_t bits = glyph.columns[column];
        for (int row = 0; row < kGlyphHeight; ++row) {
          if ((bits & (1U << row)) == 0) {
            continue;
          }
          const int x = cell_x + column;
          const int y = cell_y + row;
          std::uint8_t* texel =
              texture.rgba.data() + (static_cast<std::size_t>(y) * texture.width + x) * 4;
          texel[0] = 255;
          texel[1] = 255;
          texel[2] = 255;
          texel[3] = 255;
        }
      }
    }
    return texture;
  }();
  return atlas;
}

/// Adds one line of text to ``mesh`` as quads in clip space.
///
/// ``x``/``y`` are pixels from the top-left of a ``viewport_width`` x ``viewport_height``
/// frame; the math mirrors the projection the backends use (NDC +y is up), so the same
/// mesh lands in the same place on the software and Vulkan paths.
inline void append_text(render::MeshData& mesh, std::string_view text, int x, int y,
                        int scale, int viewport_width, int viewport_height) {
  if (viewport_width <= 0 || viewport_height <= 0 || scale <= 0) {
    return;
  }
  const render::Texture& atlas = glyph_atlas();
  const float atlas_width = static_cast<float>(atlas.width);
  const float atlas_height = static_cast<float>(atlas.height);
  int cursor = x;
  const auto to_clip_x = [viewport_width](float pixel) {
    return pixel / static_cast<float>(viewport_width) * 2.0F - 1.0F;
  };
  const auto to_clip_y = [viewport_height](float pixel) {
    return 1.0F - pixel / static_cast<float>(viewport_height) * 2.0F;
  };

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
    const int index = static_cast<int>(glyph - kGlyphs);
    const int cell_x = (index % kAtlasColumns) * kCellWidth;
    const int cell_y = (index / kAtlasColumns) * kCellHeight;

    const float left = static_cast<float>(cursor);
    const float right = left + static_cast<float>(kGlyphWidth * scale);
    const float top = static_cast<float>(y);
    const float bottom = top + static_cast<float>(kGlyphHeight * scale);

    // Texel centres, so nearest sampling never picks the neighbouring cell.
    const float u0 = (static_cast<float>(cell_x) + 0.5F) / atlas_width;
    const float u1 = (static_cast<float>(cell_x + kGlyphWidth) - 0.5F) / atlas_width;
    const float v0 = (static_cast<float>(cell_y) + 0.5F) / atlas_height;
    const float v1 = (static_cast<float>(cell_y + kGlyphHeight) - 0.5F) / atlas_height;

    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const float xs[2] = {left, right};
    const float ys[2] = {top, bottom};
    const float us[2] = {u0, u1};
    const float vs[2] = {v0, v1};
    for (int row = 0; row < 2; ++row) {
      for (int column = 0; column < 2; ++column) {
        render::Vertex vertex;
        vertex.px = to_clip_x(xs[column]);
        vertex.py = to_clip_y(ys[row]);
        vertex.pz = 0.0F;
        vertex.nx = 0.0F;
        vertex.ny = 0.0F;
        vertex.nz = 1.0F;
        vertex.u = us[column];
        vertex.v = vs[row];
        mesh.vertices.push_back(vertex);
      }
    }
    // Two triangles; winding does not matter (the area viewer draws with culling off).
    mesh.indices.insert(mesh.indices.end(),
                        {base + 0, base + 1, base + 2, base + 2, base + 1, base + 3});
    cursor += kGlyphAdvance * scale;
  }
}

}  // namespace dao::ui
