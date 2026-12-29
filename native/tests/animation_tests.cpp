#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/world/animation.hpp"
#include "dao/world/model.hpp"
#include "test_support.hpp"

using dao::world::AnimChannel;
using dao::world::AnimKeyframe;
using dao::world::Animation;
using dao::world::Skeleton;
using dao::world::SkeletonNode;
using dao::world::sample_channel;
using dao::world::sample_poses;
namespace physics = dao::physics;

namespace {



[[nodiscard]] SkeletonNode node(std::string name, std::int32_t bone, std::int32_t parent) {
  SkeletonNode value;
  value.name = std::move(name);
  value.bone_index = bone;
  value.parent_index = parent;
  value.translation = {0.0F, 0.0F, 0.0F};
  value.rotation = {0.0F, 0.0F, 0.0F, 1.0F};
  return value;
}

void test_decode_identity() {
  // The rest-pose encoding: three zero components (512 each), w reconstructed.
  const auto quaternion = dao::world::decode_quat32(0x80200803);
  CHECK_NEAR(quaternion[0], 0.0, 1e-6);
  CHECK_NEAR(quaternion[1], 0.0, 1e-6);
  CHECK_NEAR(quaternion[2], 0.0, 1e-6);
  CHECK_NEAR(quaternion[3], 1.0, 1e-6);
}

void test_decode_half_turn() {
  // z reconstructed: (0, 0, 1, 0), a half turn about Z.
  const auto quaternion = dao::world::decode_quat32(0x80200802);
  CHECK_NEAR(quaternion[0], 0.0, 1e-6);
  CHECK_NEAR(quaternion[1], 0.0, 1e-6);
  CHECK_NEAR(quaternion[2], 1.0, 1e-6);
  CHECK_NEAR(quaternion[3], 0.0, 1e-6);
}

void test_sample_endpoints() {
  AnimChannel channel;
  channel.name = "root_rotation";
  channel.rotation = true;
  AnimKeyframe first;
  first.time = 0.0;
  first.value = {0.0, 0.0, 0.0, 1.0};
  AnimKeyframe second;
  second.time = 2.0;
  second.value = {0.0, 0.0, 1.0, 0.0};
  channel.keyframes = {first, second};
  const auto at_start = sample_channel(channel, 0.0);
  CHECK_NEAR(at_start[3], 1.0, 1e-6);
  const auto at_end = sample_channel(channel, 2.0);
  CHECK_NEAR(at_end[2], 1.0, 1e-6);
  const auto mid = sample_channel(channel, 1.0);
  CHECK_NEAR(mid[2], std::sqrt(0.5), 1e-6);
  CHECK_NEAR(mid[3], std::sqrt(0.5), 1e-6);
}

void test_sample_poses_applies_channel() {
  Skeleton skeleton;
  skeleton.bone_count = 1;
  skeleton.nodes = {node("Root", 0, -1)};
  Animation animation;
  animation.length = 2.0;
  AnimChannel channel;
  channel.name = "root_rotation";
  channel.rotation = true;
  AnimKeyframe first;
  first.time = 0.0;
  first.value = {0.0, 0.0, 0.0, 1.0};
  AnimKeyframe second;
  second.time = 2.0;
  second.value = {0.0, 0.0, 1.0, 0.0};
  channel.keyframes = {first, second};
  animation.channels = {channel};

  const auto poses = sample_poses(animation, skeleton, 2.0);
  CHECK(poses.size() == 1);
  // A half turn about Z: rotation block is diag-ish with -1 on x and y.
  CHECK_NEAR(poses[0][0], -1.0, 1e-6);
  CHECK_NEAR(poses[0][4], -1.0, 1e-6);
  CHECK_NEAR(poses[0][8], 1.0, 1e-6);
}

void test_sample_poses_keeps_bind() {
  Skeleton skeleton;
  skeleton.bone_count = 2;
  skeleton.nodes = {node("Root", 0, -1), node("Head01", 1, 0)};
  Animation animation;  // no channels
  animation.length = 1.0;
  const auto poses = sample_poses(animation, skeleton, 0.5);
  CHECK(poses.size() == 2);
  // Unanimated node keeps the identity bind pose.
  CHECK_NEAR(poses[1][0], 1.0, 1e-6);
  CHECK_NEAR(poses[1][4], 1.0, 1e-6);
  CHECK_NEAR(poses[1][8], 1.0, 1e-6);
}

void test_sample_poses_adds_translation_offset() {
  Skeleton skeleton;
  skeleton.bone_count = 1;
  auto root = node("Root", 0, -1);
  root.translation = {0.0F, 0.007F, 1.027F};
  skeleton.nodes = {root};
  Animation animation;
  animation.length = 2.0;
  AnimChannel translation;
  translation.name = "root_translation";
  translation.rotation = false;
  AnimKeyframe first;
  first.time = 0.0;
  first.value = {0.0, -0.007, -0.013, 0.0};
  AnimKeyframe second;
  second.time = 2.0;
  second.value = {0.0, -0.007, -0.092, 0.0};
  translation.keyframes = {first, second};
  AnimChannel rotation;
  rotation.name = "root_rotation";
  rotation.rotation = true;
  AnimKeyframe identity_key;
  identity_key.time = 0.0;
  identity_key.value = {0.0, 0.0, 0.0, 1.0};
  AnimKeyframe spin;
  spin.time = 2.0;
  spin.value = {0.0, 0.0, 1.0, 0.0};
  rotation.keyframes = {identity_key, spin};
  animation.channels = {translation, rotation};
  const auto poses = sample_poses(animation, skeleton, 0.0);
  CHECK(poses.size() == 1);
  // The bind height is preserved: translation channels are offsets.
  CHECK(std::abs(poses[0][11] - 1.014) < 1e-6);
  // Both channels apply to the same node.
  const auto at_end = sample_poses(animation, skeleton, 2.0);
  CHECK_NEAR(at_end[0][8], 1.0, 1e-6);
  CHECK(std::abs(at_end[0][11] - 0.935) < 1e-6);
}

void test_bound_sampling_matches_plain() {
  Skeleton skeleton;
  skeleton.bone_count = 3;
  skeleton.nodes = {node("Root", 0, -1), node("LeftArm", 1, 0), node("Chest", 2, 0)};
  Animation animation;
  animation.length = 2.0;
  AnimChannel rot;
  rot.name = "LEFTARM_rotation";  // name match is ASCII case-insensitive
  rot.rotation = true;
  AnimKeyframe r0;
  r0.time = 0.0;
  r0.value = {0.0, 0.0, 0.0, 1.0};
  AnimKeyframe r1;
  r1.time = 2.0;
  r1.value = {0.0, 0.0, 1.0, 0.0};
  rot.keyframes = {r0, r1};
  AnimChannel trans;
  trans.name = "root_translation";
  trans.rotation = false;
  AnimKeyframe t0;
  t0.time = 0.0;
  t0.value = {0.1, 0.0, 0.2, 0.0};
  AnimKeyframe t1;
  t1.time = 2.0;
  t1.value = {0.3, 0.0, -0.1, 0.0};
  trans.keyframes = {t0, t1};
  AnimChannel missing;
  missing.name = "not_a_node_rotation";
  missing.rotation = true;
  missing.keyframes = {r0, r1};
  animation.channels = {rot, trans, missing};

  const auto nodes_for = dao::world::bind_channel_nodes(animation, skeleton);
  CHECK(nodes_for.size() == 3);
  CHECK(nodes_for[0] == 1);
  CHECK(nodes_for[1] == 0);
  CHECK(nodes_for[2] == -1);

  for (const double t : {0.0, 0.75, 2.0}) {
    const auto plain = sample_poses(animation, skeleton, t);
    std::vector<physics::Pose> bound;
    dao::world::sample_poses_into(animation, skeleton, t, nodes_for, bound);
    CHECK(bound.size() == plain.size());
    for (std::size_t index = 0; index < plain.size(); ++index) {
      for (std::size_t component = 0; component < plain[index].size(); ++component) {
        CHECK(bound[index][component] == plain[index][component]);
      }
    }
  }
}

void test_attack_impact_time() {
  dao::world::AnimationEvents events;
  events.events.push_back(dao::world::AnimEvent{0.13, 20, 1, "sound"});
  events.events.push_back(dao::world::AnimEvent{0.40, 1, 1, ""});
  events.events.push_back(dao::world::AnimEvent{0.55, 1, 1, ""});
  CHECK_NEAR(dao::world::attack_impact_time(events), 0.40, 1e-9);
  dao::world::AnimationEvents none_events;
  CHECK_NEAR(dao::world::attack_impact_time(none_events), -1.0, 1e-9);
}

void test_overlay_pose_preserves_untouched_nodes() {
  Skeleton skeleton;
  skeleton.bone_count = 2;
  SkeletonNode body = node("body", 0, -1);
  body.translation = {0.2F, 0.3F, 0.4F};
  SkeletonNode head = node("head", 1, 0);
  head.translation = {0.0F, 1.0F, 0.0F};
  skeleton.nodes = {body, head};

  const std::array<double, 3> body_position{0.2, 0.3, 0.4};
  const std::array<double, 3> head_position{0.0, 1.0, 0.0};
  const std::array<double, 4> identity{0.0, 0.0, 0.0, 1.0};
  const std::vector<physics::Pose> base = {
      physics::pose_from(&body_position, &identity),
      physics::pose_from(&head_position, &identity)};

  Animation overlay;
  overlay.name = "overlay";
  overlay.length = 0.5;
  AnimChannel channel;
  channel.name = "head_rotation";
  channel.rotation = true;
  AnimKeyframe key;
  key.time = 0.0;
  key.value = {0.0, 0.0, 0.7071067811865476, 0.7071067811865476};
  channel.keyframes = {key};
  overlay.channels = {channel};

  const auto nodes = dao::world::bind_channel_nodes(overlay, skeleton);
  std::vector<physics::Pose> out;
  dao::world::sample_overlay_poses_into(overlay, skeleton, 0.0, nodes, base, out);
  CHECK(out.size() == 2);
  // Untouched body node keeps the base transform bit-for-bit.
  for (int index = 0; index < 12; ++index) {
    CHECK_NEAR(out[0][index], base[0][index], 1e-12);
  }
  // Head keeps the base translation but gets the animated 90-degree Z rotation.
  CHECK_NEAR(out[1][9], 0.0, 1e-9);
  CHECK_NEAR(out[1][10], 1.0, 1e-9);
  CHECK_NEAR(out[1][0], 0.0, 1e-6);
  CHECK_NEAR(std::abs(out[1][1]), 1.0, 1e-6);
}

void test_blend_poses() {
  const physics::Pose identity = physics::kIdentityPose;
  physics::Pose shifted = identity;
  shifted[9] = 2.0;
  const std::array<physics::Pose, 1> first{identity};
  const std::array<physics::Pose, 1> second{shifted};
  const auto middle = dao::world::blend_poses(first, second, 0.5);
  CHECK(std::abs(middle[0][9] - 1.0) < 1e-9);
  const auto end = dao::world::blend_poses(first, second, 1.0);
  CHECK(std::abs(end[0][9] - 2.0) < 1e-9);
}

}  // namespace

int main() {
  return dao::test::run("animation", [] {
    test_decode_identity();
    test_decode_half_turn();
    test_sample_endpoints();
    test_sample_poses_applies_channel();
    test_sample_poses_keeps_bind();
    test_sample_poses_adds_translation_offset();
    test_bound_sampling_matches_plain();
    test_attack_impact_time();
    test_overlay_pose_preserves_untouched_nodes();
    test_blend_poses();
  });
}
