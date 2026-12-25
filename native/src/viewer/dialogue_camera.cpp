#include "viewer/dialogue_camera.hpp"

namespace dao::viewer {

std::array<double, 7> compute_dialogue_camera_pose(const DialogueCameraState& state) {
  const Dialogue& dialogue = *state.dialogue;
  const auto& creatures = *state.creatures;
  const auto& animated_actors = *state.animated_actors;
  const double player_x = state.player_x;
  const double player_y = state.player_y;
  const double player_z = state.player_z;
  const double player_yaw = state.player_yaw;
  const double fallback_fov = 40.0;
  std::array<double, 3> player_pos{player_x, player_y, player_z};
  if (!dialogue.active()) {
    return {player_pos[0] - std::sin(player_yaw) * 3.0,
            player_pos[1] - std::cos(player_yaw) * 3.0,
            player_pos[2] + 1.75,
            player_pos[0],
            player_pos[1],
            player_pos[2] + 1.5,
            fallback_fov};
  }
  const std::size_t node = dialogue.session->node();
  std::array<double, 3> obj_pos = player_pos;
  std::array<double, 3> dialog_forward{-std::sin(player_yaw), std::cos(player_yaw), 0.0};
  std::string speaker = "player";
  if (node < dialogue.file.lines.size()) {
    speaker = lower_text(dialogue.file.lines[node].speaker);
    if (speaker.empty() || speaker == "owner") {
      speaker = lower_text(dialogue.owner_tag);
    }
  }
  if (speaker != "player") {
    for (const auto* object : creatures) {
      if (lower_text(object->tag.value_or("")) != speaker) {
        continue;
      }
      obj_pos = object->position;
      const auto& q = object->orientation;
      dialog_forward = {2.0 * (q[0] * q[1] - q[3] * q[2]), 1.0 - 2.0 * (q[0] * q[0] + q[2] * q[2]),
                        2.0 * (q[2] * q[1] + q[0] * q[3])};
      const double length =
          std::sqrt(dialog_forward[0] * dialog_forward[0] + dialog_forward[1] * dialog_forward[1] +
                    dialog_forward[2] * dialog_forward[2]);
      if (length > 1.0e-6) {
        dialog_forward[0] /= length;
        dialog_forward[1] /= length;
        dialog_forward[2] /= length;
      } else {
        dialog_forward = {0.0, 1.0, 0.0};
      }
      break;
    }
  }
  // Creature::EyesLocal: use the skeleton eye hook/model space eye when
  // available, otherwise the engine default height (1.75).
  std::array<double, 3> dialog_eye = {obj_pos[0], obj_pos[1], obj_pos[2] + 1.75};
  for (auto& body : animated_actors) {
    if (!body || lower_text(body->source_tag) != speaker) {
      continue;
    }
    std::optional<std::array<float, 3>> eye_model;
    if (body->has_eye_node) {
      eye_model = {static_cast<float>(body->eye_local[0]), static_cast<float>(body->eye_local[1]),
                   static_cast<float>(body->eye_local[2])};
    } else if (body->skeleton != nullptr &&
               body->cut_node_worlds.size() == body->skeleton->nodes.size()) {
      // Ambient bodies have no LookAt eye hook, but their posed skeleton
      // still carries the head/eye nodes; use the same eye attachment
      // nodes CCObject::GetModelEyePlacement resolves (hook order).
      static constexpr const char* kEyeNodes[] = {"eyelookat", "eyelookatbase", "headbase", "head"};
      for (const char* wanted : kEyeNodes) {
        for (std::size_t node_index = 0; node_index < body->skeleton->nodes.size(); ++node_index) {
          if (lower_text(body->skeleton->nodes[node_index].name) != wanted) {
            continue;
          }
          const auto& node_pose = body->cut_node_worlds[node_index];
          eye_model = {node_pose.m[12], node_pose.m[13], node_pose.m[14]};
          break;
        }
        if (eye_model.has_value()) {
          break;
        }
      }
    }
    if (eye_model.has_value()) {
      const std::array<float, 3> eye_render = transform_point(body->home_world, *eye_model);
      const std::array<double, 3> eye_area{eye_render[0], -eye_render[2], eye_render[1]};
      if (eye_area[2] > obj_pos[2] + 0.5 && eye_area[2] < obj_pos[2] + 2.6) {
        dialog_eye = eye_area;
      }
    }
    break;
  }
  const std::array<double, 3> eye_vec{dialog_eye[0] - obj_pos[0], dialog_eye[1] - obj_pos[1],
                                      dialog_eye[2] - obj_pos[2]};
  std::array<double, 3> offset{dialog_forward[0] * 0.9, dialog_forward[1] * 0.9, 0.0};
  // GetCameraPartner returns the controlled hero/creature (the player body
  // in walk mode). Stage the camera toward the partner from the speaker's
  // eye; a zero vector falls back to the speaker facing vector.
  double dx = player_x - obj_pos[0] - eye_vec[0];
  double dy = player_y - obj_pos[1] - eye_vec[1];
  double length = std::hypot(dx, dy);
  if (length > 1.0e-6) {
    offset = {dx / length * 0.9, dy / length * 0.9, 0.0};
  }
  constexpr double c15 = 0.9659258262890683;
  constexpr double s15 = 0.2588190451025207;
  const std::array<double, 3> planar{offset[0] * c15 - offset[1] * s15,
                                     offset[0] * s15 + offset[1] * c15, offset[2]};
  const std::array<double, 3> base{obj_pos[0] + eye_vec[0], obj_pos[1] + eye_vec[1],
                                   obj_pos[2] + eye_vec[2]};
  const std::array<double, 3> camera{base[0] + planar[0], base[1] + planar[1], base[2] + planar[2]};
  std::array<double, 3> look{eye_vec[0], eye_vec[1], eye_vec[2] - 0.06};
  look[0] += planar[0] * 0.00060915947 + planar[1] * 0.034899496;
  look[1] += planar[1] * 0.00060915947 - planar[0] * 0.034899496;
  const std::array<double, 3> dialog_target{obj_pos[0] + look[0], obj_pos[1] + look[1],
                                            obj_pos[2] + look[2]};
  if (std::getenv("DAO_DLG_CAM_DEBUG") != nullptr) {
    std::fprintf(stderr,
                 "dialog cam speaker='%s' obj=(%.2f,%.2f,%.2f) fwd=(%.2f,%.2f,%.2f) "
                 "player=(%.2f,%.2f,%.2f) eye=(%.2f,%.2f,%.2f) cam=(%.2f,%.2f,%.2f) "
                 "target=(%.2f,%.2f,%.2f)\n",
                 speaker.c_str(), obj_pos[0], obj_pos[1], obj_pos[2], dialog_forward[0],
                 dialog_forward[1], dialog_forward[2], player_x, player_y, player_z, dialog_eye[0],
                 dialog_eye[1], dialog_eye[2], camera[0], camera[1], camera[2], dialog_target[0],
                 dialog_target[1], dialog_target[2]);
  }
  return {camera[0],        camera[1],        camera[2],   dialog_target[0],
          dialog_target[1], dialog_target[2], fallback_fov};
}

}  // namespace dao::viewer
