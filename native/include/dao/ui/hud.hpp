#pragma once

#include <cstddef>
#include <string_view>

#include "dao/render/render.hpp"
#include "dao/ui/font5x7.hpp"
#include "dao/ui/font_face.hpp"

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


/// Text scale for a viewport: one HUD pixel per 480 lines, so 1080p gets 2x and 720p 1x.
/// Fixed-size text at 1080p is unreadable, which is how the first HUD ended up.
[[nodiscard]] inline int hud_scale(int viewport_height, int pixel_scale = 1) {
  const int logical = viewport_height / (pixel_scale > 0 ? pixel_scale : 1);
  return (pixel_scale > 0 ? pixel_scale : 1) * std::max(1, logical / 480);
}

/// One opaque white texel, for solid panels (the dialogue box background).
[[nodiscard]] inline const render::Texture& solid_texture() {
  static const render::Texture texture = [] {
    render::Texture value;
    value.width = 1;
    value.height = 1;
    value.rgba = {255, 255, 255, 255};
    return value;
  }();
  return texture;
}

/// Fills a pixel rectangle in clip space; used for panels behind text.
inline void append_solid_rect(render::MeshData& mesh, int x, int y, int width, int height,
                              int viewport_width, int viewport_height) {
  if (width <= 0 || height <= 0 || viewport_width <= 0 || viewport_height <= 0) {
    return;
  }
  const auto to_clip_x = [viewport_width](float pixel) {
    return pixel / static_cast<float>(viewport_width) * 2.0F - 1.0F;
  };
  const auto to_clip_y = [viewport_height](float pixel) {
    return 1.0F - pixel / static_cast<float>(viewport_height) * 2.0F;
  };
  const float xs[2] = {to_clip_x(static_cast<float>(x)),
                       to_clip_x(static_cast<float>(x + width))};
  const float ys[2] = {to_clip_y(static_cast<float>(y)),
                       to_clip_y(static_cast<float>(y + height))};
  const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
  for (int row = 0; row < 2; ++row) {
    for (int column = 0; column < 2; ++column) {
      render::Vertex vertex;
      vertex.px = xs[column];
      vertex.py = ys[row];
      vertex.pz = 0.0F;
      vertex.nz = 1.0F;
      vertex.u = 0.5F;
      vertex.v = 0.5F;
      mesh.vertices.push_back(vertex);
    }
  }
  mesh.indices.insert(mesh.indices.end(),
                      {base + 0, base + 1, base + 2, base + 2, base + 1, base + 3});
}

/// Word-wrapped variant of ``append_text``: breaks on spaces and newlines, never in the
/// middle of a word, and returns the number of lines it used.
inline int append_text_wrapped(render::MeshData& mesh, std::string_view text, int x, int y,
                               int scale, int max_characters, int viewport_width,
                               int viewport_height) {
  if (max_characters <= 0) {
    return 0;
  }
  int lines = 0;
  int cursor = 0;   // characters already placed on the current line
  std::size_t index = 0;
  while (index <= text.size()) {
    // Take the next chunk: up to a newline, then split it on spaces.
    std::size_t end = text.find_first_of("\n", index);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view chunk = text.substr(index, end - index);
    while (!chunk.empty() || lines == 0) {
      std::string_view line;
      if (chunk.size() <= static_cast<std::size_t>(max_characters - cursor)) {
        line = chunk;
        chunk = {};
      } else {
        std::size_t take = chunk.rfind(' ', static_cast<std::size_t>(max_characters - cursor));
        if (take == std::string_view::npos || take == 0) {
          take = static_cast<std::size_t>(max_characters - cursor);
        }
        line = chunk.substr(0, take);
        chunk = chunk.substr(take);
        while (!chunk.empty() && chunk.front() == ' ') {
          chunk.remove_prefix(1);
        }
      }
      append_text(mesh, line, x, y + lines * (kGlyphHeight + 2) * scale, scale, viewport_width,
                  viewport_height);
      ++lines;
      cursor = 0;
      if (chunk.empty()) {
        break;
      }
    }
    if (end == text.size()) {
      break;
    }
    index = end + 1;
  }
  return lines;
}


/// Draws text with a real typeface: glyph quads at the pen position, ink offset by the
/// glyph bearings, baseline at ``baseline_y``. Returns the pen advance in pixels.
inline int append_face_text(render::MeshData& mesh, const FontFace& face, std::string_view text,
                            int x, int baseline_y, int viewport_width, int viewport_height) {
  if (viewport_width <= 0 || viewport_height <= 0) {
    return 0;
  }
  const render::Texture& atlas = face.atlas();
  if (atlas.width <= 0 || atlas.height <= 0) {
    return 0;
  }
  const float atlas_width = static_cast<float>(atlas.width);
  const float atlas_height = static_cast<float>(atlas.height);
  const auto to_clip_x = [viewport_width](float pixel) {
    return pixel / static_cast<float>(viewport_width) * 2.0F - 1.0F;
  };
  const auto to_clip_y = [viewport_height](float pixel) {
    return 1.0F - pixel / static_cast<float>(viewport_height) * 2.0F;
  };

  int pen = x;
  std::size_t index = 0;
  while (index < text.size()) {
    const std::uint32_t codepoint = next_utf8_codepoint(text, index);
    if (codepoint == '\n') {
      continue;  // callers place their own lines
    }
    const GlyphMetric& glyph = face.glyph(codepoint);
    if (glyph.width > 0 && glyph.height > 0) {
      const float left = static_cast<float>(pen + glyph.bearing_x);
      const float top = static_cast<float>(baseline_y - glyph.bearing_y);
      const float right = left + static_cast<float>(glyph.width);
      const float bottom = top + static_cast<float>(glyph.height);
      const float u0 = static_cast<float>(glyph.x) / atlas_width;
      const float u1 = static_cast<float>(glyph.x + glyph.width) / atlas_width;
      const float v0 = static_cast<float>(glyph.y) / atlas_height;
      const float v1 = static_cast<float>(glyph.y + glyph.height) / atlas_height;
      const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
      const float xs[2] = {to_clip_x(left), to_clip_x(right)};
      const float ys[2] = {to_clip_y(top), to_clip_y(bottom)};
      const float us[2] = {u0, u1};
      const float vs[2] = {v0, v1};
      for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 2; ++column) {
          render::Vertex vertex;
          vertex.px = xs[column];
          vertex.py = ys[row];
          vertex.pz = 0.0F;
          vertex.nz = 1.0F;
          vertex.u = us[column];
          vertex.v = vs[row];
          mesh.vertices.push_back(vertex);
        }
      }
      mesh.indices.insert(mesh.indices.end(),
                          {base + 0, base + 1, base + 2, base + 2, base + 1, base + 3});
    }
    pen += glyph.advance;
  }
  return pen - x;
}

/// Word wrap for a real face: measured in pixels, so proportional widths behave.
inline int append_face_text_wrapped(render::MeshData& mesh, const FontFace& face,
                                    std::string_view text, int x, int baseline_y,
                                    int max_pixels, int viewport_width, int viewport_height) {
  if (max_pixels <= 0) {
    return 0;
  }
  const int line_step = face.line_height() + std::max(1, face.pixel_height() / 8);
  int lines = 0;
  std::size_t index = 0;
  while (index <= text.size()) {
    std::size_t end = text.find('\n', index);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view chunk = text.substr(index, end - index);
    while (!chunk.empty()) {
      std::size_t take = chunk.size();
      if (face.text_width(chunk) > max_pixels) {
        // Break at the last space that still fits.
        take = 0;
        for (std::size_t cursor = 1; cursor <= chunk.size(); ++cursor) {
          if (face.text_width(chunk.substr(0, cursor)) > max_pixels) {
            break;
          }
          if (chunk[cursor - 1] == ' ') {
            take = cursor - 1;
          }
        }
        if (take == 0) {
          take = chunk.size();  // a single word wider than the panel: let it overflow
        }
      }
      append_face_text(mesh, face, chunk.substr(0, take), x, baseline_y + lines * line_step,
                       viewport_width, viewport_height);
      ++lines;
      chunk.remove_prefix(std::min(take, chunk.size()));
      while (!chunk.empty() && chunk.front() == ' ') {
        chunk.remove_prefix(1);
      }
    }
    if (end == text.size()) {
      break;
    }
    index = end + 1;
  }
  return lines == 0 ? 1 : lines;
}

}  // namespace dao::ui
