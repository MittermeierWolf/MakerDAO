#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/origins.hpp"
#include "dao/content/resource_manager.hpp"

namespace dao::content {

/// Raised when the character-generation tables are missing or malformed.
class ChargenDataError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Column-name hash used by the shipped GDA tables (`crc32` of the UTF-16LE
/// lower-cased column name, matching the engine's `_2DA` table lookup).
[[nodiscard]] std::uint32_t chargen_column_hash(std::string_view name);

struct ChargenGender {
  int id = 0;
  std::string label;
  std::string name;
  std::string icon;
  bool playable = false;
};

/// Race stat adjustments, stored as the table's multipliers/additions.
struct ChargenAdjust {
  double strength = 0.0;
  double dexterity = 0.0;
  double willpower = 0.0;
  double magic = 0.0;
  double cunning = 0.0;
  double constitution = 0.0;
};

struct ChargenRace {
  int id = 0;
  std::string label;
  std::string name;
  std::string description;
  int appearance = 0;
  ChargenAdjust adjust;
  int ability1 = 0;
  int ability2 = 0;
  std::string icon_male;
  std::string icon_female;
  bool playable = false;
};

struct ChargenClass {
  int id = 0;
  std::string label;
  std::string display_name;
  std::string description;
  std::string icon;
  std::string chargen_label;
  std::string token;
  ChargenAdjust adjust;
  double base_health = 0.0;
  double base_stamina = 0.0;
  double base_attack = 0.0;
  double base_defense = 0.0;
  int starting_ability1 = 0;
  int starting_ability2 = 0;
  bool uses_mana = false;
  bool player_class = false;
  int base_class = 0;
};

struct ChargenBackground {
  int id = 0;
  std::string label;
  bool valid_race_dwarf = false;
  bool valid_race_elf = false;
  bool valid_race_human = false;
  bool valid_class_warrior = false;
  bool valid_class_mage = false;
  bool valid_class_rogue = false;
  std::uint32_t name_strref[4] = {0, 0, 0, 0};
  std::uint32_t description_strref[4] = {0, 0, 0, 0};
  std::string name[4];
  std::string description[4];
  std::string icon[4];

  [[nodiscard]] bool valid_for(int race, int class_id) const noexcept;
};

struct ChargenAttribute {
  int id = 0;
  std::string label;
  std::string name;
  std::string description;
};

struct ChargenSoundSet {
  int id = 0;
  int gender = 0;  // 1 male, 2 female (gender.gda id)
  int race = 0;    // 1 dwarf, 2 elf, 3 human (race_base.gda id)
  std::uint32_t name_strref = 0;
  std::string label;
  std::string name;
  std::string sound_set;  // e.g. ss_pc_mhuman_wise
};

struct ChargenDifficulty {
  int id = 0;
  std::string label;
  std::string name;
  std::string description;
};

struct ChargenGuiType {
  int id = 0;
  std::string label;
  std::string name;
  bool progress_bar = false;
  int required_ability = 0;
  bool orphanage = false;
};

struct ChargenAbility {
  int id = 0;
  std::string label;
  std::string icon;
  std::string name;
  std::string description;
  std::string tooltip;
  int ability_type = 0;   // 1 talent, 2 spell, 3 skill
  int use_type = 0;
  int gui_type = 0;
  int prereq_ability = 0;
  int prereq_level = 0;
  int prereq_attribute = 0;
  int prereq_attribute_value = 0;
  int rank = 0;
  bool show_in_chargen = false;
  bool requires_combat_training = false;
  double cooldown = 0.0;
  double cost = 0.0;
  double cost_upkeep = 0.0;
  double fatigue = 0.0;
  std::uint32_t name_strref = 0;
  std::uint32_t description_strref = 0;
  std::uint32_t tooltip_strref = 0;
};

struct ChargenDefaultNames {
  int row_id = 0;
  std::string given_male;
  std::string given_female;
  std::string surname;
};

/// Character-generation localization strings resolved from the talk tables.
struct ChargenStrings {
  std::string header_chargen;
  std::string header_appearance;
  std::string header_attributes;
  std::string header_skills;
  std::string header_spells;
  std::string header_talents;
  std::string points_to_spend;
  std::string previous;
  std::string next;
  std::string play;
  std::string clear;
  std::string quick_play;
  std::string ok;
  std::string cancel;
  std::string difficulty_prompt;
  std::string name;
  std::string modifier;
  std::string requires_label;
};

/// One section of ``chargenmorphcfg.xml`` (``<heads><human_male>...``),
/// listing the shipped character-creator head presets for that race/gender.
struct ChargenHeadPresetSet {
  std::string section;
  std::vector<std::string> presets;
};

struct ChargenTattooEntry {
  std::string mask;
  int channel = 0;
};

struct ChargenData {
  std::vector<ChargenGender> genders;
  /// Races in UI display order (Human, Elf, Dwarf), matching the Scaleform
  /// RaceGenderScene's reversed row walk.
  std::vector<ChargenRace> races;
  std::vector<ChargenClass> classes;
  /// Background rows ordered by id (Dalish, Commoner, City, Magi, Noble).
  std::vector<ChargenBackground> backgrounds;
  std::vector<ChargenAttribute> attributes;
  std::vector<ChargenDifficulty> difficulties;
  std::vector<ChargenSoundSet> sound_sets;
  std::vector<ChargenGuiType> gui_types;
  std::vector<ChargenAbility> abilities;
  std::vector<BackgroundRow> background_defaults;
  std::vector<ChargenDefaultNames> default_names;
  std::vector<ChargenHeadPresetSet> head_presets;
  std::vector<ChargenHeadPresetSet> hair_presets;
  std::vector<ChargenHeadPresetSet> beard_presets;
  std::vector<std::string> hair_colors;
  std::vector<std::string> brow_stubble_colors;
  std::vector<std::string> skin_colors;
  std::vector<std::string> eye_colors;
  std::vector<std::string> skin_complexions;
  std::vector<std::string> eye_makeup_colors;
  std::vector<std::string> blush_makeup_colors;
  std::vector<std::string> lip_makeup_colors;
  std::vector<std::string> tattoo_colors;
  std::vector<std::string> tattoos;
  ChargenStrings strings;

  [[nodiscard]] const ChargenDefaultNames* default_names_for(int race_id,
                                                             int background_id) const;
  /// Head-preset list for one race (1 dwarf, 2 elf, 3 human) and gender
  /// (1 male, 2 female), or null when chargenmorphcfg.xml lacks the section.
  [[nodiscard]] const ChargenHeadPresetSet* head_presets_for(int race_id,
                                                            int gender_id) const;
  [[nodiscard]] const ChargenHeadPresetSet* hair_presets_for(int race_id,
                                                            int gender_id) const;
  [[nodiscard]] const ChargenHeadPresetSet* beard_presets_for(int race_id,
                                                             int gender_id) const;
  /// Tattoo choices for the selected race (1 dwarf, 2 elf, 3 human) and
  /// origin/background id, in DAODecomp BuildTattooList order (first entry is
  /// the empty "no tattoo" choice).
  [[nodiscard]] std::vector<ChargenTattooEntry> tattoos_for(int race_id,
                                                           int background_id) const;
  /// Voice/sound-set rows for one race (1 dwarf, 2 elf, 3 human) and gender
  /// (1 male, 2 female), in playersoundsets.gda row order.
  [[nodiscard]] std::vector<const ChargenSoundSet*> sound_sets_for(int race_id,
                                                                   int gender_id) const;

  [[nodiscard]] const ChargenRace& race(int id) const;
  [[nodiscard]] const ChargenClass& class_info(int id) const;
  [[nodiscard]] const ChargenGender& gender(int id) const;
  [[nodiscard]] const ChargenBackground& background(int id) const;
  [[nodiscard]] const ChargenGuiType* gui_type(int id) const;
  [[nodiscard]] const ChargenAbility* ability(int id) const;
};

using ChargenStringLookup =
    std::function<std::string(std::uint32_t strref, std::string_view fallback)>;

/// Load every table needed by the character-generation UI from the read-only
/// install through `manager`.
[[nodiscard]] ChargenData load_chargen_data(const ResourceManager& manager,
                                            const ChargenStringLookup& lookup);

}  // namespace dao::content
