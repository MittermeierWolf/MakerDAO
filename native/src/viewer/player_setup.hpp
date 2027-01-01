#pragma once
// Player spawn placement and body setup for the area viewer (extracted from
// run_area_view): --waypoint/--at/first-creature spawn point, player body
// assembly and idle/walk/jog clip loading.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/appearance.hpp"
#include "viewer/player.hpp"
#include "viewer/combat_anim.hpp"

namespace dao::viewer {

struct PlayerSetupState {
  PlayerBody& player_body;
  const ResourceManager& manager;
  const dao::world::AreaObjects& area;
  const std::string& spawn_waypoint;
  const std::string& area_name;
  const bool& has_look_at;
  const std::array<double, 3>& look_at;
  const std::vector<const AreaObject*>& creatures;
  float center_x = 0.0F;
  float center_y = 0.0F;
  float center_z = 0.0F;
  const bool& interactive;
  const std::string& player_template;
  const bool& cut_requested;
  const AppearanceTable& appearances;
  VariationTables& tables;
  const std::string& player_morph;
  const HeadMorphOverrides* morph_overrides = nullptr;
  const HeadMorph* saved_morph = nullptr;
  const std::optional<double>& loaded_yaw;
  MaterialCache& actor_materials;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::map<std::string, dao::world::Animation>& idle_cache;
};

struct PlayerSetupResult {
  bool ok = true;
  std::array<double, 3> player_start{0.0, 0.0, 0.0};
  double spawn_yaw = 0.0;
};

[[nodiscard]] PlayerSetupResult setup_player_body(PlayerSetupState& state);

}  // namespace dao::viewer
