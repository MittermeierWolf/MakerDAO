// Tests for the screen-space text the HUD is built from: the mesh geometry has to land on
// the pixels it was asked for, and the alpha blend has to be source-over even though the
// 3D pass in front of it is opaque.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "dao/render/render.hpp"
#include "dao/ui/hud.hpp"
#include "dao/ui/main_hud.hpp"
#include "dao/world/nav_grid.hpp"
#include "test_support.hpp"

namespace {

/// One quad per glyph, in clip space, at the pixel position the caller asked for.
void test_text_geometry() {
  constexpr int width = 200;
  constexpr int height = 100;
  dao::render::MeshData mesh;
  dao::ui::append_text(mesh, "AB", 8, 12, 2, width, height);

  CHECK_MSG(mesh.vertices.size() == 8, "two glyphs make eight vertices");
  CHECK_MSG(mesh.indices.size() == 12, "two glyphs make twelve indices");
  if (mesh.vertices.size() < 8) {
    return;
  }
  // Pixel 8 of 200 is -0.92 in clip space; the top edge (y = 12) is 1 - 2*12/100.
  CHECK_NEAR_MSG(mesh.vertices[0].px, 8.0F / width * 2.0F - 1.0F, 1.0e-5F, "left edge x");
  CHECK_NEAR_MSG(mesh.vertices[0].py, 1.0F - 12.0F / height * 2.0F, 1.0e-5F, "top edge y");
  const float glyph_width = static_cast<float>(dao::ui::kGlyphWidth * 2);
  CHECK_NEAR_MSG(mesh.vertices[1].px - mesh.vertices[0].px, glyph_width / width * 2.0F, 1.0e-5F,
             "glyph is five pixels wide at scale two");
  // The second glyph starts one advance later, so the two quads must not overlap.
  CHECK_MSG(mesh.vertices[4].px > mesh.vertices[1].px, "second glyph follows the first");
  CHECK_MSG(mesh.indices[0] == 0 && mesh.indices[5] == 3, "index pairs address one quad");
}

/// Wrapping breaks on spaces, honours explicit newlines and never exceeds the width.
void test_wrapping() {
  dao::render::MeshData mesh;
  const int lines = dao::ui::append_text_wrapped(
      mesh, "We must get out! They are slaughtering everyone here.", 0, 0, 1, 16, 640, 360);
  CHECK_MSG(lines >= 3, "long sentence wraps to several lines");
  // 16 characters is the limit, so six vertices per glyph means at most 16 glyphs a line.
  const auto per_line = mesh.vertices.size() / static_cast<std::size_t>(lines) / 4;
  CHECK_MSG(per_line <= 16, "no line exceeds the character budget");

  dao::render::MeshData explicit_lines;
  const int forced = dao::ui::append_text_wrapped(explicit_lines, "one\ntwo", 0, 0, 1, 40, 640, 360);
  CHECK_MSG(forced == 2, "an explicit newline starts a new line");

  dao::render::MeshData empty;
  CHECK_MSG(dao::ui::append_text_wrapped(empty, "", 0, 0, 1, 10, 64, 64) <= 1, "empty text is one line");
}

/// A blank glyph must not throw and must not emit geometry.
void test_unknown_character() {
  dao::render::MeshData mesh;
  dao::ui::append_text(mesh, "\x01", 0, 0, 1, 64, 64);
  CHECK_MSG(mesh.vertices.empty(), "characters outside the font emit nothing");
}

/// Source-over: half-alpha white over red lands halfway, not on either colour.
void test_alpha_blend() {
  auto backend = std::make_unique<dao::render::SoftwareBackend>();
  constexpr int size = 16;
  backend->begin_frame(size, size, dao::render::Color{200, 0, 0, 255});

  dao::render::Texture white;
  white.width = 2;
  white.height = 2;
  white.rgba.assign(16, 255);  // white, fully opaque texels

  dao::render::MeshData quad;
  const auto add = [&quad](float x, float y) {
    dao::render::Vertex vertex;
    vertex.px = x;
    vertex.py = y;
    vertex.nz = 1.0F;
    vertex.u = 0.5F;
    vertex.v = 0.5F;
    quad.vertices.push_back(vertex);
  };
  add(-0.9F, 0.9F);
  add(0.9F, 0.9F);
  add(-0.9F, -0.9F);
  add(0.9F, -0.9F);
  quad.indices = {0, 1, 2, 2, 1, 3};

  dao::render::DrawItem item;
  item.mesh = &quad;
  item.texture = &white;
  item.blend = dao::render::Blend::Alpha;
  item.depth_test = false;
  item.colour = dao::render::Color{255, 255, 255, 128};  // half alpha
  backend->draw(item);
  auto surface = backend->resolve();

  const auto* middle = surface.pixel(size / 2, size / 2);
  CHECK_NEAR_MSG(static_cast<float>(middle[0]), 227.0F, 3.0F, "blended red channel");
  CHECK_NEAR_MSG(static_cast<float>(middle[1]), 127.0F, 3.0F, "blended green channel");
  const auto* corner = surface.pixel(0, 0);
  CHECK_MSG(corner[0] == 200 && corner[1] == 0, "outside the quad keeps the clear colour");
}

/// The HUD must not be depth tested: an opaque wall already in the depth buffer cannot
/// hide text drawn afterwards.
void test_overlay_ignores_depth() {
  auto backend = std::make_unique<dao::render::SoftwareBackend>();
  constexpr int size = 8;
  backend->begin_frame(size, size, dao::render::Color{0, 0, 0, 255});

  dao::render::Texture white;
  white.width = 1;
  white.height = 1;
  white.rgba = {255, 255, 255, 255};

  dao::render::MeshData near_quad;
  const auto add = [](dao::render::MeshData& mesh, float x, float y, float z) {
    dao::render::Vertex vertex;
    vertex.px = x;
    vertex.py = y;
    vertex.pz = z;
    vertex.nz = 1.0F;
    vertex.u = 0.5F;
    vertex.v = 0.5F;
    mesh.vertices.push_back(vertex);
  };
  add(near_quad, -0.9F, 0.9F, 0.1F);  // closer to the viewer with reversed depth
  add(near_quad, 0.9F, 0.9F, 0.1F);
  add(near_quad, -0.9F, -0.9F, 0.1F);
  add(near_quad, 0.9F, -0.9F, 0.1F);
  near_quad.indices = {0, 1, 2, 2, 1, 3};

  dao::render::DrawItem wall;
  wall.mesh = &near_quad;
  wall.texture = &white;
  backend->draw(wall);

  dao::render::MeshData overlay;
  add(overlay, -0.5F, 0.5F, 0.0F);
  add(overlay, 0.5F, 0.5F, 0.0F);
  add(overlay, -0.5F, -0.5F, 0.0F);
  add(overlay, 0.5F, -0.5F, 0.0F);
  overlay.indices = {0, 1, 2, 2, 1, 3};

  dao::render::DrawItem text;
  text.mesh = &overlay;
  text.texture = &white;
  text.blend = dao::render::Blend::Alpha;
  text.depth_test = false;
  backend->draw(text);

  auto surface = backend->resolve();
  const auto* middle = surface.pixel(size / 2, size / 2);
  CHECK_MSG(middle[0] > 200, "overlay draws over a nearer opaque surface");
}

void test_main_hud_arc_frame() {
  CHECK_MSG(dao::ui::hud_arc_frame(0, 100) == 0, "empty health is frame 0");
  CHECK_MSG(dao::ui::hud_arc_frame(-5, 100) == 0, "negative clamps to empty");
  CHECK_MSG(dao::ui::hud_arc_frame(100, 100) == 99, "full health is frame 99");
  CHECK_MSG(dao::ui::hud_arc_frame(150, 100) == 99, "over-full clamps to 99");
  CHECK_MSG(dao::ui::hud_arc_frame(1, 100) == 1, "1% maps to frame 1");
  CHECK_MSG(dao::ui::hud_arc_frame(50, 100) == 50, "half maps to frame 50");
  CHECK_MSG(dao::ui::hud_arc_frame(25, 100) == 25, "quarter maps to frame 25");
  CHECK_MSG(dao::ui::hud_arc_frame(0, 0) == 0, "zero maximum is empty, not a divide by zero");
}

void test_main_hud_geometry() {
  CHECK_NEAR_MSG(dao::ui::hud_ui_scale(1920, 1080), 1.0, 1.0e-9, "1080p is 1:1 with the stage");
  CHECK_NEAR_MSG(dao::ui::hud_ui_scale(3840, 2160), 2.0, 1.0e-9, "4K is 2x");
  CHECK_NEAR_MSG(dao::ui::hud_ui_scale(1280, 720), 2.0 / 3.0, 1.0e-9, "720p is 2/3");
  // Corner anchoring: portraits pinned left, minimap pinned right, menu bar
  // centred in the leftover 1024-wide stage.
  CHECK_NEAR_MSG(dao::ui::hud_x_left(6.0, 1920, 1080), 6.0, 1.0e-9, "left portrait x");
  CHECK_NEAR_MSG(dao::ui::hud_x_center(288.0, 1920, 1080), 448.0 + 288.0, 1.0e-9,
                 "centred navbar x");
  CHECK_NEAR_MSG(dao::ui::hud_x_right(820.0, 1920, 1080), 1716.0, 1.0e-9, "minimap crop x");
  CHECK_NEAR_MSG(dao::ui::hud_y_top(2.0, 1920, 1080), 2.0, 1.0e-9, "top portrait y");
  CHECK_NEAR_MSG(dao::ui::hud_y_bottom(760.0, 1920, 1080), 1072.0, 1.0e-9, "bottom anchor y");
  CHECK_NEAR_MSG(dao::ui::hud_party_mode_y(2), 206.0, 1.0e-9, "two portraits push buttons up");
  CHECK_NEAR_MSG(dao::ui::hud_party_mode_y(4), 405.0, 1.0e-9, "four portraits: authored y");
  CHECK_NEAR_MSG(dao::ui::hud_party_mode_y(1), 107.0, 1.0e-9, "single portrait buttons");

  // Portrait hit circles: second slot at (65, 101+57).
  CHECK_MSG(dao::ui::hud_portrait_at(2, 1920, 1080, 65.0, 60.0) == 0, "first portrait hit");
  CHECK_MSG(dao::ui::hud_portrait_at(2, 1920, 1080, 65.0, 160.0) == 1, "second portrait hit");
  CHECK_MSG(dao::ui::hud_portrait_at(1, 1920, 1080, 65.0, 160.0) == -1, "hidden slot ignored");
  CHECK_MSG(dao::ui::hud_portrait_at(2, 1920, 1080, 140.0, 60.0) == -1, "outside portrait circle");

  // Nav bar: journal icon (index 4) centred at stage (507.2, 16) -> screen x 955.2.
  CHECK_MSG(dao::ui::hud_nav_button_at(1920, 1080, 955.0, 16.0) == dao::ui::kHudNavJournal,
            "journal nav hit");
  CHECK_MSG(dao::ui::hud_nav_button_at(1920, 1080, 806.0, 16.0) == dao::ui::kHudNavCharacter,
            "character nav hit");
  CHECK_MSG(dao::ui::hud_nav_button_at(1920, 1080, 1109.0, 16.0) == dao::ui::kHudNavEscape,
            "escape nav hit");
  CHECK_MSG(dao::ui::hud_nav_button_at(1920, 1080, 507.0, 16.0) == -1,
            "nav bar is centred, not left at stage x");
  CHECK_MSG(dao::ui::hud_nav_button_at(1920, 1080, 955.0, 70.0) == -1, "below navbar");
  // The same click at 720p maps to (955*2/3, 16*2/3).
  CHECK_MSG(dao::ui::hud_nav_button_at(1280, 720, 955.0 * 2.0 / 3.0, 16.0 * 2.0 / 3.0) ==
                dao::ui::kHudNavJournal,
            "journal nav hit at 720p");

  // Party mode buttons under the second portrait: centres stage (50, 226) / (78, 226).
  CHECK_MSG(dao::ui::hud_party_mode_at(2, 1920, 1080, 50.0, 226.0) == 0, "select-all hit");
  CHECK_MSG(dao::ui::hud_party_mode_at(2, 1920, 1080, 78.0, 226.0) == 1, "hold-position hit");
  CHECK_MSG(dao::ui::hud_party_mode_at(2, 1920, 1080, 78.0, 300.0) == -1, "below mode buttons");

  // Minimap circle centre: right-anchored crop x=820 -> screen 1716, centre +104.5 = 1820.5;
  // zoom button at stage (989..1017, 9..36) -> screen 1885..1913, 9..36.
  CHECK_MSG(dao::ui::hud_minimap_circle_at(1920, 1080, 1820.0, 98.0), "minimap circle hit");
  CHECK_MSG(!dao::ui::hud_minimap_circle_at(1920, 1080, 1600.0, 150.0), "outside minimap");
  CHECK_MSG(dao::ui::hud_minimap_button_at(1920, 1080, 1899.0, 22.0), "minimap zoom button hit");
  CHECK_MSG(!dao::ui::hud_minimap_button_at(1920, 1080, 1800.0, 22.0),
            "left of minimap zoom button");
}

void test_main_hud_minimap_map() {
  // 4x3 cells of 2 m at base (10, 20): walkable bottom-left 2x2 block.
  const int columns = 4;
  const int rows = 3;
  std::vector<std::int32_t> flags = {
      1, 1, 0, 0,  // row 0 (south, base y): cols 0,1 walkable
      1, 1, 0, 0,  // row 1: cols 0,1 walkable
      0, 0, 0, 0,  // row 2 (north)
  };
  std::vector<std::int32_t> regions = {
      5, 5, -1, -1, 5, 5, -1, -1, -1, -1, -1, -1,
  };
  const auto grid = dao::world::NavGrid::make(columns, rows, 2.0, {10.0, 20.0, 0.0}, flags,
                                              regions);
  const auto map = dao::ui::build_minimap_map(grid, 2, 1);
  CHECK_MSG(map.width == (columns + 2) * 2, "map width includes one padded cell per side");
  CHECK_MSG(map.height == (rows + 2) * 2, "map height includes one padded cell per side");
  CHECK_MSG(map.rgba.size() == static_cast<std::size_t>(map.width) * map.height * 4,
            "map has RGBA for every pixel");
  CHECK_NEAR_MSG(map.min_x, 10.0 - 2.0, 1.0e-9, "map min x is one padded cell left of base");
  CHECK_NEAR_MSG(map.min_y, 20.0 - 2.0, 1.0e-9, "map min y");
  CHECK_NEAR_MSG(map.max_x, 10.0 + 5.0 * 2.0, 1.0e-9, "map max x");
  CHECK_NEAR_MSG(map.max_y, 20.0 + 4.0 * 2.0, 1.0e-9, "map max y");
  const auto pixel = [&map](int x, int y) {
    const auto offset = (static_cast<std::size_t>(y) * map.width + x) * 4;
    return std::array<int, 3>{map.rgba[offset], map.rgba[offset + 1], map.rgba[offset + 2]};
  };
  // Cell (col 0, row 0) sits at image x=2..3, y=6..7 (row 0 is south = bottom).
  // Pixel (3,6) is the inner corner away from the walls on the left/bottom.
  const auto floor = pixel(3, 6);
  CHECK_MSG(floor[0] > 195 && floor[1] > 175 && floor[1] < 210 && floor[2] > 125,
            "walkable cell is parchment coloured");
  const auto edge = pixel(2, 6);
  CHECK_MSG(edge[0] < 130 && edge[0] > 80, "outer wall edge is dark brown");
  const auto wall = pixel(8, 2);
  CHECK_MSG(wall[0] < 80 && wall[1] < 60 && wall[2] < 50, "unwalkable cell is dark seat");
  // North is up: row 2 is the top of the image (dark), row 0 the bottom.
  CHECK_MSG(pixel(2, 0)[0] < 80, "north row is at the top of the texture");
  // Empty grid yields no map.
  const auto empty = dao::ui::build_minimap_map(dao::world::NavGrid{}, 2, 1);
  CHECK_MSG(empty.width == 0 && empty.height == 0 && empty.rgba.empty(),
            "empty grid produces an empty map");
}

}  // namespace

int main() {
  return dao::test::run("hud", [] {
    test_text_geometry();
    test_wrapping();
    test_unknown_character();
    test_alpha_blend();
    test_overlay_ignores_depth();
    test_main_hud_arc_frame();
    test_main_hud_geometry();
    test_main_hud_minimap_map();
  });
}
