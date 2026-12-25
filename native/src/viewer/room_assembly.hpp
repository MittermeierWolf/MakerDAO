#pragma once
// Room / lightmap / effect / sky assembly for the area viewer (extracted from
// run_area_view): loads environment RML rooms, OPF collision, baked lightmaps,
// fxe_* effect sprites and the ARL skydome into the scene accumulator.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/scene.hpp"
#include "viewer/effects.hpp"
#include "viewer/room.hpp"
#include "viewer/lighting.hpp"
#include "viewer/collision.hpp"

namespace dao::viewer {

struct FxInstance {
  std::string kind;
  std::string name;
  std::string source;
  Mat4 world{};
  std::array<float, 3> local_offset{0.0F, 0.0F, 0.0F};
  std::array<float, 4> local_rotation{0.0F, 0.0F, 0.0F, 1.0F};
  int particle_count = 1;
  float lifetime = 1.0F;
  float spawn_radius = 0.0F;
  float spawn_height = 0.0F;
  float base_width = 1.0F;
  float base_height = 1.0F;
  std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
  float fps = 0.0F;
  std::vector<FxCurveKey> keys;
  bool oriented = false;
  float scale = 1.0F;
  float brightness = 1.0F;
  bool bottom_anchor = false;
  std::uint32_t seed = 0;
};
struct FxKind {
  std::string material;
  dao::render::Blend blend = dao::render::Blend::Additive;
  std::vector<dao::render::MeshData> frames;
};

struct RoomAssemblyState {
  const dao::world::AreaObjects& area;
  ResourceManager& manager;
  const std::string& area_env;
  const std::vector<const AreaObject*>& creatures;
  CollisionSoup& collision;
  Accumulator& accumulator;
  const std::array<double, 3>& look_at;
  const bool& has_look_at;
  const float& room_radius;
  const double& room_scale;
  const double& tile_shrink;
  const std::vector<std::int64_t>& exclude_flags;
  const std::vector<std::string>& exclude_models;
  const bool& render_rooms;
  bool& interactive;
  bool& cut_requested;
  const double& cut_time;
  const std::optional<dao::world::PlaybackSample>& cut_sample;
  std::optional<dao::world::CutScene>& cut_scene_data;
  std::optional<dao::world::Stage>& cut_stage_data;
  const bool& cut_has_stage;
  const dao::world::StagePlacement& cut_stage_placement;
  const std::map<std::string, dao::world::CubNode>& cut_cub_nodes;
  const std::map<int, std::string>& cut_weapon_part_names;
  std::vector<double>& cut_actor_heights;
  const std::optional<dao::content::SaveGame>& loaded_save;
  std::vector<FxInstance>& fx_instances;
  std::map<std::string, FxKind>& fx_kinds;
  std::map<std::string, dao::render::Texture>& fx_textures;
  dao::render::MeshData& sky_mesh;
  dao::render::Texture& sky_texture;
  bool& has_sky;
  bool& sky_textured;
};

void assemble_area_rooms(RoomAssemblyState& state);

}  // namespace dao::viewer
