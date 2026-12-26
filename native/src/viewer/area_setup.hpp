#pragma once
// Cut playback / area environment bootstrap (extracted from run_area_view):
// cutscene resolution and playback sampling, cut player gender lookup, ARE
// environment + navigation loading and active-party template tag resolution.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/room.hpp"
#include "viewer/cut_binding.hpp"

namespace dao::viewer {

[[nodiscard]] bool resolve_cut_player_female(
    const ResourceManager& manager,
    const std::vector<std::pair<std::string, std::string>>& cut_roles,
    const std::string& player_template);

struct CutPlaybackState {
  ResourceManager& manager;
  int& limit;
  bool limit_given = false;
  const std::string& cut_name;
  const std::string& area_name;
  double cut_time = 0.0;
  const std::array<double, 3>& conversation_turn_offset;
  std::optional<dao::world::CutScene>& cut_scene_data;
  std::string& active_cut_name;
  bool& cut_has_stage;
  std::optional<dao::world::Stage>& cut_stage_data;
  dao::world::StagePlacement& cut_stage_placement;
  std::optional<dao::world::PlaybackSample>& cut_sample;
  std::vector<double>& cut_actor_heights;
  std::map<std::string, dao::world::CubNode>& cut_cub_nodes;
  std::map<std::string, std::vector<std::size_t>>& cut_actor_by_tag;
  std::map<std::string, std::vector<std::size_t>>& cut_actor_by_suffix;
};

struct CutPlaybackResult {
  bool ok = true;
  int exit_code = 0;
};

CutPlaybackResult load_cut_playback(CutPlaybackState& state);

struct AreaEnvironmentResult {
  std::string area_env;
  std::optional<dao::world::NavGrid> navigation;
};

[[nodiscard]] AreaEnvironmentResult load_area_environment(
    const ResourceManager& manager, const dao::content::Resolution& area_resolution);

[[nodiscard]] std::vector<std::pair<std::string, std::string>> build_active_party(
    const ResourceManager& manager, const std::vector<std::string>& party_templates,
    bool cut_requested);

}  // namespace dao::viewer
