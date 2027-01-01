#pragma once
// Creature equipment resolution and weapon model attachment for gameplay.
// Uses the shipped UTI templates, ``bitm_base.gda`` and the weapon variation
// tables; the same weapon mesh builder is shared with cutscene weapon spawning.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/actors.hpp"
#include "viewer/appearance.hpp"

namespace dao::viewer {

/// One equipped main-hand/offhand item with the base-item row fields that pick
/// the weapon animation set.
struct WeaponItem {
  int inventory_slot = 0;  ///< 0 main hand, 1 offhand (2 ranged ammo)
  std::string item_resref;
  int base_item = 0;
  int model_variation = 0;
  int equippable_slots = 0;  ///< BITM 10011 (1 main, 2 offhand, 16 chest, ...)
  std::string category;      ///< BITM 10034 (Melee/Ranged/Shield/Armor)
  std::string anim_tree;     ///< BITM 10026 (Bow.anb/Cbow.anb/Staff.anb)
  std::string anim_overlay;  ///< BITM 10027
  /// Resolved skeleton attachment nodes (``weaponparts.gda`` rows via
  /// bitm_base 10012-10015): hand socket when drawn, back/hip socket sheathed.
  std::string sheathed_node;
  std::string drawn_node;
};

struct CombatLoadout {
  /// Combat animation tree for the active weapon set (OW/WS/TW/DW/Bow/Staff or
  /// the appearance's own combat tree for non-humanoids/unarmed).
  std::string combat_tree;
  /// Exploration tree used for ``die``/``dieloop`` fallback.
  std::string die_tree;
  /// Appearance combat movement tree (``combat_movement.anb``,
  /// ``c_RODENTa_cbtmvt.anb``) for hostile walk/run clips.
  std::string movement_tree;
  /// Appearance overlay tree (``humanoid_overlay.anb``) for ``bdmg`` hit reaction.
  std::string overlay_tree;
  /// Equipped weapon slots to spawn visibly (main hand and offhand, primary set).
  std::vector<WeaponItem> weapons;
};

/// Resolve the creature's visible weapons and combat animation tree from its
/// UTC ``Equip_ItemList`` and ``apr_base`` row.
[[nodiscard]] CombatLoadout resolve_combat_loadout(
    const ResourceManager& manager, const dao::gff3::GFF3File& utc_document,
    const dao::world::ItemDefs& item_defs, const dao::world::Appearance* appearance);

/// Build one equipped item's render body from its ``*_variation.gda`` mesh
/// (``w_<slot>_<code><suffix>_<variant>.mmh``). Returns null when the item is
/// not a modelable weapon/shield or its resources are missing.
[[nodiscard]] std::unique_ptr<ActorBody> build_equipped_weapon_body(
    const ResourceManager& manager, const std::string& item_resref,
    VariationTables& tables, MaterialCache& materials, std::string* out_mesh_name = nullptr);

/// Build the loadout's weapon bodies and append them to ``animated_actors`` as
/// children attached to Prop01/Prop02 of their owner's skeleton.
void spawn_equipped_weapons(const ResourceManager& manager, VariationTables& tables,
                            MaterialCache& materials, const CombatLoadout& loadout,
                            ActorBody* owner_body, bool owner_is_player,
                            std::vector<std::unique_ptr<ActorBody>>& animated_actors);

/// One fully built sheathed weapon for the chargen preview paper-doll. The
/// weapon's ``live``/``items``/``palette`` are posed rigidly by applying the
/// owner body's ``node_world(socket)`` matrix as the PaperdollPart model.
struct ChargenPreviewWeapon {
  std::unique_ptr<ActorBody> body;
  std::string socket;
};

/// Resolve and build the primary weapon set of a chargen outfit template
/// (``default_*.utc`` from background_defaults.gda). ``materials`` must outlive
/// the returned bodies because DrawItems reference its cached textures.
[[nodiscard]] std::vector<ChargenPreviewWeapon> build_chargen_preview_weapons(
    const ResourceManager& manager, VariationTables& tables, MaterialCache& materials,
    std::string_view outfit_template);

}  // namespace dao::viewer
