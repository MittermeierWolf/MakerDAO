#include "viewer/dialogue_cut.hpp"

namespace dao::viewer {

void dialogue_cut_end(DialogueCutState& state) {
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_cut_ended = state.dialogue_cut_ended;
  auto& cut_playback = state.cut_playback;
  auto& cut_requested = state.cut_requested;
  auto& suppress_player_body = state.suppress_player_body;
  auto& dialogue_rigid_models_added = state.dialogue_rigid_models_added;
  auto& cut_has_stage = state.cut_has_stage;
  auto& cut_play_last_line = state.cut_play_last_line;
  auto& dialogue_rigid_model_base = state.dialogue_rigid_model_base;
  auto& player_x = state.player_x;
  auto& player_y = state.player_y;
  auto& player_z = state.player_z;
  auto& player_yaw = state.player_yaw;
  auto& cut_time = state.cut_time;
  auto& cut_play_time = state.cut_play_time;
  auto& dialogue_cut_duration = state.dialogue_cut_duration;
  auto& area = state.area;
  auto& walk_body = state.walk_body;
  auto& doors = state.doors;
  auto& animated_actors = state.animated_actors;
  auto& preloaded_role_tags = state.preloaded_role_tags;
  auto& dialogue_hidden_door_indices = state.dialogue_hidden_door_indices;
  auto& cut_rigid_models = state.cut_rigid_models;
  auto& cut_scene_data = state.cut_scene_data;
  auto& cut_sample = state.cut_sample;
  auto& cut_stage_data = state.cut_stage_data;
  auto& cut_stage_placement = state.cut_stage_placement;
  auto& cut_cub_nodes = state.cut_cub_nodes;
  auto& cut_actor_by_tag = state.cut_actor_by_tag;
  auto& cut_actor_by_suffix = state.cut_actor_by_suffix;
  auto& cut_actor_heights = state.cut_actor_heights;
  auto& cut_voice_triggered = state.cut_voice_triggered;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  auto& cut_audio = state.cut_audio;
#endif
  if (!dialogue_cut_active) {
    return;
  }
  dialogue_cut_active = false;
  dialogue_cut_ended = false;
  cut_playback = false;
  cut_requested = false;
  suppress_player_body = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  if (cut_audio) {
    cut_audio->stop();
  }
#endif
  // CutscenePlayer::~CutscenePlayer applies FinalPos/FinalOri (transformed
  // by the line stage placement) to every bound non-placeable creature
  // when the line cut is destroyed.  The Human Noble Duncan line cut
  // (25781_m.cut on stage bhn100st_intro) moves father/Howe/guards/Duncan
  // to the hall positions; apply them to ARE rows and live bodies now so
  // later lines, walking and saves see the updated world state.
  if (cut_scene_data.has_value()) {
    const auto& ending_scene = *cut_scene_data;
    const auto ending_placement = cut_stage_placement;
    std::size_t final_applied = 0;
    bool player_moved = false;
    for (auto& body : animated_actors) {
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
        player_x = ending_placement.position[0] + rotated[0];
        player_y = ending_placement.position[1] + rotated[1];
        player_z = ending_placement.position[2] + rotated[2];
        const auto orientation = quat_mul_xyzw(ending_placement.orientation, actor.final_ori);
        player_yaw = std::atan2(
            2.0 * (orientation[3] * orientation[2] + orientation[0] * orientation[1]),
            1.0 - 2.0 * (orientation[2] * orientation[2] + orientation[1] * orientation[1]));
        body->home_world = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix({player_x, player_y, player_z}, orientation));
        player_moved = true;
        ++final_applied;
        std::printf("dialog cut-final: %s -> PLAYER pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                    player_x, player_y, player_z);
        continue;
      }
      for (auto& object : area.objects) {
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
        std::printf("dialog cut-final: %s -> %s pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                    wanted_tag.c_str(), object.position[0], object.position[1], object.position[2]);
        break;
      }
    }
    if (player_moved) {
      // The walking capsule must move with the player: otherwise the
      // first movement tick sweeps from the pre-cut location and
      // overwrites player_x/y/z back to where the cutscene started.
      if (walk_body && walk_body->character) {
        walk_body->character->set_position({player_x, player_y, player_z});
        walk_body->settle(20);
        player_z = walk_body->character->position()[2];
        std::printf("dialog cut-final: player capsule at (%.2f, %.2f, %.2f)\n", player_x, player_y,
                    player_z);
      }
    }
    if (final_applied > 0) {
      std::printf("dialog cut-final: applied %zu placements\n", final_applied);
      std::fflush(stdout);
    }
  }
  for (auto& body : animated_actors) {
    if (!body) {
      continue;
    }
    body->cut_actor_index = -1;
    body->cut_actor_tag.clear();
    body->cut_layers.clear();
    body->use_cut_layers = false;
    body->cut_actor_visible = body->source_tag != "PLAYER" &&
                              preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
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
  if (dialogue_rigid_models_added) {
    for (const std::size_t door_index : dialogue_hidden_door_indices) {
      if (door_index < doors.size()) {
        doors[door_index].hidden = false;
      }
    }
    if (cut_rigid_models.size() > dialogue_rigid_model_base) {
      cut_rigid_models.resize(dialogue_rigid_model_base);
    }
    dialogue_hidden_door_indices.clear();
    dialogue_rigid_models_added = false;
  }
  cut_scene_data.reset();
  cut_stage_data.reset();
  cut_sample.reset();
  cut_has_stage = false;
  cut_actor_by_tag.clear();
  cut_actor_by_suffix.clear();
  cut_cub_nodes.clear();
  cut_actor_heights.clear();
  cut_voice_triggered.clear();
  cut_play_last_line = 0;
  cut_play_time = 0.0;
  cut_time = 0.0;
  dialogue_cut_duration = 0.0;
}

void dialogue_cut_maybe_start(DialogueCutState& state) {
  auto& dialogue_cut_active = state.dialogue_cut_active;
  auto& dialogue_cut_ended = state.dialogue_cut_ended;
  auto& dialogue_camera_active = state.dialogue_camera_active;
  auto& cut_playback = state.cut_playback;
  auto& cut_requested = state.cut_requested;
  auto& suppress_player_body = state.suppress_player_body;
  auto& dialogue_rigid_models_added = state.dialogue_rigid_models_added;
  auto& dialogue_line_has_vo = state.dialogue_line_has_vo;
  auto& cut_has_stage = state.cut_has_stage;
  auto& bound = state.bound;
  auto& cut_play_last_line = state.cut_play_last_line;
  auto& dialogue_rigid_model_base = state.dialogue_rigid_model_base;
  auto& player_x = state.player_x;
  auto& player_y = state.player_y;
  auto& player_z = state.player_z;
  auto& cut_time = state.cut_time;
  auto& cut_play_time = state.cut_play_time;
  auto& dialogue_cut_duration = state.dialogue_cut_duration;
  auto& active_cut_name = state.active_cut_name;
  const auto& area_name = state.area_name;
  auto& manager = state.manager;
  auto& dialogue = state.dialogue;
  auto& creatures = state.creatures;
  auto& doors = state.doors;
  auto& animated_actors = state.animated_actors;
  auto& preloaded_role_tags = state.preloaded_role_tags;
  auto& dialogue_hidden_door_indices = state.dialogue_hidden_door_indices;
  auto& cut_rigid_models = state.cut_rigid_models;
  auto& cut_scene_data = state.cut_scene_data;
  auto& cut_sample = state.cut_sample;
  auto& cut_stage_data = state.cut_stage_data;
  auto& cut_stage_placement = state.cut_stage_placement;
  auto& cut_lookat = state.cut_lookat;
  auto& cut_cub_nodes = state.cut_cub_nodes;
  auto& cut_actor_by_tag = state.cut_actor_by_tag;
  auto& cut_actor_by_suffix = state.cut_actor_by_suffix;
  auto& cut_actor_tag_cursor = state.cut_actor_tag_cursor;
  auto& cut_actor_suffix_cursor = state.cut_actor_suffix_cursor;
  auto& cut_actor_heights = state.cut_actor_heights;
  auto& cut_voice_triggered = state.cut_voice_triggered;
  const auto& conversation_turn_offset = state.conversation_turn_offset;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  auto& cut_audio = state.cut_audio;
  auto& cut_voice_pcm = state.cut_voice_pcm;
#endif
  auto& cut_ground_height = state.cut_ground_height;
  auto& cut_actor_height = state.cut_actor_height;
  auto& continue_cut_lookat_to_next_line = state.continue_cut_lookat_to_next_line;
  auto& simulate_lookat_to = state.simulate_lookat_to;
  auto& refresh_cut_bodies_final = state.refresh_cut_bodies_final;
  auto& face_blueprint_for = state.face_blueprint_for;
  auto& resolve_cut_clip_anim = state.resolve_cut_clip_anim;
  if (dialogue_cut_active || !dialogue.active()) {
    return;
  }
  const std::uint32_t node = dialogue.session->node();
  if (node >= dialogue.file.lines.size()) {
    return;
  }
  const auto& line = dialogue.file.lines[node];
  if (line.cut_kind.empty()) {
    return;
  }
  std::optional<dao::world::CutScene> scene;
  std::string cut_label;
  try {
    if (line.cut_kind == "embedded" && line.cut_struct) {
      cut_label = dialogue.title + ":line" + std::to_string(node);
      scene = dao::world::parse_cut_structure(*line.cut_struct, cut_label);
    } else if (line.cut_kind == "resref" && !line.cut_resref.empty()) {
      std::string entry = line.cut_resref;
      if (entry.size() < 4 || entry.substr(entry.size() - 4) != ".cut") {
        entry += ".cut";
      }
      cut_label = entry;
      const auto resolution = manager.resolve(entry);
      if (resolution.missing()) {
        std::printf("dialog cut: missing %s for %s line %u\n", entry.c_str(),
                    dialogue.title.c_str(), node);
        std::fflush(stdout);
        return;
      }
      if (resolution.winner->version && *resolution.winner->version == "V2.2") {
        std::printf("dialog cut: %s is protected V2.2 content, skipped\n", entry.c_str());
        std::fflush(stdout);
        return;
      }
      scene = dao::world::parse_cut(manager.read_resolution(resolution), resolution.winner->name);
    }
  } catch (const std::exception& error) {
    std::printf("dialog cut: %s line %u not loaded: %s\n", dialogue.title.c_str(), node,
                error.what());
    std::fflush(stdout);
    return;
  }
  if (!scene.has_value()) {
    return;
  }
  if (!scene->area.empty() && !area_name.empty() &&
      lower_text(scene->area) != lower_text(area_name)) {
    std::printf("dialog cut: %s targets area %s, current area %s; skipping\n", cut_label.c_str(),
                scene->area.c_str(), area_name.c_str());
    std::fflush(stdout);
    return;
  }
  cut_scene_data = std::move(*scene);
  active_cut_name = cut_label;
  const auto& loaded = *cut_scene_data;
  const std::string area_for_stage = loaded.area.empty() ? area_name : loaded.area;
  // GameModeDialog calls CutscenePlayer::SetStageByTag(GetLineStageName(line)),
  // and SetStageByTag starts with:
  //   if (g_clientExoApp != 0 && !stageResRef.empty() && tag.size() != 0)
  // With a cut that has no StageResRef (cut.stage empty) the call returns
  // immediately: stagePosition/stageOrientation stay identity and the
  // stage template is not loaded. Such cuts carry world-space actor and
  // camera coordinates (e.g. dog00cr_main line 200 / 25693_m.cut, whose
  // line stage_name is zz2p_100_dog but cut stage is empty); applying the
  // line's area stage placement to them moved the whole cut off-map.
  const bool stage_by_tag = !loaded.stage.empty() && !line.stage_name.empty();
  cut_stage_placement = dao::world::StagePlacement{};
  if (stage_by_tag) {
    if (line.stage_at_current_location) {
      // CutscenePlayer::SetStageByTag with stageAtCurrentLocation: place the
      // stage at the speaking participant's position, facing away from the
      // party leader (direction = leader - speaker; Vector3::ToAngle).
      std::string speaker = lower_text(line.speaker);
      if (speaker.empty() || speaker == "owner") {
        speaker = lower_text(dialogue.owner_tag);
      }
      std::optional<std::array<double, 3>> speaker_pos;
      if (speaker == "player") {
        speaker_pos = std::array<double, 3>{player_x, player_y, player_z};
      } else {
        for (const auto* object : creatures) {
          if (lower_text(object->tag.value_or("")) == speaker) {
            speaker_pos = object->position;
            break;
          }
        }
      }
      if (!speaker_pos.has_value()) {
        std::printf("dialog cut: %s line %u speaker '%s' not in area; skipping\n",
                    dialogue.title.c_str(), node, line.speaker.c_str());
        std::fflush(stdout);
        cut_scene_data.reset();
        return;
      }
      double dir_x = player_x - (*speaker_pos)[0];
      double dir_y = player_y - (*speaker_pos)[1];
      const double length = std::hypot(dir_x, dir_y);
      if (length > 1.0e-6) {
        dir_x /= length;
        dir_y /= length;
      } else {
        dir_x = 0.0;
        dir_y = 1.0;
      }
      const double angle = std::atan2(-dir_x, dir_y);
      cut_stage_placement.position = *speaker_pos;
      cut_stage_placement.orientation = {0.0, 0.0, std::sin(angle * 0.5), std::cos(angle * 0.5)};
      cut_stage_placement.name = line.stage_name;
    } else {
      cut_stage_placement =
          dao::world::stage_world_placement(manager, area_for_stage, line.stage_name);
      if (cut_stage_placement.name.empty()) {
        std::printf("dialog cut: stage '%s' is not placed in area %s; skipping %s line %u\n",
                    line.stage_name.c_str(), area_for_stage.c_str(), dialogue.title.c_str(), node);
        std::fflush(stdout);
        cut_scene_data.reset();
        return;
      }
    }
  }
  if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
    std::fprintf(stderr,
                 "dialog cut area='%s' current='%s' stage='%s' line_stage='%s' "
                 "at_location=%d placement='%s' (%.3f,%.3f,%.3f)\n",
                 loaded.area.c_str(), area_name.c_str(), loaded.stage.c_str(),
                 line.stage_name.c_str(), line.stage_at_current_location ? 1 : 0,
                 cut_stage_placement.name.c_str(), cut_stage_placement.position[0],
                 cut_stage_placement.position[1], cut_stage_placement.position[2]);
  }
  cut_has_stage = false;
  cut_stage_data.reset();
  if (stage_by_tag) {
    dao::world::Stage stage;
    if (dao::world::load_stage(manager, loaded.stage, stage)) {
      cut_has_stage = true;
      cut_stage_data = std::move(stage);
    }
  }
  cut_cub_nodes.clear();
  if (!loaded.cub.empty()) {
    std::string cub_entry = loaded.cub;
    if (cub_entry.size() < 4 || (cub_entry.substr(cub_entry.size() - 4) != ".cub" &&
                                 cub_entry.substr(cub_entry.size() - 4) != ".dlb")) {
      cub_entry += ".cub";
    }
    const auto cub_resolution = manager.resolve(cub_entry);
    if (!cub_resolution.missing()) {
      try {
        const auto tree = dao::world::parse_cub(manager.read_resolution(cub_resolution),
                                                cub_resolution.winner->name);
        for (const auto& cub_node : tree.nodes) {
          cut_cub_nodes.emplace(lower_text(cub_node.name), cub_node);
        }
      } catch (const std::exception&) {
      }
    }
  }
  cut_actor_heights.assign(loaded.actors.size(), 1.75);
  cut_sample = dao::world::sample_playback(loaded, 0.0, cut_has_stage ? &*cut_stage_data : nullptr,
                                           cut_stage_placement, cut_ground_height, cut_actor_height,
                                           conversation_turn_offset);
  cut_actor_by_tag.clear();
  cut_actor_by_suffix.clear();
  cut_actor_tag_cursor.clear();
  cut_actor_suffix_cursor.clear();
  for (std::size_t index = 0; index < cut_sample->actors.size(); ++index) {
    const auto& actor = cut_sample->actors[index];
    cut_actor_by_tag[lower_text(actor.tag)].push_back(index);
    const auto colon = actor.tag.find(':');
    if (colon != std::string::npos) {
      cut_actor_by_suffix[lower_text(actor.tag.substr(colon + 1))].push_back(index);
    }
  }
  std::map<std::string, ActorBody*> bodies_by_tag;
  for (auto& body : animated_actors) {
    if (!body) {
      continue;
    }
    body->cut_actor_index = -1;
    body->cut_actor_tag.clear();
    body->cut_layers.clear();
    body->use_cut_layers = false;
    body->cut_actor_visible = body->source_tag != "PLAYER" &&
                              preloaded_role_tags.count(lower_text(body->source_tag)) == 0;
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
  if (dialogue_rigid_models_added) {
    for (const std::size_t door_index : dialogue_hidden_door_indices) {
      if (door_index < doors.size()) {
        doors[door_index].hidden = false;
      }
    }
    if (cut_rigid_models.size() > dialogue_rigid_model_base) {
      cut_rigid_models.resize(dialogue_rigid_model_base);
    }
    dialogue_hidden_door_indices.clear();
    dialogue_rigid_models_added = false;
  }
  dialogue_rigid_model_base = cut_rigid_models.size();
  dialogue_hidden_door_indices.clear();
  continue_cut_lookat_to_next_line();
  const std::string owner_tag = lower_text(dialogue.owner_tag);
  const auto find_body = [&](const std::string& tag) -> ActorBody* {
    const auto it = bodies_by_tag.find(lower_text(tag));
    return it == bodies_by_tag.end() ? nullptr : it->second;
  };
  for (std::size_t index = 0; index < loaded.actors.size(); ++index) {
    const auto& actor = loaded.actors[index];
    const std::string tag = lower_text(actor.tag);
    const std::string mapping = lower_text(actor.mapping_tag);
    ActorBody* body = nullptr;
    if (mapping == "owner" || tag == "owner" || tag.rfind("owner:", 0) == 0 ||
        tag.rfind("owner_", 0) == 0) {
      body = find_body(owner_tag);
    }
    if (body == nullptr && (mapping == "player" || tag == "player" || tag.rfind("player", 0) == 0 ||
                            tag.rfind("henchman:player", 0) == 0)) {
      body = find_body("PLAYER");
    }
    if (body == nullptr && !mapping.empty() && mapping != "owner" && mapping != "player") {
      body = find_body(mapping);
    }
    if (body == nullptr) {
      body = find_body(tag);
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
    if (!body->facial_blueprint_name.empty() && body->skeleton != nullptr) {
      if (const auto* blueprint = face_blueprint_for(body->facial_blueprint_name)) {
        bind_face_rig(*body, *blueprint);
      }
    }
  }
  // Dialogue line cuts also contain cut-only static model actors (e.g.
  // bhn000ip_door_double / PLC_DbFerDrB_01_0 in bhn100cs_intro inside the
  // Teyrn Bryce conversation). Build their cut-animated leaves like the
  // standalone --cut path and hide the matching ARE door for this line.
  for (std::size_t index = 0; index < loaded.actors.size(); ++index) {
    const auto& actor = loaded.actors[index];
    std::string model_template = trim_nul(actor.template_name);
    while (!model_template.empty() &&
           (model_template.back() == ' ' || model_template.back() == '\0')) {
      model_template.pop_back();
    }
    if (model_template.empty() || model_template == "tools_null") {
      continue;
    }
    if (model_template.size() > 4 &&
        lower_text(model_template.substr(model_template.size() - 4)) == ".utc") {
      continue;
    }
    const auto hierarchy_resolution = manager.resolve(model_template + ".mmh");
    if (hierarchy_resolution.missing()) {
      continue;
    }
    try {
      const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
      auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, model_template + ".mmh");
      if (hierarchy.bone_count != 0) {
        continue;
      }
      const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
      if (mesh_resolution.missing()) {
        continue;
      }
      const auto mesh_bytes = manager.read_resolution(mesh_resolution);
      auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
      auto model = dao::world::build_render_model(mesh, hierarchy);
      apply_submesh_node_transforms(model, hierarchy);
      bool rigid_animated = false;
      for (const auto& cut_track : actor.tracks) {
        if (cut_track.type_id != 4 || cut_track.clip.empty() || rigid_animated) {
          continue;
        }
        const auto* anim = resolve_cut_clip_anim(cut_track.clip);
        if (anim == nullptr) {
          continue;
        }
        for (const auto& channel : anim->channels) {
          if (!channel.rotation) {
            continue;
          }
          const std::string channel_node = lower_text(dao::world::channel_node_name(channel.name));
          for (const auto& submesh : hierarchy.submeshes) {
            if (lower_text(submesh.name) == channel_node) {
              rigid_animated = true;
              break;
            }
          }
          if (rigid_animated) {
            break;
          }
        }
      }
      if (!rigid_animated) {
        continue;
      }
      DoorBody cut_door;
      std::string actor_tag = trim_nul(actor.tag);
      while (!actor_tag.empty() && (actor_tag.back() == ' ' || actor_tag.back() == '\0')) {
        actor_tag.pop_back();
      }
      cut_door.tag = actor_tag;
      cut_door.mesh_name = model_template;
      cut_door.cut_animated = true;
      cut_door.cut_actor_slot = static_cast<int>(index);
      for (const auto& submesh : model.submeshes) {
        DoorBody::Leaf leaf;
        leaf.mesh.vertices.reserve(submesh.vertices.size());
        for (const auto& vertex : submesh.vertices) {
          dao::render::Vertex converted;
          converted.px = vertex.px;
          converted.py = vertex.py;
          converted.pz = vertex.pz;
          converted.nx = vertex.nx;
          converted.ny = vertex.ny;
          converted.nz = vertex.nz;
          converted.u = vertex.u;
          converted.v = vertex.v;
          leaf.mesh.vertices.push_back(converted);
        }
        leaf.mesh.indices = submesh.indices;
        leaf.cast_shadow = submesh.cast_runtime_shadow;
        leaf.receive_shadow = submesh.receive_runtime_shadow;
        static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture, leaf.alpha_test,
                                       leaf.tint_class, leaf.tint_mask));
        const std::string lowered_name = lower_text(submesh.name);
        float hinge_x = 0.0F;
        for (const auto& submesh_node : hierarchy.submeshes) {
          if (lower_text(submesh_node.name) == lowered_name) {
            hinge_x = submesh_node.translation[0];
            break;
          }
        }
        leaf.hinge_x = hinge_x;
        leaf.channel = lowered_name;
        cut_door.leaves.push_back(std::move(leaf));
      }
      if (cut_door.leaves.empty()) {
        continue;
      }
      const std::string actor_tag_lower = lower_text(actor_tag);
      std::size_t hidden_doors = 0;
      for (std::size_t door_index = 0; door_index < doors.size(); ++door_index) {
        auto& door = doors[door_index];
        if (lower_text(door.tag) != actor_tag_lower) {
          continue;
        }
        if (!door.hidden) {
          door.hidden = true;
          dialogue_hidden_door_indices.push_back(door_index);
          ++hidden_doors;
        }
      }
      std::cout << "dialog cut animated model " << actor_tag << " template=" << model_template
                << " leaves=" << cut_door.leaves.size() << " hidden_doors=" << hidden_doors << '\n';
      cut_rigid_models.push_back(std::move(cut_door));
      dialogue_rigid_models_added = true;
    } catch (const std::exception&) {
    }
  }
  // Embedded line cuts carry CutsceneRunTime (usually the spoken-line
  // length, e.g. 2.78 s). Only fall back to the last finite track end when
  // it is absent; track ends use a 1e10 sentinel (and camera shake tracks
  // may span 60 s), so those must not extend a dialogue line.
  double duration = 0.0;
  if (loaded.duration > 0.0 && loaded.duration < 1000.0) {
    duration = loaded.duration;
  } else {
    for (const auto& actor : loaded.actors) {
      for (const auto& track : actor.tracks) {
        if (track.end > 0.0 && track.end < 1000.0) {
          duration = std::max(duration, track.end + 0.25);
        }
      }
    }
  }
  if (duration <= 0.05) {
    duration = 5.0;
  }
  dialogue_cut_duration = duration;
  cut_play_time = 0.0;
  cut_time = 0.0;
  cut_voice_triggered.clear();
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  cut_voice_pcm.clear();
#endif
  cut_play_last_line = 0;
  cut_lookat.lookat_started = false;
  cut_playback = true;
  cut_requested = true;
  dialogue_cut_active = true;
  dialogue_cut_ended = false;
  dialogue_camera_active = false;
  suppress_player_body = true;
  cut_sample = dao::world::sample_playback(loaded, 0.0, cut_has_stage ? &*cut_stage_data : nullptr,
                                           cut_stage_placement, cut_ground_height, cut_actor_height,
                                           conversation_turn_offset);
  simulate_lookat_to(0.0);
  refresh_cut_bodies_final(*cut_sample, 0.0);
  if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
    std::fprintf(stderr,
                 "dialog cut camera=(%.2f,%.2f,%.2f) ori=(%.2f,%.2f,%.2f,%.2f) fov=%.1f "
                 "slots=%zu\n",
                 cut_sample->camera_position[0], cut_sample->camera_position[1],
                 cut_sample->camera_position[2], cut_sample->camera_orientation[0],
                 cut_sample->camera_orientation[1], cut_sample->camera_orientation[2],
                 cut_sample->camera_orientation[3], cut_sample->camera_fov,
                 cut_sample->actors.size());
    for (std::size_t ai = 0; ai < cut_sample->actors.size(); ++ai) {
      const auto& as = cut_sample->actors[ai];
      std::fprintf(stderr, "  cut slot %zu %s pos=(%.2f,%.2f,%.2f) pose=%s\n", ai, as.tag.c_str(),
                   as.position[0], as.position[1], as.position[2], as.pose_clip.c_str());
    }
  }
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  if (!cut_audio) {
    cut_audio = std::make_unique<VoiceAudioOutput>();
    if (!cut_audio->open()) {
      std::printf("dialog cut audio: no audio device, continuing silent\n");
      std::fflush(stdout);
      cut_audio.reset();
    }
  }
#endif
  bool line_has_vo = false;
  for (const auto& cut_actor : loaded.actors) {
    for (const auto& track : cut_actor.tracks) {
      if (track.type_id == 23 && track.no_vo_in_game == 0 && track.strref != 0 &&
          !track.vo_bank.empty()) {
        line_has_vo = true;
        break;
      }
    }
    if (line_has_vo) {
      break;
    }
  }
  dialogue_line_has_vo = line_has_vo;
  std::printf("dialog cut: %s line %u (%s) stage=%s cub=%s actors=%zu bound=%zu duration=%.2fs\n",
              dialogue.title.c_str(), node, cut_label.c_str(), loaded.stage.c_str(),
              loaded.cub.c_str(), loaded.actors.size(), bound, duration);
  std::fflush(stdout);
}

}  // namespace dao::viewer
