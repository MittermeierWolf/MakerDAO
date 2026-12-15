#include "dao/world/trigger_volume.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "dao/physics/pose.hpp"

namespace dao::world {

std::vector<TriggerVolume> read_trigger_volumes(const AreaObjects& area) {
  std::vector<TriggerVolume> volumes;
  for (std::size_t index = 0; index < area.objects.size(); ++index) {
    const auto& object = area.objects[index];
    if (object.kind != "trigger" || object.geometry.size() < 3) {
      continue;
    }
    if (!object.tag.has_value() || object.tag->empty() || !object.template_resref.has_value() ||
        object.template_resref->empty()) {
      continue;
    }
    TriggerVolume volume;
    volume.tag = *object.tag;
    volume.template_resref = *object.template_resref;
    volume.object_index = index;
    volume.position = object.position;
    volume.orientation = object.orientation;
    volume.polygon.reserve(object.geometry.size());
    for (const auto& point : object.geometry) {
      volume.polygon.push_back({point[0], point[1]});
    }
    volumes.push_back(std::move(volume));
  }
  return volumes;
}

bool trigger_contains(const TriggerVolume& volume, double x, double y) {
  if (volume.polygon.size() < 3) {
    return false;
  }
  const auto pose = physics::pose_from(&volume.position, &volume.orientation, 1.0);
  const double dx = x - volume.position[0];
  const double dy = y - volume.position[1];
  // Local coordinates are R^T * delta (the pose stores row-major R in [0..8]).
  const double lx = pose[0] * dx + pose[3] * dy;
  const double ly = pose[1] * dx + pose[4] * dy;
  bool inside = false;
  const std::size_t count = volume.polygon.size();
  for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
    const auto& a = volume.polygon[j];
    const auto& b = volume.polygon[i];
    if ((a[1] > ly) != (b[1] > ly)) {
      const double cross_x = a[0] + (ly - a[1]) / (b[1] - a[1]) * (b[0] - a[0]);
      if (lx < cross_x) {
        inside = !inside;
      }
    }
  }
  return inside;
}

}  // namespace dao::world
