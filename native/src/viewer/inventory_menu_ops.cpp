#include "viewer/inventory_menu_ops.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff3/gff3.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/world/item_defs.hpp"

namespace dao::viewer {

namespace {

std::string lower_ascii(std::string value) {
  for (char& character : value) {
    if (character >= 'A' && character <= 'Z') {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }
  return value;
}

std::string trim_text(std::string value) {
  while (!value.empty() && (value.back() == '\0' || value.back() == ' ' ||
                            value.back() == '\r' || value.back() == '\n')) {
    value.pop_back();
  }
  std::size_t start = 0;
  while (start < value.size() && (value[start] == ' ' || value[start] == '\r' ||
                                  value[start] == '\n' || value[start] == '\t')) {
    ++start;
  }
  return value.substr(start);
}

const dao::gff3::Field3* find_field(const dao::gff3::Struct3& structure,
                                    std::string_view label) {
  return structure.find(label);
}

std::optional<std::string> text_field(const dao::gff3::Struct3& structure,
                                      std::string_view label) {
  const auto* field = find_field(structure, label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* text = std::get_if<std::string>(&field->value.storage); text != nullptr) {
    std::string cleaned = trim_text(*text);
    if (!cleaned.empty()) {
      return cleaned;
    }
  }
  return std::nullopt;
}

std::optional<int> int_field(const dao::gff3::Struct3& structure, std::string_view label) {
  const auto* field = find_field(structure, label);
  if (field == nullptr) {
    return std::nullopt;
  }
  if (const auto* value = std::get_if<std::int64_t>(&field->value.storage); value != nullptr) {
    return static_cast<int>(*value);
  }
  return std::nullopt;
}

/// Maps a UTC ``Equip_ItemList`` type id (the bit index of ``bitm_base.gda``
/// column 10011) onto the inventory screen's slot order.
int slot_from_type_id(int type_id) {
  switch (type_id) {
    case 0:
      return static_cast<int>(dao::ui::InventorySlot::Weapon1);
    case 5:
      return static_cast<int>(dao::ui::InventorySlot::Helm);
    case 7:
      return static_cast<int>(dao::ui::InventorySlot::Gloves);
    case 4:
      return static_cast<int>(dao::ui::InventorySlot::Armor);
    case 6:
      return static_cast<int>(dao::ui::InventorySlot::Boots);
    case 2:
      return static_cast<int>(dao::ui::InventorySlot::Ammo);
    case 1:
      return static_cast<int>(dao::ui::InventorySlot::Weapon2);
    case 12:
      return static_cast<int>(dao::ui::InventorySlot::Belt);
    case 11:
      return static_cast<int>(dao::ui::InventorySlot::Amulet);
    case 9:
      return static_cast<int>(dao::ui::InventorySlot::Ring1);
    case 10:
      return static_cast<int>(dao::ui::InventorySlot::Ring2);
    default:
      return -1;
  }
}

/// Category bucket from the ``bitm_base.gda`` row name (the 2DA has no
/// dedicated inventory-tab column; the name prefixes identify the classes:
/// "Weapon - Longsword", "Armor - Light", "Other - Ring", ...).
dao::ui::InventoryTab category_from_base_name(const std::string& base_name) {
  const std::string name = lower_ascii(base_name);
  const auto starts = [&](std::string_view prefix) {
    return name.rfind(prefix, 0) == 0;
  };
  if (starts("weapon") || starts("mage weapon") || starts("shield") ||
      starts("ambient - shield") || starts("creature weapon")) {
    return dao::ui::InventoryTab::Weapons;
  }
  if (starts("armor") || starts("clothing") || starts("helmet") || starts("gloves") ||
      starts("boots")) {
    return dao::ui::InventoryTab::Armor;
  }
  if (starts("other - ring") || starts("other - amulet") || starts("other - belt") ||
      starts("dog")) {
    return dao::ui::InventoryTab::Accessories;
  }
  if (starts("other - herbalism") || starts("other - poison") || starts("other - trap") ||
      starts("crafting recipe")) {
    return dao::ui::InventoryTab::Reagents;
  }
  if (starts("other - codex") || starts("gift") || starts("other - key") || starts("rune")) {
    return dao::ui::InventoryTab::Plot;
  }
  return dao::ui::InventoryTab::Other;
}

/// Material display lookup for item tooltips (ItemUtils.MaterialType /
/// LongMaterialType): UTI ``Material`` -> materialtypes.gda row (10005 id,
/// 10008 rule id) -> materialrules.gda row (10006 label fallback, 10007 short
/// name strref, 10008 long name strref).
// ---------------------------------------------------------------------------
// Item stat / material tables for the floating tooltip
//
// Per docs/reverse-engineering/phase-135-inventory-ui.md:
//   * materialtypes.gda: rows (id 10005, label 10006, tint 10007, Material
//     rule id 10008)
//   * materialrules.gda: rows (id 10005, label 10006, NameStrRef 10007,
//     LongNameStrRef 10008, then Damage 10009, Armor 10010,
//     CritChanceModifier 10011, ArmorPenetration 10012, ShieldRating 10013,
//     AbilityCostModifier 10014, ReqProp1Mod 10015, ReqProp2Mod 10016,
//     RuneCount 10017, CostMultiplier 10018, AbilityScoreModifier 10019,
//     OptimumRange 10020, Spellpower 10021, MissileDeflection 10022).
//     CCItem::GetStat looks up the materialrules multiplier by the same column
//     hash as the itemstats stat column, keeps 1.0 if missing/<=0; Defense has
//     no materialrules column so it is unscaled. CCItem::GetRequirement adds
//     the ReqProp1Mod (10015) material value for both requirement slots and
//     GetRequirementCount only counts ReqProp2 when ReqProp1 is set.
//   * ts_material.gda: MaterialProgression rows (id 10005, label 10006,
//     Material1..15 10007..10021); for non-unique items the effective material
//     type uses column ((level - 1) / 3) + 1 (level clamped 1..45).
//   * itemstatdefines.gda: rows (id 10005, Label 10006, NameStrRef 10007,
//     CreatureProp 10008, bShowInUI 10009, Precision 10010); Label matches the
//     itemstats.gda column name.
//   * itemstats.gda: rows keyed by base item id (10005) with 17 columns
//     (10007..10023): Attack, Damage, DamageRange, Armor, ArmorPenetration,
//     Defense, BaseAimDelay, Dspeed, CritChanceModifier, AbilityCostModifier,
//     MissileDeflection, OptimumRange, SpellPower, RngdPenalty, AttributeMod,
//     Attribute0, Attribute1.
// GetItemStat = itemstats base value * materialrules multiplier for the
// matching stat (Damage/Armor/CritChanceModifier/ArmorPenetration/Defense->
// ShieldRating/AbilityCostModifier/OptimumRange/Spellpower/MissileDeflection).
// ItemUtils.ItemStatsList then formats it with the stat Precision (0 = round)
// and replaces <powervalue/> or <percent/> in the TLK label.
struct MaterialTables {
  struct ItemStatDef {
    int id = 0;
    std::string label;
    std::string display_text;
    bool show_in_ui = false;
    int precision = 0;
  };
  struct ItemPropertyDef {
    int ip_type = 0;
    std::string display_text;
    bool negative = false;
    double scale = 0.0;
  };
  static constexpr std::array<const char*, 17> kItemStatColumns = {
      "Attack",         "Damage",          "DamageRange",     "Armor",
      "ArmorPenetration", "Defense",       "BaseAimDelay",    "Dspeed",
      "CritChanceModifier", "AbilityCostModifier", "MissileDeflection",
      "OptimumRange",   "SpellPower",      "RngdPenalty",     "AttributeMod",
      "Attribute0",     "Attribute1"};

  const dao::content::ResourceManager* manager = nullptr;
  const TalkTexts* texts = nullptr;
  bool loaded = false;
  std::map<int, int> type_to_rule;
  std::map<int, std::pair<std::string, std::string>> rule_names;
  std::map<int, double> rule_multipliers[14];
  std::map<int, std::array<int, 15>> material_progress;
  std::map<int, std::string> property_names;
  std::map<int, ItemPropertyDef> item_property_defs;
  std::vector<ItemStatDef> stat_defs;
  std::map<int, std::array<double, 17>> item_stats;

  [[nodiscard]] std::string resolve_text(int strref, const std::string& fallback) const {
    if (texts != nullptr && strref != 0) {
      const auto found = texts->find(static_cast<std::uint32_t>(strref));
      if (found != texts->end()) {
        const std::string cleaned = trim_text(found->second);
        if (!cleaned.empty()) {
          return cleaned;
        }
      }
    }
    return fallback;
  }

  static int int_field(const dao::gff4::Struct4& structure, std::uint32_t label) {
    const auto* field = structure.get(label);
    if (field == nullptr) {
      return 0;
    }
    if (field->value.kind == dao::gff4::ValueKind::integer) {
      return static_cast<int>(field->value.integer);
    }
    if (field->value.kind == dao::gff4::ValueKind::number) {
      return static_cast<int>(std::lround(field->value.number));
    }
    return 0;
  }

  static double double_field(const dao::gff4::Struct4& structure, std::uint32_t label) {
    const auto* field = structure.get(label);
    if (field == nullptr) {
      return 0.0;
    }
    if (field->value.kind == dao::gff4::ValueKind::number) {
      return field->value.number;
    }
    if (field->value.kind == dao::gff4::ValueKind::integer) {
      return static_cast<double>(field->value.integer);
    }
    return 0.0;
  }

  static std::string text_field(const dao::gff4::Struct4& structure, std::uint32_t label) {
    const auto* field = structure.get(label);
    if (field == nullptr || field->value.kind != dao::gff4::ValueKind::text) {
      return {};
    }
    return trim_text(field->value.text);
  }

  using RowVisitor = std::function<void(const dao::gff4::Struct4&)>;

  void load(const char* table, const RowVisitor& visitor) {
    const auto resolution = manager->resolve(table);
    if (resolution.missing() || !resolution.winner.has_value()) {
      return;
    }
    const auto doc =
        dao::gff4::parse_gff4(manager->read_resolution(resolution), resolution.winner->name);
    if (!doc.top_level) {
      return;
    }
    const auto* rows = doc.top_level->get(10003);
    if (rows == nullptr || rows->value.kind != dao::gff4::ValueKind::list) {
      return;
    }
    for (const auto& entry : rows->value.list) {
      if (entry.kind == dao::gff4::ValueKind::struct_value && entry.structure) {
        visitor(*entry.structure);
      }
    }
  }

  void ensure() {
    if (loaded || manager == nullptr) {
      return;
    }
    loaded = true;
    try {
      load("materialtypes.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id != 0) {
          type_to_rule[id] = int_field(row, 10008);
        }
      });
      load("materialrules.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id == 0) {
          return;
        }
        const std::string label = text_field(row, 10006);
        const std::string short_name = resolve_text(int_field(row, 10007), label);
        std::string long_name = resolve_text(int_field(row, 10008), label);
        if (long_name.empty()) {
          long_name = short_name;
        }
        rule_names[id] = {short_name, long_name};
        for (std::size_t column = 0; column < 14; ++column) {
          rule_multipliers[column][id] =
              double_field(row, static_cast<std::uint32_t>(10009 + column));
        }
      });
      load("ts_material.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id == 0) {
          return;
        }
        std::array<int, 15> columns{};
        for (std::size_t index = 0; index < 15; ++index) {
          columns[index] = int_field(row, static_cast<std::uint32_t>(10007 + index));
        }
        material_progress[id] = columns;
      });
      load("itemstatdefines.gda", [&](const dao::gff4::Struct4& row) {
        ItemStatDef def;
        def.id = int_field(row, 10005);
        def.label = text_field(row, 10006);
        def.display_text = resolve_text(int_field(row, 10007), def.label);
        def.show_in_ui = int_field(row, 10009) == 1;
        def.precision = int_field(row, 10010);
        if (def.id > 0 && !def.label.empty()) {
          stat_defs.push_back(std::move(def));
        }
      });
      std::sort(stat_defs.begin(), stat_defs.end(),
                [](const ItemStatDef& left, const ItemStatDef& right) {
                  return left.id < right.id;
                });
      load("itemstats.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id == 0) {
          return;
        }
        std::array<double, 17> values{};
        for (std::size_t column = 0; column < 17; ++column) {
          values[column] = double_field(row, static_cast<std::uint32_t>(10007 + column));
        }
        item_stats[id] = values;
      });
      // properties.gda: 10005 ID, 10006 Label, 10011 display-name strref
      // (e.g. row 1 Strength -> TLK 238932 "Strength"). Used for item
      // requirement lines (bitm_base ReqProp1/ReqProp2 ids).
      load("properties.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id == 0) {
          return;
        }
        const std::string label = text_field(row, 10006);
        if (!label.empty()) {
          property_names[id] = resolve_text(int_field(row, 10011), label);
        }
      });
      // itemprps.gda is the engine's M2DA table 107 (TABLE_ITEM_PROPERTIES,
      // worksheet "itemprps" in m2da_base.gda): 10005 ID, 10006 Label,
      // 10007 NameStrID (TLK), 10008 IPType, 10012 Float0, 10013 Float1,
      // 10016 ScalingVector, 10018 IsNegative. ItemPropertiesList shows
      // IPType 1 (ability) and 2, rendering TLK(NameStrID, Label) with
      // <powervalue/> replaced by PropertyPower * scaling value.
      load("itemprps.gda", [&](const dao::gff4::Struct4& row) {
        const int id = int_field(row, 10005);
        if (id == 0) {
          return;
        }
        ItemPropertyDef def;
        def.ip_type = int_field(row, 10008);
        def.display_text = resolve_text(int_field(row, 10007), text_field(row, 10006));
        const double float0 = double_field(row, 10012);
        const double float1 = double_field(row, 10013);
        const std::string scaling = lower_ascii(text_field(row, 10016));
        if (scaling == "float0") {
          def.scale = float0;
        } else if (scaling == "float1") {
          def.scale = float1;
        }
        def.negative = int_field(row, 10018) != 0;
        item_property_defs[id] = std::move(def);
      });
    } catch (const std::exception&) {
      type_to_rule.clear();
      rule_names.clear();
      material_progress.clear();
      item_property_defs.clear();
      stat_defs.clear();
      item_stats.clear();
      for (auto& multipliers : rule_multipliers) {
        multipliers.clear();
      }
    }
  }

  [[nodiscard]] int effective_material(int material_type, int material_progress_id, bool unique,
                                       int level) const {
    if (unique || material_progress_id == 0) {
      return material_type;
    }
    const auto found = material_progress.find(material_progress_id);
    if (found == material_progress.end()) {
      return material_type;
    }
    const int clamped_level = std::clamp(level, 1, 45);
    const int column = std::clamp(((clamped_level - 1) / 3) + 1, 1, 15) - 1;
    const int staged = found->second[static_cast<std::size_t>(column)];
    return staged != 0 ? staged : material_type;
  }

  [[nodiscard]] int rule_for(int material_type) const {
    const auto found = type_to_rule.find(material_type);
    return found == type_to_rule.end() ? 0 : found->second;
  }

  [[nodiscard]] std::pair<std::string, std::string> lookup(int material_type) const {
    const int rule = rule_for(material_type);
    if (rule == 0) {
      return {};
    }
    const auto names = rule_names.find(rule);
    if (names == rule_names.end()) {
      return {};
    }
    return names->second;
  }

  [[nodiscard]] double material_multiplier(int material_type, int column) const {
    if (column < 0 || column >= 14) {
      return 1.0;
    }
    const int rule = rule_for(material_type);
    if (rule == 0) {
      return 1.0;
    }
    const auto found = rule_multipliers[column].find(rule);
    return found == rule_multipliers[column].end() ? 1.0 : found->second;
  }

  [[nodiscard]] std::string property_name(int property_id) const {
    const auto found = property_names.find(property_id);
    return found == property_names.end() ? std::string() : found->second;
  }

  [[nodiscard]] std::string format_requirement_value(double value) const {
    if (std::fabs(value - std::round(value)) < 1e-6) {
      return std::to_string(static_cast<long long>(std::llround(value)));
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    std::string text = buffer;
    while (!text.empty() && text.back() == '0') {
      text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
      text.pop_back();
    }
    return text;
  }

  [[nodiscard]] double item_stat(int base_item, int material_type, int stat_id) const {
    const auto row = item_stats.find(base_item);
    if (row == item_stats.end()) {
      return 0.0;
    }
    const ItemStatDef* def = nullptr;
    for (const auto& candidate : stat_defs) {
      if (candidate.id == stat_id) {
        def = &candidate;
        break;
      }
    }
    if (def == nullptr) {
      return 0.0;
    }
    const std::string label = lower_ascii(def->label);
    int column = -1;
    for (std::size_t index = 0; index < kItemStatColumns.size(); ++index) {
      if (lower_ascii(kItemStatColumns[index]) == label) {
        column = static_cast<int>(index);
        break;
      }
    }
    if (column < 0) {
      return 0.0;
    }
    double value = row->second[static_cast<std::size_t>(column)];
    int multiplier_column = -1;
    if (label == "damage") {
      multiplier_column = 0;
    } else if (label == "armor") {
      multiplier_column = 1;
    } else if (label == "critchancemodifier") {
      multiplier_column = 2;
    } else if (label == "armorpenetration") {
      multiplier_column = 3;
    } else if (label == "abilitycostmodifier") {
      multiplier_column = 5;
    } else if (label == "optimumrange") {
      multiplier_column = 11;
    } else if (label == "spellpower") {
      multiplier_column = 12;
    } else if (label == "missiledeflection") {
      multiplier_column = 13;
    }
    if (multiplier_column >= 0) {
      const double multiplier = material_multiplier(material_type, multiplier_column);
      // CCItem::GetStat keeps the 1.0 initial multiplier when the column is
      // missing or <= 0.
      value *= multiplier > 0.0 ? multiplier : 1.0;
    }
    return value;
  }

  [[nodiscard]] std::string format_stat_value(double value, int precision) const {
    if (precision <= 0) {
      return std::to_string(static_cast<long long>(std::llround(value)));
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", precision, value);
    return buffer;
  }

  static std::string replace_all(std::string text, std::string_view needle, std::string_view with) {
    std::size_t position = 0;
    while ((position = text.find(needle, position)) != std::string::npos) {
      text.replace(position, needle.size(), with);
      position += with.size();
    }
    return text;
  }
};

struct ItemInfo {
  std::string name;
  std::string icon;
  dao::ui::InventoryTab category = dao::ui::InventoryTab::Other;
  dao::ui::InventoryTooltip tooltip;
};

struct ItemResolver {
  const dao::content::ResourceManager* manager = nullptr;
  const TalkTexts* texts = nullptr;
  const dao::world::ItemDefs* defs = nullptr;
  MaterialTables material;
  std::map<std::string, ItemInfo> cache;

  ItemInfo describe(const std::string& resref) {
    const std::string key = lower_ascii(resref);
    if (const auto found = cache.find(key); found != cache.end()) {
      return found->second;
    }
    ItemInfo info;
    info.name = resref;
    if (manager != nullptr && !resref.empty()) {
      try {
        const auto resolution = manager->resolve_variant(resref + ".uti");
        if (!resolution.missing() && resolution.winner.has_value()) {
          const auto document =
              dao::gff3::parse_gff3(manager->read_resolution(resolution),
                                    resolution.winner->name);
          if (document.root) {
            const auto& root = *document.root;
            if (const auto* loc = find_field(root, "LocalizedName"); loc != nullptr) {
              if (const auto* locstring =
                      std::get_if<dao::gff3::LocString>(&loc->value.storage);
                  locstring != nullptr && texts != nullptr) {
                std::string name = resolve_locstring_display(*locstring, *texts);
                name = trim_text(std::move(name));
                if (!name.empty()) {
                  info.name = name;
                }
              }
            }
            if (const auto icon = text_field(root, "Icon"); icon.has_value()) {
              info.icon = *icon;
            }
            const int unique = int_field(root, "Unique").value_or(0);
            const int material_type = int_field(root, "Material").value_or(0);
            const auto* base_row =
                defs != nullptr && int_field(root, "BaseItem").has_value()
                    ? defs->lookup(*int_field(root, "BaseItem"))
                    : nullptr;
            const bool equippable = base_row != nullptr && base_row->equippable_slots != 0;
            if (defs != nullptr) {
              if (const auto base_item = int_field(root, "BaseItem"); base_item.has_value()) {
                const auto* row = defs->lookup(*base_item);
                if (row != nullptr) {
                  info.category = category_from_base_name(row->name);
                  if (info.name == resref) {
                    info.name = row->name;
                  }
                  if (equippable) {
                    // SharedLibrary.Item.SetupItemTooltip ->
                    // ItemUtils.SetupEquipableTooltip.
                    std::string base_name = row->name;
                    if (row->name_strref != 0) {
                      const std::string localized =
                          material.resolve_text(row->name_strref, row->name);
                      if (!localized.empty()) {
                        base_name = localized;
                      }
                    }
                    // ItemUtils.WeaponHandedness: EquippableSlots 1 = two-
                    // handed, 3 = one-handed; heavy one-hand weapons show
                    // LOC_MAIN_HANDED ("Main hand") unless the selected
                    // character is a dual-wield master (that creature check
                    // is not implemented yet, so assume not a master).
                    if (row->equippable_slots == 1) {
                      base_name += ", " + material.resolve_text(336188, "Two-handed");
                    } else if (row->equippable_slots == 3) {
                      base_name += ", " +
                                   (row->is_heavy
                                        ? material.resolve_text(384109, "Main hand")
                                        : material.resolve_text(336187, "One-handed"));
                    }
                    material.ensure();
                    const int progress = int_field(root, "MaterialProgress").value_or(0);
                    // Level-dependent MaterialProgression column uses the hero
                    // level; no level system yet, so use level 1 (column 1).
                    const int effective_material = material.effective_material(
                        material_type, progress, unique != 0, 1);
                    const auto material_names = material.lookup(effective_material);
                    info.tooltip.header = info.name;
                    if (unique == 0 && row->show_material && !material_names.first.empty()) {
                      info.tooltip.header += " (" + material_names.first + ")";
                    }
                    if (!base_name.empty()) {
                      info.tooltip.lines.push_back({base_name, false});
                    }
                    if (row->show_material && !material_names.second.empty()) {
                      info.tooltip.lines.push_back({material_names.second, false});
                    }
                    // Damaged / IsIrremovable / IsIndestructible red flags
                    // (ItemUtils.SetupEquipableTooltip); the latter two are
                    // runtime engine properties, read directly when a UTI or
                    // future item object carries them.
                    if (int_field(root, "Damaged").value_or(0) != 0) {
                      info.tooltip.lines.push_back(
                          {material.resolve_text(336177, "Damaged"), true});
                    }
                    if (int_field(root, "Irremovable").value_or(0) != 0) {
                      info.tooltip.lines.push_back(
                          {material.resolve_text(363225, "Cannot be unequipped"), true});
                    }
                    if (int_field(root, "Indestructible").value_or(0) != 0) {
                      info.tooltip.lines.push_back(
                          {material.resolve_text(363226, "Indestructible"), true});
                    }
                    // ItemUtils.ItemRequirements: bitm_base ReqProp1/2 and
                    // vals + materialrules ReqProp1Mod/ReqProp2Mod added.
                    const auto add_requirement = [&](int property_id, double base_value,
                                                     int modifier_column) {
                      if (property_id == 0 || base_value <= 0.0) {
                        return;
                      }
                      const double modifier =
                          material.material_multiplier(effective_material, modifier_column);
                      const std::string value =
                          material.format_requirement_value(base_value + modifier);
                      const std::string property = material.property_name(property_id);
                      if (!property.empty()) {
                        info.tooltip.lines.push_back(
                            {"Requires: " + value + " " + property, false});
                      }
                    };
                    add_requirement(row->req_prop1, row->req_prop1_value, 6);
                    if (row->req_prop1 != 0) {
                      add_requirement(row->req_prop2, row->req_prop2_value, 6);
                    }
                    // ItemUtils.ItemStatsList: stat ids 1..n, skip value 0 and
                    // bShowInUI != 1, replace <powervalue/> / <percent/> tags.
                    for (const auto& stat_def : material.stat_defs) {
                      if (stat_def.id <= 0 || !stat_def.show_in_ui) {
                        continue;
                      }
                      const double value =
                          material.item_stat(*base_item, effective_material, stat_def.id);
                      if (std::fabs(value) < 1e-9) {
                        continue;
                      }
                      const std::string formatted =
                          material.format_stat_value(value, stat_def.precision);
                      std::string line = stat_def.display_text;
                      if (line.find("<powervalue/>") != std::string::npos) {
                        line = MaterialTables::replace_all(std::move(line), "<powervalue/>",
                                                           formatted);
                      } else if (line.find("<percent/>") != std::string::npos) {
                        line = MaterialTables::replace_all(std::move(line), "<percent/>",
                                                           formatted) + "%";
                      } else {
                        line += ": " + formatted;
                      }
                      info.tooltip.lines.push_back({std::move(line), false});
                    }
                    // ItemUtils.ItemPropertiesList over UTI PropertiesList
                    // entries {PropertyID, PropertyPower}: IPType 1/2 only,
                    // <powervalue/> = PropertyPower * scaling, green when
                    // !IsNegative, red when IsNegative.
                    if (const auto* properties_field = find_field(root, "PropertiesList");
                        properties_field != nullptr) {
                      if (const auto* entries =
                              std::get_if<std::vector<dao::gff3::StructPtr>>(
                                  &properties_field->value.storage);
                          entries != nullptr) {
                        for (const auto& entry : *entries) {
                          if (!entry) {
                            continue;
                          }
                          int property_id = 0;
                          int property_power = 0;
                          if (const auto* id_field = entry->find("PropertyID");
                              id_field != nullptr) {
                            if (const auto* raw =
                                    std::get_if<std::int64_t>(&id_field->value.storage);
                                raw != nullptr) {
                              property_id = static_cast<int>(*raw);
                            }
                          }
                          if (const auto* power_field = entry->find("PropertyPower");
                              power_field != nullptr) {
                            if (const auto* raw =
                                    std::get_if<std::int64_t>(&power_field->value.storage);
                                raw != nullptr) {
                              property_power = static_cast<int>(*raw);
                            }
                          }
                          const auto found = material.item_property_defs.find(property_id);
                          if (found == material.item_property_defs.end()) {
                            continue;
                          }
                          const auto& def = found->second;
                          if (def.ip_type != 1 && def.ip_type != 2) {
                            continue;
                          }
                          const double value =
                              static_cast<double>(property_power) * def.scale;
                          char buffer[64];
                          if (std::fabs(value - std::round(value)) < 1e-6) {
                            std::snprintf(buffer, sizeof(buffer), "%lld",
                                          static_cast<long long>(std::llround(value)));
                          } else {
                            std::snprintf(buffer, sizeof(buffer), "%.4f", value);
                            std::string trimmed = buffer;
                            while (!trimmed.empty() && trimmed.back() == '0') {
                              trimmed.pop_back();
                            }
                            if (!trimmed.empty() && trimmed.back() == '.') {
                              trimmed.pop_back();
                            }
                            std::snprintf(buffer, sizeof(buffer), "%s", trimmed.c_str());
                          }
                          std::string line = MaterialTables::replace_all(
                              def.display_text, "<powervalue/>", buffer);
                          info.tooltip.lines.push_back(
                              {std::move(line), def.negative, !def.negative});
                        }
                      }
                    }
                    // ItemUtils.SetupEquipableTooltip rune base types add an
                    // italic description note (LOC_WEAPON_RUNE_DESC 394134 /
                    // LOC_ARMOR_RUNE_DESC 394135; DAConstants base types
                    // 102 and 103).
                    if (int_field(root, "BaseItem").value_or(0) == 102) {
                      info.tooltip.lines.push_back(
                          {material.resolve_text(
                               394134, "You can upgrade weapons by enchanting them with runes."),
                           false});
                    } else if (int_field(root, "BaseItem").value_or(0) == 103) {
                      info.tooltip.lines.push_back(
                          {material.resolve_text(
                               394135, "Armor can be upgraded by being enchanted with runes."),
                           false});
                    }
                  }
                }
              }
            }
            if (!equippable) {
              // Default tooltip: header + ItemUtils.ItemDescription.
              if (const auto* description = find_field(root, "Description"); description != nullptr) {
                if (const auto* locstring =
                        std::get_if<dao::gff3::LocString>(&description->value.storage);
                    locstring != nullptr && texts != nullptr) {
                  const std::string text = trim_text(resolve_locstring_display(*locstring, *texts));
                  if (!text.empty()) {
                    info.tooltip.header = info.name;
                    info.tooltip.lines.push_back({text, false});
                  }
                }
              }
            }
          }
        }
      } catch (const std::exception&) {
        // Unreadable item template: keep the resref fallback.
      }
    }
    cache.emplace(key, info);
    return info;
  }
};

}  // namespace

void build_inventory_menu_state(dao::ui::InventoryMenuState& state,
                                const InventoryMenuModelInput& input) {
  state.clear();
  state.money = std::max(0, input.money);
  state.capacity_max = std::max(1, input.capacity_max);

  struct CharacterSpec {
    std::string name;
    std::string template_resref;
    int health = 0;
    int max_health = 1;
    int resource = 0;
    int max_resource = 1;
    double fatigue = 0.0;
    double armor = 0.0;
    double defense = 0.0;
    double attack = 0.0;
    double damage = 0.0;
    bool armor_green = false;
    bool defense_green = false;
    bool attack_green = false;
    bool damage_green = false;
    bool approval_enabled = false;
    int approval_rating = 0;
    std::uint32_t approval_description_strref = 0;
    std::string approval_description;
    const std::vector<std::uint8_t>* paperdoll_rgba = nullptr;
    int paperdoll_width = 0;
    int paperdoll_height = 0;
  };
  std::vector<CharacterSpec> characters;
  characters.push_back(CharacterSpec{
      input.player_name.empty() ? std::string("Player") : input.player_name, input.player_template,
      std::max(0, input.health), std::max(1, input.max_health), std::max(0, input.resource),
      std::max(1, input.max_resource), input.fatigue, input.armor, input.defense, input.attack,
      input.damage, input.armor_green, input.defense_green, input.attack_green,
      input.damage_green, input.approval_enabled, input.approval_rating,
      input.approval_description_strref, input.approval_description, &input.paperdoll_rgba,
      input.paperdoll_width, input.paperdoll_height});
  for (const auto& companion : input.companions) {
    characters.push_back(CharacterSpec{
        companion.name.empty() ? companion.template_resref : companion.name,
        companion.template_resref, std::max(0, companion.health),
        std::max(1, companion.max_health), std::max(0, companion.resource),
        std::max(1, companion.max_resource), companion.fatigue, companion.armor, companion.defense,
        companion.attack, companion.damage, companion.armor_green, companion.defense_green,
        companion.attack_green, companion.damage_green, companion.approval_enabled,
        companion.approval_rating, companion.approval_description_strref,
        companion.approval_description, &companion.paperdoll_rgba,
        companion.paperdoll_width, companion.paperdoll_height});
  }

  dao::world::ItemDefs loaded_defs;
  const dao::world::ItemDefs* defs = nullptr;
  if (input.manager != nullptr && dao::world::load_item_defs(*input.manager, loaded_defs)) {
    defs = &loaded_defs;
  }
  ItemResolver resolver;
  resolver.manager = input.manager;
  resolver.texts = input.texts;
  resolver.defs = defs;
  resolver.material.manager = input.manager;
  resolver.material.texts = input.texts;

  // The Party Inventory page lists the carried ``ItemList`` of every active
  // party member (the Equipment page shows only the selected character).
  int next_order = 0;
  for (const auto& spec : characters) {
    dao::ui::InventoryCharacterView character;
    character.name = spec.name;
    character.health = spec.health;
    character.max_health = spec.max_health;
    character.resource = spec.resource;
    character.max_resource = spec.max_resource;
    character.fatigue = spec.fatigue;
    character.armor = spec.armor;
    character.defense = spec.defense;
    character.attack = spec.attack;
    character.damage = spec.damage;
    character.armor_green = spec.armor_green;
    character.defense_green = spec.defense_green;
    character.attack_green = spec.attack_green;
    character.damage_green = spec.damage_green;
    character.approval_enabled = spec.approval_enabled;
    character.approval_rating = spec.approval_rating;
    character.approval_description_strref = spec.approval_description_strref;
    character.approval_description = spec.approval_description;
    if (spec.paperdoll_rgba != nullptr && !spec.paperdoll_rgba->empty() &&
        spec.paperdoll_width > 0 && spec.paperdoll_height > 0 &&
        spec.paperdoll_rgba->size() ==
            static_cast<std::size_t>(spec.paperdoll_width) * spec.paperdoll_height * 4) {
      character.paperdoll.width = spec.paperdoll_width;
      character.paperdoll.height = spec.paperdoll_height;
      character.paperdoll.rgba = *spec.paperdoll_rgba;
    }
    // Parse the character's UTC template for the equipped slots and carried
    // items (``Equip_ItemList`` / ``ItemList``).
    if (input.manager != nullptr && !spec.template_resref.empty()) {
      std::string entry = spec.template_resref;
      if (entry.size() < 4 || lower_ascii(entry.substr(entry.size() - 4)) != ".utc") {
        entry += ".utc";
      }
      try {
        const auto resolution = input.manager->resolve_variant(entry);
        if (!resolution.missing() && resolution.winner.has_value()) {
          const auto document =
              dao::gff3::parse_gff3(input.manager->read_resolution(resolution),
                                    resolution.winner->name);
          if (document.root) {
            const auto& root = *document.root;
            if (const auto* equip = find_field(root, "Equip_ItemList"); equip != nullptr) {
              const auto* slots =
                  std::get_if<std::vector<dao::gff3::StructPtr>>(&equip->value.storage);
              for (const auto& slot_struct : slots != nullptr ? *slots
                                                              : std::vector<dao::gff3::StructPtr>{}) {
                if (!slot_struct) {
                  continue;
                }
                const int slot = slot_from_type_id(static_cast<int>(slot_struct->type_id));
                if (slot < 0) {
                  continue;
                }
                // Two weapon sets live in the template; the screen shows the
                // primary set (SetNumber != 1, matching equipment.cpp).
                if (const auto set = int_field(*slot_struct, "SetNumber");
                    set.has_value() && *set == 1) {
                  continue;
                }
                const auto resref = text_field(*slot_struct, "TemplateResRef");
                if (!resref.has_value()) {
                  continue;
                }
                const ItemInfo info = resolver.describe(*resref);
                character.slot_icons[static_cast<std::size_t>(slot)] = info.icon;
                character.slot_resrefs[static_cast<std::size_t>(slot)] = *resref;
                character.slot_tooltips[static_cast<std::size_t>(slot)] = info.tooltip;
              }
            }
            if (const auto* items = find_field(root, "ItemList"); items != nullptr) {
              const auto* entries =
                  std::get_if<std::vector<dao::gff3::StructPtr>>(&items->value.storage);
              for (const auto& entry_struct :
                   entries != nullptr ? *entries : std::vector<dao::gff3::StructPtr>{}) {
                if (!entry_struct) {
                  continue;
                }
                const auto resref = text_field(*entry_struct, "TemplateResRef");
                if (!resref.has_value()) {
                  continue;
                }
                const ItemInfo info = resolver.describe(*resref);
                dao::ui::InventoryItemView item;
                item.resref = *resref;
                item.name = info.name;
                item.icon = info.icon;
                item.category = info.category;
                item.order = next_order++;
                item.tooltip = info.tooltip;
                if (const auto stack = int_field(*entry_struct, "StackCount");
                    stack.has_value() && *stack > 1) {
                  item.stack = *stack;
                }
                state.items.push_back(std::move(item));
              }
            }
          }
        }
      } catch (const std::exception&) {
        // A missing template leaves the Equipment page empty (silhouettes only).
      }
    }
    state.characters.push_back(std::move(character));
  }
  state.capacity = static_cast<int>(state.items.size());
  state.character = 0;
  state.tab = dao::ui::InventoryTab::All;
  state.sort_mode = 0;
  state.list_scroll = 0;
  state.selected_item = state.items.empty() ? -1 : 0;
}

}  // namespace dao::viewer
