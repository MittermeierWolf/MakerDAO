#include "viewer/script_cut.hpp"

namespace dao::viewer {

bool script_cut_start(ScriptCutState& state, const std::string& cut_resref) {
  if (state.cut_scene_data.has_value()) {
    script_cut_end(state);
  }
  const std::string cut_name = cut_resref.empty() ? std::string() : cut_resref;
  if (cut_name.empty()) {
    return false;
  }
  int playback_limit = 1000000;
  CutPlaybackState playback_state{.manager = state.manager,
                                  .limit = playback_limit,
                                  .limit_given = true,
                                  .cut_name = cut_name,
                                  .area_name = state.area_name,
                                  .cut_time = 0.0,
                                  .conversation_turn_offset = state.conversation_turn_offset,
                                  .cut_scene_data = state.cut_scene_data,
                                  .active_cut_name = state.active_cut_name,
                                  .cut_has_stage = state.cut_has_stage,
                                  .cut_stage_data = state.cut_stage_data,
                                  .cut_stage_placement = state.cut_stage_placement,
                                  .cut_sample = state.cut_sample,
                                  .cut_actor_heights = state.cut_actor_heights,
                                  .cut_cub_nodes = state.cut_cub_nodes,
                                  .cut_actor_by_tag = state.cut_actor_by_tag,
                                  .cut_actor_by_suffix = state.cut_actor_by_suffix};
  const CutPlaybackResult loaded = load_cut_playback(playback_state);
  if (!loaded.ok || !state.cut_scene_data.has_value()) {
    state.cut_scene_data.reset();
    state.cut_sample.reset();
    state.cut_stage_data.reset();
    state.cut_has_stage = false;
    return false;
  }
  auto& scene = *state.cut_scene_data;
  if (!scene.area.empty() && lower_text(scene.area) != lower_text(state.area_name)) {
    std::printf("script cut: %s targets area %s, current area %s; skipping\n",
                state.active_cut_name.c_str(), scene.area.c_str(), state.area_name.c_str());
    std::fflush(stdout);
    script_cut_end(state);
    return false;
  }
  if (scene.duration <= 0.0 || scene.duration >= 1000.0) {
    double duration = 0.0;
    for (const auto& actor : scene.actors) {
      for (const auto& track : actor.tracks) {
        if (track.end > 0.0 && track.end < 1000.0) {
          duration = std::max(duration, track.end + 0.25);
        }
      }
    }
    if (duration <= 0.05) {
      duration = 5.0;
    }
    scene.duration = duration;
  }
  state.cut_time = 0.0;
  state.cut_play_time = 0.0;
  state.cut_voice_triggered.clear();
  state.cut_actor_tag_cursor.clear();
  state.cut_actor_suffix_cursor.clear();
  state.reset_cut_lookat();

  // Bind area bodies whose tags match the cut actors. Cut-only/static actors
  // (masters, cameras, tool props) have no area body and keep playing through
  // their camera/movie tracks; intro cuts here are movie/camera cuts.
  std::map<std::string, ActorBody*> bodies_by_tag;
  for (auto& body : state.animated_actors) {
    if (!body) {
      continue;
    }
    body->cut_actor_index = -1;
    body->cut_actor_tag.clear();
    body->cut_layers.clear();
    body->use_cut_layers = false;
    body->cut_actor_visible = body->source_tag != "PLAYER" &&
                              state.preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
    body->world = body->home_world;
    body->face_pose.clear();
    body->face_level = 0;
    body->face_bindings.clear();
    body->face_blueprint = nullptr;
    const std::string tag = lower_text(body->source_tag);
    if (!tag.empty()) {
      bodies_by_tag.emplace(tag, body.get());
    }
  }
  const auto find_body = [&](const std::string& tag) -> ActorBody* {
    const auto it = bodies_by_tag.find(lower_text(tag));
    return it == bodies_by_tag.end() ? nullptr : it->second;
  };
  bool binds_player = false;
  std::size_t bound = 0;
  for (std::size_t index = 0; index < scene.actors.size(); ++index) {
    const auto& actor = scene.actors[index];
    const std::string tag = lower_text(actor.tag);
    const std::string mapping = lower_text(actor.mapping_tag);
    ActorBody* body = nullptr;
    if (!mapping.empty() && mapping != "owner" && mapping != "player") {
      body = find_body(mapping);
    }
    if (body == nullptr && !tag.empty()) {
      body = find_body(tag);
    }
    if (body == nullptr && mapping == "player") {
      body = find_body("player");
    }
    if (body == nullptr && tag.rfind("player", 0) == 0) {
      body = find_body("player");
    }
    if (body == nullptr) {
      const auto colon = tag.find(':');
      if (colon != std::string::npos) {
        body = find_body(tag.substr(colon + 1));
      }
    }
    if (body == nullptr && !actor.creature.empty()) {
      body = find_body(actor.creature);
    }
    if (body == nullptr) {
      continue;
    }
    body->cut_actor_index = static_cast<int>(index);
    body->cut_actor_tag = actor.tag;
    body->cut_actor_visible = true;
    if (lower_text(body->source_tag) == "player" || mapping == "player" ||
        tag.rfind("player", 0) == 0) {
      state.suppress_player_body = true;
      binds_player = true;
    }
    if (!body->facial_blueprint_name.empty() && body->skeleton != nullptr) {
      if (const auto* blueprint = state.face_blueprint_for(body->facial_blueprint_name)) {
        bind_face_rig(*body, *blueprint);
      }
    }
    ++bound;
  }
  (void)binds_player;
  state.cut_sample = dao::world::sample_playback(
      scene, 0.0, state.cut_has_stage ? &*state.cut_stage_data : nullptr, state.cut_stage_placement,
      state.cut_ground_height, state.cut_actor_height, state.conversation_turn_offset);
  state.simulate_lookat_to(0.0);
  state.refresh_cut_bodies_final(*state.cut_sample, 0.0);
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  if (!state.cut_audio) {
    state.cut_audio = std::make_unique<VoiceAudioOutput>();
    if (!state.cut_audio->open()) {
      std::printf("script cut audio: no audio device, continuing silent\n");
      std::fflush(stdout);
      state.cut_audio.reset();
    }
  }
#endif
  std::printf("script cut: starting %s duration=%.2fs actors=%zu bound=%zu\n",
              state.active_cut_name.c_str(), scene.duration, scene.actors.size(), bound);
  std::fflush(stdout);
  return true;
}

void script_cut_end(ScriptCutState& state) {
  if (state.cut_scene_data.has_value()) {
    const auto& ending_scene = *state.cut_scene_data;
    const auto ending_placement = state.cut_stage_placement;
    std::size_t final_applied = 0;
    bool player_moved = false;
    for (auto& body : state.animated_actors) {
      if (!body || body->cut_actor_index < 0 || body->cut_static_model || body->cut_weapon_model) {
        continue;
      }
      if (static_cast<std::size_t>(body->cut_actor_index) >= ending_scene.actors.size()) {
        continue;
      }
      const auto& actor = ending_scene.actors[static_cast<std::size_t>(body->cut_actor_index)];
      const std::string wanted_tag = lower_text(body->source_tag);
      if (wanted_tag.empty()) {
        continue;
      }
      if (wanted_tag == "player") {
        const auto rotated = rotate_vector(ending_placement.orientation, actor.final_pos);
        state.player_x = ending_placement.position[0] + rotated[0];
        state.player_y = ending_placement.position[1] + rotated[1];
        state.player_z = ending_placement.position[2] + rotated[2];
        const auto orientation = quat_mul_xyzw(ending_placement.orientation, actor.final_ori);
        state.player_yaw = std::atan2(
            2.0 * (orientation[3] * orientation[2] + orientation[0] * orientation[1]),
            1.0 - 2.0 * (orientation[2] * orientation[2] + orientation[1] * orientation[1]));
        body->home_world = Mat4::multiply(
            y_up_to_z_up(), dao::render::placement_matrix(
                                {state.player_x, state.player_y, state.player_z}, orientation));
        player_moved = true;
        ++final_applied;
        std::printf("script cut-final: %s -> PLAYER pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                    state.player_x, state.player_y, state.player_z);
        continue;
      }
      for (auto& object : state.area.objects) {
        if (object.kind != "creature" || !object.tag.has_value() ||
            lower_text(*object.tag) != wanted_tag) {
          continue;
        }
        const auto rotated = rotate_vector(ending_placement.orientation, actor.final_pos);
        object.position = {ending_placement.position[0] + rotated[0],
                           ending_placement.position[1] + rotated[1],
                           ending_placement.position[2] + rotated[2]};
        object.orientation = quat_mul_xyzw(ending_placement.orientation, actor.final_ori);
        body->home_world = Mat4::multiply(
            y_up_to_z_up(), dao::render::placement_matrix(object.position, object.orientation));
        ++final_applied;
        std::printf("script cut-final: %s -> %s pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                    wanted_tag.c_str(), object.position[0], object.position[1], object.position[2]);
        break;
      }
    }
    if (player_moved) {
      if (state.walk_body && state.walk_body->character) {
        state.walk_body->character->set_position({state.player_x, state.player_y, state.player_z});
        state.walk_body->settle(20);
        state.player_z = state.walk_body->character->position()[2];
        std::printf("script cut-final: player capsule at (%.2f, %.2f, %.2f)\n", state.player_x,
                    state.player_y, state.player_z);
      }
    }
    if (final_applied > 0) {
      std::printf("script cut-final: applied %zu placements\n", final_applied);
      std::fflush(stdout);
    }
  }
  for (auto& body : state.animated_actors) {
    if (!body) {
      continue;
    }
    body->cut_actor_index = -1;
    body->cut_actor_tag.clear();
    body->cut_layers.clear();
    body->use_cut_layers = false;
    body->cut_actor_visible = body->source_tag != "PLAYER" &&
                              state.preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
    body->world = body->home_world;
    body->face_pose.clear();
    body->face_level = 0;
    body->face_bindings.clear();
    body->face_blueprint = nullptr;
    if (body->clip != nullptr) {
      body->set_animation_time(body->ambient_base_time);
      body->advance_animation(0.0);
    }
  }
  state.suppress_player_body = false;
  state.cut_scene_data.reset();
  state.cut_stage_data.reset();
  state.cut_sample.reset();
  state.cut_stage_placement = dao::world::StagePlacement{};
  state.cut_has_stage = false;
  state.cut_actor_by_tag.clear();
  state.cut_actor_by_suffix.clear();
  state.cut_actor_tag_cursor.clear();
  state.cut_actor_suffix_cursor.clear();
  state.cut_cub_nodes.clear();
  state.cut_actor_heights.clear();
  state.cut_voice_triggered.clear();
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  if (state.cut_audio) {
    state.cut_audio->stop();
  }
  state.cut_voice_pcm.clear();
#endif
  state.cut_time = 0.0;
  state.cut_play_time = 0.0;
  state.active_cut_name.clear();
  state.reset_cut_lookat();
}

}  // namespace dao::viewer
