#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>
#include <array>

#include "dao/platform/platform.hpp"
#include "dao/render/render.hpp"
#include "dao/render/vulkan.hpp"
#include "test_support.hpp"

using dao::render::Backend;
using dao::render::Color;
using dao::render::DrawItem;
using dao::render::Instance;
using dao::render::Mat4;
using dao::render::MeshData;
using dao::render::SoftwareBackend;
using dao::render::Texture;
using dao::render::Vertex;

namespace {


[[nodiscard]] MeshData quad() {
  MeshData mesh;
  mesh.vertices = {Vertex{-1.0F, -1.0F, 0.5F, 0.0F, 0.0F, 1.0F, 0.0F, 1.0F},
                   Vertex{1.0F, -1.0F, 0.5F, 0.0F, 0.0F, 1.0F, 1.0F, 1.0F},
                   Vertex{1.0F, 1.0F, 0.5F, 0.0F, 0.0F, 1.0F, 1.0F, 0.0F},
                   Vertex{-1.0F, 1.0F, 0.5F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F}};
  mesh.indices = {0, 1, 2, 0, 2, 3};
  return mesh;
}

[[nodiscard]] double mean_difference(const std::vector<std::uint8_t>& left,
                                     const std::vector<std::uint8_t>& right) {
  if (left.size() != right.size() || left.empty()) {
    return 255.0;
  }
  double total = 0.0;
  for (std::size_t index = 0; index < left.size(); ++index) {
    total += std::abs(static_cast<int>(left[index]) - static_cast<int>(right[index]));
  }
  return total / static_cast<double>(left.size());
}

[[nodiscard]] Mat4 clip_tile(float centre_x, float centre_y, float half_size) {
  Mat4 matrix{};
  matrix.m[0] = half_size;
  matrix.m[5] = half_size;
  matrix.m[10] = 1.0F;
  matrix.m[12] = centre_x;
  matrix.m[13] = centre_y;
  matrix.m[15] = 1.0F;
  return matrix;
}

[[nodiscard]] Mat4 test_look_at(const std::array<double, 3>& eye,
                                const std::array<double, 3>& target,
                                const std::array<double, 3>& up) {
  std::array<double, 3> forward{target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
  const double f_len = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1] +
                                 forward[2] * forward[2]);
  forward = {forward[0] / f_len, forward[1] / f_len, forward[2] / f_len};
  std::array<double, 3> right{forward[1] * up[2] - forward[2] * up[1],
                              forward[2] * up[0] - forward[0] * up[2],
                              forward[0] * up[1] - forward[1] * up[0]};
  const double r_len = std::sqrt(right[0] * right[0] + right[1] * right[1] +
                                 right[2] * right[2]);
  right = {right[0] / r_len, right[1] / r_len, right[2] / r_len};
  const std::array<double, 3> true_up{right[1] * forward[2] - right[2] * forward[1],
                                      right[2] * forward[0] - right[0] * forward[2],
                                      right[0] * forward[1] - right[1] * forward[0]};
  Mat4 view{};
  view.m[0] = static_cast<float>(right[0]);
  view.m[4] = static_cast<float>(right[1]);
  view.m[8] = static_cast<float>(right[2]);
  view.m[1] = static_cast<float>(true_up[0]);
  view.m[5] = static_cast<float>(true_up[1]);
  view.m[9] = static_cast<float>(true_up[2]);
  view.m[2] = static_cast<float>(-forward[0]);
  view.m[6] = static_cast<float>(-forward[1]);
  view.m[10] = static_cast<float>(-forward[2]);
  view.m[12] = static_cast<float>(-(right[0] * eye[0] + right[1] * eye[1] +
                                    right[2] * eye[2]));
  view.m[13] = static_cast<float>(-(true_up[0] * eye[0] + true_up[1] * eye[1] +
                                    true_up[2] * eye[2]));
  view.m[14] = static_cast<float>(forward[0] * eye[0] + forward[1] * eye[1] +
                                  forward[2] * eye[2]);
  return view;
}

[[nodiscard]] Mat4 test_perspective(double fov, double aspect, double near_plane,
                                    double far_plane) {
  const double f = 1.0 / std::tan(0.5 * fov);
  Mat4 projection{};
  projection.m[0] = static_cast<float>(f / aspect);
  projection.m[5] = static_cast<float>(f);
  projection.m[10] = static_cast<float>((far_plane + near_plane) / (near_plane - far_plane));
  projection.m[11] = -1.0F;
  projection.m[14] = static_cast<float>((2.0 * far_plane * near_plane) /
                                        (near_plane - far_plane));
  projection.m[15] = 0.0F;
  return projection;
}

}  // namespace

int main() {
  return dao::test::run("vulkan_render", [] {
    // The reference comparison is exact only with nearest sampling and no mips;
    // the default sampler is trilinear for on-screen quality.
    CHECK_MSG(dao::platform::set_environment_variable("DAO_VK_NEAREST", "1"),
              "cannot set DAO_VK_NEAREST");

    if (!dao::render::vulkan_available() && dao::render::create_vulkan_backend() == nullptr) {
      dao::test::skip("no device");
    }
    auto vulkan = dao::render::create_vulkan_backend();
    CHECK(vulkan != nullptr);
    CHECK(std::string(vulkan->name()) == "vulkan");

    auto mesh = quad();
    // Uniform texture: half-texel rounding cannot differ between rasterisers,
    // so the comparison isolates the pipeline itself.
    Texture texture;
    texture.width = 1;
    texture.height = 1;
    texture.rgba = {120, 90, 60, 255};

    // Flat shading path: no texture, no light, so the colour must land exactly.
    DrawItem flat;
    flat.mesh = &mesh;
    flat.colour = Color{200, 40, 40, 255};
    vulkan->begin_frame(64, 64, Color{50, 60, 70, 255});
    vulkan->draw(flat);
    const auto flat_surface = vulkan->resolve();
    const auto* flat_pixel = flat_surface.pixel(32, 32);
    CHECK(flat_pixel[0] >= 190 && flat_pixel[1] <= 50);
    // Both triangles of the quad must survive the depth test: with a collapsed
    // clip-space z only the first one lands, leaving half the quad missing.
    for (const auto& [x, y] : {std::pair<int, int>{12, 12}, {52, 12}, {12, 52}, {52, 52}}) {
      const auto* corner = flat_surface.pixel(x, y);
      CHECK(corner != nullptr);
      CHECK(corner[0] >= 190);
    }

    DrawItem item;
    item.mesh = &mesh;
    item.texture = &texture;
    item.lit = true;

    SoftwareBackend software;
    software.begin_frame(96, 96, Color{10, 20, 30, 255});
    software.draw(item);
    const auto reference = software.resolve();

    vulkan->begin_frame(96, 96, Color{10, 20, 30, 255});
    vulkan->draw(item);
    const auto rendered = vulkan->resolve();

    CHECK(rendered.width == 96 && rendered.height == 96);
    const auto difference = mean_difference(reference.rgba, rendered.rgba);
    std::cout << "vulkan vs software mean difference " << difference << '\n';
    CHECK(difference < 8.0);

    // Skinned path: every vertex fully weighted to a bone translated in x must
    // move by exactly that translation on both backends.
    MeshData skinned = quad();
    for (auto& vertex : skinned.vertices) {
      vertex.bones[0] = 0;
      vertex.weights[0] = 1.0F;
    }
    Mat4 palette[2] = {Mat4::translation(0.4F, 0.0F, 0.0F), Mat4{}};
    DrawItem skinned_item;
    skinned_item.mesh = &skinned;
    skinned_item.lit = true;
    skinned_item.colour = Color{80, 160, 240, 255};
    skinned_item.palette = palette;
    skinned_item.palette_size = 2;

    software.begin_frame(96, 96, Color{0, 0, 0, 255});
    software.draw(skinned_item);
    const auto software_skin = software.resolve();
    vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
    vulkan->draw(skinned_item);
    const auto vulkan_skin = vulkan->resolve();
    const auto skin_difference = mean_difference(software_skin.rgba, vulkan_skin.rgba);
    std::cout << "skinned mean difference " << skin_difference << '\n';
    CHECK(skin_difference < 2.0);
    // The quad shifted right, so the far-left column must be background.
    const auto* left = vulkan_skin.pixel(2, 48);
    CHECK(left != nullptr && left[0] == 0);

    // Instancing: two copies of the skinned quad, shifted left and right, in a
    // single draw call and with different palettes.
    Mat4 left_palette[2] = {Mat4::translation(-0.45F, 0.0F, 0.0F), Mat4{}};
    Mat4 right_palette[2] = {Mat4::translation(0.45F, 0.0F, 0.0F), Mat4{}};
    const std::array<Instance, 2> instances{
        Instance{Mat4{}, left_palette, 2},
        Instance{Mat4{}, right_palette, 2},
    };
    const Mat4 identity_vp;

    software.begin_frame(128, 96, Color{0, 0, 0, 255});
    software.draw_instanced(skinned, nullptr, identity_vp, Mat4{}, true,
                            Color{200, 120, 40, 255}, instances);
    const auto software_instances = software.resolve();
    vulkan->begin_frame(128, 96, Color{0, 0, 0, 255});
    vulkan->draw_instanced(skinned, nullptr, identity_vp, Mat4{}, true,
                           Color{200, 120, 40, 255}, instances);
    const auto vulkan_instances = vulkan->resolve();
    const auto instance_difference =
        mean_difference(software_instances.rgba, vulkan_instances.rgba);
    std::cout << "instanced mean difference " << instance_difference << '\n';
    CHECK(instance_difference < 2.0);
    // Both copies must be on screen.
    std::size_t covered = 0;
    for (std::int32_t y = 0; y < 96; ++y) {
      for (std::int32_t x = 0; x < 128; ++x) {
        const auto* pixel = vulkan_instances.pixel(x, y);
        if (pixel != nullptr && pixel[0] > 10) {
          ++covered;
        }
      }
    }
    std::cout << "instanced covered pixels " << covered << '\n';
    CHECK(covered > 4000);

    // Palette arena: 40 animated actors with 133 distinct bone matrices each
    // overflowed the old 16-slot arena; the last skinned draw (the player in
    // the shell) pointed past the storage buffer and vanished.
    {
      MeshData skinned_body = quad();
      for (auto& vertex : skinned_body.vertices) {
        vertex.bones[0] = 0;
        vertex.weights[0] = 1.0F;
      }
      std::vector<std::array<Mat4, 133>> actor_palettes(40);
      for (auto& actor_palette : actor_palettes) {
        actor_palette.fill(Mat4{});
        actor_palette[0] = Mat4::translation(0.2F, 0.0F, 0.0F);
      }
      std::array<Mat4, 133> target_palette{};
      target_palette.fill(Mat4{});
      target_palette[0] = Mat4::translation(0.0F, 0.0F, 0.0F);
      DrawItem actor;
      actor.mesh = &skinned_body;
      actor.lit = false;
      actor.colour = Color{120, 120, 120, 255};
      actor.palette_size = 133;
      actor.transform = Mat4::translation(10.0F, 0.0F, 0.0F);
      DrawItem target = actor;
      target.transform = Mat4{};
      target.colour = Color{80, 160, 240, 255};
      target.palette = target_palette.data();
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      for (auto& actor_palette : actor_palettes) {
        actor.palette = actor_palette.data();
        vulkan->draw(actor);
      }
      vulkan->draw(target);
      const auto visible_surface = vulkan->resolve();
      const auto* visible = visible_surface.pixel(48, 48);
      CHECK(visible != nullptr && visible[2] > 100);
    }

    // Many draws, each with its own texture: a level frame issues dozens of
    // batches, and the area viewer loses colours once it passes ~32 of them. Tile
    // the quads so every draw owns a distinct region and a wrong texture binding
    // cannot hide behind overlapping geometry.
    {
      std::vector<Texture> textures;
      textures.reserve(64);
      for (std::size_t index = 0; index < 64; ++index) {
        Texture tile;
        tile.width = 256;
        tile.height = 256;
        tile.rgba.resize(256 * 256 * 4);
        for (std::size_t pixel = 0; pixel < 256 * 256; ++pixel) {
          tile.rgba[pixel * 4 + 0] = static_cast<std::uint8_t>(30 + (index * 37) % 200);
          tile.rgba[pixel * 4 + 1] = static_cast<std::uint8_t>(30 + (index * 71) % 200);
          tile.rgba[pixel * 4 + 2] = static_cast<std::uint8_t>(30 + (index * 113) % 200);
          tile.rgba[pixel * 4 + 3] = 255;
        }
        textures.push_back(textures.empty() ? Texture{} : Texture{});
        textures.back() = tile;
      }

      for (const int count : {4, 16, 32, 40, 56, 64}) {
        const int columns = 8;
        software.begin_frame(256, 256, Color{0, 0, 0, 255});
        vulkan->begin_frame(256, 256, Color{0, 0, 0, 255});
        for (int index = 0; index < count; ++index) {
          const int column = index % columns;
          const int row = index / columns;
          DrawItem tile_item;
          tile_item.mesh = &mesh;
          tile_item.texture = &textures[static_cast<std::size_t>(index)];
          tile_item.lit = false;
          tile_item.transform = clip_tile((static_cast<float>(column) - 3.5F) * 0.24F,
                                          (static_cast<float>(row) - 2.0F) * 0.24F, 0.11F);
          software.draw(tile_item);
          vulkan->draw(tile_item);
        }
        const auto software_tiles = software.resolve();
        const auto vulkan_tiles = vulkan->resolve();
        const auto tile_difference =
            mean_difference(software_tiles.rgba, vulkan_tiles.rgba);
        std::cout << "tiled draws " << count << " mean difference " << tile_difference << '\n';
        CHECK(tile_difference < 8.0);
      }
    }

    // Address reuse: chargen rebuilds destroy a body and allocate the next one
    // at the same heap addresses. A texture or mesh object replaced at an
    // already-cached address must upload its new contents, not reuse stale GPU
    // resources keyed by pointer.
    {
      alignas(Texture) unsigned char texture_storage[sizeof(Texture)];
      auto* reused = new (texture_storage) Texture();
      reused->width = 2;
      reused->height = 2;
      reused->mipmaps = false;
      reused->rgba = {220, 30, 30, 255, 220, 30, 30, 255, 220, 30, 30, 255,
                      220, 30, 30, 255};
      DrawItem red_item;
      red_item.mesh = &mesh;
      red_item.texture = reused;
      red_item.lit = false;
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(red_item);
      const auto red_surface = vulkan->resolve();
      const auto* red_pixel = red_surface.pixel(16, 16);
      CHECK(red_pixel != nullptr && red_pixel[0] > 180 && red_pixel[2] < 80);
      reused->~Texture();

      auto* replaced = new (texture_storage) Texture();
      replaced->width = 2;
      replaced->height = 2;
      replaced->mipmaps = false;
      replaced->rgba = {30, 30, 220, 255, 30, 30, 220, 255, 30, 30, 220, 255,
                        30, 30, 220, 255};
      CHECK(replaced == reused);
      DrawItem blue_item = red_item;
      blue_item.texture = replaced;
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(blue_item);
      const auto blue_surface = vulkan->resolve();
      const auto* blue_pixel = blue_surface.pixel(16, 16);
      CHECK(blue_pixel != nullptr && blue_pixel[2] > 180 && blue_pixel[0] < 80);
      replaced->~Texture();
    }
    {
      alignas(MeshData) unsigned char mesh_storage[sizeof(MeshData)];
      auto* reused_mesh = new (mesh_storage) MeshData(quad());
      DrawItem left_item;
      left_item.mesh = reused_mesh;
      left_item.lit = false;
      left_item.colour = Color{220, 220, 220, 255};
      left_item.transform = clip_tile(-0.5F, 0.0F, 0.25F);
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(left_item);
      const auto left_surface = vulkan->resolve();
      const auto* left_pixel = left_surface.pixel(8, 16);
      const auto* right_pixel = left_surface.pixel(24, 16);
      CHECK(left_pixel != nullptr && left_pixel[0] > 180);
      CHECK(right_pixel != nullptr && right_pixel[0] < 30);
      reused_mesh->~MeshData();

      auto* replaced_mesh = new (mesh_storage) MeshData(quad());
      CHECK(replaced_mesh == reused_mesh);
      DrawItem right_item = left_item;
      right_item.mesh = replaced_mesh;
      right_item.transform = clip_tile(0.5F, 0.0F, 0.25F);
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(right_item);
      const auto right_surface = vulkan->resolve();
      const auto* moved_left = right_surface.pixel(8, 16);
      const auto* moved_right = right_surface.pixel(24, 16);
      CHECK(moved_left != nullptr && moved_left[0] < 30);
      CHECK(moved_right != nullptr && moved_right[0] > 180);
      replaced_mesh->~MeshData();
    }

    // Coplanar draws: two quads at identical depth. Whichever wins decides
    // whether the backends agree on the depth tie-break, which matters for the
    // snow patches in the area viewer.
    {
      DrawItem first;
      first.mesh = &mesh;
      first.lit = false;
      first.colour = Color{220, 30, 30, 255};
      DrawItem second = first;
      second.colour = Color{30, 220, 30, 255};

      software.begin_frame(64, 64, Color{0, 0, 0, 255});
      software.draw(first);
      software.draw(second);
      const auto software_coplanar = software.resolve();

      vulkan->begin_frame(64, 64, Color{0, 0, 0, 255});
      vulkan->draw(first);
      vulkan->draw(second);
      const auto vulkan_coplanar = vulkan->resolve();

      const auto centre_software = software_coplanar.pixel(32, 32);
      const auto centre_vulkan = vulkan_coplanar.pixel(32, 32);
      std::cout << "coplanar software rgb " << static_cast<int>(centre_software[0]) << ' '
                << static_cast<int>(centre_software[1]) << ' '
                << static_cast<int>(centre_software[2]) << " vulkan "
                << static_cast<int>(centre_vulkan[0]) << ' '
                << static_cast<int>(centre_vulkan[1]) << ' '
                << static_cast<int>(centre_vulkan[2]) << '\n';
      CHECK(centre_software[0] == centre_vulkan[0]);
      CHECK(centre_software[1] == centre_vulkan[1]);
    }

    // Hover glow (mml_vTintColor): both backends apply
    // (1 - a) * saturate(colour / (1 - tint.rgb)) after lighting.
    {
      DrawItem glow_item;
      glow_item.mesh = &mesh;
      glow_item.lit = false;
      glow_item.colour = Color{100, 150, 200, 255};
      glow_item.glow[0] = 120.0F / 255.0F;
      glow_item.glow[1] = 100.0F / 255.0F;
      glow_item.glow[2] = 50.0F / 255.0F;
      glow_item.glow[3] = 0.0F;
      software.begin_frame(32, 32, Color{0, 0, 0, 255});
      software.draw(glow_item);
      const auto software_glow = software.resolve();
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(glow_item);
      const auto vulkan_glow = vulkan->resolve();
      const auto centre_software = software_glow.pixel(16, 16);
      const auto centre_vulkan = vulkan_glow.pixel(16, 16);
      CHECK(centre_software != nullptr && centre_vulkan != nullptr);
      std::cout << "glow software rgb " << static_cast<int>(centre_software[0]) << ' '
                << static_cast<int>(centre_software[1]) << ' '
                << static_cast<int>(centre_software[2]) << " vulkan "
                << static_cast<int>(centre_vulkan[0]) << ' '
                << static_cast<int>(centre_vulkan[1]) << ' '
                << static_cast<int>(centre_vulkan[2]) << '\n';
      CHECK(std::abs(static_cast<int>(centre_software[0]) -
                     static_cast<int>(centre_vulkan[0])) <= 2);
      CHECK(std::abs(static_cast<int>(centre_software[1]) -
                     static_cast<int>(centre_vulkan[1])) <= 2);
      CHECK(std::abs(static_cast<int>(centre_software[2]) -
                     static_cast<int>(centre_vulkan[2])) <= 2);
      CHECK(centre_software[0] > 100 && centre_software[1] > 150 &&
            centre_software[2] > 200);
    }

    // Additive particle cards (original vfx0_addv.psh): the blend is
    // SRC_ALPHA/ONE with alpha clamped to max(rgb). A white RGB texture whose
    // shape lives only in alpha (dot_blur.dds) must therefore stay a disc and
    // never paint its opaque quad as a white square.
    {
      Texture disc;
      disc.width = 64;
      disc.height = 64;
      disc.rgba.assign(64 * 64 * 4, 255);
      for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
          const bool inner = x >= 20 && x < 44 && y >= 20 && y < 44;
          disc.rgba[(y * 64 + x) * 4 + 3] = inner ? 255 : 0;
        }
      }
      DrawItem card;
      card.mesh = &mesh;
      card.texture = &disc;
      card.lit = false;
      card.blend = dao::render::Blend::Additive;
      card.depth_test = false;
      card.colour = Color{255, 255, 255, 255};
      software.begin_frame(64, 64, Color{0, 0, 0, 255});
      software.draw(card);
      const auto software_card = software.resolve();
      const auto* software_centre = software_card.pixel(32, 32);
      const auto* software_corner = software_card.pixel(8, 8);
      CHECK(software_centre != nullptr && software_corner != nullptr);
      CHECK(software_centre[0] > 240 && software_centre[1] > 240 && software_centre[2] > 240);
      CHECK(software_corner[0] < 4 && software_corner[1] < 4 && software_corner[2] < 4);
      vulkan->begin_frame(64, 64, Color{0, 0, 0, 255});
      vulkan->draw(card);
      const auto card_frame = vulkan->resolve();
      const auto* card_centre = card_frame.pixel(32, 32);
      const auto* card_corner = card_frame.pixel(8, 8);
      CHECK(card_centre != nullptr && card_corner != nullptr);
      std::cout << "additive card centre " << static_cast<int>(card_centre[0]) << ' '
                << static_cast<int>(card_centre[1]) << ' ' << static_cast<int>(card_centre[2])
                << " corner " << static_cast<int>(card_corner[0]) << ' '
                << static_cast<int>(card_corner[1]) << ' ' << static_cast<int>(card_corner[2])
                << '\n';
      CHECK(card_centre[0] > 240 && card_centre[1] > 240 && card_centre[2] > 240);
      CHECK(card_corner[0] < 4 && card_corner[1] < 4 && card_corner[2] < 4);
    }

    // A mutable texture edited in place must re-upload when its revision bumps
    // (the pause-menu overlay).  Size changes on the same pointer must also
    // refresh the cached image/view instead of sampling stale contents.
    {
      Texture live;
      live.width = 1;
      live.height = 1;
      live.rgba = {220, 20, 20, 255};
      live.mipmaps = false;
      DrawItem live_item;
      live_item.mesh = &mesh;
      live_item.texture = &live;
      live_item.lit = false;
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(live_item);
      const auto red = vulkan->resolve();
      CHECK(red.pixel(16, 16) != nullptr && red.pixel(16, 16)[0] > 180);

      live.rgba = {20, 20, 220, 255};
      live.revision = 1;
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(live_item);
      const auto blue = vulkan->resolve();
      CHECK(blue.pixel(16, 16) != nullptr && blue.pixel(16, 16)[2] > 180);

      live.width = 2;
      live.height = 2;
      live.rgba = {20, 220, 20, 255, 20, 220, 20, 255,
                   20, 220, 20, 255, 20, 220, 20, 255};
      live.revision = 2;
      vulkan->begin_frame(32, 32, Color{0, 0, 0, 255});
      vulkan->draw(live_item);
      const auto green = vulkan->resolve();
      CHECK(green.pixel(16, 16) != nullptr && green.pixel(16, 16)[1] > 180);
    }

    // HDR post chain: world-lit scene, deferred display-space overlay, and
    // runtime MSAA sample-count changes must all resolve without device loss.
    {
      struct SettingsGuard {
        Backend* backend;
        ~SettingsGuard() { backend->set_render_settings(dao::render::RenderSettings{}); }
      } guard{vulkan.get()};
      dao::render::RenderSettings settings;
      settings.post_process = true;
      settings.framebuffer_effects = false;  // isolate the display transform
      settings.gamma = 0.5F;
      settings.antialiasing = 0;
      vulkan->set_render_settings(settings);

      DrawItem lit;
      lit.mesh = &mesh;
      lit.lit = false;
      lit.world_lit = true;
      lit.world = Mat4{};
      lit.lighting.count = 0;
      lit.lighting.ambient[0] = 0.5F;
      lit.lighting.ambient[1] = 0.5F;
      lit.lighting.ambient[2] = 0.5F;
      lit.lighting.ambient[3] = 1.0F;
      lit.colour = Color{200, 150, 100, 255};

      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(lit);
      const auto hdr_frame = vulkan->resolve();
      const auto* hdr_centre = hdr_frame.pixel(48, 48);
      CHECK(hdr_centre != nullptr);
      std::cout << "post chain centre rgb " << static_cast<int>(hdr_centre[0]) << ' '
                << static_cast<int>(hdr_centre[1]) << ' ' << static_cast<int>(hdr_centre[2])
                << '\n';
      // Linear ambient-shaded colour through the calibrated display curve.
      CHECK(hdr_centre[0] > 115 && hdr_centre[0] < 165);
      CHECK(hdr_centre[1] > 80 && hdr_centre[1] < 120);
      CHECK(hdr_centre[2] > 45 && hdr_centre[2] < 90);

      // Screen-space alpha overlay (HUD) must stay display-space after the
      // composite instead of being tonemapped with the scene.
      DrawItem overlay;
      overlay.mesh = &mesh;
      overlay.lit = false;
      overlay.colour = Color{220, 40, 40, 255};
      overlay.blend = dao::render::Blend::Alpha;
      overlay.depth_test = false;
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(lit);
      vulkan->draw(overlay);
      const auto overlay_frame = vulkan->resolve();
      const auto* overlay_centre = overlay_frame.pixel(48, 48);
      CHECK(overlay_centre != nullptr);
      std::cout << "post overlay centre rgb " << static_cast<int>(overlay_centre[0]) << ' '
                << static_cast<int>(overlay_centre[1]) << ' '
                << static_cast<int>(overlay_centre[2]) << '\n';
      CHECK(std::abs(static_cast<int>(overlay_centre[0]) - 220) <= 2);
      CHECK(std::abs(static_cast<int>(overlay_centre[1]) - 40) <= 2);
      CHECK(std::abs(static_cast<int>(overlay_centre[2]) - 40) <= 2);

      // Switching anti-aliasing mid-run recreates the scene target/pipelines;
      // the uniform surface colour must stay identical.
      settings.antialiasing = 2;  // 4x MSAA
      vulkan->set_render_settings(settings);
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(lit);
      const auto msaa_frame = vulkan->resolve();
      const auto* msaa_centre = msaa_frame.pixel(48, 48);
      CHECK(msaa_centre != nullptr);
      CHECK(std::abs(static_cast<int>(msaa_centre[0]) - static_cast<int>(hdr_centre[0])) <= 2);
      CHECK(std::abs(static_cast<int>(msaa_centre[1]) - static_cast<int>(hdr_centre[1])) <= 2);
      CHECK(std::abs(static_cast<int>(msaa_centre[2]) - static_cast<int>(hdr_centre[2])) <= 2);

      // Bloom chain enabled (default framebuffer effects) must not crash or
      // produce black/NaN pixels.
      settings.framebuffer_effects = true;
      vulkan->set_render_settings(settings);
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(lit);
      const auto bloom_frame = vulkan->resolve();
      const auto* bloom_centre = bloom_frame.pixel(48, 48);
      CHECK(bloom_centre != nullptr && bloom_centre[0] > 60 && bloom_centre[1] > 40 &&
            bloom_centre[2] > 20);
    }

    // Runtime shadow map: a caster quad above the ground darkens the ground
    // behind it (downward sun); with no caster the same frame stays lit.
    {
      auto make_ground = [](float half, float y) {
        MeshData ground;
        ground.vertices = {Vertex{-half, y, half, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F},
                           Vertex{half, y, half, 0.0F, 1.0F, 0.0F, 1.0F, 0.0F},
                           Vertex{half, y, -half, 0.0F, 1.0F, 0.0F, 1.0F, 1.0F},
                           Vertex{-half, y, -half, 0.0F, 1.0F, 0.0F, 0.0F, 1.0F}};
        ground.indices = {0, 1, 2, 0, 2, 3};
        return ground;
      };
      auto ground = make_ground(4.0F, 0.0F);
      auto caster = make_ground(0.35F, 1.0F);
      const auto view = test_look_at({0.0, 4.0, 4.0}, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
      const auto projection = test_perspective(1.0, 1.0, 0.1, 100.0);
      const auto view_projection = Mat4::multiply(projection, view);
      dao::render::ShadowSettings shadow{};
      shadow.enabled = true;
      shadow.direction[0] = 0.0F;
      shadow.direction[1] = -1.0F;
      shadow.direction[2] = 0.0F;
      shadow.view_projection = view_projection;
      shadow.near_end = 7.0F;
      shadow.far_end = 20.0F;
      shadow.map_size = 256;
      shadow.blur_width = 0.35F;
      DrawItem ground_item;
      ground_item.mesh = &ground;
      ground_item.lit = true;
      ground_item.world_lit = true;
      ground_item.world = Mat4{};
      ground_item.colour = Color{255, 255, 255, 255};
      ground_item.lighting.count = 0;
      ground_item.lighting.ambient[0] = ground_item.lighting.ambient[1] =
          ground_item.lighting.ambient[2] = 0.25F;
      ground_item.lighting.ambient[3] = 1.0F;
      ground_item.lighting.sun_direction[0] = 0.0F;
      ground_item.lighting.sun_direction[1] = -1.0F;
      ground_item.lighting.sun_direction[2] = 0.0F;
      ground_item.lighting.sun_colour[0] = ground_item.lighting.sun_colour[1] =
          ground_item.lighting.sun_colour[2] = 1.0F;
      ground_item.lighting.sun_colour[3] = 1.0F;
      ground_item.receive_shadow = true;
      ground_item.transform = view_projection;
      DrawItem caster_item;
      caster_item.mesh = &caster;
      caster_item.lit = false;
      caster_item.colour = Color{0, 0, 0, 255};
      caster_item.cast_shadow = true;
      caster_item.transform = view_projection;

      vulkan->set_shadow_settings(shadow);
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(ground_item);
      const auto lit_frame = vulkan->resolve();
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(caster_item);
      vulkan->draw(ground_item);
      const auto shadowed_frame = vulkan->resolve();
      const auto* lit_center = lit_frame.pixel(48, 48);
      const auto* shadowed_center = shadowed_frame.pixel(48, 48);
      CHECK(lit_center != nullptr && shadowed_center != nullptr);
      std::cout << "shadow lit centre " << static_cast<int>(lit_center[0]) << " shadowed "
                << static_cast<int>(shadowed_center[0]) << '\n';
      CHECK(lit_center[0] > 100);
      CHECK(static_cast<int>(lit_center[0]) - static_cast<int>(shadowed_center[0]) > 30);

      // Disabled shadows keep the unshadowed result even with a caster.
      shadow.enabled = false;
      vulkan->set_shadow_settings(shadow);
      vulkan->begin_frame(96, 96, Color{0, 0, 0, 255});
      vulkan->draw(caster_item);
      vulkan->draw(ground_item);
      const auto disabled_frame = vulkan->resolve();
      const auto* disabled_center = disabled_frame.pixel(48, 48);
      CHECK(disabled_center != nullptr);
      CHECK(std::abs(static_cast<int>(disabled_center[0]) -
                     static_cast<int>(lit_center[0])) <= 3);
    }

    // An empty frame must still match the clear colour on both backends.
    vulkan->begin_frame(32, 32, Color{7, 8, 9, 255});
    const auto cleared = vulkan->resolve();
    const auto* pixel = cleared.pixel(5, 5);
    CHECK(pixel != nullptr);
    CHECK(std::abs(static_cast<int>(pixel[0]) - 7) <= 1);
    CHECK(std::abs(static_cast<int>(pixel[1]) - 8) <= 1);
    CHECK(std::abs(static_cast<int>(pixel[2]) - 9) <= 1);

  });
}
