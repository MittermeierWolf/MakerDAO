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
  backend.draw(DrawItem{&near_quad, nullptr, Mat4{}, Color{0, 255, 0, 255}});
  backend.draw(DrawItem{&far, nullptr, Mat4{}, Color{255, 0, 0, 255}});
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
  backend.draw(DrawItem{&quad, &texture, Mat4{}, Color{255, 255, 255, 255}});
  const auto surface = backend.resolve();
  // Top-left texel (u,v < 0.5) is red.
  const auto* top_left = surface.pixel(0, 0);
  CHECK(top_left != nullptr);
  CHECK(top_left[0] == 255 && top_left[1] == 0 && top_left[2] == 0);
}

void test_determinism() {
  SoftwareBackend first;
  SoftwareBackend second;
  auto quad = full_quad(0.25F);
  const auto transform = Mat4::translation(0.1F, -0.2F, 0.0F);
  for (auto* backend : {&first, &second}) {
    backend->begin_frame(16, 16, Color{1, 2, 3, 255});
    backend->draw(DrawItem{&quad, nullptr, transform, Color{9, 8, 7, 255}});
  }
  CHECK(first.resolve().rgba == second.resolve().rgba);
}

}  // namespace

int main() {
  try {
    test_clear_color();
    test_quad_fills_and_z_orders();
    test_texture_sampling();
    test_determinism();
    std::cout << "render tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "render tests failed: " << error.what() << '\n';
    return 1;
  }
}
