// Hermetic save-game model tests (the real save corpus is checked by
// native/tools/compare_savegame.py).

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/savegame.hpp"

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

dao::content::SaveGame manual_save() {
  dao::content::SaveGame save;
  save.version_build = 13263;
  save.version_internal = 1;
  save.campaign_resource = "single player";
  save.party_leader_id = 42;
  save.selected_character_id = 42;
  save.money = 17;
  save.player.template_resref = "default_player";
  save.player.position = {1.0, 2.0, 3.0};
  save.player.orientation = {0.0, 0.0, 0.0, 1.0};
  save.player.object_id = 42;
  save.player.name = "Tester";
  save.player.name_strref = 7;
  save.player.active = true;
  save.player.appearance_type = 3;
  save.player.appearance_gender = 2;
  save.player.sound_set = "ss_pc_fdwarf_sultry";
  save.player.map_zoom = 1.0;
  save.player.time_played = 9;
  dao::content::SavedArea area;
  area.resref = "test_area";
  area.object_id = 5;
  area.placeables.push_back({"test_door",
                             {4.0, 5.0, 6.0},
                             {0.0, 0.0, 0.0, 1.0},
                             10,
                             2,
                             true,
                             true,
                             "",
                             false});
  area.area_map = {1, 0, 1};
  area.rooms_viewed = {3};
  save.areas.push_back(area);
  save.plot_flags.push_back({"BBBB", {2, 0, 0, 0}});
  save.plot_flags.push_back({"AAAA", {1, 0, 0, 0}});
  save.unread_codex = {"codex_b", "codex_a"};
  dao::content::SaveMetadata meta;
  meta.name = "Tester";
  meta.area_name = "Test Area";
  save.metadata = meta;
  return save;
}

void test_canonical_lines() {
  const auto lines = manual_save().canonical_lines();
  CHECK(lines.size() == 11);
  CHECK(lines[0] == "VERSION\t13263\t1\t0");
  CHECK(lines[1] == "CAMPAIGN\tsingle player");
  CHECK(lines[2] == "PARTY\t42\t42\t17\t2\t2\t0");
  CHECK(lines[3].rfind("PLAYER\tdefault_player\t1.000000,2.000000,3.000000\t", 0) == 0);
  CHECK(lines[4] == "META\t\tTest Area\t0\t0\t0\t0\t0\t0\tTester\t\t\t");
  CHECK(lines[5] == "PLOT\tAAAA\t1\t0\t0\t0");
  CHECK(lines[6] == "PLOT\tBBBB\t2\t0\t0\t0");
  CHECK(lines[7] == "CODEX\tcodex_a");
  CHECK(lines[8] == "CODEX\tcodex_b");
  CHECK(lines[9] == "AREA\ttest_area\t5\t1\t0\t0\t0\t0\t0\t1,0,1\t3");
  CHECK(lines[10] ==
        "PLACEABLE\ttest_door\t4.000000,5.000000,6.000000\t"
        "0.000000,0.000000,0.000000,1.000000\t10\t2\t1\t1\t\t0");
}

void test_plot_words_and_missing_area() {
  auto save = manual_save();
  CHECK(save.plot_words("aaaa") == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
  CHECK(save.plot_words("missing") == (std::array<std::uint32_t, 4>{0, 0, 0, 0}));
  dao::content::SaveGame empty;
  bool threw = false;
  try {
    static_cast<void>(empty.area());
  } catch (const dao::content::SaveGameError&) {
    threw = true;
  }
  CHECK(threw);
}

}  // namespace

int main() {
  try {
    test_canonical_lines();
    test_plot_words_and_missing_area();
  } catch (const std::exception& error) {
    std::cerr << "savegame tests failed: " << error.what() << '\n';
    return 1;
  }
  std::cout << "savegame tests passed\n";
  return 0;
}
