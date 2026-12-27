#pragma once
// Script-requested standalone cuts inside an interactive gameplay pass.
// LoadCutscene from module-start / area-load scripts used to be logged only;
// the new-game flow now plays those cuts in the loaded area (once each, with
// their EndScript and FinalPos/FinalOri applied) before opening talks/gameplay.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/actors.hpp"
#include "viewer/audio.hpp"
#include "viewer/collision.hpp"
#include "viewer/cut_binding.hpp"
#include "viewer/area_setup.hpp"

namespace dao::viewer {

struct ScriptCutState {
  bool& suppress_player_body;
  bool& cut_has_stage;
  double& cut_time;
  double& cut_play_time;
  std::string& active_cut_name;
  const std::string& area_name;
  ResourceManager& manager;
  dao::world::AreaObjects& area;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::set<std::string>& preloaded_role_tags;
  std::optional<dao::world::CutScene>& cut_scene_data;
  std::optional<dao::world::PlaybackSample>& cut_sample;
  std::optional<dao::world::Stage>& cut_stage_data;
  dao::world::StagePlacement& cut_stage_placement;
  CutLookAtRuntime& cut_lookat;
  std::map<std::string, dao::world::CubNode>& cut_cub_nodes;
  std::map<std::string, std::vector<std::size_t>>& cut_actor_by_tag;
  std::map<std::string, std::vector<std::size_t>>& cut_actor_by_suffix;
  std::map<std::string, std::size_t>& cut_actor_tag_cursor;
  std::map<std::string, std::size_t>& cut_actor_suffix_cursor;
  std::vector<double>& cut_actor_heights;
  std::set<std::pair<std::size_t, std::size_t>>& cut_voice_triggered;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  std::unique_ptr<VoiceAudioOutput>& cut_audio;
  std::map<std::string, std::vector<std::int16_t>>& cut_voice_pcm;
#endif
  const std::array<double, 3>& conversation_turn_offset;
  std::function<std::optional<double>(double, double, double)> cut_ground_height;
  std::function<double(const dao::world::CutActor&)> cut_actor_height;
  std::function<void()> reset_cut_lookat;
  std::function<void(double)> simulate_lookat_to;
  std::function<void(const dao::world::PlaybackSample&, double)> refresh_cut_bodies_final;
  std::function<const dao::world::FxActorBlueprint*(const std::string&)> face_blueprint_for;
  std::function<const dao::world::Animation*(const std::string&)> resolve_cut_clip_anim;
  double& player_x;
  double& player_y;
  double& player_z;
  double& player_yaw;
  std::optional<WalkBody>& walk_body;
};

/// Loads a requested cut into the current area and binds matching area bodies.
/// Missing/protected/other-area cuts are reported and return false.
[[nodiscard]] bool script_cut_start(ScriptCutState& state, const std::string& cut_resref);

/// Applies FinalPos/FinalOri to bound bodies/area rows, restores ambient
/// bodies and clears the active cut playback state.
void script_cut_end(ScriptCutState& state);

}  // namespace dao::viewer
