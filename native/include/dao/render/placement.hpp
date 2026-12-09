#pragma once

#include <array>

#include "dao/render/render.hpp"

namespace dao::render {

/// Rigid transform for an area-placed object: rotation from the ``(x, y, z, w)``
/// quaternion, then translation. The world is Z-up, so the quaternion is applied
/// as-is; callers that render Y-up meshes compose their own axis swap.
[[nodiscard]] Mat4 placement_matrix(const std::array<double, 3>& position,
                                    const std::array<double, 4>& orientation);

}  // namespace dao::render
