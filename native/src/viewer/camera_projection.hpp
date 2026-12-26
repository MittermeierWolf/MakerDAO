#pragma once
// Camera / projection setup for the area viewer (extracted from run_area_view):
// orbit eye math, cutscene camera override, scene-radius depth range, current
// view-projection matrix and orbit/free-camera matrix builders.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/camera.hpp"
#include "viewer/cut_binding.hpp"
#include "viewer/actors.hpp"

#include <functional>

namespace dao::viewer {

[[nodiscard]] std::array<double, 3> camera_orbit_eye(bool y_up,
                                                     const std::array<double, 3>& look_target,
                                                     double look_yaw, double look_pitch,
                                                     double look_distance);

[[nodiscard]] Mat4 camera_build_projection(bool y_up, const std::array<double, 3>& look_target,
                                           double look_yaw, double look_pitch, double look_distance,
                                           const std::array<double, 3>& world_up,
                                           double aspect_ratio, double auto_far);

[[nodiscard]] Mat4 camera_build_view(const std::array<double, 3>& eye_position,
                                     const std::array<double, 3>& look_target,
                                     const std::array<double, 3>& world_up, double aspect_ratio,
                                     double auto_far);

struct CameraProjectionState {
  bool y_up = true;
  double yaw_angle = 0.6;
  double pitch_angle = 0.35;
  float distance = 6.0F;
  double aspect_ratio = 1.0;
  const std::array<double, 3>& target;
  const std::array<double, 3>& world_up;
  const Accumulator& accumulator;
  int render_width = 0;
  int render_height = 0;
  bool cut_requested = false;
  double cut_time = 0.0;
  bool cut_has_stage = false;
  std::optional<dao::world::PlaybackSample>& cut_sample;
  const std::optional<dao::world::CutScene>& cut_scene_data;
  const std::optional<dao::world::Stage>& cut_stage_data;
  const dao::world::StagePlacement& cut_stage_placement;
  const std::array<double, 3>& conversation_turn_offset;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors;
  std::function<std::optional<double>(double, double, double)> cut_ground_height;
  std::function<double(const dao::world::CutActor&)> cut_actor_height;
};

struct CameraProjectionResult {
  std::array<double, 3> eye{0.0, 0.0, 0.0};
  std::array<double, 3> render_eye{0.0, 0.0, 0.0};
  std::array<double, 3> render_target{0.0, 0.0, 0.0};
  double render_fov = 0.9;
  double auto_far = 1000.0;
  float near_plane = 0.05F;
  double far_plane = 1000.0;
  Mat4 projection;
};

[[nodiscard]] CameraProjectionResult setup_camera_projection(CameraProjectionState& state);

}  // namespace dao::viewer
