#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dao/ui/inventory_menu.hpp"
#include "viewer/dialogue.hpp"

namespace dao::content {
class ResourceManager;
}

namespace dao::viewer {

/// One companion shown on the Equipment page (character selector arrows).
/// Same data as the hero block above, per party member.
struct InventoryCharacterInput {
  std::string name;
  std::string template_resref;  ///< UTC resref (without .utc); empty = no gear
  int health = 100;
  int max_health = 100;
  int resource = 100;
  int max_resource = 100;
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
  std::vector<std::uint8_t> paperdoll_rgba;
  int paperdoll_width = 0;
  int paperdoll_height = 0;
};

/// Runtime inputs for the inventory screen model.  Inventory item lists come
/// from the character's UTC template (``ItemList``); equipped item icons from
/// its ``Equip_ItemList``; the paper-doll picture is the live full-body
/// snapshot rendered by the caller (viewer/portraits.cpp).
struct InventoryMenuModelInput {
  const dao::content::ResourceManager* manager = nullptr;
  const TalkTexts* texts = nullptr;
  std::string player_template;  ///< UTC resref (without .utc); empty = no gear
  std::string player_name;
  std::string hero_class;  ///< warrior / rogue / mage (resource pool label only)
  int money = 0;
  int capacity_max = 70;
  int health = 100;
  int max_health = 100;
  int resource = 100;
  int max_resource = 100;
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
  std::vector<std::uint8_t> paperdoll_rgba;
  int paperdoll_width = 0;
  int paperdoll_height = 0;
  /// Party companions after the hero (character selector order).  Their
  /// carried ``ItemList`` entries join the shared Party Inventory page.
  std::vector<InventoryCharacterInput> companions;
};

/// Populate the inventory screen model from the running character template.
/// Called when the Library / HUD Inventory button opens the screen.
void build_inventory_menu_state(dao::ui::InventoryMenuState& state,
                                const InventoryMenuModelInput& input);

}  // namespace dao::viewer
