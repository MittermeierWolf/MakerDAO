#include "dao/physics/pose.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace dao::physics {

Pose compose(const Pose& outer, const Pose& inner) {
  const auto& a = outer;
  const auto& b = inner;
  return {
      a[0] * b[0] + a[1] * b[3] + a[2] * b[6],
      a[0] * b[1] + a[1] * b[4] + a[2] * b[7],
      a[0] * b[2] + a[1] * b[5] + a[2] * b[8],
      a[3] * b[0] + a[4] * b[3] + a[5] * b[6],
      a[3] * b[1] + a[4] * b[4] + a[5] * b[7],
      a[3] * b[2] + a[4] * b[5] + a[5] * b[8],
      a[6] * b[0] + a[7] * b[3] + a[8] * b[6],
      a[6] * b[1] + a[7] * b[4] + a[8] * b[7],
      a[6] * b[2] + a[7] * b[5] + a[8] * b[8],
      a[0] * b[9] + a[1] * b[10] + a[2] * b[11] + a[9],
      a[3] * b[9] + a[4] * b[10] + a[5] * b[11] + a[10],
      a[6] * b[9] + a[7] * b[10] + a[8] * b[11] + a[11],
  };
}

std::vector<float> transform_points(std::span<const float> points, const Pose& pose) {
  std::vector<float> result(points.size());
  for (std::size_t index = 0; index + 2 < points.size(); index += 3) {
    const double x = points[index];
    const double y = points[index + 1];
    const double z = points[index + 2];
    result[index] = static_cast<float>(pose[0] * x + pose[1] * y + pose[2] * z + pose[9]);
    result[index + 1] = static_cast<float>(pose[3] * x + pose[4] * y + pose[5] * z + pose[10]);
    result[index + 2] = static_cast<float>(pose[6] * x + pose[7] * y + pose[8] * z + pose[11]);
  }
  return result;
}

std::array<double, 9> quaternion_matrix(const std::array<double, 4>* orientation) {
  if (orientation == nullptr) {
    return {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
  }
  double x = (*orientation)[0];
  double y = (*orientation)[1];
  double z = (*orientation)[2];
  double w = (*orientation)[3];
  const double length = std::sqrt(x * x + y * y + z * z + w * w);
  if (length == 0.0) {
    return {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
  }
  x /= length;
  y /= length;
  z /= length;
  w /= length;
  return {
      1.0 - 2.0 * (y * y + z * z),
      2.0 * (x * y - z * w),
      2.0 * (x * z + y * w),
      2.0 * (x * y + z * w),
      1.0 - 2.0 * (x * x + z * z),
      2.0 * (y * z - x * w),
      2.0 * (x * z - y * w),
      2.0 * (y * z + x * w),
      1.0 - 2.0 * (x * x + y * y),
  };
}

Pose pose_from(const std::array<double, 3>* position, const std::array<double, 4>* orientation,
               double scale) {
  const auto rotation = quaternion_matrix(orientation);
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  if (position != nullptr) {
    x = (*position)[0];
    y = (*position)[1];
    z = (*position)[2];
  }
  return {
      rotation[0] * scale, rotation[1] * scale, rotation[2] * scale,
      rotation[3] * scale, rotation[4] * scale, rotation[5] * scale,
      rotation[6] * scale, rotation[7] * scale, rotation[8] * scale,
      x,                  y,                  z,
  };
}

}  // namespace dao::physics
