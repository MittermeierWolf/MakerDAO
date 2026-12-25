#pragma once
// Dialogue camera framing for the area viewer (extracted from the dialogue
// lambda wiring in run_area_view): GameModeDialog::PlaceDialogueCamera.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/actors.hpp"
#include "viewer/dialogue.hpp"

namespace dao::viewer {

struct DialogueCameraState {
  const Dialogue* dialogue = nullptr;
  const std::vector<const AreaObject*>* creatures = nullptr;
  const std::vector<std::unique_ptr<ActorBody>>* animated_actors = nullptr;
  double player_x = 0.0;
  double player_y = 0.0;
  double player_z = 0.0;
  double player_yaw = 0.0;
};

/// Returns camera eye xyz, target xyz and fov degrees for the active dialogue line.
[[nodiscard]] std::array<double, 7> compute_dialogue_camera_pose(const DialogueCameraState& state);

}  // namespace dao::viewer
