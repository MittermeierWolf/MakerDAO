// camera viewer module implementation.
#include "viewer/camera.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
[[nodiscard]] Pose pose_from(const std::optional<std::array<double, 3>>* position,
                             const std::optional<std::array<double, 4>>* orientation,
                             double scale) {
  Pose pose;
  if (*orientation) {
    double x = (**orientation)[0];
    double y = (**orientation)[1];
    double z = (**orientation)[2];
    double w = (**orientation)[3];
    const double length = std::sqrt(x * x + y * y + z * z + w * w);
    if (length != 0.0) {
      x /= length;
      y /= length;
      z /= length;
      w /= length;
      pose.r[0] = 1.0 - 2.0 * (y * y + z * z) * scale;
      pose.r[1] = 2.0 * (x * y - z * w) * scale;
      pose.r[2] = 2.0 * (x * z + y * w) * scale;
      pose.r[3] = 2.0 * (x * y + z * w) * scale;
      pose.r[4] = 1.0 - 2.0 * (x * x + z * z) * scale;
      pose.r[5] = 2.0 * (y * z - x * w) * scale;
      pose.r[6] = 2.0 * (x * z - y * w) * scale;
      pose.r[7] = 2.0 * (y * z + x * w) * scale;
      pose.r[8] = 1.0 - 2.0 * (x * x + y * y) * scale;
    }
  } else if (scale != 1.0) {
    pose.r[0] = pose.r[4] = pose.r[8] = scale;
  }
  if (*position) {
    pose.t[0] = (**position)[0];
    pose.t[1] = (**position)[1];
    pose.t[2] = (**position)[2];
  }
  return pose;
}

[[nodiscard]] Pose compose_pose(const Pose& outer, const Pose& inner) {
  Pose result;
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      result.r[row * 3 + column] = outer.r[row * 3] * inner.r[column] +
                                   outer.r[row * 3 + 1] * inner.r[3 + column] +
                                   outer.r[row * 3 + 2] * inner.r[6 + column];
    }
    result.t[row] = outer.r[row * 3] * inner.t[0] + outer.r[row * 3 + 1] * inner.t[1] +
                    outer.r[row * 3 + 2] * inner.t[2] + outer.t[row];
  }
  return result;
}

/// Standard look-at view matrix (row-vector convention, matching Mat4).
[[nodiscard]] Mat4 make_look_at(const std::array<double, 3>& eye,
                                const std::array<double, 3>& target,
                                const std::array<double, 3>& up) {
  std::array<double, 3> forward{target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
  const double forward_length =
      std::sqrt(forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2]);
  if (forward_length > 1e-9) {
    forward = {forward[0] / forward_length, forward[1] / forward_length,
               forward[2] / forward_length};
  }
  std::array<double, 3> right{forward[1] * up[2] - forward[2] * up[1],
                             forward[2] * up[0] - forward[0] * up[2],
                             forward[0] * up[1] - forward[1] * up[0]};
  const double right_length =
      std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
  if (right_length > 1e-9) {
    right = {right[0] / right_length, right[1] / right_length, right[2] / right_length};
  }
  const std::array<double, 3> true_up{right[1] * forward[2] - right[2] * forward[1],
                                      right[2] * forward[0] - right[0] * forward[2],
                                      right[0] * forward[1] - right[1] * forward[0]};
  Mat4 view;
  view.m[0] = static_cast<float>(right[0]);
  view.m[4] = static_cast<float>(right[1]);
  view.m[8] = static_cast<float>(right[2]);
  view.m[1] = static_cast<float>(true_up[0]);
  view.m[5] = static_cast<float>(true_up[1]);
  view.m[9] = static_cast<float>(true_up[2]);
  view.m[2] = static_cast<float>(-forward[0]);
  view.m[6] = static_cast<float>(-forward[1]);
  view.m[10] = static_cast<float>(-forward[2]);
  view.m[12] = static_cast<float>(-(right[0] * eye[0] + right[1] * eye[1] + right[2] * eye[2]));
  view.m[13] = static_cast<float>(
      -(true_up[0] * eye[0] + true_up[1] * eye[1] + true_up[2] * eye[2]));
  view.m[14] = static_cast<float>(forward[0] * eye[0] + forward[1] * eye[1] + forward[2] * eye[2]);
  return view;
}

/// Canonical perspective projection; ``w`` ends up as the view depth, which is
/// what the software rasteriser interpolates for its depth test.
[[nodiscard]] Mat4 make_perspective(double fov_y_radians, double aspect, double near_plane,
                                    double far_plane) {
  const double f = 1.0 / std::tan(0.5 * fov_y_radians);
  Mat4 projection;
  projection.m[0] = static_cast<float>(f / aspect);
  projection.m[5] = static_cast<float>(f);
  projection.m[10] = static_cast<float>((far_plane + near_plane) / (near_plane - far_plane));
  projection.m[11] = -1.0F;
  projection.m[14] = static_cast<float>((2.0 * far_plane * near_plane) / (near_plane - far_plane));
  projection.m[15] = 0.0F;  // w row is (0, 0, -1, 0); the identity default would add 1
  return projection;
}

}  // namespace dao::viewer
