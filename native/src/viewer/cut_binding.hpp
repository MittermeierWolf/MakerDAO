#pragma once
// Cutscene lookup helpers shared by the viewer shell.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/actors.hpp"
#include "viewer/collision.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dao::viewer {

std::string cut_weapon_table(std::string_view item_tag);
[[nodiscard]] std::string resolve_cut_node_name(const ResourceManager& manager, std::map<int, std::string>& cut_weapon_part_names, int node_id);
[[nodiscard]] std::string resolve_cut_line_text(const std::filesystem::path& root, TalkTexts& cut_texts, bool& cut_texts_loaded, int strref);
[[nodiscard]] bool resolve_voice_sample_in_bank(const std::filesystem::path& root, std::map<std::string, std::set<std::string>>& cut_voice_bank_samples, const std::string& project, const std::string& group);
[[nodiscard]] const dao::world::FxActorBlueprint* resolve_face_blueprint(const ResourceManager& manager, std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints, const std::string& requested);
[[nodiscard]] const dao::world::FxAnimSet* resolve_face_set(const ResourceManager& manager, std::map<std::string, dao::world::FxAnimSet>& cut_face_sets, const std::string& requested);

struct CutPoseState {
  int pose_id = -1;
  double pose_time = 0.0;
  bool initialized = false;
};

struct CutLinePoseState {
  int prev_id = -1;
  double pose_time_in = 0.0;
  bool has_transition = false;
  double delay = 0.0;
  bool initialized = false;
};

class CutFaceResolver {
 public:
  CutFaceResolver(const ResourceManager& manager, const std::filesystem::path& root,
                  std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints,
                  std::map<std::string, dao::world::FxAnimSet>& cut_face_sets,
                  std::map<std::string, std::set<std::string>>& cut_voice_bank_samples,
                  bool& cut_player_female);
  [[nodiscard]] bool voice_sample_in_bank(const std::string& project, const std::string& group);
  [[nodiscard]] const dao::world::FxActorBlueprint* face_blueprint_for(const std::string& requested);
  [[nodiscard]] const dao::world::FxAnimSet* face_set_for(const std::string& requested);
  [[nodiscard]] std::pair<std::string, double> facial_group(const dao::world::CutTrack& track);
  void update_cut_face_pose(ActorBody& body, const dao::world::CutActor& actor, double time);

 private:
  const ResourceManager& manager_;
  const std::filesystem::path& root_;
  std::map<std::string, dao::world::FxActorBlueprint>& cut_face_blueprints_;
  std::map<std::string, dao::world::FxAnimSet>& cut_face_sets_;
  std::map<std::string, std::set<std::string>>& cut_voice_bank_samples_;
  bool& cut_player_female_;
};

class CutPoseBinder {
 public:
  CutPoseBinder(const ResourceManager& manager,
                std::map<std::string, dao::world::CubNode>& cut_cub_nodes,
                std::map<std::string, dao::world::Animation>& cut_animations,
                std::map<const ActorBody*, CutPoseState>& cut_pose_states,
                std::map<const ActorBody*, CutLinePoseState>& cut_line_pose_states);
  [[nodiscard]] const dao::world::Animation* resolve_cut_clip_anim(const std::string& node_name);
  void apply_cut_body_layers(ActorBody& body, const dao::world::ActorSample& actor_sample,
                             double time);

 private:
  const ResourceManager& manager_;
  std::map<std::string, dao::world::CubNode>& cut_cub_nodes_;
  std::map<std::string, dao::world::Animation>& cut_animations_;
  std::map<const ActorBody*, CutPoseState>& cut_pose_states_;
  std::map<const ActorBody*, CutLinePoseState>& cut_line_pose_states_;
};

class CutLookAtRuntime {
 public:
  CutLookAtRuntime(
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
      CutPoseBinder& cut_pose_binder, CutFaceResolver& cut_face_resolver);

  [[nodiscard]] std::optional<double> cut_ground_height(double x, double y, double ceiling);
  [[nodiscard]] double cut_actor_height(const dao::world::CutActor& actor);
  void reset_cut_lookat();
  void continue_cut_lookat_to_next_line();
  void setup_cut_bodies_base(const dao::world::PlaybackSample& smp, double sample_time,
                             bool include_face);
  void apply_cut_bodies_with_lookat();
  void sync_cut_ambient_time(double time);
  void drive_cut_lookat_at(const dao::world::PlaybackSample& smp,
                           const dao::world::CutScene& scene, double time);
  void refresh_cut_bodies_final(const dao::world::PlaybackSample& smp, double sample_time);
  void simulate_lookat_to(double target_time);

  bool lookat_started = false;

 private:
  const ResourceManager& manager_;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors_;
  std::optional<dao::world::CutScene>& cut_scene_data_;
  std::vector<DoorBody>& cut_rigid_models_;
  std::map<std::string, dao::world::CubNode>& cut_cub_nodes_;
  std::map<int, std::string>& cut_weapon_part_names_;
  std::optional<LookAtResources>& look_at_resources_;
  const CollisionSoup& collision_;
  std::vector<double>& cut_actor_heights_;
  bool cut_requested_;
  bool cut_has_stage_;
  std::optional<dao::world::Stage>& cut_stage_data_;
  dao::world::StagePlacement& cut_stage_placement_;
  const std::array<double, 3>& conversation_turn_offset_;
  CutPoseBinder& cut_pose_binder_;
  CutFaceResolver& cut_face_resolver_;
  double lookat_simulated_time_ = 0.0;
};
void spawn_cut_weapons(const ResourceManager& manager, int parent_slot,
                       const std::string& utc_resref,
                       std::map<int, std::string>& cut_weapon_part_names,
                       VariationTables& tables, MaterialCache& actor_materials,
                       std::vector<std::unique_ptr<ActorBody>>& animated_actors);

}  // namespace dao::viewer
