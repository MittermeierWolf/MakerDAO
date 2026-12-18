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
#include <cctype>
#include <cmath>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <cstdlib>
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
#include "dao/gff4/gff4.hpp"
#include "dao/render/render.hpp"
#include "dao/render/vulkan.hpp"
#include "dao/world/skinning.hpp"
#include "dao/render/placement.hpp"
#include "dao/world/area_objects.hpp"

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

/// ``.tnt`` tint palette: GFF4 ``14000``.. are RGBA ramps; ``14000`` is the base.
[[nodiscard]] bool load_tint(const ResourceManager& manager, std::string_view id,
                             float out[4], std::uint32_t field_label = 14000) {
  const auto resolution = manager.resolve(std::string(id) + ".tnt");
  if (resolution.missing()) {
    return false;
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    return false;
  }
  const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                      candidate.name);
  const auto document = dao::gff4::parse_gff4(bytes, candidate.name);
  if (!document.top_level) {
    return false;
  }
  const auto* field = document.top_level->get(field_label);
  if (field == nullptr || field->value.numbers.size() < 4) {
    return false;
  }
  for (int index = 0; index < 4; ++index) {
    out[index] = static_cast<float>(field->value.numbers[static_cast<std::size_t>(index)]);
  }
  return true;
}

/// Head recipe from a ``.mor``: the meshes it composes plus the tint ids that
/// name its skin, eye and hair palettes (``.tnt``).
struct HeadMorph {
  std::vector<std::string> meshes;
  std::string hair_tint;
  std::string skin_tint;
  std::string eye_tint;
};

[[nodiscard]] HeadMorph load_head_morph(const ResourceManager& manager, std::string_view name) {
  HeadMorph morph;
  auto resolution = manager.resolve(name);
  if (!resolution.winner) {
    throw std::runtime_error("head morph not found: " + std::string(name));
  }
  if (resolution.winner->version && *resolution.winner->version == "V2.2") {
    throw std::runtime_error("head morph is in protected V2.2 content");
  }
  const auto bytes = dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                                      resolution.winner->name);
  const auto document = dao::gff4::parse_gff4(bytes, resolution.winner->name);
  if (!document.top_level) {
    return morph;
  }
  const auto trim = [](std::string text) {
    const auto end = text.find('\0');
    if (end != std::string::npos) {
      text.resize(end);
    }
    return text;
  };
  if (const auto* meshes = document.top_level->get(23000); meshes != nullptr) {
    for (const auto& value : meshes->value.list) {
      const auto text = trim(value.text);
      if (!text.empty()) {
        morph.meshes.push_back(text);
      }
    }
  }
  if (const auto* textures = document.top_level->get(23001); textures != nullptr) {
    for (const auto& value : textures->value.list) {
      const auto text = trim(value.text);
      if (text.rfind("t3_har_", 0) == 0 && morph.hair_tint.empty()) {
        morph.hair_tint = text;
      } else if (text.rfind("t1_skn_", 0) == 0 && morph.skin_tint.empty()) {
        morph.skin_tint = text;
      } else if (text.rfind("t3_eye_", 0) == 0 && morph.eye_tint.empty()) {
        morph.eye_tint = text;
      }
    }
  }
  return morph;
}

struct MaterialTexture {
  Image image;
  /// Cutout material (``*Alpha.mat`` or the ``Eyelash`` semantic): zero-alpha
  /// texels must be dropped instead of drawn, or hair and lashes render as
  /// opaque shells over the face.
  bool alpha_test = false;
  /// Hair shell: tinted by the ``.tnt`` palette instead of drawn white.
  bool hair = false;
  bool skin = false;
  bool eye = false;
  bool tint_luminance = false;
  float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
};

struct Scene {
  /// World placement from an area object (identity when not placed).
  bool placed = false;
  dao::render::Mat4 placement{};
  dao::world::RenderModel model;
  std::vector<MaterialTexture> materials;  // indexed like model.submeshes
  /// Per-submesh blend data, filled only for the GPU skinning path.
  std::vector<dao::world::SkinChunk> skin;
  /// Per-submesh, per-vertex bone ids already mapped through the submesh palette.
  std::vector<std::vector<std::array<std::uint16_t, 4>>> bone_ids;
  /// Per-bone skinning matrices (pose x inverse bind).
  std::vector<dao::render::Mat4> palette;
  bool skinned() const { return !palette.empty() && !skin.empty(); }
  /// Bounds of the skinned pose (the bind-pose vertices do not reflect it).
  bool has_bounds = false;
  Vec3 bounds_min{};
  Vec3 bounds_max{};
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
  const auto lower = [](std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
  };
  for (const auto& declaration : material.materials) {
    const auto lowered = lower(declaration);
    if (lowered.find("alpha") != std::string::npos) {
      result.alpha_test = true;
    }
    if (lowered.find("hair") != std::string::npos) {
      result.hair = true;
    }
    if (lowered.find("face") != std::string::npos) {
      result.skin = true;
    }
    if (lowered.find("eye") != std::string::npos) {
      result.eye = true;
    }
  }
  for (const auto& semantic : material.semantics) {
    if (lower(semantic) == "eyelash") {
      result.alpha_test = true;
    }
  }
  const auto* diffuse = material.diffuse_resname();
  if (diffuse == nullptr) {
    // Hair shells carry no ``mml_tDiffuse``: the strand map is the packed
    // texture, tinted by ``mml_tTintMask`` at draw time.
    for (const auto& binding : material.textures) {
      if (binding.name == "mml_tPackedTexture") {
        diffuse = &binding.resname;
        break;
      }
    }
  }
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
                               bool gpu_skin,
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
      if (gpu_skin) {
        // Keep the bind-pose vertices and hand the skeleton palette to the
        // renderer; the blend happens in the vertex shader.
        scene.skin = skin.chunks;
        scene.bone_ids.resize(skin.chunks.size());
        for (std::size_t submesh_index = 0; submesh_index < skin.chunks.size(); ++submesh_index) {
          if (submesh_index >= scene.model.submeshes.size()) {
            break;
          }
          const auto& submesh = scene.model.submeshes[submesh_index];
          const auto* mapping = hierarchy.palette_for(submesh.name);
          auto& mapped = scene.bone_ids[submesh_index];
          mapped.resize(skin.chunks[submesh_index].vertices.size());
          for (std::size_t vertex = 0; vertex < mapped.size(); ++vertex) {
            for (int slot = 0; slot < 4; ++slot) {
              const auto blend = skin.chunks[submesh_index].vertices[vertex].indices[slot];
              std::int32_t bone = blend;
              if (mapping != nullptr && blend >= 0 &&
                  static_cast<std::size_t>(blend) < mapping->size()) {
                bone = static_cast<std::int32_t>((*mapping)[static_cast<std::size_t>(blend)]);
              }
              mapped[vertex][slot] =
                  bone >= 0 ? static_cast<std::uint16_t>(bone) : static_cast<std::uint16_t>(0);
            }
          }
        }
        const auto matrices = dao::world::skin_matrices(skeleton, worlds);
        scene.palette.reserve(matrices.size());
        for (const auto& pose : matrices) {
          dao::render::Mat4 matrix;
          matrix.m[0] = static_cast<float>(pose[0]);
          matrix.m[4] = static_cast<float>(pose[1]);
          matrix.m[8] = static_cast<float>(pose[2]);
          matrix.m[12] = static_cast<float>(pose[9]);
          matrix.m[1] = static_cast<float>(pose[3]);
          matrix.m[5] = static_cast<float>(pose[4]);
          matrix.m[9] = static_cast<float>(pose[5]);
          matrix.m[13] = static_cast<float>(pose[10]);
          matrix.m[2] = static_cast<float>(pose[6]);
          matrix.m[6] = static_cast<float>(pose[7]);
          matrix.m[10] = static_cast<float>(pose[8]);
          matrix.m[14] = static_cast<float>(pose[11]);
          scene.palette.push_back(matrix);
        }
        // Camera fit follows the skinned pose, not the bind pose.
        scene.bounds_min = Vec3{std::numeric_limits<float>::max(),
                                std::numeric_limits<float>::max(),
                                std::numeric_limits<float>::max()};
        scene.bounds_max = Vec3{std::numeric_limits<float>::lowest(),
                                std::numeric_limits<float>::lowest(),
                                std::numeric_limits<float>::lowest()};
        for (std::size_t submesh_index = 0; submesh_index < scene.model.submeshes.size();
             ++submesh_index) {
          const auto& submesh = scene.model.submeshes[submesh_index];
          if (submesh_index >= scene.bone_ids.size()) {
            break;
          }
          const auto& chunk = skin.chunks[submesh_index];
          for (std::size_t vertex = 0;
               vertex < submesh.vertices.size() && vertex < chunk.vertices.size(); ++vertex) {
            float sx = 0.0F;
            float sy = 0.0F;
            float sz = 0.0F;
            for (int slot = 0; slot < 4; ++slot) {
              const float weight = chunk.vertices[vertex].weights[slot];
              if (weight == 0.0F) {
                continue;
              }
              const std::size_t bone = scene.bone_ids[submesh_index][vertex][slot];
              if (bone >= scene.palette.size()) {
                continue;
              }
              const auto& matrix = scene.palette[bone];
              const auto& bind = submesh.vertices[vertex];
              sx += weight * (matrix.m[0] * bind.px + matrix.m[4] * bind.py +
                              matrix.m[8] * bind.pz + matrix.m[12]);
              sy += weight * (matrix.m[1] * bind.px + matrix.m[5] * bind.py +
                              matrix.m[9] * bind.pz + matrix.m[13]);
              sz += weight * (matrix.m[2] * bind.px + matrix.m[6] * bind.py +
                              matrix.m[10] * bind.pz + matrix.m[14]);
            }
            scene.bounds_min.x = std::min(scene.bounds_min.x, sx);
            scene.bounds_min.y = std::min(scene.bounds_min.y, sy);
            scene.bounds_min.z = std::min(scene.bounds_min.z, sz);
            scene.bounds_max.x = std::max(scene.bounds_max.x, sx);
            scene.bounds_max.y = std::max(scene.bounds_max.y, sy);
            scene.bounds_max.z = std::max(scene.bounds_max.z, sz);
          }
        }
        scene.has_bounds = true;

        scene.materials.reserve(scene.model.submeshes.size());
        for (const auto& submesh : scene.model.submeshes) {
          scene.materials.push_back(submesh.material.empty()
                                        ? MaterialTexture{}
                                        : load_texture(manager, submesh.material));
        }
        return scene;
      }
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

/// Frame the face: find the head sub-mesh by name instead of guessing which
/// axis is up. ``HF_UHM_BAS_FaceM1``/``CN_HED_*_FaceM1`` are the faces.
void focus_head(const Scene& scene, Camera& camera) {
  Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
               std::numeric_limits<float>::max()};
  Vec3 maximum{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
               std::numeric_limits<float>::lowest()};
  bool found = false;
  for (const auto& submesh : scene.model.submeshes) {
    const auto name = submesh.name;
    const bool is_face = name.find("FaceM") != std::string::npos;
    if (!is_face || submesh.vertices.empty()) {
      continue;
    }
    found = true;
    for (const auto& vertex : submesh.vertices) {
      minimum.x = std::min(minimum.x, vertex.px);
      minimum.y = std::min(minimum.y, vertex.py);
      minimum.z = std::min(minimum.z, vertex.pz);
      maximum.x = std::max(maximum.x, vertex.px);
      maximum.y = std::max(maximum.y, vertex.py);
      maximum.z = std::max(maximum.z, vertex.pz);
    }
  }
  if (!found) {
    return;
  }
  camera.center_x = (minimum.x + maximum.x) * 0.5F;
  camera.center_y = (minimum.y + maximum.y) * 0.5F;
  camera.center_z = (minimum.z + maximum.z) * 0.5F;
  const float size =
      std::max({maximum.x - minimum.x, maximum.y - minimum.y, maximum.z - minimum.z});
  camera.distance = std::max(size * 2.6F, 0.05F);
}

[[nodiscard]] float scene_extent(const Scene& scene) {
  float minimum = std::numeric_limits<float>::max();
  float maximum = std::numeric_limits<float>::lowest();
  for (const auto& submesh : scene.model.submeshes) {
    for (const auto& vertex : submesh.vertices) {
      minimum = std::min({minimum, vertex.px, vertex.py, vertex.pz});
      maximum = std::max({maximum, vertex.px, vertex.py, vertex.pz});
    }
  }
  return std::max(maximum - minimum, 1e-3F);
}

void compute_camera(const Scene& scene, int height, Camera& camera) {
  Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
               std::numeric_limits<float>::max()};
  Vec3 maximum{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
               std::numeric_limits<float>::lowest()};
  if (scene.has_bounds) {
    minimum = scene.bounds_min;
    maximum = scene.bounds_max;
  }
  for (const auto& submesh : scene.model.submeshes) {
    if (scene.has_bounds) {
      break;
    }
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


/// Camera rotation (pitch then yaw) as a render matrix.
[[nodiscard]] dao::render::Mat4 view_rotation(const Camera& camera) {
  const float cy = std::cos(camera.yaw);
  const float sy = std::sin(camera.yaw);
  const float cx = std::cos(camera.pitch);
  const float sx = std::sin(camera.pitch);
  dao::render::Mat4 pitch;
  pitch.m[5] = cx;
  pitch.m[6] = sx;
  pitch.m[9] = -sx;
  pitch.m[10] = cx;
  dao::render::Mat4 yaw;
  yaw.m[0] = cy;
  yaw.m[2] = -sy;
  yaw.m[8] = sy;
  yaw.m[10] = cy;
  return dao::render::Mat4::multiply(yaw, pitch);
}

/// View-projection for the viewer's focal/depth camera: x' = scale_x * x_view,
/// y' = scale_y * y_view, w' = distance - z_view (1/w is the perspective term).
[[nodiscard]] dao::render::Mat4 view_projection(const Camera& camera,
                                                 const dao::render::Mat4& rotation, int width,
                                                 int height) {
  const dao::render::Mat4 shift = dao::render::Mat4::translation(
      -camera.center_x, -camera.center_y, -camera.center_z);
  const auto model_view = dao::render::Mat4::multiply(rotation, shift);
  // The viewer's camera works in pixels (focal/depth, centre at width/2), so the
  // projection folds the viewport scale in: NDC = (2 * focal / width) * x_view.
  const float scale_x = 2.0F * camera.focal / static_cast<float>(width);
  const float scale_y = 2.0F * camera.focal / static_cast<float>(height);
  dao::render::Mat4 projection;
  for (int column = 0; column < 4; ++column) {
    projection.m[column * 4 + 0] = scale_x * model_view.m[column * 4 + 0];
    projection.m[column * 4 + 1] = scale_y * model_view.m[column * 4 + 1];
    projection.m[column * 4 + 3] = -model_view.m[column * 4 + 2];
  }
  // w = distance - z_view, i.e. minus the *third row* of the model-view matrix.
  projection.m[3] = -model_view.m[2];
  projection.m[7] = -model_view.m[6];
  projection.m[11] = -model_view.m[10];
  projection.m[15] = -model_view.m[14] + camera.distance;
  // Depth must vary with view depth or the depth test collapses: with
  // z_ndc = 1 - near / w every fragment compares by distance (near -> 0).
  const float near_plane = 0.05F * camera.distance + 1e-4F;
  projection.m[2] = projection.m[3];
  projection.m[6] = projection.m[7];
  projection.m[10] = projection.m[11];
  projection.m[14] = projection.m[15] - near_plane;
  return projection;
}

/// Draw the scene through the shared render backend (phase-31 step 1).
/// GPU-side scene: geometry and textures converted once, then reused per frame.
struct Bounds {
  Vec3 minimum{};
  Vec3 maximum{};
};

struct PreparedScene {
  std::vector<dao::render::MeshData> meshes;
  std::vector<Bounds> bounds;  // per submesh, bind space
  std::vector<bool> alpha_test;  // per submesh, from the material declaration
  std::vector<std::array<float, 4>> tint;  // per submesh texture tint
  std::vector<bool> tint_luminance;
  std::vector<dao::render::Texture> textures;
  std::vector<dao::render::Mat4> palette;
  bool skinned = false;
  int instances = 1;  // duplicate draws (instancing benchmark)
  bool placed = false;
  dao::render::Mat4 placement{};
};

[[nodiscard]] PreparedScene prepare_scene(const Scene& scene, int instances = 1) {
  PreparedScene prepared;
  auto& meshes = prepared.meshes;
  auto& textures = prepared.textures;
  meshes.reserve(scene.model.submeshes.size());
  textures.reserve(scene.model.submeshes.size());
  for (std::size_t index = 0; index < scene.model.submeshes.size(); ++index) {
    const auto& submesh = scene.model.submeshes[index];
    dao::render::MeshData mesh;
    mesh.vertices.reserve(submesh.vertices.size());
    for (const auto& vertex : submesh.vertices) {
      mesh.vertices.push_back(dao::render::Vertex{vertex.px, vertex.py, vertex.pz,
                                                  vertex.nx, vertex.ny, vertex.nz,
                                                  vertex.u, vertex.v});
    }
    mesh.indices = submesh.indices;
    if (index < scene.skin.size() && !scene.palette.empty()) {
      const auto& chunk = scene.skin[index];
      for (std::size_t vertex = 0; vertex < mesh.vertices.size() && vertex < chunk.vertices.size();
           ++vertex) {
        for (int influence = 0; influence < 4; ++influence) {
          mesh.vertices[vertex].bones[influence] =
              index < scene.bone_ids.size() && vertex < scene.bone_ids[index].size()
                  ? scene.bone_ids[index][vertex][influence]
                  : static_cast<std::uint16_t>(0);
          mesh.vertices[vertex].weights[influence] = chunk.vertices[vertex].weights[influence];
        }
      }
    }
    Bounds box;
    if (!mesh.vertices.empty()) {
      box.minimum = Vec3{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max()};
      box.maximum = Vec3{std::numeric_limits<float>::lowest(),
                         std::numeric_limits<float>::lowest(),
                         std::numeric_limits<float>::lowest()};
      for (const auto& vertex : mesh.vertices) {
        box.minimum.x = std::min(box.minimum.x, vertex.px);
        box.minimum.y = std::min(box.minimum.y, vertex.py);
        box.minimum.z = std::min(box.minimum.z, vertex.pz);
        box.maximum.x = std::max(box.maximum.x, vertex.px);
        box.maximum.y = std::max(box.maximum.y, vertex.py);
        box.maximum.z = std::max(box.maximum.z, vertex.pz);
      }
    }
    prepared.bounds.push_back(box);
    meshes.push_back(std::move(mesh));

    dao::render::Texture texture;
    if (index < scene.materials.size()) {
      prepared.alpha_test.push_back(scene.materials[index].alpha_test);
      prepared.tint.push_back({scene.materials[index].tint[0], scene.materials[index].tint[1],
                               scene.materials[index].tint[2], scene.materials[index].tint[3]});
      prepared.tint_luminance.push_back(scene.materials[index].tint_luminance);
      const auto& image = scene.materials[index].image;
      texture.width = image.width;
      texture.height = image.height;
      texture.rgba = image.rgba;
    }
    textures.push_back(std::move(texture));
  }
  prepared.palette = scene.palette;
  prepared.skinned = !scene.palette.empty();
  prepared.instances = instances;
  prepared.placed = scene.placed;
  prepared.placement = scene.placement;
  return prepared;
}

/// Clip-space AABB test: false when all eight corners fall outside one plane.
[[nodiscard]] bool visible(const Bounds& box, const dao::render::Mat4& vp) {
  bool inside = false;
  for (int corner = 0; corner < 8; ++corner) {
    const float x = (corner & 1) != 0 ? box.maximum.x : box.minimum.x;
    const float y = (corner & 2) != 0 ? box.maximum.y : box.minimum.y;
    const float z = (corner & 4) != 0 ? box.maximum.z : box.minimum.z;
    const float cx = vp.m[0] * x + vp.m[4] * y + vp.m[8] * z + vp.m[12];
    const float cy = vp.m[1] * x + vp.m[5] * y + vp.m[9] * z + vp.m[13];
    const float cw = vp.m[3] * x + vp.m[7] * y + vp.m[11] * z + vp.m[15];
    if (cw <= 0.0F) {
      continue;
    }
    if (std::fabs(cx) <= cw && std::fabs(cy) <= cw) {
      inside = true;
      break;
    }
  }
  return inside;
}

[[nodiscard]] std::unique_ptr<dao::render::Backend> make_backend(bool prefer_vulkan) {
  if (prefer_vulkan) {
    if (auto vulkan = dao::render::create_vulkan_backend()) {
      return vulkan;
    }
  }
  return std::make_unique<dao::render::SoftwareBackend>();
}

[[nodiscard]] dao::render::Surface render_scene_backend(dao::render::Backend& backend,
                                                        const PreparedScene& prepared,
                                                        const Camera& camera, int width,
                                                        int height) {
  const auto rotation = view_rotation(camera);
  const auto transform = view_projection(camera, rotation, width, height);
  const auto& meshes = prepared.meshes;
  const auto& textures = prepared.textures;
  std::size_t submeshes_culled = 0;
  std::size_t instances_culled = 0;
  std::size_t instances_drawn = 0;

  backend.begin_frame(width, height, dao::render::Color{32, 32, 32, 255});
  const auto cull_transform =
      prepared.placed ? dao::render::Mat4::multiply(transform, prepared.placement) : transform;
  for (std::size_t index = 0; index < meshes.size(); ++index) {
    if (index < prepared.bounds.size() &&
        !visible(prepared.bounds[index], cull_transform)) {
      ++submeshes_culled;
      continue;
    }
    dao::render::DrawItem item;
    item.mesh = &meshes[index];
    item.texture = textures[index].width > 0 ? &textures[index] : nullptr;
    item.transform = transform;
    item.normals = rotation;
    item.lit = true;
    item.alpha_test = index < prepared.alpha_test.size() ? prepared.alpha_test[index] : false;
    if (index < prepared.tint.size()) {
      std::copy(prepared.tint[index].begin(), prepared.tint[index].end(), item.tint);
    }
    item.tint_luminance =
        index < prepared.tint_luminance.size() ? prepared.tint_luminance[index] : false;
    if (prepared.skinned) {
      item.palette = prepared.palette.data();
      item.palette_size = prepared.palette.size();
    }
    if (prepared.placed && prepared.instances <= 1) {
      dao::render::Instance instance;
      instance.transform = prepared.placement;
      instance.palette = prepared.skinned ? prepared.palette.data() : nullptr;
      instance.palette_size = prepared.skinned ? prepared.palette.size() : 0;
      backend.draw_instanced(*item.mesh, item.texture, transform, item.normals, item.lit,
                             item.colour, std::span<const dao::render::Instance>(&instance, 1));
      continue;
    }
    if (prepared.instances > 1) {
      std::vector<dao::render::Instance> instances;
      instances.reserve(static_cast<std::size_t>(prepared.instances));
      for (int copy = 0; copy < prepared.instances; ++copy) {
        dao::render::Instance instance;
        instance.transform = dao::render::Mat4::translation(
            (static_cast<float>(copy) - (prepared.instances - 1) * 0.5F) * 0.35F, 0.0F, 0.0F);
        if (index < prepared.bounds.size()) {
          const auto& box = prepared.bounds[index];
          const Bounds moved{Vec3{box.minimum.x + instance.transform.m[12],
                                  box.minimum.y + instance.transform.m[13],
                                  box.minimum.z + instance.transform.m[14]},
                             Vec3{box.maximum.x + instance.transform.m[12],
                                  box.maximum.y + instance.transform.m[13],
                                  box.maximum.z + instance.transform.m[14]}};
          if (!visible(moved, transform)) {
            ++instances_culled;
            continue;
          }
        }
        instance.palette = prepared.skinned ? prepared.palette.data() : nullptr;
        instance.palette_size = prepared.skinned ? prepared.palette.size() : 0;
        instances.push_back(instance);
      }
      if (instances.empty()) {
        continue;
      }
      instances_drawn += instances.size();
      backend.draw_instanced(*item.mesh, item.texture, transform, item.normals, item.lit,
                             item.colour, instances);
      continue;
    }
    backend.draw(item);
  }
  const auto surface = backend.resolve();
  if (std::getenv("DAO_VIEW_STATS") != nullptr) {
    std::cerr << "camera distance " << camera.distance << " focal " << camera.focal << '\n';
    std::cerr << "submeshes " << meshes.size() << " (culled " << submeshes_culled
              << "), instances drawn " << instances_drawn << " (culled " << instances_culled
              << ")\n";
  }
  return surface;
}

/// Render through the backend and convert RGBA into SDL's ARGB8888 words.
void render_to_argb(dao::render::Backend& backend, const PreparedScene& prepared,
                    const Camera& camera, int width, int height,
                    std::vector<std::uint32_t>& pixels) {
  const auto rendered = render_scene_backend(backend, prepared, camera, width, height);
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    const auto* rgba = rendered.rgba.data() + index * 4;
    pixels[index] = 0xFF000000u | (static_cast<std::uint32_t>(rgba[0]) << 16) |
                    (static_cast<std::uint32_t>(rgba[1]) << 8) |
                    static_cast<std::uint32_t>(rgba[2]);
  }
}

int render_offscreen(const Scene& scene, int width, int height, const fs::path& output,
                     bool prefer_vulkan, int instance_count,
                     const std::optional<float>& yaw_override, float focus_top) {
  Camera camera;
  compute_camera(scene, height, camera);
  if (yaw_override) {
    camera.yaw = *yaw_override;
  }
  if (focus_top > 0.0F) {
    focus_head(scene, camera);
  }

  if (scene.placed) {
    camera.center_x = scene.placement.m[12];
    camera.center_y = scene.placement.m[13];
    camera.center_z = scene.placement.m[14];
  }
  if (instance_count > 1) {
    // Instance row width plus one model, with a small margin.
    const float spread = static_cast<float>(instance_count - 1) * 0.35F +
                         scene_extent(scene);
    camera.distance = std::max(camera.distance,
                               camera.focal * spread * 1.6F / static_cast<float>(width));
  }
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height, 0xFF202020u);
  const auto prepared = prepare_scene(scene, instance_count);
  auto backend = make_backend(prefer_vulkan);
  render_to_argb(*backend, prepared, camera, width, height, pixels);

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
  const auto prepared = prepare_scene(scene);
  auto backend = make_backend(false);
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height, 0xFF202020u);
  render_to_argb(*backend, prepared, camera, width, height, pixels);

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
    render_to_argb(*backend, prepared, camera, width, height, pixels);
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
    bool prefer_vulkan = false;
    int repeat = 1;
    bool gpu_skin = false;
    int instance_count = 1;
    std::optional<float> yaw_override;
    std::string morph_name;
    std::string morph_skin_tint;
    std::string morph_eye_tint;
    float focus_top = 0.0F;  // >0 frames the top fraction of the model (head)
    std::string hair_tint;
    std::string area_name;
    int object_index = 0;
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
      } else if (argument == "--backend" && index + 1 < argc) {
        prefer_vulkan = std::string(argv[++index]) == "vulkan";
      } else if (argument == "--yaw" && index + 1 < argc) {
        yaw_override = std::stof(argv[++index]);
      } else if (argument == "--focus-top" && index + 1 < argc) {
        focus_top = std::stof(argv[++index]);
      } else if (argument == "--morph" && index + 1 < argc) {
        morph_name = argv[++index];
      } else if (argument == "--hair-tint" && index + 1 < argc) {
        hair_tint = argv[++index];
      } else if (argument == "--area" && index + 1 < argc) {
        area_name = argv[++index];
      } else if (argument == "--object" && index + 1 < argc) {
        object_index = std::stoi(argv[++index]);
      } else if (argument == "--instances" && index + 1 < argc) {
        instance_count = std::stoi(argv[++index]);
      } else if (argument == "--gpu-skin") {
        gpu_skin = true;
      } else if (argument == "--repeat" && index + 1 < argc) {
        repeat = std::stoi(argv[++index]);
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
      std::cout << "cutscene " << stage.end_script << " cub " << stage.cub << " node " << chosen->name
                << " clip " << chosen->clip << '\n';
    }
    if (!morph_name.empty()) {
      const auto morph = load_head_morph(manager, morph_name);
      for (const auto& mesh : morph.meshes) {
        models.push_back(mesh);
      }
      if (hair_tint.empty()) {
        hair_tint = morph.hair_tint;
      }
      morph_skin_tint = morph.skin_tint;
      morph_eye_tint = morph.eye_tint;
      std::cerr << "morph " << morph_name << ": " << morph.meshes.size() << " meshes, hair tint "
                << (morph.hair_tint.empty() ? "-" : morph.hair_tint) << ", skin "
                << (morph.skin_tint.empty() ? "-" : morph.skin_tint) << '\n';
    }
    std::vector<Scene> scenes;
    scenes.reserve(models.size());
    for (const auto& name : models) {
      scenes.push_back(load_scene(manager, name, gpu_skin, pose, anim, anim_time));
    }
    Scene scene = scenes.size() == 1 ? std::move(scenes.front())
                                     : (assemble_parts ? merge_parts(std::move(scenes))
                                                       : combine(std::move(scenes), 0.2F));
    if (scene.model.submeshes.empty()) {
      throw std::runtime_error("model has no renderable sub-meshes");
    }

    // Tints from the head recipe: hair uses the strand map's luminance, skin and
    // eyes multiply their diffuse.
    const auto apply_tint = [&](const std::string& tint_id, const char* what,
                                const std::function<bool(const MaterialTexture&)>& match,
                                bool luminance, std::uint32_t field_label) {
      if (tint_id.empty()) {
        return;
      }
      float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
      if (!load_tint(manager, tint_id, tint, field_label)) {
        std::cerr << "dao-view: " << what << " tint unusable: " << tint_id << '\n';
        return;
      }
      std::size_t tinted = 0;
      for (auto& material : scene.materials) {
        if (!match(material)) {
          continue;
        }
        std::copy(std::begin(tint), std::end(tint), material.tint);
        material.tint_luminance = luminance;
        ++tinted;
      }
      std::cerr << what << " tint " << tint_id << " applied to " << tinted
                << " material(s)\n";
    };
    // The colour slot depends on the tint family: hair uses ``14000`` while skin
    // carries its tone in ``14006`` (``14000..14005`` are white on skin tints).
    apply_tint(hair_tint, "hair", [](const MaterialTexture& m) { return m.hair; }, true, 14000);
    apply_tint(morph_skin_tint, "skin",
               [](const MaterialTexture& m) { return m.skin; }, false, 14006);
    apply_tint(morph_eye_tint, "eye", [](const MaterialTexture& m) { return m.eye; }, false,
               14000);

    if (!area_name.empty()) {
      const std::string area_entry =
          area_name.find('.') == std::string::npos ? area_name + ".are" : area_name;
      const auto resolved = manager.resolve(area_entry);
      if (resolved.missing()) {
        std::cerr << "dao-view: area not found: " << area_name << '\n';
        return 1;
      }
      const auto area = dao::world::read_area_objects_from_rim(
          manager.root() / resolved.winner->container, resolved.winner->name);
      std::vector<const dao::world::AreaObject*> candidates;
      for (const auto& object : area.objects) {
        if (object.kind == "creature" || object.kind == "placeable") {
          candidates.push_back(&object);
        }
      }
      if (candidates.empty()) {
        std::cerr << "dao-view: area has no placed creatures: " << area_name << '\n';
        return 1;
      }
      const auto chosen =
          static_cast<std::size_t>(std::max(0, object_index)) % candidates.size();
      const auto& object = *candidates[chosen];
      scene.placed = true;
      scene.placement = dao::render::placement_matrix(object.position, object.orientation);
      std::cerr << "placed " << object.kind << " #" << chosen << " tag "
                << object.tag.value_or("-") << " at (" << object.position[0] << ", "
                << object.position[1] << ", " << object.position[2] << ") yaw quaternion ("
                << object.orientation[0] << ", " << object.orientation[1] << ", "
                << object.orientation[2] << ", " << object.orientation[3] << ")\n";
    }

    if (!offscreen.empty()) {
      if (repeat > 1) {
        Camera camera;
        compute_camera(scene, height, camera);
        if (yaw_override) {
          camera.yaw = *yaw_override;
        }
        if (scene.placed) {
          camera.center_x = scene.placement.m[12];
          camera.center_y = scene.placement.m[13];
          camera.center_z = scene.placement.m[14];
        }
        if (instance_count > 1) {
          const float spread =
              static_cast<float>(instance_count - 1) * 0.35F + scene_extent(scene);
          camera.distance = std::max(camera.distance,
                                     camera.focal * spread * 1.6F / static_cast<float>(width));
        }
        const auto prepared = prepare_scene(scene, instance_count);
        auto backend = make_backend(prefer_vulkan);
        const auto started = std::chrono::steady_clock::now();
        for (int index = 0; index < repeat; ++index) {
          static_cast<void>(render_scene_backend(*backend, prepared, camera, width, height));
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - started)
                                 .count();
        std::cout << repeat << " frames in " << elapsed << " ms ("
                  << elapsed / static_cast<double>(repeat) << " ms/frame, "
                  << (prefer_vulkan ? "vulkan" : "software") << ")\n";
      }
      return render_offscreen(scene, width, height, offscreen, prefer_vulkan, instance_count,
                              yaw_override, focus_top);
    }
    const std::string title = models.size() > 1 ? "Dragon Age scene" : "Dragon Age model: " + models.front();
    return render_window(scene, width, height, title);
  } catch (const std::exception& error) {
    std::cerr << "dao-view: " << error.what() << '\n';
    return 2;
  }
}
