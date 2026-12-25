#pragma once
// common viewer module.
#include "viewer/support.hpp"

namespace dao::viewer {
/// Area world is Z-up; part skeletons are authored Y-up.
[[nodiscard]] std::string lower_text(std::string text);


[[nodiscard]] std::optional<std::vector<std::byte>> read_file_bytes(
    const std::filesystem::path& path);


[[nodiscard]] std::array<double, 4> quat_mul_xyzw(const std::array<double, 4>& a,
                                                 const std::array<double, 4>& b);

/// Slerp between the identity rotation and ``q`` by ``weight`` (ComposeAdditiveRotation).
[[nodiscard]] std::array<double, 4> quat_scale_delta(const std::array<double, 4>& q,
                                                     double weight);


[[nodiscard]] std::array<double, 3> rotate_vector(const std::array<double, 4>& q,
                                                const std::array<double, 3>& v);

}  // namespace dao::viewer
