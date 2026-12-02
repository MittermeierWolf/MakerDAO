#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace dao::physics {

/// A row-major 3x3 rotation followed by a translation, matching the PhysX
/// ``globalPose``/``localPose`` layout used by the Python oracle.
using Pose = std::array<double, 12>;

inline constexpr Pose kIdentityPose = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0,
                                       0.0, 0.0, 0.0};

/// Return ``outer * inner`` for two row-major 3x4 poses.
[[nodiscard]] Pose compose(const Pose& outer, const Pose& inner);

/// Apply `pose` to an xyz float array. Results are rounded to float, matching
/// Python's ``array('f')`` output.
[[nodiscard]] std::vector<float> transform_points(std::span<const float> points,
                                                  const Pose& pose);

/// Row-major 3x3 rotation of an ``(x, y, z, w)`` quaternion. The quaternion is
/// normalised first. A null pointer or a zero-length quaternion is identity.
[[nodiscard]] std::array<double, 9> quaternion_matrix(const std::array<double, 4>* orientation);

/// Build a row-major 3x4 pose from an optional position, quaternion and scale.
[[nodiscard]] Pose pose_from(const std::array<double, 3>* position,
                             const std::array<double, 4>* orientation, double scale = 1.0);

}  // namespace dao::physics
