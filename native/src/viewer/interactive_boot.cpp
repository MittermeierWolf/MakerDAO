#include "viewer/interactive_boot.hpp"

namespace dao::viewer {

void start_cut_voice_session(CutPlaybackBootState& state) {
  const bool cut_playback = state.cut_playback;
  const bool interactive = state.interactive;
  const auto& cut_scene_data = state.cut_scene_data;
  const double cut_play_time = state.cut_play_time;
  const bool cut_subtitles = state.cut_subtitles;
  auto& cut_voice_triggered = state.cut_voice_triggered;
  const auto& facial_group = state.facial_group;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  auto& cut_audio = state.cut_audio;
  auto& cut_voice_pcm = state.cut_voice_pcm;
  (void)cut_voice_pcm;
  (void)cut_voice_triggered;
  (void)facial_group;
  if (cut_playback || interactive) {
    cut_audio = std::make_unique<VoiceAudioOutput>();
    if (!cut_audio->open()) {
      std::printf("audio: no audio device, continuing silent\n");
      std::fflush(stdout);
      cut_audio.reset();
    } else {
      std::printf("audio: SDL output 48000 Hz stereo, music/ambient/voice mixer\n");
      std::fflush(stdout);
    }
  }
  if (cut_playback) {
    for (std::size_t actor_index = 0; actor_index < cut_scene_data->actors.size(); ++actor_index) {
      const auto& actor = cut_scene_data->actors[actor_index];
      for (std::size_t track_index = 0; track_index < actor.tracks.size(); ++track_index) {
        const auto& track = actor.tracks[track_index];
        if (track.type_id != 23 || track.no_vo_in_game != 0 || track.strref == 0) {
          continue;
        }
        const auto [group, offset] = facial_group(track);
        if (!group.empty() && track.start + offset < cut_play_time - 1e-6) {
          cut_voice_triggered.emplace(actor_index, track_index);
        }
      }
    }
    std::printf("cut playback: '%.1fs' loop, Esc quits, subtitles %s\n", cut_scene_data->duration,
                cut_subtitles ? "on" : "off (--cut-subtitles)");
    std::fflush(stdout);
  }
#else
  (void)cut_playback;
  (void)cut_scene_data;
  (void)cut_play_time;
  (void)cut_subtitles;
  (void)cut_voice_triggered;
  (void)facial_group;
#endif
}

void attach_door_colliders(std::vector<DoorBody>& doors, std::optional<WalkBody>& walk_body) {
  if (!walk_body || !walk_body->world) {
    return;
  }
  for (auto& door : doors) {
    if (door.open || !door.collision_bodies.empty() || door.collision.primitives.empty()) {
      continue;
    }
    door.collision_bodies =
        dao::physics::add_placeable_collision_bodies(*walk_body->world, door.collision, false);
  }
}

void ensure_area_walk_body(EnsureWalkState& state) {
  const auto& manager = state.manager;
  const auto& area = state.area;
  const auto& area_env = state.area_env;
  auto& doors = state.doors;
  auto& walk_body = state.walk_body;
  auto& player_x = state.player_x;
  auto& player_y = state.player_y;
  auto& player_z = state.player_z;
  const auto& door_object_indices = state.door_object_indices;
  auto& trigger_volumes = state.trigger_volumes;
  auto& trigger_inside = state.trigger_inside;
  auto& triggers_ready = state.triggers_ready;

  if (walk_body) {
    return;
  }
  // Rebuilding the Jolt world (e.g. leaving debug noclip) invalidates every
  // door collision body id from the old world. Clear them so a later door
  // open does not call remove_body with stale ids and crash the process.
  for (auto& door : doors) {
    door.collision_bodies.clear();
  }
  walk_body = build_walk_body(manager, area, area_env, {player_x, player_y, player_z},
                              &door_object_indices);
  walk_body->settle();
  attach_door_colliders(doors, walk_body);
  player_z = walk_body->position()[2];
  trigger_volumes = dao::world::read_trigger_volumes(area);
  trigger_inside.assign(trigger_volumes.size(), false);
  if (state.loaded_from_save) {
    // CCObject::RaiseEnterOrExitEvent is suppressed while the area loads from
    // a save (area->loadingFromSave); triggers the hero is already inside are
    // part of the initial trigger set, not a fresh enter.
    for (std::size_t index = 0; index < trigger_volumes.size(); ++index) {
      if (dao::world::trigger_contains(trigger_volumes[index], player_x, player_y)) {
        trigger_inside[index] = true;
      }
    }
  }
  triggers_ready = true;
  if (std::getenv("DAO_WALK_DEBUG") != nullptr) {
    std::printf("walk: physics %s bodies %zu at (%.2f, %.2f, %.2f)\n",
                walk_body->collisions ? "jolt" : "null", walk_body->world->body_count(), player_x,
                player_y, player_z);
  }
}

}  // namespace dao::viewer
