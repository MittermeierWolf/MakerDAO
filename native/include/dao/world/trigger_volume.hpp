#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "dao/world/area_objects.hpp"

namespace dao::world {

/// A placed trigger's volume: the ARE row's placement and the polygon from its
/// ``Geometry`` list. ``polygon`` is in the trigger's local XY frame, relative
/// to ``position``; the Z values in the ARE are the vertices' terrain heights
/// and are not part of containment (the volume is treated as a vertical prism).
struct TriggerVolume {
  std::string tag;
  std::string template_resref;
  std::size_t object_index = 0;  ///< index into ``AreaObjects::objects``
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 0.0};
  std::vector<std::array<double, 2>> polygon;
};

/// Collect the volumes of the placed triggers that can actually fire: those
/// with a polygon, a tag and a ``.utt`` template. The ARE also stores tagless,
/// template-less polygons (editor volumes with no script), which are skipped.
[[nodiscard]] std::vector<TriggerVolume> read_trigger_volumes(const AreaObjects& area);

/// Whether world point ``(x, y)`` lies inside the trigger polygon. The point is
/// rotated into the trigger's local frame by the inverse of ``orientation`` and
/// tested with an even-odd crossing test in XY.
[[nodiscard]] bool trigger_contains(const TriggerVolume& volume, double x, double y);

}  // namespace dao::world
