#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/render/render.hpp"

using dao::render::Color;
using dao::render::DrawItem;
using dao::render::Mat4;
using dao::render::MeshData;
using dao::render::SoftwareBackend;
using dao::render::Texture;
using dao::render::Vertex;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

[[nodiscard]] MeshData full_quad(float z) {
  MeshData mesh;
  mesh.vertices = {Vertex{-1.0F, -1.0F, z, 0.0F, 0.0F, 1.0F, 0.0F, 1.0F},
                   Vertex{1.0F, -1.0F, z, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F},
                   Vertex{1.0F, 1.0F, z, 0.0F, 0.0F, 1.0F, 1.0F, 0.0F},
                   Vertex{-1.0F, 1.0F, z, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F}};
  mesh.indices = {0, 1, 2, 0, 2, 3};
  return mesh;
}

void test_clear_color() {
  SoftwareBackend backend;
  backend.begin_frame(4, 4, Color{10, 20, 30, 255});
  const auto surface = backend.resolve();
  CHECK(surface.width == 4 && surface.height == 4);
  CHECK(surface.rgba.size() == 4 * 4 * 4);
  const auto* pixel = surface.pixel(2, 2);
  CHECK(pixel != nullptr);
  CHECK(pixel[0] == 10 && pixel[1] == 20 && pixel[2] == 30 && pixel[3] == 255);
  CHECK(surface.pixel(4, 0) == nullptr);
}

void test_quad_fills_and_z_orders() {
  SoftwareBackend backend;
  backend.begin_frame(8, 8, Color{0, 0, 0, 255});

  auto far = full_quad(0.8F);
  auto near_quad = full_quad(0.1F);

  // Draw near first, then far: z-test must keep the near colour.
  DrawItem near_item;
  near_item.mesh = &near_quad;
  near_item.colour = Color{0, 255, 0, 255};
  DrawItem far_item;
  far_item.mesh = &far;
  far_item.colour = Color{255, 0, 0, 255};
  backend.draw(near_item);
  backend.draw(far_item);
  auto surface = backend.resolve();
  const auto* centre = surface.pixel(4, 4);
  CHECK(centre != nullptr);
  CHECK(centre[1] == 255 && centre[0] == 0);
}

void test_texture_sampling() {
  Texture texture;
  texture.width = 2;
  texture.height = 2;
  texture.rgba = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
  auto quad = full_quad(0.5F);
  SoftwareBackend backend;
  backend.begin_frame(4, 4, Color{0, 0, 0, 255});
  DrawItem textured;
  textured.mesh = &quad;
  textured.texture = &texture;
  textured.colour = Color{255, 255, 255, 255};
  backend.draw(textured);
  const auto surface = backend.resolve();
  // Top-left texel (u,v < 0.5) is red.
  const auto* top_left = surface.pixel(0, 0);
  CHECK(top_left != nullptr);
  CHECK(top_left[0] == 255 && top_left[1] == 0 && top_left[2] == 0);
}

void test_lit_shading_uses_view_normal() {
  auto quad = full_quad(0.5F);
  DrawItem item;
  item.mesh = &quad;
  item.lit = true;
  item.colour = Color{200, 200, 200, 255};

  SoftwareBackend facing;
  facing.begin_frame(4, 4, Color{0, 0, 0, 255});
  facing.draw(item);
  const auto lit_surface = facing.resolve();
  const auto* lit_pixel = lit_surface.pixel(2, 2);
  CHECK(lit_pixel != nullptr && lit_pixel[0] == 200);  // nz = 1 -> light 1.0

  // Rotate the shading normal 90 degrees about X: nz becomes 0, light 0.25.
  Mat4 tilt;
  tilt.m[5] = 0.0F;
  tilt.m[6] = 1.0F;
  tilt.m[9] = -1.0F;
  tilt.m[10] = 0.0F;
  item.normals = tilt;
  SoftwareBackend edge_on;
  edge_on.begin_frame(4, 4, Color{0, 0, 0, 255});
  edge_on.draw(item);
  const auto dim_surface = edge_on.resolve();
  const auto* dim_pixel = dim_surface.pixel(2, 2);
  CHECK(dim_pixel != nullptr && dim_pixel[0] == 50);
}

void test_hair_luminance_tint_not_overwritten() {
  // Packed hair textures store strand data (not colour): the luminance branch
  // must colour them with the tint. This regressed when the ordinary
  // texel*tint path ran after the luminance branch and overwrote its colour
  // (purple/blue hair in the software backend).
  Texture packed;
  packed.width = 1;
  packed.height = 1;
  packed.rgba = {119, 34, 255, 255, 119, 34, 255, 255,
                 119, 34, 255, 255, 119, 34, 255, 255};
  auto quad = full_quad(0.5F);
  SoftwareBackend backend;
  backend.begin_frame(4, 4, Color{0, 0, 0, 255});
  DrawItem hair;
  hair.mesh = &quad;
  hair.texture = &packed;
  hair.lit = false;
  hair.tint_luminance = true;
  hair.tint[0] = 1.0F;
  hair.tint[1] = 1.0F;
  hair.tint[2] = 1.0F;
  backend.draw(hair);
  const auto surface = backend.resolve();
  const auto* pixel = surface.pixel(2, 2);
  CHECK(pixel != nullptr);
  const int luminance = static_cast<int>((0.299F * 119 + 0.587F * 34 + 0.114F * 255));
  CHECK(pixel[0] >= luminance - 2 && pixel[0] <= luminance + 2);
  CHECK(pixel[1] >= luminance - 2 && pixel[1] <= luminance + 2);
  CHECK(pixel[2] >= luminance - 2 && pixel[2] <= luminance + 2);
  CHECK(pixel[2] < 150);  // not the raw packed 255 blue channel
}

void test_glow_tint_formula() {
  // ch1.psh c29 / face0.psh c48 (mml_vTintColor):
  // (1 - tint.a) * saturate(colour / (1 - tint.rgb)).
  auto quad = full_quad(0.5F);
  SoftwareBackend backend;
  backend.begin_frame(4, 4, Color{0, 0, 0, 255});
  DrawItem item;
  item.mesh = &quad;
  item.lit = false;
  item.colour = Color{100, 150, 200, 255};
  item.glow[0] = 120.0F / 255.0F;
  item.glow[1] = 100.0F / 255.0F;
  item.glow[2] = 50.0F / 255.0F;
  item.glow[3] = 0.0F;
  backend.draw(item);
  const auto surface = backend.resolve();
  const auto* pixel = surface.pixel(2, 2);
  CHECK(pixel != nullptr);
  const auto expected = [](int channel, float tint) {
    const float value = static_cast<float>(channel) / 255.0F;
    const float division = value / (1.0F - tint);
    return static_cast<int>(std::clamp(division, 0.0F, 1.0F) * 255.0F);
  };
  CHECK(pixel[0] == expected(100, 120.0F / 255.0F));
  CHECK(pixel[1] == expected(150, 100.0F / 255.0F));
  CHECK(pixel[2] == expected(200, 50.0F / 255.0F));
  CHECK(pixel[0] > 100 && pixel[1] > 150 && pixel[2] > 200);
}

void test_determinism() {
  SoftwareBackend first;
  SoftwareBackend second;
  auto quad = full_quad(0.25F);
  const auto transform = Mat4::translation(0.1F, -0.2F, 0.0F);
  for (auto* backend : {&first, &second}) {
    backend->begin_frame(16, 16, Color{1, 2, 3, 255});
    DrawItem item;
    item.mesh = &quad;
    item.transform = transform;
    item.colour = Color{9, 8, 7, 255};
    backend->draw(item);
  }
  CHECK(first.resolve().rgba == second.resolve().rgba);
}

}  // namespace

int main() {

  try {
    test_clear_color();
    test_quad_fills_and_z_orders();
    test_texture_sampling();
    test_lit_shading_uses_view_normal();
    test_hair_luminance_tint_not_overwritten();
    test_glow_tint_formula();
    test_determinism();
    std::cout << "render tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "render tests failed: " << error.what() << '\n';
    return 1;
  }
}
