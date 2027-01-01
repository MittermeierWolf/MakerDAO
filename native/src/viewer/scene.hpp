#pragma once
// scene viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"

namespace dao::viewer {

[[nodiscard]] Mat4 y_up_to_z_up();

/// Apply each `mshh` sub-mesh's bind translation/rotation (`.mmh` `trsl`/`rota`)
/// to the vertices produced by `build_render_model`. Mesh chunks are authored in
/// their node's local space: double-door halves live at 0..2 m and ~4..6 m after
/// their node translation, and door clips rotate each node around that origin.
void apply_submesh_node_transforms(dao::world::RenderModel& model,
                                   const dao::world::ModelHierarchy& hierarchy);

/// World-space AABB (area Z-up) of a placed model's transformed vertices.
struct ModelBounds {
  std::array<float, 3> minimum{std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max()};
  std::array<float, 3> maximum{std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest()};
};


[[nodiscard]] ModelBounds transformed_model_bounds(const dao::world::RenderModel& model,
                                                   const Mat4& placement);

/// One draw batch: every sub-mesh that shares a material.
struct MaterialResources;

struct Batch {
  std::string material;
  dao::render::Texture texture;
  bool alpha_test = false;
  dao::render::Texture tint_mask;
  int tint_class = 0;  // 0 none, 1 hair, 2 skin, 3 eyes
  float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  bool tint_luminance = false;
  /// Flat colour used when the batch has no texture (debug markers).
  dao::render::Color colour{214, 208, 196, 255};
  /// Debug markers keep their exact colour instead of being shaded.
  bool unlit = false;
  /// At least one vertex carries a baked lightmap colour; the room already
  /// supplies its lighting, so the viewer's normal lamp is not applied.
  bool lightmapped = false;
  /// Shared material resources (diffuse/tint/normal/spec maps and params).
  /// Set by ``load_area_materials``; batches split per room/lightmap reuse the
  /// same decoded textures instead of duplicating them for every room.
  const struct MaterialResources* material_res = nullptr;
  /// Room whose ``_ll`` level lights/ambient light this batch (-1 = none).
  int lighting_room = -1;
  /// Baked lightmap atlas this batch samples (nullptr = vertex lightmap only).
  const dao::render::Texture* lightmap_texture = nullptr;
  /// Runtime shadow participation inherited from the model hierarchy ``mshh``
  /// flags (``6176`` castRuntimeShadow, ``6304`` receiveRuntimeShadow).
  bool cast_shadow = false;
  bool receive_shadow = false;
  /// Batch came from an RML room model placement (static level architecture).
  bool room_level = false;
  std::vector<dao::render::Vertex> vertices;
  std::vector<std::uint32_t> indices;
};

/// Decoded material maps and parameters shared by all batches using a material.
struct MaterialResources {
  dao::render::Texture texture;
  dao::render::Texture tint_mask;
  dao::render::Texture normal_map;
  dao::render::Texture specular_mask;
  bool alpha_test = false;
  int tint_class = 0;  // 0 none, 1 hair, 2 skin, 3 eyes
  float falloff[4] = {0.0F, 0.0F, 1.5F, 1.5F};  // mml_vFalloffParams
  float specular_mult = 1.0F;                   // mml_fSpecularReflectionMult
};

/// Persistent per-area caches (cleared by the area loader). The map nodes keep
/// stable addresses, so batches/draw items can point into them.
[[nodiscard]] std::map<std::string, MaterialResources>& material_resource_cache();
[[nodiscard]] std::map<std::string, dao::render::Texture>& lightmap_atlas_cache();

/// Convert a DAO PC normal map (DXT5nm: X in alpha, Y in the grayscale RGB
/// channel, Z reconstructed) into an ordinary RGB tangent-space normal map so
/// blending and sampling can use the standard decode.
void unpack_dxt5nm_normal(dao::render::Texture& texture);

/// Perturb a batch's vertex normals with a tangent-space normal map. The
/// software and Vulkan backends evaluate lighting per vertex from the view-space
/// normal, so sampling the map at each vertex's UV gives the face/brow/age
/// normal detail a real shading response without changing the vertex format.
void apply_vertex_normal_map(Batch& batch, const dao::render::Texture& normal_map);

struct Accumulator {
  std::vector<dao::render::Vertex> vertices;
  std::vector<std::uint32_t> indices;
  std::array<float, 3> minimum{std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max()};
  std::array<float, 3> maximum{std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest()};

  std::vector<std::array<float, 6>> actor_bounds;  // per-actor world AABB
  std::map<std::string, Batch> batches;

  void begin_actor() { actor_bounds.push_back({std::numeric_limits<float>::max(),
                                               std::numeric_limits<float>::max(),
                                               std::numeric_limits<float>::max(),
                                               std::numeric_limits<float>::lowest(),
                                               std::numeric_limits<float>::lowest(),
                                               std::numeric_limits<float>::lowest()}); }

  void grow_actor(float x, float y, float z) {
    auto& box = actor_bounds.back();
    box[0] = std::min(box[0], x);
    box[1] = std::min(box[1], y);
    box[2] = std::min(box[2], z);
    box[3] = std::max(box[3], x);
    box[4] = std::max(box[4], y);
    box[5] = std::max(box[5], z);
  }

  /// Add an axis-aligned octahedron marker for objects that carry no geometry
  /// (waypoints, sound emitters, triggers, stages). Written straight into its own
  /// batch so it never enters the actor bounds used for framing.
  void append_marker(const Mat4& world, const std::string& material,
                     dao::render::Color colour, float radius) {
    auto& batch = batches[material];
    batch.material = material;
    batch.colour = colour;
    batch.unlit = true;
    batch.cast_shadow = false;
    batch.receive_shadow = false;
    const auto base = static_cast<std::uint32_t>(batch.vertices.size());
    const float unit[6][3] = {{radius, 0.0F, 0.0F},  {-radius, 0.0F, 0.0F},
                              {0.0F, radius, 0.0F},  {0.0F, -radius, 0.0F},
                              {0.0F, 0.0F, radius},  {0.0F, 0.0F, -radius}};
    for (const auto& corner : unit) {
      dao::render::Vertex vertex;
      vertex.px = world.m[0] * corner[0] + world.m[4] * corner[1] + world.m[8] * corner[2] +
                  world.m[12];
      vertex.py = world.m[1] * corner[0] + world.m[5] * corner[1] + world.m[9] * corner[2] +
                  world.m[13];
      vertex.pz = world.m[2] * corner[0] + world.m[6] * corner[1] + world.m[10] * corner[2] +
                  world.m[14];
      const float length = radius > 0.0F ? radius : 1.0F;
      vertex.nx = corner[0] / length;
      vertex.ny = corner[1] / length;
      vertex.nz = corner[2] / length;
      vertex.u = 0.0F;
      vertex.v = 0.0F;
      batch.vertices.push_back(vertex);
    }
    static const std::uint32_t kFaces[8][3] = {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4},
                                               {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
    for (const auto& face : kFaces) {
      batch.indices.push_back(base + face[0]);
      batch.indices.push_back(base + face[1]);
      batch.indices.push_back(base + face[2]);
    }
  }

  void append(const RenderModel& model, const Mat4& world,
              const dao::world::SkinData* skin = nullptr,
              const dao::world::ModelHierarchy* hierarchy = nullptr,
              const std::vector<dao::world::RoomLightmapAtlas>* lightmaps = nullptr,
              const std::map<std::string, dao::render::Texture>* lightmap_textures = nullptr,
              const std::map<std::string, std::string>* suffixes = nullptr,
              int lighting_room = -1, bool room_level = false) {
    std::size_t appended = 0;
    const std::size_t call_begin = vertices.size();
    const auto lower = [](std::string text) {
      std::transform(text.begin(), text.end(), text.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return text;
    };
    for (const auto& submesh : model.submeshes) {
      const dao::world::RoomLightmapAtlas* lightmap = nullptr;
      const dao::render::Texture* lightmap_texture = nullptr;
      if (lightmaps != nullptr && lightmap_textures != nullptr && suffixes != nullptr) {
        if (const auto found_suffix = suffixes->find(submesh.name);
            found_suffix != suffixes->end()) {
          const auto wanted = lower(found_suffix->second);
          for (const auto& entry : *lightmaps) {
            if (lower(entry.suffix) == wanted) {
              lightmap = &entry;
              break;
            }
          }
          if (lightmap != nullptr) {
            if (const auto found_texture = lightmap_textures->find(lower(lightmap->atlas));
                found_texture != lightmap_textures->end() &&
                found_texture->second.width > 0) {
              lightmap_texture = &found_texture->second;
            }
          }
        }
      }
      // One bucket per (material, room lights, lightmap atlas): the engine
      // draws each room object as its own material instance with its room's
      // static light set, and a per-pixel lightmap needs one atlas per draw.
      std::string batch_key = submesh.material;
      if (lighting_room >= 0) {
        batch_key += "#R";
        batch_key += std::to_string(lighting_room);
      }
      batch_key += "#L";
      batch_key += (lightmap != nullptr && lightmap_texture != nullptr) ? lower(lightmap->atlas)
                                                                        : std::string("none");
      const bool cast_shadow = submesh.cast_runtime_shadow;
      const bool receive_shadow = submesh.receive_runtime_shadow;
      if (const auto existing = batches.find(batch_key);
          existing != batches.end() &&
          (existing->second.cast_shadow != cast_shadow ||
           existing->second.receive_shadow != receive_shadow ||
           existing->second.room_level != room_level)) {
        batch_key += cast_shadow ? "#Scr" : "#Snc";
        batch_key += receive_shadow ? "r" : "n";
        if (room_level) {
          batch_key += "#RL";
        }
      }
      auto& batch = batches[batch_key];
      batch.material = submesh.material;
      batch.lighting_room = lighting_room;
      batch.cast_shadow = cast_shadow;
      batch.receive_shadow = receive_shadow;
      batch.room_level = room_level;
      if (lightmap_texture != nullptr) {
        batch.lightmapped = true;
        batch.lightmap_texture = lightmap_texture;
      }
      const auto base = static_cast<std::uint32_t>(vertices.size());
      std::size_t vertex_index = 0;
      for (const auto& source : submesh.vertices) {
        dao::render::Vertex vertex;
        vertex.px = world.m[0] * source.px + world.m[4] * source.py + world.m[8] * source.pz +
                    world.m[12];
        vertex.py = world.m[1] * source.px + world.m[5] * source.py + world.m[9] * source.pz +
                    world.m[13];
        vertex.pz = world.m[2] * source.px + world.m[6] * source.py + world.m[10] * source.pz +
                    world.m[14];
        float nx = world.m[0] * source.nx + world.m[4] * source.ny + world.m[8] * source.nz;
        float ny = world.m[1] * source.nx + world.m[5] * source.ny + world.m[9] * source.nz;
        float nz = world.m[2] * source.nx + world.m[6] * source.ny + world.m[10] * source.nz;
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length > 0.0F) {
          nx /= length;
          ny /= length;
          nz /= length;
        }
        vertex.nx = nx;
        vertex.ny = ny;
        vertex.nz = nz;
        vertex.u = source.u;
        vertex.v = source.v;
        if (lightmap_texture != nullptr && lightmap != nullptr) {
          const float lu = lightmap->rectangle[0] + source.u2 * lightmap->rectangle[2];
          const float lv = lightmap->rectangle[1] + source.v2 * lightmap->rectangle[3];
          const int tx = std::clamp(
              static_cast<int>(lu * static_cast<float>(lightmap_texture->width)), 0,
              lightmap_texture->width - 1);
          const int ty = std::clamp(
              static_cast<int>(lv * static_cast<float>(lightmap_texture->height)), 0,
              lightmap_texture->height - 1);
          const auto* texel =
              lightmap_texture->rgba.data() +
              (static_cast<std::size_t>(ty) * static_cast<std::size_t>(lightmap_texture->width) +
               static_cast<std::size_t>(tx)) *
                  4;
          // Raw lightmap RGB (Static1 adds it without exposure) and atlas UVs
          // for per-pixel sampling; the alpha channel is the illumination mask
          // that scales live static lights.
          vertex.lr = static_cast<float>(texel[0]) / 255.0F;
          vertex.lg = static_cast<float>(texel[1]) / 255.0F;
          vertex.lb = static_cast<float>(texel[2]) / 255.0F;
          vertex.u2 = lu;
          vertex.v2 = lv;
        }
        if (skin != nullptr && appended < skin->chunks.size() &&
            vertex_index < skin->chunks[appended].vertices.size()) {
          const auto& blend = skin->chunks[appended].vertices[vertex_index];
          const auto* mapping = hierarchy != nullptr ? hierarchy->palette_for(submesh.name)
                                                     : nullptr;
          for (int slot = 0; slot < 4; ++slot) {
            std::int32_t bone = blend.indices[slot];
            if (mapping != nullptr && bone >= 0 &&
                static_cast<std::size_t>(bone) < mapping->size()) {
              bone = static_cast<std::int32_t>((*mapping)[static_cast<std::size_t>(bone)]);
            }
            vertex.bones[slot] = static_cast<std::uint16_t>(bone >= 0 ? bone : 0);
            vertex.weights[slot] = blend.weights[slot];
          }
        }
        vertices.push_back(vertex);
        ++vertex_index;
        grow_actor(vertex.px, vertex.py, vertex.pz);
        minimum[0] = std::min(minimum[0], vertex.px);
        minimum[1] = std::min(minimum[1], vertex.py);
        minimum[2] = std::min(minimum[2], vertex.pz);
        maximum[0] = std::max(maximum[0], vertex.px);
        maximum[1] = std::max(maximum[1], vertex.py);
        maximum[2] = std::max(maximum[2], vertex.pz);
      }
      for (const auto index : submesh.indices) {
        indices.push_back(base + index);
      }
      ++appended;
      // Same geometry, one bucket per material for texturing.
      const auto offset = static_cast<std::uint32_t>(batch.vertices.size());
      batch.vertices.insert(batch.vertices.end(), vertices.begin() + base, vertices.end());
      for (const auto index : submesh.indices) {
        batch.indices.push_back(offset + index);
      }
    }
    if (std::getenv("DAO_ACTOR_BBOX") != nullptr && appended > 0) {
      // Per-part world bounds: this is how a head that sinks into the collar stops
      // being a guess about axes and becomes a number.
      float low[3] = {1e9F, 1e9F, 1e9F};
      float high[3] = {-1e9F, -1e9F, -1e9F};
      for (std::size_t index = call_begin; index < vertices.size(); ++index) {
        const float point[3] = {vertices[index].px, vertices[index].py, vertices[index].pz};
        for (int axis = 0; axis < 3; ++axis) {
          low[axis] = std::min(low[axis], point[axis]);
          high[axis] = std::max(high[axis], point[axis]);
        }
      }
      std::printf("  part %-22s x[%+.3f,%+.3f] y[%+.3f,%+.3f] z[%+.3f,%+.3f]\n",
                  model.submeshes.empty() ? "?" : model.submeshes[0].material.c_str(),
                  low[0], high[0], low[1], high[1], low[2], high[2]);
    }
  }
};

}  // namespace dao::viewer
