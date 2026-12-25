#pragma once
// Cut role-setup state machine for the area viewer (extracted from
// run_area_view): resolves cut actor roles and mapping tags to area creatures,
// synthesizes missing role creatures and spawns cut animated models.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/scene.hpp"
#include "viewer/actors.hpp"
#include "viewer/cut_binding.hpp"

namespace dao::viewer {

struct CutRoleSetupState {
  const ResourceManager& manager;
  const std::vector<AreaObject>& area_objects;
  const std::optional<dao::world::PlaybackSample>& cut_sample;
  const std::optional<dao::world::CutScene>& cut_scene_data;
  const std::vector<std::pair<std::string, std::string>>& effective_roles;
  const std::vector<std::pair<std::string, std::string>>& active_party;
  const std::string& requested_owner;
  const std::vector<std::pair<std::string, std::string>>& cut_roles;
  bool cut_requested = false;
  CutPoseBinder& cut_pose_binder;
  MaterialCache& actor_materials;
  std::map<std::string, dao::world::Skeleton>& skeletons;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::vector<AreaObject>& cut_role_objects;
  std::set<const AreaObject*>& synthetic_cut_objects;
  std::vector<const AreaObject*>& creatures;
  std::set<std::string>& preloaded_role_tags;
  std::set<std::size_t>& cut_hidden_slots;
  std::map<std::string, std::size_t>& cut_object_alias;
  std::vector<DoorBody>& cut_rigid_models;
  std::set<std::string>& cut_bound_placeables;
};

/// Runs the cut role-setup state machine against the bound shell state.
void setup_cut_roles(CutRoleSetupState& state);

}  // namespace dao::viewer
