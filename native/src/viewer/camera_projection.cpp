#include "viewer/camera_projection.hpp"

namespace dao::viewer {

std::array<double, 3> camera_orbit_eye(bool y_up, const std::array<double, 3>& look_target,
                                       double look_yaw, double look_pitch, double look_distance) {
  const double horizontal = look_distance * std::cos(look_pitch);
  if (y_up) {
    return std::array<double, 3>{look_target[0] - horizontal * std::sin(look_yaw),
                                 look_target[1] + look_distance * std::sin(look_pitch),
                                 look_target[2] + horizontal * std::cos(look_yaw)};
  }
  return std::array<double, 3>{look_target[0] + horizontal * std::sin(look_yaw),
                               look_target[1] - horizontal * std::cos(look_yaw),
                               look_target[2] + look_distance * std::sin(look_pitch)};
}

Mat4 camera_build_projection(bool y_up, const std::array<double, 3>& look_target, double look_yaw,
                             double look_pitch, double look_distance,
                             const std::array<double, 3>& world_up, double aspect_ratio,
                             double auto_far) {
  const std::array<double, 3> eye_position =
      camera_orbit_eye(y_up, look_target, look_yaw, look_pitch, look_distance);
  const auto view_local = make_look_at(eye_position, look_target, world_up);
  const float near_local = std::max(0.05F, 0.01F * static_cast<float>(look_distance));
  const double far_plane =
      std::getenv("DAO_FAR") != nullptr ? std::stod(std::getenv("DAO_FAR")) : auto_far;
  return Mat4::multiply(make_perspective(0.9, aspect_ratio, near_local, far_plane), view_local);
}

Mat4 camera_build_view(const std::array<double, 3>& eye_position,
                       const std::array<double, 3>& look_target,
                       const std::array<double, 3>& world_up, double aspect_ratio,
                       double auto_far) {
  const auto view_local = make_look_at(eye_position, look_target, world_up);
  const float near_local = 0.05F;
  const double far_plane =
      std::getenv("DAO_FAR") != nullptr ? std::stod(std::getenv("DAO_FAR")) : auto_far;
  return Mat4::multiply(make_perspective(0.9, aspect_ratio, near_local, far_plane), view_local);
}

CameraProjectionResult setup_camera_projection(CameraProjectionState& state) {
  const auto& target = state.target;
  const auto& world_up = state.world_up;
  const auto& accumulator = state.accumulator;
  const bool cut_requested = state.cut_requested;
  const auto& cut_scene_data = state.cut_scene_data;
  const auto& cut_stage_data = state.cut_stage_data;
  const auto& cut_stage_placement = state.cut_stage_placement;
  const auto& conversation_turn_offset = state.conversation_turn_offset;
  auto& animated_actors = state.animated_actors;

  CameraProjectionResult result;
  result.eye =
      camera_orbit_eye(state.y_up, target, state.yaw_angle, state.pitch_angle, state.distance);
  result.render_eye = result.eye;
  result.render_target = target;
  result.render_fov = 0.9;
  if (cut_requested && state.cut_sample.has_value() && cut_scene_data.has_value()) {
    state.cut_sample = dao::world::sample_playback(
        *cut_scene_data, state.cut_time, state.cut_has_stage ? &*cut_stage_data : nullptr,
        cut_stage_placement, state.cut_ground_height, state.cut_actor_height,
        conversation_turn_offset);
    for (auto& actor_body : animated_actors) {
      if (actor_body == nullptr || actor_body->cut_actor_index < 0 ||
          static_cast<std::size_t>(actor_body->cut_actor_index) >=
              state.cut_sample->actors.size()) {
        continue;
      }
      const auto& actor_sample =
          state.cut_sample->actors[static_cast<std::size_t>(actor_body->cut_actor_index)];
      actor_body->world = Mat4::multiply(
          y_up_to_z_up(),
          dao::render::placement_matrix(actor_sample.position, actor_sample.orientation));
    }
  }
  if (state.cut_sample.has_value()) {
    const auto to_render = [](const std::array<double, 3>& value) {
      return std::array<double, 3>{value[0], value[2], -value[1]};
    };
    result.render_eye = to_render(state.cut_sample->camera_position);
    const auto forward = rotate_vector(state.cut_sample->camera_orientation, {0.0, 1.0, 0.0});
    result.render_target = to_render({state.cut_sample->camera_position[0] + forward[0] * 10.0,
                                      state.cut_sample->camera_position[1] + forward[1] * 10.0,
                                      state.cut_sample->camera_position[2] + forward[2] * 10.0});
    // Engine path: CutscenePlayer::GetCameraView returns FOV/aspect as the
    // vertical FOV degrees; CameraRig stores it in fieldOfViewDegrees and the
    // renderer passes it straight to PerspectiveFovRH (fovY, aspect).
    const double aspect = static_cast<double>(state.render_width) / state.render_height;
    const double fov = state.cut_sample->camera_fov > 0.0 ? state.cut_sample->camera_fov : 45.0;
    result.render_fov = std::clamp((fov / aspect) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
  }
  // Depth range from the scene itself. A fixed 20 km far plane against a
  // sub-metre near plane gives a ~50,000:1 ratio, and coplanar surfaces then
  // fight for pixels: that reads as lit textures flickering while you move.
  double scene_radius = 0.0;
  for (int corner = 0; corner < 8; ++corner) {
    const double corner_point[3] = {
        (corner & 1) != 0 ? accumulator.maximum[0] : accumulator.minimum[0],
        (corner & 2) != 0 ? accumulator.maximum[1] : accumulator.minimum[1],
        (corner & 4) != 0 ? accumulator.maximum[2] : accumulator.minimum[2]};
    const double dx = corner_point[0] - target[0];
    const double dy = corner_point[1] - target[1];
    const double dz = corner_point[2] - target[2];
    scene_radius = std::max(scene_radius, std::sqrt(dx * dx + dy * dy + dz * dz));
  }
  result.auto_far = std::clamp(scene_radius * 3.0, 200.0, 20000.0);
  if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
    std::cerr << "camera eye " << result.eye[0] << ' ' << result.eye[1] << ' ' << result.eye[2]
              << " target " << target[0] << ' ' << target[1] << ' ' << target[2] << " distance "
              << state.distance << std::endl;
    std::cerr << "scene aabb " << accumulator.minimum[0] << ' ' << accumulator.minimum[1] << ' '
              << accumulator.minimum[2] << " .. " << accumulator.maximum[0] << ' '
              << accumulator.maximum[1] << ' ' << accumulator.maximum[2] << std::endl;
  }
  const auto view = make_look_at(result.render_eye, result.render_target, world_up);
  result.near_plane = std::max(0.05F, 0.01F * static_cast<float>(state.distance));
  // The rasteriser transforms points as ``M * p`` (see ``project``: it reads
  // ``m[3]/m[7]/m[11]/m[15]`` for ``w``), so the combined matrix is the
  // column-vector product ``projection * view`` — with ``view * projection``
  // the clip ``w`` came straight from the perspective row and every triangle
  // behind the camera plane was discarded.
  result.far_plane =
      std::getenv("DAO_FAR") != nullptr ? std::stod(std::getenv("DAO_FAR")) : result.auto_far;
  result.projection =
      Mat4::multiply(make_perspective(result.render_fov,
                                      static_cast<double>(state.render_width) / state.render_height,
                                      result.near_plane, result.far_plane),
                     view);

  if (std::getenv("DAO_PROBE") != nullptr && !accumulator.vertices.empty()) {
    const auto& v = accumulator.vertices.front();
    const auto& m = result.projection;
    const float x = m.m[0] * v.px + m.m[4] * v.py + m.m[8] * v.pz + m.m[12];
    const float y = m.m[1] * v.px + m.m[5] * v.py + m.m[9] * v.pz + m.m[13];
    const float z = m.m[2] * v.px + m.m[6] * v.py + m.m[10] * v.pz + m.m[14];
    const float w = m.m[3] * v.px + m.m[7] * v.py + m.m[11] * v.pz + m.m[15];
    std::cerr << "probe vertex " << v.px << ' ' << v.py << ' ' << v.pz << " -> " << x << ' ' << y
              << ' ' << z << ' ' << w << std::endl;
  }
  return result;
}

}  // namespace dao::viewer
