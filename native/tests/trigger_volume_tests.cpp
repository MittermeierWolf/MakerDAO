#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/world/trigger_volume.hpp"

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

using dao::world::AreaObject;
using dao::world::AreaObjects;
using dao::world::read_trigger_volumes;
using dao::world::trigger_contains;

AreaObjects area_with(const std::vector<AreaObject>& objects) {
  AreaObjects area;
  area.tag = "test_area";
  area.layout = "test_env";
  area.objects = objects;
  return area;
}

AreaObject square_trigger() {
  AreaObject object;
  object.kind = "trigger";
  object.tag = "test_trigger";
  object.template_resref = "test_tr";
  object.position = {10.0, 20.0, 5.0};
  object.orientation = {0.0, 0.0, 0.0, 1.0};
  object.geometry = {{{-1.0, -1.0, 0.0}, {1.0, -1.0, 0.0}, {1.0, 1.0, 0.5}, {-1.0, 1.0, 0.5}}};
  return object;
}

void test_skips_tagless_and_templateless_rows() {
  AreaObject marker = square_trigger();
  marker.tag.reset();
  marker.template_resref.reset();
  const auto area = area_with({square_trigger(), marker});
  const auto volumes = read_trigger_volumes(area);
  CHECK(volumes.size() == 1);
  CHECK(volumes[0].tag == "test_trigger");
  CHECK(volumes[0].object_index == 0);
  CHECK(volumes[0].polygon.size() == 4);
  CHECK(volumes[0].polygon[2][0] == 1.0);
  CHECK(volumes[0].polygon[2][1] == 1.0);
}

void test_contains_points_in_trigger_xy() {
  const auto area = area_with({square_trigger()});
  const auto volume = read_trigger_volumes(area)[0];
  CHECK(trigger_contains(volume, 10.5, 20.2));
  CHECK(!trigger_contains(volume, 12.0, 20.0));
  CHECK(!trigger_contains(volume, 10.0, 22.0));
}

void test_rotates_point_into_trigger_local_frame() {
  AreaObject rotated = square_trigger();
  const double half = std::sqrt(0.5);
  rotated.orientation = {0.0, 0.0, half, half};  // +90 degrees about Z
  const auto area = area_with({rotated});
  const auto volume = read_trigger_volumes(area)[0];
  // World +Y maps to local +X (inside); world +X maps to local -Y (outside past 1 m).
  CHECK(trigger_contains(volume, 10.0, 20.5));
  CHECK(!trigger_contains(volume, 11.5, 20.0));
}

}  // namespace

int main() {
  test_skips_tagless_and_templateless_rows();
  test_contains_points_in_trigger_xy();
  test_rotates_point_into_trigger_local_frame();
  return 0;
}
