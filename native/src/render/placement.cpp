#include "dao/render/placement.hpp"

namespace dao::render {

Mat4 placement_matrix(const std::array<double, 3>& position,
                      const std::array<double, 4>& orientation) {
  const double x = orientation[0];
  const double y = orientation[1];
  const double z = orientation[2];
  const double w = orientation[3];
  const double length = x * x + y * y + z * z + w * w;
  Mat4 matrix;
  if (!(length > 0.0)) {
    matrix.m[12] = static_cast<float>(position[0]);
    matrix.m[13] = static_cast<float>(position[1]);
    matrix.m[14] = static_cast<float>(position[2]);
    return matrix;
  }
  const double scale = 1.0 / length;
  const double xx = x * x * scale;
  const double yy = y * y * scale;
  const double zz = z * z * scale;
  const double xy = x * y * scale;
  const double xz = x * z * scale;
  const double yz = y * z * scale;
  const double wx = w * x * scale;
  const double wy = w * y * scale;
  const double wz = w * z * scale;

  // Column-major, matching Mat4 and the vertex shader.
  matrix.m[0] = static_cast<float>(1.0 - 2.0 * (yy + zz));
  matrix.m[1] = static_cast<float>(2.0 * (xy + wz));
  matrix.m[2] = static_cast<float>(2.0 * (xz - wy));
  matrix.m[4] = static_cast<float>(2.0 * (xy - wz));
  matrix.m[5] = static_cast<float>(1.0 - 2.0 * (xx + zz));
  matrix.m[6] = static_cast<float>(2.0 * (yz + wx));
  matrix.m[8] = static_cast<float>(2.0 * (xz + wy));
  matrix.m[9] = static_cast<float>(2.0 * (yz - wx));
  matrix.m[10] = static_cast<float>(1.0 - 2.0 * (xx + yy));
  matrix.m[12] = static_cast<float>(position[0]);
  matrix.m[13] = static_cast<float>(position[1]);
  matrix.m[14] = static_cast<float>(position[2]);
  return matrix;
}

}  // namespace dao::render
