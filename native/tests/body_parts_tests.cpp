#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/world/appearance.hpp"
#include "dao/world/body_parts.hpp"

using dao::world::Appearance;
using dao::world::head_variation;
using dao::world::table_candidates;
using dao::world::Variation;

namespace {

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void test_mesh_names() {
  Variation robe;
  robe.label = "Robe, Chantry";
  robe.slot = "rob";
  robe.code = "cha";
  robe.suffix = "a";
  CHECK(robe.mesh_base("hf") == "hf_rob_chaa");
  const auto names = robe.mesh_names("hf");
  CHECK(names.size() == 3);
  CHECK(names[0] == "hf_rob_chaa_0.mmh");
  CHECK(names[2] == "hf_rob_chaa_3.mmh");
}

void test_table_candidates() {
  const auto clothing = table_candidates("gen_im_cth_cha_a00");
  CHECK(clothing.size() == 1 && clothing.front() == "clothing_variation.gda");

  const auto boots = table_candidates("gen_im_arm_bot_lgt_ltr");
  CHECK(!boots.empty() && boots.front() == "boots_light_variation.gda");
  CHECK(boots.back() == "boots_mage_variation.gda");

  CHECK(table_candidates("gen_im_wep_mel_dag_enc").empty());
  CHECK(table_candidates("short").empty());
}

void test_head_variation() {
  Appearance human{15, "Human", "", "HED_DCPa"};
  const auto head = head_variation(human);
  CHECK(head.has_value());
  CHECK(head->slot == "hed");
  CHECK(head->code == "dcp");
  CHECK(head->suffix == "a");
  CHECK(head->mesh_base("hm") == "hm_hed_dcpa");

  CHECK(!head_variation(Appearance{1, "Blank Model", "", ""}).has_value());
  CHECK(!head_variation(Appearance{2, "Short", "", "HED"}).has_value());
}

}  // namespace

int main() {
  try {
    test_mesh_names();
    test_table_candidates();
    test_head_variation();
    std::cout << "body part tests passed\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "body part tests failed: " << error.what() << '\n';
    return 1;
  }
}
