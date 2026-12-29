#pragma once
// Interactive boot helpers (extracted from run_area_view): cut playback audio
// start / initial voice trigger scan and walk-body / door-collider lazy build.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/audio.hpp"
#include "viewer/actors.hpp"
#include "viewer/collision.hpp"
#include "viewer/triggers.hpp"
#include "viewer/cut_binding.hpp"

namespace dao::viewer {

struct CutPlaybackBootState {
  bool cut_playback = false;
  bool interactive = false;
  const std::optional<dao::world::CutScene>& cut_scene_data;
  double cut_play_time = 0.0;
  bool cut_subtitles = false;
  std::set<std::pair<std::size_t, std::size_t>>& cut_voice_triggered;
  std::function<std::pair<std::string, double>(const dao::world::CutTrack&)> facial_group;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  std::unique_ptr<VoiceAudioOutput>& cut_audio;
  std::map<std::string, std::vector<std::int16_t>>& cut_voice_pcm;
#endif
};

void start_cut_voice_session(CutPlaybackBootState& state);

void attach_door_colliders(std::vector<DoorBody>& doors, std::optional<WalkBody>& walk_body);

struct EnsureWalkState {
  const ResourceManager& manager;
  const dao::world::AreaObjects& area;
  const std::string& area_env;
  std::vector<DoorBody>& doors;
  std::optional<WalkBody>& walk_body;
  double& player_x;
  double& player_y;
  double& player_z;
  const std::set<std::size_t>& door_object_indices;
  std::vector<dao::world::TriggerVolume>& trigger_volumes;
  std::vector<bool>& trigger_inside;
  bool& triggers_ready;
  bool loaded_from_save = false;
};

void ensure_area_walk_body(EnsureWalkState& state);

}  // namespace dao::viewer
