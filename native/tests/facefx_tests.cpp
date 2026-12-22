#include <cmath>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>

#include "dao/world/facefx.hpp"

using namespace dao::world;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

#define CHECK_NEAR(a, b, tolerance) CHECK(std::fabs((a) - (b)) < (tolerance))

FxAnimCurve curve(const std::string& name, std::uint32_t mode) {
  FxAnimCurve curve;
  curve.name = name;
  curve.interpolation_type = mode;
  curve.keys.push_back({0.0, 0.0, 0.0, 0.0});
  curve.keys.push_back({1.0, 1.0, 0.0, 0.0});
  return curve;
}

FxAnim anim(std::uint32_t mode) {
  FxAnim anim;
  anim.name = "test";
  anim.curves.push_back(curve("jawOpen", mode));
  anim.start_time = 0.0;
  anim.end_time = 1.0;
  return anim;
}

FxActorBlueprint blueprint() {
  const double half = std::sqrt(0.5);
  const double angle = 3.14159265358979323846 / 8.0;
  FxBone pose_bone;
  pose_bone.name = "Head";
  pose_bone.position = {0.0, 0.0, 20.0};
  pose_bone.rotation = {half, 0.0, 0.0, half};
  pose_bone.scale = {0.0, 0.0, 0.0};
  FxMasterBoneEntry entry;
  entry.bone.name = "default_Head";
  entry.bone.position = {0.0, 0.0, 0.0};
  entry.bone.rotation = {1.0, 0.0, 0.0, 0.0};
  entry.bone.scale = {1.0, 1.0, 1.0};
  entry.inverse_rotation = {1.0, 0.0, 0.0, 0.0};
  entry.poses.push_back({0, pose_bone});
  FxGraphNode node;
  node.node_type = 4;
  node.name = "jawOpen";
  node.minimum = 0.0;
  node.one_over_minimum = 0.0;
  node.maximum = 1.0;
  node.one_over_maximum = 1.0;
  node.operation = 0;
  FxActorBlueprint blueprint;
  blueprint.name = "test";
  blueprint.bones.push_back(entry);
  blueprint.graph.push_back(node);
  (void)angle;
  return blueprint;
}

void test_curve_and_graph() {
  const FxAnimCurve hermite = curve("jawOpen", 0);
  CHECK_NEAR(hermite.evaluate_at(0.25), 0.15625, 1e-9);
  const FxAnimCurve linear = curve("jawOpen", 1);
  CHECK_NEAR(linear.evaluate_at(0.25), 0.25, 1e-9);
  CHECK(linear.evaluate_at(-3.0) == 0.0);
  CHECK(linear.evaluate_at(9.0) == 1.0);
  const FxActorBlueprint bp = blueprint();
  const FxAnim data = anim(0);
  CHECK_NEAR(evaluate_graph(bp, &data, 0.25)[0], 0.15625, 1e-9);
}

void test_pose_conversion() {
  const FxActorBlueprint bp = blueprint();
  const FxAnim data = anim(0);
  const auto poses = evaluate_bone_poses(bp, &data, 0.5);
  const auto found = poses.find("Head");
  CHECK(found != poses.end());
  const FaceBonePose& pose = found->second;
  CHECK_NEAR(pose.translation[0], 0.0, 1e-12);
  CHECK_NEAR(pose.translation[1], 0.1, 1e-9);
  CHECK_NEAR(pose.translation[2], 0.0, 1e-12);
  CHECK_NEAR(pose.rotation[0], 0.0, 1e-9);
  CHECK_NEAR(pose.rotation[1], std::sin(3.14159265358979323846 / 8.0), 1e-6);
  CHECK_NEAR(pose.rotation[2], 0.0, 1e-9);
  CHECK_NEAR(pose.rotation[3], -std::cos(3.14159265358979323846 / 8.0), 1e-6);
  CHECK_NEAR(pose.scale[0], 1.0, 1e-12);
  CHECK_NEAR(pose.scale[1], 1.0, 1e-12);
  CHECK_NEAR(pose.scale[2], 1.0, 1e-12);
}

void test_canonical_digest() {
  const FxActorBlueprint bp = blueprint();
  FxAnimSet set;
  set.name = "set";
  set.owning_actor = "human";
  set.group_name = "set";
  set.anims.push_back(anim(0));
  const auto fxa_bytes = canonical_fxa_bytes(bp);
  const auto fxe_bytes = canonical_fxe_bytes(set);
  CHECK(!fxa_bytes.empty());
  CHECK(!fxe_bytes.empty());
  CHECK(digest_bytes(fxa_bytes).size() == 16);
  CHECK(digest_bytes(fxe_bytes).size() == 16);
  std::map<std::string, FaceBonePose> poses;
  poses["Head"] = FaceBonePose{"Head", {0.0, 0.0, 0.0, -1.0}, {0.0, 0.1, 0.0}, {1.0, 1.0, 1.0}};
  CHECK(!canonical_pose_bytes(poses).empty());
}

}  // namespace

int main() {
  try {
    test_curve_and_graph();
    test_pose_conversion();
    test_canonical_digest();
    std::cout << "facefx tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "facefx test failure: " << error.what() << '\n';
    return 1;
  }
}
