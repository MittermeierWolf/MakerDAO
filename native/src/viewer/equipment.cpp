#include "viewer/equipment.hpp"

#include "viewer/cut_binding.hpp"

namespace dao::viewer {
namespace {

[[nodiscard]] std::string trim_text(std::string text) {
  const auto nul = text.find('\0');
  if (nul != std::string::npos) {
    text.resize(nul);
  }
  while (!text.empty() && (text.back() == '\0' || text.back() == ' ')) {
    text.pop_back();
  }
  return text;
}

[[nodiscard]] std::optional<std::string> item_template_resref(
    const dao::gff3::Struct3& slot) {
  const auto* field = slot.find("TemplateResRef");
  if (field == nullptr) {
    return std::nullopt;
  }
  const auto* text = std::get_if<std::string>(&field->value.storage);
  if (text == nullptr) {
    return std::nullopt;
  }
  const std::string item = trim_text(*text);
  if (item.empty()) {
    return std::nullopt;
  }
  return item;
}

[[nodiscard]] bool belongs_to_primary_weapon_set(const dao::gff3::Struct3& slot) {
  const auto* set_field = slot.find("SetNumber");
  if (set_field == nullptr) {
    return true;
  }
  const auto* set_value = std::get_if<std::int64_t>(&set_field->value.storage);
  return set_value == nullptr || *set_value != 1;
}

/// Resolve a ``weaponparts.gda`` attachment row to its skeleton node name
/// (cached across weapons; table loaded once).
[[nodiscard]] std::string weapon_part_node(const ResourceManager& manager, int part_row) {
  static std::map<int, std::string> part_names;
  return resolve_cut_node_name(manager, part_names, part_row);
}

}  // namespace

CombatLoadout resolve_combat_loadout(const ResourceManager& manager,
                                     const dao::gff3::GFF3File& utc_document,
                                     const dao::world::ItemDefs& item_defs,
                                     const dao::world::Appearance* appearance) {
  CombatLoadout loadout;
  const std::string appearance_combat =
      appearance != nullptr ? appearance->combat_tree : std::string();
  loadout.die_tree = appearance != nullptr ? appearance->anim_set : std::string();
  loadout.movement_tree =
      appearance != nullptr ? appearance->combat_movement_tree : std::string();
  loadout.overlay_tree = appearance != nullptr ? appearance->overlay_tree : std::string();
  loadout.combat_tree = appearance_combat;
  if (!utc_document.root) {
    return loadout;
  }
  const auto* equipment = utc_document.root->find("Equip_ItemList");
  if (equipment == nullptr) {
    return loadout;
  }
  const auto* slots = std::get_if<std::vector<dao::gff3::StructPtr>>(&equipment->value.storage);
  if (slots == nullptr) {
    return loadout;
  }
  std::optional<WeaponItem> main_hand;
  std::optional<WeaponItem> off_hand;
  for (const auto& slot_struct : *slots) {
    if (!slot_struct) {
      continue;
    }
    const int inventory_slot = static_cast<int>(slot_struct->type_id);
    if (inventory_slot < 0 || inventory_slot > 2) {
      continue;
    }
    if (!belongs_to_primary_weapon_set(*slot_struct)) {
      continue;
    }
    const auto item_resref = item_template_resref(*slot_struct);
    if (!item_resref) {
      continue;
    }
    const auto item_resolution = manager.resolve_variant(*item_resref + ".uti");
    if (!item_resolution.winner) {
      continue;
    }
    dao::gff3::GFF3File item_document;
    try {
      item_document = dao::gff3::parse_gff3(manager.read_resolution(item_resolution),
                                            item_resolution.winner->name);
    } catch (const std::exception&) {
      continue;
    }
    const auto variation_pair = dao::world::item_variation(item_document);
    if (!variation_pair) {
      continue;
    }
    const dao::world::ItemDefRow* def = item_defs.lookup(variation_pair->first);
    WeaponItem item;
    item.inventory_slot = inventory_slot == 2 ? 1 : inventory_slot;
    item.item_resref = *item_resref;
    item.base_item = variation_pair->first;
    item.model_variation = variation_pair->second;
    if (def != nullptr) {
      item.equippable_slots = def->equippable_slots;
      item.category = def->category;
      item.anim_tree = def->anim_tree;
      item.anim_overlay = def->anim_overlay;
      const int sheathed_row =
          item.inventory_slot == 0 ? def->main_sheathed : def->off_sheathed;
      const int drawn_row = item.inventory_slot == 0 ? def->main_drawn : def->off_drawn;
      item.sheathed_node = weapon_part_node(manager, sheathed_row);
      item.drawn_node = weapon_part_node(manager, drawn_row);
    }
    if (item.drawn_node.empty()) {
      item.drawn_node = item.inventory_slot == 0 ? "Prop01" : "Prop02";
    }
    if (item.sheathed_node.empty()) {
      item.sheathed_node = item.drawn_node;
    }
    if (item.inventory_slot == 0) {
      if (!main_hand) {
        main_hand = std::move(item);
      }
    } else if (!off_hand && (def == nullptr || def->equippable_slots != 16)) {
      off_hand = std::move(item);
    }
  }
  if (main_hand) {
    loadout.weapons.push_back(*main_hand);
  }
  if (off_hand) {
    loadout.weapons.push_back(*off_hand);
  }
  const bool humanoid =
      lower_text(appearance_combat).find("combat_humanoid") != std::string::npos;
  if (humanoid && main_hand && (main_hand->equippable_slots & 1) != 0) {
    if (!main_hand->anim_tree.empty()) {
      loadout.combat_tree = main_hand->anim_tree;
    } else if (main_hand->equippable_slots == 1) {
      // Main-hand only: greatsword, maul, battleaxe, staff (handled above).
      loadout.combat_tree = "TW.anb";
    } else if (off_hand) {
      const bool shield = lower_text(off_hand->category) == "shield" ||
                          off_hand->equippable_slots == 2;
      if (shield) {
        loadout.combat_tree = "WS.anb";
      } else if ((off_hand->equippable_slots & 2) != 0) {
        loadout.combat_tree = "DW.anb";
      } else {
        loadout.combat_tree = "OW.anb";
      }
    } else {
      loadout.combat_tree = "OW.anb";
    }
  }
  if (loadout.combat_tree.empty()) {
    loadout.combat_tree = appearance_combat;
  }
  return loadout;
}

std::unique_ptr<ActorBody> build_equipped_weapon_body(
    const ResourceManager& manager, const std::string& item_resref, VariationTables& tables,
    MaterialCache& materials, std::string* out_mesh_name) {
  const std::string table_name = cut_weapon_table(item_resref);
  if (table_name.empty()) {
    return nullptr;
  }
  const auto item_resolution = manager.resolve_variant(item_resref + ".uti");
  if (!item_resolution.winner) {
    return nullptr;
  }
  dao::gff3::GFF3File item_document;
  try {
    item_document = dao::gff3::parse_gff3(manager.read_resolution(item_resolution),
                                          item_resolution.winner->name);
  } catch (const std::exception&) {
    return nullptr;
  }
  const auto variation_pair = dao::world::item_variation(item_document);
  if (!variation_pair) {
    return nullptr;
  }
  const dao::world::Variation* variation = nullptr;
  try {
    const auto& table = tables.table(table_name);
    const auto found = table.find(variation_pair->second);
    if (found != table.end()) {
      variation = &found->second;
    }
  } catch (const std::exception&) {
    return nullptr;
  }
  if (variation == nullptr || variation->slot.empty()) {
    return nullptr;
  }
  const std::string base =
      "w_" + lower_text(variation->slot) + "_" + lower_text(variation->code) +
      lower_text(variation->suffix);
  std::string weapon_mesh_name;
  for (const int variant : {0, 1, 2}) {
    const std::string candidate = base + "_" + std::to_string(variant) + ".mmh";
    if (!manager.resolve(candidate).missing()) {
      weapon_mesh_name = candidate;
      break;
    }
  }
  if (weapon_mesh_name.empty()) {
    return nullptr;
  }
  const auto hierarchy_resolution = manager.resolve(weapon_mesh_name);
  if (hierarchy_resolution.missing()) {
    return nullptr;
  }
  const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
  try {
    auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, weapon_mesh_name);
    const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
    if (mesh_resolution.missing()) {
      return nullptr;
    }
    const auto mesh_bytes = manager.read_resolution(mesh_resolution);
    auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
    auto model = dao::world::build_render_model(mesh, hierarchy);
    apply_submesh_node_transforms(model, hierarchy);
    auto weapon = std::make_unique<ActorBody>();
    weapon->geometry.begin_actor();
    weapon->geometry.append(model, Mat4{}, nullptr, &hierarchy);
    weapon->finalize(manager, materials);
    if (!weapon->active) {
      return nullptr;
    }
    if (out_mesh_name != nullptr) {
      *out_mesh_name = weapon_mesh_name;
    }
    return weapon;
  } catch (const std::exception&) {
    return nullptr;
  }
}

void spawn_equipped_weapons(const ResourceManager& manager, VariationTables& tables,
                            MaterialCache& materials, const CombatLoadout& loadout,
                            ActorBody* owner_body, bool owner_is_player,
                            std::vector<std::unique_ptr<ActorBody>>& animated_actors) {
  for (const WeaponItem& item : loadout.weapons) {
    std::string mesh_name;
    auto weapon =
        build_equipped_weapon_body(manager, item.item_resref, tables, materials, &mesh_name);
    if (!weapon) {
      continue;
    }
    weapon->equip_weapon_model = true;
    weapon->equip_owner_body = owner_body;
    weapon->equip_weapon_owner_player = owner_is_player;
    weapon->equip_weapon_drawn_node = item.drawn_node;
    weapon->equip_weapon_sheathed_node = item.sheathed_node;
    weapon->equip_weapon_node = item.sheathed_node;
    weapon->equip_weapon_slot = item.inventory_slot;
    weapon->cut_actor_visible = false;
    const std::string owner_name =
        owner_body != nullptr ? owner_body->source_tag : std::string("player");
    std::printf("equip weapon owner=%s slot=%d item=%s mesh=%s sheath=%s drawn=%s\n",
                owner_name.c_str(), item.inventory_slot, item.item_resref.c_str(),
                mesh_name.c_str(), item.sheathed_node.c_str(), item.drawn_node.c_str());
    animated_actors.push_back(std::move(weapon));
  }
}

std::vector<ChargenPreviewWeapon> build_chargen_preview_weapons(
    const ResourceManager& manager, VariationTables& tables, MaterialCache& materials,
    std::string_view outfit_template) {
  std::vector<ChargenPreviewWeapon> result;
  if (outfit_template.empty()) {
    return result;
  }
  std::string entry(outfit_template);
  if (entry.find('.') == std::string::npos) {
    entry += ".utc";
  }
  const auto resolution = manager.resolve(entry);
  if (resolution.missing() || !resolution.winner.has_value()) {
    return result;
  }
  dao::gff3::GFF3File document;
  try {
    document = dao::gff3::parse_gff3(manager.read_resolution(resolution),
                                     resolution.winner->name);
  } catch (const std::exception&) {
    return result;
  }
  if (!document.root) {
    return result;
  }
  dao::world::ItemDefs item_defs;
  static_cast<void>(dao::world::load_item_defs(manager, item_defs));
  const CombatLoadout loadout = resolve_combat_loadout(manager, document, item_defs, nullptr);
  for (const WeaponItem& item : loadout.weapons) {
    auto weapon = build_equipped_weapon_body(manager, item.item_resref, tables, materials);
    if (!weapon || !weapon->active) {
      continue;
    }
    std::string socket = item.sheathed_node.empty() ? item.drawn_node : item.sheathed_node;
    if (socket.empty()) {
      socket = item.inventory_slot == 0 ? "Prop01" : "Prop02";
    }
    result.push_back(ChargenPreviewWeapon{std::move(weapon), std::move(socket)});
  }
  return result;
}

}  // namespace dao::viewer
