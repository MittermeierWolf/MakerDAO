// Minimal textured triangle renderer for a single Dragon Age model.
//
// This is the "first rendered scene" viewer: it loads one model hierarchy
// (``.mmh``) and its mesh (``.msh``), assembles the renderable geometry,
// resolves each sub-mesh's material (``.mao``) and its diffuse texture
// (``.dds``), decodes the texture to RGBA and rasterizes the model with a
// software z-buffer, a headlight and nearest-neighbour sampling.
//
// The core runtime stays headless; this tool is the presentation layer and is
// the only binary linked against SDL2.
//
// Usage:
//   dao-view <root> --model <base-name>              (interactive window)
//   dao-view <root> --model <base-name> --offscreen out.bmp [--width W --height H]

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <SDL.h>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/render/dds.hpp"
#include "dao/world/material.hpp"
#include "dao/world/model.hpp"
#include "dao/world/animation.hpp"
#include "dao/world/cub.hpp"
#include "dao/world/cutscene.hpp"
#include "dao/world/skinning.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

struct Vec3 {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;
};

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
};

struct Camera {
  float yaw = 0.6F;
  float pitch = 0.35F;
  float distance = 1.0F;
  float center_x = 0.0F;
  float center_y = 0.0F;
  float center_z = 0.0F;
  float focal = 400.0F;
};

struct MaterialTexture {
  Image image;
};

/// Rotate a point/vector by the camera orientation (pitch then yaw).
Vec3 rotate(const Camera& camera, Vec3 point) {
  const float cy = std::cos(camera.yaw);
  const float sy = std::sin(camera.yaw);
  const float cx = std::cos(camera.pitch);
  const float sx = std::sin(camera.pitch);
  // pitch around X.
  const float y1 = point.y * cx - point.z * sx;
  const float z1 = point.y * sx + point.z * cx;
  point.y = y1;
  point.z = z1;
  // yaw around Y.
  const float x2 = point.x * cy + point.z * sy;
  const float z2 = -point.x * sy + point.z * cy;
  point.x = x2;
  point.z = z2;
  return point;
}

struct Scene {
  dao::world::RenderModel model;
  std::vector<MaterialTexture> materials;  // indexed like model.submeshes
};

[[nodiscard]] MaterialTexture load_texture(const ResourceManager& manager,
                                           std::string_view material_name) {
  MaterialTexture result;
  const auto material_resolution = manager.resolve(std::string(material_name) + ".mao");
  if (!material_resolution.winner) {
    return result;
  }
  const auto& material_candidate = *material_resolution.winner;
  if (material_candidate.version && *material_candidate.version == "V2.2") {
    return result;
  }
  const auto material_bytes = dao::content::read_entry_payload(
      manager.root() / material_candidate.container, material_candidate.name);
  const auto material = dao::world::parse_mao(material_bytes, material_candidate.name);
  const auto* diffuse = material.diffuse_resname();
  if (diffuse == nullptr) {
    return result;
  }
  const auto texture_resolution = manager.resolve(*diffuse);
  if (!texture_resolution.winner) {
    return result;
  }
  const auto& texture_candidate = *texture_resolution.winner;
  if (texture_candidate.version && *texture_candidate.version == "V2.2") {
    return result;
  }
  const auto texture_bytes = dao::content::read_entry_payload(
      manager.root() / texture_candidate.container, texture_candidate.name);
  const auto texture = dao::render::parse_dds(texture_bytes, texture_candidate.name);
  result.image.width = static_cast<int>(texture.header.width);
  result.image.height = static_cast<int>(texture.header.height);
  result.image.rgba = dao::render::decode_rgba8(texture);
  return result;
}

[[nodiscard]] Scene load_scene(const ResourceManager& manager, std::string_view model_base,
                               std::string_view pose_mode, std::string_view anim_name,
                               double anim_time) {
  const auto mmh_name = std::string(model_base) + ".mmh";
  const auto mmh_resolution = manager.resolve(mmh_name);
  if (!mmh_resolution.winner) {
    throw std::runtime_error("model hierarchy not found: " + mmh_name);
  }
  const auto& mmh_candidate = *mmh_resolution.winner;
  if (mmh_candidate.version && *mmh_candidate.version == "V2.2") {
    throw std::runtime_error("model hierarchy is in protected V2.2 content");
  }
  const auto mmh_bytes = dao::content::read_entry_payload(manager.root() / mmh_candidate.container,
                                                          mmh_candidate.name);
  const auto hierarchy = dao::world::parse_mmh(mmh_bytes, mmh_candidate.name);
  if (hierarchy.mesh_name.empty()) {
    throw std::runtime_error("model hierarchy has no mesh reference");
  }
  const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
  if (!mesh_resolution.winner) {
    throw std::runtime_error("mesh not found: " + hierarchy.mesh_name);
  }
  const auto& mesh_candidate = *mesh_resolution.winner;
  const auto msh_bytes = dao::content::read_entry_payload(
      manager.root() / mesh_candidate.container, mesh_candidate.name);
  const auto mesh = dao::world::parse_msh(msh_bytes, mesh_candidate.name);

  Scene scene;
  scene.model = dao::world::build_render_model(mesh, hierarchy);

  // Deform the vertices with the skeleton when a pose or animation is requested.
  if (!anim_name.empty() || pose_mode != "bind") {
    const auto skeleton = dao::world::parse_skeleton(mmh_bytes, mmh_candidate.name);
    if (skeleton.bone_count > 0) {
      std::vector<dao::physics::Pose> worlds;
      if (!anim_name.empty()) {
        const auto anim_resolution = manager.resolve(std::string(anim_name));
        if (!anim_resolution.winner) {
          throw std::runtime_error("animation not found: " + std::string(anim_name));
        }
        const auto& anim_candidate = *anim_resolution.winner;
        const auto anim_bytes = dao::content::read_entry_payload(
            manager.root() / anim_candidate.container, anim_candidate.name);
        const auto animation = dao::world::parse_ani(anim_bytes, anim_candidate.name);
        worlds = dao::world::node_world_poses(
            skeleton, dao::world::sample_poses(animation, skeleton, anim_time));
        std::cout << "animation " << animation.name << " t=" << anim_time << "/"
                  << animation.length << '\n';
      } else if (pose_mode == "demo") {
        worlds = dao::world::node_world_poses(skeleton, dao::world::demo_pose_local(skeleton));
      }
      const auto skin = dao::world::read_skin_data(mesh);
      const auto deformed = dao::world::deform(scene.model, skin, hierarchy, skeleton, worlds);
      const auto normals = dao::world::deform_normals(scene.model, skin, hierarchy, skeleton, worlds);
      for (std::size_t submesh_index = 0;
           submesh_index < scene.model.submeshes.size() && submesh_index < deformed.size();
           ++submesh_index) {
        auto& vertices = scene.model.submeshes[submesh_index].vertices;
        const auto& positions = deformed[submesh_index];
        const auto* normals_sub = submesh_index < normals.size() ? &normals[submesh_index] : nullptr;
        for (std::size_t vertex = 0; vertex < vertices.size() && vertex * 3 + 2 < positions.size();
             ++vertex) {
          vertices[vertex].px = positions[vertex * 3];
          vertices[vertex].py = positions[vertex * 3 + 1];
          vertices[vertex].pz = positions[vertex * 3 + 2];
          if (normals_sub != nullptr && vertex * 3 + 2 < normals_sub->size()) {
            vertices[vertex].nx = (*normals_sub)[vertex * 3];
            vertices[vertex].ny = (*normals_sub)[vertex * 3 + 1];
            vertices[vertex].nz = (*normals_sub)[vertex * 3 + 2];
          }
        }
      }
    }
  }

  scene.materials.reserve(scene.model.submeshes.size());
  for (const auto& submesh : scene.model.submeshes) {
    scene.materials.push_back(submesh.material.empty()
                                  ? MaterialTexture{}
                                  : load_texture(manager, submesh.material));
  }
  return scene;
}

/// Lay several loaded models out side by side (left to right) into one scene so
/// they can be rendered together. Each model keeps its own materials.
[[nodiscard]] Scene combine(std::vector<Scene> scenes, float gap) {
  Scene combined;
  combined.model.name = "scene";
  float cursor = 0.0F;
  for (auto& scene : scenes) {
    if (scene.model.submeshes.empty()) {
      continue;
    }
    float min_x = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float min_y = std::numeric_limits<float>::max();
    float max_y = std::numeric_limits<float>::lowest();
    float min_z = std::numeric_limits<float>::max();
    float max_z = std::numeric_limits<float>::lowest();
    for (const auto& submesh : scene.model.submeshes) {
      for (const auto& vertex : submesh.vertices) {
        min_x = std::min(min_x, vertex.px);
        max_x = std::max(max_x, vertex.px);
        min_y = std::min(min_y, vertex.py);
        max_y = std::max(max_y, vertex.py);
        min_z = std::min(min_z, vertex.pz);
        max_z = std::max(max_z, vertex.pz);
      }
    }
    // Normalise each model to unit height and stand it on z = 0 so a mixed
    // lineup of animals and props reads at a comparable size.
    float height = max_z - min_z;
    if (height <= 1e-6F) {
      height = 1.0F;
    }
    const float scale = 1.0F / height;
    const float center_x = 0.5F * (min_x + max_x);
    const float center_y = 0.5F * (min_y + max_y);
    for (auto& submesh : scene.model.submeshes) {
      for (auto& vertex : submesh.vertices) {
        vertex.px = (vertex.px - center_x) * scale + cursor;
        vertex.py = (vertex.py - center_y) * scale;
        vertex.pz = (vertex.pz - min_z) * scale;
      }
    }
    for (std::size_t index = 0; index < scene.model.submeshes.size(); ++index) {
      combined.model.submeshes.push_back(std::move(scene.model.submeshes[index]));
      if (index < scene.materials.size()) {
        combined.materials.push_back(std::move(scene.materials[index]));
      } else {
        combined.materials.push_back(MaterialTexture{});
      }
    }
    cursor += (max_x - min_x) * scale + gap;
  }
  return combined;
}

/// Merge models without moving them: assembled body parts share one skeleton
/// space, so their raw bind coordinates already line up.
[[nodiscard]] Scene merge_parts(std::vector<Scene> scenes) {
  Scene combined;
  combined.model.name = "parts";
  for (auto& scene : scenes) {
    for (auto& submesh : scene.model.submeshes) {
      // Part skeletons are authored Y-up; the viewer is Z-up.
      for (auto& vertex : submesh.vertices) {
        const float y = vertex.py;
        vertex.py = vertex.pz;
        vertex.pz = -y;
        const float ny = vertex.ny;
        vertex.ny = vertex.nz;
        vertex.nz = -ny;
      }
    }
    for (std::size_t index = 0; index < scene.model.submeshes.size(); ++index) {
      combined.model.submeshes.push_back(std::move(scene.model.submeshes[index]));
      if (index < scene.materials.size()) {
        combined.materials.push_back(std::move(scene.materials[index]));
      } else {
        combined.materials.push_back(MaterialTexture{});
      }
    }
  }
  return combined;
}

void compute_camera(const Scene& scene, int height, Camera& camera) {
  Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
               std::numeric_limits<float>::max()};
  Vec3 maximum{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
               std::numeric_limits<float>::lowest()};
  for (const auto& submesh : scene.model.submeshes) {
    for (const auto& vertex : submesh.vertices) {
      minimum.x = std::min(minimum.x, vertex.px);
      minimum.y = std::min(minimum.y, vertex.py);
      minimum.z = std::min(minimum.z, vertex.pz);
      maximum.x = std::max(maximum.x, vertex.px);
      maximum.y = std::max(maximum.y, vertex.py);
      maximum.z = std::max(maximum.z, vertex.pz);
    }
  }
  camera.center_x = (minimum.x + maximum.x) * 0.5F;
  camera.center_y = (minimum.y + maximum.y) * 0.5F;
  camera.center_z = (minimum.z + maximum.z) * 0.5F;
  const float extent = std::max({maximum.x - minimum.x, maximum.y - minimum.y,
                                 maximum.z - minimum.z, 1e-3F});
  camera.distance = extent * 2.2F;
  camera.focal = static_cast<float>(height) * 1.4F;
}

struct Projected {
  float x = 0.0F;
  float y = 0.0F;
  float depth = 0.0F;
  float u = 0.0F;
  float v = 0.0F;
  float light = 0.0F;
};

[[nodiscard]] Projected project(const Camera& camera, const dao::world::RenderVertex& vertex,
                                float cx, float cy) {
  Vec3 position{vertex.px - camera.center_x, vertex.py - camera.center_y,
                vertex.pz - camera.center_z};
  position = rotate(camera, position);
  float depth = camera.distance - position.z;
  if (depth <= 1e-4F) {
    depth = 1e-4F;
  }
  const float inverse = camera.focal / depth;
  Projected result;
  result.x = cx + position.x * inverse;
  result.y = cy - position.y * inverse;
  result.depth = depth;
  result.u = vertex.u;
  result.v = vertex.v;

  Vec3 normal{vertex.nx, vertex.ny, vertex.nz};
  const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
  if (length > 1e-5F) {
    normal.x /= length;
    normal.y /= length;
    normal.z /= length;
  }
  normal = rotate(camera, normal);
  result.light = 0.25F + 0.75F * std::max(0.0F, normal.z);
  return result;
}

[[nodiscard]] std::array<std::uint8_t, 4> sample(const Image& image, int x, int y) {
  if (image.width == 0 || image.height == 0) {
    return {200, 200, 200, 255};
  }
  x = std::clamp(x, 0, image.width - 1);
  y = std::clamp(y, 0, image.height - 1);
  const std::size_t offset = static_cast<std::size_t>(y) * image.width * 4 + x * 4;
  return {image.rgba[offset], image.rgba[offset + 1], image.rgba[offset + 2],
          image.rgba[offset + 3]};
}

void rasterize(const Scene& scene, const Camera& camera, std::uint32_t* pixels, float* zbuffer,
               int width, int height) {
  const float cx = static_cast<float>(width) * 0.5F;
  const float cy = static_cast<float>(height) * 0.5F;
  for (std::size_t submesh_index = 0; submesh_index < scene.model.submeshes.size();
       ++submesh_index) {
    const auto& submesh = scene.model.submeshes[submesh_index];
    const auto& texture = scene.materials[submesh_index].image;
    std::vector<Projected> projected(submesh.vertices.size());
    for (std::size_t index = 0; index < submesh.vertices.size(); ++index) {
      projected[index] = project(camera, submesh.vertices[index], cx, cy);
    }
    for (std::size_t index = 0; index + 2 < submesh.indices.size(); index += 3) {
      const auto i0 = submesh.indices[index];
      const auto i1 = submesh.indices[index + 1];
      const auto i2 = submesh.indices[index + 2];
      const auto& a = projected[i0];
      const auto& b = projected[i1];
      const auto& c = projected[i2];

      const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
      if (std::fabs(area) < 1e-5F) {
        continue;
      }
      // Perspective-correct interpolation: interpolate attribute/depth and
      // 1/depth, then divide. Linear screen-space interpolation (affine) warps
      // textures on triangles that span depth.
      const float inv_a = 1.0F / a.depth;
      const float inv_b = 1.0F / b.depth;
      const float inv_c = 1.0F / c.depth;
      const float min_x = std::max(0.0F, std::min({a.x, b.x, c.x}));
      const float max_x = std::min(static_cast<float>(width - 1), std::max({a.x, b.x, c.x}));
      const float min_y = std::max(0.0F, std::min({a.y, b.y, c.y}));
      const float max_y = std::min(static_cast<float>(height - 1), std::max({a.y, b.y, c.y}));

      for (int py = static_cast<int>(std::floor(min_y)); py <= static_cast<int>(std::ceil(max_y));
           ++py) {
        for (int px = static_cast<int>(std::floor(min_x));
             px <= static_cast<int>(std::ceil(max_x)); ++px) {
          const float x = static_cast<float>(px) + 0.5F;
          const float y = static_cast<float>(py) + 0.5F;
          const float w0 = ((b.x - x) * (c.y - y) - (b.y - y) * (c.x - x)) / area;
          const float w1 = ((c.x - x) * (a.y - y) - (c.y - y) * (a.x - x)) / area;
          const float w2 = 1.0F - w0 - w1;
          if (w0 < 0.0F || w1 < 0.0F || w2 < 0.0F) {
            continue;
          }
          const float depth = w0 * a.depth + w1 * b.depth + w2 * c.depth;
          const std::size_t offset = static_cast<std::size_t>(py) * width + px;
          if (zbuffer[offset] <= depth) {
            continue;
          }
          zbuffer[offset] = depth;
          const float inv_z = w0 * inv_a + w1 * inv_b + w2 * inv_c;
          const float u = (w0 * a.u * inv_a + w1 * b.u * inv_b + w2 * c.u * inv_c) / inv_z;
          const float v = (w0 * a.v * inv_a + w1 * b.v * inv_b + w2 * c.v * inv_c) / inv_z;
          const float light =
              (w0 * a.light * inv_a + w1 * b.light * inv_b + w2 * c.light * inv_c) / inv_z;
          if (texture.width == 0) {
            const auto grey = static_cast<std::uint8_t>(200.0F * light);
            pixels[offset] = 0xFF000000u | (grey << 16) | (grey << 8) | grey;
            continue;
          }
          // Repeat-wrap UVs: DAO tiles most textures, so coordinates outside
          // [0,1] repeat rather than clamping to the edge texel (clamping
          // smears a whole triangle with the border colour).
          const float wrapped_u = u - std::floor(u);
          const float wrapped_v = v - std::floor(v);
          const int tex_x = static_cast<int>(wrapped_u * texture.width);
          const int tex_y = static_cast<int>(wrapped_v * texture.height);
          const auto texel = sample(texture, tex_x, tex_y);
          const auto red = static_cast<std::uint8_t>(texel[0] * light);
          const auto green = static_cast<std::uint8_t>(texel[1] * light);
          const auto blue = static_cast<std::uint8_t>(texel[2] * light);
          pixels[offset] = 0xFF000000u | (red << 16) | (green << 8) | blue;
        }
      }
    }
  }
}

int render_offscreen(const Scene& scene, int width, int height, const fs::path& output) {
  Camera camera;
  compute_camera(scene, height, camera);
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height, 0xFF202020u);
  std::vector<float> zbuffer(static_cast<std::size_t>(width) * height,
                             std::numeric_limits<float>::max());
  rasterize(scene, camera, pixels.data(), zbuffer.data(), width, height);

  SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32,
                                                        SDL_PIXELFORMAT_ARGB8888);
  if (surface == nullptr) {
    throw std::runtime_error("SDL_CreateRGBSurfaceWithFormat failed");
  }
  std::memcpy(surface->pixels, pixels.data(), pixels.size() * sizeof(std::uint32_t));
  const int result = SDL_SaveBMP(surface, output.string().c_str());
  SDL_FreeSurface(surface);
  if (result != 0) {
    throw std::runtime_error("SDL_SaveBMP failed: " + std::string(SDL_GetError()));
  }
  std::cout << "wrote " << output << " (" << width << 'x' << height << ", "
            << scene.model.vertex_count() << " vertices, " << scene.model.triangle_count()
            << " triangles)\n";
  return 0;
}

int render_window(const Scene& scene, int width, int height, const std::string& title) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    throw std::runtime_error("SDL_Init failed: " + std::string(SDL_GetError()));
  }
  SDL_Window* window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED,
                                        SDL_WINDOWPOS_CENTERED, width, height, SDL_WINDOW_SHOWN);
  if (window == nullptr) {
    throw std::runtime_error("SDL_CreateWindow failed: " + std::string(SDL_GetError()));
  }
  SDL_Renderer* renderer =
      SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (renderer == nullptr) {
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
  }
  if (renderer == nullptr) {
    SDL_DestroyWindow(window);
    SDL_Quit();
    throw std::runtime_error("SDL_CreateRenderer failed: " + std::string(SDL_GetError()));
  }

  Camera camera;
  compute_camera(scene, height, camera);
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height, 0xFF202020u);
  std::vector<float> zbuffer(static_cast<std::size_t>(width) * height,
                             std::numeric_limits<float>::max());
  rasterize(scene, camera, pixels.data(), zbuffer.data(), width, height);

  SDL_Texture* texture =
      SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width,
                        height);
  if (texture == nullptr) {
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    throw std::runtime_error("SDL_CreateTexture failed: " + std::string(SDL_GetError()));
  }

  bool running = true;
  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) {
        running = false;
      } else if (event.type == SDL_KEYDOWN) {
        switch (event.key.keysym.sym) {
          case SDLK_ESCAPE:
            running = false;
            break;
          case SDLK_LEFT:
            camera.yaw += 0.1F;
            break;
          case SDLK_RIGHT:
            camera.yaw -= 0.1F;
            break;
          case SDLK_UP:
            camera.pitch += 0.1F;
            break;
          case SDLK_DOWN:
            camera.pitch -= 0.1F;
            break;
          default:
            break;
        }
      }
    }
    std::fill(pixels.begin(), pixels.end(), 0xFF202020u);
    std::fill(zbuffer.begin(), zbuffer.end(), std::numeric_limits<float>::max());
    rasterize(scene, camera, pixels.data(), zbuffer.data(), width, height);
    SDL_UpdateTexture(texture, nullptr, pixels.data(), width * 4);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
  }

  SDL_DestroyTexture(texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::vector<std::string> models;
    bool assemble_parts = false;
    std::string pose = "bind";
    std::string anim;
    std::string cut;
    int node_index = -1;
    double anim_time = 0.0;
    fs::path offscreen;
    int width = 800;
    int height = 600;
    ResourceManagerOptions options;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-view <root> --model <base-name> [--model <base-name> ...] [--offscreen <out.bmp>]\n"
                     "                         [--width W] [--height H] [--pose bind|demo] [--anim clip.ani --time T]\n"
                     "                         [--cut <name.cut> [--node <i>]]\n"
                     "       (--cut picks a clip from the cutscene's .cub; combine with --model)\n"
                     "       (arrow keys rotate, ESC quits the interactive view)\n";
        return 0;
      }
      if (argument == "--assemble") {
        assemble_parts = true;
      } else if (argument == "--model") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--model requires a value");
        }
        models.emplace_back(argv[++index]);
      } else if (argument == "--offscreen") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--offscreen requires a path");
        }
        offscreen = argv[++index];
      } else if (argument == "--width") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--width requires a value");
        }
        width = std::stoi(argv[++index]);
      } else if (argument == "--height") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--height requires a value");
        }
        height = std::stoi(argv[++index]);
      } else if (argument == "--pose") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--pose requires a value");
        }
        pose = argv[++index];
        if (pose != "bind" && pose != "demo") {
          throw std::runtime_error("--pose must be 'bind' or 'demo'");
        }
      } else if (argument == "--anim") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--anim requires a clip name");
        }
        anim = argv[++index];
      } else if (argument == "--time") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--time requires a value");
        }
        anim_time = std::stod(argv[++index]);
      } else if (argument == "--cut") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--cut requires a resource name");
        }
        cut = argv[++index];
      } else if (argument == "--node") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--node requires an index");
        }
        node_index = std::stoi(argv[++index]);
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (root.empty()) {
        root = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (root.empty() || models.empty()) {
      throw std::runtime_error("missing installation root or --model");
    }
    if (models.size() > 1 && (!anim.empty() || pose != "bind" || !cut.empty())) {
      throw std::runtime_error("--anim/--cut/--pose require a single --model");
    }

    ResourceManager manager(root, std::move(options));
    if (!cut.empty()) {
      const auto cut_resolution = manager.resolve(cut);
      if (!cut_resolution.winner) {
        throw std::runtime_error("cutscene not found: " + cut);
      }
      const auto& cut_candidate = *cut_resolution.winner;
      if (cut_candidate.version && *cut_candidate.version == "V2.2") {
        throw std::runtime_error("cutscene is in protected V2.2 content");
      }
      const auto cut_bytes = dao::content::read_entry_payload(
          manager.root() / cut_candidate.container, cut_candidate.name);
      const auto stage = dao::world::parse_cut(cut_bytes, cut_candidate.name);
      const auto cub_resolution = manager.resolve(stage.cub);
      if (!cub_resolution.winner) {
        throw std::runtime_error("cutscene blend tree not found: " + stage.cub);
      }
      const auto& cub_candidate = *cub_resolution.winner;
      const auto cub_bytes = dao::content::read_entry_payload(
          manager.root() / cub_candidate.container, cub_candidate.name);
      const auto tree = dao::world::parse_cub(cub_bytes, cub_candidate.name);
      const dao::world::CubNode* chosen = nullptr;
      if (node_index >= 0) {
        if (static_cast<std::size_t>(node_index) >= tree.nodes.size()) {
          throw std::runtime_error("--node out of range: " + std::to_string(node_index));
        }
        chosen = &tree.nodes[static_cast<std::size_t>(node_index)];
        if (chosen->clip.empty()) {
          throw std::runtime_error("node has no clip: " + chosen->name);
        }
      } else {
        for (const auto& node : tree.nodes) {
          if (!node.clip.empty()) {
            chosen = &node;
            break;
          }
        }
      }
      if (chosen == nullptr) {
        throw std::runtime_error("cutscene blend tree has no clips: " + stage.cub);
      }
      anim = chosen->clip;
      std::cout << "cutscene " << stage.tag << " cub " << stage.cub << " node " << chosen->name
                << " clip " << chosen->clip << '\n';
    }
    std::vector<Scene> scenes;
    scenes.reserve(models.size());
    for (const auto& name : models) {
      scenes.push_back(load_scene(manager, name, pose, anim, anim_time));
    }
    Scene scene = scenes.size() == 1 ? std::move(scenes.front())
                                     : (assemble_parts ? merge_parts(std::move(scenes))
                                                       : combine(std::move(scenes), 0.2F));
    if (scene.model.submeshes.empty()) {
      throw std::runtime_error("model has no renderable sub-meshes");
    }

    if (!offscreen.empty()) {
      return render_offscreen(scene, width, height, offscreen);
    }
    const std::string title = models.size() > 1 ? "Dragon Age scene" : "Dragon Age model: " + models.front();
    return render_window(scene, width, height, title);
  } catch (const std::exception& error) {
    std::cerr << "dao-view: " << error.what() << '\n';
    return 2;
  }
}
