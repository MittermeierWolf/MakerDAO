#include "viewer/combat_anim.hpp"

#include <algorithm>
#include <cctype>

namespace dao::viewer {
namespace {

[[nodiscard]] const dao::world::Animation* cached_clip(
    const ResourceManager& manager, std::map<std::string, dao::world::Animation>& cache,
    const std::string& clip_name) {
  if (clip_name.empty()) {
    return nullptr;
  }
  const std::string key = lower_text(clip_name);
  const auto found = cache.find(key);
  if (found != cache.end()) {
    return &found->second;
  }
  const auto resolution = manager.resolve(clip_name);
  if (resolution.missing() || !resolution.winner.has_value()) {
    return nullptr;
  }
  try {
    const auto payload = dao::content::read_entry_payload(
        manager.root() / resolution.winner->container, resolution.winner->name);
    auto inserted = cache.emplace(key, dao::world::parse_ani(payload, clip_name));
    return &inserted.first->second;
  } catch (const std::exception&) {
    return nullptr;
  }
}

[[nodiscard]] double clip_event_time(const ResourceManager& manager,
                                     const std::string& clip_name,
                                     std::int32_t event_id) {
  if (clip_name.empty()) {
    return -1.0;
  }
  std::string evt_name = clip_name;
  const auto dot = evt_name.find_last_of('.');
  if (dot == std::string::npos) {
    evt_name += ".evt";
  } else {
    evt_name = evt_name.substr(0, dot) + ".evt";
  }
  const auto resolution = manager.resolve(evt_name);
  if (resolution.missing() || !resolution.winner.has_value()) {
    return -1.0;
  }
  try {
    const auto payload = dao::content::read_entry_payload(
        manager.root() / resolution.winner->container, resolution.winner->name);
    const auto events = dao::world::parse_evt(payload, evt_name);
    for (const auto& event : events.events) {
      if (event.id == event_id) {
        return event.time;
      }
    }
    return -1.0;
  } catch (const std::exception&) {
    return -1.0;
  }
}

[[nodiscard]] double clip_impact_time(const ResourceManager& manager,
                                      const std::string& clip_name) {
  return clip_event_time(manager, clip_name, 1);
}

[[nodiscard]] int attack_variant_index(std::string_view name) {
  constexpr std::string_view prefix = "attk_v";
  if (name.size() <= prefix.size() || name.substr(0, prefix.size()) != prefix) {
    return -1;
  }
  const auto suffix = name.substr(prefix.size());
  if (suffix.empty() || suffix.size() > 1 || suffix.front() < '1' || suffix.front() > '6') {
    return -1;
  }
  return suffix.front() - '0';
}

struct TreeClips {
  const dao::world::Animation* ready = nullptr;
  const dao::world::Animation* enter = nullptr;
  const dao::world::Animation* exit = nullptr;
  const dao::world::Animation* die = nullptr;
  const dao::world::Animation* die_loop = nullptr;
  const dao::world::Animation* walk = nullptr;
  const dao::world::Animation* run = nullptr;
  const dao::world::Animation* walk_forward_left = nullptr;
  const dao::world::Animation* walk_forward_right = nullptr;
  const dao::world::Animation* walk_backward = nullptr;
  const dao::world::Animation* walk_backward_left = nullptr;
  const dao::world::Animation* walk_backward_right = nullptr;
  const dao::world::Animation* hit = nullptr;
  std::map<int, const dao::world::Animation*> attacks;
};

[[nodiscard]] TreeClips read_tree(const ResourceManager& manager,
                                  std::map<std::string, dao::world::Animation>& cache,
                                  const std::string& tree_name) {
  TreeClips result;
  if (tree_name.empty()) {
    return result;
  }
  const auto resolution = manager.resolve(tree_name);
  if (resolution.missing() || !resolution.winner.has_value()) {
    return result;
  }
  dao::world::CubTree tree;
  try {
    tree = dao::world::parse_cub(manager.read_resolution(resolution),
                                 resolution.winner->name);
  } catch (const std::exception&) {
    return result;
  }
  for (const auto& node : tree.nodes) {
    if (node.clip.empty()) {
      continue;
    }
    const std::string name = lower_text(node.name);
    if (name == "pause" && result.ready == nullptr) {
      result.ready = cached_clip(manager, cache, node.clip);
    } else if ((name == "enter" || name == "unarmed_enter") && result.enter == nullptr) {
      result.enter = cached_clip(manager, cache, node.clip);
    } else if ((name == "exit" || name == "unarmed_exit") && result.exit == nullptr) {
      result.exit = cached_clip(manager, cache, node.clip);
    } else if (name == "die" && result.die == nullptr) {
      result.die = cached_clip(manager, cache, node.clip);
    } else if (name == "dieloop" && result.die_loop == nullptr) {
      result.die_loop = cached_clip(manager, cache, node.clip);
    } else if (name == "walkf" && result.walk == nullptr) {
      result.walk = cached_clip(manager, cache, node.clip);
    } else if (name == "walkfl" && result.walk_forward_left == nullptr) {
      result.walk_forward_left = cached_clip(manager, cache, node.clip);
    } else if (name == "walkfr" && result.walk_forward_right == nullptr) {
      result.walk_forward_right = cached_clip(manager, cache, node.clip);
    } else if (name == "walkb" && result.walk_backward == nullptr) {
      result.walk_backward = cached_clip(manager, cache, node.clip);
    } else if (name == "walkbl" && result.walk_backward_left == nullptr) {
      result.walk_backward_left = cached_clip(manager, cache, node.clip);
    } else if (name == "walkbr" && result.walk_backward_right == nullptr) {
      result.walk_backward_right = cached_clip(manager, cache, node.clip);
    } else if (name == "runf" && result.run == nullptr) {
      result.run = cached_clip(manager, cache, node.clip);
    } else if (name == "bdmg" && result.hit == nullptr) {
      result.hit = cached_clip(manager, cache, node.clip);
    } else if (const int variant = attack_variant_index(name);
               variant > 0 && result.attacks.find(variant) == result.attacks.end()) {
      if (const auto* clip = cached_clip(manager, cache, node.clip); clip != nullptr) {
        result.attacks.emplace(variant, clip);
      }
    }
  }
  return result;
}

}  // namespace

CombatAnimSet load_combat_anim_set(const ResourceManager& manager,
                                   std::map<std::string, dao::world::Animation>& cache,
                                   const std::string& tree_name,
                                   const std::string& die_fallback_tree,
                                   const std::string& movement_tree,
                                   const std::string& overlay_tree) {
  CombatAnimSet set;
  set.tree_name = tree_name;
  const TreeClips primary = read_tree(manager, cache, tree_name);
  set.ready = primary.ready;
  set.enter = primary.enter;
  set.exit = primary.exit;
  if (set.enter != nullptr) {
    set.enter_main_time = clip_event_time(manager, set.enter->name, 3);
    set.enter_off_time = clip_event_time(manager, set.enter->name, 4);
  }
  if (set.exit != nullptr) {
    set.exit_main_time = clip_event_time(manager, set.exit->name, 5);
    set.exit_off_time = clip_event_time(manager, set.exit->name, 6);
  }
  set.die = primary.die;
  set.die_loop = primary.die_loop;
  for (const auto& [variant, clip] : primary.attacks) {
    (void)variant;
    if (clip != nullptr) {
      set.attacks.push_back(clip);
      set.attack_impacts.push_back(clip_impact_time(manager, clip->name));
    }
  }
  if ((set.die == nullptr || set.die_loop == nullptr) && !die_fallback_tree.empty() &&
      lower_text(die_fallback_tree) != lower_text(tree_name)) {
    const TreeClips fallback = read_tree(manager, cache, die_fallback_tree);
    if (set.die == nullptr) {
      set.die = fallback.die;
    }
    if (set.die_loop == nullptr) {
      set.die_loop = fallback.die_loop;
    }
  }
  if (!movement_tree.empty() && lower_text(movement_tree) != lower_text(tree_name)) {
    const TreeClips movement = read_tree(manager, cache, movement_tree);
    set.walk = movement.walk;
    set.run = movement.run;
    set.strafe_forward_left = movement.walk_forward_left;
    set.strafe_forward_right = movement.walk_forward_right;
    set.strafe_backward = movement.walk_backward;
    set.strafe_backward_left = movement.walk_backward_left;
    set.strafe_backward_right = movement.walk_backward_right;
  } else {
    set.walk = primary.walk;
    set.run = primary.run;
    set.strafe_forward_left = primary.walk_forward_left;
    set.strafe_forward_right = primary.walk_forward_right;
    set.strafe_backward = primary.walk_backward;
    set.strafe_backward_left = primary.walk_backward_left;
    set.strafe_backward_right = primary.walk_backward_right;
  }
  if (!overlay_tree.empty()) {
    const TreeClips overlay = read_tree(manager, cache, overlay_tree);
    set.hit = overlay.hit;
  }
  return set;
}

}  // namespace dao::viewer
