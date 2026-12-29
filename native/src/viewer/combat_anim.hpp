#pragma once
// Combat animation sets loaded from the appearance/weapon `.anb` blend trees
// (``OW/WS/TW/DW.anb``, ``Bow.anb``, ``c_RODENTa_cbt.anb``, ...).
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {

/// Animation clips resolved from one combat tree, plus the death fallback from
/// the creature's exploration tree when the combat tree has no ``die`` node.
/// Pointers reference entries in the caller's animation cache.
struct CombatAnimSet {
  std::string tree_name;
  const dao::world::Animation* ready = nullptr;   ///< tree node ``pause``
  const dao::world::Animation* die = nullptr;     ///< ``die`` (combat or fallback)
  const dao::world::Animation* die_loop = nullptr;  ///< ``dieloop``
  std::vector<const dao::world::Animation*> attacks;  ///< ``attk_v1`` .. ``attk_v6``

  [[nodiscard]] bool has_attacks() const noexcept { return !attacks.empty(); }
};

/// Load the ``paused``/attack/death clips from ``tree_name`` through
/// ``cache`` (keyed by lower-case clip name). Missing nodes stay null; missing
/// weapons or home rows degrade to no animations instead of failing.
[[nodiscard]] CombatAnimSet load_combat_anim_set(
    const ResourceManager& manager, std::map<std::string, dao::world::Animation>& cache,
    const std::string& tree_name, const std::string& die_fallback_tree = {});

}  // namespace dao::viewer
