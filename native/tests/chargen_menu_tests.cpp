#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dao/content/chargen.hpp"
#include "dao/ui/chargen_menu.hpp"
#include "test_support.hpp"

namespace {

using dao::content::ChargenAbility;
using dao::content::ChargenAdjust;
using dao::content::ChargenAttribute;
using dao::content::ChargenBackground;
using dao::content::ChargenClass;
using dao::content::ChargenData;
using dao::content::ChargenDefaultNames;
using dao::content::ChargenDifficulty;
using dao::content::ChargenGender;
using dao::content::ChargenGuiType;
using dao::content::ChargenHeadPresetSet;
using dao::content::ChargenSoundSet;
using dao::content::ChargenRace;
using dao::ui::ChargenHitType;
using dao::ui::ChargenMenu;
using dao::ui::ChargenScreen;

ChargenData make_data() {
  ChargenData data;
  data.genders.push_back({1, "Male", "Male", "cg_ico_gender_male", true});
  data.genders.push_back({2, "Female", "Female", "cg_ico_gender_female", true});

  ChargenRace human;
  human.id = 3;
  human.label = "Human";
  human.name = "Human";
  human.description = "Humans are the most numerous.";
  human.adjust.strength = 1;
  human.adjust.dexterity = 1;
  human.adjust.cunning = 1;
  human.adjust.magic = 1;
  human.icon_male = "cg_ico_race_male_human";
  human.icon_female = "cg_ico_race_female_human";
  human.playable = true;
  ChargenRace elf;
  elf.id = 2;
  elf.label = "Elf";
  elf.name = "Elf";
  elf.description = "Elves are ancient.";
  elf.adjust.willpower = 2;
  elf.adjust.magic = 2;
  elf.icon_male = "cg_ico_race_male_elf";
  elf.icon_female = "cg_ico_race_female_elf";
  elf.playable = true;
  ChargenRace dwarf;
  dwarf.id = 1;
  dwarf.label = "Dwarf";
  dwarf.name = "Dwarf";
  dwarf.description = "Dwarves are stubborn.";
  dwarf.adjust.strength = 1;
  dwarf.adjust.constitution = 2;
  dwarf.ability1 = 3080;
  dwarf.icon_male = "cg_ico_race_male_dwarf";
  dwarf.icon_female = "cg_ico_race_female_dwarf";
  dwarf.playable = true;
  data.races = {human, elf, dwarf};

  ChargenClass warrior;
  warrior.id = 1;
  warrior.label = "Warrior";
  warrior.display_name = "Warrior";
  warrior.description = "Warriors are powerful fighters.";
  warrior.chargen_label = "Warrior";
  warrior.starting_ability1 = 4022;
  warrior.adjust.strength = 4;
  warrior.adjust.dexterity = 3;
  warrior.adjust.constitution = 3;
  warrior.player_class = true;
  ChargenClass mage;
  mage.id = 2;
  mage.label = "Wizard";
  mage.display_name = "Mage";
  mage.description = "Mages wield magic.";
  mage.chargen_label = "Mage";
  mage.starting_ability1 = 4023;
  mage.uses_mana = true;
  mage.adjust.willpower = 4;
  mage.adjust.magic = 5;
  mage.adjust.cunning = 1;
  mage.player_class = true;
  ChargenClass rogue;
  rogue.id = 3;
  rogue.label = "Rogue";
  rogue.display_name = "Rogue";
  rogue.description = "Rogues are quick.";
  rogue.chargen_label = "Rogue";
  rogue.starting_ability1 = 4020;
  rogue.starting_ability2 = 603;
  rogue.adjust.dexterity = 4;
  rogue.adjust.willpower = 2;
  rogue.adjust.cunning = 4;
  rogue.player_class = true;
  data.classes = {warrior, mage, rogue};

  auto make_bg = [](int id, const char* label) {
    ChargenBackground bg;
    bg.id = id;
    bg.label = label;
    return bg;
  };
  ChargenBackground dalish = make_bg(1, "Dalish");
  dalish.valid_race_elf = true;
  dalish.valid_class_warrior = true;
  dalish.valid_class_rogue = true;
  ChargenBackground commoner = make_bg(2, "Commoner");
  commoner.valid_race_dwarf = true;
  commoner.valid_class_warrior = true;
  commoner.valid_class_rogue = true;
  ChargenBackground city = make_bg(3, "City");
  city.valid_race_elf = true;
  city.valid_class_warrior = true;
  city.valid_class_rogue = true;
  ChargenBackground magi = make_bg(4, "Magi");
  magi.valid_race_elf = true;
  magi.valid_race_human = true;
  magi.valid_class_mage = true;
  ChargenBackground noble = make_bg(5, "Noble");
  noble.valid_race_human = true;
  noble.valid_race_dwarf = true;
  noble.valid_class_warrior = true;
  noble.valid_class_rogue = true;
  data.backgrounds = {dalish, commoner, city, magi, noble};

  data.attributes.push_back({1, "Strength", "Strength", "Strength description"});
  data.attributes.push_back({2, "Dexterity", "Dexterity", "Dexterity description"});
  data.attributes.push_back({3, "Willpower", "Willpower", "Willpower description"});
  data.attributes.push_back({4, "Magic", "Magic", "Magic description"});
  data.attributes.push_back({5, "Cunning", "Cunning", "Cunning description"});
  data.attributes.push_back({6, "Constitution", "Constitution", "Constitution description"});

  data.difficulties.push_back({0, "Casual", "Easy", "Easy description"});
  data.difficulties.push_back({1, "Normal", "Normal", "Normal description"});
  data.difficulties.push_back({2, "Hardcore", "Hard", "Hard description"});
  data.difficulties.push_back({3, "Nightmare", "Nightmare", "Nightmare description"});
  auto make_sound = [](int id, int gender, int race, const char* label, const char* sound_set) {
    ChargenSoundSet row;
    row.id = id;
    row.gender = gender;
    row.race = race;
    row.label = label;
    row.name = label;
    row.sound_set = sound_set;
    return row;
  };
  data.sound_sets.push_back(make_sound(6, 1, 3, "Wise", "ss_pc_mhuman_wise"));
  data.sound_sets.push_back(make_sound(7, 1, 3, "Cocky", "ss_pc_mhuman_cocky"));
  data.sound_sets.push_back(make_sound(1, 2, 3, "Wise", "ss_pc_fhuman_wise"));
  data.sound_sets.push_back(make_sound(4, 2, 3, "Sultry", "ss_pc_fhuman_sultry"));

  ChargenGuiType hidden;
  hidden.id = 12;
  hidden.label = "Hidden";
  hidden.name = "";
  ChargenGuiType skill;
  skill.id = 13;
  skill.label = "Skill";
  skill.name = "Skill";
  ChargenGuiType warrior_gui;
  warrior_gui.id = 101;
  warrior_gui.label = "Class: Warrior";
  warrior_gui.name = "Warrior";
  warrior_gui.required_ability = 4022;
  ChargenGuiType mage_gui;
  mage_gui.id = 102;
  mage_gui.label = "Class: Wizard";
  mage_gui.name = "Spells";
  mage_gui.required_ability = 4023;
  ChargenGuiType rogue_gui;
  rogue_gui.id = 103;
  rogue_gui.label = "Class: Rogue";
  rogue_gui.name = "Rogue";
  rogue_gui.required_ability = 4020;
  data.gui_types = {hidden, skill, warrior_gui, mage_gui, rogue_gui};

  auto make_ability = [](int id, int type, int gui, int prereq, const char* label, const char* name) {
    ChargenAbility ability;
    ability.id = id;
    ability.ability_type = type;
    ability.gui_type = gui;
    ability.prereq_ability = prereq;
    ability.label = label;
    ability.name = name;
    ability.icon = "skl_ico_test";
    ability.show_in_chargen = true;
    return ability;
  };
  data.abilities.push_back(make_ability(4002, 3, 12, 0, "TRAIT_HUMANOID", ""));
  data.abilities.push_back(make_ability(4022, 1, 12, 0, "HIDDEN_WARRIOR", ""));
  data.abilities.push_back(make_ability(4023, 2, 12, 0, "HIDDEN_WIZARD", ""));
  data.abilities.push_back(make_ability(4020, 1, 12, 0, "HIDDEN_ROGUE", ""));
  data.abilities.push_back(make_ability(100100, 3, 13, 4002, "COMBAT_TRAINING", "Combat Training"));
  data.abilities.push_back(make_ability(100101, 3, 13, 100100, "COMBAT_TRAINING_2", "Improved Combat Training"));
  data.abilities.push_back(make_ability(14, 1, 101, 4022, "POWERFUL", "Powerful"));
  data.abilities.push_back(make_ability(19, 1, 101, 4022, "PRECISE_STRIKING", "Precise Striking"));
  data.abilities.push_back(make_ability(20, 2, 102, 4023, "SPELL_TEST", "Spell Test"));
  data.abilities.push_back(make_ability(603, 1, 103, 4020, "DIRTY_FIGHTING", "Dirty Fighting"));

  data.default_names.push_back({3105, "Aedan", "Elissa", "Cousland"});
  data.default_names.push_back({1105, "Duran", "Daera", "Aeducan"});
  data.background_defaults.push_back({3105, 3, 1, 5, "Human, Noble Warrior", "bhn100ar", "start",
                                      "default_hm_noble.utc"});
  auto preset_set = [](const char* section, std::initializer_list<const char*> names) {
    ChargenHeadPresetSet set;
    set.section = section;
    for (const char* name : names) {
      set.presets.emplace_back(name);
    }
    return set;
  };
  data.head_presets.push_back(preset_set("human_male", {"HM_CPS_P01.mop", "HM_CPS_P02.mop",
                                                        "HM_CPS_P03.mop"}));
  data.head_presets.push_back(preset_set("human_female", {"HF_CPS_P01.mop", "HF_CPS_P02.mop"}));
  data.head_presets.push_back(preset_set("elf_male", {"EM_CPS_P01.mop", "EM_CPS_P02.mop"}));
  data.head_presets.push_back(preset_set("elf_female", {"EF_CPS_P01.mop"}));
  data.head_presets.push_back(preset_set("dwarf_male", {"DM_CPS_P01.mop"}));
  data.head_presets.push_back(preset_set("dwarf_female", {"DF_CPS_P01.mop", "DF_CPS_P02.mop"}));
  data.hair_presets = {
      preset_set("human_male", {"hm_har_blda_0", "hm_har_ha1a_0", "hm_har_hb4a_0"}),
      preset_set("human_female", {"hf_har_blda_0", "hf_har_ha3a_0"}),
      preset_set("elf_male", {"em_har_blda_0", "em_har_ha1a_0"}),
      preset_set("elf_female", {"ef_har_blda_0", "ef_har_ha3a_0"}),
      preset_set("dwarf_male", {"dm_har_blda_0", "dm_har_ha1a_0"}),
      preset_set("dwarf_female", {"df_har_blda_0", "df_har_ha3a_0"}),
  };
  data.beard_presets = {
      preset_set("human_male", {"", "hm_brd_b1a_0", "hm_brd_b2a_0"}),
      preset_set("dwarf_male", {"", "dm_brd_b1a_0", "dm_brd_b2a_0"}),
  };
  data.hair_colors = {"t3_har_wht", "t3_har_bln", "t3_har_dbr"};
  data.brow_stubble_colors = {"t1_stb_wht", "t1_stb_bln", "t1_stb_dbl"};
  data.skin_colors = {"t1_skn_001", "t1_skn_002"};
  data.skin_complexions = {"uh_hed_fema_0d", "uh_hed_masa_0d"};
  data.eye_colors = {"t3_eye_brn", "t3_eye_grn", "t3_eye_blu"};
  data.blush_makeup_colors = {"", "t1_mub_br1", "t1_mub_br2", "t1_mub_ro1"};
  data.eye_makeup_colors = {"", "t1_mue_bl1", "t1_mue_bl2"};
  data.lip_makeup_colors = {"", "t1_mul_pi1", "t1_mul_pi2"};
  data.tattoo_colors = {"T1_TAT_BLK", "T1_TAT_GRY", "T1_TAT_GRN"};
  data.tattoos = {"uh_tat_av1_0t"};
  data.strings.header_chargen = "Character Generation";
  data.strings.header_appearance = "Appearance and Voice";
  data.strings.header_attributes = "Attributes";
  data.strings.header_skills = "Skills";
  data.strings.header_spells = "Spells";
  data.strings.header_talents = "Talents";
  data.strings.next = "Next";
  data.strings.previous = "Previous";
  data.strings.play = "Play";
  data.strings.quick_play = "Quick Play";
  data.strings.clear = "Clear";
  return data;
}

void click_race_icon(ChargenMenu& menu, int row, int col) {
  menu.click(525.0 + col * 79.0 + 28.0, 113.0 + row * 103.0 + 28.0);
}
void click_next(ChargenMenu& menu) { menu.click(800.0, 735.0); }

void test_initial_state_and_selection() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  CHECK(menu.screen() == ChargenScreen::RaceGender);
  CHECK(menu.selected_gender() == 1);
  CHECK(menu.selected_race() == 3);
  CHECK(menu.selected_class() == 0);  // unselected
  CHECK(menu.selected_background() == 0);
  CHECK(!menu.next_enabled());
  CHECK(menu.character_name() == "Human");

  // Select Warrior; the first valid human warrior background is Noble.
  click_race_icon(menu, 2, 0);
  CHECK(menu.selected_class() == 1);
  CHECK(menu.selected_background() == 5);
  CHECK(menu.next_enabled());
  CHECK(menu.character_name() == "Aedan Cousland");

  // Female gender default name switches to the feminine given name.
  click_race_icon(menu, 0, 1);
  CHECK(menu.selected_gender() == 2);
  CHECK(menu.character_name() == "Elissa Cousland");
  click_race_icon(menu, 0, 0);
  CHECK(menu.selected_gender() == 1);
  CHECK(menu.character_name() == "Aedan Cousland");

  // Selecting Mage changes the auto-picked background to Magi. There is no
  // synthetic default-name row for human mage, so the race name is the
  // fallback.
  click_race_icon(menu, 2, 1);
  CHECK(menu.selected_class() == 2);
  CHECK(menu.selected_background() == 4);
  CHECK(menu.talent_points_remaining() == 2);
  CHECK(menu.attribute_total(4) == 16);  // human +1 magic, mage +5
  CHECK(menu.character_name() == "Human");

  // A dwarf cannot be a mage: switching to dwarf clears the invalid class.
  click_race_icon(menu, 1, 2);
  CHECK(menu.selected_race() == 1);
  CHECK(menu.selected_class() == 0);
  CHECK(menu.selected_background() == 0);
  CHECK(!menu.next_enabled());

  // Dwarf warrior can pick Noble or Commoner; clicking Warrior auto-picks the
  // first valid (Commoner, id 2) in backgrounds.gda order.
  click_race_icon(menu, 2, 0);
  CHECK(menu.selected_class() == 1);
  CHECK(menu.selected_background() == 2);
  CHECK(menu.next_enabled());

  // Elf warrior has Dalish and City; first by id is Dalish.
  click_race_icon(menu, 1, 1);
  CHECK(menu.selected_race() == 2);
  CHECK(menu.selected_class() == 1);
  CHECK(menu.selected_background() == 1);
}

void test_description_and_name_edit() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  // Description starts on the selected gender.
  CHECK(menu.selected_gender() == 1);

  // Clicking Race updates the description source; clicking the class changes
  // to the class text; name editing switches off default regeneration.
  click_race_icon(menu, 1, 0);
  CHECK(menu.selected_race() == 3);
  click_race_icon(menu, 2, 0);
  CHECK(menu.selected_class() == 1);
  CHECK(menu.selected_background() == 5);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  CHECK(menu.character_name() == "Aedan Cousland");
  menu.text_input("X");
  menu.key_backspace();
  menu.text_input("ion");
  CHECK(menu.character_name() == "Aedanion Cousland");
  // Changing the gender after editing keeps the edited name.
  menu.key_escape();
  click_race_icon(menu, 0, 1);
  CHECK(menu.selected_gender() == 2);
  CHECK(menu.character_name() == "Aedanion Cousland");
  (void)0;
}

void test_attributes_and_next_gating() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Attributes);
  CHECK(menu.attribute_points_remaining() == 5);
  CHECK(!menu.next_enabled());
  const int base_strength = menu.attribute_total(1);
  const int base_dex = menu.attribute_total(2);
  const int base_con = menu.attribute_total(6);
  CHECK(base_strength == 15);
  CHECK(base_dex == 14);
  CHECK(base_con == 13);
  CHECK(menu.attribute_modifier(1) == 5);

  // Plus on Dexterity: x = 605 + 188, row 1 => y = 154 + 36 + 20.
  for (int i = 0; i < 3; ++i) {
    menu.click(793.0, 154.0 + 36.0 + 20.0);
  }
  CHECK(menu.attribute_total(2) == base_dex + 3);
  CHECK(menu.attribute_points_remaining() == 2);
  CHECK(!menu.next_enabled());

  // Minus refunds one point.
  menu.click(741.0, 154.0 + 36.0 + 20.0);
  CHECK(menu.attribute_points_remaining() == 3);

  // Spend the remainder on Strength and Constitution; next enables at 0.
  menu.click(793.0, 154.0 + 20.0);
  menu.click(793.0, 154.0 + 5.0 * 36.0 + 20.0);
  menu.click(793.0, 154.0 + 5.0 * 36.0 + 20.0);
  CHECK(menu.attribute_points_remaining() == 0);
  CHECK(menu.next_enabled());
  CHECK(menu.attribute_total(1) == base_strength + 1);
  CHECK(menu.attribute_total(6) == base_con + 2);
  // Minus cannot go below zero spent.
  const int strength = menu.attribute_total(1);
  menu.click(741.0, 154.0 + 20.0);
  CHECK(menu.attribute_total(1) == strength - 1);
  menu.click(741.0, 154.0 + 20.0);
  CHECK(menu.attribute_total(1) == strength - 1);
}

void test_skills_and_talents() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  click_next(menu);
  // Spend all attribute points quickly.
  for (int i = 0; i < 5; ++i) {
    menu.click(793.0, 154.0 + 20.0);
  }
  CHECK(menu.next_enabled());
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Skills);
  CHECK(menu.skill_points_remaining() == 1);
  CHECK(!menu.next_enabled());
  const auto& skill_groups = menu.ability_groups();
  CHECK(!skill_groups[0].cells.empty());
  const auto cell = skill_groups[0].cells.front();
  CHECK(cell.ability_id == 100100);
  CHECK(cell.available);
  const double cx = 419.0 + 11.0 + cell.column * 66.0 + 21.0;
  const double cy = 162.0 + 37.0 + cell.chain_row * 62.0 + 8.0 + 21.0;
  menu.click(cx, cy);
  CHECK(menu.skill_points_remaining() == 0);
  CHECK(menu.next_enabled());
  // The second rank becomes available and the first is learned.
  CHECK(menu.ability_groups()[0].cells.size() == 2);
  CHECK(menu.ability_groups()[0].cells[0].have);
  // With no points left the next rank is visible but locked.
  CHECK(!menu.ability_groups()[0].cells[1].available);
  CHECK(menu.ability_groups()[0].cells[1].locked);

  // Clicking the newly learned ability refunds the point; the dependent next
  // rank locks again behind its prerequisite.
  menu.click(cx, cy);
  CHECK(menu.skill_points_remaining() == 1);
  CHECK(!menu.ability_groups()[0].cells[1].available);
  CHECK(!menu.next_enabled());
  menu.click(cx, cy);
  CHECK(menu.skill_points_remaining() == 0);

  // Clear refunds the purchased skill.
  menu.click(430.0, 650.0);
  CHECK(menu.skill_points_remaining() == 1);
  CHECK(!menu.next_enabled());
  menu.click(cx, cy);
  CHECK(menu.next_enabled());

  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::SpellsTalents);
  CHECK(menu.talent_points_remaining() == 2);
  CHECK(!menu.next_enabled());
  const auto& talent_groups = menu.ability_groups();
  CHECK(!talent_groups[1].cells.empty());
  const auto tcell = talent_groups[1].cells.front();
  CHECK(tcell.ability_id == 14);
  const double tx = 419.0 + 11.0 + tcell.column * 66.0 + 21.0;
  const double ty = 162.0 + 37.0 + tcell.chain_row * 62.0 + 8.0 + 21.0;
  menu.click(tx, ty);
  CHECK(menu.talent_points_remaining() == 1);
  CHECK(!menu.next_enabled());
  // Buy the second available talent in the same group.
  bool bought = false;
  for (const auto& talent : menu.ability_groups()[1].cells) {
    if (talent.available) {
      const double ux = 419.0 + 11.0 + talent.column * 66.0 + 21.0;
      const double uy = 162.0 + 37.0 + talent.chain_row * 62.0 + 8.0 + 21.0;
      menu.click(ux, uy);
      bought = true;
      break;
    }
  }
  CHECK(bought);
  CHECK(menu.talent_points_remaining() == 0);
  CHECK(menu.next_enabled());
  // Clear on the talent screen refunds both talent points.
  menu.click(430.0, 650.0);
  CHECK(menu.talent_points_remaining() == 2);
  CHECK(!menu.next_enabled());
}

void test_difficulty_dialog_and_selection() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  click_next(menu);
  for (int i = 0; i < 5; ++i) {
    menu.click(793.0, 154.0 + 20.0);
  }
  click_next(menu);
  const auto cell = menu.ability_groups()[0].cells.front();
  menu.click(419.0 + 11.0 + cell.column * 66.0 + 21.0,
             162.0 + 37.0 + cell.chain_row * 62.0 + 8.0 + 21.0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::SpellsTalents);
  for (int round = 0; round < 2; ++round) {
    for (const auto& talent : menu.ability_groups()[1].cells) {
      if (talent.available) {
        menu.click(419.0 + 11.0 + talent.column * 66.0 + 21.0,
                   162.0 + 37.0 + talent.chain_row * 62.0 + 8.0 + 21.0);
        break;
      }
    }
  }
  CHECK(menu.next_enabled());
  click_next(menu);
  CHECK(menu.difficulty_open());
  CHECK(menu.difficulty_id() == 1);
  // Open picker and choose Nightmare (index 3).
  menu.click(512.0, 365.0);
  CHECK(menu.difficulty_picker_open());
  menu.click(512.0, 380.0 + 3 * 26.0 + 12.0);
  CHECK(menu.difficulty_id() == 3);
  CHECK(!menu.difficulty_picker_open());
  // Cancel closes without starting.
  menu.click(620.0, 443.0);
  CHECK(!menu.difficulty_open());
  CHECK(!menu.start_pending());
  // Reopen, pick Normal, OK starts.
  click_next(menu);
  menu.click(512.0, 365.0);
  menu.click(512.0, 380.0 + 1 * 26.0 + 12.0);
  CHECK(menu.difficulty_id() == 1);
  menu.click(397.0, 443.0);
  CHECK(menu.start_pending());
  dao::ui::ChargenSelection selection;
  CHECK(menu.take_selection(selection));
  CHECK(selection.race_id == 3);
  CHECK(selection.class_id == 1);
  CHECK(selection.background_id == 5);
  CHECK(selection.difficulty_id == 1);
  CHECK(selection.name == "Aedan Cousland");
  CHECK(selection.learned_abilities.size() == 3);
  for (int id = 1; id <= 6; ++id) {
    CHECK(selection.attribute_total[static_cast<std::size_t>(id)] == menu.attribute_total(id));
  }
  CHECK(std::find(selection.abilities.begin(), selection.abilities.end(), 4001) !=
        selection.abilities.end());
  CHECK(std::find(selection.abilities.begin(), selection.abilities.end(), 4002) !=
        selection.abilities.end());
  CHECK(std::find(selection.abilities.begin(), selection.abilities.end(), 4022) !=
        selection.abilities.end());
  for (const int purchased : selection.learned_abilities) {
    CHECK(std::find(selection.abilities.begin(), selection.abilities.end(), purchased) !=
          selection.abilities.end());
  }
}

void test_appearance_presets() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);  // Warrior -> Noble
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  CHECK(menu.appearance_preset_count() == 3);
  CHECK(menu.appearance_preset_index() == 0);
  CHECK(menu.appearance_preset_name() == "HM_CPS_P01.mop");
  // Clicking the right selector arrow cycles forward; left wraps backwards
  // from the first preset to the last.
  menu.click(860.0, 103.0);
  CHECK(menu.appearance_preset_index() == 1);
  CHECK(menu.appearance_preset_name() == "HM_CPS_P02.mop");
  menu.click(600.0, 103.0);
  CHECK(menu.appearance_preset_index() == 0);
  menu.click(600.0, 103.0);
  CHECK(menu.appearance_preset_index() == 2);
  CHECK(menu.appearance_preset_name() == "HM_CPS_P03.mop");
  // Keyboard left/right cycles the preset; up/down changes the group row.
  menu.key_left();
  CHECK(menu.appearance_preset_index() == 1);
  menu.key_right();
  CHECK(menu.appearance_preset_index() == 2);
  menu.key_down();
  CHECK(menu.selected_appearance_group() == 1);
  menu.key_left();
  CHECK(menu.appearance_preset_index() == 2);  // non-Preset group placeholder
  menu.key_up();
  CHECK(menu.selected_appearance_group() == 0);
  // Changing gender resets to the first female preset and adjusts the count.
  menu.key_escape();
  click_race_icon(menu, 0, 1);
  click_next(menu);
  CHECK(menu.appearance_preset_count() == 2);
  CHECK(menu.appearance_preset_index() == 0);
  CHECK(menu.appearance_preset_name() == "HF_CPS_P01.mop");
  menu.click(860.0, 103.0);
  CHECK(menu.appearance_preset_name() == "HF_CPS_P02.mop");
  // Changing back to male resets index to the male first preset.
  menu.key_escape();
  click_race_icon(menu, 0, 0);
  click_next(menu);
  CHECK(menu.appearance_preset_name() == "HM_CPS_P01.mop");
  // The selection exposes the chosen morph resource.
  dao::ui::ChargenSelection selection;
  CHECK(menu.take_selection(selection));
  CHECK(selection.morph == "HM_CPS_P01.mop");
  CHECK(selection.sound_set == "ss_pc_mhuman_wise");
}

void test_appearance_voice_sets() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);  // Human male
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  CHECK(menu.appearance_voice_count() == 2);
  CHECK(menu.appearance_voice_index() == 0);
  CHECK(menu.appearance_voice_name() == "Wise");
  CHECK(menu.appearance_sound_set() == "ss_pc_mhuman_wise");
  // Selecting the Voice group shows/activates the sound-set list.
  menu.click(471.0, 86.0 + 9.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 9);
  menu.click(700.0, 86.0 + 30.0 + 12.0);  // second row
  CHECK(menu.appearance_voice_index() == 1);
  CHECK(menu.appearance_voice_name() == "Cocky");
  CHECK(menu.appearance_sound_set() == "ss_pc_mhuman_cocky");
  menu.click(650.0, 286.0 + 17.0);  // Test Voice
  CHECK(menu.consume_voice_preview());
  CHECK(!menu.consume_voice_preview());
  menu.key_left();
  CHECK(menu.appearance_voice_index() == 0);
  menu.key_right();
  CHECK(menu.appearance_voice_index() == 1);
  // Changing gender resets to the first voice for the new race/gender list.
  menu.key_escape();
  CHECK(menu.screen() == ChargenScreen::RaceGender);
  click_race_icon(menu, 0, 1);  // Human female
  click_next(menu);
  CHECK(menu.appearance_voice_count() == 2);
  CHECK(menu.appearance_voice_index() == 0);
  CHECK(menu.appearance_voice_name() == "Wise");
  menu.click(471.0, 86.0 + 9.0 * 34.0 + 16.0);
  menu.key_right();
  CHECK(menu.appearance_voice_name() == "Sultry");
  CHECK(menu.appearance_sound_set() == "ss_pc_fhuman_sultry");
  dao::ui::ChargenSelection selection;
  CHECK(menu.take_selection(selection));
  CHECK(selection.sound_set == "ss_pc_fhuman_sultry");
}

void test_appearance_portrait() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  std::vector<std::uint8_t> portrait(4U * 4U * 4U, 0);
  for (std::size_t i = 0; i < portrait.size(); i += 4) {
    portrait[i] = 220;
    portrait[i + 1] = 40;
    portrait[i + 2] = 30;
    portrait[i + 3] = 255;
  }
  menu.set_portrait(portrait, 4, 4);
  std::vector<std::uint8_t> overlay(1024U * 768U * 4U, 0);
  menu.render_overlay(overlay, 1024, 768, 1.0);
  const auto pixel = [&](int x, int y) -> const std::uint8_t* {
    return &overlay[static_cast<std::size_t>((y * 1024 + x) * 4)];
  };
  const auto* center = pixel(733, 546);
  CHECK(center[0] == 220 && center[1] == 40 && center[2] == 30 && center[3] == 255);
  // Live stage preview fills the flat left field up to the UI panel edge.
  std::vector<std::uint8_t> preview(4U * 4U * 4U, 0);
  for (std::size_t i = 0; i < preview.size(); i += 4) {
    preview[i] = 30;
    preview[i + 1] = 200;
    preview[i + 2] = 90;
    preview[i + 3] = 255;
  }
  menu.set_preview(preview, 4, 4);
  menu.render_overlay(overlay, 1024, 768, 1.0);
  const auto* body = pixel(200, 400);
  CHECK(body[0] == 30 && body[1] == 200 && body[2] == 90 && body[3] == 255);
  // Clearing removes the rendered portrait/preview again.
  menu.set_portrait({}, 0, 0);
  menu.set_preview({}, 0, 0);
  std::fill(overlay.begin(), overlay.end(), 0);
  menu.render_overlay(overlay, 1024, 768, 1.0);
  const auto* cleared = pixel(733, 546);
  CHECK(!(cleared[0] == 220 && cleared[1] == 40 && cleared[2] == 30));
  CHECK(!(pixel(200, 400)[1] == 200));
}

void test_appearance_portrait_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 8.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 8);
  const auto& defaults = menu.portrait_settings();
  CHECK_NEAR(defaults.pitch, -7.5, 1e-4);
  CHECK_NEAR(defaults.yaw, 23.5, 1e-4);
  CHECK_NEAR(defaults.distance, 0.675, 1e-4);
  CHECK_NEAR(defaults.horizontal, 0.007, 1e-4);
  CHECK_NEAR(defaults.vertical, 0.038, 1e-4);
  CHECK(defaults.background == 1);
  CHECK_NEAR(defaults.expression, 0.0, 1e-4);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + 0.5 * track_w, row_y(0));
  CHECK_NEAR(menu.portrait_settings().pitch, 0.0, 1e-4);
  menu.click(track_x + track_w, row_y(1));
  CHECK_NEAR(menu.portrait_settings().yaw, 45.0, 1e-4);
  menu.click(track_x, row_y(1));
  CHECK_NEAR(menu.portrait_settings().yaw, -45.0, 1e-4);
  menu.click(track_x + 0.5 * track_w, row_y(2));
  CHECK_NEAR(menu.portrait_settings().distance, 0.61, 1e-4);
  menu.click(track_x + track_w, row_y(5));
  CHECK(menu.portrait_settings().background == 20);
  menu.click(track_x, row_y(5));
  CHECK(menu.portrait_settings().background == 1);
  menu.click(track_x + 0.5 * track_w, row_y(6));
  CHECK_NEAR(menu.portrait_settings().expression, 0.065, 1e-3);
  // Selection and screen stay intact after slider clicks.
  CHECK(menu.selected_race() == 3);
  CHECK(menu.screen() == ChargenScreen::Appearance);
}

void test_appearance_hair_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 2.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 2);
  CHECK((menu.appearance_hair_sliders() == std::array<int, 6>{-2, -2, -2, -2, -2, -2}));
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  // Human male rows: Hair, Beard, Hair Color, Eyebrows, Stubble,
  // Eyebrow / Stubble Color.
  menu.click(track_x + track_w, row_y(0));
  CHECK(menu.appearance_hair_sliders()[0] == 2);
  menu.click(track_x, row_y(1));
  CHECK(menu.appearance_hair_sliders()[1] == 0);
  menu.click(track_x + track_w, row_y(1));
  CHECK(menu.appearance_hair_sliders()[1] == 2);
  menu.click(track_x + 0.5 * track_w, row_y(2));
  CHECK(menu.appearance_hair_sliders()[2] == 1);
  menu.click(track_x, row_y(3));
  CHECK(menu.appearance_hair_sliders()[3] == -1);
  menu.click(track_x + track_w, row_y(3));
  CHECK(menu.appearance_hair_sliders()[3] == 3);
  menu.click(track_x + 0.5 * track_w, row_y(4));
  CHECK(menu.appearance_hair_sliders()[4] == 8);
  menu.click(track_x, row_y(5));
  CHECK(menu.appearance_hair_sliders()[5] == 0);
  // Preset cycling clears the overrides back to the preset defaults.
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);  // Preset group
  menu.key_right();
  CHECK((menu.appearance_hair_sliders() == std::array<int, 6>{-2, -2, -2, -2, -2, -2}));
  // Female layout has no Beard/Stubble rows: rows are Hair, Hair Color,
  // Eyebrows, Eyebrow Color.
  menu.key_left();
  menu.click(600.0, 735.0);  // Previous back to RaceGender
  CHECK(menu.screen() == ChargenScreen::RaceGender);
  click_race_icon(menu, 0, 1);  // female
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 2.0 * 34.0 + 16.0);
  menu.click(track_x + track_w, row_y(1));  // Hair Color row for female
  CHECK(menu.appearance_hair_sliders()[2] == 2);
  menu.click(track_x + track_w, row_y(3));  // Eyebrow Color row for female
  CHECK(menu.appearance_hair_sliders()[5] == 2);
  CHECK(menu.appearance_hair_sliders()[1] == -2);
  CHECK(menu.appearance_hair_sliders()[4] == -2);
}

void test_appearance_skin_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);  // human male noble warrior
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 1.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 1);
  const auto defaults = menu.appearance_skin_settings();
  CHECK(defaults.complexion == -2 && defaults.tone == -2);
  CHECK(defaults.tattoo == -2 && defaults.tattoo_color == -2);
  CHECK(defaults.blush_intensity == -1.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  // Male human rows: Skin Complexion, Skin Tone, Tattoo, Tattoo Color,
  // Tattoo Intensity.
  menu.click(track_x + track_w, row_y(0));
  menu.click(track_x + track_w, row_y(1));
  menu.click(track_x + track_w, row_y(2));  // last tattoo (8 -> first H02 channel)
  menu.click(track_x + track_w, row_y(3));  // last tattoo color
  menu.click(track_x + 0.5 * track_w, row_y(4));  // 0.4..1.0 midpoint = 0.70
  auto male = menu.appearance_skin_settings();
  CHECK(male.complexion == 1);
  CHECK(male.tone == 1);
  CHECK(male.tattoo == 8);
  CHECK(male.tattoo_color == 2);
  CHECK(male.tattoo_intensity > 0.69F && male.tattoo_intensity < 0.71F);
  CHECK(male.blush_color == -2 && male.lip_color == -2);
  // Preset cycling clears the Skin overrides.
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  CHECK(menu.appearance_skin_settings().complexion == -2);
  CHECK(menu.appearance_skin_settings().tattoo == -2);
  // Female rows have the six makeup sliders between Skin Tone and Tattoo:
  // Skin Complexion, Skin Tone, Blush Color, Blush Intensity, Eye Shadow
  // Color, Eye Shadow Intensity, Lip Color, Lip Intensity, Tattoo,
  // Tattoo Color, Tattoo Intensity.
  menu.click(600.0, 735.0);  // Previous back to RaceGender
  CHECK(menu.screen() == ChargenScreen::RaceGender);
  click_race_icon(menu, 0, 1);  // human female
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 1.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 1);
  menu.click(track_x + track_w, row_y(2));  // Blush Color -> 3
  menu.click(track_x, row_y(3));            // Blush Intensity -> 0.00
  menu.click(track_x + track_w, row_y(4));  // Eye Shadow Color -> 2
  menu.click(track_x + track_w, row_y(5));  // Eye Shadow Intensity -> 1.00
  menu.click(track_x, row_y(6));            // Lip Color -> 0 (none)
  menu.click(track_x + 0.5 * track_w, row_y(7));  // Lip Intensity -> 0.50
  menu.click(track_x + track_w, row_y(8));  // Tattoo -> 8
  menu.click(track_x, row_y(9));            // Tattoo Color -> 0
  menu.click(track_x + track_w, row_y(10)); // Tattoo Intensity -> 1.00
  const auto female = menu.appearance_skin_settings();
  CHECK(female.blush_color == 3);
  CHECK(female.blush_intensity == 0.0F);
  CHECK(female.eye_shadow_color == 2);
  CHECK(female.eye_shadow_intensity == 1.0F);
  CHECK(female.lip_color == 0);
  CHECK(female.lip_intensity > 0.49F && female.lip_intensity < 0.51F);
  CHECK(female.tattoo == 8);
  CHECK(female.tattoo_color == 0);
  CHECK(female.tattoo_intensity == 1.0F);
}

void test_appearance_eyes_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);  // human male noble warrior
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 3.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 3);
  const auto defaults = menu.appearance_eyes_settings();
  CHECK(defaults.shape == -2 && defaults.color == -2);
  CHECK(defaults.spacing == -2.0F && defaults.height == -2.0F && defaults.size == -2.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + track_w, row_y(0));  // Eye Shape -> 4
  menu.click(track_x, row_y(1));            // Eye Spacing -> -1.00
  menu.click(track_x + 0.5 * track_w, row_y(2));  // Eye Height -> 0.00
  menu.click(track_x + track_w, row_y(3));  // Eye Size -> +1.00
  menu.click(track_x + track_w, row_y(4));  // Eye Color -> last (2)
  const auto eyes = menu.appearance_eyes_settings();
  CHECK(eyes.shape == 4);
  CHECK(eyes.spacing == -1.0F);
  CHECK(eyes.height > -0.01F && eyes.height < 0.01F);
  CHECK(eyes.size == 1.0F);
  CHECK(eyes.color == 2);
  // Preset cycling clears the Eyes overrides.
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  const auto cleared = menu.appearance_eyes_settings();
  CHECK(cleared.shape == -2 && cleared.color == -2);
  CHECK(cleared.spacing == -2.0F && cleared.height == -2.0F && cleared.size == -2.0F);
}

void test_appearance_nose_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);  // human male noble warrior
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 4.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 4);
  const auto defaults = menu.appearance_nose_settings();
  CHECK(defaults.shape == -2);
  CHECK(defaults.bridge_depth == -2.0F && defaults.nostril_width == -2.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + track_w, row_y(0));  // Nose Shape -> 6
  menu.click(track_x, row_y(1));            // Bridge Depth -> -1
  menu.click(track_x + track_w, row_y(2));  // Bridge Width -> +1
  menu.click(track_x + 0.5 * track_w, row_y(3));  // Nose Height -> 0
  menu.click(track_x + track_w, row_y(4));  // Nose Depth -> +1
  menu.click(track_x, row_y(5));            // Tip Width -> -1
  menu.click(track_x + track_w, row_y(6));  // Nose Size -> +1
  menu.click(track_x, row_y(7));            // Tip Depth -> -1
  menu.click(track_x + track_w, row_y(8));  // Nostril Width -> +1
  const auto nose = menu.appearance_nose_settings();
  CHECK(nose.shape == 6);
  CHECK(nose.bridge_depth == -1.0F && nose.bridge_width == 1.0F);
  CHECK(nose.nose_height > -0.01F && nose.nose_height < 0.01F);
  CHECK(nose.nose_depth == 1.0F && nose.tip_width == -1.0F && nose.nose_size == 1.0F);
  CHECK(nose.tip_depth == -1.0F && nose.nostril_width == 1.0F);
  // Preset cycling clears the Nose overrides.
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  const auto cleared = menu.appearance_nose_settings();
  CHECK(cleared.shape == -2 && cleared.bridge_depth == -2.0F);
  CHECK(cleared.nostril_width == -2.0F);
}

void test_appearance_mouth_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 5.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 5);
  const auto defaults = menu.appearance_mouth_settings();
  CHECK(defaults.height == -2.0F && defaults.lip_size == -2.0F);
  CHECK(defaults.width == -2.0F && defaults.overbite_underbite == -2.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + track_w, row_y(0));  // Mouth Height -> +1
  menu.click(track_x, row_y(1));            // Lip Size -> -1
  menu.click(track_x + track_w, row_y(2));  // Mouth Width -> +1
  menu.click(track_x, row_y(3));            // Overbite -> -1
  const auto mouth = menu.appearance_mouth_settings();
  CHECK(mouth.height == 1.0F && mouth.lip_size == -1.0F);
  CHECK(mouth.width == 1.0F && mouth.overbite_underbite == -1.0F);
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  const auto cleared = menu.appearance_mouth_settings();
  CHECK(cleared.height == -2.0F && cleared.lip_size == -2.0F);
  CHECK(cleared.width == -2.0F && cleared.overbite_underbite == -2.0F);
}

void test_appearance_jaw_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 6.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 6);
  const auto defaults = menu.appearance_jaw_settings();
  CHECK(defaults.cheekbone_depth == -2.0F && defaults.jaw_width == -2.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + track_w, row_y(0));  // Cheekbone Depth +1
  menu.click(track_x, row_y(1));            // Cheekbone Width -1
  menu.click(track_x, row_y(2));            // Cheek Shallow / Full 0
  menu.click(track_x + track_w, row_y(3));  // Cheekbone Height +1
  menu.click(track_x + track_w, row_y(4));  // Cheek Width 1
  menu.click(track_x, row_y(5));            // Brow Depth -1
  menu.click(track_x + track_w, row_y(6));  // Brow Height +1
  menu.click(track_x, row_y(7));            // Chin Height -1
  menu.click(track_x + track_w, row_y(8));  // Chin Depth +1
  menu.click(track_x, row_y(9));            // Chin Width -1
  menu.click(track_x + track_w, row_y(10)); // Jaw Width +1
  const auto jaw = menu.appearance_jaw_settings();
  CHECK(jaw.cheekbone_depth == 1.0F && jaw.cheekbone_width == -1.0F);
  CHECK(jaw.cheek_shallow_full > -0.01F && jaw.cheek_shallow_full < 0.01F);
  CHECK(jaw.cheekbone_height == 1.0F && jaw.cheek_width == 1.0F);
  CHECK(jaw.brow_depth == -1.0F && jaw.brow_height == 1.0F);
  CHECK(jaw.chin_height == -1.0F && jaw.chin_depth == 1.0F);
  CHECK(jaw.chin_width == -1.0F && jaw.jaw_width == 1.0F);
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  const auto cleared = menu.appearance_jaw_settings();
  CHECK(cleared.cheekbone_depth == -2.0F && cleared.jaw_width == -2.0F);
}

void test_appearance_neck_sliders() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 2, 0);
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Appearance);
  menu.click(471.0, 86.0 + 7.0 * 34.0 + 16.0);
  CHECK(menu.selected_appearance_group() == 7);
  const auto defaults = menu.appearance_neck_settings();
  CHECK(defaults.ear_height == -2.0F && defaults.ear_size == -2.0F);
  CHECK(defaults.neck_thickness == -2.0F);
  const double track_x = 608.0;
  const double track_w = 138.0;
  const auto row_y = [](int row) { return 86.0 + row * 34.0 + 15.0; };
  menu.click(track_x + track_w, row_y(0));  // Ear Height +1
  menu.click(track_x, row_y(1));            // Ear Size -1
  menu.click(track_x + track_w, row_y(2));  // Neck Thickness +1
  const auto neck = menu.appearance_neck_settings();
  CHECK(neck.ear_height == 1.0F && neck.ear_size == -1.0F);
  CHECK(neck.neck_thickness == 1.0F);
  menu.click(471.0, 86.0 + 0.0 * 34.0 + 16.0);
  menu.key_right();
  const auto cleared = menu.appearance_neck_settings();
  CHECK(cleared.ear_height == -2.0F && cleared.ear_size == -2.0F);
  CHECK(cleared.neck_thickness == -2.0F);
}

void test_mage_uses_spells() {
  ChargenMenu menu;
  menu.set_data(make_data());
  menu.reset();
  click_race_icon(menu, 0, 0);
  click_race_icon(menu, 1, 0);  // Human
  click_race_icon(menu, 2, 1);  // Mage
  CHECK(menu.selected_class() == 2);
  CHECK(menu.selected_background() == 4);
  click_next(menu);
  click_next(menu);
  for (int i = 0; i < 5; ++i) {
    menu.click(793.0, 154.0 + 20.0);
  }
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::Skills);
  {
    const auto skill_cell = menu.ability_groups()[0].cells.front();
    menu.click(419.0 + 11.0 + skill_cell.column * 66.0 + 21.0,
               162.0 + 37.0 + skill_cell.chain_row * 62.0 + 8.0 + 21.0);
  }
  click_next(menu);
  CHECK(menu.screen() == ChargenScreen::SpellsTalents);
  const auto& groups = menu.ability_groups();
  CHECK(!groups[1].cells.empty());
  CHECK(groups[1].cells.front().ability_id == 20);  // spell, not talent
  CHECK(groups[1].cells.front().available);
}

void test_race_gender_disabled_options_and_description_scroll() {
  ChargenData data = make_data();
  std::string long_description;
  for (int line = 0; line < 30; ++line) {
    long_description +=
        "A lengthy explanation of the class and its many specializations in Ferelden. ";
  }
  data.classes[1].description = long_description;
  ChargenMenu menu;
  menu.set_data(std::move(data));
  menu.reset();

  // Human: all three classes are selectable; invalid backgrounds are disabled
  // for the current class but remain present in the data.
  CHECK(menu.class_choice_enabled(1));
  CHECK(menu.class_choice_enabled(2));
  CHECK(menu.class_choice_enabled(3));
  click_race_icon(menu, 2, 1);  // human mage
  CHECK(menu.selected_class() == 2);
  CHECK(!menu.background_choice_enabled(1));  // Dalish is elf-only
  CHECK(!menu.background_choice_enabled(2));  // Commoner is dwarf-only
  CHECK(!menu.background_choice_enabled(3));  // City is elf-only
  CHECK(menu.background_choice_enabled(4));   // Magi (selected)
  CHECK(!menu.background_choice_enabled(5));  // Noble is not a mage origin

  // Long class description is bounded and scrollable, starting at the top.
  CHECK(menu.race_gender_description_scroll() == 0);
  const int max_scroll = menu.race_gender_description_scroll_max();
  CHECK(max_scroll > 57);
  menu.key_down();
  CHECK(menu.race_gender_description_scroll() == 57);
  menu.key_up();
  CHECK(menu.race_gender_description_scroll() == 0);
  // Clicking the scrollbar track at the bottom jumps to the end.
  menu.click(964.0, 684.0);
  CHECK(menu.race_gender_description_scroll() == max_scroll);
  menu.click(964.0, 540.0);
  CHECK(menu.race_gender_description_scroll() == 0);

  // Dwarf cannot be a mage: Mage stays listed but disabled; clicking it does
  // nothing and does not replace the current description.
  click_race_icon(menu, 1, 2);
  CHECK(menu.selected_race() == 1);
  CHECK(menu.selected_class() == 0);
  CHECK(menu.class_choice_enabled(1));
  CHECK(!menu.class_choice_enabled(2));
  CHECK(menu.class_choice_enabled(3));
  CHECK(!menu.background_choice_enabled(1));
  CHECK(!menu.background_choice_enabled(2));
  const auto revision_before = menu.revision();
  click_race_icon(menu, 2, 1);  // disabled mage
  CHECK(menu.selected_class() == 0);
  CHECK(menu.revision() == revision_before);
  // Warrior enables only the two dwarf origins (Commoner auto-selected).
  click_race_icon(menu, 2, 0);
  CHECK(menu.selected_class() == 1);
  CHECK(menu.selected_background() == 2);
  CHECK(!menu.background_choice_enabled(1));
  CHECK(menu.background_choice_enabled(2));
  CHECK(!menu.background_choice_enabled(3));
  CHECK(!menu.background_choice_enabled(4));
  CHECK(menu.background_choice_enabled(5));
  const auto before_disabled_bg = menu.revision();
  click_race_icon(menu, 3, 0);  // disabled Dalish
  CHECK(menu.selected_background() == 2);
  CHECK(menu.revision() == before_disabled_bg);

  // Selecting a short-description class resets scrolling and removes overflow.
  click_race_icon(menu, 1, 0);  // human
  click_race_icon(menu, 2, 1);  // human mage -> long description again
  CHECK(menu.race_gender_description_scroll_max() > 0);
  menu.click(964.0, 684.0);
  CHECK(menu.race_gender_description_scroll() > 0);
  click_race_icon(menu, 2, 2);  // rogue (short description)
  CHECK(menu.selected_class() == 3);
  CHECK(menu.race_gender_description_scroll() == 0);
  CHECK(menu.race_gender_description_scroll_max() == 0);
}

}  // namespace

int main() {
  return dao::test::run("chargen-menu",
                        {{"initial-selection", test_initial_state_and_selection},
                         {"description-name", test_description_and_name_edit},
                         {"attributes", test_attributes_and_next_gating},
                         {"skills-talents", test_skills_and_talents},
                         {"difficulty", test_difficulty_dialog_and_selection},
                         {"appearance-presets", test_appearance_presets},
                         {"appearance-voices", test_appearance_voice_sets},
                         {"appearance-portrait", test_appearance_portrait},
                         {"appearance-portrait-sliders", test_appearance_portrait_sliders},
                         {"appearance-hair-sliders", test_appearance_hair_sliders},
                         {"appearance-skin-sliders", test_appearance_skin_sliders},
                         {"appearance-eyes-sliders", test_appearance_eyes_sliders},
                         {"appearance-nose-sliders", test_appearance_nose_sliders},
                         {"appearance-mouth-sliders", test_appearance_mouth_sliders},
                         {"appearance-jaw-sliders", test_appearance_jaw_sliders},
                         {"appearance-neck-sliders", test_appearance_neck_sliders},
                         {"mage-spells", test_mage_uses_spells},
                         {"race-gender-disabled-scroll",
                          test_race_gender_disabled_options_and_description_scroll}});
}
