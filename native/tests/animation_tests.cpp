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

using dao::world::AnimChannel;
using dao::world::AnimKeyframe;
using dao::world::Animation;
using dao::world::Skeleton;
using dao::world::SkeletonNode;
using dao::world::sample_channel;
using dao::world::sample_poses;
namespace physics = dao::physics;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-6)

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
  CHECK_NEAR(quaternion[0], 0.0);
  CHECK_NEAR(quaternion[1], 0.0);
  CHECK_NEAR(quaternion[2], 0.0);
  CHECK_NEAR(quaternion[3], 1.0);
}

void test_decode_half_turn() {
  // z reconstructed: (0, 0, 1, 0), a half turn about Z.
  const auto quaternion = dao::world::decode_quat32(0x80200802);
  CHECK_NEAR(quaternion[0], 0.0);
  CHECK_NEAR(quaternion[1], 0.0);
  CHECK_NEAR(quaternion[2], 1.0);
  CHECK_NEAR(quaternion[3], 0.0);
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
  CHECK_NEAR(at_start[3], 1.0);
  const auto at_end = sample_channel(channel, 2.0);
  CHECK_NEAR(at_end[2], 1.0);
  const auto mid = sample_channel(channel, 1.0);
  CHECK_NEAR(mid[2], std::sqrt(0.5));
  CHECK_NEAR(mid[3], std::sqrt(0.5));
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
  CHECK_NEAR(poses[0][0], -1.0);
  CHECK_NEAR(poses[0][4], -1.0);
  CHECK_NEAR(poses[0][8], 1.0);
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
  CHECK_NEAR(poses[1][0], 1.0);
  CHECK_NEAR(poses[1][4], 1.0);
  CHECK_NEAR(poses[1][8], 1.0);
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
  CHECK_NEAR(at_end[0][8], 1.0);
  CHECK(std::abs(at_end[0][11] - 0.935) < 1e-6);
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
  try {
    test_decode_identity();
    test_decode_half_turn();
    test_sample_endpoints();
    test_sample_poses_applies_channel();
    test_sample_poses_keeps_bind();
    test_sample_poses_adds_translation_offset();
    test_blend_poses();
    std::cout << "animation tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "animation tests failed: " << error.what() << '\n';
    return 1;
  }
}
