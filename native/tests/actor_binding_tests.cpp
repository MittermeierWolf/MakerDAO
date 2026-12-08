#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/world/actor_binding.hpp"
#include "dao/world/appearance.hpp"

using dao::content::variant_candidates;
using dao::world::Appearance;
using dao::world::AppearanceTable;
using dao::world::classify_actor;
using dao::world::looks_like_object_tag;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void test_role_slots() {
  const auto player = classify_actor("PLAYER");
  CHECK(player.first && *player.first == "PLAYER");
  CHECK(!player.second);

  const auto camera = classify_actor("Primary Camera");
  CHECK(camera.first && *camera.first == "PRIMARY CAMERA");

  const auto henchman = classify_actor("HENCHMAN 3");
  CHECK(henchman.first && *henchman.first == "HENCHMAN 3");
  CHECK(!henchman.second);
}

void test_prefixed_and_bare_tags() {
  const auto dog = classify_actor("HENCH:gen00fl_dog");
  CHECK(dog.first && *dog.first == "HENCH");
  CHECK(dog.second && *dog.second == "gen00fl_dog");

  const auto placed = classify_actor("urn200cr_cultist_patrol_1");
  CHECK(!placed.first);
  CHECK(placed.second && *placed.second == "urn200cr_cultist_patrol_1");

  const auto trimmed = classify_actor("  HENCH: gen00fl_dog ");
  CHECK(trimmed.second && *trimmed.second == "gen00fl_dog");
}

void test_object_tag_shape() {
  CHECK(looks_like_object_tag("gen00fl_dog"));
  CHECK(looks_like_object_tag("urn200cr_patrol"));
  CHECK(looks_like_object_tag("ntb100_zathrian_lady"));
  CHECK(!looks_like_object_tag("final"));
  CHECK(!looks_like_object_tag("bottle_pass1"));
  CHECK(!looks_like_object_tag("Camera 2"));
}

void test_variant_order() {
  const auto plain = variant_candidates("x.msh");
  CHECK(plain.size() == 1 && plain.front() == "x.msh");

  const auto female = variant_candidates("hm_head.msh", "female");
  CHECK(female.size() == 2);
  CHECK(female.front() == "hm_head_f.msh");
  CHECK(female.back() == "hm_head.msh");

  const auto low = variant_candidates("tree.msh", std::nullopt, "low");
  CHECK(low.size() == 3);
  CHECK(low[0] == "tree_ll.msh");
  CHECK(low[1] == "tree_lowlod.msh");
  CHECK(low[2] == "tree.msh");

  const auto both = variant_candidates("tree.msh", "m", "lowest");
  CHECK(both.size() == 6);
  CHECK(both[0] == "tree_ll_m.msh");
  CHECK(both[5] == "tree.msh");
}

void test_appearance_table() {
  AppearanceTable table(std::vector<Appearance>{
      Appearance{63, "Cat", "C_CATa"},
      Appearance{35, "Dog, Party Member", "C_DOGa"},
      Appearance{1, "Blank Model", ""},
  });
  CHECK(table.size() == 3);
  const auto* dog = table.lookup(35);
  CHECK(dog != nullptr && dog->model == "C_DOGa");
  CHECK(table.lookup(999) == nullptr);
  const auto meshes = dog->mesh_names();
  CHECK(meshes.size() == 4 && meshes[0] == "C_DOGa_0.mmh" && meshes[3] == "C_DOGa_3.mmh");
}

}  // namespace

int main() {
  try {
    test_role_slots();
    test_prefixed_and_bare_tags();
    test_object_tag_shape();
    test_variant_order();
    test_appearance_table();
    std::cout << "actor binding tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "actor binding tests failed: " << error.what() << '\n';
    return 1;
  }
}
