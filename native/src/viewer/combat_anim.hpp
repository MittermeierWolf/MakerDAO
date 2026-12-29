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
  /// Weapon draw/sheath clips from the weapon tree (``enter``/``exit`` or
  /// ``unarmed_enter``/``unarmed_exit``).
  const dao::world::Animation* enter = nullptr;
  const dao::world::Animation* exit = nullptr;
  /// Equip/unequip animation event times (seconds into the clips): event ids
  /// 3/5 = main hand, 4/6 = offhand; -1 when the event is absent.
  double enter_main_time = -1.0;
  double enter_off_time = -1.0;
  double exit_main_time = -1.0;
  double exit_off_time = -1.0;
  const dao::world::Animation* die = nullptr;     ///< ``die`` (combat or fallback)
  const dao::world::Animation* die_loop = nullptr;  ///< ``dieloop``
  /// Upper-body damage reaction from the appearance overlay tree (``bdmg``).
  const dao::world::Animation* hit = nullptr;
  /// Locomotion clips from the appearance combat movement tree: ``walkf``,
  /// ``runf`` and the six directional ``walkf[lr]``/``walkb[lr]`` strafe clips.
  const dao::world::Animation* walk = nullptr;
  const dao::world::Animation* run = nullptr;
  const dao::world::Animation* strafe_forward_left = nullptr;
  const dao::world::Animation* strafe_forward_right = nullptr;
  const dao::world::Animation* strafe_backward = nullptr;
  const dao::world::Animation* strafe_backward_left = nullptr;
  const dao::world::Animation* strafe_backward_right = nullptr;
  std::vector<const dao::world::Animation*> attacks;  ///< ``attk_v1`` .. ``attk_v6``
  /// Attack-impact event times (seconds into each attack clip, ``.evt`` event
  /// id 1), aligned with ``attacks``; -1 when the clip has no event list.
  std::vector<double> attack_impacts;

  [[nodiscard]] bool has_attacks() const noexcept { return !attacks.empty(); }
};

/// Load the ``pause``/attack/death clips from ``tree_name`` and the walk/run
/// clips from ``movement_tree`` through ``cache`` (keyed by lower-case clip
/// name). Missing nodes stay null; missing weapons or home rows degrade to no
/// animations instead of failing.
[[nodiscard]] CombatAnimSet load_combat_anim_set(
    const ResourceManager& manager, std::map<std::string, dao::world::Animation>& cache,
    const std::string& tree_name, const std::string& die_fallback_tree = {},
    const std::string& movement_tree = {}, const std::string& overlay_tree = {});

}  // namespace dao::viewer
