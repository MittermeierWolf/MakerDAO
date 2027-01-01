#pragma once
// Placed-creature appearance binding for the area viewer (extracted from
// run_area_view): resolves each ARE creature template, assembles body parts /
// head morph, loads meshes and builds live ActorBody or static accumulator batches.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/scene.hpp"
#include "viewer/appearance.hpp"
#include "viewer/actors.hpp"
#include "viewer/ambient.hpp"
#include "viewer/look_at.hpp"

#include <functional>

namespace dao::viewer {

struct ActorBindingState {
  std::vector<const AreaObject*>& creatures;
  int& limit;
  std::size_t& placed;
  std::size_t& bound;
  std::size_t& morphs;
  std::size_t& parts;
  int& unreadable_models;
  const std::string& tag_filter;
  // Selected character-creator head preset (--player-morph). Applies to the
  // synthetic/placed PLAYER creature body so cutscenes match the walking body
  // instead of falling back to the template default head morph.
  const std::string& player_morph;
  /// Hair-group overrides (--hero-morph) for the PLAYER body, so origin
  /// cutscenes use the same hair/beard/tints as the gameplay body.
  const HeadMorphOverrides* morph_overrides = nullptr;
  const HeadMorph* saved_morph = nullptr;
  bool& cut_requested;
  const std::set<const AreaObject*>& synthetic_cut_objects;
  const std::map<std::string, std::size_t>& cut_object_alias;
  const std::map<std::string, std::vector<std::size_t>>& cut_actor_by_tag;
  const std::map<std::string, std::vector<std::size_t>>& cut_actor_by_suffix;
  ResourceManager& manager;
  const AppearanceTable& appearances;
  std::vector<double>& cut_actor_heights;
  const std::optional<dao::world::PlaybackSample>& cut_sample;
  std::string& hair_tint;
  std::string& skin_tint;
  std::string& eye_tint;
  VariationTables& tables;
  const std::optional<LookAtResources>& look_at_resources;
  bool& interactive;
  const std::string& anim_name;
  const double& anim_time;
  const bool& idle;
  const std::optional<dao::world::Animation>& animation;
  AmbientAnimations& ambient_animations;
  std::map<std::string, dao::world::Animation>& idle_cache;
  std::map<std::string, dao::world::Skeleton>& skeletons;
  Accumulator& accumulator;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::optional<dao::world::CutScene>& cut_scene_data;
  const double& cut_time;
  MaterialCache& actor_materials;
  std::function<const dao::world::ActorSample*(const std::string&)> find_cut_actor;
  std::function<void(ActorBody&, const dao::world::ActorSample&, double)> apply_cut_body_layers;
  std::function<const dao::world::FxActorBlueprint*(const std::string&)> face_blueprint_for;
  std::function<void(ActorBody&, const dao::world::CutActor&, double)> update_cut_face_pose;
  std::function<void(int, const std::string&)> spawn_cut_weapons;
};

void bind_placed_creatures(ActorBindingState& state);

}  // namespace dao::viewer
