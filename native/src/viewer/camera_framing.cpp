#include "viewer/camera_framing.hpp"

namespace dao::viewer {

CameraFramingResult frame_area_camera(CameraFramingState& state) {
  const auto& accumulator = state.accumulator;
  const auto& creatures = state.creatures;
  const std::size_t creature_bounds = state.creature_bounds;
  const bool distance_given = state.distance_given;
  const bool cut_requested = state.cut_requested;
  const bool has_look_at = state.has_look_at;
  const auto& look_at = state.look_at;
  const bool render_rooms = state.render_rooms;
  const bool interactive = state.interactive;
  const auto& tag_filter = state.tag_filter;
  const bool has_yaw = state.has_yaw;
  const auto& yaw_override = state.yaw_override;
  const bool has_pitch = state.has_pitch;
  const auto& pitch_override = state.pitch_override;
  const bool eye_view = state.eye_view;
  const int render_width = state.render_width;
  const int render_height = state.render_height;
  float distance = state.distance;
  // Areas scatter actors over hundreds of units; frame the actor nearest the
  // centroid so the render shows a readable character instead of specks.
  std::vector<std::array<float, 3>> centers;
  for (std::size_t index = 0; index < creature_bounds; ++index) {
    const auto& box = accumulator.actor_bounds[index];
    centers.push_back(
        {(box[0] + box[3]) * 0.5F, (box[1] + box[4]) * 0.5F, (box[2] + box[5]) * 0.5F});
  }
  std::array<float, 3> centroid{0.0F, 0.0F, 0.0F};
  for (const auto& center : centers) {
    centroid[0] += center[0];
    centroid[1] += center[1];
    centroid[2] += center[2];
  }
  const float count = std::max<float>(1.0F, static_cast<float>(centers.size()));
  centroid[0] /= count;
  centroid[1] /= count;
  centroid[2] /= count;
  std::size_t nearest = 0;
  float nearest_distance = std::numeric_limits<float>::max();
  for (std::size_t index = 0; index < centers.size(); ++index) {
    const auto dx = centers[index][0] - centroid[0];
    const auto dy = centers[index][1] - centroid[1];
    const auto square = dx * dx + dy * dy;
    if (square < nearest_distance) {
      nearest_distance = square;
      nearest = index;
    }
  }
  // Frame the whole cluster: a fixed distance parks the camera inside a big
  // actor's geometry (seen from the inside it looks like a glyph stipple).
  if (!distance_given && !cut_requested && !centers.empty()) {
    // Frame the target actor, not the whole map: pull back by its own height
    // so the camera never ends up inside its geometry.
    const auto& box = accumulator.actor_bounds[nearest];
    const float actor_height = std::max(0.5F, box[4] - box[1]);
    distance = std::max(3.0F, 2.4F * actor_height);
    // A prop standing next to the target (door, cabinet, brazier) can swallow
    // the camera at that distance, so also clear the objects that surround
    // it: the radius of their bounding boxes around the target centre.
    float occluder_radius = 0.0F;
    for (const auto& other : accumulator.actor_bounds) {
      const float dx = 0.5F * (other[0] + other[3]) - centers[nearest][0];
      const float dz = 0.5F * (other[2] + other[5]) - centers[nearest][2];
      if (std::sqrt(dx * dx + dz * dz) > 10.0F) {
        continue;
      }
      for (const float x : {other[0], other[3]}) {
        for (const float y : {other[1], other[4]}) {
          for (const float z : {other[2], other[5]}) {
            const float ex = x - centers[nearest][0];
            const float ey = y - centers[nearest][1];
            const float ez = z - centers[nearest][2];
            occluder_radius = std::max(occluder_radius, std::sqrt(ex * ex + ey * ey + ez * ez));
          }
        }
      }
    }
    distance = std::max(distance, occluder_radius + 1.0F);
  }
  if (has_look_at) {
    // Explicit viewpoint: lets a caller inspect any place the area data names
    // (a room centre, a door, a cutscene node) without an actor being there.
    centers.clear();
  }
  float center_x = centers.empty() ? centroid[0] : centers[nearest][0];
  float center_y = centers.empty() ? centroid[1] : centers[nearest][1];
  float center_z = centers.empty() ? centroid[2] : centers[nearest][2];
  if (has_look_at) {
    // ``--at`` is given in area/RML coordinates (the same space the ``.are``,
    // ``.rml`` and navigation grid use). The renderer works in the swapped
    // space (``y_up_to_z_up``), so convert here — once, for both the camera
    // and the culling anchor.
    // ``y_up_to_z_up`` maps area ``(x, y, z)`` to ``(x, z, -y)`` (see the
    // matrix in ``y_up_to_z_up``), not ``(x, -z, y)``; using the wrong pair
    // put the target 40-90 units above the level and the frame came out black.
    center_x = static_cast<float>(look_at[0]);
    center_y = static_cast<float>(look_at[2]);
    center_z = static_cast<float>(-look_at[1]);
    if (!distance_given) {
      distance = 6.0F;
    }
  }
  if (cut_requested && !distance_given) {
    // Cut scenes use the authored camera below; keep the near/far derivation
    // finite. The actor/room framing heuristics read cut-role bounds that can
    // be empty or infinite, which put inf into near_plane and NaN into the
    // projection (software ignored z, Vulkan clipped the whole frame).
    distance = 4.0F;
  }
  if (render_rooms && !interactive && !cut_requested && !distance_given && !has_look_at &&
      tag_filter.empty()) {
    // With level geometry a still frame frames the whole scene from outside
    // instead of standing inside a wall. Interactive play keeps the normal
    // third-person distance; scene-extent framing made the follow camera
    // kilometres away from the player.
    center_x = 0.5F * (accumulator.minimum[0] + accumulator.maximum[0]);
    center_y = 0.5F * (accumulator.minimum[1] + accumulator.maximum[1]);
    center_z = 0.5F * (accumulator.minimum[2] + accumulator.maximum[2]);
    const float extent = std::max({accumulator.maximum[0] - accumulator.minimum[0],
                                   accumulator.maximum[1] - accumulator.minimum[1],
                                   accumulator.maximum[2] - accumulator.minimum[2]});
    distance = std::max(distance, 1.6F * extent);
  }

  // Canonical camera: eye on a sphere around the target, Z up (the area is
  // Z-up after ``y_up_to_z_up``). The previous hand-rolled projection placed
  // the eye in a way that could not frame close geometry.
  double yaw_angle = has_yaw ? yaw_override : 0.6;
  if (eye_view) {
    // Stand where the actor stands and look where it faces.
    const auto& box = accumulator.actor_bounds[nearest];
    center_x = 0.5F * (box[0] + box[3]);
    center_y = 0.5F * (box[1] + box[4]);
    center_z = 0.5F * (box[2] + box[5]);
    const float actor_height = std::max(0.5F, box[4] - box[1]);
    center_z += 0.45F * actor_height;
    distance = 0.6F;
    const auto& target_actor = *creatures[std::min<std::size_t>(nearest, creatures.size() - 1)];
    if (!has_yaw) {
      yaw_angle = 2.0 * std::atan2(target_actor.orientation[2], target_actor.orientation[3]);
    }
  }
  const double pitch_angle = has_pitch ? pitch_override : (eye_view ? 0.0 : 0.35);
  // Interactive play uses a fixed third-person distance unless --distance was
  // given; the still-frame heuristics below were polluted by room bounds
  // (actor height/occluders) and pushed the walk camera tens of metres away.
  if (interactive && !distance_given) {
    distance = 4.0F;
  }
  const double aspect_ratio = static_cast<double>(render_width) / render_height;
  // The render space is Y-up: with ``up = +Y`` the actors stand upright and the
  // level reads correctly from above; ``up = +Z`` laid the characters on their
  // side. ``DAO_UP_Z=1`` is kept only to reproduce that.
  const std::array<double, 3> world_up = std::getenv("DAO_UP_Z") != nullptr
                                             ? std::array<double, 3>{0.0, 0.0, 1.0}
                                             : std::array<double, 3>{0.0, 1.0, 0.0};
  const std::array<double, 3> target{center_x, center_y, center_z};
  // Spherical camera around the target. The render space is Y-up, so yaw has to
  // sweep the X/Z plane and pitch lift Y: the old Z-up order made an arrow-key
  // turn swing the camera up and down (an ellipse) instead of walking around
  // the character. ``DAO_UP_Z`` keeps the old behaviour for comparison.
  const bool y_up = std::getenv("DAO_UP_Z") == nullptr;
  CameraFramingResult result;
  result.center_x = center_x;
  result.center_y = center_y;
  result.center_z = center_z;
  result.distance = distance;
  result.yaw_angle = yaw_angle;
  result.pitch_angle = pitch_angle;
  result.aspect_ratio = aspect_ratio;
  result.world_up = world_up;
  result.target = target;
  result.y_up = y_up;
  return result;
}

}  // namespace dao::viewer
