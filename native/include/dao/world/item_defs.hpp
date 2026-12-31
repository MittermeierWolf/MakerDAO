#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff3/gff3.hpp"

namespace dao::world {

/// One ``bitm_base.gda`` row (base item definitions).
struct ItemDefRow {
  /// ``10005``: row id, referenced by UTI ``BaseItem``.
  int base_item = 0;
  /// ``10006``: label (``Weapon - Longsword``, tooltip fallback).
  std::string name;
  /// ``10007``: TLK string ref for the localized base-item name
  /// (``ItemUtils.BaseItemName`` HASH_NAMESTRREF); 0 when absent.
  int name_strref = 0;
  /// ``10049``/``10050``/``10051``/``10052``: ReqProp1, ReqProp1Val,
  /// ReqProp2, ReqProp2Val (item equip requirements; the materialrules
  /// ReqProp*Mod values are added to the base values).
  int req_prop1 = 0;
  double req_prop1_value = 0.0;
  int req_prop2 = 0;
  double req_prop2_value = 0.0;
  /// ``10057``: IsHeavy (heavy one-hand weapons show "Main hand").
  bool is_heavy = false;
  /// ``10058``: ShowMaterial (ItemUtils.ShowMaterial gate for the tooltip's
  /// material suffix and LongMaterialType line).
  bool show_material = false;
  /// ``10011``: equippable slot bitmask (``1 << INVENTORY_SLOT_*``;
  /// 1 = main hand, 2 = offhand, 16 = chest, ...).
  int equippable_slots = 0;
  /// ``10012``-``10015``: ``weaponparts.gda`` attachment rows for the main and
  /// offhand slots, sheathed and drawn. ``0`` means unattached/invalid.
  int main_sheathed = 0;
  int off_sheathed = 0;
  int main_drawn = 0;
  int off_drawn = 0;
  /// ``10017``: weapon attach offset (used only for ``use_offset`` attachment
  /// rows, i.e. back/sheath sockets).
  float attach_offset = 0.0F;
  /// ``10026``: per-weapon animation tree (``Bow.anb``, ``Staff.anb``),
  /// empty for melee weapons.
  std::string anim_tree;
  /// ``10027``: per-weapon overlay animation tree.
  std::string anim_overlay;
  /// ``10034``: combat category (``Melee``, ``Ranged``, ``Shield``, ``Armor``).
  std::string category;
};

class ItemDefsError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Parsed ``bitm_base.gda`` indexed by base item id.
class ItemDefs {
 public:
  ItemDefs() = default;
  explicit ItemDefs(std::vector<ItemDefRow> rows);

  [[nodiscard]] static ItemDefs parse(std::span<const std::byte> data,
                                      std::string_view source = {});

  [[nodiscard]] const ItemDefRow* lookup(int base_item) const noexcept;
  [[nodiscard]] std::size_t size() const noexcept { return rows_.size(); }

 private:
  std::vector<ItemDefRow> rows_;
};

/// Load ``bitm_base.gda`` through the resource manager; returns false when the
/// table is missing or unreadable.
[[nodiscard]] bool load_item_defs(const content::ResourceManager& manager, ItemDefs& out);

}  // namespace dao::world
