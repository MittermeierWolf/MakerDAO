#pragma once

#include <array>
#include <span>
#include <vector>

#include "dao/physics/pose.hpp"
#include "dao/world/model.hpp"

namespace dao::world {

/// Inverse of a rigid (rotation + translation) 3x4 pose.
[[nodiscard]] physics::Pose inverse_pose(const physics::Pose& pose);

/// World pose of every node, composing local poses down the tree (parents come
/// before children in ``Skeleton::nodes``). When ``local_poses`` is empty the
/// skeleton's own ``trsl``/``rota`` form the bind pose; otherwise it must hold
/// one local pose per node.
[[nodiscard]] std::vector<physics::Pose> node_world_poses(
    const Skeleton& skeleton, std::span<const physics::Pose> local_poses = {});

/// Map bone index -> world pose. A bone that has no node of its own inherits
/// the world pose of the nearest lower-numbered bone that has one (or the
/// identity), matching the engine folding omitted joints into their parent.
[[nodiscard]] std::vector<physics::Pose> bone_world_poses(
    const Skeleton& skeleton, std::span<const physics::Pose> worlds);

/// Per-bone skinning matrix ``pose_world * inverse(bind_world)``. Identity at
/// the bind pose; pass ``pose_worlds`` to deform into another pose while the
/// inverse binds stay fixed at the bind pose.
[[nodiscard]] std::vector<physics::Pose> skin_matrices(
    const Skeleton& skeleton, std::span<const physics::Pose> pose_worlds = {});

/// Apply a pose to a single point, in double precision.
[[nodiscard]] std::array<double, 3> apply_pose(const physics::Pose& pose, double x, double y,
                                               double z);

/// Deform every sub-mesh by linear blend skinning. Returns one flat float32 xyz
/// array per sub-mesh (the same order as ``model.submeshes``); the deformation
/// is accumulated in double and stored as float so Python and native agree byte
/// for byte.
[[nodiscard]] std::vector<std::vector<float>> deform(
    const RenderModel& model, const SkinData& skin, const ModelHierarchy& hierarchy,
    const Skeleton& skeleton, std::span<const physics::Pose> pose_worlds = {});

/// Deform vertex normals by the blended skinning rotation (translation dropped)
/// and renormalise. Same per-sub-mesh layout as ``deform``.
[[nodiscard]] std::vector<std::vector<float>> deform_normals(
    const RenderModel& model, const SkinData& skin, const ModelHierarchy& hierarchy,
    const Skeleton& skeleton, std::span<const physics::Pose> pose_worlds = {});

/// Deterministic test pose: each node rotated about Z by ``0.05 * index`` rad.
[[nodiscard]] std::vector<physics::Pose> demo_pose_local(const Skeleton& skeleton);

}  // namespace dao::world
