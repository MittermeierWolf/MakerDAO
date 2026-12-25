#pragma once
// Dialogue line-cut lifecycle for the area viewer (extracted from the dialogue
// lambda wiring in run_area_view): ending a conversation line's cut scene and
// starting the embedded/``CUTR`` cut scene of the current dialogue line.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/audio.hpp"
#include "viewer/actors.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/cut_binding.hpp"
#include "viewer/collision.hpp"

#include <functional>

namespace dao::viewer {

/// Shell state captured by the dialogue line-cut lifecycle lambdas.
struct DialogueCutState {
  bool& dialogue_cut_active;
  bool& dialogue_cut_ended;
  bool& dialogue_camera_active;
  bool& cut_playback;
  bool& cut_requested;
  bool& suppress_player_body;
  bool& dialogue_rigid_models_added;
  bool& dialogue_line_has_vo;
  bool& cut_has_stage;
  std::size_t& bound;
  int& cut_play_last_line;
  std::size_t& dialogue_rigid_model_base;
  double& player_x;
  double& player_y;
  double& player_z;
  double& player_yaw;
  double& cut_time;
  double& cut_play_time;
  double& dialogue_cut_duration;
  std::string& active_cut_name;
  const std::string& area_name;
  ResourceManager& manager;
  dao::world::AreaObjects& area;
  Dialogue& dialogue;
  std::optional<WalkBody>& walk_body;
  std::vector<const AreaObject*>& creatures;
  std::vector<DoorBody>& doors;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::set<std::string>& preloaded_role_tags;
  std::vector<std::size_t>& dialogue_hidden_door_indices;
  std::vector<DoorBody>& cut_rigid_models;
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
  std::function<void()> continue_cut_lookat_to_next_line;
  std::function<void(double)> simulate_lookat_to;
  std::function<void(const dao::world::PlaybackSample&, double)> refresh_cut_bodies_final;
  std::function<const dao::world::FxActorBlueprint*(const std::string&)> face_blueprint_for;
  std::function<const dao::world::Animation*(const std::string&)> resolve_cut_clip_anim;
};

void dialogue_cut_end(DialogueCutState& state);
void dialogue_cut_maybe_start(DialogueCutState& state);

}  // namespace dao::viewer
