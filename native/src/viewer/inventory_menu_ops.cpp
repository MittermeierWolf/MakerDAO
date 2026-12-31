#include "viewer/inventory_menu_ops.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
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
struct MaterialTables {
  const dao::content::ResourceManager* manager = nullptr;
  const TalkTexts* texts = nullptr;
  bool loaded = false;
  std::map<int, int> type_to_rule;
  std::map<int, std::pair<std::string, std::string>> rule_names;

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

  void load_table(const char* name, bool rules) {
    const auto resolution = manager->resolve(name);
    if (resolution.missing() || !resolution.winner.has_value()) {
      return;
    }
    const auto doc = dao::gff4::parse_gff4(manager->read_resolution(resolution),
                                           resolution.winner->name);
    if (!doc.top_level) {
      return;
    }
    const auto* rows = doc.top_level->get(10003);
    if (rows == nullptr || rows->value.kind != dao::gff4::ValueKind::list) {
      return;
    }
    for (const auto& entry : rows->value.list) {
      if (entry.kind != dao::gff4::ValueKind::struct_value || !entry.structure) {
        continue;
      }
      const auto get_int = [&](std::uint32_t label) -> int {
        const auto* field = entry.structure->get(label);
        if (field == nullptr || field->value.kind != dao::gff4::ValueKind::integer) {
          return 0;
        }
        return static_cast<int>(field->value.integer);
      };
      const auto get_text = [&](std::uint32_t label) -> std::string {
        const auto* field = entry.structure->get(label);
        if (field == nullptr || field->value.kind != dao::gff4::ValueKind::text) {
          return {};
        }
        return trim_text(field->value.text);
      };
      const int id = get_int(10005);
      if (id == 0) {
        continue;
      }
      if (!rules) {
        type_to_rule[id] = get_int(10008);
      } else {
        const std::string label = get_text(10006);
        const std::string short_name = resolve_text(get_int(10007), label);
        std::string long_name = resolve_text(get_int(10008), label);
        if (long_name.empty()) {
          long_name = short_name;
        }
        rule_names[id] = {short_name, long_name};
      }
    }
  }

  void ensure() {
    if (loaded || manager == nullptr) {
      return;
    }
    loaded = true;
    try {
      load_table("materialtypes.gda", false);
      load_table("materialrules.gda", true);
    } catch (const std::exception&) {
      type_to_rule.clear();
      rule_names.clear();
    }
  }

  [[nodiscard]] std::pair<std::string, std::string> lookup(int material_type) {
    ensure();
    if (material_type == 0) {
      return {};
    }
    const auto rule = type_to_rule.find(material_type);
    if (rule == type_to_rule.end()) {
      return {};
    }
    const auto names = rule_names.find(rule->second);
    if (names == rule_names.end()) {
      return {};
    }
    return names->second;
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
                    const auto material_names = material.lookup(material_type);
                    info.tooltip.header = info.name;
                    if (unique == 0 && !material_names.first.empty()) {
                      info.tooltip.header += " (" + material_names.first + ")";
                    }
                    if (!base_name.empty()) {
                      info.tooltip.lines.push_back(base_name);
                    }
                    if (!material_names.second.empty()) {
                      info.tooltip.lines.push_back(material_names.second);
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
                    info.tooltip.lines.push_back(text);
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
      input.damage_green, &input.paperdoll_rgba, input.paperdoll_width, input.paperdoll_height});
  for (const auto& companion : input.companions) {
    characters.push_back(CharacterSpec{
        companion.name.empty() ? companion.template_resref : companion.name,
        companion.template_resref, std::max(0, companion.health),
        std::max(1, companion.max_health), std::max(0, companion.resource),
        std::max(1, companion.max_resource), companion.fatigue, companion.armor, companion.defense,
        companion.attack, companion.damage, companion.armor_green, companion.defense_green,
        companion.attack_green, companion.damage_green, &companion.paperdoll_rgba,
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
