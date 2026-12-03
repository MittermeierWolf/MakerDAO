#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "dao/gff3/gff3.hpp"
#include "dao/world/area_objects.hpp"

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

using dao::gff3::Field3;
using dao::gff3::FieldType;
using dao::gff3::GFF3File;
using dao::gff3::Struct3;
using dao::gff3::StructPtr;
using dao::gff3::Value;

Value text_value(std::string value) { return Value{std::move(value)}; }
Value int_value(std::int64_t value) { return Value{value}; }
Value double_value(double value) { return Value{value}; }

void add(Struct3& value, std::string label, Value field) {
  value.fields.push_back(Field3{FieldType::byte, std::move(label), std::move(field)});
}

void add_int(Struct3& value, std::string label, std::int64_t number) {
  add(value, std::move(label), int_value(number));
}

void add_text(Struct3& value, std::string label, std::string text) {
  add(value, std::move(label), text_value(std::move(text)));
}

void add_object_position(Struct3& value, double x, double y, double z) {
  add(value, "XPosition", double_value(x));
  add(value, "YPosition", double_value(y));
  add(value, "ZPosition", double_value(z));
  add(value, "XOrientation", double_value(0.0));
  add(value, "YOrientation", double_value(0.0));
  add(value, "ZOrientation", double_value(0.1));
  add(value, "WOrientation", double_value(0.99));
}

StructPtr make_struct(std::uint32_t index) {
  auto value = std::make_shared<Struct3>();
  value->index = index;
  return value;
}

GFF3File make_file() {
  auto root = make_struct(0);
  add_text(*root, "Tag", "test_area");
  add_text(*root, "Layout", "lak100d");
  add_text(*root, "MusicPreset", "music\\ARL_Eamon_village_day");
  add_text(*root, "ReverbPreset", "");
  add_int(*root, "NoTeleport", 1);
  add_int(*root, "North", 0);

  auto creature = make_struct(1);
  add_text(*creature, "TemplateResRef", "arl150cr_lloyd");
  add_text(*creature, "Tag", "arl150cr_lloyd");
  add_object_position(*creature, 255.8, 289.5, 1.9);
  add_int(*creature, "Active", 0);

  auto placeable = make_struct(2);
  add_text(*placeable, "TemplateResRef", "arl100ip_door_kaitlyn");
  add_object_position(*placeable, 270.0, 272.2, 2.2);
  add_int(*placeable, "Active", 1);
  add_int(*placeable, "RoomID1", 262147);

  auto trigger = make_struct(3);
  add_text(*trigger, "TemplateResRef", "arl100tr_tomas_bridge");
  add_object_position(*trigger, 300.5, 400.3, 43.1);
  add_int(*trigger, "Active", 1);

  auto waypoint = make_struct(4);
  add_object_position(*waypoint, 279.0, 398.4, 39.7);
  add_int(*waypoint, "Group", 2);

  auto sound = make_struct(5);
  add_text(*sound, "Sound", "global_amb_glo/exterior_ambience/3d_placeables/waterwheel_em");
  add_object_position(*sound, 298.3, 321.1, 4.0);
  add_int(*sound, "Active", 1);

  add(*root, "CreatureList", Value{std::vector<StructPtr>{creature}});
  add(*root, "PlaceableList", Value{std::vector<StructPtr>{placeable}});
  add(*root, "TriggerList", Value{std::vector<StructPtr>{trigger}});
  add(*root, "WaypointList", Value{std::vector<StructPtr>{waypoint}});
  add(*root, "SoundList", Value{std::vector<StructPtr>{sound}});
  add(*root, "StageList", Value{std::vector<StructPtr>{}});

  auto variable = make_struct(6);
  add_text(*variable, "Name", "AREA_COUNTER_1");
  add_int(*variable, "Type", 1);
  add_int(*variable, "Value", 0);
  add(*root, "VarTable", Value{std::vector<StructPtr>{variable}});

  GFF3File file;
  file.header.file_type = "ARE";
  file.header.version = "V3.2";
  file.root = root;
  return file;
}

void test_metadata() {
  const auto area = dao::world::parse_area_objects(make_file());
  CHECK(area.tag == "test_area");
  CHECK(area.layout == "lak100d");
  CHECK(area.music_preset == "music\\ARL_Eamon_village_day");
  CHECK(area.reverb_preset.has_value());
  CHECK(area.reverb_preset->empty());
  CHECK(area.no_teleport == true);
  CHECK(area.north == 0);
}

void test_counts_and_order() {
  const auto area = dao::world::parse_area_objects(make_file());
  CHECK(area.counts.creatures == 1);
  CHECK(area.counts.placeables == 1);
  CHECK(area.counts.triggers == 1);
  CHECK(area.counts.waypoints == 1);
  CHECK(area.counts.sounds == 1);
  CHECK(area.counts.stages == 0);
  CHECK(area.counts.total() == 5);
  CHECK(area.objects.size() == 5);

  CHECK(area.objects[0].kind == "creature");
  CHECK(area.objects[1].kind == "placeable");
  CHECK(area.objects[2].kind == "trigger");
  CHECK(area.objects[3].kind == "waypoint");
  CHECK(area.objects[4].kind == "sound");
}

void test_object_fields() {
  const auto area = dao::world::parse_area_objects(make_file());

  const auto& creature = area.objects[0];
  CHECK(creature.template_resref == "arl150cr_lloyd");
  CHECK(creature.tag == "arl150cr_lloyd");
  CHECK(creature.position[0] == 255.8);
  CHECK(creature.position[1] == 289.5);
  CHECK(creature.position[2] == 1.9);
  CHECK(creature.orientation[2] == 0.1);
  CHECK(creature.orientation[3] == 0.99);
  CHECK(creature.active == false);
  CHECK(!creature.room_id.has_value());

  const auto& placeable = area.objects[1];
  CHECK(placeable.room_id == 262147);
  CHECK(placeable.active == true);

  const auto& waypoint = area.objects[3];
  CHECK(!waypoint.template_resref.has_value());
  CHECK(waypoint.group == 2);
  CHECK(waypoint.position[0] == 279.0);

  const auto& sound = area.objects[4];
  CHECK(sound.sound ==
        "global_amb_glo/exterior_ambience/3d_placeables/waterwheel_em");
  CHECK(sound.active == true);
}

void test_variables() {
  const auto area = dao::world::parse_area_objects(make_file());
  CHECK(area.variables.size() == 1);
  CHECK(area.variables[0].name == "AREA_COUNTER_1");
  CHECK(area.variables[0].type == 1);
  const auto* value = std::get_if<std::int64_t>(&area.variables[0].value.storage);
  CHECK(value != nullptr);
  CHECK(*value == 0);
}

void test_missing_lists_are_empty() {
  auto root = make_struct(0);
  add_text(*root, "Tag", "empty");
  GFF3File file;
  file.header.file_type = "ARE";
  file.header.version = "V3.2";
  file.root = root;

  const auto area = dao::world::parse_area_objects(file);
  CHECK(area.tag == "empty");
  CHECK(area.objects.empty());
  CHECK(area.counts.total() == 0);
  CHECK(area.variables.empty());
}

void test_negative_zero_is_normalized() {
  auto root = make_struct(0);
  add_text(*root, "Tag", "zero");
  auto creature = make_struct(1);
  add(*creature, "XPosition", double_value(-0.0));
  add(*creature, "YPosition", int_value(0));
  add(*creature, "ZPosition", double_value(-0.0));
  add(*creature, "WOrientation", double_value(-0.0));
  add(*root, "CreatureList", Value{std::vector<StructPtr>{creature}});

  GFF3File file;
  file.header.file_type = "ARE";
  file.header.version = "V3.2";
  file.root = root;

  const auto area = dao::world::parse_area_objects(file);
  CHECK(area.objects.size() == 1);
  const auto& object = area.objects[0];
  CHECK(object.position[0] == 0.0);
  CHECK(!std::signbit(object.position[0]));
  CHECK(object.position[1] == 0.0);
  CHECK(object.position[2] == 0.0);
  CHECK(!std::signbit(object.position[2]));
  CHECK(!std::signbit(object.orientation[3]));
}

void test_non_are_is_rejected() {
  auto file = make_file();
  file.header.file_type = "UTP";
  bool rejected = false;
  try {
    static_cast<void>(dao::world::parse_area_objects(file));
  } catch (const dao::world::AreaObjectsError& error) {
    rejected = std::string(error.what()).find("not an ARE") != std::string::npos;
  }
  CHECK(rejected);
}

void test_object_list_type_is_checked() {
  auto file = make_file();
  add(*file.root, "CreatureList", int_value(1));
  bool rejected = false;
  try {
    static_cast<void>(dao::world::parse_area_objects(file));
  } catch (const dao::world::AreaObjectsError& error) {
    rejected = std::string(error.what()) == "CreatureList is not a list";
  }
  CHECK(rejected);
}

void test_missing_file_is_rejected() {
  bool rejected = false;
  try {
    static_cast<void>(dao::world::read_area_objects("surely-not-here.are"));
  } catch (const dao::world::AreaObjectsError&) {
    rejected = true;
  }
  CHECK(rejected);
}

}  // namespace

int main() {
  try {
    test_metadata();
    test_counts_and_order();
    test_object_fields();
    test_variables();
    test_missing_lists_are_empty();
    test_negative_zero_is_normalized();
    test_non_are_is_rejected();
    test_object_list_type_is_checked();
    test_missing_file_is_rejected();
    std::cout << "area object tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "area object tests failed: " << exception.what() << '\n';
    return 1;
  }
}
