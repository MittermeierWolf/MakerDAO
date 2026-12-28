#include "dao/world/skinning.hpp"

#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace dao::world {

namespace {

[[nodiscard]] physics::Pose bind_local_pose(const SkeletonNode& node) {
  const std::array<double, 3> position{node.translation[0], node.translation[1],
                                       node.translation[2]};
  const std::array<double, 4> orientation{node.rotation[0], node.rotation[1], node.rotation[2],
                                          node.rotation[3]};
  return physics::pose_from(&position, &orientation);
}

}  // namespace

physics::Pose inverse_pose(const physics::Pose& pose) {
  const double r0 = pose[0];
  const double r1 = pose[1];
  const double r2 = pose[2];
  const double r3 = pose[3];
  const double r4 = pose[4];
  const double r5 = pose[5];
  const double r6 = pose[6];
  const double r7 = pose[7];
  const double r8 = pose[8];
  const double tx = pose[9];
  const double ty = pose[10];
  const double tz = pose[11];
  const double i0 = r0;
  const double i1 = r3;
  const double i2 = r6;
  const double i3 = r1;
  const double i4 = r4;
  const double i5 = r7;
  const double i6 = r2;
  const double i7 = r5;
  const double i8 = r8;
  return {
      i0, i1, i2, i3, i4, i5, i6, i7, i8,
      -(i0 * tx + i1 * ty + i2 * tz),
      -(i3 * tx + i4 * ty + i5 * tz),
      -(i6 * tx + i7 * ty + i8 * tz),
  };
}

void node_world_poses_into(const Skeleton& skeleton,
                           std::span<const physics::Pose> local_poses,
                           std::vector<physics::Pose>& out) {
  out.resize(skeleton.nodes.size());
  for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
    const auto& node = skeleton.nodes[index];
    const physics::Pose local =
        local_poses.empty() ? bind_local_pose(node) : local_poses[index];
    const std::int32_t parent = node.parent_index;
    out[index] =
        parent < 0 ? local : physics::compose(out[static_cast<std::size_t>(parent)], local);
  }
}

std::vector<physics::Pose> node_world_poses(const Skeleton& skeleton,
                                            std::span<const physics::Pose> local_poses) {
  std::vector<physics::Pose> worlds;
  node_world_poses_into(skeleton, local_poses, worlds);
  return worlds;
}

std::vector<physics::Pose> bone_world_poses(const Skeleton& skeleton,
                                            std::span<const physics::Pose> worlds) {
  std::vector<int> bone_node(skeleton.bone_count, -1);
  for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
    const std::int32_t bone = skeleton.nodes[index].bone_index;
    if (bone >= 0 && static_cast<std::size_t>(bone) < bone_node.size() &&
        bone_node[static_cast<std::size_t>(bone)] < 0) {
      bone_node[static_cast<std::size_t>(bone)] = static_cast<int>(index);
    }
  }
  std::vector<physics::Pose> result(skeleton.bone_count, physics::kIdentityPose);
  for (std::size_t bone = 0; bone < skeleton.bone_count; ++bone) {
    if (bone_node[bone] >= 0) {
      result[bone] = worlds[static_cast<std::size_t>(bone_node[bone])];
    } else if (bone > 0) {
      int proxy = -1;
      for (int candidate = static_cast<int>(bone) - 1; candidate >= 0; --candidate) {
        if (bone_node[static_cast<std::size_t>(candidate)] >= 0) {
          proxy = candidate;
          break;
        }
      }
      result[bone] =
          proxy >= 0 ? worlds[static_cast<std::size_t>(bone_node[static_cast<std::size_t>(proxy)])]
                     : physics::kIdentityPose;
    }
  }
  return result;
}

const SkeletonBindCache& skeleton_bind_cache(const Skeleton& skeleton) {
  const auto existing = skeleton.bind_cache;
  if (existing && existing->node_count == skeleton.nodes.size() &&
      existing->bone_count == skeleton.bone_count && existing->digest == skeleton.digest) {
    return *existing;
  }
  auto cache = std::make_shared<SkeletonBindCache>();
  cache->node_count = skeleton.nodes.size();
  cache->bone_count = skeleton.bone_count;
  cache->digest = skeleton.digest;
  const auto bind_worlds = node_world_poses(skeleton);
  std::vector<int> bone_node(skeleton.bone_count, -1);
  for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
    const std::int32_t bone = skeleton.nodes[index].bone_index;
    if (bone >= 0 && static_cast<std::size_t>(bone) < bone_node.size() &&
        bone_node[static_cast<std::size_t>(bone)] < 0) {
      bone_node[static_cast<std::size_t>(bone)] = static_cast<int>(index);
    }
  }
  cache->source_node.assign(skeleton.bone_count, -1);
  cache->inverse_bind.resize(skeleton.bone_count);
  for (std::size_t bone = 0; bone < skeleton.bone_count; ++bone) {
    int source = bone_node[bone];
    if (source < 0 && bone > 0) {
      for (int candidate = static_cast<int>(bone) - 1; candidate >= 0; --candidate) {
        if (bone_node[static_cast<std::size_t>(candidate)] >= 0) {
          source = bone_node[static_cast<std::size_t>(candidate)];
          break;
        }
      }
    }
    cache->source_node[bone] = source;
    const physics::Pose& bind_pose =
        source >= 0 ? bind_worlds[static_cast<std::size_t>(source)] : physics::kIdentityPose;
    cache->inverse_bind[bone] = inverse_pose(bind_pose);
  }
  skeleton.bind_cache = cache;
  return *cache;
}

void skin_matrices_into(const Skeleton& skeleton,
                        std::span<const physics::Pose> pose_worlds,
                        std::vector<physics::Pose>& out) {
  const auto& cache = skeleton_bind_cache(skeleton);
  const std::span<const physics::Pose> current = [&] {
    if (!pose_worlds.empty()) {
      return pose_worlds;
    }
    // Bind pose: build once into thread-local scratch (the caller may own
    // nothing to place it in, and this path is rare outside bind-pose draws).
    thread_local std::vector<physics::Pose> bind_worlds;
    node_world_poses_into(skeleton, {}, bind_worlds);
    return std::span<const physics::Pose>(bind_worlds);
  }();
  const std::size_t bone_count = cache.source_node.size();
  out.resize(bone_count);
  for (std::size_t bone = 0; bone < bone_count; ++bone) {
    const std::int32_t source = cache.source_node[bone];
    const physics::Pose current_pose =
        source >= 0 ? current[static_cast<std::size_t>(source)] : physics::kIdentityPose;
    out[bone] = physics::compose(current_pose, cache.inverse_bind[bone]);
  }
}

std::vector<physics::Pose> skin_matrices(const Skeleton& skeleton,
                                         std::span<const physics::Pose> pose_worlds) {
  std::vector<physics::Pose> result;
  skin_matrices_into(skeleton, pose_worlds, result);
  return result;
}

std::array<double, 3> apply_pose(const physics::Pose& pose, double x, double y, double z) {
  return {
      pose[0] * x + pose[1] * y + pose[2] * z + pose[9],
      pose[3] * x + pose[4] * y + pose[5] * z + pose[10],
      pose[6] * x + pose[7] * y + pose[8] * z + pose[11],
  };
}

std::vector<std::vector<float>> deform(const RenderModel& model, const SkinData& skin,
                                       const ModelHierarchy& hierarchy, const Skeleton& skeleton,
                                       std::span<const physics::Pose> pose_worlds) {
  const auto matrices = skin_matrices(skeleton, pose_worlds);
  std::vector<std::vector<float>> result;
  const std::size_t count = std::min(model.submeshes.size(), skin.chunks.size());
  result.reserve(count);
  for (std::size_t submesh_index = 0; submesh_index < count; ++submesh_index) {
    const auto& submesh = model.submeshes[submesh_index];
    const auto& chunk = skin.chunks[submesh_index];
    const auto* palette = hierarchy.palette_for(submesh.name);
    std::vector<float> out(submesh.vertices.size() * 3, 0.0F);
    const std::size_t vertices = std::min(submesh.vertices.size(), chunk.vertices.size());
    for (std::size_t vertex_index = 0; vertex_index < vertices; ++vertex_index) {
      const auto& vertex = submesh.vertices[vertex_index];
      const auto& influence = chunk.vertices[vertex_index];
      double x = 0.0;
      double y = 0.0;
      double z = 0.0;
      for (std::size_t slot = 0; slot < 4; ++slot) {
        const double weight = influence.weights[slot];
        if (weight == 0.0) {
          continue;
        }
        const std::int32_t blend = influence.indices[slot];
        std::int32_t bone = blend;
        if (palette != nullptr && blend >= 0 &&
            static_cast<std::size_t>(blend) < palette->size()) {
          bone = static_cast<std::int32_t>((*palette)[static_cast<std::size_t>(blend)]);
        }
        const physics::Pose matrix =
            (bone >= 0 && static_cast<std::size_t>(bone) < matrices.size())
                ? matrices[static_cast<std::size_t>(bone)]
                : physics::kIdentityPose;
        const auto point = apply_pose(matrix, vertex.px, vertex.py, vertex.pz);
        x += weight * point[0];
        y += weight * point[1];
        z += weight * point[2];
      }
      const std::size_t base = vertex_index * 3;
      out[base] = static_cast<float>(x);
      out[base + 1] = static_cast<float>(y);
      out[base + 2] = static_cast<float>(z);
    }
    result.push_back(std::move(out));
  }
  return result;
}

std::vector<std::vector<float>> deform_normals(const RenderModel& model, const SkinData& skin,
                                               const ModelHierarchy& hierarchy,
                                               const Skeleton& skeleton,
                                               std::span<const physics::Pose> pose_worlds) {
  const auto matrices = skin_matrices(skeleton, pose_worlds);
  std::vector<std::vector<float>> result;
  const std::size_t count = std::min(model.submeshes.size(), skin.chunks.size());
  result.reserve(count);
  for (std::size_t submesh_index = 0; submesh_index < count; ++submesh_index) {
    const auto& submesh = model.submeshes[submesh_index];
    const auto& chunk = skin.chunks[submesh_index];
    const auto* palette = hierarchy.palette_for(submesh.name);
    std::vector<float> out(submesh.vertices.size() * 3, 0.0F);
    const std::size_t vertices = std::min(submesh.vertices.size(), chunk.vertices.size());
    for (std::size_t vertex_index = 0; vertex_index < vertices; ++vertex_index) {
      const auto& vertex = submesh.vertices[vertex_index];
      const auto& influence = chunk.vertices[vertex_index];
      double nx = 0.0;
      double ny = 0.0;
      double nz = 0.0;
      for (std::size_t slot = 0; slot < 4; ++slot) {
        const double weight = influence.weights[slot];
        if (weight == 0.0) {
          continue;
        }
        const std::int32_t blend = influence.indices[slot];
        std::int32_t bone = blend;
        if (palette != nullptr && blend >= 0 &&
            static_cast<std::size_t>(blend) < palette->size()) {
          bone = static_cast<std::int32_t>((*palette)[static_cast<std::size_t>(blend)]);
        }
        const physics::Pose& matrix =
            (bone >= 0 && static_cast<std::size_t>(bone) < matrices.size())
                ? matrices[static_cast<std::size_t>(bone)]
                : physics::kIdentityPose;
        // Rotation only (drop the translation); scale is 1 for a rigid pose.
        nx += weight * (matrix[0] * vertex.nx + matrix[1] * vertex.ny + matrix[2] * vertex.nz);
        ny += weight * (matrix[3] * vertex.nx + matrix[4] * vertex.ny + matrix[5] * vertex.nz);
        nz += weight * (matrix[6] * vertex.nx + matrix[7] * vertex.ny + matrix[8] * vertex.nz);
      }
      const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
      if (length > 1e-8) {
        nx /= length;
        ny /= length;
        nz /= length;
      }
      const std::size_t base = vertex_index * 3;
      out[base] = static_cast<float>(nx);
      out[base + 1] = static_cast<float>(ny);
      out[base + 2] = static_cast<float>(nz);
    }
    result.push_back(std::move(out));
  }
  return result;
}

std::vector<physics::Pose> demo_pose_local(const Skeleton& skeleton) {
  std::vector<physics::Pose> poses;
  poses.reserve(skeleton.nodes.size());
  for (std::size_t index = 0; index < skeleton.nodes.size(); ++index) {
    const auto& node = skeleton.nodes[index];
    const double angle = 0.05 * static_cast<double>(index);
    const double half = angle * 0.5;
    const std::array<double, 3> position{node.translation[0], node.translation[1],
                                         node.translation[2]};
    const std::array<double, 4> orientation{0.0, 0.0, std::sin(half), std::cos(half)};
    poses.push_back(physics::pose_from(&position, &orientation));
  }
  return poses;
}

}  // namespace dao::world
