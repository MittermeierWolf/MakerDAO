// common viewer module implementation.
#include "viewer/common.hpp"

namespace dao::viewer {
/// Area world is Z-up; part skeletons are authored Y-up.
[[nodiscard]] std::string lower_text(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

[[nodiscard]] std::optional<std::vector<std::byte>> read_file_bytes(
    const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return std::nullopt;
  }
  input.seekg(0, std::ios::end);
  const auto size = input.tellg();
  input.seekg(0, std::ios::beg);
  if (size <= 0) {
    return std::vector<std::byte>{};
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!input) {
    return std::nullopt;
  }
  return bytes;
}

[[nodiscard]] std::array<double, 4> quat_mul_xyzw(const std::array<double, 4>& a,
                                                 const std::array<double, 4>& b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
          a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
          a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

/// Slerp between the identity rotation and ``q`` by ``weight`` (ComposeAdditiveRotation).
[[nodiscard]] std::array<double, 4> quat_scale_delta(const std::array<double, 4>& q,
                                                     double weight) {
  double dot = q[3];
  std::array<double, 4> delta = q;
  if (dot < 0.0) {
    dot = -dot;
    for (double& component : delta) {
      component = -component;
    }
  }
  dot = std::clamp(dot, -1.0, 1.0);
  double s0 = 1.0 - weight;
  double s1 = weight;
  if (dot < 0.9995) {
    const double theta = std::acos(dot);
    const double sin_theta = std::sin(theta);
    s0 = std::sin((1.0 - weight) * theta) / sin_theta;
    s1 = std::sin(weight * theta) / sin_theta;
  }
  std::array<double, 4> scaled{s1 * delta[0], s1 * delta[1], s1 * delta[2],
                               s0 + s1 * delta[3]};
  const double norm = std::sqrt(scaled[0] * scaled[0] + scaled[1] * scaled[1] +
                                 scaled[2] * scaled[2] + scaled[3] * scaled[3]);
  if (norm > 1e-12) {
    for (double& component : scaled) {
      component /= norm;
    }
  }
  return scaled;
}

[[nodiscard]] std::array<double, 3> rotate_vector(const std::array<double, 4>& q,
                                                const std::array<double, 3>& v) {
  const double x = q[0];
  const double y = q[1];
  const double z = q[2];
  const double w = q[3];
  double cx = y * v[2] - z * v[1];
  double cy = z * v[0] - x * v[2];
  double cz = x * v[1] - y * v[0];
  cx += w * v[0];
  cy += w * v[1];
  cz += w * v[2];
  return {v[0] + 2.0 * (y * cz - z * cy), v[1] + 2.0 * (z * cx - x * cz),
          v[2] + 2.0 * (x * cy - y * cx)};
}

}  // namespace dao::viewer
