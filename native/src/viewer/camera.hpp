#pragma once
// camera viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
/// Row-major 3x4 pose, the same shape the Python oracle uses, so both sides
/// compose placements with identical arithmetic.
struct Pose {
  double r[9] = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
  double t[3] = {0.0, 0.0, 0.0};
};


[[nodiscard]] Pose pose_from(const std::optional<std::array<double, 3>>* position,
                             const std::optional<std::array<double, 4>>* orientation,
                             double scale);


[[nodiscard]] Pose compose_pose(const Pose& outer, const Pose& inner);

/// Standard look-at view matrix (row-vector convention, matching Mat4).
[[nodiscard]] Mat4 make_look_at(const std::array<double, 3>& eye,
                                const std::array<double, 3>& target,
                                const std::array<double, 3>& up);

/// Canonical perspective projection; ``w`` ends up as the view depth, which is
/// what the software rasteriser interpolates for its depth test.
[[nodiscard]] Mat4 make_perspective(double fov_y_radians, double aspect, double near_plane,
                                    double far_plane);

}  // namespace dao::viewer
