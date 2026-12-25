#pragma once
// Placeable props, doors/interactables and placement markers for the area
// viewer (extracted from run_area_view): loads .utp templates, door clips,
// interactable prop visuals and marker octahedra into the scene accumulator.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/scene.hpp"
#include "viewer/actors.hpp"

namespace dao::viewer {

struct PropBindingState {
  const dao::world::AreaObjects& area;
  ResourceManager& manager;
  const std::string& tag_filter;
  int& limit;
  const bool& render_props;
  const bool& show_markers;
  const std::set<std::string>& cut_bound_placeables;
  const std::optional<dao::content::SaveGame>& loaded_save;
  Accumulator& accumulator;
  std::vector<DoorBody>& doors;
  std::vector<InteractableProp>& interactable_props;
};

void bind_area_props(PropBindingState& state);

}  // namespace dao::viewer
