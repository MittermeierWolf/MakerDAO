#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/physics/pose.hpp"
#include "dao/world/model.hpp"
#include "dao/world/skinning.hpp"
#include "test_support.hpp"

using dao::physics::Pose;
using dao::world::ModelHierarchy;
using dao::world::ModelSubmesh;
using dao::world::RenderModel;
using dao::world::RenderSubmesh;
using dao::world::RenderVertex;
using dao::world::Skeleton;
using dao::world::SkeletonNode;
using dao::world::SkinChunk;
using dao::world::SkinData;
using dao::world::SkinVertex;

namespace {



[[nodiscard]] SkeletonNode node(std::string name, std::int32_t bone, std::int32_t parent,
                                float tx, float ty, float tz) {
  SkeletonNode value;
  value.name = std::move(name);
  value.bone_index = bone;
  value.parent_index = parent;
  value.translation = {tx, ty, tz};
  value.rotation = {0.0F, 0.0F, 0.0F, 1.0F};
  return value;
}

[[nodiscard]] RenderVertex vertex(float x, float y, float z) {
  RenderVertex value;
  value.px = x;
  value.py = y;
  value.pz = z;
  return value;
}

[[nodiscard]] SkinVertex influence(std::int32_t blend) {
  SkinVertex value;
  value.weights = {1.0F, 0.0F, 0.0F, 0.0F};
  value.indices = {blend, 0, 0, 0};
  return value;
}

/// Two-node rig: root at origin (bone 0), child at +1 X (bone 1). A vertex on the
/// child's tip (2, 0, 0) and one on the root (0.5, 0, 0).
[[nodiscard]] Skeleton synthetic_skeleton() {
  Skeleton skeleton;
  skeleton.bone_count = 2;
  skeleton.nodes = {node("Root", 0, -1, 0, 0, 0), node("Child", 1, 0, 1, 0, 0)};
  return skeleton;
}

struct SyntheticScene {
  Skeleton skeleton;
  ModelHierarchy hierarchy;
  RenderModel model;
  SkinData skin;
};

[[nodiscard]] SyntheticScene synthetic_scene() {
  SyntheticScene scene;
  scene.skeleton = synthetic_skeleton();

  ModelSubmesh binding;
  binding.name = "M";
  binding.bone_palette = {0, 1};  // blend 0 -> bone 0, blend 1 -> bone 1
  scene.hierarchy.bone_count = 2;
  scene.hierarchy.submeshes = {binding};

  RenderSubmesh submesh;
  submesh.name = "M";
  submesh.vertices = {vertex(2.0F, 0.0F, 0.0F), vertex(0.5F, 0.0F, 0.0F)};
  scene.model.submeshes = {submesh};

  SkinChunk chunk;
  chunk.name = "M";
  chunk.vertices = {influence(1), influence(0)};  // tip -> bone 1, root -> bone 0
  scene.skin.chunks = {chunk};
  return scene;
}

void test_inverse_pose() {
  const Pose identity = dao::physics::kIdentityPose;
  const Pose inverse = dao::world::inverse_pose(identity);
  for (std::size_t index = 0; index < inverse.size(); ++index) {
    CHECK_NEAR(inverse[index], identity[index], 1e-4);
  }

  Pose translated = identity;
  translated[9] = 1.0;
  translated[10] = 2.0;
  translated[11] = 3.0;
  const Pose back = dao::world::inverse_pose(translated);
  CHECK_NEAR(back[9], -1.0, 1e-4);
  CHECK_NEAR(back[10], -2.0, 1e-4);
  CHECK_NEAR(back[11], -3.0, 1e-4);
}

void test_node_world_poses() {
  const auto skeleton = synthetic_skeleton();
  const auto worlds = dao::world::node_world_poses(skeleton);
  CHECK(worlds.size() == 2);
  CHECK_NEAR(worlds[0][9], 0.0, 1e-4);
  CHECK_NEAR(worlds[1][9], 1.0, 1e-4);  // child inherits root's translation then adds its own
}

void test_bind_pose_is_identity() {
  const auto scene = synthetic_scene();
  const auto deformed =
      dao::world::deform(scene.model, scene.skin, scene.hierarchy, scene.skeleton);
  CHECK(deformed.size() == 1);
  CHECK(deformed[0].size() == 6);
  CHECK_NEAR(deformed[0][0], 2.0F, 1e-4);
  CHECK_NEAR(deformed[0][1], 0.0F, 1e-4);
  CHECK_NEAR(deformed[0][3], 0.5F, 1e-4);
}

void test_posed_rotation() {
  const auto scene = synthetic_scene();
  // Rotate the root 90 degrees about Z; both vertices are pinned to bones under it.
  std::array<double, 3> position{0.0, 0.0, 0.0};
  const double half = std::numbers::pi / 4.0;
  std::array<double, 4> orientation{0.0, 0.0, std::sin(half), std::cos(half)};
  // Only the root rotates; the child keeps its bind translation and identity rotation.
  std::vector<Pose> locals = {dao::physics::pose_from(&position, &orientation),
                              dao::physics::pose_from(&position, &orientation)};
  std::array<double, 3> child_position{1.0, 0.0, 0.0};
  locals[1] = dao::physics::pose_from(&child_position, nullptr);
  const auto worlds = dao::world::node_world_poses(scene.skeleton, locals);

  const auto deformed = dao::world::deform(scene.model, scene.skin, scene.hierarchy, scene.skeleton,
                                           worlds);
  // (2, 0, 0) pinned to the child -> rotates to (0, 2, 0).
  CHECK_NEAR(deformed[0][0], 0.0F, 1e-4);
  CHECK_NEAR(deformed[0][1], 2.0F, 1e-4);
  // (0.5, 0, 0) pinned to the root -> rotates to (0, 0.5, 0).
  CHECK_NEAR(deformed[0][3], 0.0F, 1e-4);
  CHECK_NEAR(deformed[0][4], 0.5F, 1e-4);
}

void test_bind_cache_reused_across_poses() {
  auto skeleton = synthetic_skeleton();
  const auto bind = dao::world::skin_matrices(skeleton);
  CHECK(skeleton.bind_cache != nullptr);
  CHECK(bind.size() == skeleton.bone_count);
  const auto cache = skeleton.bind_cache;
  // A second call with a posed world view must reuse the same cached inverse
  // binds and still produce world * inverse(bind).
  const auto bind_worlds = dao::world::node_world_poses(skeleton);
  std::vector<Pose> posed = bind_worlds;
  Pose shift = dao::physics::kIdentityPose;
  shift[9] = 3.0;
  posed[1] = dao::physics::compose(shift, bind_worlds[1]);
  const auto posed_skin = dao::world::skin_matrices(skeleton, posed);
  CHECK(skeleton.bind_cache == cache);
  CHECK(posed_skin.size() == bind.size());
  const auto expected = dao::physics::compose(posed[1], dao::world::inverse_pose(bind_worlds[1]));
  for (std::size_t index = 0; index < expected.size(); ++index) {
    CHECK_NEAR(posed_skin[1][index], expected[index], 1e-9);
  }
  // Writing into a caller buffer matches the returning variant.
  std::vector<Pose> into;
  dao::world::skin_matrices_into(skeleton, posed, into);
  CHECK(into.size() == posed_skin.size());
  for (std::size_t index = 0; index < into.size(); ++index) {
    for (std::size_t component = 0; component < into[index].size(); ++component) {
      CHECK(into[index][component] == posed_skin[index][component]);
    }
  }
}

void test_nodeless_bone_inherits_parent() {
  Skeleton skeleton;
  skeleton.bone_count = 3;
  skeleton.nodes = {node("Root", 0, -1, 0, 0, 0), node("Foot", 1, 0, 1, 0, 0)};
  // Bone 2 has no node; it must inherit bone 1 (the nearest lower bone with a node).
  const auto worlds = dao::world::node_world_poses(skeleton);
  const auto bones = dao::world::bone_world_poses(skeleton, worlds);
  CHECK(bones.size() == 3);
  CHECK_NEAR(bones[2][9], bones[1][9], 1e-4);
  CHECK_NEAR(bones[2][9], 1.0, 1e-4);
}

}  // namespace

int main() {
  return dao::test::run("skinning", [] {
    test_inverse_pose();
    test_node_world_poses();
    test_bind_pose_is_identity();
    test_posed_rotation();
    test_bind_cache_reused_across_poses();
    test_nodeless_bone_inherits_parent();
  });
}
