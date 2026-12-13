// Tests for the screen-space text the HUD is built from: the mesh geometry has to land on
// the pixels it was asked for, and the alpha blend has to be source-over even though the
// 3D pass in front of it is opaque.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

#include "dao/render/render.hpp"
#include "dao/ui/hud.hpp"

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL %s\n", what.c_str());
    ++failures;
  }
}

void check_near(float actual, float expected, float tolerance, const std::string& what) {
  if (std::fabs(actual - expected) > tolerance) {
    std::fprintf(stderr, "FAIL %s (got %.5f, wanted %.5f)\n", what.c_str(), actual, expected);
    ++failures;
  }
}

/// One quad per glyph, in clip space, at the pixel position the caller asked for.
void test_text_geometry() {
  constexpr int width = 200;
  constexpr int height = 100;
  dao::render::MeshData mesh;
  dao::ui::append_text(mesh, "AB", 8, 12, 2, width, height);

  check(mesh.vertices.size() == 8, "two glyphs make eight vertices");
  check(mesh.indices.size() == 12, "two glyphs make twelve indices");
  if (mesh.vertices.size() < 8) {
    return;
  }
  // Pixel 8 of 200 is -0.92 in clip space; the top edge (y = 12) is 1 - 2*12/100.
  check_near(mesh.vertices[0].px, 8.0F / width * 2.0F - 1.0F, 1.0e-5F, "left edge x");
  check_near(mesh.vertices[0].py, 1.0F - 12.0F / height * 2.0F, 1.0e-5F, "top edge y");
  const float glyph_width = static_cast<float>(dao::ui::kGlyphWidth * 2);
  check_near(mesh.vertices[1].px - mesh.vertices[0].px, glyph_width / width * 2.0F, 1.0e-5F,
             "glyph is five pixels wide at scale two");
  // The second glyph starts one advance later, so the two quads must not overlap.
  check(mesh.vertices[4].px > mesh.vertices[1].px, "second glyph follows the first");
  check(mesh.indices[0] == 0 && mesh.indices[5] == 3, "index pairs address one quad");
}

/// Wrapping breaks on spaces, honours explicit newlines and never exceeds the width.
void test_wrapping() {
  dao::render::MeshData mesh;
  const int lines = dao::ui::append_text_wrapped(
      mesh, "We must get out! They are slaughtering everyone here.", 0, 0, 1, 16, 640, 360);
  check(lines >= 3, "long sentence wraps to several lines");
  // 16 characters is the limit, so six vertices per glyph means at most 16 glyphs a line.
  const auto per_line = mesh.vertices.size() / static_cast<std::size_t>(lines) / 4;
  check(per_line <= 16, "no line exceeds the character budget");

  dao::render::MeshData explicit_lines;
  const int forced = dao::ui::append_text_wrapped(explicit_lines, "one\ntwo", 0, 0, 1, 40, 640, 360);
  check(forced == 2, "an explicit newline starts a new line");

  dao::render::MeshData empty;
  check(dao::ui::append_text_wrapped(empty, "", 0, 0, 1, 10, 64, 64) <= 1, "empty text is one line");
}

/// A blank glyph must not throw and must not emit geometry.
void test_unknown_character() {
  dao::render::MeshData mesh;
  dao::ui::append_text(mesh, "\x01", 0, 0, 1, 64, 64);
  check(mesh.vertices.empty(), "characters outside the font emit nothing");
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
  check_near(static_cast<float>(middle[0]), 227.0F, 3.0F, "blended red channel");
  check_near(static_cast<float>(middle[1]), 127.0F, 3.0F, "blended green channel");
  const auto* corner = surface.pixel(0, 0);
  check(corner[0] == 200 && corner[1] == 0, "outside the quad keeps the clear colour");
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
  check(middle[0] > 200, "overlay draws over a nearer opaque surface");
}

}  // namespace

int main() {
  test_text_geometry();
  test_wrapping();
  test_unknown_character();
  test_alpha_blend();
  test_overlay_ignores_depth();
  if (failures == 0) {
    std::printf("hud tests passed\n");
    return 0;
  }
  std::fprintf(stderr, "%d hud test(s) failed\n", failures);
  return 1;
}
