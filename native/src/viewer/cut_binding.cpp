// Cutscene lookup helpers (weapon tables, line text, facial sets).
#include "viewer/cut_binding.hpp"
#include "viewer/look_at.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/audio.hpp"

#include <map>
#include <set>
#include <string>

namespace dao::viewer {

std::string cut_weapon_table(std::string_view item_tag) {
  const std::string lowered = lower_text(std::string(item_tag));
  std::vector<std::string> parts;
  std::size_t begin = 0;
  while (begin <= lowered.size()) {
    const std::size_t dot = lowered.find('_', begin);
    if (dot == std::string::npos) {
      parts.push_back(lowered.substr(begin));
      break;
    }
    parts.push_back(lowered.substr(begin, dot - begin));
    begin = dot + 1;
  }
  if (parts.size() < 5) {
    return {};
  }
  const std::string& kind = parts[2];
  const std::string& family = parts[4];
  if (kind == "wep") {
    if (family == "lsw") return "longsword_variation.gda";
    if (family == "gsw") return "greatsword_variation.gda";
    if (family == "lbw") return "longbow_variation.gda";
    if (family == "sbw") return "shortbow_variation.gda";
    if (family == "cbw") return "crossbow_variation.gda";
    if (family == "mce" || family == "mac") return "mace_variation.gda";
    if (family == "mal") return "maul_variation.gda";
    if (family == "dgr") return "dagger_variation.gda";
    if (family == "axe") return "waraxe_variation.gda";
    if (family == "bax" || family == "gax") return "battleaxe_variation.gda";
    if (family == "stf") return "staff_variation.gda";
    if (family == "wnd") return "wand_variation.gda";
  } else if (kind == "arm" && parts[3] == "shd") {
    if (family == "lrg") return "lround_shield_variation.gda";
    if (family == "kit") return "kite_shield_variation.gda";
    if (family == "twr") return "tower_shield_variation.gda";
    if (family == "sml") return "sround_shield_variation.gda";
  }
  return {};
}

std::string resolve_cut_node_name(const ResourceManager& manager, std::map<int, std::string>& cut_weapon_part_names, int node_id) {

      if (cut_weapon_part_names.empty()) {
        const auto table = la_read_gda(manager, "weaponparts.gda");
        if (table.has_value()) {
          for (const auto& row : table->rows) {
            const auto* id_field = row->get(10005);
            const auto* name_field = la_gda_cell(*table, row, 0x90028895);
            if (id_field == nullptr ||
                id_field->value.kind != dao::gff4::ValueKind::integer ||
                name_field == nullptr ||
                name_field->value.kind != dao::gff4::ValueKind::text) {
              continue;
            }
            cut_weapon_part_names.emplace(static_cast<int>(id_field->value.integer),
                                         trim_nul(name_field->value.text));
          }
        }
      }
      const auto found = cut_weapon_part_names.find(node_id);
      return found != cut_weapon_part_names.end() ? found->second : std::string();
}

std::string resolve_cut_line_text(const std::filesystem::path& root, TalkTexts& cut_texts, bool& cut_texts_loaded, int strref) {

      if (strref == 0) {
        return {};
      }
      if (!cut_texts_loaded) {
        cut_texts = load_talk_tables(root);
        cut_texts_loaded = true;
      }
      const auto found = cut_texts.find(static_cast<std::uint32_t>(strref));
      std::string text = found != cut_texts.end() ? found->second : std::string();
      while (!text.empty() && (text.back() == '\0' || text.back() == '\n')) {
        text.pop_back();
      }
      return text;
}

bool resolve_voice_sample_in_bank(const std::filesystem::path& root, std::map<std::string, std::set<std::string>>& cut_voice_bank_samples, const std::string& project, const std::string& group) {

      const std::string key = lower_text(project);
      auto found = cut_voice_bank_samples.find(key);
      if (found == cut_voice_bank_samples.end()) {
        std::set<std::string> names;
        const auto path = find_voice_bank_path(root, project);
        if (!path.empty()) {
          const auto bytes = read_file_bytes(path);
          if (bytes.has_value()) {
            try {
              const auto bank = dao::audio::read_fsb(*bytes);
              for (const auto& sample : bank.samples) {
                names.insert(lower_text(sample.name));
              }
            } catch (const std::exception&) {
            }
          }
        }
        found = cut_voice_bank_samples.emplace(key, std::move(names)).first;
      }
      return found->second.count(lower_text(group) + ".wav") > 0;
}

const dao::world::FxActorBlueprint* resolve_face_blueprint(const ResourceManager& manager, std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints, const std::string& requested) {

      std::string key = lower_text(requested);
      if (key.size() < 4 || key.substr(key.size() - 4) != ".fxa") {
        key += ".fxa";
      }
      const auto cached = cut_face_blueprints.find(key);
      if (cached != cut_face_blueprints.end()) {
        return &cached->second;
      }
      const auto resolution = manager.resolve(key);
      if (resolution.missing()) {
        return nullptr;
      }
      try {
        auto blueprint = dao::world::read_fxa(manager.read_resolution(resolution));
        const auto [inserted, _] =
            cut_face_blueprints.emplace(key, std::move(blueprint));
        return &inserted->second;
      } catch (const std::exception&) {
        return nullptr;
      }
}

const dao::world::FxAnimSet* resolve_face_set(const ResourceManager& manager, std::map<std::string, dao::world::FxAnimSet>& cut_face_sets, const std::string& requested) {

      std::string key = lower_text(requested);
      if (key.size() < 4 || key.substr(key.size() - 4) != ".fxe") {
        key += ".fxe";
      }
      const auto cached = cut_face_sets.find(key);
      if (cached != cut_face_sets.end()) {
        return &cached->second;
      }
      const auto resolution = manager.resolve(key);
      if (resolution.missing()) {
        return nullptr;
      }
      try {
        auto set = dao::world::read_fxe(manager.read_resolution(resolution));
        const auto [inserted, _] = cut_face_sets.emplace(key, std::move(set));
        return &inserted->second;
      } catch (const std::exception&) {
        return nullptr;
      }
}

CutFaceResolver::CutFaceResolver(const ResourceManager& manager, const std::filesystem::path& root,
                                 std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints,
                                 std::map<std::string, dao::world::FxAnimSet>& cut_face_sets,
                                 std::map<std::string, std::set<std::string>>& cut_voice_bank_samples,
                                 bool& cut_player_female)
    : manager_(manager), root_(root), cut_face_blueprints_(cut_face_blueprints),
      cut_face_sets_(cut_face_sets), cut_voice_bank_samples_(cut_voice_bank_samples),
      cut_player_female_(cut_player_female) {}

bool CutFaceResolver::voice_sample_in_bank(const std::string& project, const std::string& group) {
 return resolve_voice_sample_in_bank(root_, cut_voice_bank_samples_, project, group);
}

const dao::world::FxActorBlueprint* CutFaceResolver::face_blueprint_for(const std::string& requested) {
 return resolve_face_blueprint(manager_, cut_face_blueprints_, requested);
}

const dao::world::FxAnimSet* CutFaceResolver::face_set_for(const std::string& requested) {
 return resolve_face_set(manager_, cut_face_sets_, requested);
}

std::pair<std::string, double> CutFaceResolver::facial_group(const dao::world::CutTrack& track) {

      if (track.strref == 0 || (track.type_id == 23 && track.no_vo_in_game != 0)) {
        return {"", 0.0};
      }
      std::string suffix = "_m";
      if (track.type_id == 23 && cut_player_female_ &&
          voice_sample_in_bank(track.vo_bank, std::to_string(track.strref) + "_f")) {
        suffix = "_f";
      }
      std::string group = std::to_string(track.strref) + suffix;
      double offset = 0.0;
      if (const auto* set = face_set_for(group)) {
        for (const auto& candidate : set->anims) {
          if (candidate.name == group || set->group_name == group) {
            offset = candidate.start_time < 0.0 ? -candidate.start_time : 0.0;
            break;
          }
        }
      }
      return {group, offset};
}

void CutFaceResolver::update_cut_face_pose(ActorBody& body, const dao::world::CutActor& actor,
                                            double time) {

      body.face_pose.clear();
      body.face_level = 0;
      if (body.face_blueprint == nullptr || body.face_bindings.empty()) {
        return;
      }
      const dao::world::CutTrack* chosen = nullptr;
      for (const auto& track : actor.tracks) {
        if (track.type_id != 23 && track.type_id != 44) {
          continue;
        }
        if (time < track.start) {
          continue;
        }
        if (chosen == nullptr || track.start >= chosen->start) {
          chosen = &track;
        }
      }
      if (chosen == nullptr) {
        return;
      }
      const auto [group, offset] = facial_group(*chosen);
      if (group.empty()) {
        return;
      }
      const auto* set = face_set_for(group);
      if (set == nullptr) {
        return;
      }
      const dao::world::FxAnim* anim = nullptr;
      for (const auto& candidate : set->anims) {
        if (candidate.name == group || set->group_name == group) {
          anim = &candidate;
          break;
        }
      }
      if (anim == nullptr) {
        return;
      }
      double position = (time - chosen->start) - offset;
      if (position > anim->end_time) {
        position = anim->end_time;
      }
      body.face_level = chosen->fa_head_move;
      body.face_pose = dao::world::evaluate_bone_poses(*body.face_blueprint, anim, position);
}

CutPoseBinder::CutPoseBinder(const ResourceManager& manager,
                             std::map<std::string, dao::world::CubNode>& cut_cub_nodes,
                             std::map<std::string, dao::world::Animation>& cut_animations,
                             std::map<const ActorBody*, CutPoseState>& cut_pose_states,
                             std::map<const ActorBody*, CutLinePoseState>& cut_line_pose_states)
    : manager_(manager), cut_cub_nodes_(cut_cub_nodes), cut_animations_(cut_animations),
      cut_pose_states_(cut_pose_states), cut_line_pose_states_(cut_line_pose_states) {}

const dao::world::Animation* CutPoseBinder::resolve_cut_clip_anim(const std::string& node_name) {

      const auto node_it = cut_cub_nodes_.find(lower_text(node_name));
      if (node_it == cut_cub_nodes_.end() || node_it->second.clip.empty()) {
        return nullptr;
      }
      const std::string& clip_file = node_it->second.clip;
      auto anim_it = cut_animations_.find(clip_file);
      if (anim_it == cut_animations_.end()) {
        const auto clip_resolution = manager_.resolve(clip_file);
        if (clip_resolution.missing()) {
          return nullptr;
        }
        try {
          anim_it = cut_animations_
                        .emplace(clip_file,
                                 dao::world::parse_ani(
                                     manager_.read_resolution(clip_resolution), clip_file))
                        .first;
        } catch (const std::exception&) {
          return nullptr;
        }
      }
      return &anim_it->second;
}

void CutPoseBinder::apply_cut_body_layers(ActorBody& body,
                                          const dao::world::ActorSample& actor_sample,
                                          double time) {

      body.use_cut_layers = true;
      body.cut_layers.clear();
      const auto push_layer = [&](const std::string& node_name,
                                  const dao::world::Animation* anim, double sample_time,
                                  double weight) {
        if (anim != nullptr && weight > 0.0) {
          double layer_time = sample_time;
          const auto node_it = cut_cub_nodes_.find(lower_text(node_name));
          const bool looping =
              node_it != cut_cub_nodes_.end() &&
              (node_it->second.playback_flags & 1) == 0;
          if (anim->length > 0.0) {
            if (looping) {
              layer_time -= std::floor(layer_time / anim->length) * anim->length;
            } else if (layer_time > anim->length) {
              layer_time = anim->length;
            }
          }
          if (layer_time < 0.0) {
            layer_time = 0.0;
          }
          body.cut_layers.push_back(
              ActorBody::ClipLayer{anim, layer_time, weight});
        }
      };
      // Base idle pose (``pose_<N>``) with Actor::UpdatePose transitions.
      // previous pose until transitionDelay, ``transition_<prev>_<cur>`` clip
      // length blended over the next transitionLength seconds (0.5 s ramp),
      // then the current pose at (t - delay - transitionLength) * poseSpeed.
      const auto push_ambient_base_layer = [&]() {
        if (body.clip == nullptr) {
          return;
        }
        double ambient_time = body.ambient_base_time + time;
        if (body.clip->length > 0.0) {
          ambient_time -= std::floor(ambient_time / body.clip->length) * body.clip->length;
        }
        body.cut_layers.push_back(ActorBody::ClipLayer{body.clip, ambient_time, 1.0});
      };
      if (!actor_sample.pose_clip.empty()) {
        const int pose_id = std::atoi(actor_sample.pose_clip.c_str() + 5);
        const dao::world::Animation* current_pose_anim =
            resolve_cut_clip_anim(actor_sample.pose_clip);
        auto& participant_pose = cut_pose_states_[&body];
        auto& line_pose = cut_line_pose_states_[&body];
        if (!line_pose.initialized) {
          // Actor::UpdatePoseTransition at line-cut creation: previous pose
          // comes from the conversation participant when it already has one,
          // otherwise from the cut actor's previous_pose field; poseTimeIn is
          // the participant's continuing pose clock; a pose change resets the
          // participant's pose clock for the new pose.
          const int prev_from_participant =
              participant_pose.initialized ? participant_pose.pose_id : -1;
          line_pose.prev_id = prev_from_participant >= 0 ? prev_from_participant
                                                         : actor_sample.previous_pose;
          line_pose.pose_time_in =
              participant_pose.initialized ? participant_pose.pose_time : 0.0;
          line_pose.has_transition =
              line_pose.prev_id >= 0 && line_pose.prev_id != pose_id;
          line_pose.delay = line_pose.has_transition ? actor_sample.transition_delay : 0.0;
          line_pose.initialized = true;
          participant_pose.pose_id = pose_id;
          participant_pose.initialized = true;
          if (line_pose.has_transition) {
            participant_pose.pose_time = 0.0;
          }
          if (std::getenv("DAO_POSE_DEBUG") != nullptr) {
            std::fprintf(stderr,
                         "pose: %s prev=%d cur=%d time_in=%.3f delay=%.3f transition=%d\n",
                         body.source_tag.c_str(), line_pose.prev_id, pose_id,
                         line_pose.pose_time_in, line_pose.delay,
                         resolve_cut_clip_anim("transition_" + std::to_string(line_pose.prev_id) +
                                               "_" + std::to_string(pose_id)) != nullptr
                             ? 1
                             : 0);
          }
        }
        const int prev_id = line_pose.prev_id;
        const bool has_transition = line_pose.has_transition;
        const double delay = line_pose.delay;
        const double pose_time_in = line_pose.pose_time_in;
        const dao::world::Animation* prev_anim =
            has_transition ? resolve_cut_clip_anim("pose_" + std::to_string(prev_id)) : nullptr;
        const dao::world::Animation* trans_anim =
            has_transition
                ? resolve_cut_clip_anim("transition_" + std::to_string(prev_id) + "_" +
                                        std::to_string(pose_id))
                : nullptr;
        const double transition_length = trans_anim != nullptr ? trans_anim->length : 0.0;
        const std::string prev_node = "pose_" + std::to_string(prev_id);
        const std::string trans_node =
            "transition_" + std::to_string(prev_id) + "_" + std::to_string(pose_id);
        if (prev_anim != nullptr && time < delay) {
          push_layer(prev_node, prev_anim, time + pose_time_in, 1.0);
        } else if (trans_anim != nullptr && time < delay + transition_length) {
          const double clip_time = time - delay;
          if (clip_time <= 0.5) {
            const double blend = std::max(0.0, clip_time * 2.0);
            push_layer(prev_node, prev_anim, time + pose_time_in, 1.0);
            push_layer(trans_node, trans_anim, clip_time, blend);
          } else {
            push_layer(trans_node, trans_anim, clip_time, 1.0);
          }
        } else {
          if (current_pose_anim != nullptr) {
            const double pose_time =
                (has_transition ? 0.0 : pose_time_in) +
                std::max(0.0, time - delay - transition_length) * actor_sample.pose_speed;
            push_layer(actor_sample.pose_clip, current_pose_anim, pose_time, 1.0);
            participant_pose.pose_time = pose_time;
          } else {
            // A cut actor naming a pose node absent from its .cub/.dlb would
            // otherwise leave the mixer with no base layer and show bind pose.
            push_ambient_base_layer();
            if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
              std::fprintf(stderr, "cut pose clip missing: %s %s -> ambient fallback\n",
                           body.source_tag.c_str(), actor_sample.pose_clip.c_str());
            }
          }
        }
      } else {
        // Actor::UpdatePose returns immediately when !usesPose (cut actor
        // pose == -1: Actor ctor usesPose = pose != -1, UpdatePose line 3629).
        // The engine therefore leaves the mapped creature's existing
        // ambient blendtree playing instead of posing it; applying no base
        // layer in our layer mixer fell back to bind/A-pose. Carry the
        // ambient idle clip as the base layer for pose == -1 actors.
        auto& participant_pose = cut_pose_states_[&body];
        if (participant_pose.initialized && participant_pose.pose_id != -1) {
          participant_pose.pose_time = 0.0;
        }
        participant_pose.pose_id = -1;
        participant_pose.initialized = true;
        push_ambient_base_layer();
        if (std::getenv("DAO_POSE_DEBUG") != nullptr) {
          std::fprintf(stderr, "pose: %s usesPose=0 ambient=%s time=%.3f\n",
                       body.source_tag.c_str(),
                       body.clip != nullptr ? body.clip->name.c_str() : "(none)", time);
        }
      }
      for (const auto& clip : actor_sample.clips) {
        if (clip.weight <= 0.0) {
          continue;
        }
        const auto node_it = cut_cub_nodes_.find(lower_text(clip.clip));
        if (node_it == cut_cub_nodes_.end() || node_it->second.clip.empty()) {
          continue;
        }
        const dao::world::Animation* clip_anim = resolve_cut_clip_anim(clip.clip);
        if (clip_anim != nullptr) {
          push_layer(clip.clip, clip_anim, clip.clip_time, clip.weight);
        }
      }
      if (const char* layer_tag = std::getenv("DAO_LAYER_DEBUG");
          layer_tag != nullptr && lower_text(body.source_tag) == lower_text(layer_tag)) {
        std::fprintf(stderr, "layers %s t=%.3f pose=%s nlayers=%zu:", body.source_tag.c_str(),
                     time, actor_sample.pose_clip.c_str(), body.cut_layers.size());
        for (const auto& layer : body.cut_layers) {
          std::fprintf(stderr, " [%s %.3f w=%.3f add=%d]", layer.animation->name.c_str(),
                       layer.time, layer.weight, layer.animation->additive ? 1 : 0);
        }
        std::fprintf(stderr, "\n");
      }
}

CutLookAtRuntime::CutLookAtRuntime(
    const ResourceManager& manager,
    std::vector<std::unique_ptr<ActorBody>>& animated_actors,
    std::optional<dao::world::CutScene>& cut_scene_data,
    std::vector<DoorBody>& cut_rigid_models,
    std::map<std::string, dao::world::CubNode>& cut_cub_nodes,
    std::map<int, std::string>& cut_weapon_part_names,
    std::optional<LookAtResources>& look_at_resources,
    const CollisionSoup& collision,
    std::vector<double>& cut_actor_heights,
    bool cut_requested, bool cut_has_stage,
    std::optional<dao::world::Stage>& cut_stage_data,
    dao::world::StagePlacement& cut_stage_placement,
    const std::array<double, 3>& conversation_turn_offset,
    CutPoseBinder& cut_pose_binder, CutFaceResolver& cut_face_resolver)
    : manager_(manager), animated_actors_(animated_actors), cut_scene_data_(cut_scene_data),
      cut_rigid_models_(cut_rigid_models), cut_cub_nodes_(cut_cub_nodes),
      cut_weapon_part_names_(cut_weapon_part_names), look_at_resources_(look_at_resources),
      collision_(collision), cut_actor_heights_(cut_actor_heights),
      cut_requested_(cut_requested), cut_has_stage_(cut_has_stage),
      cut_stage_data_(cut_stage_data), cut_stage_placement_(cut_stage_placement),
      conversation_turn_offset_(conversation_turn_offset),
      cut_pose_binder_(cut_pose_binder), cut_face_resolver_(cut_face_resolver) {}

std::optional<double> CutLookAtRuntime::cut_ground_height(double x, double y, double ceiling) {

      const auto height = collision_.height_at(x, y, ceiling);
      return height.has_value() ? std::optional<double>(static_cast<double>(*height))
                                : std::nullopt;
}

double CutLookAtRuntime::cut_actor_height(const dao::world::CutActor& actor) {

      if (!cut_scene_data_.has_value()) {
        return 1.75;
      }
      const auto offset = &actor - cut_scene_data_->actors.data();
      if (offset < 0 || static_cast<std::size_t>(offset) >= cut_actor_heights_.size()) {
        return 1.75;
      }
      return cut_actor_heights_[static_cast<std::size_t>(offset)];
}

void CutLookAtRuntime::reset_cut_lookat() {

      lookat_simulated_time_ = 0.0;
      lookat_started = false;
      for (auto& body : animated_actors_) {
        if (!body) {
          continue;
        }
        body->look_at_state = LookAtState{};
        body->eye_node_index = -1;
        body->has_eye_node = false;
        body->eye_local = {0.0, 0.0, 0.0};
        body->eye_hook_model_rotation = {0.0, 0.0, 0.0, 1.0};
        body->has_eye_model_rotation = false;
      }
}

void CutLookAtRuntime::continue_cut_lookat_to_next_line() {

      lookat_simulated_time_ = 0.0;
      lookat_started = false;
      for (auto& body : animated_actors_) {
        if (!body) {
          continue;
        }
        auto& look = body->look_at_state;
        look.action_track_index = -1;
        look.action_start = 0.0;
        look.look_at_time = 0.0;
        look.action_first_frame = true;
      }
}

void CutLookAtRuntime::setup_cut_bodies_base(const dao::world::PlaybackSample& smp, double sample_time, bool include_face) {

      if (!cut_scene_data_.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data_;
      for (auto& cutdoor : cut_rigid_models_) {
        if (!cutdoor.cut_animated || cutdoor.cut_actor_slot < 0 ||
            static_cast<std::size_t>(cutdoor.cut_actor_slot) >= smp.actors.size()) {
          continue;
        }
        const auto& actor_sample = smp.actors[static_cast<std::size_t>(cutdoor.cut_actor_slot)];
        cutdoor.base = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
        cutdoor.cut_visible = actor_sample.visible;
        cutdoor.cut_clip_override = nullptr;
        cutdoor.cut_clip_time = 0.0;
        for (const auto& clip : actor_sample.clips) {
          if (clip.weight <= 0.0) {
            continue;
          }
          const dao::world::Animation* anim = cut_pose_binder_.resolve_cut_clip_anim(clip.clip);
          if (anim == nullptr) {
            continue;
          }
          double layer_time = clip.clip_time;
          const auto node_it = cut_cub_nodes_.find(lower_text(clip.clip));
          const bool looping =
              node_it != cut_cub_nodes_.end() &&
              (node_it->second.playback_flags & 1) == 0;
          if (anim->length > 0.0) {
            if (looping) {
              layer_time -= std::floor(layer_time / anim->length) * anim->length;
            } else if (layer_time > anim->length) {
              layer_time = anim->length;
            }
          }
          if (layer_time < 0.0) {
            layer_time = 0.0;
          }
          cutdoor.cut_clip_override = anim;
          cutdoor.cut_clip_time = layer_time;
        }
      }
      for (auto& body : animated_actors_) {
        if (!body || body->cut_actor_tag.empty() || body->cut_actor_index < 0 ||
            static_cast<std::size_t>(body->cut_actor_index) >= smp.actors.size()) {
          continue;
        }
        const std::size_t slot = static_cast<std::size_t>(body->cut_actor_index);
        const auto& actor_sample = smp.actors[slot];
        if (body->cut_static_model) {
          int target_id = -1;
          std::string node_name;
          for (const auto& track : scene.actors[slot].tracks) {
            if (track.type_id == 27 && sample_time >= track.start - 0.0001 &&
                sample_time <= track.end + 0.0001) {
              target_id = track.link_actor_target;
              node_name = resolve_cut_node_name(manager_, cut_weapon_part_names_, track.link_actor_node);
            }
          }
          body->cut_link_target_actor_id = target_id;
          body->cut_link_node = std::move(node_name);
        }
        body->cut_actor_visible = actor_sample.visible;
        body->world = Mat4::multiply(
            y_up_to_z_up(),
            dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
        cut_pose_binder_.apply_cut_body_layers(*body, actor_sample, sample_time);
        if (include_face && slot < scene.actors.size()) {
          cut_face_resolver_.update_cut_face_pose(*body, scene.actors[slot], sample_time);
        }
      }
      // Weapon attachment/visibility: ActionDrawWeapon (41) on the parent
      // actor sets main (slot 3) / offhand (slot 4) drawn; persistence uses
      // the latest track whose start has been reached.
      for (auto& body : animated_actors_) {
        if (!body || !body->cut_weapon_model) {
          continue;
        }
        const int parent_slot = body->cut_weapon_parent_slot;
        if (parent_slot < 0 || static_cast<std::size_t>(parent_slot) >= smp.actors.size()) {
          continue;
        }
        bool drawn = false;
        if (static_cast<std::size_t>(parent_slot) < scene.actors.size()) {
          for (const auto& track : scene.actors[parent_slot].tracks) {
            if (track.type_id == 41 && track.start <= sample_time + 0.0001) {
              drawn = body->cut_weapon_slot == 3 ? track.draw_weapon_main != 0
                                                 : track.draw_weapon_off != 0;
            }
          }
        }
        body->cut_actor_visible =
            drawn && smp.actors[static_cast<std::size_t>(parent_slot)].visible;
      }
}

void CutLookAtRuntime::apply_cut_bodies_with_lookat() {

      for (auto& body : animated_actors_) {
        if (!body || body->cut_actor_index < 0) {
          continue;
        }
        body->append_look_at_layers();
        body->apply_cut_layers();
      }
      // ActionLinkToActor (27): attach static model actors (arrows, props) to
      // a target actor's skeletal node (weaponparts.gda row -> node name).
      if (!cut_scene_data_.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data_;
      for (auto& body : animated_actors_) {
        if (!body || !body->cut_static_model || body->cut_link_target_actor_id < 0) {
          continue;
        }
        int parent_slot = -1;
        for (std::size_t slot = 0; slot < scene.actors.size(); ++slot) {
          if (scene.actors[slot].index == body->cut_link_target_actor_id) {
            parent_slot = static_cast<int>(slot);
            break;
          }
        }
        if (parent_slot < 0) {
          continue;
        }
        ActorBody* parent = nullptr;
        for (auto& candidate : animated_actors_) {
          if (candidate && candidate->cut_actor_index == parent_slot) {
            parent = candidate.get();
            break;
          }
        }
        if (parent == nullptr) {
          continue;
        }
        const Mat4* node_world =
            body->cut_link_node.empty() ? nullptr : parent->cut_node_world(body->cut_link_node);
        if (node_world != nullptr) {
          body->world = Mat4::multiply(parent->world, *node_world);
          body->cut_actor_visible = parent->cut_actor_visible;
          if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
            std::fprintf(stderr, "cut link %s -> actor %d node %s\n",
                         body->cut_actor_tag.c_str(), body->cut_link_target_actor_id,
                         body->cut_link_node.c_str());
          }
        }
      }
      // Equipped cut weapons follow the parent actor's Prop01/Prop02 node.
      for (auto& body : animated_actors_) {
        if (!body || !body->cut_weapon_model) {
          continue;
        }
        ActorBody* parent = nullptr;
        for (auto& candidate : animated_actors_) {
          if (candidate && candidate->cut_actor_index == body->cut_weapon_parent_slot) {
            parent = candidate.get();
            break;
          }
        }
        if (parent == nullptr) {
          continue;
        }
        const Mat4* node_world = parent->cut_node_world(body->cut_weapon_node);
        if (node_world != nullptr) {
          body->world = Mat4::multiply(parent->world, *node_world);
          if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
            std::fprintf(stderr, "cut weapon attach slot=%d node=%s pos=%g,%g,%g visible=%d\n",
                         body->cut_weapon_slot, body->cut_weapon_node.c_str(),
                         body->world.m[12], body->world.m[13], body->world.m[14],
                         body->cut_actor_visible ? 1 : 0);
          }
        } else if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
          std::fprintf(stderr, "cut weapon missing node %s for parent %d\n",
                       body->cut_weapon_node.c_str(), body->cut_weapon_parent_slot);
        }
      }
}

void CutLookAtRuntime::sync_cut_ambient_time(double time) {

      for (auto& body : animated_actors_) {
        if (!body || body->cut_actor_index >= 0 || body->use_cut_layers ||
            body->clip == nullptr) {
          continue;
        }
        body->set_animation_time(body->ambient_base_time + time);
      }
}

void CutLookAtRuntime::drive_cut_lookat_at(const dao::world::PlaybackSample& smp, const dao::world::CutScene& scene, double time) {

      if (!cut_scene_data_.has_value() || !look_at_resources_.has_value() ||
          !look_at_resources_->loaded) {
        return;
      }
      const double fps = scene.fps > 0.0 ? scene.fps : 30.0;
      const double step = 1.0 / fps;
      for (auto& body : animated_actors_) {
        if (!body || body->cut_actor_index < 0 ||
            static_cast<std::size_t>(body->cut_actor_index) >= smp.actors.size() ||
            static_cast<std::size_t>(body->cut_actor_index) >= scene.actors.size()) {
          continue;
        }
        const std::size_t slot = static_cast<std::size_t>(body->cut_actor_index);
        const auto& actor_sample = smp.actors[slot];
        const dao::world::CutActor& scene_actor = scene.actors[slot];
        const dao::world::CutTrack* active_track = nullptr;
        int active_track_index = -1;
        int track_index = 0;
        bool has_headtracking_action = false;
        bool realign_cont_active = false;
        for (const auto& track : scene_actor.tracks) {
          if (track.type_id == 28) {
            has_headtracking_action = true;
            if (track.start <= time + 0.0001 && track.end >= time - 0.0001) {
              active_track = &track;
              active_track_index = track_index;
              if (track.headtrack_realign_cont) {
                realign_cont_active = true;
              }
            }
          }
          ++track_index;
        }
        if (!has_headtracking_action) {
          continue;
        }
        auto& look = body->look_at_state;
        la_start_parts(look, *look_at_resources_);
        // Actor::Advance clears the realign flags at the start of each frame
        // before category boundaries; only this frame's boundary/action can
        // set them again.
        look.realign_wanted = false;
        look.realign_skips_tolerance = false;
        look.realign_forced = false;
        // Actor::UpdateBetweenCategories at category 20:
        //   time < 0.0001 with any headtracking action sets wanted/forced
        //   (player state 5 also skips the tolerance test);
        //   active realignCont tracks keep wanted set;
        //   RealignOrientation(time) updates eyeOffsetRotation.
        if (time < 0.0001) {
          look.realign_wanted = true;
          look.realign_forced = true;
          look.realign_skips_tolerance = true;
        }
        if (realign_cont_active) {
          look.realign_wanted = true;
        }
        if (body->has_eye_model_rotation) {
          la_realign_orientation(look, body->eye_hook_model_rotation, time);
        }
        if (active_track == nullptr || !actor_sample.headtrack.has_value()) {
          // The engine leaves LookAt enabled with its last weights when the
          // headtracking action ends; keep the current state/layers.
          continue;
        }
        const auto& headtrack = *actor_sample.headtrack;
        const bool new_action =
            look.action_track_index != active_track_index ||
            std::fabs(look.action_start - active_track->start) >= 1e-6;
        if (new_action) {
          look.action_track_index = active_track_index;
          look.action_start = active_track->start;
          look.look_at_time = 0.0;
          look.action_first_frame = true;
          if (std::getenv("DAO_LOOKAT_DEBUG") != nullptr) {
            std::fprintf(stderr,
                         "lookat new action %s track=%d state=%d head=(%.3f,%.3f,%.3f,%.3f) "
                         "eyeoff=(%.3f,%.3f,%.3f,%.3f)\n",
                         scene_actor.tag.c_str(), active_track_index, look.state,
                         look.parts[1].rotation[0], look.parts[1].rotation[1],
                         look.parts[1].rotation[2], look.parts[1].rotation[3],
                         look.eye_offset_rotation[0], look.eye_offset_rotation[1],
                         look.eye_offset_rotation[2], look.eye_offset_rotation[3]);
          }
          la_start_parts(look, *look_at_resources_);
          la_enable(look, *look_at_resources_);
          la_set_speed_multiplier(look, *look_at_resources_, headtrack.turn_speed);
          // ActionHeadtracking::Update first frame: realignStart forces a
          // tolerance-free RealignOrientation at start + tLocal.
          if (headtrack.realign_start) {
            look.realign_wanted = true;
            look.realign_skips_tolerance = true;
            look.realign_forced = true;
            if (body->has_eye_model_rotation) {
              la_realign_orientation(look, body->eye_hook_model_rotation, time);
            }
          }
        }
        if (look.state == 0) {
          la_start_parts(look, *look_at_resources_);
          la_enable(look, *look_at_resources_);
          la_set_speed_multiplier(look, *look_at_resources_, headtrack.turn_speed);
        }
        // Eye placement: object orientation rotates the skeleton-space hook.
        LaVec eye_position = actor_sample.position;
        if (body->has_eye_node) {
          const LaVec rotated = rotate_vector(actor_sample.orientation, body->eye_local);
          eye_position = {eye_position[0] + rotated[0], eye_position[1] + rotated[1],
                          eye_position[2] + rotated[2]};
        }
        bool has_target = false;
        LaVec target_position{0.0, 0.0, 0.0};
        if (headtrack.target_actor_id >= 0 &&
            headtrack.target_actor_id != actor_sample.index) {
          for (std::size_t target_slot = 0; target_slot < smp.actors.size(); ++target_slot) {
            const auto& candidate = smp.actors[target_slot];
            if (candidate.index != headtrack.target_actor_id) {
              continue;
            }
            has_target = true;
            target_position = candidate.position;
            for (const auto& other : animated_actors_) {
              if (!other || other->cut_actor_index != static_cast<int>(target_slot) ||
                  !other->has_eye_node) {
                continue;
              }
              const LaVec other_eye =
                  rotate_vector(candidate.orientation, other->eye_local);
              target_position = {candidate.position[0] + other_eye[0],
                                 candidate.position[1] + other_eye[1],
                                 candidate.position[2] + other_eye[2]};
              break;
            }
            break;
          }
        }
        LaTarget target;
        target.eye_position = eye_position;
        target.eye_orientation =
            quat_mul_xyzw(actor_sample.orientation, look.eye_offset_rotation);
        target.has_target = has_target;
        target.target_position = target_position;
        la_set_eye_and_target(look, target);
        if (std::getenv("DAO_LOOKAT_DEBUG") != nullptr) {
          std::cerr << "lookat realign " << scene_actor.tag << " t=" << time
                    << " start=" << headtrack.realign_start
                    << " cont=" << headtrack.realign_cont
                    << " forced=" << look.realign_forced
                    << " skips=" << look.realign_skips_tolerance
                    << " offset=" << look.eye_offset_rotation[0] << ','
                    << look.eye_offset_rotation[1] << ','
                    << look.eye_offset_rotation[2] << ','
                    << look.eye_offset_rotation[3] << '\n';
        }
        const double local = std::max(0.0, time - active_track->start);
        while (look.look_at_time + step <= local + 1e-9) {
          look.look_at_time += step;
          la_apply(look, *look_at_resources_, step, false);
          look.action_first_frame = false;
        }
      }
}

void CutLookAtRuntime::refresh_cut_bodies_final(const dao::world::PlaybackSample& smp, double sample_time) {

      if (!cut_scene_data_.has_value()) {
        return;
      }
      const auto& scene = *cut_scene_data_;
      setup_cut_bodies_base(smp, sample_time, true);
      apply_cut_bodies_with_lookat();
      drive_cut_lookat_at(smp, scene, sample_time);
      // Rebuild the base layers so the refreshed LookAt weights/time are
      // applied on top, without re-running actor placement, face pose, weapon
      // and door setup that does not depend on the LookAt state.
      for (auto& body : animated_actors_) {
        if (!body || body->cut_actor_tag.empty() || body->cut_actor_index < 0 ||
            static_cast<std::size_t>(body->cut_actor_index) >= smp.actors.size()) {
          continue;
        }
        cut_pose_binder_.apply_cut_body_layers(*body,
                                               smp.actors[static_cast<std::size_t>(body->cut_actor_index)],
                                               sample_time);
      }
      apply_cut_bodies_with_lookat();
      sync_cut_ambient_time(sample_time);
}

void CutLookAtRuntime::simulate_lookat_to(double target_time) {

      if (!cut_scene_data_.has_value() || !cut_requested_) {
        return;
      }
      const auto& scene = *cut_scene_data_;
      const double fps = scene.fps > 0.0 ? scene.fps : 30.0;
      const double step = 1.0 / fps;
      const auto ground_height = [&](double x, double y, double ceiling) {
        return cut_ground_height(x, y, ceiling);
      };
      const auto actor_height = [&](const dao::world::CutActor& actor) {
        return cut_actor_height(actor);
      };
      if (!lookat_started) {
        const auto zero_sample = dao::world::sample_playback(
            scene, 0.0, cut_has_stage_ ? &*cut_stage_data_ : nullptr,
            cut_stage_placement_, ground_height, actor_height,
            conversation_turn_offset_);
        setup_cut_bodies_base(zero_sample, 0.0, false);
        apply_cut_bodies_with_lookat();
        drive_cut_lookat_at(zero_sample, scene, 0.0);
        lookat_started = true;
      }
      while (lookat_simulated_time_ + step <= target_time + 1e-9) {
        const double sim_time = lookat_simulated_time_ + step;
        const auto sim_sample = dao::world::sample_playback(
            scene, sim_time, cut_has_stage_ ? &*cut_stage_data_ : nullptr,
            cut_stage_placement_, ground_height, actor_height,
            conversation_turn_offset_);
        setup_cut_bodies_base(sim_sample, sim_time, false);
        apply_cut_bodies_with_lookat();
        drive_cut_lookat_at(sim_sample, scene, sim_time);
        lookat_simulated_time_ = sim_time;
      }
}

void spawn_cut_weapons(const ResourceManager& manager, int parent_slot,
                       const std::string& utc_resref,
                       [[maybe_unused]] std::map<int, std::string>& cut_weapon_part_names,
                       VariationTables& tables, MaterialCache& actor_materials,
                       std::vector<std::unique_ptr<ActorBody>>& animated_actors) {

      const auto utc_resolution = manager.resolve(utc_resref + ".utc");
      if (utc_resolution.missing() ||
          (utc_resolution.winner->version && *utc_resolution.winner->version == "V2.2")) {
        return;
      }
      dao::gff3::GFF3File utc_document;
      try {
        utc_document = dao::gff3::parse_gff3(manager.read_resolution(utc_resolution),
                                             utc_resolution.winner->name);
      } catch (const std::exception&) {
        return;
      }
      if (!utc_document.root) {
        return;
      }
      const auto* equipment = utc_document.root->find("Equip_ItemList");
      if (equipment == nullptr) {
        return;
      }
      const auto* slots = std::get_if<std::vector<dao::gff3::StructPtr>>(&equipment->value.storage);
      if (slots == nullptr) {
        return;
      }
      for (const auto& slot_struct : *slots) {
        if (!slot_struct) {
          continue;
        }
        const int inventory_slot = static_cast<int>(slot_struct->type_id);
        int weapon_slot = 0;
        if (inventory_slot == 0) {
          weapon_slot = 3;
        } else if (inventory_slot == 1 || inventory_slot == 2) {
          weapon_slot = 4;
        } else {
          continue;
        }
        if (const auto* set_field = slot_struct->find("SetNumber"); set_field != nullptr) {
          if (const auto* set_value = std::get_if<std::int64_t>(&set_field->value.storage);
              set_value != nullptr && *set_value == 1) {
            continue;
          }
        }
        const auto* res_field = slot_struct->find("TemplateResRef");
        if (res_field == nullptr) {
          continue;
        }
        const auto* res_text = std::get_if<std::string>(&res_field->value.storage);
        if (res_text == nullptr || res_text->empty()) {
          continue;
        }
        std::string item_resref = *res_text;
        const auto nul = item_resref.find('\0');
        if (nul != std::string::npos) {
          item_resref.resize(nul);
        }
        const std::string table_name = cut_weapon_table(item_resref);
        if (table_name.empty()) {
          continue;
        }
        const auto item_resolution = manager.resolve_variant(item_resref + ".uti");
        if (!item_resolution.winner) {
          continue;
        }
        dao::gff3::GFF3File item_document;
        try {
          item_document = dao::gff3::parse_gff3(manager.read_resolution(item_resolution),
                                               item_resolution.winner->name);
        } catch (const std::exception&) {
          continue;
        }
        const auto variation_pair = dao::world::item_variation(item_document);
        if (!variation_pair) {
          continue;
        }
        const dao::world::Variation* variation = nullptr;
        try {
          const auto& table = tables.table(table_name);
          const auto found = table.find(variation_pair->second);
          if (found != table.end()) {
            variation = &found->second;
          }
        } catch (const std::exception&) {
          continue;
        }
        if (variation == nullptr || variation->slot.empty()) {
          continue;
        }
        const std::string base = "w_" + lower_text(variation->slot) + "_" +
                                 lower_text(variation->code) + lower_text(variation->suffix);
        std::string weapon_mesh_name;
        for (const int variant : {0, 1, 2}) {
          const std::string candidate = base + "_" + std::to_string(variant) + ".mmh";
          if (!manager.resolve(candidate).missing()) {
            weapon_mesh_name = candidate;
            break;
          }
        }
        if (weapon_mesh_name.empty()) {
          continue;
        }
        const auto hierarchy_resolution = manager.resolve(weapon_mesh_name);
        const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
        try {
          auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, weapon_mesh_name);
          const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
          if (mesh_resolution.missing()) {
            continue;
          }
          const auto mesh_bytes = manager.read_resolution(mesh_resolution);
          auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
          auto model = dao::world::build_render_model(mesh, hierarchy);
          apply_submesh_node_transforms(model, hierarchy);
          auto weapon = std::make_unique<ActorBody>();
          weapon->geometry.begin_actor();
          weapon->geometry.append(model, Mat4{}, nullptr, &hierarchy);
          weapon->finalize(manager, actor_materials);
          if (!weapon->active) {
            continue;
          }
          weapon->cut_weapon_model = true;
          weapon->cut_weapon_parent_slot = parent_slot;
          weapon->cut_weapon_slot = weapon_slot;
          weapon->cut_weapon_node = weapon_slot == 3 ? "Prop01" : "Prop02";
          weapon->cut_actor_visible = false;
          std::cout << "cut weapon " << parent_slot << " slot=" << weapon_slot
                    << " item=" << item_resref << " mesh=" << weapon_mesh_name << '\n';
          animated_actors.push_back(std::move(weapon));
        } catch (const std::exception&) {
        }
      }
}

}  // namespace dao::viewer
