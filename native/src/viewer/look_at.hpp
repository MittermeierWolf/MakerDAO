#pragma once
// look_at viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
using LaQuat = std::array<double, 4>;
using LaVec = std::array<double, 3>;

// ---------------------------------------------------------------------------
// Engine LookAt (head tracking), DAODecomp addresses:
//   PartConfig::Load 0x007F5C40 (look_at.gda row 0 Eyes / 1 Head / 2 Body)
//   PartLookAtController::Update 0x007F53E0, NormalizedToClipTime 0x007F53C0
//   LookAt::StartPartClips 0x006C9EF0, Apply 0x006CA990, RecomputeTargetRotation
//   0x006CA250, ApplyPart 0x006CA150, Enable 0x006CAB00.
// The humanoid overlay tree (apr_base 0x4375dac6 -> humanoid_overlay.anb; read
// the base V2.0 candidate, never the opaque V2.2 addin copy) supplies
// lookcenter/lookup/lookdown -> mh_o.headmid/high/low.ani (head/neck bones)
// and lookeyescenter/up/down -> mh_o.eyemid/high/low.ani (eye bones).
// Look body* has no clip in this overlay.
// ---------------------------------------------------------------------------
inline constexpr double kLookAtDegToRad = 3.14159 / 180.0;

struct LookAtPartConfig {
  int centre_row = 0;
  int up_row = 0;
  int down_row = 0;
  double min_speed = 0.0;
  double max_speed = 0.0;
  double slow_cos = 1.0;
  double fast_cos = 1.0;
  double max_allowed_yaw = 0.0;
  double max_allowed_pitch = 0.0;
  double min_anim_yaw = 0.0;
  double max_anim_yaw = 0.0;
  double min_anim_pitch = 0.0;
  double max_anim_pitch = 0.0;
  double sweep_length = 0.0;
  bool has_clips = false;
  std::optional<dao::world::Animation> centre_clip;
  std::optional<dao::world::Animation> up_clip;
  std::optional<dao::world::Animation> down_clip;
};

struct LookAtResources {
  LookAtPartConfig parts[3];
  bool loaded = false;
};


[[nodiscard]] LaQuat la_conjugate(const LaQuat& q);


[[nodiscard]] LaQuat la_normalize(const LaQuat& q);


[[nodiscard]] LaQuat la_from_axis_angle(const LaVec& axis, double angle);

/// Quaternion::FromYawPitchRoll: Rz(yaw) * Rx(pitch) * Ry(roll), degrees.
[[nodiscard]] LaQuat la_from_yaw_pitch_roll(double yaw, double pitch, double roll);

/// Convert a row-major 3x4 pose's rotation block to the engine quaternion
/// convention (x, y, z, w). Used for the crust-hook eye orientation.
[[nodiscard]] LaQuat la_quat_from_pose(const double* pose);


[[nodiscard]] LaVec la_get_y_axis(const LaQuat& q);


[[nodiscard]] double la_yaw(const LaQuat& q);


[[nodiscard]] double la_pitch(const LaQuat& q);


[[nodiscard]] double la_dot4(const LaQuat& a, const LaQuat& b);


[[nodiscard]] LaVec la_cross(const LaVec& a, const LaVec& b);


[[nodiscard]] LaVec la_normalized_vec(const LaVec& v);


[[nodiscard]] double la_turn_limit(const LookAtPartConfig& config, const LaVec& axis);

struct LookAtPartState {
  double min_speed = 0.0;
  double max_speed = 0.0;
  double speed = -1.0;
  LaQuat rotation{0.0, 0.0, 0.0, 1.0};
  double centre = 1.0;
  double up = 0.0;
  double down = 0.0;
  double time = 0.0;
  double last_centre = 0.0;
  double last_up = 0.0;
  double last_down = 0.0;
  double last_time = 0.0;
};

struct LookAtState {
  int state = 0;  // 0 off, 1 tracking, 2 returning to neutral
  bool dirty = true;
  bool has_target = false;
  LaVec eye_position{0.0, 0.0, 0.0};
  LaVec target_position{0.0, 0.0, 0.0};
  LaQuat eye_orientation{0.0, 0.0, 0.0, 1.0};
  LaQuat neutral_offset{0.0, 0.0, 0.0, 1.0};
  LaQuat target_rotation{0.0, 0.0, 0.0, 1.0};
  LookAtPartState parts[3];
  bool parts_initialized = false;
  double turn_speed_multiplier = 1.0;
  // Viewer-side timing mirror of ActionHeadtracking::Update (+0x34 lookAtTime).
  int action_track_index = -1;
  double action_start = 0.0;
  double look_at_time = 0.0;
  bool action_first_frame = true;
  // Engine Actor::realignStart/realignCont state (phase 44.12):
  // eyeOffsetRotation, tolerance gate and the category-20 boundary forced
  // realignment path from Actor::UpdateBetweenCategories/RealignOrientation.
  LaQuat eye_offset_rotation{0.0, 0.0, 0.0, 1.0};
  bool realign_wanted = false;
  bool realign_skips_tolerance = false;
  bool realign_forced = false;
  bool realigned = false;
  double next_realign_time = 0.0;
};

struct LaGdaTable {
  std::vector<std::uint32_t> columns;
  std::vector<std::shared_ptr<dao::gff4::Struct4>> rows;
};


[[nodiscard]] std::optional<LaGdaTable> la_read_gda(const ResourceManager& manager,
                                                   const std::string& name);


[[nodiscard]] const dao::gff4::FieldValue4* la_gda_cell(const LaGdaTable& table,
                                                        const std::shared_ptr<dao::gff4::Struct4>& row,
                                                        std::uint32_t column_hash);


[[nodiscard]] double la_gda_number(const LaGdaTable& table,
                                   const std::shared_ptr<dao::gff4::Struct4>& row,
                                   std::uint32_t column_hash, double fallback = 0.0);


[[nodiscard]] bool la_read_payload_non_v22(const ResourceManager& manager,
                                           const std::string& name,
                                           std::vector<std::byte>& bytes);


[[nodiscard]] std::optional<dao::world::Animation> la_load_look_at_clip(
    const ResourceManager& manager, const std::string& resource);


[[nodiscard]] std::optional<LookAtResources> load_look_at_resources(
    const ResourceManager& manager);


void la_set_speed_multiplier(LookAtState& look_at, const LookAtResources& resources,
                             double multiplier);


void la_update_part(LookAtPartState& part, const LookAtPartConfig& config, const LaQuat& target,
                    double dt, bool force);

struct LaTarget {
  LaVec eye_position{0.0, 0.0, 0.0};
  LaQuat eye_orientation{0.0, 0.0, 0.0, 1.0};
  bool has_target = false;
  LaVec target_position{0.0, 0.0, 0.0};
};


void la_recompute_target(LookAtState& look_at);


void la_apply(LookAtState& look_at, const LookAtResources& resources, double dt, bool force);


void la_start_parts(LookAtState& look_at, const LookAtResources& resources);


void la_enable(LookAtState& look_at, const LookAtResources& resources);

/// Engine Actor::RealignOrientation (0x007D0B20).  Uses the already-computed
/// model-space eye hook orientation and the current LookAt head controller
/// rotation; `time` is the player clock (forced realigns are sticky).
void la_realign_orientation(LookAtState& look_at, const LaQuat& hook_model_rotation,
                            double time);


void la_set_eye_and_target(LookAtState& look_at, const LaTarget& target);

struct CrustHookTransform {
  std::string parent_node;
  std::array<double, 3> translation{0.0, 0.0, 0.0};
  LaQuat rotation{0.0, 0.0, 0.0, 1.0};
};


void la_walk_crust_hooks(const dao::gff4::Struct4& node, const std::string& parent_name,
                         int wanted_hook, std::optional<CrustHookTransform>& result);


[[nodiscard]] std::optional<CrustHookTransform> find_crust_hook(
    std::span<const std::byte> hierarchy_bytes, int hook_id);

}  // namespace dao::viewer
