#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/physics/pose.hpp"
#include "dao/world/model.hpp"

namespace dao::world {

/// One animation keyframe: time in seconds and the decoded value.
struct AnimKeyframe {
  double time = 0.0;
  std::uint16_t raw_time = 0;   // uint16 fraction of the clip length
  std::array<double, 4> value{};  // (x, y, z, w) quaternion or (x, y, z) vector
};

/// One animated channel (one node's rotation or translation track).
struct AnimChannel {
  std::string name;  // e.g. "left_calf_rotation"
  bool rotation = true;
  std::vector<AnimKeyframe> keyframes;
};

/// A decoded ``.ani`` animation clip (GFF4 ``ANI V0.1``).
struct Animation {
  std::string name;
  double length = 0.0;
  std::vector<AnimChannel> channels;
  std::uint64_t digest = 0;
  bool additive = false;
};

/// One ``.evt`` animation event (GFF4 ``4020`` list entry): time in seconds,
/// event id, target id and the event string value.
struct AnimEvent {
  double time = 0.0;
  std::int32_t id = 0;
  std::int32_t target = 0;
  std::string value;
};

/// A decoded ``.evt`` animation-event list (GFF4 ``4020`` list). Event id 1 is
/// ``OnAnimEventAttackImpact`` (the strike lands).
struct AnimationEvents {
  std::string name;
  std::vector<AnimEvent> events;
  std::uint64_t digest = 0;
};

class AnimationError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Raised for clips this reader does not decode yet (64-bit quaternions).
class UnsupportedAnimation : public AnimationError {
 public:
  using AnimationError::AnimationError;
};

/// Unpack a 32-bit compressed quaternion into ``(x, y, z, w)``.
[[nodiscard]] std::array<double, 4> decode_quat32(std::uint32_t value);

/// Decode one in-memory ``.evt`` animation-event payload.
[[nodiscard]] AnimationEvents parse_evt(std::span<const std::byte> data,
                                        std::string source = {});

/// Time in seconds of the first attack-impact event (id 1), or -1 when absent.
[[nodiscard]] double attack_impact_time(const AnimationEvents& events);

/// Decode one in-memory ``.ani`` payload.
[[nodiscard]] Animation parse_ani(std::span<const std::byte> data, std::string source = {});

/// Read one ``.ani`` file from disk.
[[nodiscard]] Animation read_ani(const std::filesystem::path& path);

/// Sample a channel at ``t`` seconds (clamped; linear / nlerp), matching the
/// Python oracle.
[[nodiscard]] std::array<double, 4> sample_channel(const AnimChannel& channel, double t);

/// Channel name without its ``_rotation``/``_translation`` suffix.
[[nodiscard]] std::string channel_node_name(std::string_view channel_name);

/// Per-node local poses (translation + rotation) at ``t``; nodes without a
/// channel keep their bind transform. Rotations replace bind; translation
/// channels are offsets added to bind. These are local, so compose them with
/// ``node_world_poses`` before feeding ``deform``.
[[nodiscard]] std::vector<physics::Pose> sample_poses(const Animation& animation,
                                                      const Skeleton& skeleton, double t);

/// Precompute, once per (clip, skeleton) pair, which skeleton node each clip
/// channel drives. Matching is ASCII case-insensitive after stripping the
/// ``_rotation``/``_translation`` suffix, and the first node with the name wins
/// (the same rule ``sample_poses`` applies). ``-1`` means the channel matches
/// no node. Reuse the result for every frame instead of resolving names per
/// sample: the naive lookup is O(channels * nodes) with two string allocations
/// per comparison and dominated skinned-actor frame time.
[[nodiscard]] std::vector<std::int32_t> bind_channel_nodes(const Animation& animation,
                                                          const Skeleton& skeleton);

/// Same result as ``sample_poses`` (bit-for-bit) using a precomputed
/// ``bind_channel_nodes`` map, writing into ``out`` so callers can reuse their
/// storage across frames.
void sample_poses_into(const Animation& animation, const Skeleton& skeleton, double t,
                       std::span<const std::int32_t> channel_nodes,
                       std::vector<physics::Pose>& out);

/// Overlay a partial clip (e.g. the ``bdmg`` hit reaction, which only has
/// head/chest/face channels) on top of an already sampled base pose. Nodes
/// without a channel keep their base transform; rotation channels replace the
/// base rotation, translation channels are added to the base translation.
void sample_overlay_poses_into(const Animation& animation, const Skeleton& skeleton, double t,
                               std::span<const std::int32_t> channel_nodes,
                               std::span<const physics::Pose> base,
                               std::vector<physics::Pose>& out);

/// Blend two sets of local poses with ``alpha`` in [0, 1] (translations
/// linearly, rotations by slerp). Used for crossfades between clips and at a
/// clip's loop seam.
[[nodiscard]] std::vector<physics::Pose> blend_poses(std::span<const physics::Pose> first,
                                                     std::span<const physics::Pose> second,
                                                     double alpha);

}  // namespace dao::world
