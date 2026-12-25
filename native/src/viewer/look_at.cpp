// look_at viewer module implementation.
#include "viewer/look_at.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
[[nodiscard]] LaQuat la_conjugate(const LaQuat& q) { return {-q[0], -q[1], -q[2], q[3]}; }

[[nodiscard]] LaQuat la_normalize(const LaQuat& q) {
  const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (length <= 1e-18) {
    return {0.0, 0.0, 0.0, 1.0};
  }
  return {q[0] / length, q[1] / length, q[2] / length, q[3] / length};
}

[[nodiscard]] LaQuat la_from_axis_angle(const LaVec& axis, double angle) {
  const double half = angle * 0.5;
  const double sine = std::sin(half);
  return {axis[0] * sine, axis[1] * sine, axis[2] * sine, std::cos(half)};
}

/// Quaternion::FromYawPitchRoll: Rz(yaw) * Rx(pitch) * Ry(roll), degrees.
[[nodiscard]] LaQuat la_from_yaw_pitch_roll(double yaw, double pitch, double roll) {
  const LaQuat z = la_from_axis_angle({0.0, 0.0, 1.0}, yaw * kLookAtDegToRad);
  const LaQuat x = la_from_axis_angle({1.0, 0.0, 0.0}, pitch * kLookAtDegToRad);
  const LaQuat y = la_from_axis_angle({0.0, 1.0, 0.0}, roll * kLookAtDegToRad);
  return quat_mul_xyzw(quat_mul_xyzw(z, x), y);
}

/// Convert a row-major 3x4 pose's rotation block to the engine quaternion
/// convention (x, y, z, w). Used for the crust-hook eye orientation.
[[nodiscard]] LaQuat la_quat_from_pose(const double* pose) {
  const double m00 = pose[0], m01 = pose[1], m02 = pose[2];
  const double m10 = pose[3], m11 = pose[4], m12 = pose[5];
  const double m20 = pose[6], m21 = pose[7], m22 = pose[8];
  const double trace = m00 + m11 + m22;
  LaQuat q{0.0, 0.0, 0.0, 1.0};
  if (trace > 0.0) {
    const double s = std::sqrt(trace + 1.0) * 2.0;
    q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25 * s};
  } else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
    q = {0.25 * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
  } else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
    q = {(m01 + m10) / s, 0.25 * s, (m12 + m21) / s, (m02 - m20) / s};
  } else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
    q = {(m02 + m20) / s, (m12 + m21) / s, 0.25 * s, (m10 - m01) / s};
  }
  return la_normalize(q);
}

[[nodiscard]] LaVec la_get_y_axis(const LaQuat& q) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  return {(x * y - w * z) * 2.0, 1.0 - (x * x + z * z) * 2.0, (z * y + x * w) * 2.0};
}

[[nodiscard]] double la_yaw(const LaQuat& q) {
  const LaVec forward = la_get_y_axis(q);
  return std::atan2(-forward[0], forward[1]) * (180.0 / 3.14159);
}

[[nodiscard]] double la_pitch(const LaQuat& q) {
  const LaVec forward = la_get_y_axis(q);
  return std::atan2(forward[2], std::sqrt(forward[0] * forward[0] + forward[1] * forward[1])) *
         (180.0 / 3.14159);
}

[[nodiscard]] double la_dot4(const LaQuat& a, const LaQuat& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
}

[[nodiscard]] LaVec la_cross(const LaVec& a, const LaVec& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

[[nodiscard]] LaVec la_normalized_vec(const LaVec& v) {
  const double length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (length <= 1e-18) {
    return {0.0, 1.0, 0.0};
  }
  return {v[0] / length, v[1] / length, v[2] / length};
}

[[nodiscard]] double la_turn_limit(const LookAtPartConfig& config, const LaVec& axis) {
  const double blend = std::fabs(axis[2]);
  return (1.0 - blend) * config.max_allowed_pitch + config.max_allowed_yaw * blend;
}

[[nodiscard]] std::optional<LaGdaTable> la_read_gda(const ResourceManager& manager,
                                                   const std::string& name) {
  const auto resolution = manager.resolve(name);
  if (resolution.missing() ||
      (resolution.winner->version && *resolution.winner->version == "V2.2")) {
    return std::nullopt;
  }
  std::vector<std::byte> bytes;
  try {
    bytes = dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                             resolution.winner->name);
  } catch (const std::exception&) {
    return std::nullopt;
  }
  dao::gff4::GFF4File document;
  try {
    document = dao::gff4::parse_gff4(bytes, resolution.winner->name, 1'000'000);
  } catch (const std::exception&) {
    return std::nullopt;
  }
  if (!document.top_level) {
    return std::nullopt;
  }
  const auto* columns_field = document.top_level->get(10002);
  const auto* rows_field = document.top_level->get(10003);
  if (columns_field == nullptr || rows_field == nullptr) {
    return std::nullopt;
  }
  LaGdaTable table;
  for (const auto& column_value : columns_field->value.list) {
    if (column_value.kind != dao::gff4::ValueKind::struct_value || !column_value.structure) {
      return std::nullopt;
    }
    const auto* label = column_value.structure->get(10001);
    if (label == nullptr) {
      return std::nullopt;
    }
    table.columns.push_back(static_cast<std::uint32_t>(label->value.integer));
  }
  for (const auto& row_value : rows_field->value.list) {
    if (row_value.kind != dao::gff4::ValueKind::struct_value || !row_value.structure) {
      return std::nullopt;
    }
    table.rows.push_back(row_value.structure);
  }
  return table;
}

[[nodiscard]] const dao::gff4::FieldValue4* la_gda_cell(const LaGdaTable& table,
                                                        const std::shared_ptr<dao::gff4::Struct4>& row,
                                                        std::uint32_t column_hash) {
  for (std::size_t column = 0; column < table.columns.size(); ++column) {
    if (table.columns[column] == column_hash) {
      return row->get(10005 + static_cast<std::uint32_t>(column));
    }
  }
  return nullptr;
}

[[nodiscard]] double la_gda_number(const LaGdaTable& table,
                                   const std::shared_ptr<dao::gff4::Struct4>& row,
                                   std::uint32_t column_hash, double fallback) {
  const auto* cell = la_gda_cell(table, row, column_hash);
  if (cell == nullptr) {
    return fallback;
  }
  if (cell->value.kind == dao::gff4::ValueKind::integer) {
    return static_cast<double>(cell->value.integer);
  }
  if (cell->value.kind == dao::gff4::ValueKind::number) {
    return cell->value.number;
  }
  return fallback;
}

[[nodiscard]] bool la_read_payload_non_v22(const ResourceManager& manager,
                                           const std::string& name,
                                           std::vector<std::byte>& bytes) {
  const auto resolution = manager.resolve(name);
  for (const auto& candidate : resolution.candidates) {
    if (candidate.version && *candidate.version == "V2.2") {
      continue;  // protected addin payload stays opaque
    }
    try {
      bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                               candidate.name);
      return true;
    } catch (const std::exception&) {
    }
  }
  return false;
}

[[nodiscard]] std::optional<dao::world::Animation> la_load_look_at_clip(
    const ResourceManager& manager, const std::string& resource) {
  std::vector<std::byte> bytes;
  if (!la_read_payload_non_v22(manager, resource, bytes)) {
    return std::nullopt;
  }
  try {
    return dao::world::parse_ani(bytes, resource);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

[[nodiscard]] std::optional<LookAtResources> load_look_at_resources(
    const ResourceManager& manager) {
  const auto look_at = la_read_gda(manager, "look_at.gda");
  const auto anim_base = la_read_gda(manager, "anim_base.gda");
  if (!look_at || !anim_base) {
    return std::nullopt;
  }
  // The appearance overlay tree named by apr_base 0x4375dac6 for humanoids is
  // humanoid_overlay.anb; its base V2.0 copy supplies the real LookAt clips
  // (headmid/high/low, eyemid/high/low). The V2.2 addin candidate is skipped.
  std::vector<std::byte> overlay_bytes;
  if (!la_read_payload_non_v22(manager, "humanoid_overlay.anb", overlay_bytes)) {
    return std::nullopt;
  }
  dao::world::CubTree overlay_tree;
  try {
    overlay_tree = dao::world::parse_cub(overlay_bytes, "humanoid_overlay.anb");
  } catch (const std::exception&) {
    return std::nullopt;
  }
  std::map<std::string, std::string> overlay_clips;
  for (const auto& node : overlay_tree.nodes) {
    overlay_clips[lower_text(node.name)] = node.clip;
  }
  std::map<int, std::string> anim_names;
  for (const auto& row : anim_base->rows) {
    const auto* id_cell = row->get(10005);
    if (id_cell == nullptr) {
      continue;
    }
    const auto* name_cell = la_gda_cell(*anim_base, row, 0x7a398af9u);
    if (name_cell == nullptr || name_cell->value.kind != dao::gff4::ValueKind::text) {
      continue;
    }
    std::string anim_name = name_cell->value.text;
    const auto nul = anim_name.find('\0');
    if (nul != std::string::npos) {
      anim_name.resize(nul);
    }
    anim_names[static_cast<int>(id_cell->value.integer)] = std::move(anim_name);
  }
  LookAtResources resources;
  for (std::size_t part_index = 0; part_index < 3; ++part_index) {
    const std::shared_ptr<dao::gff4::Struct4> row =
        part_index < look_at->rows.size() ? look_at->rows[part_index] : nullptr;
    if (!row) {
      return std::nullopt;
    }
    auto& part = resources.parts[part_index];
    part.centre_row = static_cast<int>(la_gda_number(*look_at, row, 0xe7e6a1acu));
    part.up_row = static_cast<int>(la_gda_number(*look_at, row, 0xbdcc8db6u));
    part.down_row = static_cast<int>(la_gda_number(*look_at, row, 0x351a7c8u));
    part.min_speed = la_gda_number(*look_at, row, 0xdb26d384u) * kLookAtDegToRad;
    part.max_speed = la_gda_number(*look_at, row, 0xb5a85aeu) * kLookAtDegToRad;
    part.max_allowed_yaw = la_gda_number(*look_at, row, 0x7e06fd39u) * kLookAtDegToRad;
    part.max_allowed_pitch = la_gda_number(*look_at, row, 0xdd4f889au) * kLookAtDegToRad;
    part.min_anim_yaw = la_gda_number(*look_at, row, 0x926b199eu) * kLookAtDegToRad;
    part.max_anim_yaw = la_gda_number(*look_at, row, 0xa4877bfu) * kLookAtDegToRad;
    part.min_anim_pitch = la_gda_number(*look_at, row, 0xdaf76ae3u) * kLookAtDegToRad;
    part.max_anim_pitch = la_gda_number(*look_at, row, 0xc04d2885u) * kLookAtDegToRad;
    const double slow_degrees = la_gda_number(*look_at, row, 0xd7c2bef0u) * kLookAtDegToRad;
    const double fast_degrees = la_gda_number(*look_at, row, 0x2f08bee7u) * kLookAtDegToRad;
    part.slow_cos = std::cos(slow_degrees * 0.5);
    part.fast_cos = std::cos(fast_degrees * 0.5);
    part.max_allowed_yaw =
        std::min(std::max(part.max_allowed_yaw, 0.0), part.max_anim_yaw);
    part.max_allowed_yaw =
        std::min(std::max(part.max_allowed_yaw, 0.0), -part.min_anim_yaw);
    part.max_allowed_pitch =
        std::min(std::max(part.max_allowed_pitch, 0.0), part.max_anim_pitch);
    part.max_allowed_pitch =
        std::min(std::max(part.max_allowed_pitch, 0.0), -part.min_anim_pitch);

    const auto load_for_row = [&](int anim_id, std::optional<dao::world::Animation>& dest) {
      const auto found = anim_names.find(anim_id);
      if (found == anim_names.end() || found->second.empty()) {
        return false;
      }
      const auto clip_it = overlay_clips.find(lower_text(found->second));
      if (clip_it == overlay_clips.end() || clip_it->second.empty()) {
        return false;
      }
      dest = la_load_look_at_clip(manager, clip_it->second);
      return dest.has_value();
    };
    const bool centre_ok = load_for_row(part.centre_row, part.centre_clip);
    load_for_row(part.up_row, part.up_clip);
    load_for_row(part.down_row, part.down_clip);
    part.has_clips = centre_ok;
    const double centre_length =
        centre_ok && part.centre_clip
            ? part.centre_clip->length
            : (part.up_clip ? part.up_clip->length
                            : (part.down_clip ? part.down_clip->length : 0.0));
    part.sweep_length = centre_ok ? centre_length - (1.0 / 30.0) : 0.0;
  }
  resources.loaded = true;
  return resources;
}

void la_set_speed_multiplier(LookAtState& look_at, const LookAtResources& resources,
                             double multiplier) {
  look_at.turn_speed_multiplier = multiplier;
  for (int part_index = 0; part_index < 3; ++part_index) {
    const auto& config = resources.parts[part_index];
    auto& part = look_at.parts[part_index];
    part.min_speed = config.min_speed * multiplier;
    part.max_speed = config.max_speed * multiplier;
    part.speed = -1.0;
  }
}

void la_update_part(LookAtPartState& part, const LookAtPartConfig& config, const LaQuat& target,
                    double dt, bool force) {
  if (!config.has_clips || (!part.min_speed && !part.max_speed)) {
    part.rotation = {0.0, 0.0, 0.0, 1.0};
    return;
  }
  LaQuat q = target;
  // PartLookAtController::Update: clamp the target to the part limits.
  const LaVec input_direction = la_normalized_vec(la_get_y_axis(q));
  const LaVec identity_direction{0.0, 1.0, 0.0};
  LaVec limit_axis = la_cross(identity_direction, input_direction);
  const double cross_length =
      std::sqrt(limit_axis[0] * limit_axis[0] + limit_axis[1] * limit_axis[1] +
                limit_axis[2] * limit_axis[2]);
  if (cross_length > 1e-12) {
    limit_axis = {limit_axis[0] / cross_length, limit_axis[1] / cross_length,
                  limit_axis[2] / cross_length};
    const double limit = la_turn_limit(config, limit_axis);
    if (std::fabs(q[3]) < std::cos(limit * 0.5)) {
      const LaQuat limited = la_from_axis_angle(limit_axis, limit);
      q = la_from_yaw_pitch_roll(la_yaw(limited), la_pitch(limited), 0.0);
    }
  }
  const double dot = std::fabs(la_dot4(part.rotation, q));
  const double denominator = config.slow_cos - config.fast_cos;
  double fraction =
      denominator != 0.0 ? 1.0 - (dot - config.fast_cos) / denominator : 1.0;
  fraction = std::clamp(fraction, 0.0, 1.0);
  double new_speed = (part.max_speed - part.min_speed) * fraction + part.min_speed;
  if (part.speed > new_speed) {
    new_speed = part.speed;
  }
  part.speed = new_speed;
  const double angle = new_speed * dt;
  constexpr double kHalfPi = 1.5707963267948966;
  if (angle > kHalfPi || std::cos(angle * 0.5) <= dot) {
    part.rotation = q;
    part.speed = -1.0;
  } else {
    const LaVec rotation_axis = la_get_y_axis(part.rotation);
    const LaVec target_axis = la_get_y_axis(q);
    LaVec step_axis = la_cross(rotation_axis, target_axis);
    step_axis = la_normalized_vec(step_axis);
    const LaQuat step = la_from_axis_angle(step_axis, angle);
    part.rotation = la_normalize(quat_mul_xyzw(step, part.rotation));
  }
  // Clamp the animated yaw/pitch (radians in the engine) to the clip range.
  double yaw = la_yaw(part.rotation) * kLookAtDegToRad;
  double pitch = la_pitch(part.rotation) * kLookAtDegToRad;
  yaw = std::min(std::max(yaw, config.min_anim_yaw), config.max_anim_yaw);
  pitch = std::min(std::max(pitch, config.min_anim_pitch), config.max_anim_pitch);
  part.rotation = la_from_yaw_pitch_roll(yaw / kLookAtDegToRad, pitch / kLookAtDegToRad, 0.0);
  double up = 0.0;
  double centre = 1.0;
  double down = 0.0;
  if (pitch > 0.0) {
    up = config.max_anim_pitch != 0.0 ? pitch / config.max_anim_pitch : 0.0;
    centre = 1.0 - up;
  } else {
    down = config.min_anim_pitch != 0.0 ? pitch / config.min_anim_pitch : 0.0;
    centre = 1.0 - down;
  }
  const double yaw_span = config.max_anim_yaw - config.min_anim_yaw;
  const double time =
      config.sweep_length * (yaw_span != 0.0 ? (yaw - config.min_anim_yaw) / yaw_span : 0.0) +
      (1.0 / 30.0);
  if (force || std::fabs(part.last_centre - centre) >= 0.0001 ||
      std::fabs(part.last_up - up) >= 0.0001 || std::fabs(part.last_down - down) >= 0.0001 ||
      std::fabs(part.last_time - time) >= 0.0001) {
    part.centre = centre;
    part.up = up;
    part.down = down;
    part.time = time;
    part.last_centre = centre;
    part.last_up = up;
    part.last_down = down;
    part.last_time = time;
  }
}

void la_recompute_target(LookAtState& look_at) {
  if (look_at.state == 1) {
    if (look_at.has_target) {
      LaVec dir{look_at.target_position[0] - look_at.eye_position[0],
                look_at.target_position[1] - look_at.eye_position[1],
                look_at.target_position[2] - look_at.eye_position[2]};
      const double length =
          std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
      if (length > 1e-18) {
        dir = {dir[0] / length, dir[1] / length, dir[2] / length};
      }
      const double yaw = std::atan2(-dir[0], dir[1]) * (180.0 / 3.14159);
      const double pitch =
          std::atan2(dir[2], std::sqrt(dir[0] * dir[0] + dir[1] * dir[1])) *
          (180.0 / 3.14159);
      const LaQuat world = la_from_yaw_pitch_roll(yaw, pitch, 0.0);
      LaQuat rotation = la_normalize(
          quat_mul_xyzw(la_conjugate(look_at.eye_orientation), world));
      const double clamped_yaw = std::min(std::max(la_yaw(rotation), -90.0), 90.0);
      const double clamped_pitch =
          std::min(std::max(la_pitch(rotation), -90.0), 90.0);
      rotation = la_from_yaw_pitch_roll(clamped_yaw, clamped_pitch, 0.0);
      look_at.target_rotation = rotation;
    } else {
      look_at.target_rotation = look_at.neutral_offset;
    }
  } else {
    look_at.target_rotation = {0.0, 0.0, 0.0, 1.0};
  }
  look_at.dirty = false;
}

void la_apply(LookAtState& look_at, const LookAtResources& resources, double dt, bool force) {
  if (look_at.state == 0) {
    return;
  }
  if (look_at.dirty) {
    la_recompute_target(look_at);
  }
  LaQuat q = look_at.target_rotation;
  const auto apply_part = [&](int part_index, bool follow) {
    auto& part = look_at.parts[part_index];
    const auto& config = resources.parts[part_index];
    if (follow) {
      la_update_part(part, config, q, dt, force);
      q = quat_mul_xyzw(q, la_conjugate(part.rotation));
    } else {
      if (!(std::fabs(part.rotation[3]) < 0.9999)) {
        return;
      }
      la_update_part(part, config, {0.0, 0.0, 0.0, 1.0}, dt, force);
      q = quat_mul_xyzw(q, la_conjugate(part.rotation));
    }
  };
  apply_part(2, false);  // body followBody = 0
  apply_part(1, true);   // head followHead = 1
  apply_part(0, true);   // eyes followEyes = 1
  if (look_at.state == 2 && std::fabs(q[0]) < 0.0001 && std::fabs(q[1]) < 0.0001 &&
      std::fabs(q[2]) < 0.0001 && q[3] > 0.9999 && q[3] < 1.0001) {
    look_at.state = 0;
  }
}

void la_start_parts(LookAtState& look_at, const LookAtResources& resources) {
  if (look_at.parts_initialized || !resources.loaded) {
    return;
  }
  look_at.parts_initialized = true;
  for (int part_index = 0; part_index < 3; ++part_index) {
    auto& part = look_at.parts[part_index];
    const auto& config = resources.parts[part_index];
    part.min_speed = config.min_speed;
    part.max_speed = config.max_speed;
    part.speed = -1.0;
    part.rotation = {0.0, 0.0, 0.0, 1.0};
    if (config.has_clips) {
      la_update_part(part, config, part.rotation, 0.0, true);
    }
  }
}

void la_enable(LookAtState& look_at, const LookAtResources& resources) {
  if (look_at.state != 1) {
    look_at.state = 1;
    look_at.dirty = true;
    la_apply(look_at, resources, 0.0, false);
    for (auto& part : look_at.parts) {
      part.speed = -1.0;
    }
  }
}

/// Engine Actor::RealignOrientation (0x007D0B20).  Uses the already-computed
/// model-space eye hook orientation and the current LookAt head controller
/// rotation; `time` is the player clock (forced realigns are sticky).
void la_realign_orientation(LookAtState& look_at, const LaQuat& hook_model_rotation,
                            double time) {
  static const LaQuat s_model_eye_rotation =
      la_from_yaw_pitch_roll(-180.0, 0.0, -90.0);
  bool realign_now = false;
  if (look_at.realign_forced) {
    realign_now = true;
    look_at.next_realign_time += 1.0;
  }
  (void)realign_now;
  (void)time;
  if (!look_at.realign_wanted || !look_at.parts_initialized) {
    return;
  }
  // GetModelEyePlacement: hookWorldRotation * s_modelEyeRotation *
  // conjugate(headController.rotation), expressed in model space (the object
  // orientation cancels against conjugate(eyeRotation) in the engine).
  LaQuat offset = la_normalize(quat_mul_xyzw(
      quat_mul_xyzw(hook_model_rotation, s_model_eye_rotation),
      la_conjugate(look_at.parts[1].rotation)));
  bool accept = true;
  if (!look_at.realign_skips_tolerance && !look_at.realigned) {
    const double d = std::fabs(la_dot4(offset, look_at.eye_offset_rotation));
    const double half = 10.0 * 0.017453279346227646 * 0.5;
    if (std::cos(half) < d) {
      accept = false;
    }
  }
  look_at.realigned = accept;
  if (accept) {
    look_at.eye_offset_rotation = offset;
  }
}

void la_set_eye_and_target(LookAtState& look_at, const LaTarget& target) {
  look_at.eye_position = target.eye_position;
  look_at.eye_orientation = target.eye_orientation;
  look_at.has_target = target.has_target;
  if (target.has_target) {
    look_at.target_position = target.target_position;
  }
  look_at.dirty = true;
}

void la_walk_crust_hooks(const dao::gff4::Struct4& node, const std::string& parent_name,
                         int wanted_hook, std::optional<CrustHookTransform>& result) {
  if (result.has_value()) {
    return;
  }
  const auto* name_field = node.get(6000);
  const auto* hook_field = node.get(6235);
  std::string node_name = parent_name;
  const bool is_hook = hook_field != nullptr;
  if (name_field != nullptr && name_field->value.kind == dao::gff4::ValueKind::text) {
    std::string text = name_field->value.text;
    const auto nul = text.find('\0');
    if (nul != std::string::npos) {
      text.resize(nul);
    }
    if (!is_hook) {
      node_name = text;
    }
  }
  if (is_hook && hook_field->value.kind == dao::gff4::ValueKind::integer &&
      static_cast<int>(hook_field->value.integer) == wanted_hook) {
    // crst hook local transform: label 6047 translation, label 6048 rotation
    // (quaternionf x,y,z,w).  Search the hook subtree for both vectors.
    const auto find_vector = [](const dao::gff4::Struct4& current,
                                const auto& self, int label,
                                std::vector<double>& out) -> bool {
      const auto* field = current.get(label);
      if (field != nullptr && field->value.kind == dao::gff4::ValueKind::numbers &&
          !field->value.numbers.empty()) {
        out = field->value.numbers;
        return true;
      }
      for (const auto& child : current.fields) {
        const auto& value = child.value;
        if (value.kind == dao::gff4::ValueKind::struct_value && value.structure &&
            self(*value.structure, self, label, out)) {
          return true;
        }
        if (value.kind == dao::gff4::ValueKind::list) {
          for (const auto& item : value.list) {
            if (item.kind == dao::gff4::ValueKind::struct_value && item.structure &&
                self(*item.structure, self, label, out)) {
              return true;
            }
          }
        }
      }
      return false;
    };
    std::vector<double> translation;
    if (find_vector(node, find_vector, 6047, translation) && translation.size() >= 3) {
      std::array<double, 3> values{0.0, 0.0, 0.0};
      for (int i = 0; i < 3; ++i) {
        values[static_cast<std::size_t>(i)] = translation[static_cast<std::size_t>(i)];
      }
      LaQuat rotation{0.0, 0.0, 0.0, 1.0};
      std::vector<double> rotation_values;
      if (find_vector(node, find_vector, 6048, rotation_values) &&
          rotation_values.size() >= 4) {
        rotation = la_normalize({rotation_values[0], rotation_values[1],
                                 rotation_values[2], rotation_values[3]});
      }
      result = CrustHookTransform{parent_name, values, rotation};
      return;
    }
  }
  for (const auto& field : node.fields) {
    const auto& value = field.value;
    if (value.kind == dao::gff4::ValueKind::struct_value && value.structure) {
      la_walk_crust_hooks(*value.structure, node_name, wanted_hook, result);
    } else if (value.kind == dao::gff4::ValueKind::list) {
      for (const auto& item : value.list) {
        if (item.kind == dao::gff4::ValueKind::struct_value && item.structure) {
          la_walk_crust_hooks(*item.structure, node_name, wanted_hook, result);
        }
      }
    }
  }
}

[[nodiscard]] std::optional<CrustHookTransform> find_crust_hook(
    std::span<const std::byte> hierarchy_bytes, int hook_id) {
  dao::gff4::GFF4File document;
  try {
    document = dao::gff4::parse_gff4(hierarchy_bytes, "mmh", 1'000'000);
  } catch (const std::exception&) {
    return std::nullopt;
  }
  if (!document.top_level) {
    return std::nullopt;
  }
  std::optional<CrustHookTransform> result;
  la_walk_crust_hooks(*document.top_level, std::string(), hook_id, result);
  return result;
}

}  // namespace dao::viewer
