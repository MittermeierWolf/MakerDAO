// Runtime object-state bridge tests: template metadata, health/dead state,
// geometric perception and saved group hostility.
#include <memory>
#include <string>
#include <vector>

#include "dao/content/plot_table.hpp"
#include "dao/content/savegame.hpp"
#include "dao/world/area_objects.hpp"
#include "dao/world/script_runner.hpp"
#include "test_support.hpp"

namespace {

using dao::content::GameState;
using dao::content::ObjectState;
using dao::content::SavedGroupHostility;
using dao::content::SaveGame;
using dao::world::AreaObject;
using dao::world::AreaObjects;

AreaObject creature(std::string tag, double x) {
  AreaObject object;
  object.kind = "creature";
  object.tag = std::move(tag);
  object.position = {x, 0.0, 0.0};
  return object;
}

void test_runtime_fields_health_and_perception() {
  AreaObjects area;
  auto dead = creature("dead", 0.0);
  dead.group = 1;
  dead.team_id = 2;
  dead.conversation = "dead.dlg";
  dead.health = 0;
  dead.max_health = 10;
  auto b = creature("b", 10.0);
  b.group = 1;
  b.team_id = 2;
  b.health = 5;
  b.max_health = 10;
  auto c = creature("c", 80.0);
  c.health = 5;
  c.max_health = 10;
  auto d = creature("d", 5.0);
  d.active = false;
  d.health = 5;
  d.max_health = 10;
  auto e = creature("e", 20.0);
  e.health = 5;
  e.max_health = 10;
  area.objects = {dead, b, c, d, e};

  auto objects = dao::world::build_area_script_objects(area);
  CHECK(objects.size() == 5);
  CHECK(!objects[0].alive);
  CHECK(objects[0].team_id == 2);
  CHECK(objects[0].group_id == 1);
  CHECK(objects[0].conversation == "dead.dlg");
  CHECK(objects[1].alive);
  CHECK(objects[3].active == false);
  // The dead source, inactive creature and >60 m creature are not perceived;
  // b (10 m) and e (20 m) see each other, c at 80 m sees neither.
  CHECK((objects[1].perceived == std::set<std::string>{"e"}));
  CHECK((objects[4].perceived == std::set<std::string>{"b"}));
  CHECK(objects[2].perceived.empty());

  // Refresh positions/active flags from area rows and recompute perception.
  area.objects[2].position = {15.0, 0.0, 0.0};
  area.objects[3].active = true;
  dao::world::refresh_area_script_objects(area, objects);
  CHECK((objects[2].perceived == std::set<std::string>{"b", "d", "e"}));
  CHECK((objects[1].perceived == std::set<std::string>{"c", "d", "e"}));
}

void test_dispatched_plot_flag_event_sets_named_flag() {
  auto table = std::make_shared<dao::content::PlotTable>();
  dao::content::PlotDefinition definition;
  definition.guid = "abc";
  definition.resref = "testplot";
  dao::content::PlotFlagDefinition flag;
  flag.flag_id = 5;
  flag.name = "FLAG";
  definition.flags.push_back(flag);
  table->entries["abc"] = definition;
  table->by_resref["testplot"] = "abc";
  dao::content::PlotState plots(table);

  dao::content::DispatchedEvent event;
  event.event_id = 27;
  event.object_tag = "PLAYER";
  event.target_tag = "PLAYER";
  event.param1 = 1;
  event.param2 = 1;
  event.string1 = "testplot";
  event.string2 = "FLAG";
  event.event_type = "xE";
  CHECK(dao::world::apply_plot_flag_event(plots, event));
  CHECK(plots.get_flag("abc", 5));
  event.param2 = 0;
  CHECK(dao::world::apply_plot_flag_event(plots, event));
  CHECK(!plots.get_flag("abc", 5));
  event.string2 = "NOT_DECLARED";
  CHECK(!dao::world::apply_plot_flag_event(plots, event));
}

void test_saved_group_hostility_seeds_vm_state() {
  SaveGame save;
  save.group_hostilities = {{1, {0}}, {2, {1}}};
  GameState state;
  dao::world::apply_save_group_hostility(state, save);
  CHECK(state.group_hostile(1, 0));
  CHECK(state.group_hostile(0, 1));
  CHECK(state.group_hostile(2, 1));
  CHECK(state.group_hostile(1, 2));
  CHECK(!state.group_hostile(0, 2));
}

}  // namespace

int main() {
  return dao::test::run("script-runner", [] {
    test_runtime_fields_health_and_perception();
    test_dispatched_plot_flag_event_sets_named_flag();
    test_saved_group_hostility_seeds_vm_state();
  });
}
