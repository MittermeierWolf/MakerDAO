#pragma once

/// FaceFX facial animation resources (``.fxa`` actor blueprints and ``.fxe``
/// animation sets, FaceFX archive version 1710).
///
/// The decoders mirror ``src/dao_port/facefx.py``: the same FaceFX binary
/// layout (``FxActor::Serialize``, ``FxAnimSet::Serialize``,
/// ``FxCompiledFaceGraph::Update``) and the same graph/bone evaluation as
/// ``FxActorInstance::Tick`` / ``FacialAnimationPlayer::ApplyPose``.  Bone
/// poses are converted to engine axes: z-up FaceFX centimetres -> Y-up
/// metres, quaternion (w, x, y, z) -> engine (x, z, y, -w).

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::world {

class FaceFxError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct FxQuat {
  double w = 1.0;
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;

  [[nodiscard]] FxQuat inverse() const { return {w, -x, -y, -z}; }
  [[nodiscard]] FxQuat multiply(const FxQuat& other) const;
  [[nodiscard]] FxQuat normalized() const;
};

struct FxAnimCurveKey {
  double time = 0.0;
  double value = 0.0;
  double in_slope = 0.0;
  double out_slope = 0.0;
};

struct FxAnimCurve {
  std::string name;
  std::vector<FxAnimCurveKey> keys;
  std::uint32_t interpolation_type = 0;

  [[nodiscard]] double evaluate_at(double time) const;
};

struct FxAnim {
  std::string name;
  std::vector<FxAnimCurve> curves;
  double start_time = 0.0;
  double end_time = 1.0;
  double fade_in_time = 0.0;
  double fade_out_time = 0.0;
  std::vector<std::pair<std::string, double>> values;
  std::string audio_asset_path;
  std::string audio_asset_name;
  std::uint32_t audio_asset_index = 0xFFFFFFFFu;
};

struct FxAnimSet {
  std::string name;
  std::string owning_actor;
  std::string group_name;
  std::vector<FxAnim> anims;
};

struct FxBone {
  std::string name;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  FxQuat rotation;
  std::array<double, 3> scale{0.0, 0.0, 0.0};
};

struct FxMasterBonePose {
  std::uint32_t node_index = 0;
  FxBone bone;
};

struct FxMasterBoneEntry {
  FxBone bone;
  FxQuat inverse_rotation;
  std::uint32_t index = 0;
  double default_weight = 1.0;
  std::vector<FxMasterBonePose> poses;
};

struct FxGraphLink {
  std::uint32_t node_index = 0;
  std::uint32_t link_fn_type = 0;
  std::vector<double> params;
};

struct FxGraphProperty {
  std::string name;
  std::uint32_t property_type = 0;
  std::uint32_t integer_property = 0;
  double real_property = 0.0;
  std::vector<std::string> strings;
};

struct FxGraphNode {
  std::uint32_t node_type = 0;
  std::string name;
  double minimum = 0.0;
  double one_over_minimum = 0.0;
  double maximum = 0.0;
  double one_over_maximum = 0.0;
  std::uint32_t operation = 0;
  std::vector<FxGraphLink> links;
  std::vector<FxGraphProperty> properties;
};

struct FxPhonemeRecord {
  std::uint32_t phoneme = 0;
  std::string name;
  double weight = 0.0;
};

struct FxActorBlueprint {
  std::string name;
  std::vector<FxMasterBoneEntry> bones;
  std::vector<FxGraphNode> graph;
  std::vector<FxPhonemeRecord> phoneme_records;
  std::vector<std::string> phoneme_names;

  [[nodiscard]] static std::string strip_bone_name(const std::string& raw) {
    return raw.rfind("default_", 0) == 0 ? raw.substr(8) : raw;
  }
};

struct FaceBonePose {
  std::string name;
  std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};  // engine x, y, z, w
  std::array<double, 3> translation{0.0, 0.0, 0.0};   // engine Y-up metres
  std::array<double, 3> scale{1.0, 1.0, 1.0};
};

[[nodiscard]] FxAnimSet read_fxe(std::span<const std::byte> data);
[[nodiscard]] FxActorBlueprint read_fxa(std::span<const std::byte> data);

[[nodiscard]] std::vector<double> evaluate_graph(
    const FxActorBlueprint& blueprint, const FxAnim* anim, double time);

/// Engine-space reference-relative pose per bone (``default_`` stripped),
/// sorted by name so the map matches the Python oracle.
[[nodiscard]] std::map<std::string, FaceBonePose> evaluate_bone_poses(
    const FxActorBlueprint& blueprint, const FxAnim* anim, double time);

[[nodiscard]] std::vector<std::byte> canonical_fxe_bytes(const FxAnimSet& set);
[[nodiscard]] std::vector<std::byte> canonical_fxa_bytes(
    const FxActorBlueprint& blueprint);
[[nodiscard]] std::vector<std::byte> canonical_pose_bytes(
    const std::map<std::string, FaceBonePose>& poses);
[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> data);
[[nodiscard]] std::string digest_bytes(std::span<const std::byte> data);

}  // namespace dao::world
