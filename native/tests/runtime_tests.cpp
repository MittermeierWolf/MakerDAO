#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "dao/runtime/runtime.hpp"

namespace {

namespace fs = std::filesystem;
using dao::gff3::Value;
using dao::runtime::Runtime;
using dao::runtime::RuntimeConfig;
using dao::runtime::RuntimeSetupError;
using dao::world::AreaObject;
using dao::world::AreaObjectCounts;
using dao::world::AreaObjects;
using dao::world::AreaScene;
using dao::world::AreaVariable;
using dao::world::NavigationGrid;
using dao::world::RoomLayout;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

fs::path make_root(std::string_view name) {
  const auto root = fs::temp_directory_path() / std::string(name);
  std::error_code error;
  fs::remove_all(root, error);
  fs::create_directories(root);
  return fs::canonical(root);
}

void test_missing_root_is_rejected() {
  RuntimeConfig config;
  config.root = "surely-not-an-installation";
  bool rejected = false;
  try {
    Runtime runtime(config);
  } catch (const RuntimeSetupError& error) {
    rejected = std::string(error.what()).find("installation root not found") !=
               std::string::npos;
  }
  CHECK(rejected);
}

void test_campaign_path_and_describe() {
  const auto root = make_root("dao-runtime-tests-root");
  RuntimeConfig config;
  config.root = root;
  Runtime runtime(config);

  CHECK(runtime.campaign_path() == root / "modules" / "single player" / "singleplayer.cif");
  CHECK(!runtime.campaign().has_value());
  const auto text = runtime.describe_json(false);
  CHECK(text.find("\"root\":\"" + root.string() + "\"") != std::string::npos);
  CHECK(text.find("\"language\":null") != std::string::npos);
  CHECK(text.find("\"index_names\":null") != std::string::npos);
  CHECK(text.find("\"campaign\":null") != std::string::npos);
  CHECK(text.find("\"timings\":{}") != std::string::npos);

  std::error_code error;
  fs::remove_all(root, error);
}

void test_requires_campaign() {
  const auto root = make_root("dao-runtime-tests-requires");
  RuntimeConfig config;
  config.root = root;
  Runtime runtime(config);

  bool rejected = false;
  try {
    static_cast<void>(runtime.area_path("lak100d"));
  } catch (const RuntimeSetupError& error) {
    rejected = std::string(error.what()) ==
               "load a campaign before resolving area names";
  }
  CHECK(rejected);

  rejected = false;
  try {
    static_cast<void>(runtime.load_campaign());
  } catch (const RuntimeSetupError& error) {
    rejected = std::string(error.what()).find("campaign config not found") !=
               std::string::npos;
  }
  CHECK(rejected);

  std::error_code error;
  fs::remove_all(root, error);
}

AreaScene sample_scene() {
  AreaScene scene;
  scene.environment = "lak100d";
  scene.directory = fs::path("/install") / "packages" / "core" / "env" / "lak100d";
  scene.arl_path = scene.directory / "lak100d.arl";
  scene.layout.area_name = "arl100ar_redcliffe_village";
  scene.layout.layout_name = "Redcliffe";
  scene.layout.start_point_name = "start";
  scene.layout.skydome_model = "skydome";
  scene.layout.cutoff_height = -200;
  scene.layout.cutoff_enabled = true;

  NavigationGrid grid;
  grid.columns = 4;
  grid.rows = 3;
  grid.cell_size = 2.5;
  grid.clearance = 1.75;
  grid.base_position = std::array<double, 3>{-10.0, -20.0, 0.5};
  grid.normal = std::array<double, 3>{0.0, 0.0, 1.0};
  grid.data_count = 12;
  grid.height_count = 12;
  grid.room_id_count = 4;
  grid.link_count = 4;
  grid.link_id_count = 0;
  scene.navigation = std::move(grid);

  RoomLayout room;
  room.entry = "lak100d_room1.rml";
  room.position = std::array<double, 3>{1.0, 2.0, 3.0};
  room.orientation = std::array<double, 4>{0.0, 0.0, 0.0, 1.0};
  scene.rooms.push_back(room);

  return scene;
}

void test_area_scene_json() {
  const auto scene = sample_scene();
  const auto text = dao::runtime::area_scene_json(scene, false, false);
  CHECK(text.find("\"environment\":\"lak100d\"") != std::string::npos);
  CHECK(text.find("\"area\":\"arl100ar_redcliffe_village\"") != std::string::npos);
  CHECK(text.find("\"cutoff_height\":-200") != std::string::npos);
  CHECK(text.find("\"cutoff_enabled\":true") != std::string::npos);
  CHECK(text.find("\"cells\":12") != std::string::npos);
  CHECK(text.find("\"base_position\":[-10.0,-20.0,0.5]") != std::string::npos);
  CHECK(text.find("\"collision\":null") != std::string::npos);
  CHECK(text.find("\"room_list\"") == std::string::npos);

  const auto rooms = dao::runtime::area_scene_json(scene, true, false);
  CHECK(rooms.find("\"room_list\":[{\"entry\":\"lak100d_room1.rml\","
                   "\"position\":[1.0,2.0,3.0],"
                   "\"orientation\":[0.0,0.0,0.0,1.0],\"models\":0}]") !=
        std::string::npos);
}

void test_area_objects_json() {
  AreaObjects area;
  area.path = fs::path("/install/data/areas.rim");
  area.tag = "test_area";
  area.layout = "lak100d";
  area.music_preset = "music\\test";
  area.reverb_preset = "";
  area.no_teleport = true;
  area.north = 0;
  area.counts.creatures = 2;
  area.counts.placeables = 1;
  area.counts.triggers = 0;
  area.counts.waypoints = 0;
  area.counts.sounds = 0;
  area.counts.stages = 0;

  AreaVariable counter;
  counter.name = "AREA_COUNTER";
  counter.type = 1;
  counter.value.storage = std::int64_t{7};
  area.variables.push_back(counter);

  AreaVariable label;
  label.name = "AREA_LABEL";
  label.type = 3;
  label.value.storage = std::string("hello");
  area.variables.push_back(label);

  const auto text = dao::runtime::area_objects_json(area, false);
  CHECK(text.find("\"tag\":\"test_area\"") != std::string::npos);
  CHECK(text.find("\"reverb_preset\":\"\"") != std::string::npos);
  CHECK(text.find("\"no_teleport\":true") != std::string::npos);
  CHECK(text.find("\"counts\":{\"creature\":2,\"placeable\":1,\"trigger\":0,"
                  "\"waypoint\":0,\"sound\":0,\"stage\":0}") != std::string::npos);
  CHECK(text.find("\"object_count\":0") != std::string::npos);
  CHECK(text.find("{\"name\":\"AREA_COUNTER\",\"type\":1,\"value\":7}") !=
        std::string::npos);
  CHECK(text.find("{\"name\":\"AREA_LABEL\",\"type\":3,\"value\":\"hello\"}") !=
        std::string::npos);
}

void test_area_entry_appends_objects() {
  const auto scene = sample_scene();
  AreaObjects area;
  area.tag = "entry";
  const auto text = dao::runtime::area_entry_json(scene, &area, false, false);
  CHECK(text.find("\"environment\":\"lak100d\"") != std::string::npos);
  CHECK(text.find("\"objects\":{\"path\":null,\"tag\":\"entry\"") !=
        std::string::npos);
  CHECK(text.back() == '}');
}

void test_area_entry_appends_template_bindings() {
  const auto scene = sample_scene();
  dao::world::AreaTemplateBindings bindings;
  bindings.counts["unsupported_kind"] = 1;
  dao::world::AreaObjectTemplateBinding binding;
  binding.object_index = 0;
  binding.kind = "waypoint";
  binding.status = "unsupported_kind";
  bindings.bindings.push_back(binding);

  const auto text = dao::runtime::area_entry_json(scene, nullptr, false, false, &bindings);
  CHECK(text.find("\"object_templates\":{\"binding_count\":1") != std::string::npos);
  CHECK(text.find("\"status\":\"unsupported_kind\"") != std::string::npos);
}

void test_runtime_template_resolution_uses_shared_index() {
  const auto root = make_root("dao-runtime-template-tests");
  RuntimeConfig config;
  config.root = root;
  Runtime runtime(config);
  AreaObjects area;
  AreaObject waypoint;
  waypoint.kind = "waypoint";
  waypoint.template_resref = "waypoint_ref";
  area.objects.push_back(waypoint);

  const auto bindings = runtime.load_area_object_templates(area);

  CHECK(bindings.bindings.size() == 1);
  CHECK(bindings.bindings[0].status == "unsupported_kind");
  CHECK(runtime.timings().contains("templates"));
  CHECK(runtime.describe_json(false).find("\"index_names\":0") != std::string::npos);
  std::error_code error;
  fs::remove_all(root, error);
}

}  // namespace

int main() {
  try {
    test_missing_root_is_rejected();
    test_campaign_path_and_describe();
    test_requires_campaign();
    test_area_scene_json();
    test_area_objects_json();
    test_area_entry_appends_objects();
    test_area_entry_appends_template_bindings();
    test_runtime_template_resolution_uses_shared_index();
    std::cout << "runtime tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "runtime tests failed: " << exception.what() << '\n';
    return 1;
  }
}
