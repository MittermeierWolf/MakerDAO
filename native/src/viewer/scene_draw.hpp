#pragma once
// Scene draw pass for the area viewer (extracted from run_area_view): sky,
// static batches, live actors, doors, player body, hover/interactable glow and
// effect sprites under one view-projection.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/actors.hpp"
#include "viewer/player.hpp"
#include "viewer/room_assembly.hpp"
#include "viewer/effects.hpp"
#include "viewer/collision.hpp"

namespace dao::viewer {

struct SceneDrawState {
  dao::render::Backend& backend;
  const int& render_width;
  const int& render_height;
  const bool& has_sky;
  const bool& sky_textured;
  dao::render::MeshData& sky_mesh;
  dao::render::Texture& sky_texture;
  std::vector<dao::render::DrawItem>& items;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  const std::vector<DoorBody>& doors;
  const std::vector<DoorBody>& cut_rigid_models;
  PlayerBody& player_body;
  std::optional<WalkBody>& walk_body;
  const std::chrono::steady_clock::time_point& fire_clock_start;
  bool& suppress_player_body;
  const std::string& hover_glow_tag;
  const bool& hover_glow_hostile;
  int& hover_mouse_x;
  int& hover_mouse_y;
  bool& hover_mouse_valid;
  const std::vector<InteractableProp>& interactable_props;
  const std::vector<FxInstance>& fx_instances;
  std::map<std::string, FxKind>& fx_kinds;
  std::map<std::string, dao::render::Texture>& fx_textures;
};

/// Draw the area's `fxe_*` particle/fog emitters into an already-open frame.
/// Returns the number of cards drawn.
[[nodiscard]] std::uint32_t draw_fx_cards(dao::render::Backend& backend,
                                          const dao::render::Mat4& view_projection,
                                          const std::array<double, 3>& eye_render,
                                          const std::array<double, 3>& target_render,
                                          const std::vector<FxInstance>& fx_instances,
                                          std::map<std::string, FxKind>& fx_kinds,
                                          std::map<std::string, dao::render::Texture>& fx_textures,
                                          double fx_time);

void draw_area_scene(SceneDrawState& state, const dao::render::Mat4& view_projection,
                     const std::array<double, 3>& eye_render,
                     const std::array<double, 3>& target_render);

}  // namespace dao::viewer
