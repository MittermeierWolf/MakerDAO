#pragma once
// Camera framing for the area viewer (extracted from run_area_view): picks the
// framed creature / explicit viewpoint, auto-distance, yaw/pitch and world-up
// defaults for the still frame and interactive start.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"

namespace dao::viewer {

struct CameraFramingState {
  const Accumulator& accumulator;
  const std::vector<const AreaObject*>& creatures;
  std::size_t creature_bounds = 0;
  const bool& distance_given;
  const bool& cut_requested;
  const bool& has_look_at;
  const std::array<double, 3>& look_at;
  const bool& render_rooms;
  const bool& interactive;
  const std::string& tag_filter;
  const bool& has_yaw;
  const double& yaw_override;
  const bool& has_pitch;
  const double& pitch_override;
  const bool& eye_view;
  float distance = 6.0F;
  int render_width = 0;
  int render_height = 0;
};

struct CameraFramingResult {
  float center_x = 0.0F;
  float center_y = 0.0F;
  float center_z = 0.0F;
  float distance = 6.0F;
  double yaw_angle = 0.6;
  double pitch_angle = 0.35;
  double aspect_ratio = 1.0;
  std::array<double, 3> world_up{0.0, 1.0, 0.0};
  std::array<double, 3> target{0.0, 0.0, 0.0};
  bool y_up = true;
};

[[nodiscard]] CameraFramingResult frame_area_camera(CameraFramingState& state);

}  // namespace dao::viewer
