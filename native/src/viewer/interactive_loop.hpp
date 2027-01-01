#pragma once
// Interactive event loop for the area viewer (extracted from dao-area-view.cpp).
// The context is the shell's local state bound by reference from run_area_view.
#include "viewer/support.hpp"
#include "viewer/journal_menu_ops.hpp"
#include "viewer/inventory_menu_ops.hpp"
#include "viewer/look_at.hpp"
#include "viewer/ambient.hpp"
#include "viewer/combat_anim.hpp"
#include "viewer/viewer.hpp"
#include "viewer/portraits.hpp"
#include "dao/ui/main_hud.hpp"
#include "dao/world/area_templates.hpp"
#include "dao/world/animation.hpp"
#include "dao/world/party_formation.hpp"
#include "dao/world/script_runner.hpp"

#include <cstdlib>
#include <cctype>
#include <deque>
#include <type_traits>

namespace dao::viewer {

/// Resolve a cut animation clip node name (e.g. ``c_dog.com_cavort__0``) to
/// its `.evt` animation-event resource (``c_dog.com_cavort.evt``).
inline std::string cut_clip_event_resource(std::string clip) {
  const auto suffix = clip.rfind("__");
  if (suffix != std::string::npos && suffix + 2 < clip.size() &&
      std::all_of(clip.begin() + static_cast<std::ptrdiff_t>(suffix + 2), clip.end(),
                  [](char character) {
                    return std::isdigit(static_cast<unsigned char>(character)) != 0;
                  })) {
    clip.resize(suffix);
  }
  if (clip.size() >= 4 && clip.compare(clip.size() - 4, 4, ".ani") == 0) {
    clip.resize(clip.size() - 4);
  }
  return clip + ".evt";
}

/// Nearest walkable nav-grid cell centre around `(x, y)`, searching outward by
/// Chebyshev cell radius. Used to snap an off-grid/edge follower onto the walk
/// graph before A* without changing the authoritative grid cells.
inline std::optional<std::array<double, 2>> nearest_walkable_nav_point(
    const dao::world::NavGrid& grid, double x, double y, int max_radius = 16) {
  if (grid.columns() <= 0 || grid.rows() <= 0 || grid.cell_size() <= 0.0) {
    return std::nullopt;
  }
  const auto& base = grid.base_position();
  const auto raw_column =
      static_cast<int>(std::floor((x - base[0]) / grid.cell_size()));
  const auto raw_row = static_cast<int>(std::floor((y - base[1]) / grid.cell_size()));
  const int column = std::clamp(raw_column, 0, grid.columns() - 1);
  const int row = std::clamp(raw_row, 0, grid.rows() - 1);
  for (int radius = 0; radius <= max_radius; ++radius) {
    for (int drow = -radius; drow <= radius; ++drow) {
      for (int dcolumn = -radius; dcolumn <= radius; ++dcolumn) {
        if (std::max(std::abs(drow), std::abs(dcolumn)) != radius) {
          continue;
        }
        const int candidate_column = column + dcolumn;
        const int candidate_row = row + drow;
        if (candidate_column < 0 || candidate_row < 0 ||
            candidate_column >= grid.columns() || candidate_row >= grid.rows()) {
          continue;
        }
        const auto center = grid.cell_center(candidate_column, candidate_row);
        if (grid.is_walkable(center[0], center[1])) {
          return center;
        }
      }
    }
  }
  return std::nullopt;
}

/// True when a horizontal ray from the follower capsule at chest height
/// `probe_distance` along `(direction_x, direction_y)` reaches its end without
/// hitting area/placeable collision.
inline bool follower_heading_clear(const dao::physics::World& world,
                                   const std::array<double, 3>& feet, double direction_x,
                                   double direction_y, double probe_distance) {
  constexpr std::array<double, 3> kHeights = {0.35, 0.9, 1.5};
  for (const double height : kHeights) {
    dao::physics::RaycastHit hit;
    const std::array<double, 3> origin{feet[0], feet[1], feet[2] + height};
    if (world.raycast(origin, {direction_x, direction_y, 0.0}, probe_distance, hit) &&
        hit.distance < probe_distance) {
      return false;
    }
  }
  return true;
}

template <typename Context>
void run_interactive_event_loop(Context& ctx) {
  struct FollowerNavState {
    std::unique_ptr<dao::physics::Character> character;
    std::vector<std::array<double, 2>> path;
    std::size_t next_waypoint = 1;
    std::array<double, 2> planned_goal{0.0, 0.0};
    bool has_planned_goal = false;
    double repath_timer = 0.0;
    double stuck_timer = 0.0;
    double blocked_cooldown = 0.0;
    std::array<double, 2> progress_anchor{0.0, 0.0};
    double progress_timer = 0.5;
    int formation_slot = -1;
  };
  std::map<const ActorBody*, FollowerNavState> follower_nav;
  FollowerNavState hero_follow_nav;
  std::vector<std::pair<std::string, std::string>> pending_script_conversations;
  constexpr double kFollowerObstacleMargin = 0.05;
  // Active-party selection (CCParty::SelectPartyMemberIndexMessage /
  // F1..F4 in keymap.gda): index 0 is the hero; higher indices are the
  // ordered active party members or, without --party, sorted followers.
  const auto sorted_follower_tags = [&]() {
    std::vector<std::string> tags;
    if (ctx.plot_state != nullptr) {
      for (const auto& follower : ctx.plot_state->followers) {
        tags.push_back(lower_text(follower));
      }
    }
    std::sort(tags.begin(), tags.end());
    return tags;
  };
  const auto party_member_count = [&]() -> int {
    if (!ctx.active_party.empty()) {
      return static_cast<int>(ctx.active_party.size());
    }
    return 1 + static_cast<int>(sorted_follower_tags().size());
  };
  const auto active_companion_tags = [&]() {
    std::vector<std::string> tags;
    if (!ctx.active_party.empty()) {
      for (std::size_t index = 1; index < ctx.active_party.size(); ++index) {
        tags.push_back(lower_text(ctx.active_party[index].first));
      }
    } else {
      tags = sorted_follower_tags();
    }
    return tags;
  };
  const auto member_tag = [&](int index) -> std::string {
    if (index <= 0) {
      return lower_text(ctx.player_template);
    }
    if (!ctx.active_party.empty()) {
      if (index < static_cast<int>(ctx.active_party.size())) {
        return lower_text(ctx.active_party[static_cast<std::size_t>(index)].first);
      }
      return {};
    }
    const auto tags = sorted_follower_tags();
    if (index - 1 < static_cast<int>(tags.size())) {
      return tags[static_cast<std::size_t>(index - 1)];
    }
    return {};
  };
  const auto member_utc = [&](int index) -> std::string {
    if (index <= 0 || ctx.active_party.empty() ||
        index >= static_cast<int>(ctx.active_party.size())) {
      return {};
    }
    std::string utc = lower_text(ctx.active_party[static_cast<std::size_t>(index)].second);
    if (utc.size() > 4 && utc.substr(utc.size() - 4) == ".utc") {
      utc.resize(utc.size() - 4);
    }
    return utc;
  };
  const auto find_member_index = [&](const std::string& spec) -> int {
    const std::string wanted = lower_text(spec);
    const std::string hero_tag = lower_text(ctx.player_template);
    if (wanted == "0" || wanted == "hero" || wanted == "player" || wanted == hero_tag) {
      return 0;
    }
    const int count = party_member_count();
    for (int member = 1; member < count; ++member) {
      if (member_tag(member) == wanted || member_utc(member) == wanted) {
        return member;
      }
    }
    return -1;
  };
  const auto release_controlled_follower = [&](const std::string& released_tag) {
    if (released_tag.empty()) {
      return;
    }
    for (auto& object : ctx.area.objects) {
      if (object.kind != "creature" || !object.tag.has_value() ||
          lower_text(*object.tag) != released_tag) {
        continue;
      }
      object.position = {ctx.player_x, ctx.player_y, ctx.player_z};
      const double half_yaw = 0.5 * ctx.player_yaw;
      object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
      for (auto& body : ctx.animated_actors) {
        if (body == nullptr || lower_text(body->source_tag) != released_tag) {
          continue;
        }
        const auto found = follower_nav.find(body.get());
        if (found != follower_nav.end()) {
          auto& nav = found->second;
          if (nav.character) {
            nav.character->set_position(object.position);
            for (int settle = 0; settle < 6; ++settle) {
              nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
            }
            object.position = nav.character->position();
          }
          nav.path.clear();
          nav.next_waypoint = 0;
          nav.repath_timer = 0.0;
          nav.has_planned_goal = false;
          nav.stuck_timer = 0.0;
        }
        body->follower_moving = false;
        body->follower_running = false;
        break;
      }
      break;
    }
  };
  const auto relocate_walk_body = [&]() {
    if (!ctx.walk_body || !ctx.walk_body->character) {
      return;
    }
    ctx.walk_body->character->set_position({ctx.player_x, ctx.player_y, ctx.player_z});
    for (int settle = 0; settle < 8; ++settle) {
      ctx.walk_body->character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
    }
    const auto settled = ctx.walk_body->character->position();
    ctx.player_x = settled[0];
    ctx.player_y = settled[1];
    ctx.player_z = settled[2];
  };
  const auto switch_controlled_member = [&](int member) -> bool {
    const int count = party_member_count();
    if (member < 0 || member >= count) {
      std::printf("control: no party member index %d (count=%d)\n", member, count);
      std::fflush(stdout);
      return false;
    }
    if (member == 0) {
      release_controlled_follower(ctx.controlled_tag);
      ctx.controlled_tag.clear();
      ctx.controlled_member = 0;
      ctx.player_x = ctx.hero_x;
      ctx.player_y = ctx.hero_y;
      ctx.player_z = ctx.hero_z;
      ctx.player_yaw = ctx.hero_yaw;
      ctx.player_moving = false;
      ctx.hero_moving = false;
      hero_follow_nav.character.reset();
      hero_follow_nav.path.clear();
      hero_follow_nav.next_waypoint = 0;
      hero_follow_nav.has_planned_goal = false;
      hero_follow_nav.repath_timer = 0.0;
      hero_follow_nav.stuck_timer = 0.0;
      relocate_walk_body();
      std::printf("control: member=0 tag=%s controlled pos=(%.2f,%.2f,%.2f) yaw=%.3f\n",
                  lower_text(ctx.player_template).c_str(), ctx.player_x, ctx.player_y, ctx.player_z,
                  ctx.player_yaw);
      std::fflush(stdout);
      return true;
    }
    const std::string wanted_tag = member_tag(member);
    const std::string wanted_utc = member_utc(member);
    dao::world::AreaObject* target = nullptr;
    for (auto& object : ctx.area.objects) {
      if (object.kind != "creature") {
        continue;
      }
      if (object.tag.has_value() && lower_text(*object.tag) == wanted_tag) {
        target = &object;
        break;
      }
      if (target == nullptr && !wanted_utc.empty() && object.template_resref.has_value() &&
          lower_text(*object.template_resref) == wanted_utc) {
        target = &object;
      }
    }
    if (target == nullptr) {
      std::printf("control: member %d '%s' not present in area\n", member, wanted_tag.c_str());
      std::fflush(stdout);
      return false;
    }
    const std::string target_tag =
        target->tag.has_value() ? lower_text(*target->tag) : wanted_tag;
    if (ctx.controlled_tag == target_tag) {
      std::printf("control: member=%d tag=%s already controlled\n", member,
                  target_tag.c_str());
      std::fflush(stdout);
      return true;
    }
    if (ctx.controlled_tag.empty()) {
      ctx.hero_x = ctx.player_x;
      ctx.hero_y = ctx.player_y;
      ctx.hero_z = ctx.player_z;
      ctx.hero_yaw = ctx.player_yaw;
      if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
        std::printf("follower hero released at (%.2f,%.2f,%.2f)\n", ctx.hero_x, ctx.hero_y,
                    ctx.hero_z);
        std::fflush(stdout);
      }
    } else {
      release_controlled_follower(ctx.controlled_tag);
    }
    if (ctx.plot_state != nullptr) {
      ctx.plot_state->followers.insert(target_tag);
    }
    if (ctx.script_state != nullptr) {
      ensure_default_follower_approval(*ctx.script_state, target_tag);
    }
    ctx.controlled_tag = target_tag;
    ctx.controlled_member = member;
    ctx.player_x = target->position[0];
    ctx.player_y = target->position[1];
    ctx.player_z = target->position[2];
    ctx.player_yaw = 2.0 * std::atan2(target->orientation[2], target->orientation[3]);
    ctx.player_moving = false;
    ctx.hero_moving = false;
    relocate_walk_body();
    for (auto& body : ctx.animated_actors) {
      if (body == nullptr || lower_text(body->source_tag) != target_tag) {
        continue;
      }
      const auto found = follower_nav.find(body.get());
      if (found != follower_nav.end() && found->second.character) {
        found->second.character->set_position(target->position);
        for (int settle = 0; settle < 6; ++settle) {
          found->second.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
        }
        target->position = found->second.character->position();
        found->second.path.clear();
        found->second.next_waypoint = 0;
        found->second.has_planned_goal = false;
      }
      body->follower_moving = false;
      body->follower_running = false;
      break;
    }
    std::printf("control: member=%d tag=%s controlled pos=(%.2f,%.2f,%.2f) yaw=%.3f\n",
                member, target_tag.c_str(), ctx.player_x, ctx.player_y, ctx.player_z,
                ctx.player_yaw);
    std::fflush(stdout);
    return true;
  };
  if (!ctx.controlled_start.empty()) {
    int member = -1;
    const std::string& start = ctx.controlled_start;
    if (std::all_of(start.begin(), start.end(),
                    [](unsigned char c) { return std::isdigit(c) != 0; })) {
      member = std::stoi(start);
    } else {
      member = find_member_index(start);
    }
    if (member >= 0) {
      switch_controlled_member(member);
    } else {
      std::printf("control: unknown starting member '%s'\n", start.c_str());
      std::fflush(stdout);
    }
  }
  // Combat contact slice: group hostility from the runtime GameState classifies
  // hostile area creatures; right-click / --attack issues an attack order.
  // Damage is the provisional 1-point contact value until the engine's
  // weapon/defense formulas replace it.
  std::map<std::string, int> template_group_cache;
  const auto template_group_id = [&](std::string resref) -> int {
    const auto lower = lower_text(resref);
    std::string base = lower;
    if (base.size() > 4 && base.substr(base.size() - 4) == ".utc") {
      base.resize(base.size() - 4);
    }
    if (base.empty()) {
      return -1;
    }
    if (const auto found = template_group_cache.find(base); found != template_group_cache.end()) {
      return found->second;
    }
    int group = -1;
    try {
      const auto resolution = ctx.manager.resolve(base + ".utc");
      if (!resolution.missing() && resolution.winner.has_value()) {
        const std::string resource = resolution.winner->name;
        const auto payload = ctx.manager.read_resolution(resolution);
        const auto area_template =
            dao::world::read_area_template_bytes(payload, resource, resource);
        if (area_template.group_id.has_value()) {
          group = *area_template.group_id;
        }
      }
    } catch (const std::exception&) {
    }
    template_group_cache.emplace(base, group);
    return group;
  };
  const auto area_object_group = [&](const dao::world::AreaObject& object) -> int {
    if (object.group.has_value()) {
      return static_cast<int>(*object.group);
    }
    if (object.template_resref.has_value()) {
      return template_group_id(*object.template_resref);
    }
    return -1;
  };
  const auto controlled_group_id = [&]() -> int {
    if (ctx.controlled_tag.empty()) {
      return template_group_id(ctx.player_template);
    }
    for (const auto& object : ctx.area.objects) {
      if (object.kind == "creature" && object.tag.has_value() &&
          lower_text(*object.tag) == ctx.controlled_tag) {
        return area_object_group(object);
      }
    }
    return -1;
  };
  const auto controlled_name = [&]() -> std::string {
    return ctx.controlled_tag.empty() ? lower_text(ctx.player_template) : ctx.controlled_tag;
  };
  const auto is_hostile_object = [&](const dao::world::AreaObject& object) -> bool {
    if (object.kind != "creature" || ctx.script_state == nullptr) {
      return false;
    }
    if (!object.active.value_or(true)) {
      return false;
    }
    const int target_group = area_object_group(object);
    const int party_group = controlled_group_id();
    if (target_group < 0 || party_group < 0) {
      return false;
    }
    if (object.max_health.has_value() && object.max_health.value_or(0) > 0 &&
        object.health.value_or(0) <= 0) {
      return false;
    }
    return ctx.script_state->group_hostile(party_group, target_group);
  };
  std::string combat_target_tag;
  // Cut-scene animation `.evt` sound events (event id 20): per clip/actor/track
  // playback cursors plus the triggered-event set, cached decoded events.
  std::map<std::tuple<std::size_t, int, std::string>, double> cut_anim_prev_clip_time;
  std::set<std::tuple<std::size_t, int, std::string, int>> cut_anim_triggered_sounds;
  std::map<std::string, std::vector<std::pair<double, std::string>>> cut_anim_sound_cache;
  std::string cut_anim_last_cut;
  /// Retained combat target id (`CCCombatData::attackTargetId`): movement
  /// cancels the attack order/swing but keeps facing/strafe lock on the
  /// current target for a few seconds of circling.
  std::string target_lock_tag;
  double target_lock_remaining = 0.0;
  constexpr double kTargetLockSeconds = 3.0;
  constexpr double kAttackCancelBlendSeconds = 0.28;
  /// Controlled attack clip/target currently being swung (for movement
  /// cancellation and pending-impact cleanup).
  const dao::world::Animation* controlled_swing_clip = nullptr;
  ActorBody* controlled_swing_actor = nullptr;
  std::string controlled_swing_target;
  /// Retaliation (auto-attack when the controlled character is hit): hostile
  /// tags that damaged the controlled character recently, the current auto
  /// target, and whether an explicit movement command suppressed auto-attack
  /// until the next hit. Matches the original controlled-character
  /// auto-defense when no attack order was clicked.
  std::map<std::string, double> recent_hostile_attackers;
  std::string auto_retaliate_target;
  bool auto_retaliate_suppressed = false;
  constexpr double kAutoRetaliateWindow = 5.0;
  double controlled_health = 100.0;
  constexpr double controlled_max_health = 100.0;
  double controlled_attack_cooldown = 0.0;
  std::map<std::string, double> hostile_attack_cooldowns;
  std::map<std::string, double> follower_attack_cooldowns;
  bool combat_stance_announced = false;
  bool combat_defeat_logged = false;
  struct HostileChaseState {
    std::vector<std::array<double, 2>> path;
    std::size_t next_waypoint = 0;
    std::array<double, 2> planned_goal{0.0, 0.0};
    bool has_planned_goal = false;
    double repath_timer = 0.0;
    bool aggro_logged = false;
    double stuck_timer = 0.0;
    bool direct_fallback = false;
  };
  std::map<std::string, HostileChaseState> hostile_chase;
  struct PendingAttack {
    double delay = 0.0;
    std::string attacker;
    std::string target_tag;
    int damage = 1;
    bool target_is_controlled = false;
  };
  std::vector<PendingAttack> pending_attacks;
  /// Gameplay weapon draw/sheath animation progress per equipment owner
  /// (player body or an area ActorBody). phase: 0 sheathed, 1 drawing,
  /// 2 drawn, 3 sheathing.
  struct WeaponDrawState {
    int phase = 0;
    bool main_drawn = false;
    bool off_drawn = false;
  };
  std::map<const void*, WeaponDrawState> weapon_draw_states;

  // Combat animation sets are loaded once per distinct tree pair from the
  // appearance/weapon `.anb` blend trees (OW/WS/TW/DW, Bow/Staff, c_RODENTa_cbt),
  // with the exploration tree supplying die/dieloop when the combat tree lacks
  // them. Clip pointers live in the caller's idle_cache (std::map: stable).
  std::map<std::string, CombatAnimSet> combat_anim_sets;
  std::map<const void*, std::size_t> attack_variant_cursor;
  const auto combat_set_for = [&](const std::string& tree, const std::string& die_tree,
                                  const std::string& movement_tree,
                                  const std::string& overlay_tree) -> const CombatAnimSet* {
    if (tree.empty()) {
      return nullptr;
    }
    const std::string key = lower_text(tree) + "|" + lower_text(die_tree) + "|" +
                            lower_text(movement_tree) + "|" + lower_text(overlay_tree);
    auto found = combat_anim_sets.find(key);
    if (found == combat_anim_sets.end()) {
      found = combat_anim_sets
                  .emplace(key, load_combat_anim_set(ctx.manager, ctx.idle_cache, tree, die_tree,
                                                     movement_tree, overlay_tree))
                  .first;
      if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
        const auto& set = found->second;
        std::printf("combat anim set tree=%s fallback=%s move=%s overlay=%s attacks=%zu die=%d "
                    "ready=%d walk=%d run=%d hit=%d\n",
                    tree.c_str(), die_tree.c_str(), movement_tree.c_str(), overlay_tree.c_str(),
                    set.attacks.size(), set.die != nullptr ? 1 : 0,
                    set.ready != nullptr ? 1 : 0, set.walk != nullptr ? 1 : 0,
                    set.run != nullptr ? 1 : 0, set.hit != nullptr ? 1 : 0);
        std::fflush(stdout);
      }
    }
    return &found->second;
  };
  const auto find_actor_body = [&](const std::string& tag) -> ActorBody* {
    const std::string wanted = lower_text(tag);
    for (auto& body : ctx.animated_actors) {
      if (body != nullptr && !body->equip_weapon_model && !body->source_tag.empty() &&
          lower_text(body->source_tag) == wanted) {
        return body.get();
      }
    }
    return nullptr;
  };
  // Returns an area-space (Z-up) AABB for hover picking; the hover ray is
  // converted from render space to area space before intersecting it.
  const auto creature_pick_bounds = [&](const dao::world::AreaObject& creature,
                                        std::array<double, 3>& minimum,
                                        std::array<double, 3>& maximum) -> bool {
    double fallback_height = 1.8;
    if (creature.tag.has_value()) {
      if (ActorBody* body = find_actor_body(lower_text(*creature.tag)); body != nullptr) {
        if (!body->actor_active || !body->cut_actor_visible || body->dead) {
          return false;
        }
        if (body->height > 0.0) {
          fallback_height = body->height;
        }
        if (!body->geometry.actor_bounds.empty()) {
          const auto& box = body->geometry.actor_bounds.back();
          if (box[0] <= box[3] && box[1] <= box[4] && box[2] <= box[5]) {
            minimum = {std::numeric_limits<double>::max(),
                       std::numeric_limits<double>::max(),
                       std::numeric_limits<double>::max()};
            maximum = {std::numeric_limits<double>::lowest(),
                       std::numeric_limits<double>::lowest(),
                       std::numeric_limits<double>::lowest()};
            for (const float x : {box[0], box[3]}) {
              for (const float y : {box[1], box[4]}) {
                for (const float z : {box[2], box[5]}) {
                  const double wx = body->world.m[0] * x + body->world.m[4] * y +
                                    body->world.m[8] * z + body->world.m[12];
                  const double wy = body->world.m[1] * x + body->world.m[5] * y +
                                    body->world.m[9] * z + body->world.m[13];
                  const double wz = body->world.m[2] * x + body->world.m[6] * y +
                                    body->world.m[10] * z + body->world.m[14];
                  // Render (x, y, z) = area (x, z, -y); invert to area.
                  const double ax = wx;
                  const double ay = -wz;
                  const double az = wy;
                  minimum[0] = std::min(minimum[0], ax);
                  minimum[1] = std::min(minimum[1], ay);
                  minimum[2] = std::min(minimum[2], az);
                  maximum[0] = std::max(maximum[0], ax);
                  maximum[1] = std::max(maximum[1], ay);
                  maximum[2] = std::max(maximum[2], az);
                }
              }
            }
            return true;
          }
        }
      }
    }
    const auto& pos = creature.position;
    constexpr double half = 0.35;
    minimum = {pos[0] - half, pos[1] - half, pos[2] - 0.05};
    maximum = {pos[0] + half, pos[1] + half, pos[2] + std::max(0.25, fallback_height)};
    return true;
  };
  const auto arm_combat_stance = [&](ActorBody& body) {
    if (body.stance_prepared) {
      return;
    }
    body.stance_prepared = true;
    const CombatAnimSet* set =
        combat_set_for(body.combat_tree, body.die_tree, body.movement_tree, body.overlay_tree);
    if (set == nullptr) {
      return;
    }
    body.stance_idle_clip = set->ready;
    body.stance_walk_clip = set->walk;
    body.stance_run_clip = set->run;
  };
  const auto set_actor_combat_stance = [&](ActorBody& body, bool active) {
    if (active) {
      arm_combat_stance(body);
    }
    body.set_combat_stance(active);
  };
  const auto trigger_hit_reaction = [&](const std::string& tag) {
    const std::string wanted = lower_text(tag);
    const std::string hero = lower_text(ctx.player_template);
    if (wanted.empty() || wanted == hero || wanted == "player") {
      if (ctx.player_body.active && !ctx.player_body.action_playing() &&
          ctx.player_body.hit_clip.has_value()) {
        ctx.player_body.play_action_clip(&*ctx.player_body.hit_clip, 1.0, false, false, true);
        if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
          std::printf("combat: %s hit reaction clip %s len=%.2f\n", controlled_name().c_str(),
                      ctx.player_body.hit_clip->name.c_str(),
                      ctx.player_body.hit_clip->length);
          std::fflush(stdout);
        }
      }
      return;
    }
    ActorBody* body = find_actor_body(wanted);
    if (body == nullptr || body->dead || body->action_playing()) {
      return;
    }
    const CombatAnimSet* set =
        combat_set_for(body->combat_tree, body->die_tree, body->movement_tree, body->overlay_tree);
    if (set == nullptr || set->hit == nullptr) {
      return;
    }
    body->play_action_clip(set->hit, 1.0, false, false, true);
    if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
      std::printf("combat: %s hit reaction clip %s len=%.2f\n", wanted.c_str(),
                  set->hit->name.c_str(), set->hit->length);
      std::fflush(stdout);
    }
  };
  struct AttackAnimResult {
    double clip_length = 0.0;
    double impact_time = 0.0;
    bool started = false;
    const dao::world::Animation* clip = nullptr;
  };
  const auto trigger_attack_animation = [&](const std::string& attacker_tag) -> AttackAnimResult {
    AttackAnimResult result;
    const std::string wanted = lower_text(attacker_tag);
    const std::string hero = lower_text(ctx.player_template);
    if (wanted.empty() || wanted == hero || wanted == "player") {
      const CombatAnimSet* set =
          combat_set_for(ctx.player_body.combat_tree, ctx.player_body.die_tree, {},
                         ctx.player_body.overlay_tree);
      if (set == nullptr || set->attacks.empty()) {
        return result;
      }
      std::size_t& cursor = attack_variant_cursor[&ctx.player_body];
      const std::size_t index = cursor % set->attacks.size();
      const auto* clip = set->attacks[index];
      const double impact =
          index < set->attack_impacts.size() ? set->attack_impacts[index] : -1.0;
      result.clip_length = clip->length;
      result.impact_time = impact >= 0.0 ? impact : 0.0;
      result.started = true;
      result.clip = clip;
      ++cursor;
      ctx.player_body.play_action_clip(clip, 1.0, false);
      std::printf("combat: %s attack clip %s len=%.2f impact=%.2f\n", controlled_name().c_str(),
                  clip->name.c_str(), clip->length, result.impact_time);
      std::fflush(stdout);
      return result;
    }
    ActorBody* body = find_actor_body(wanted);
    if (body == nullptr) {
      return result;
    }
    const CombatAnimSet* set =
        combat_set_for(body->combat_tree, body->die_tree, body->movement_tree, body->overlay_tree);
    if (set == nullptr || set->attacks.empty()) {
      return result;
    }
    std::size_t& cursor = attack_variant_cursor[body];
    const std::size_t index = cursor % set->attacks.size();
    const auto* clip = set->attacks[index];
    const double impact = index < set->attack_impacts.size() ? set->attack_impacts[index] : -1.0;
    result.clip_length = clip->length;
    result.impact_time = impact >= 0.0 ? impact : 0.0;
    result.started = true;
    result.clip = clip;
    ++cursor;
    body->play_action_clip(clip, 1.0, false, false);
    std::printf("combat: %s attack clip %s len=%.2f impact=%.2f\n", wanted.c_str(),
                clip->name.c_str(), clip->length, result.impact_time);
    std::fflush(stdout);
    return result;
  };
  const auto trigger_death_animation = [&](const std::string& dead_tag) -> bool {
    ActorBody* body = find_actor_body(dead_tag);
    if (body == nullptr) {
      return false;
    }
    const CombatAnimSet* set =
        combat_set_for(body->combat_tree, body->die_tree, body->movement_tree, body->overlay_tree);
    if (set == nullptr || set->die == nullptr) {
      return false;
    }
    body->play_action_clip(set->die, 1.0, false, true);
    std::printf("combat: %s death clip %s len=%.2f\n", lower_text(dead_tag).c_str(),
                set->die->name.c_str(), set->die->length);
    std::fflush(stdout);
    return true;
  };
  struct ServantMove {
    std::string tag;
    std::array<double, 2> target{0.0, 0.0};
    std::vector<std::array<double, 2>> path;
    std::size_t next_waypoint = 0;
    bool logged = false;
  };
  std::vector<ServantMove> servant_moves;
  std::map<std::string, std::deque<dao::content::ScriptCommand>> command_queues;
  std::map<std::string, double> command_wait_remaining;
  std::map<std::string, std::string> event_script_cache;
  std::map<std::string, int> ambient_applied_pattern;
  const auto issue_attack_order = [&](const dao::world::AreaObject& target) -> bool {
    if (!target.tag.has_value() || target.kind != "creature") {
      return false;
    }
    const std::string target_tag = lower_text(*target.tag);
    if (!is_hostile_object(target)) {
      std::printf("combat: %s is not hostile to %s\n", target_tag.c_str(),
                  controlled_name().c_str());
      std::fflush(stdout);
      return false;
    }
    combat_target_tag = target_tag;
    target_lock_tag.clear();
    target_lock_remaining = 0.0;
    const double distance =
        std::hypot(target.position[0] - ctx.player_x, target.position[1] - ctx.player_y);
    std::printf("combat: attack order %s -> %s distance=%.2f\n", controlled_name().c_str(),
                target_tag.c_str(), distance);
    std::fflush(stdout);
    return true;
  };
  if (!ctx.attack_target.empty()) {
    const std::string wanted = lower_text(ctx.attack_target);
    bool found = false;
    for (const auto& object : ctx.area.objects) {
      if (object.kind == "creature" && object.tag.has_value() &&
          lower_text(*object.tag) == wanted) {
        issue_attack_order(object);
        found = true;
        break;
      }
    }
    if (!found) {
      std::printf("combat: attack target '%s' not present in area\n", ctx.attack_target.c_str());
      std::fflush(stdout);
    }
  }

  // ---- Main HUD (party portraits, top menu bar, minimap) -------------------
  // The real HUD is a baked-art overlay drawn directly through the backend;
  // world-space hover picking/click-to-attack is suppressed while the pointer
  // is over one of its widgets.  Clicks on implemented menu buttons open the
  // existing Journal/Pause screens (the other screens are not built yet).
  const auto hud_main_visible = [&]() -> bool {
    if (ctx.no_hud || !ctx.main_hud_renderer.ready()) {
      return false;
    }
    if (std::getenv("DAO_HUD_FORCE") != nullptr) {
      // QA hook: draw the main HUD despite the dialogue/fly visibility flags
      // in the walk branch so headless screenshots can verify its layout.
      return true;
    }
    if (ctx.game_menu.active() && ctx.game_menu.screen != dao::ui::GameMenuScreen::Saving &&
        ctx.game_menu.screen != dao::ui::GameMenuScreen::Inventory) {
      return false;
    }
    if (ctx.dialogue.active() || ctx.dialogue_cut_active || ctx.dialogue_camera_active) {
      return false;
    }
    if (ctx.cut_playback || ctx.script_cut_playback) {
      return false;
    }
    if (ctx.fly_mode || ctx.noclip) {
      return false;
    }
    return true;
  };
  const auto hud_pixel_from_window = [&](int wx, int wy, double& px, double& py) -> bool {
    int window_width = ctx.width;
    int window_height = ctx.height;
    if (ctx.window != nullptr) {
      SDL_GetWindowSize(ctx.window, &window_width, &window_height);
    }
    if (window_width <= 0 || window_height <= 0) {
      return false;
    }
    px = static_cast<double>(wx) * ctx.width / window_width;
    py = static_cast<double>(wy) * ctx.height / window_height;
    return true;
  };
  const auto sync_main_hud = [&]() {
    auto& hud = ctx.main_hud_state;
    hud.party_count = std::clamp(party_member_count(), 0, dao::ui::kHudPartyMax);
    hud.controlled = std::clamp(ctx.controlled_member, 0,
                                std::max(0, hud.party_count - 1));
    for (int index = 0; index < hud.party_count; ++index) {
      auto& member = hud.party[static_cast<std::size_t>(index)];
      std::string tag = lower_text(member_tag(index));
      if (tag.empty() && index == 0) {
        tag = lower_text(ctx.player_template);
      }
      const std::string key = tag.empty() ? "member" + std::to_string(index) : tag;
      if (member.key != key) {
        member.key = key;
        member.portrait_key.clear();
        member.portrait_ready = false;
        member.portrait.rgba.clear();
        member.portrait.width = 0;
        member.portrait.height = 0;
        std::string display;
        if (index == 0) {
          display = ctx.current_character_name.empty() ? std::string("Player")
                                                       : ctx.current_character_name;
        } else {
          const std::string utc = member_utc(index);
          if (!utc.empty()) {
            const TalkTexts& texts = ctx.load_texts();
            display = resolve_template_display_name(ctx.manager, texts, utc,
                                                    ctx.dialogue_name_cache);
          }
          if (display.empty()) {
            display = tag;
          }
        }
        member.name = std::move(display);
      }
      if (member.portrait_key != key) {
        member.portrait_key = key;
        std::vector<std::uint8_t> portrait;
        bool rendered = false;
        if (index == 0) {
          if (ctx.player_body.active) {
            HeadPortraitOptions portrait_options;
            portrait_options.pitch = ctx.hero_portrait.pitch;
            portrait_options.yaw = ctx.hero_portrait.yaw;
            portrait_options.distance = ctx.hero_portrait.distance;
            portrait_options.horizontal = ctx.hero_portrait.horizontal;
            portrait_options.vertical = ctx.hero_portrait.vertical;
            const int background = static_cast<int>(std::lround(ctx.hero_portrait.background));
            if (background != 1) {
              portrait_options.background_enabled = true;
              const auto colour = portrait_background_color(background);
              portrait_options.background_rgb[0] = colour[0];
              portrait_options.background_rgb[1] = colour[1];
              portrait_options.background_rgb[2] = colour[2];
            }
            rendered = render_head_portrait(ctx.player_body.live, ctx.player_body.items, 72,
                                            portrait, portrait_options);
          }
        } else {
          for (auto& body : ctx.animated_actors) {
            if (body == nullptr || lower_text(body->source_tag) != key) {
              continue;
            }
            rendered = render_head_portrait(body->live, body->items, 72, portrait);
            break;
          }
        }
        if (rendered && portrait.size() == 72U * 72U * 4U) {
          member.portrait.width = 72;
          member.portrait.height = 72;
          member.portrait.rgba = std::move(portrait);
          member.portrait.mipmaps = false;
          ++member.portrait.revision;
          member.portrait_ready = true;
        } else if (const auto* placeholder = ctx.main_hud_renderer.placeholder_portrait();
                   placeholder != nullptr) {
          member.portrait = *placeholder;
          ++member.portrait.revision;
          member.portrait_ready = true;
        } else {
          member.portrait.width = 0;
          member.portrait.height = 0;
          member.portrait.rgba.clear();
          member.portrait_ready = false;
        }
        if (const char* debug = std::getenv("DAO_HUD_DEBUG");
            debug != nullptr && member.portrait_ready) {
          std::printf("hud: portrait %s %s (%dx%d)\n", key.c_str(),
                      rendered ? "head-snapshot" : "placeholder", member.portrait.width,
                      member.portrait.height);
          std::fflush(stdout);
        }
      }
      member.uses_mana = index == 0 && lower_text(ctx.hero_class) == "mage";
      int max_health = 100;
      int health = 100;
      if (index == ctx.controlled_member) {
        max_health = std::max(1, static_cast<int>(std::lround(controlled_max_health)));
        health = std::clamp(static_cast<int>(std::lround(controlled_health)), 0, max_health);
      } else {
        for (const auto& object : ctx.area.objects) {
          if (object.kind != "creature" || !object.tag.has_value() ||
              lower_text(*object.tag) != key) {
            continue;
          }
          if (object.max_health.has_value() && *object.max_health > 0) {
            max_health = *object.max_health;
            health = object.health.value_or(max_health);
          }
          break;
        }
      }
      member.max_health = std::max(1, max_health);
      member.health = std::clamp(health, 0, member.max_health);
      member.max_resource = 100;
      member.resource = 100;
      member.alive = member.health > 0;
    }
    hud.player_x = ctx.player_x;
    hud.player_y = ctx.player_y;
    hud.player_yaw = ctx.player_yaw;
  };
  const auto update_hud_hover = [&]() {
    auto& hud = ctx.main_hud_state;
    if (!hud.notice.empty() && ctx.ui_time_seconds >= hud.notice_until) {
      hud.notice.clear();
      hud.notice_until = 0.0;
    }
    int portrait = -1;
    int nav = -1;
    int mode = -1;
    int minimap_button = -1;
    const bool visible = hud_main_visible() && !ctx.mouse_look && ctx.hover_mouse_valid;
    if (visible) {
      const double scale_x = static_cast<double>(ctx.width) /
                             static_cast<double>(std::max(1, ctx.render_width));
      const double scale_y = static_cast<double>(ctx.height) /
                             static_cast<double>(std::max(1, ctx.render_height));
      const double mx = static_cast<double>(ctx.hover_mouse_x) * scale_x;
      const double my = static_cast<double>(ctx.hover_mouse_y) * scale_y;
      portrait = dao::ui::hud_portrait_at(hud.party_count, ctx.width, ctx.height, mx, my);
      if (portrait < 0) {
        nav = dao::ui::hud_nav_button_at(ctx.width, ctx.height, mx, my);
      }
      if (portrait < 0 && nav < 0) {
        mode = dao::ui::hud_party_mode_at(hud.party_count, ctx.width, ctx.height, mx, my);
      }
      if (portrait < 0 && nav < 0 && mode < 0 &&
          dao::ui::hud_minimap_button_at(ctx.width, ctx.height, mx, my)) {
        minimap_button = 0;
      }
    }
    if (hud.hover_nav != nav) {
      hud.hover_nav = nav;
      if (nav >= 0 && nav < dao::ui::kHudNavCount) {
        hud.nav_hover_start[static_cast<std::size_t>(nav)] = ctx.ui_time_seconds;
      }
    }
    hud.hover_portrait = portrait;
    hud.hover_party_mode = mode;
    hud.hover_minimap_button = minimap_button;
    if (hud.pressed_nav >= 0 && hud.pressed_nav != nav) {
      hud.pressed_nav = -1;
    }
    if (hud.pressed_party_mode >= 0 && hud.pressed_party_mode != mode) {
      hud.pressed_party_mode = -1;
    }
    if (hud.minimap_button_pressed && minimap_button < 0) {
      hud.minimap_button_pressed = false;
    }
  };
  const auto hud_pointer_over_main = [&]() -> bool {
    const auto& hud = ctx.main_hud_state;
    return hud.hover_portrait >= 0 || hud.hover_nav >= 0 || hud.hover_party_mode >= 0 ||
           hud.hover_minimap_button >= 0;
  };
  // Builds the inventory screen model from the live character and opens the
  // Inventory book screen (HUD Library button).  The paper-doll snapshot is
  // rendered once here from the current idle pose.
  const auto open_inventory = [&]() {
    dao::viewer::InventoryMenuModelInput input;
    input.manager = &ctx.manager;
    input.texts = &ctx.load_texts();
    input.player_template = ctx.player_template;
    input.player_name = ctx.current_character_name.empty() ? std::string("Player")
                                                           : ctx.current_character_name;
    input.hero_class = ctx.hero_class;
    input.money = ctx.loaded_save.has_value() ? std::max(0, ctx.loaded_save->money) : 0;
    input.health = static_cast<int>(std::lround(controlled_health));
    input.max_health = std::max(1, static_cast<int>(std::lround(controlled_max_health)));
    input.resource = 100;
    input.max_resource = 100;
    if (ctx.player_body.active &&
        ctx.player_body.live.size() == ctx.player_body.items.size() &&
        !ctx.player_body.live.empty()) {
      // Paper-doll parts: the body itself plus equipped weapon meshes riding
      // the sheathed back/hip socket of the player's skeleton (the retail
      // screen shows the sword hilt above the shoulder).
      std::vector<dao::viewer::PaperdollPart> parts;
      dao::viewer::PaperdollPart body_part;
      body_part.meshes = &ctx.player_body.live;
      body_part.items = &ctx.player_body.items;
      if (!ctx.player_body.palette.empty()) {
        body_part.palette = &ctx.player_body.palette;
      }
      parts.push_back(body_part);
      for (const auto& actor : ctx.animated_actors) {
        if (actor == nullptr || !actor->equip_weapon_model ||
            !actor->equip_weapon_owner_player || !actor->active || actor->live.empty() ||
            actor->live.size() != actor->items.size()) {
          continue;
        }
        const std::string& socket = actor->equip_weapon_sheathed_node.empty()
                                        ? actor->equip_weapon_node
                                        : actor->equip_weapon_sheathed_node;
        const dao::render::Mat4* node = ctx.player_body.node_world(socket);
        if (node == nullptr) {
          continue;
        }
        dao::viewer::PaperdollPart weapon;
        weapon.meshes = &actor->live;
        weapon.items = &actor->items;
        if (!actor->palette.empty()) {
          weapon.palette = &actor->palette;
        }
        weapon.model = *node;
        parts.push_back(weapon);
      }
      std::vector<std::uint8_t> paperdoll;
      if (render_paperdoll(parts, 540, 918, paperdoll)) {
        input.paperdoll_rgba = std::move(paperdoll);
        input.paperdoll_width = 540;
        input.paperdoll_height = 918;
      }
    }
    // Companions after the hero: character selector order (active party or
    // sorted followers, same as the HUD).  Their UTC templates supply the
    // equipment slots and carried items; the live follower body (plus any
    // equipped weapon riding its skeleton socket) supplies the paper-doll.
    const int party_count = std::clamp(party_member_count(), 0, dao::ui::kHudPartyMax);
    for (int index = 1; index < party_count; ++index) {
      const auto& member = ctx.main_hud_state.party[static_cast<std::size_t>(index)];
      dao::viewer::InventoryCharacterInput companion;
      companion.template_resref = member_utc(index);
      const std::string tag = lower_text(member.key);
      // Without an explicit --party list, followers only carry a tag; recover
      // their UTC template from the area creature row with the same tag.
      if (companion.template_resref.empty()) {
        for (const auto& object : ctx.area.objects) {
          if (object.kind == "creature" && object.tag.has_value() &&
              lower_text(*object.tag) == tag && object.template_resref.has_value()) {
            companion.template_resref = lower_text(*object.template_resref);
            break;
          }
        }
      }
      companion.name = member.name;
      if ((companion.name.empty() || lower_text(companion.name) == tag) &&
          !companion.template_resref.empty()) {
        const std::string display = resolve_template_display_name(
            ctx.manager, ctx.load_texts(), companion.template_resref, ctx.dialogue_name_cache);
        if (!display.empty()) {
          companion.name = display;
        }
      }
      if (companion.name.empty()) {
        companion.name = companion.template_resref.empty() ? tag : companion.template_resref;
      }
      companion.health = member.health;
      companion.max_health = member.max_health;
      companion.resource = member.resource;
      companion.max_resource = member.max_resource;
      if (ctx.script_state != nullptr) {
        ensure_default_follower_approval(*ctx.script_state, tag,
                                         companion.template_resref);
        if (const auto found = ctx.script_state->follower_approval.find(tag);
            found != ctx.script_state->follower_approval.end()) {
          companion.approval_enabled = true;
          companion.approval_rating = found->second;
          if (const auto desc = ctx.script_state->follower_approval_description.find(tag);
              desc != ctx.script_state->follower_approval_description.end()) {
            companion.approval_description_strref = desc->second;
          }
          if (const auto desc_text =
                  ctx.script_state->follower_approval_description_text.find(tag);
              desc_text != ctx.script_state->follower_approval_description_text.end()) {
            companion.approval_description = desc_text->second;
          }
        }
      }
      for (auto& actor_ptr : ctx.animated_actors) {
        ActorBody* body = actor_ptr.get();
        if (body == nullptr || body->equip_weapon_model || body->source_tag.empty() ||
            lower_text(body->source_tag) != tag || body->live.empty() ||
            body->live.size() != body->items.size()) {
          continue;
        }
        std::vector<dao::viewer::PaperdollPart> parts;
        dao::viewer::PaperdollPart body_part;
        body_part.meshes = &body->live;
        body_part.items = &body->items;
        if (!body->palette.empty()) {
          body_part.palette = &body->palette;
        }
        parts.push_back(body_part);
        for (auto& weapon_ptr : ctx.animated_actors) {
          ActorBody* weapon = weapon_ptr.get();
          if (weapon == nullptr || !weapon->equip_weapon_model ||
              weapon->equip_owner_body != body || weapon->live.empty() ||
              weapon->live.size() != weapon->items.size()) {
            continue;
          }
          const std::string& socket = weapon->equip_weapon_sheathed_node.empty()
                                          ? weapon->equip_weapon_node
                                          : weapon->equip_weapon_sheathed_node;
          const dao::render::Mat4* node = body->cut_node_world(socket);
          if (node == nullptr) {
            continue;
          }
          dao::viewer::PaperdollPart weapon_part;
          weapon_part.meshes = &weapon->live;
          weapon_part.items = &weapon->items;
          if (!weapon->palette.empty()) {
            weapon_part.palette = &weapon->palette;
          }
          weapon_part.model = *node;
          parts.push_back(weapon_part);
        }
        std::vector<std::uint8_t> doll;
        if (render_paperdoll(parts, 540, 918, doll)) {
          companion.paperdoll_rgba = std::move(doll);
          companion.paperdoll_width = 540;
          companion.paperdoll_height = 918;
        }
        break;
      }
      input.companions.push_back(std::move(companion));
    }
    build_inventory_menu_state(ctx.inventory_menu_state, input);
    ctx.inventory_menu_state.time_seconds = ctx.ui_time_seconds;
    ctx.game_menu.open_inventory();
    std::printf("inventory: opened character='%s' items=%zu characters=%zu\n",
                ctx.inventory_menu_state.characters.empty()
                    ? ""
                    : ctx.inventory_menu_state.characters.front().name.c_str(),
                ctx.inventory_menu_state.items.size(),
                ctx.inventory_menu_state.characters.size());
    std::fflush(stdout);
  };
  // Per-frame menu backdrop state: the inventory book blurs the live scene
  // behind its sharp HUD/overlay pass (retail behaviour).
  const auto sync_menu_backdrop = [&]() {
    const bool inventory_open =
        ctx.game_menu.active() && ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory;
    const float scale =
        static_cast<float>(ctx.render_height > 0 ? ctx.render_height : ctx.height) / 1080.0F;
    ctx.backend.set_menu_backdrop_blur(inventory_open ? 16.0F * scale : 0.0F);
  };
  const auto activate_hud_nav = [&](int index) {
    auto& hud = ctx.main_hud_state;
    const std::string label = index >= 0 && index < dao::ui::kHudNavCount
                                  ? hud.nav_labels[static_cast<std::size_t>(index)]
                                  : std::string();
    if (index == dao::ui::kHudNavJournal) {
      ctx.mouse_look = false;
      SDL_SetRelativeMouseMode(SDL_FALSE);
      ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
      ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up =
          ctx.tilt_down = false;
      ctx.journal_ops.dog_name =
          ctx.script_state != nullptr ? ctx.script_state->dog_name : std::string();
      journal_open(ctx.journal_ops);
      ctx.game_menu.open_journal();
      ctx.reset_menu_input();
      ctx.ui_dirty = true;
      std::printf("hud: Journal opened\n");
      std::fflush(stdout);
    } else if (index == dao::ui::kHudNavInventory) {
      ctx.mouse_look = false;
      SDL_SetRelativeMouseMode(SDL_FALSE);
      ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
      ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up =
          ctx.tilt_down = false;
      open_inventory();
      ctx.reset_menu_input();
      ctx.ui_dirty = true;
    } else if (index == dao::ui::kHudNavEscape) {
      ctx.mouse_look = false;
      SDL_SetRelativeMouseMode(SDL_FALSE);
      ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
      ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up =
          ctx.tilt_down = false;
      ctx.game_menu.open_pause();
      ctx.reset_menu_input();
      ctx.ui_dirty = true;
      std::printf("hud: Main Menu opened\n");
      std::fflush(stdout);
    } else {
      hud.notice = (label.empty() ? std::string("This menu") : label) +
                   " is not available yet";
      hud.notice_until = ctx.ui_time_seconds + 2.5;
      std::printf("hud: menu button %d (%s) not wired yet\n", index,
                  label.empty() ? "?" : label.c_str());
      std::fflush(stdout);
    }
  };
  const auto hud_press_at = [&](double px, double py) -> bool {
    auto& hud = ctx.main_hud_state;
    if (!hud_main_visible() || ctx.mouse_look) {
      return false;
    }
    const int portrait =
        dao::ui::hud_portrait_at(hud.party_count, ctx.width, ctx.height, px, py);
    if (portrait >= 0) {
      switch_controlled_member(portrait);
      return true;
    }
    const int nav = dao::ui::hud_nav_button_at(ctx.width, ctx.height, px, py);
    if (nav >= 0) {
      hud.pressed_nav = nav;
      hud.hover_nav = nav;
      if (nav < dao::ui::kHudNavCount) {
        hud.nav_hover_start[static_cast<std::size_t>(nav)] = ctx.ui_time_seconds;
      }
      return true;
    }
    const int mode =
        dao::ui::hud_party_mode_at(hud.party_count, ctx.width, ctx.height, px, py);
    if (mode >= 0) {
      hud.pressed_party_mode = mode;
      return true;
    }
    if (dao::ui::hud_minimap_button_at(ctx.width, ctx.height, px, py)) {
      hud.minimap_button_pressed = true;
      return true;
    }
    if (dao::ui::hud_minimap_circle_at(ctx.width, ctx.height, px, py)) {
      hud.notice = "Area map is not available yet";
      hud.notice_until = ctx.ui_time_seconds + 2.5;
      std::printf("hud: area map screen not wired yet\n");
      std::fflush(stdout);
      return true;
    }
    return false;
  };
  const auto hud_release_at = [&](double px, double py) -> bool {
    auto& hud = ctx.main_hud_state;
    const bool had_press = hud.pressed_nav >= 0 || hud.pressed_party_mode >= 0 ||
                           hud.minimap_button_pressed;
    if (!had_press) {
      return false;
    }
    if (!hud_main_visible()) {
      hud.pressed_nav = -1;
      hud.pressed_party_mode = -1;
      hud.minimap_button_pressed = false;
      return false;
    }
    if (hud.pressed_nav >= 0) {
      const int pressed = hud.pressed_nav;
      hud.pressed_nav = -1;
      if (dao::ui::hud_nav_button_at(ctx.width, ctx.height, px, py) == pressed) {
        activate_hud_nav(pressed);
      }
      return true;
    }
    if (hud.pressed_party_mode >= 0) {
      const int pressed = hud.pressed_party_mode;
      hud.pressed_party_mode = -1;
      if (dao::ui::hud_party_mode_at(hud.party_count, ctx.width, ctx.height, px, py) == pressed) {
        if (pressed == 0) {
          hud.select_all = !hud.select_all;
          std::printf("hud: select all %s\n", hud.select_all ? "on" : "off");
        } else {
          hud.hold_position = !hud.hold_position;
          std::printf("hud: hold position %s\n", hud.hold_position ? "on" : "off");
        }
        std::fflush(stdout);
      }
      return true;
    }
    if (hud.minimap_button_pressed) {
      hud.minimap_button_pressed = false;
      if (dao::ui::hud_minimap_button_at(ctx.width, ctx.height, px, py)) {
        hud.zoom_index = (hud.zoom_index + 1) % 4;
        std::printf("hud: minimap zoom %d\n", hud.zoom_index + 1);
        std::fflush(stdout);
      }
      return true;
    }
    return false;
  };
  const auto activate_script_popup = [&](std::int32_t result_code) {
    if (ctx.game_menu.screen != dao::ui::GameMenuScreen::ScriptPopup) {
      return;
    }
    const std::int32_t row_id = ctx.game_menu.popup_row_id;
    const std::string owner = ctx.game_menu.popup_owner_tag;
    const std::string typed = ctx.game_menu.popup_input;
    if (ctx.ui_text_input_started) {
      SDL_StopTextInput();
      ctx.ui_text_input_started = false;
    }
    ctx.game_menu.resume();
    ctx.ui_dirty = true;
    if (result_code == 1 && lower_text(owner) == "gen00fl_dog" && !typed.empty() &&
        ctx.script_state != nullptr) {
      ctx.script_state->dog_name = typed;
      std::printf("popup: dog name set to '%s'\n", typed.c_str());
      std::fflush(stdout);
    }
    if (result_code == 1 && ctx.script_state != nullptr && ctx.plot_state != nullptr) {
      auto state = *ctx.script_state;
      state.module = ctx.area_name;
      state.hero_tag = ctx.player_template;
      state.plots = ctx.plot_state;
      state.module_variables = ctx.module_variables;
      dao::content::GameEvent event;
      event.kind = "popup_result";
      event.type_id = 76;  // EVENT_TYPE_POPUP_RESULT
      event.creator = dao::content::ObjectRef{ctx.player_template, "creature"};
      event.objects = {dao::content::ObjectRef{owner, "creature"}};
      event.integers[0] = row_id;
      event.integers[1] = result_code;
      event.strings[0] = typed;
      const auto report = dao::world::run_named_script(
          ctx.manager, "sp_module", state, {}, {}, {}, event,
          ctx.script_objects != nullptr ? *ctx.script_objects
                                         : std::vector<dao::content::ObjectState>{});
      *ctx.script_state = state;
      ctx.module_variables = state.module_variables;
      ctx.pending_script_requests.append(report.result);
      std::printf("popup: sp_module event76 row=%d result=%d halted=%s error=%s writes=%zu\n",
                  row_id, result_code,
                  report.result.halted.empty() ? "ended" : report.result.halted.c_str(),
                  report.error.empty() ? "-" : report.error.c_str(),
                  report.result.writes.size());
      std::fflush(stdout);
    }
    std::printf("popup: row=%d button=%d owner=%s input='%s'\n", row_id, result_code,
                owner.c_str(), typed.c_str());
    std::fflush(stdout);
  };

  const auto open_script_popup = [&](const dao::content::PopupRequest& request) {
    auto& menu = ctx.game_menu;
    menu.popup_row_id = request.popup_type;
    menu.popup_owner_tag = request.owner.tag;
    menu.popup_message = ctx.localize_menu(request.message_strref, "");
    if (menu.popup_message.empty()) {
      menu.popup_message = "Popup " + std::to_string(request.message_strref);
    }
    std::vector<std::string> labels;
    if (const auto table = la_read_gda(ctx.manager, "popups.gda")) {
      for (const auto& row : table->rows) {
        const auto* id = row->get(10005);
        const std::int64_t row_id =
            id != nullptr && id->value.kind == dao::gff4::ValueKind::integer
                ? id->value.integer
                : (id != nullptr && id->value.kind == dao::gff4::ValueKind::number
                       ? static_cast<std::int64_t>(id->value.number)
                       : 0);
        if (row_id != request.popup_type) {
          continue;
        }
        for (std::uint32_t index = 0; index < 4; ++index) {
          const auto* field = row->get(10007 + index);
          std::int64_t strref = 0;
          if (field != nullptr && field->value.kind == dao::gff4::ValueKind::integer) {
            strref = field->value.integer;
          } else if (field != nullptr && field->value.kind == dao::gff4::ValueKind::number) {
            strref = static_cast<std::int64_t>(field->value.number);
          }
          if (strref <= 0) {
            break;
          }
          const std::string label =
              ctx.localize_menu(static_cast<std::uint32_t>(strref), "");
          if (!label.empty()) {
            labels.push_back(label);
          }
        }
        break;
      }
    }
    menu.popup_button_count = static_cast<int>(labels.size());
    if (menu.popup_button_count == 0) {
      labels.push_back("Confirm");
      menu.popup_button_count = 1;
    }
    menu.popup_left_label = labels[0];
    menu.popup_right_label = labels.size() > 1 ? labels[1] : std::string();
    menu.popup_with_input = request.show_input_field != 0;
    menu.popup_input.clear();
    if (request.default_input_strref != 0) {
      menu.popup_input = ctx.localize_menu(
          static_cast<std::uint32_t>(request.default_input_strref), "");
    }
    menu.modal_focus = 0;
    menu.clear_modal_hover();
    menu.screen = dao::ui::GameMenuScreen::ScriptPopup;
    ctx.ui_dirty = true;
    if (menu.popup_with_input && std::getenv("DAO_SIM_INPUT") == nullptr) {
      SDL_StartTextInput();
      ctx.ui_text_input_started = true;
    }
    std::printf("popup: show row=%d message=%u input=%d buttons=%d text='%s'\n",
                request.popup_type, request.message_strref, request.show_input_field ? 1 : 0,
                menu.popup_button_count, menu.popup_message.c_str());
    std::fflush(stdout);
  };

  const auto resolve_event_script = [&](const std::string& tag) -> std::string {
    const std::string key = lower_text(tag);
    const auto cached = event_script_cache.find(key);
    if (cached != event_script_cache.end()) {
      return cached->second;
    }
    std::string script;
    for (const auto& object : ctx.area.objects) {
      if (!object.tag.has_value() || lower_text(*object.tag) != key ||
          !object.template_resref.has_value()) {
        continue;
      }
      try {
        const std::string template_name = *object.template_resref + ".utc";
        const auto bytes = ctx.manager.read(template_name);
        const auto parsed = dao::world::read_area_template_bytes(bytes, template_name,
                                                                 template_name);
        if (parsed.event_script.has_value()) {
          script = *parsed.event_script;
        }
      } catch (const std::exception&) {
        script.clear();
      }
      break;
    }
    event_script_cache.emplace(key, script);
    return script;
  };

  const auto run_script_event = [&](const std::string& raw_script, const std::string& self_tag,
                                    const dao::content::GameEvent& event) -> bool {
    if (ctx.script_state == nullptr || ctx.plot_state == nullptr) {
      return false;
    }
    std::string script = raw_script;
    if (script.size() > 4 && lower_text(script.substr(script.size() - 4)) == ".ncs") {
      script.resize(script.size() - 4);
    }
    if (script.empty()) {
      return false;
    }
    auto state = *ctx.script_state;
    state.module = ctx.area_name;
    state.hero_tag = ctx.player_template;
    state.plots = ctx.plot_state;
    state.module_variables = ctx.module_variables;
    std::map<std::string, dao::content::VariableValue> locals;
    const bool area_self = lower_text(self_tag) == lower_text(ctx.area_name);
    if (area_self) {
      for (const auto& variable : ctx.area.variables) {
        if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage);
            number != nullptr) {
          locals[variable.name] = dao::content::VariableValue::from_int(*number);
        } else if (const auto* text = std::get_if<std::string>(&variable.value.storage);
                   text != nullptr) {
          locals[variable.name] = dao::content::VariableValue::from_text(*text);
        }
      }
    } else if (ctx.script_objects != nullptr) {
      const std::string wanted = lower_text(self_tag);
      for (const auto& object : *ctx.script_objects) {
        if (lower_text(object.tag) != wanted) {
          continue;
        }
        for (const auto& [name, value] : object.variables) {
          locals[name] = dao::content::VariableValue::from_text(value);
        }
        break;
      }
    }
    const auto report = dao::world::run_named_script(
        ctx.manager, script, state, locals,
        dao::content::ObjectRef{self_tag, area_self ? "area" : "creature"}, {}, event,
        ctx.script_objects != nullptr ? *ctx.script_objects
                                       : std::vector<dao::content::ObjectState>{});
    *ctx.script_state = state;
    ctx.module_variables = state.module_variables;
    if (ctx.script_objects != nullptr && !report.objects.empty()) {
      *ctx.script_objects = report.objects;
    }
    ctx.pending_script_requests.append(report.result);
    for (const auto& dispatched : report.result.dispatched) {
      if (dispatched.event_id == 27 && ctx.plot_state != nullptr) {
        (void)dao::world::apply_plot_flag_event(*ctx.plot_state, dispatched);
      } else if (dispatched.event_id == 18) {
        // EVENT_TYPE_DIALOGUE: SendGameEventRunDatabase identifies the
        // creature whose conversation should start (the larder area script
        // fires this at Gilmore as soon as the last team-25 rat dies).
        if (!dispatched.object_tag.empty()) {
          pending_script_conversations.emplace_back(dispatched.object_tag, dispatched.string1);
          std::printf("script dialogue event: owner=%s target=%s dialog=%s\n",
                      dispatched.object_tag.c_str(), dispatched.target_tag.c_str(),
                      dispatched.string1.c_str());
          std::fflush(stdout);
        }
      } else if (dispatched.event_type == "sound_set") {
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        if (ctx.cut_audio != nullptr && !dispatched.object_tag.empty()) {
          ctx.cut_audio->play_creature_soundset("", dispatched.object_tag, dispatched.param1);
          std::printf("script sound set: object=%s set=%d\n", dispatched.object_tag.c_str(),
                      dispatched.param1);
          std::fflush(stdout);
        }
#endif
      }
    }
    std::printf("script event: %s self=%s type=%d instructions %zu halted %s error=%s "
                "writes=%zu\n",
                script.c_str(), self_tag.c_str(), event.type_id.value_or(0),
                report.result.instructions, report.result.halted.c_str(),
                report.error.empty() ? "-" : report.error.c_str(), report.result.writes.size());
    std::fflush(stdout);
    return true;
  };

  const auto ingest_command_requests = [&]() {
    auto& queue = ctx.pending_script_requests;
    for (const auto& request : queue.command_requests) {
      const std::string tag = lower_text(request.object.tag);
      if (tag.empty()) {
        continue;
      }
      auto& commands = command_queues[tag];
      if (request.add_to_front != 0) {
        commands.push_front(request.command);
      } else {
        commands.push_back(request.command);
      }
      const auto target_it = request.command.objects.find(0);
      std::printf("script: AddCommand %s type=%d target=%s front=%d static=%d override=%d\n",
                  tag.c_str(), request.command.type,
                  target_it != request.command.objects.end() ? target_it->second.tag.c_str() : "-",
                  request.add_to_front, request.is_static, request.override_behavior);
      std::fflush(stdout);
    }
    queue.command_requests.clear();
    for (const auto& request : queue.command_clear_requests) {
      const std::string tag = lower_text(request.object.tag);
      if (tag.empty()) {
        continue;
      }
      command_queues[tag].clear();
      command_wait_remaining.erase(tag);
      servant_moves.erase(
          std::remove_if(servant_moves.begin(), servant_moves.end(),
                         [&tag](const ServantMove& move) { return move.tag == tag; }),
          servant_moves.end());
      std::printf("script: ClearAllCommands %s hard=%d\n", tag.c_str(), request.hard_clear);
      std::fflush(stdout);
    }
    queue.command_clear_requests.clear();
  };

  const auto drain_script_requests = [&]() {
    auto& queue = ctx.pending_script_requests;
    const auto set_door_open_state = [&](auto& door, bool wanted_open) {
      if (wanted_open == door.open) {
        return;
      }
      door.open = wanted_open;
      door.moving = true;
      door.clip_time = 0.0;
      if (ctx.walk_body && ctx.walk_body->world) {
        if (door.open) {
          for (const auto id : door.collision_bodies) {
            ctx.walk_body->world->remove_body(id);
          }
          door.collision_bodies.clear();
        } else if (door.collision_bodies.empty()) {
          door.collision_bodies = dao::physics::add_placeable_collision_bodies(
              *ctx.walk_body->world, door.collision, false);
        }
      }
    };
    for (const auto& request : queue.placeable_states) {
      const std::string tag = lower_text(request.placeable.tag);
      for (auto& door : ctx.doors) {
        if (lower_text(door.tag) != tag) {
          continue;
        }
        const bool wanted_open = request.state == 2 || request.state == 4;
        const bool wanted_locked = request.state == 1;
        door.locked = wanted_locked;
        door.useable = request.state < 3;
        set_door_open_state(door, wanted_open);
        std::printf("door %s state=%d open=%d locked=%d\n", door.tag.c_str(), request.state,
                    door.open ? 1 : 0, door.locked ? 1 : 0);
        std::fflush(stdout);
        break;
      }
    }
    queue.placeable_states.clear();

    for (const auto& request : queue.placeable_action_results) {
      const std::string tag = lower_text(request.placeable.tag);
      for (auto& door : ctx.doors) {
        if (lower_text(door.tag) != tag) {
          continue;
        }
        // StateCnt_Door: Closed_Locked + action 3 -> Closed_Unlocked;
        // Closed_Unlocked + action 1 -> Open; Open/Open_2 + action 2 -> Closed_Unlocked.
        const int current_state = door.locked ? 1 : (door.open ? 2 : 0);
        bool changed = false;
        int next_state = current_state;
        if (request.update_state) {
          if (request.action_id == 3 && current_state == 1) {
            door.locked = false;
            door.useable = true;
            next_state = 0;
            changed = true;
          } else if (request.action_id == 1 && current_state == 0 && !door.locked) {
            door.useable = true;
            set_door_open_state(door, true);
            next_state = request.variation ? 4 : 2;
            changed = true;
          } else if (request.action_id == 2 && (current_state == 2 || current_state == 4)) {
            set_door_open_state(door, false);
            next_state = 0;
            changed = true;
          }
        }
        std::printf("door %s action=%d state=%d open=%d locked=%d%s\n", door.tag.c_str(),
                    request.action_id, next_state, door.open ? 1 : 0, door.locked ? 1 : 0,
                    changed ? "" : " (unchanged)");
        std::fflush(stdout);
        break;
      }
    }
    queue.placeable_action_results.clear();

    for (const auto& request : queue.destroy_objects) {
      const std::string tag = lower_text(request.object.tag);
      if (tag.empty()) {
        continue;
      }
      for (auto& object : ctx.area.objects) {
        if (object.tag.has_value() && lower_text(*object.tag) == tag) {
          object.active = false;
        }
      }
      if (ctx.script_objects != nullptr) {
        for (auto& object : *ctx.script_objects) {
          if (lower_text(object.tag) == tag) {
            object.active = false;
            break;
          }
        }
      }
      for (auto& body : ctx.animated_actors) {
        if (body != nullptr && lower_text(body->source_tag) == tag) {
          body->actor_active = false;
        }
      }
      std::printf("script: DestroyObject %s\n", tag.c_str());
      std::fflush(stdout);
    }
    queue.destroy_objects.clear();

    for (const auto& request : queue.set_names) {
      if (lower_text(request.object.tag) == "gen00fl_dog" && !request.name.empty() &&
          ctx.script_state != nullptr) {
        ctx.script_state->dog_name = request.name;
        std::printf("script: SetName gen00fl_dog '%s'\n", request.name.c_str());
        std::fflush(stdout);
      }
    }
    queue.set_names.clear();

    for (const auto& request : queue.object_active_requests) {
      const std::string tag = lower_text(request.object.tag);
      for (auto& object : ctx.area.objects) {
        if (object.tag.has_value() && lower_text(*object.tag) == tag) {
          object.active = request.active != 0;
        }
      }
      if (ctx.script_objects != nullptr) {
        for (auto& object : *ctx.script_objects) {
          if (lower_text(object.tag) == tag) {
            object.active = request.active != 0;
          }
        }
      }
      for (auto& body : ctx.animated_actors) {
        if (body != nullptr && lower_text(body->source_tag) == tag) {
          body->actor_active = request.active != 0;
        }
      }
      std::printf("script: SetObjectActive %s=%d\n", tag.c_str(), request.active);
      std::fflush(stdout);
    }
    queue.object_active_requests.clear();

    ingest_command_requests();
    for (int round = 0; round < 64; ++round) {
      bool progressed = false;
      while (!queue.handle_events.empty()) {
        const auto request = queue.handle_events.front();
        queue.handle_events.erase(queue.handle_events.begin());
        const std::string self_tag =
            !request.self.tag.empty() ? request.self.tag
                                      : (!request.event.objects.empty()
                                             ? request.event.objects.front().tag
                                             : std::string());
        if (!self_tag.empty() &&
            run_script_event(request.script, self_tag, request.event)) {
          progressed = true;
        }
      }
      while (!queue.signals.empty()) {
        const auto request = queue.signals.front();
        queue.signals.erase(queue.signals.begin());
        const std::string tag = request.object.tag;
        if (tag.empty()) {
          continue;
        }
        dao::content::GameEvent event = request.event;
        if (event.objects.empty() || event.objects.front().tag.empty()) {
          event.objects.insert(event.objects.begin(), request.object);
        }
        if (event.creator.tag.empty()) {
          event.creator = request.object;
          if (event.creator.kind.empty()) {
            event.creator.kind = "creature";
          }
        }
        const bool area_target =
            request.object.kind == "area" || lower_text(tag) == lower_text(ctx.area_name);
        const std::string script = area_target ? ctx.area_name : resolve_event_script(tag);
        if (script.empty() || !run_script_event(script, tag, event)) {
          std::printf("script event: no event script for %s (type=%d)\\n", tag.c_str(),
                      event.type_id.value_or(0));
          std::fflush(stdout);
        } else {
          progressed = true;
        }
      }
      if (!progressed) {
        break;
      }
      ingest_command_requests();
    }
    ingest_command_requests();

    while (!pending_script_conversations.empty() && !ctx.dialogue.active() &&
           !ctx.dialogue_cut_active && !ctx.dialogue_camera_active && !ctx.cut_playback &&
           !ctx.script_cut_playback) {
      const auto [owner, dialog] = pending_script_conversations.front();
      pending_script_conversations.erase(pending_script_conversations.begin());
      const AreaObject* speaker = nullptr;
      for (const auto* candidate : ctx.creatures) {
        if (candidate != nullptr && candidate->tag.has_value() &&
            lower_text(*candidate->tag) == lower_text(owner)) {
          speaker = candidate;
          break;
        }
      }
      if (speaker == nullptr) {
        std::printf("script dialogue event: owner '%s' not placed in area\n", owner.c_str());
        std::fflush(stdout);
        continue;
      }
      std::printf("script dialogue event: starting conversation with %s\n", speaker->tag->c_str());
      std::fflush(stdout);
      ctx.start_talk_with(*speaker, dialog);
    }

    while (!queue.popups.empty() && !ctx.game_menu.active() && !ctx.dialogue.active() &&
           !ctx.dialogue_cut_active && !ctx.dialogue_camera_active && !ctx.cut_playback &&
           !ctx.script_cut_playback) {
      const auto request = queue.popups.front();
      queue.popups.erase(queue.popups.begin());
      open_script_popup(request);
    }
  };

      const auto play_menu_ui_sound = [&](const char* event_path, double gain_db) {
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        if (ctx.cut_audio != nullptr && event_path != nullptr) {
          ctx.cut_audio->play_ui_event(ctx.root, event_path, gain_db);
        }
#else
        (void)event_path;
        (void)gain_db;
#endif
      };
      while (ctx.running && (ctx.frames <= 0 || ctx.frame < ctx.frames)) {
        if (!ctx.no_hud && ctx.main_hud_renderer.ready()) {
          sync_main_hud();
        }
        if (ctx.script_cut_advance_pending) {
          ctx.script_cut_advance_pending = false;
          ctx.advance_script_cut();
        }
        for (const auto& entry : ctx.simulated) {
          if (entry.frame == ctx.frame) {
            SDL_Event injected{};
            const Uint32 sim_window_id =
                ctx.window != nullptr ? SDL_GetWindowID(ctx.window) : 0;
            if (std::getenv("DAO_SIM_DEBUG") != nullptr) {
              std::printf("sim-inject frame=%d type=%u mouse=%d motion=%d at=(%d,%d)\n",
                          ctx.frame, static_cast<unsigned>(entry.mouse || entry.motion),
                          entry.mouse ? 1 : 0, entry.motion ? 1 : 0, entry.x, entry.y);
            }
            if (entry.motion) {
              injected.type = SDL_MOUSEMOTION;
              injected.motion.type = SDL_MOUSEMOTION;
              injected.motion.windowID = sim_window_id;
              injected.motion.which = 0;
              injected.motion.x = entry.x;
              injected.motion.y = entry.y;
              injected.motion.timestamp = SDL_GetTicks();
            } else if (entry.mouse) {
              injected.type = entry.down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
              injected.button.type = injected.type;
              injected.button.windowID = sim_window_id;
              injected.button.which = 0;
              injected.button.button = entry.button;
              injected.button.clicks = 1;
              injected.button.x = entry.x;
              injected.button.y = entry.y;
              injected.button.state = entry.down ? SDL_PRESSED : SDL_RELEASED;
              injected.button.timestamp = SDL_GetTicks();
            } else {
              injected.type = entry.down ? SDL_KEYDOWN : SDL_KEYUP;
              injected.key.type = injected.type;
              injected.key.state = entry.down ? SDL_PRESSED : SDL_RELEASED;
              injected.key.repeat = 0;
              injected.key.timestamp = SDL_GetTicks();
              injected.key.keysym.sym = entry.key;
            }
            SDL_PushEvent(&injected);
          }
        }
        // Held state is recomputed every frame: event flags first, then the
        // keyboard-state array. SDL on Wayland can fail to resolve letter keysyms
        // (arrows still arrive), so polling scancodes keeps movement working.
        ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
        ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
        bool interact_requested = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
          if (ctx.game_menu.active()) {
            if (event.type == SDL_QUIT) {
              ctx.running = false;
            } else {
              Uint32 event_time = 0;
              switch (event.type) {
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                  event_time = event.key.timestamp;
                  break;
                case SDL_TEXTINPUT:
                  event_time = event.text.timestamp;
                  break;
                case SDL_MOUSEMOTION:
                  event_time = event.motion.timestamp;
                  break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP:
                  event_time = event.button.timestamp;
                  break;
                default:
                  break;
              }
              if (event_time != 0 && event_time < ctx.menu_input_epoch) {
                continue;
              }
              const auto screen_before_menu_event = ctx.game_menu.screen;
            if (event.type == SDL_TEXTINPUT) {
              if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                for (const char* cursor = event.text.text; *cursor != '\0'; ++cursor) {
                  if (ctx.game_menu.name_input.size() < 20 && *cursor >= 32 && *cursor < 127) {
                    ctx.game_menu.name_input.push_back(*cursor);
                  }
                }
                ctx.ui_dirty = true;
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup &&
                         ctx.game_menu.popup_with_input) {
                for (const char* cursor = event.text.text; *cursor != '\0'; ++cursor) {
                  if (ctx.game_menu.popup_input.size() < 20 && *cursor >= 32 && *cursor < 127) {
                    ctx.game_menu.popup_input.push_back(*cursor);
                  }
                }
                ctx.ui_dirty = true;
              }
            } else if (event.type == SDL_MOUSEWHEEL &&
                       ctx.game_menu.screen == dao::ui::GameMenuScreen::Journal) {
              int mx = 0;
              int my = 0;
              SDL_GetMouseState(&mx, &my);
              double sx = 0.0;
              double sy = 0.0;
              if (stage_from_window(mx, my, ctx.width, ctx.height, ctx.window, sx, sy)) {
                if (ctx.journal_menu_renderer.description_at(sx, sy)) {
                  ctx.journal_menu_renderer.scroll_description(ctx.journal_state,
                                                               event.wheel.y > 0 ? -3 : 3);
                } else if (sx >= 100.0 && sx <= 457.0 && sy >= 235.0 && sy <= 566.0) {
                  ctx.journal_menu_renderer.scroll_list(ctx.journal_state,
                                                        event.wheel.y > 0 ? -3 : 3);
                }
                ctx.ui_dirty = true;
              }
            } else if (event.type == SDL_MOUSEWHEEL &&
                       ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
              ctx.inventory_menu_renderer.scroll_list(ctx.inventory_menu_state,
                                                      event.wheel.y > 0 ? -3 : 3);
              ctx.ui_dirty = true;
            } else if (event.type == SDL_MOUSEWHEEL &&
                       ctx.game_menu.screen == dao::ui::GameMenuScreen::Options) {
              auto& options = ctx.game_menu.options;
              if (options.tab == dao::ui::OptionsTab::Controls) {
                options.scroll_keybindings(event.wheel.y > 0 ? -66 : 66);
                ctx.ui_dirty = true;
              }
            } else if (event.type == SDL_KEYDOWN) {
              const bool key_repeat = event.key.repeat;
              const SDL_Keycode key = dao::input::effective_key(event.key);
              if (ctx.menu_debug) {
                std::printf("menu-debug: key sym=0x%x screen=%d repeat=%d\n",
                            static_cast<unsigned>(key), static_cast<int>(ctx.game_menu.screen),
                            key_repeat ? 1 : 0);
                std::fflush(stdout);
              }
              const bool ctrl = (event.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)) != 0;
              const bool text_capture = ctx.ui_text_input_started;
              if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                // GeometricContainer BRD_IGNORE: navigation does not wrap.  On
                // PC MainMenu never calls SetCurrentFocus, so with no current
                // focus FindNextValidIndex(null, direction) returns the topmost
                // visible item (Resume) for any arrow direction.
                if (key == SDLK_UP || key == SDLK_w) {
                  if (ctx.game_menu.pause_focus < 0) {
                    ctx.game_menu.pause_focus = 0;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  } else if (ctx.game_menu.pause_focus > 0) {
                    --ctx.game_menu.pause_focus;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  if (ctx.game_menu.pause_focus < 0) {
                    ctx.game_menu.pause_focus = 0;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  } else if (ctx.game_menu.pause_focus < 5) {
                    ++ctx.game_menu.pause_focus;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat && ctx.game_menu.pause_focus >= 0) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.activate_pause(ctx.game_menu.pause_focus);
                } else if (key == SDLK_ESCAPE && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.resume_from_menu();
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Options) {
                auto& options = ctx.game_menu.options;
                if (!options.keyboard_nav) {
                  options.keyboard_nav = true;
                  ctx.ui_dirty = true;
                }
                if (options.remap_action >= 0) {
                  if (!key_repeat) {
                    if (key == SDLK_ESCAPE) {
                      options.remap_action = -1;
                    } else {
                      std::string name;
                      switch (key) {
                        case SDLK_RETURN:
                          name = "Enter";
                          break;
                        case SDLK_ESCAPE:
                          name = "Esc";
                          break;
                        case SDLK_LCTRL:
                          name = "LCtrl";
                          break;
                        case SDLK_RCTRL:
                          name = "RCtrl";
                          break;
                        case SDLK_LSHIFT:
                          name = "LShift";
                          break;
                        case SDLK_RSHIFT:
                          name = "RShift";
                          break;
                        case SDLK_LALT:
                          name = "LAlt";
                          break;
                        case SDLK_RALT:
                          name = "RAlt";
                          break;
                        case SDLK_SPACE:
                          name = "Space";
                          break;
                        case SDLK_TAB:
                          name = "Tab";
                          break;
                        case SDLK_BACKSPACE:
                          name = "Backspace";
                          break;
                        case SDLK_PRINTSCREEN:
                          name = "PrintScreen";
                          break;
                        default: {
                          const char* raw = SDL_GetKeyName(key);
                          name = raw != nullptr ? raw : "";
                          if (name.rfind("Keypad ", 0) == 0) {
                            name = "Numpad" + name.substr(7);
                          }
                          break;
                        }
                      }
                      if (event.key.keysym.mod & KMOD_CTRL) {
                        name = "Ctrl + " + name;
                      }
                      if (event.key.keysym.mod & KMOD_ALT) {
                        name = "Alt + " + name;
                      }
                      if ((event.key.keysym.mod & KMOD_SHIFT) && key != SDLK_LSHIFT &&
                          key != SDLK_RSHIFT) {
                        name = "Shift + " + name;
                      }
                      const int action = options.remap_action;
                      const int column = options.remap_column;
                      options.set_key_binding(action, column, name);
                      options.remap_action = -1;
                      std::printf("menu: Options key binding %d.%d = %s\n", action, column,
                                  name.c_str());
                    }
                    ctx.ui_dirty = true;
                  }
                } else if (key == SDLK_ESCAPE && !key_repeat) {
                  if (options.open_picker >= 0) {
                    options.close_picker();
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  } else {
                    options.cancel();
                    ctx.game_menu.screen = dao::ui::GameMenuScreen::Pause;
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    std::printf("menu: Options cancelled\n");
                    std::fflush(stdout);
                  }
                } else if ((key == SDLK_LEFT || key == SDLK_a || key == SDLK_TAB) &&
                           !key_repeat && options.open_picker < 0) {
                  const int tab = static_cast<int>(options.tab);
                  options.select_tab((tab + static_cast<int>(dao::ui::kOptionsTabCount) - 1) %
                                     static_cast<int>(dao::ui::kOptionsTabCount));
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                } else if ((key == SDLK_RIGHT || key == SDLK_d) && !key_repeat &&
                           options.open_picker < 0) {
                  const int tab = static_cast<int>(options.tab);
                  options.select_tab((tab + 1) % static_cast<int>(dao::ui::kOptionsTabCount));
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                } else if ((key == SDLK_UP || key == SDLK_w || key == SDLK_KP_8) &&
                           options.open_picker >= 0) {
                  if (options.picker_hover > 0) {
                    --options.picker_hover;
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                } else if ((key == SDLK_DOWN || key == SDLK_s || key == SDLK_KP_2) &&
                           options.open_picker >= 0) {
                  options.picker_hover += 1;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                           !key_repeat && options.open_picker >= 0) {
                  options.pick_picker(options.open_picker, options.picker_hover);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                } else if (key == SDLK_UP || key == SDLK_w) {
                  --options.hover_control;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  ++options.hover_control;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                           !key_repeat && options.hover_control >= 0) {
                  options.click_control(options.hover_control, 0);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Journal) {
                const auto close_journal = [&]() {
                  ctx.journal_state.clear();
                  ctx.game_menu.resume();
                  ctx.ui_dirty = true;
                  std::printf("menu: journal closed\n");
                  std::fflush(stdout);
                };
                if (key == SDLK_ESCAPE || key == SDLK_j) {
                  if (!key_repeat) {
                    close_journal();
                  }
                } else if (key == SDLK_LEFT || key == SDLK_a) {
                  if (!key_repeat) {
                    const int tab = static_cast<int>(ctx.journal_state.tab);
                    ctx.journal_state.set_tab(static_cast<dao::ui::JournalTab>(
                        (tab + static_cast<int>(dao::ui::kJournalTabCount) - 1) %
                        static_cast<int>(dao::ui::kJournalTabCount)));
                    dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                    ctx.ui_dirty = true;
                  }
                } else if (key == SDLK_RIGHT || key == SDLK_d || key == SDLK_TAB) {
                  if (!key_repeat) {
                    const int tab = static_cast<int>(ctx.journal_state.tab);
                    ctx.journal_state.set_tab(static_cast<dao::ui::JournalTab>(
                        (tab + 1) % static_cast<int>(dao::ui::kJournalTabCount)));
                    dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                    ctx.ui_dirty = true;
                  }
                } else if (key == SDLK_UP || key == SDLK_w) {
                  ctx.journal_state.move_selection(-1);
                  ctx.journal_menu_renderer.ensure_selection_visible(ctx.journal_state);
                  dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                  ctx.ui_dirty = true;
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  ctx.journal_state.move_selection(1);
                  ctx.journal_menu_renderer.ensure_selection_visible(ctx.journal_state);
                  dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                  ctx.ui_dirty = true;
                } else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                  ctx.journal_menu_renderer.scroll_list(ctx.journal_state,
                                                        key == SDLK_PAGEUP ? -6 : 6);
                  ctx.ui_dirty = true;
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                           !key_repeat) {
                  auto* row = ctx.journal_state.selected_row();
                  if (row != nullptr && row->is_group()) {
                    const std::size_t index = ctx.journal_state.selected[
                        static_cast<std::size_t>(ctx.journal_state.tab)];
                    ctx.journal_state.toggle_group(index);
                    ctx.journal_menu_renderer.ensure_selection_visible(ctx.journal_state);
                    ctx.ui_dirty = true;
                  } else if (ctx.journal_state.tab == dao::ui::JournalTab::CurrentQuests) {
                    dao::viewer::journal_make_active(ctx.journal_ops);
                    ctx.ui_dirty = true;
                  }
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
                const auto close_inventory = [&]() {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.inventory_menu_state.clear();
                  ctx.game_menu.resume();
                  ctx.ui_dirty = true;
                  std::printf("menu: inventory closed\n");
                  std::fflush(stdout);
                };
                const auto move_selection = [&](int delta) {
                  auto& state = ctx.inventory_menu_state;
                  const auto display = state.display_items();
                  if (display.empty()) {
                    return;
                  }
                  int position = 0;
                  for (std::size_t index = 0; index < display.size(); ++index) {
                    if (display[index] == state.selected_item) {
                      position = static_cast<int>(index);
                      break;
                    }
                  }
                  const int count = static_cast<int>(display.size());
                  position = ((position + delta) % count + count) % count;
                  state.select_item(display[static_cast<std::size_t>(position)]);
                  ctx.inventory_menu_renderer.ensure_selection_visible(state);
                };
                if ((key == SDLK_ESCAPE || key == SDLK_i) && !key_repeat) {
                  close_inventory();
                } else if ((key == SDLK_LEFT || key == SDLK_a) && !key_repeat) {
                  const int tab = static_cast<int>(ctx.inventory_menu_state.tab);
                  ctx.inventory_menu_state.set_tab(static_cast<dao::ui::InventoryTab>(
                      (tab + static_cast<int>(dao::ui::kInventoryTabCount) - 1) %
                      static_cast<int>(dao::ui::kInventoryTabCount)));
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_RIGHT || key == SDLK_d || key == SDLK_TAB) &&
                           !key_repeat) {
                  const int tab = static_cast<int>(ctx.inventory_menu_state.tab);
                  ctx.inventory_menu_state.set_tab(static_cast<dao::ui::InventoryTab>(
                      (tab + 1) % static_cast<int>(dao::ui::kInventoryTabCount)));
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_UP || key == SDLK_w) {
                  move_selection(-1);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  move_selection(1);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                  ctx.inventory_menu_renderer.scroll_list(ctx.inventory_menu_state,
                                                          key == SDLK_PAGEUP ? -6 : 6);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                           !key_repeat) {
                  ctx.inventory_menu_state.cycle_sort();
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
                         ctx.game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
                if (key == SDLK_UP || key == SDLK_w) {
                  ctx.save_menu_state.reset_hover();
                  ctx.save_menu_state.move_selection(-1);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_DOWN || key == SDLK_s) {
                  ctx.save_menu_state.reset_hover();
                  ctx.save_menu_state.move_selection(1);
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_TAB || key == SDLK_LEFT || key == SDLK_a ||
                            key == SDLK_RIGHT || key == SDLK_d) && !key_repeat) {
                  if (ctx.game_menu.screen == dao::ui::GameMenuScreen::LoadSelect &&
                      ctx.save_menu_state.mode == dao::ui::SaveMenuMode::Load) {
                    ctx.save_menu_state.reset_hover();
                    ctx.save_menu_state.next_character();
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.activate_save_row();
                } else if (key == SDLK_ESCAPE && !key_repeat) {
                  // Escape from the save/load screen closes the whole menu
                  // stack back to gameplay; the next Escape opens the first
                  // pause screen again.  (The Cancel button still goes back
                  // to MainMenu like SaveLoad.as FinishScene.)
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.clear_pause_hover();
                  ctx.save_menu_state.reset_hover();
                  ctx.game_menu.pause_focus = -1;
                  std::printf("menu: save/load screen cancelled\n");
                  ctx.resume_from_menu();
                } else if (key == SDLK_DELETE && !key_repeat) {
                  std::printf("menu: Delete Save: not wired yet\n");
                  std::fflush(stdout);
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                if (key == SDLK_ESCAPE && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.leave_name_prompt();
                  std::printf("menu: save name cancelled\n");
                  std::fflush(stdout);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.activate_name_choice();
                } else if ((key == SDLK_TAB || key == SDLK_LEFT || key == SDLK_RIGHT) &&
                           !key_repeat) {
                  ctx.game_menu.modal_focus = (ctx.game_menu.modal_focus + 1) % 2;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
                  if (!ctx.game_menu.name_input.empty()) {
                    ctx.game_menu.name_input.pop_back();
                    ctx.ui_dirty = true;
                  }
                } else if (!text_capture && !ctrl && key >= 32 && key < 127) {
                  if (ctx.game_menu.name_input.size() < 20) {
                    ctx.game_menu.name_input.push_back(static_cast<char>(key));
                    ctx.ui_dirty = true;
                  }
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup) {
                const bool two_buttons = ctx.game_menu.popup_button_count >= 2;
                if (key == SDLK_ESCAPE && !key_repeat && two_buttons) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  activate_script_popup(2);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                           !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  const std::int32_t choice = two_buttons ? ctx.game_menu.modal_focus + 1 : 1;
                  activate_script_popup(choice);
                } else if ((key == SDLK_TAB || key == SDLK_LEFT || key == SDLK_RIGHT) &&
                           !key_repeat && two_buttons) {
                  ctx.game_menu.modal_focus = (ctx.game_menu.modal_focus + 1) % 2;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
                  if (!ctx.game_menu.popup_input.empty()) {
                    ctx.game_menu.popup_input.pop_back();
                    ctx.ui_dirty = true;
                  }
                } else if (!text_capture && !ctrl && key >= 32 && key < 127) {
                  if (ctx.game_menu.popup_input.size() < 20) {
                    ctx.game_menu.popup_input.push_back(static_cast<char>(key));
                    ctx.ui_dirty = true;
                  }
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
                if (key == SDLK_ESCAPE && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.game_menu.clear_modal_hover();
                  ctx.game_menu.screen = dao::ui::GameMenuScreen::Pause;
                  ctx.ui_dirty = true;
                  std::printf("menu: Exit Game cancelled\n");
                  std::fflush(stdout);
                } else if ((key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_TAB ||
                            key == SDLK_UP || key == SDLK_DOWN ||
                            key == SDLK_a || key == SDLK_d) && !key_repeat) {
                  ctx.game_menu.modal_focus = (ctx.game_menu.modal_focus + 1) % 2;
                  ctx.ui_dirty = true;
                  play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                            key == SDLK_SPACE) && !key_repeat) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.activate_exit_choice();
                }
              }
            } else if (event.type == SDL_MOUSEMOTION) {
              if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                const int mouse_x = event.motion.x;
                const int mouse_y = event.motion.y;
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(mouse_x, mouse_y, ctx.width, ctx.height, ctx.window, sx, sy)) {
                  const int picked = pause_button_at(sx, sy);
                  if (ctx.game_menu.pause_hover != picked) {
                    ctx.game_menu.pause_hover = picked;
                    if (picked >= 0) {
                      play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                    }
                    if (ctx.menu_debug) {
                      std::printf("menu-debug: hover event=(%d,%d) stage=(%.1f,%.1f) -> %d\n",
                                  mouse_x, mouse_y, sx, sy, picked);
                      std::fflush(stdout);
                    }
                  }
                  // PushButton onRollOutHitArea cancels a held press when the
                  // pointer leaves the hit area.
                  if (ctx.game_menu.pause_pressed >= 0 && picked != ctx.game_menu.pause_pressed) {
                    ctx.game_menu.pause_pressed = -1;
                  }
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Options) {
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(event.motion.x, event.motion.y, ctx.width, ctx.height,
                                      ctx.window, sx, sy)) {
                  auto& options = ctx.game_menu.options;
                  const auto& renderer = ctx.game_menu_renderer.options_renderer();
                  // Hover state is tracked for clicks/keyboard but mouse motion
                  // alone does not repaint the full-resolution overlay; only
                  // active edits (slider drag) or clearing keyboard focus do.
                  bool changed = false;
                  if (options.keyboard_nav) {
                    options.keyboard_nav = false;
                    changed = true;
                  }
                  const int hover_tab = renderer.tab_at(sx, sy);
                  const int hover_button = renderer.action_button_at(sx, sy);
                  const dao::ui::OptionsControlHit hit =
                      renderer.control_at(options.tab, sx, sy);
                  const int hover_control = hit.control;
                  const bool hover_changed =
                      options.hover_tab != hover_tab || options.hover_button != hover_button ||
                      options.hover_control != hover_control;
                  const bool entered_target =
                      (hover_tab >= 0 && options.hover_tab != hover_tab) ||
                      (hover_button >= 0 && options.hover_button != hover_button) ||
                      (hover_control >= 0 && options.hover_control != hover_control);
                  options.hover_tab = hover_tab;
                  options.hover_button = hover_button;
                  options.hover_control = hover_control;
                  if (options.open_picker >= 0) {
                    const int hover_picker = renderer.picker_entry_at(options, sx, sy);
                    if (hover_picker != options.picker_hover && hover_picker >= 0) {
                      play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                    }
                    options.picker_hover = hover_picker;
                  }
                  if (hover_changed && entered_target) {
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                  if (options.dragged_slider >= 0) {
                    options.set_slider_percent(
                        options.dragged_slider,
                        renderer.slider_percent_at(options.tab, options.dragged_slider, sx));
                    changed = true;
                  }
                  const dao::ui::OptionsKeyHit key_hit =
                      renderer.keybind_at(options, sx, sy);
                  options.hover_key_action = key_hit.action;
                  options.hover_key_column = key_hit.column;
                  if (changed) {
                    ctx.ui_dirty = true;
                  }
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Journal) {
                const int mouse_x = event.motion.x;
                const int mouse_y = event.motion.y;
                double sx = 0.0;
                double sy = 0.0;
                bool changed = false;
                if (stage_from_window(mouse_x, mouse_y, ctx.width, ctx.height, ctx.window, sx, sy)) {
                  const int hover_tab = ctx.journal_menu_renderer.tab_at(sx, sy);
                  const bool hover_close = ctx.journal_menu_renderer.close_at(sx, sy);
                  const int hover_button =
                      ctx.journal_menu_renderer.button_at(ctx.journal_state, sx, sy);
                  const int hover_row =
                      ctx.journal_menu_renderer.row_at(ctx.journal_state, sx, sy);
                  if (ctx.journal_state.hover_tab != hover_tab) {
                    ctx.journal_state.hover_tab = hover_tab;
                    changed = true;
                  }
                  if (ctx.journal_state.hover_close != hover_close) {
                    ctx.journal_state.hover_close = hover_close;
                    changed = true;
                  }
                  if (ctx.journal_state.hover_button != hover_button) {
                    ctx.journal_state.hover_button = hover_button;
                    changed = true;
                  }
                  if (ctx.journal_state.hover_row != hover_row) {
                    ctx.journal_state.hover_row = hover_row;
                    changed = true;
                  }
                }
                if (changed) {
                  ctx.ui_dirty = true;
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
                double sx = 0.0;
                double sy = 0.0;
                bool changed = false;
                if (stage_from_window(event.motion.x, event.motion.y, ctx.width, ctx.height,
                                      ctx.window, sx, sy)) {
                  auto& state = ctx.inventory_menu_state;
                  const auto& renderer = ctx.inventory_menu_renderer;
                  const int hover_tab = renderer.tab_at(sx, sy);
                  const bool hover_close = renderer.close_at(sx, sy);
                  const int hover_arrow = renderer.arrow_at(sx, sy);
                  const int hover_row = renderer.row_at(state, sx, sy);
                  const int hover_slot = renderer.slot_at(sx, sy);
                  const int hover_sort = renderer.sort_at(sx, sy);
                  const bool hover_lock = renderer.lock_at(sx, sy);
                  const bool hover_capacity = renderer.capacity_at(sx, sy);
                  const auto* hover_approval_character = state.current_character();
                  const bool hover_approval =
                      hover_approval_character != nullptr &&
                      hover_approval_character->approval_enabled &&
                      renderer.approval_at(sx, sy);
                  const int scroll_hit = renderer.scrollbar_at(sx, sy);
                  const int hover_scroll_arrow =
                      (scroll_hit == 0 || scroll_hit == 1) ? scroll_hit : -1;
                  const bool hover_scroll_thumb =
                      scroll_hit == 2 && renderer.scrollbar_thumb_at(sy, state);
                  bool newly_hovered = false;
                  if (state.hover_tab != hover_tab) {
                    state.hover_tab = hover_tab;
                    changed = true;
                    newly_hovered = newly_hovered || hover_tab >= 0;
                  }
                  if (state.hover_close != hover_close) {
                    state.hover_close = hover_close;
                    changed = true;
                    newly_hovered = newly_hovered || hover_close;
                  }
                  if (state.hover_arrow != hover_arrow) {
                    state.hover_arrow = hover_arrow;
                    changed = true;
                    newly_hovered = newly_hovered || hover_arrow >= 0;
                  }
                  if (state.hover_capacity != hover_capacity) {
                    state.hover_capacity = hover_capacity;
                    changed = true;
                    newly_hovered = newly_hovered || hover_capacity;
                  }
                  if (state.hover_approval != hover_approval) {
                    state.hover_approval = hover_approval;
                    changed = true;
                    newly_hovered = newly_hovered || hover_approval;
                  }
                  if (state.hover_scroll_arrow != hover_scroll_arrow) {
                    state.hover_scroll_arrow = hover_scroll_arrow;
                    changed = true;
                    newly_hovered = newly_hovered || hover_scroll_arrow >= 0;
                  }
                  if (state.hover_scroll_thumb != hover_scroll_thumb) {
                    state.hover_scroll_thumb = hover_scroll_thumb;
                    changed = true;
                  }
                  if (state.scroll_drag &&
                      (event.motion.state & SDL_BUTTON_LMASK) != 0) {
                    const auto display = state.display_items();
                    const int drag_row = renderer.scroll_row_for_drag(
                        sy, state.scroll_drag_grab, static_cast<int>(display.size()));
                    if (drag_row != state.list_scroll) {
                      renderer.scroll_list(state, drag_row - state.list_scroll);
                      changed = true;
                    }
                  }
                  // Single DisplayTooltip host key: equipped slot, item row,
                  // close button, capacity bar or category tab. Restart the
                  // 0.2 s InitialDelay whenever the host changes.
                  int tooltip_host_key = -1;
                  if (hover_slot >= 0) {
                    tooltip_host_key = 200 + hover_slot;
                  } else if (hover_row >= 0) {
                    tooltip_host_key = 100 + hover_row;
                  } else if (hover_close) {
                    tooltip_host_key = 300;
                  } else if (hover_approval) {
                    tooltip_host_key = 302;
                  } else if (hover_capacity) {
                    tooltip_host_key = 301;
                  } else if (hover_tab >= 0) {
                    tooltip_host_key = 400 + hover_tab;
                  }
                  if (state.tooltip_host != tooltip_host_key) {
                    state.tooltip_host = tooltip_host_key;
                    state.hover_since = ctx.ui_time_seconds;
                    state.tooltip_shown = false;
                  }
                  if (state.hover_row != hover_row) {
                    state.hover_row = hover_row;
                    changed = true;
                    newly_hovered = newly_hovered || hover_row >= 0;
                  }
                  if (state.hover_slot != hover_slot) {
                    state.hover_slot = hover_slot;
                    changed = true;
                    newly_hovered = newly_hovered || hover_slot >= 0;
                  }
                  if (state.hover_sort != hover_sort) {
                    state.hover_sort = hover_sort;
                    changed = true;
                    newly_hovered = newly_hovered || hover_sort >= 0;
                  }
                  if (state.hover_lock != hover_lock) {
                    state.hover_lock = hover_lock;
                    changed = true;
                    newly_hovered = newly_hovered || hover_lock;
                  }
                  if (newly_hovered) {
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                }
                if (changed) {
                  ctx.ui_dirty = true;
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
                         ctx.game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(event.motion.x, event.motion.y, ctx.width, ctx.height,
                                      ctx.window, sx, sy)) {
                  const int hover_button =
                      ctx.save_menu_renderer.button_at(ctx.save_menu_state, sx, sy);
                  const int hover_row =
                      ctx.save_menu_renderer.hover_row_at(ctx.save_menu_state, sx, sy);
                  const bool button_changed =
                      ctx.save_menu_state.hover_button != hover_button;
                  const bool row_changed = ctx.save_menu_state.hover_row != hover_row;
                  ctx.save_menu_state.hover_button = hover_button;
                  ctx.save_menu_state.hover_row = hover_row;
                  if (button_changed && hover_button >= 0) {
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  } else if (row_changed && hover_row >= 0) {
                    play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                  }
                  // Hover animation is rendered as GPU quads each frame; no
                  // full-resolution CPU overlay redraw is requested here.
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName ||
                         ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup ||
                         ctx.game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(event.motion.x, event.motion.y, ctx.width, ctx.height,
                                      ctx.window, sx, sy)) {
                  const int hover = ctx.game_menu_renderer.popup_button_at(
                      ctx.game_menu, ctx.localize_menu, sx, sy);
                  if (ctx.game_menu.modal_hover != hover) {
                    ctx.game_menu.modal_hover = hover;
                    if (hover >= 0) {
                      play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                    }
                  }
                }
              }
            } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                       event.button.button == SDL_BUTTON_LEFT) {
              if (SDL_GetRelativeMouseMode()) {
                SDL_SetRelativeMouseMode(SDL_FALSE);
              }
              // Event coordinates are window-client relative; SDL_GetMouseState
              // can lag or report out-of-window positions on some backends.
              const int mouse_x = event.button.x;
              const int mouse_y = event.button.y;
              double sx = 0.0;
              double sy = 0.0;
              if (stage_from_window(mouse_x, mouse_y, ctx.width, ctx.height, ctx.window, sx, sy)) {
                if (ctx.menu_debug) {
                  std::printf("menu-debug: click event=(%d,%d) stage=(%.1f,%.1f) screen=%d\n",
                              mouse_x, mouse_y, sx, sy,
                              static_cast<int>(ctx.game_menu.screen));
                  std::fflush(stdout);
                }
                if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Pause) {
                  const int picked = pause_button_at(sx, sy);
                  if (picked >= 0) {
                    // SharedLibrary.PushButton shows Down_mc (gold outline)
                    // while held and fires OnButtonAction on release, not on
                    // press.  Activating on press made the outline invisible.
                    ctx.game_menu.pause_pressed = picked;
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Options) {
                  auto& options = ctx.game_menu.options;
                  options.keyboard_nav = false;
                  const auto& renderer = ctx.game_menu_renderer.options_renderer();
                  if (options.open_picker >= 0) {
                    const int entry = renderer.picker_entry_at(options, sx, sy);
                    if (entry >= 0) {
                      options.pick_picker(options.open_picker, entry);
                    } else {
                      options.close_picker();
                    }
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.ui_dirty = true;
                  } else if (const int tab = renderer.tab_at(sx, sy); tab >= 0) {
                    options.select_tab(tab);
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.ui_dirty = true;
                  } else if (const int button = renderer.action_button_at(sx, sy); button >= 0) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    if (button == 0) {
                      const std::filesystem::path documents =
                          ctx.documents_root.empty()
                              ? dao::content::portable_documents_root()
                              : std::filesystem::path(ctx.documents_root);
                      const bool video_changed =
                          options.settings.resolution_index !=
                              options.initial.resolution_index ||
                          options.settings.fullscreen != options.initial.fullscreen;
                      const bool saved =
                          dao::ui::save_options_settings(documents, options.settings);
                      ctx.subtitles_level = options.settings.subtitles_level;
                      options.initial = options.settings;
                      ctx.game_menu.screen = dao::ui::GameMenuScreen::Pause;
                      ctx.apply_audio_settings(options.settings);
                      if (video_changed) {
                        ctx.apply_video_settings(options.settings);
                      }
                      std::printf("menu: Options -> OK (%s)\n",
                                  saved ? "saved" : "not saved");
                    } else if (button == 1) {
                      options.cancel();
                      ctx.game_menu.screen = dao::ui::GameMenuScreen::Pause;
                      std::printf("menu: Options -> Cancel\n");
                    } else if (button == 2) {
                      options.restore_tab_defaults();
                      std::printf("menu: Options -> Restore Defaults\n");
                    }
                    std::fflush(stdout);
                    ctx.ui_dirty = true;
                  } else {
                    const dao::ui::OptionsControlHit hit =
                        renderer.control_at(options.tab, sx, sy);
                    if (hit.control >= 0) {
                      options.click_control(hit.control, hit.part);
                      if (hit.part == 0 && options.dragged_slider == hit.control) {
                        options.set_slider_percent(
                            hit.control,
                            renderer.slider_percent_at(options.tab, hit.control, sx));
                      }
                      play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                      ctx.ui_dirty = true;
                    } else {
                      const dao::ui::OptionsKeyHit key_hit =
                          renderer.keybind_at(options, sx, sy);
                      if (key_hit.action >= 0) {
                        options.remap_action = key_hit.action;
                        options.remap_column = key_hit.column;
                        play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                        ctx.ui_dirty = true;
                        std::printf("menu: Options remap action %d column %d\n",
                                    key_hit.action, key_hit.column);
                        std::fflush(stdout);
                      }
                    }
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Journal) {
                  const auto close_journal = [&]() {
                    ctx.journal_state.clear();
                    ctx.game_menu.resume();
                    ctx.ui_dirty = true;
                    std::printf("menu: journal closed\n");
                    std::fflush(stdout);
                  };
                  if (ctx.journal_menu_renderer.close_at(sx, sy)) {
                    close_journal();
                  } else if (const int tab = ctx.journal_menu_renderer.tab_at(sx, sy);
                             tab >= 0) {
                    ctx.journal_state.set_tab(static_cast<dao::ui::JournalTab>(tab));
                    dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                    ctx.ui_dirty = true;
                  } else if (const int button =
                                 ctx.journal_menu_renderer.button_at(ctx.journal_state, sx, sy);
                             button >= 0) {
                    if (ctx.journal_state.tab == dao::ui::JournalTab::CurrentQuests) {
                      if (button == 0) {
                        dao::viewer::journal_mark_all_quests_read(ctx.journal_ops);
                      } else {
                        dao::viewer::journal_make_active(ctx.journal_ops);
                      }
                      ctx.ui_dirty = true;
                    } else if (ctx.journal_state.tab == dao::ui::JournalTab::Codex) {
                      dao::viewer::journal_mark_all_codex_read(ctx.journal_ops);
                      ctx.ui_dirty = true;
                    }
                  } else if (const int row =
                                 ctx.journal_menu_renderer.row_at(ctx.journal_state, sx, sy);
                             row >= 0) {
                    auto& rows = ctx.journal_state.rows();
                    if (row < static_cast<int>(rows.size())) {
                      const std::size_t index = static_cast<std::size_t>(row);
                      if (rows[index].is_group()) {
                        ctx.journal_state.toggle_group(index);
                        ctx.journal_menu_renderer.ensure_selection_visible(ctx.journal_state);
                        ctx.ui_dirty = true;
                      } else if (rows[index].is_selectable()) {
                        ctx.journal_state.select_row(index);
                        ctx.journal_menu_renderer.ensure_selection_visible(ctx.journal_state);
                        dao::viewer::journal_mark_selected_codex_read(ctx.journal_ops);
                        ctx.ui_dirty = true;
                      }
                    }
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
                  auto& state = ctx.inventory_menu_state;
                  const auto& renderer = ctx.inventory_menu_renderer;
                  const auto close_inventory = [&]() {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    state.clear();
                    ctx.game_menu.resume();
                    ctx.ui_dirty = true;
                    std::printf("menu: inventory closed\n");
                    std::fflush(stdout);
                  };
                  if (renderer.close_at(sx, sy)) {
                    close_inventory();
                  } else if (const int tab = renderer.tab_at(sx, sy); tab >= 0) {
                    state.set_tab(static_cast<dao::ui::InventoryTab>(tab));
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  } else if (const int arrow = renderer.arrow_at(sx, sy); arrow >= 0) {
                    if (!state.characters.empty()) {
                      const int count = static_cast<int>(state.characters.size());
                      state.character = ((state.character + (arrow == 0 ? -1 : 1)) % count + count) % count;
                      ctx.ui_dirty = true;
                      play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    }
                  } else if (renderer.sort_at(sx, sy) >= 0) {
                    state.cycle_sort();
                    ctx.ui_dirty = true;
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  } else if (renderer.lock_at(sx, sy)) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    std::printf("inventory: equipment lock clicked\n");
                    std::fflush(stdout);
                  } else if (const int scroll_hit = renderer.scrollbar_at(sx, sy); scroll_hit >= 0) {
                    const auto display = state.display_items();
                    const int content_rows = static_cast<int>(display.size());
                    if (scroll_hit <= 1) {
                      const int step = renderer.scrollbar_arrow_step(content_rows);
                      if (step > 0) {
                        renderer.scroll_list(state, scroll_hit == 0 ? -step : step);
                        ctx.ui_dirty = true;
                        play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                      }
                    } else if (content_rows > state.visible_rows()) {
                      const bool on_thumb = renderer.scrollbar_thumb_at(sy, state);
                      state.scroll_drag = true;
                      state.scroll_drag_grab = renderer.scrollbar_drag_grab(sy, on_thumb, state);
                      const int target_row = renderer.scroll_row_for_drag(
                          sy, state.scroll_drag_grab, content_rows);
                      renderer.scroll_list(state, target_row - state.list_scroll);
                      ctx.ui_dirty = true;
                      play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    }
                  } else if (const int row = renderer.row_at(state, sx, sy); row >= 0) {
                    const auto display = state.display_items();
                    const int position = state.list_scroll + row;
                    if (position >= 0 && position < static_cast<int>(display.size())) {
                      state.select_item(display[static_cast<std::size_t>(position)]);
                      ctx.ui_dirty = true;
                      play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    }
                  } else if (const int slot = renderer.slot_at(sx, sy); slot >= 0) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    std::printf("inventory: slot %d clicked\n", slot);
                    std::fflush(stdout);
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName) {
                  const int button = ctx.game_menu_renderer.popup_button_at(
                      ctx.game_menu, ctx.localize_menu, sx, sy);
                  if (button >= 0) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.game_menu.modal_focus = button;
                    ctx.activate_name_choice();
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup) {
                  const int button = ctx.game_menu_renderer.popup_button_at(
                      ctx.game_menu, ctx.localize_menu, sx, sy);
                  if (button >= 0) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.game_menu.modal_focus = button;
                    activate_script_popup(button + 1);
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
                  const int button = ctx.game_menu_renderer.popup_button_at(
                      ctx.game_menu, ctx.localize_menu, sx, sy);
                  if (button >= 0) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.game_menu.modal_focus = button;
                    ctx.activate_exit_choice();
                  }
                } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
                           ctx.game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
                  using namespace dao::ui::save_layout;
                  const auto* group = ctx.save_menu_state.group();
                  const std::size_t count = group != nullptr ? group->slots.size() : 0;
                  const bool save_mode =
                      ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveSelect;
                  if (sx >= kListX && sx <= kListX + kListWidth && sy >= kListY &&
                      sy <= kListY + kListHeight && count > 0) {
                    std::size_t first_row = 0;
                    if (ctx.save_menu_state.selected >=
                        static_cast<std::size_t>(kVisibleRows)) {
                      first_row = ctx.save_menu_state.selected - (kVisibleRows - 1);
                    }
                    const int row =
                        static_cast<int>(std::floor((sy - kListY) / kRowStride));
                    if (row >= 0 && row < kVisibleRows) {
                      const std::size_t picked =
                          first_row + static_cast<std::size_t>(row);
                      if (picked < count) {
                        const Uint32 now = SDL_GetTicks();
                        const bool double_click =
                            ctx.save_menu_state.selected == picked &&
                            ctx.last_save_click_index == picked &&
                            now - ctx.last_save_click_ticks <= 300;
                        ctx.save_menu_state.selected = picked;
                        ctx.save_menu_state.reset_hover();
                        play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                        ctx.ui_dirty = true;
                        if (double_click || event.button.clicks >= 2) {
                          ctx.last_save_click_ticks = 0;
                          ctx.last_save_click_index = static_cast<std::size_t>(-1);
                          ctx.activate_save_row();
                        } else {
                          ctx.last_save_click_ticks = now;
                          ctx.last_save_click_index = picked;
                        }
                      }
                    }
                  } else if ((save_mode ? kPrimarySaveButton : kPrimaryLoadButton)
                                 .contains(sx, sy)) {
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.activate_save_row();
                  } else if (!save_mode && kSwitchCharacterButton.contains(sx, sy)) {
                    ctx.save_menu_state.reset_hover();
                    ctx.save_menu_state.next_character();
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.ui_dirty = true;
                  } else if (kCancelButton.contains(sx, sy)) {
                    ctx.clear_pause_hover();
                    ctx.save_menu_state.reset_hover();
                    ctx.game_menu.clear_modal_hover();
                    play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                    ctx.game_menu.screen = dao::ui::GameMenuScreen::Pause;
                    ctx.ui_dirty = true;
                    std::printf("menu: save/load screen cancelled\n");
                    std::fflush(stdout);
                  } else if (kDeleteButton.contains(sx, sy)) {
                    const auto* selected = ctx.save_menu_state.selected_slot();
                    const bool enabled =
                        !(save_mode && selected != nullptr && selected->is_new_save) &&
                        !(!save_mode && count == 0);
                    if (enabled) {
                      play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                      std::printf("menu: Delete Save: not wired yet\n");
                      std::fflush(stdout);
                    }
                  }
                }
              }
            } else if (event.type == SDL_MOUSEBUTTONUP &&
                       event.button.button == SDL_BUTTON_LEFT) {
              if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Pause &&
                  ctx.game_menu.pause_pressed >= 0) {
                const int pressed = ctx.game_menu.pause_pressed;
                ctx.game_menu.pause_pressed = -1;
                double sx = 0.0;
                double sy = 0.0;
                if (stage_from_window(event.button.x, event.button.y, ctx.width, ctx.height, ctx.window, sx, sy) &&
                    pause_button_at(sx, sy) == pressed) {
                  play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                  ctx.activate_pause(pressed);
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Options) {
                auto& options = ctx.game_menu.options;
                if (options.dragged_slider >= 0 || options.active_slider >= 0) {
                  options.dragged_slider = -1;
                  options.active_slider = -1;
                  ctx.ui_dirty = true;
                }
              } else if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
                if (ctx.inventory_menu_state.scroll_drag) {
                  ctx.inventory_menu_state.scroll_drag = false;
                  ctx.ui_dirty = true;
                }
              }
            }
            if (ctx.game_menu.screen != screen_before_menu_event || !ctx.game_menu.active()) {
              ctx.reset_menu_input();
            }
            }
            continue;
          }
          if (event.type == SDL_QUIT) {
            ctx.running = false;
          } else if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_RIGHT) {
            if (!ctx.dialogue.active() && !ctx.dialogue_cut_active && !ctx.dialogue_camera_active) {
              if (!ctx.fly_mode && ctx.hovered_creature != nullptr) {
                if (is_hostile_object(*ctx.hovered_creature)) {
                  issue_attack_order(*ctx.hovered_creature);
                } else {
                // Explore mode: right mouse button on an NPC opens that NPC's
                // conversation (instead of starting the camera drag), but only
                // while the player is near. Original click-to-talk queues
                // StartConversationStart (CSCommandHandler.cpp): with no
                // .utc InteractRadius it walks to max(3.0, appearance radius
                // 0.6 + kCreatureReachDistance 1.0) = 3.0 m before starting.
                const auto& npc = ctx.hovered_creature->position;
                const double dx = static_cast<double>(npc[0]) - ctx.player_x;
                const double dy = static_cast<double>(npc[1]) - ctx.player_y;
                const double npc_distance = std::sqrt(dx * dx + dy * dy);
                constexpr double kTalkRange = 3.0;
                if (npc_distance <= kTalkRange) {
                  ctx.start_talk_with(*ctx.hovered_creature);
                } else {
                  std::printf("talk: %s is too far (%.2f m > %.1f m)\n",
                              ctx.hovered_creature->tag.value_or("(untagged)").c_str(),
                              npc_distance, kTalkRange);
                  std::fflush(stdout);
                }
                }
              } else {
                ctx.mouse_look = true;
                SDL_SetRelativeMouseMode(SDL_TRUE);
              }
            }
          } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                     event.button.button == SDL_BUTTON_LEFT && !ctx.dialogue.active()) {
            double hud_x_px = 0.0;
            double hud_y_px = 0.0;
            bool hud_consumed = false;
            if (ctx.main_hud_state.pressed_nav < 0 &&
                ctx.main_hud_state.pressed_party_mode < 0 &&
                !ctx.main_hud_state.minimap_button_pressed && hud_main_visible() &&
                hud_pixel_from_window(event.button.x, event.button.y, hud_x_px, hud_y_px)) {
              hud_consumed = hud_press_at(hud_x_px, hud_y_px);
            }
            if (!hud_consumed) {
              if (!ctx.fly_mode && ctx.hovered_creature != nullptr &&
                  is_hostile_object(*ctx.hovered_creature)) {
                issue_attack_order(*ctx.hovered_creature);
              } else {
                interact_requested = true;
              }
            }
          } else if (event.type == SDL_MOUSEBUTTONUP &&
                     event.button.button == SDL_BUTTON_LEFT) {
            double hud_x_px = 0.0;
            double hud_y_px = 0.0;
            if (!hud_pixel_from_window(event.button.x, event.button.y, hud_x_px, hud_y_px)) {
              hud_x_px = -1.0e9;
              hud_y_px = -1.0e9;
            }
            static_cast<void>(hud_release_at(hud_x_px, hud_y_px));
          } else if (event.type == SDL_MOUSEBUTTONUP &&
                     event.button.button == SDL_BUTTON_RIGHT) {
            ctx.mouse_look = false;
            SDL_SetRelativeMouseMode(SDL_FALSE);
          } else if (event.type == SDL_MOUSEWHEEL) {
            // Wheel up zooms in, wheel down zooms out; shared by fly and walk.
            if (!ctx.dialogue.active() && !ctx.dialogue_cut_active && !ctx.dialogue_camera_active) {
              ctx.distance = std::clamp(ctx.distance - static_cast<float>(event.wheel.y) * 0.75F, 1.5F,
                                    60.0F);
            }
          } else if (event.type == SDL_MOUSEMOTION && ctx.mouse_look) {
            // Mouse right turns right; mouse up looks up (pitch decreases).
            if (!ctx.dialogue.active() && !ctx.dialogue_cut_active && !ctx.dialogue_camera_active) {
              ctx.cam_yaw += static_cast<double>(event.motion.xrel) * 0.0035;
              ctx.cam_pitch += static_cast<double>(event.motion.yrel) * 0.0035;
            }
          } else if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP) {
            const bool down_state = event.type == SDL_KEYDOWN;
            const bool conversation_locked =
                ctx.dialogue.active() || ctx.dialogue_cut_active || ctx.dialogue_camera_active ||
                ctx.script_cut_playback;
            if (down_state && std::getenv("DAO_KEY_DEBUG") != nullptr) {
              std::printf("key sym 0x%x scancode %d name '%s' -> effective '%s'\n",
                          static_cast<unsigned>(event.key.keysym.sym),
                          static_cast<int>(event.key.keysym.scancode),
                          SDL_GetKeyName(event.key.keysym.sym),
                          SDL_GetKeyName(dao::input::effective_key(event.key)));
              std::fflush(stdout);
            }
            // Wayland can deliver keysym 0 for character keys; see dao/input/keyboard.hpp
            // for why the scancode table is the reliable source.
            const SDL_Keycode sym = dao::input::effective_key(event.key);
            switch (sym) {
              case SDLK_ESCAPE:
                // Script-requested intro cut: skip it and resume the game (or
                // the next queued cut) without closing the viewer.
                if (down_state && ctx.script_cut_playback && ctx.cut_playback &&
                    !ctx.game_menu.active()) {
                  std::printf("cut playback: skipped with Escape\n");
                  std::fflush(stdout);
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (ctx.cut_audio) {
                    ctx.cut_audio->stop();
                  }
                  ctx.cut_movie_overlay.stop_audio(ctx.cut_audio.get());
#endif
                  ctx.finish_standalone_cut();
                  ctx.advance_script_cut();
                  break;
                }
                // ends the current cut immediately so testing does not wait
                // for the full movie/cut duration (dao-game then starts the
                // next pass or gameplay).
                if (down_state && ctx.cut_once && ctx.cut_playback && !ctx.game_menu.active()) {
                  ctx.finish_standalone_cut();
                  ctx.running = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (ctx.cut_audio) {
                    ctx.cut_audio->stop();
                  }
                  ctx.cut_movie_overlay.stop_audio(ctx.cut_audio.get());
#endif
                  std::printf("cut playback: skipped with Escape\n");
                  std::fflush(stdout);
                  break;
                }
                if (down_state && ctx.dialogue_cut_active && !ctx.dialogue_cut_ended) {
                  // Escape on a running conversation line cut skips that cut
                  // (like skipping a cutscene in the original) without closing
                  // the conversation or dropping the pending opening chain.
                  ctx.skip_dialogue_cut_to_end();
                  std::printf("talk: line cut skipped with Escape\n");
                  std::fflush(stdout);
                  ctx.drain_automatic_lines();
                  break;
                }
                // Esc closes a conversation first; in normal play it opens the
                // pause menu (Resume/Save/Load/Options/Profile/Exit Game).
                // Keep --opening-talk-next queued so skipping the opening
                // conversation still reaches the follow-up cutscene (Duncan).
                if (down_state &&
                    (ctx.dialogue.active() || ctx.dialogue_cut_active ||
                     ctx.dialogue_camera_active)) {
                  ctx.close_conversation();
                } else if (down_state) {
                  ctx.mouse_look = false;
                  SDL_SetRelativeMouseMode(SDL_FALSE);
                  ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
                  ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
                  ctx.game_menu.open_pause();
                  ctx.reset_menu_input();
                  ctx.ui_dirty = true;
                  std::printf("menu: paused\n");
                  std::fflush(stdout);
                }
                break;
              case SDLK_j:
                if (down_state && !conversation_locked && !ctx.cut_playback) {
                  ctx.mouse_look = false;
                  SDL_SetRelativeMouseMode(SDL_FALSE);
                  ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
                  ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
                  ctx.journal_ops.dog_name =
                      ctx.script_state != nullptr ? ctx.script_state->dog_name : std::string();
                  dao::viewer::journal_open(ctx.journal_ops);
                  ctx.game_menu.open_journal();
                  ctx.reset_menu_input();
                  ctx.ui_dirty = true;
                }
                break;
              case SDLK_i:
                if (down_state && !conversation_locked && !ctx.cut_playback) {
                  ctx.mouse_look = false;
                  SDL_SetRelativeMouseMode(SDL_FALSE);
                  ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
                  ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
                  open_inventory();
                  ctx.reset_menu_input();
                  ctx.ui_dirty = true;
                }
                break;
              case SDLK_t:
              case SDLK_SPACE:
                if (down_state) {
                  if (ctx.dialogue.active()) {
                    const std::size_t choice_count = ctx.dialogue.session->choices().size();
                    const bool cut_running = ctx.dialogue_cut_active && !ctx.dialogue_cut_ended;
                    if (cut_running) {
                      // Space/T skips the running line cut; it does not leave
                      // the conversation camera or pick a reply.
                      ctx.skip_dialogue_cut_to_end();
                      if (choice_count > 1) {
                        std::printf("talk: choose a reply (1-%zu)\n", choice_count);
                        std::fflush(stdout);
                      } else {
                        ctx.drain_automatic_lines();
                      }
                    } else if (choice_count > 1) {
                      std::printf("talk: choose a reply (1-%zu)\n", choice_count);
                      std::fflush(stdout);
                    } else if (ctx.dialogue.session->advance()) {
                      report_line(ctx.dialogue);
                      ctx.start_current_line_presentation();
                      ctx.drain_automatic_lines();
                    } else {
                      std::printf("talk: end of conversation\n");
                      std::fflush(stdout);
                      ctx.close_conversation();
                    }
                  } else if (sym == SDLK_t) {
                    ctx.start_talk();
                  } else if (ctx.noclip) {
                    ctx.up = down_state;
                  }
                }
                break;
              case SDLK_F1:
              case SDLK_F2:
              case SDLK_F3:
              case SDLK_F4:
                if (down_state && !event.key.repeat && !conversation_locked) {
                  switch_controlled_member(static_cast<int>(sym - SDLK_F1));
                }
                break;
              case SDLK_PAGEUP:
              case SDLK_PAGEDOWN:
                if (down_state && !event.key.repeat && !conversation_locked &&
                    !ctx.game_menu.active()) {
                  const int count = party_member_count();
                  if (count > 0) {
                    const int step = sym == SDLK_PAGEUP ? -1 : 1;
                    const int next = ((ctx.controlled_member + step) % count + count) % count;
                    switch_controlled_member(next);
                  }
                }
                break;
              case SDLK_1:
              case SDLK_2:
              case SDLK_3:
              case SDLK_4:
              case SDLK_5:
              case SDLK_6:
              case SDLK_7:
              case SDLK_8:
              case SDLK_9:
                if (down_state && ctx.dialogue.active()) {
                  const std::size_t choice = static_cast<std::size_t>(sym - SDLK_1);
                  const std::size_t choice_count = ctx.dialogue.session->choices().size();
                  if (choice_count <= 1) {
                    break;
                  }
                  if (ctx.dialogue_cut_active && !ctx.dialogue_cut_ended) {
                    std::printf("talk: wait for the line cut (SPACE/T skips it)\n");
                    std::fflush(stdout);
                    break;
                  }
                  if (choice >= choice_count) {
                    std::printf("talk: no reply %zu\n", choice + 1);
                    std::fflush(stdout);
                    break;
                  }
                  const bool continued = ctx.dialogue.session->choose(choice);
                  if (continued && ctx.dialogue.session->active()) {
                    report_line(ctx.dialogue);
                    ctx.start_current_line_presentation();
                    ctx.drain_automatic_lines();
                  } else {
                    std::printf("talk: end of conversation\n");
                    std::fflush(stdout);
                    ctx.close_conversation();
                  }
                }
                break;
              case SDLK_h:
                if (down_state && ctx.cut_scene_data.has_value()) {
                  ctx.cut_hud_visible = !ctx.cut_hud_visible;
                  std::printf("cut debug HUD: %s\n", ctx.cut_hud_visible ? "on" : "off");
                  std::fflush(stdout);
                }
                break;
              case SDLK_w: ctx.forward = conversation_locked ? false : down_state; break;
              case SDLK_s: ctx.backward = conversation_locked ? false : down_state; break;
              case SDLK_a: ctx.strafe_left = conversation_locked ? false : down_state; break;
              case SDLK_d: ctx.strafe_right = conversation_locked ? false : down_state; break;
              case SDLK_q: ctx.down = conversation_locked ? false : down_state; break;
              case SDLK_e:
                if (conversation_locked) {
                  ctx.up = false;
                } else if (ctx.fly_mode) {
                  ctx.up = down_state;
                } else if (down_state && !event.key.repeat) {
                  interact_requested = true;
                }
                break;
              // Tab is the fallback toggle: it is layout independent, so it works
              // even when letter keysyms never reach SDL.
              case SDLK_n:
                if (ctx.debug_options && down_state && !event.key.repeat) {
                  ctx.noclip = !ctx.noclip;
                  if (ctx.noclip) {
                    ctx.fly_mode = false;
                    std::printf("debug noclip: on (WASD along view + Space/Q up/down, E uses, "
                                "F returns to camera fly/walk)\n");
                  } else {
                    // Rebuild the physics capsule at the debug position so leaving
                    // noclip does not snap the player back to the old spot.
                    ctx.walk_body.reset();
                    ctx.ensure_walk_body();
                    std::printf("debug noclip: off\n");
                  }
                  std::fflush(stdout);
                }
                break;
              case SDLK_f:
              case SDLK_TAB:
                if (down_state && !conversation_locked) {
                  if (ctx.noclip) {
                    ctx.noclip = false;
                    ctx.walk_body.reset();
                    ctx.ensure_walk_body();
                    std::printf("debug noclip: off\n");
                  }
                  ctx.fly_mode = !ctx.fly_mode;
                  if (ctx.fly_mode) {
                    ctx.fly_eye = ctx.orbit_eye({ctx.player_x, ctx.player_z + 1.5, -ctx.player_y}, ctx.cam_yaw,
                                        ctx.cam_pitch,
                                        std::max(2.0, static_cast<double>(ctx.distance)));
                  }
                  std::printf("camera mode: %s\n", ctx.fly_mode ? "fly" : "walk");
                  if (ctx.window != nullptr) {
                    SDL_SetWindowTitle(ctx.window, ctx.fly_mode ? "Dragon Age area walk - fly (F/Tab)"
                                                        : "Dragon Age area walk - walk (F/Tab)");
                  }
                }
                break;
              case SDLK_LSHIFT:
              case SDLK_RSHIFT: ctx.boost = down_state; break;
              // Keypad / (and the main / key) toggles between walking and jogging.
              case SDLK_KP_DIVIDE:
              case SDLK_SLASH:
                if (down_state && !event.key.repeat && !conversation_locked) {
                  ctx.jogging = !ctx.jogging;
                  std::printf("gait: %s\n", ctx.jogging ? "jog" : "walk");
                  std::fflush(stdout);
                }
                break;
              // Yaw grows to the right (forward is (sin yaw, cos yaw)).
              case SDLK_LEFT: ctx.turn_left = conversation_locked ? false : down_state; break;
              case SDLK_RIGHT: ctx.turn_right = conversation_locked ? false : down_state; break;
              // Pitch grows downwards (forward.y is -sin pitch).
              case SDLK_UP: ctx.tilt_up = conversation_locked ? false : down_state; break;
              case SDLK_DOWN: ctx.tilt_down = conversation_locked ? false : down_state; break;
              default: break;
            }
          }
        }

        if (const Uint8* key_state = SDL_GetKeyboardState(nullptr)) {
          const auto held = [key_state](SDL_Scancode code) {
            return key_state[code] != 0;
          };
          ctx.forward = ctx.forward || held(SDL_SCANCODE_W);
          ctx.backward = ctx.backward || held(SDL_SCANCODE_S);
          ctx.strafe_left = ctx.strafe_left || held(SDL_SCANCODE_A);
          ctx.strafe_right = ctx.strafe_right || held(SDL_SCANCODE_D);
          if (ctx.fly_mode) {
            ctx.up = ctx.up || held(SDL_SCANCODE_E);
          }
          if (ctx.fly_mode || ctx.noclip) {
            ctx.down = ctx.down || held(SDL_SCANCODE_Q);
          }
          if (ctx.noclip) {
            ctx.up = ctx.up || held(SDL_SCANCODE_SPACE);
          }
          ctx.boost = ctx.boost || held(SDL_SCANCODE_LSHIFT) || held(SDL_SCANCODE_RSHIFT);
          ctx.turn_left = ctx.turn_left || held(SDL_SCANCODE_LEFT);
          ctx.turn_right = ctx.turn_right || held(SDL_SCANCODE_RIGHT);
          ctx.tilt_up = ctx.tilt_up || held(SDL_SCANCODE_UP);
          ctx.tilt_down = ctx.tilt_down || held(SDL_SCANCODE_DOWN);
          if (ctx.dialogue.active() || ctx.dialogue_cut_active || ctx.dialogue_camera_active) {
            ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
            ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
            ctx.mouse_look = false;
          }
        }
        const auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - ctx.last).count();
        ctx.last = now;
        dt = std::clamp(dt, 0.001, 0.05);
        const double real_dt = dt;
        for (auto& door : ctx.doors) {
          door.advance(real_dt);
        }
        ctx.ui_time_seconds += real_dt;
        ctx.game_menu.time_seconds = ctx.ui_time_seconds;
        ctx.journal_state.time_seconds = ctx.ui_time_seconds;
        if (ctx.game_menu.active() &&
            ctx.game_menu.screen == dao::ui::GameMenuScreen::Inventory) {
          auto& inventory_state = ctx.inventory_menu_state;
          inventory_state.time_seconds = ctx.ui_time_seconds;
          // DisplayTooltip InitialDelay: show the floating tooltip once the
          // pointer rested 0.2 s on an item host, then mark the overlay dirty.
          if (!inventory_state.tooltip_shown && inventory_state.hover_since >= 0.0 &&
              inventory_state.tooltip_host >= 0 &&
              inventory_state.time_seconds - inventory_state.hover_since >= 0.2) {
            inventory_state.tooltip_shown = true;
            ctx.ui_dirty = true;
          }
        }
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
        if (ctx.cut_audio) {
          double listener_x = ctx.player_x;
          double listener_y = ctx.player_y;
          double listener_z = ctx.player_z;
          double right_x = std::cos(ctx.cam_yaw);
          double right_y = -std::sin(ctx.cam_yaw);
          double right_z = 0.0;
          if (ctx.cut_sample.has_value()) {
            listener_x = ctx.cut_sample->camera_position[0];
            listener_y = ctx.cut_sample->camera_position[1];
            listener_z = ctx.cut_sample->camera_position[2];
            const auto right = rotate_vector(ctx.cut_sample->camera_orientation,
                                             {1.0, 0.0, 0.0});
            right_x = right[0];
            right_y = right[1];
            right_z = right[2];
          }
          const bool cut_active =
              ctx.cut_playback || ctx.dialogue_cut_active || ctx.script_cut_playback;
          ctx.cut_audio->update_soundscape(real_dt, listener_x, listener_y, listener_z,
                                           right_x, right_y, right_z, cut_active,
                                           ctx.player_body.combat_stance);
        }
#endif
        drain_script_requests();
        if (ctx.game_menu.active()) {
          // Clear any relative camera-look mode left over from gameplay;
          // the menus use the absolute cursor delivered in event coords.
          if (SDL_GetRelativeMouseMode()) {
            SDL_SetRelativeMouseMode(SDL_FALSE);
          }
          if (ctx.game_menu.screen == dao::ui::GameMenuScreen::Saving) {
            ctx.saving_remaining -= real_dt;
            if (ctx.saving_remaining <= 0.0) {
              ctx.game_menu.screen = dao::ui::GameMenuScreen::None;
              ctx.reset_menu_input();
              ctx.ui_dirty = true;
              std::printf("menu: saving finished, resuming gameplay\n");
              std::fflush(stdout);
            }
          }
          // The game is paused behind every menu screen (including the
          // Saving game... banner): no player/actor/camera simulation runs.
          ctx.forward = ctx.backward = ctx.strafe_left = ctx.strafe_right = false;
          ctx.up = ctx.down = ctx.boost = ctx.turn_left = ctx.turn_right = ctx.tilt_up = ctx.tilt_down = false;
          ctx.mouse_look = false;
          interact_requested = false;
          dt = 0.0;
        } else {
          ctx.elapsed_play_seconds += real_dt;
        }
        // RollOver_mc is a 10-frame 60 fps tween (frames 0..9, ~0.15 s):
        // mouse hover and FocusManager focus each drive the button's playhead
        // forward while active and backward when left (RollOver.as
        // PlayForward/PlayBackward; FocusItem NavigateOn/NavigateOff).
        if (ctx.game_menu.active() && ctx.game_menu.screen == dao::ui::GameMenuScreen::Pause) {
          const double toolbar_step = real_dt / (9.0 / 60.0);
          for (std::size_t index = 0; index < ctx.game_menu.pause_rollover.size(); ++index) {
            const bool active = static_cast<int>(index) == ctx.game_menu.pause_hover ||
                                static_cast<int>(index) == ctx.game_menu.pause_focus;
            const double target = active ? 1.0 : 0.0;
            double& progress = ctx.game_menu.pause_rollover[index];
            const double before = progress;
            if (progress < target) {
              progress = std::min(target, progress + toolbar_step);
            } else if (progress > target) {
              progress = std::max(target, progress - toolbar_step);
            }
            (void)before;
          }
        }
        if (ctx.game_menu.active() &&
            (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
             ctx.game_menu.screen == dao::ui::GameMenuScreen::LoadSelect)) {
          const double step = real_dt / (9.0 / 60.0);
          auto& save_state = ctx.save_menu_state;
          for (std::size_t index = 0; index < save_state.button_rollover.size(); ++index) {
            const double target =
                static_cast<int>(index) == save_state.hover_button ? 1.0 : 0.0;
            double& progress = save_state.button_rollover[index];
            if (progress < target) {
              progress = std::min(target, progress + step);
            } else if (progress > target) {
              progress = std::max(target, progress - step);
            }
          }
          for (std::size_t index = 0; index < save_state.row_rollover.size(); ++index) {
            const double target =
                static_cast<int>(index) == save_state.hover_row ? 1.0 : 0.0;
            double& progress = save_state.row_rollover[index];
            if (progress < target) {
              progress = std::min(target, progress + step);
            } else if (progress > target) {
              progress = std::max(target, progress - step);
            }
          }
          // Hover animation lives in the GPU quad layer; no full UI redraw.
        }
        if (ctx.game_menu.active() &&
            (ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName ||
             ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup ||
             ctx.game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm)) {
          const double step = real_dt / (9.0 / 60.0);
          for (std::size_t index = 0; index < ctx.game_menu.modal_rollover.size(); ++index) {
            const double target =
                static_cast<int>(index) == ctx.game_menu.modal_hover ? 1.0 : 0.0;
            double& progress = ctx.game_menu.modal_rollover[index];
            if (progress < target) {
              progress = std::min(target, progress + step);
            } else if (progress > target) {
              progress = std::max(target, progress - step);
            }
          }
        }
        if (ctx.game_menu.active() &&
            (ctx.ui_dirty ||
             ((ctx.game_menu.screen == dao::ui::GameMenuScreen::SaveName ||
               ctx.game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup) &&
              ctx.last_caret_phase != static_cast<int>(ctx.ui_time_seconds * 2.0)))) {
          ctx.redraw_ui_overlay();
        }
        // Finished line cuts keep the clock running (CutscenePlayer holdAtEnd
        // advances accumulator/clock beyond CutsceneRunTime), so pose_<N>
        // looping clips and ambient NPC loops keep animating while replies are
        // chosen. The single empty reply chains advance here too.
        // A conversation chain queued by --opening-talk/--opening-talk-next
        // advances when the previous conversation has fully closed; Human
        // Noble uses this to follow Teyrn Bryce's opening conversation (which
        // contains both bhn100cs_intro and 26080) with Duncan's introduction.
        if (ctx.dialogue.active()) {
          ctx.drain_automatic_lines();
        } else if (!ctx.dialogue_cut_active && !ctx.dialogue_camera_active && !ctx.game_menu.active() &&
                   !ctx.cut_playback && !ctx.pending_opening_talks.empty()) {
          ctx.start_next_opening_talk();
        }
        const bool has_cut_scene = ctx.cut_playback && ctx.cut_scene_data.has_value();
        const bool has_dialogue_camera = ctx.dialogue_camera_active && ctx.dialogue.active();
        if (has_cut_scene || has_dialogue_camera) {
          if (ctx.dialogue.active() || ctx.dialogue_cut_active || ctx.dialogue_camera_active) {
            ctx.dialogue_ui_time += dt;
          }
          update_hud_hover();
          const double draw_begin = ctx.now_ms();
          static double prof_cut_sample_ms = 0.0, prof_cut_lookat_ms = 0.0, prof_cut_refresh_ms = 0.0;
          static int prof_cut_frames = 0;
          std::array<double, 3> eye_render{};
          std::array<double, 3> target_render{};
          double fov_degrees = 45.0;
          double previous_time = ctx.cut_play_time;
          bool wrapped = false;
          if (has_cut_scene) {
            if (ctx.dialogue_cut_active) {
              if (!ctx.dialogue_cut_ended) {
                ctx.cut_play_time += dt;
                if (ctx.dialogue_cut_duration > 0.0 && ctx.cut_play_time >= ctx.dialogue_cut_duration) {
                  ctx.cut_play_time = ctx.dialogue_cut_duration;
                  ctx.dialogue_cut_ended = true;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (ctx.cut_audio) {
                    ctx.cut_audio->stop();
                  }
#endif
                  ctx.finish_dialogue_line();
                }
              } else {
                // CutscenePlayer holdAtEnd: the finished line cut keeps its
                // accumulator advancing past CutsceneRunTime; pose_<N> loops
                // (all flags 0 / looping in .dlb) and ambient NPC loops keep
                // playing while replies are offered. The camera curves hold
                // their final keys.
                ctx.cut_play_time += dt;
              }
            } else {
              ctx.cut_play_time += dt;
              if (ctx.cut_scene_data->duration > 0.0 &&
                  ctx.cut_play_time > ctx.cut_scene_data->duration) {
                if (ctx.script_cut_playback) {
                  // Script-requested intro cut: settle the final frame, run
                  // its EndScript, then advance at the top of the next frame
                  // (next queued cut or gameplay).
                  ctx.cut_play_time = ctx.cut_scene_data->duration;
                  ctx.finish_standalone_cut();
                  ctx.script_cut_advance_pending = true;
                } else if (ctx.cut_once) {
                  // New-game intro pass: finish this cut and return instead of
                  // looping it; the host then starts the next pass.
                  ctx.cut_play_time = ctx.cut_scene_data->duration;
                  ctx.finish_standalone_cut();
                  ctx.running = false;
                } else {
                  ctx.cut_play_time = 0.0;
                  wrapped = true;
                  ctx.reset_cut_lookat();
                  ctx.cut_voice_triggered.clear();
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
                  if (ctx.cut_audio) {
                    ctx.cut_audio->stop();
                  }
                  ctx.cut_movie_overlay.stop_audio(ctx.cut_audio.get());
#endif
                  ctx.cut_play_last_line = 0;
                }
              }
            }
            ctx.cut_time = ctx.cut_play_time;
            auto cut_t0 = std::chrono::steady_clock::now();
            ctx.cut_sample = dao::world::sample_playback(
                *ctx.cut_scene_data, ctx.cut_play_time, ctx.cut_has_stage ? &*ctx.cut_stage_data : nullptr,
                ctx.cut_stage_placement, ctx.cut_ground_height, ctx.cut_actor_height,
                ctx.conversation_turn_offset);
            {
              const auto t = std::chrono::steady_clock::now();
              prof_cut_sample_ms += std::chrono::duration<double, std::milli>(t - cut_t0).count();
              cut_t0 = t;
            }
            ctx.simulate_lookat_to(ctx.cut_play_time);
            {
              const auto t = std::chrono::steady_clock::now();
              prof_cut_lookat_ms += std::chrono::duration<double, std::milli>(t - cut_t0).count();
              cut_t0 = t;
            }
            ctx.refresh_cut_bodies_final(*ctx.cut_sample, ctx.cut_play_time);
            {
              const auto t = std::chrono::steady_clock::now();
              prof_cut_refresh_ms += std::chrono::duration<double, std::milli>(t - cut_t0).count();
            }
            const auto cut_to_render = [](const std::array<double, 3>& value) {
              return std::array<double, 3>{value[0], value[2], -value[1]};
            };
            eye_render = cut_to_render(ctx.cut_sample->camera_position);
            const auto cut_forward =
                rotate_vector(ctx.cut_sample->camera_orientation, {0.0, 1.0, 0.0});
            target_render = cut_to_render(
                {ctx.cut_sample->camera_position[0] + cut_forward[0] * 10.0,
                 ctx.cut_sample->camera_position[1] + cut_forward[1] * 10.0,
                 ctx.cut_sample->camera_position[2] + cut_forward[2] * 10.0});
            fov_degrees = ctx.cut_sample->camera_fov > 0.0 ? ctx.cut_sample->camera_fov : 45.0;
          } else {
            for (auto& actor : ctx.animated_actors) {
              actor->advance_animation(dt);
            }
            if (ctx.player_body.active) {
              const double body_x = ctx.controlled_tag.empty() ? ctx.player_x : ctx.hero_x;
              const double body_y = ctx.controlled_tag.empty() ? ctx.player_y : ctx.hero_y;
              const double body_z = ctx.controlled_tag.empty() ? ctx.player_z : ctx.hero_z;
              const double body_yaw = ctx.controlled_tag.empty() ? ctx.player_yaw : ctx.hero_yaw;
              const double half_yaw = 0.5 * body_yaw;
              ctx.player_body.set_pose({body_x, body_y, body_z},
                                   {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)});
              ctx.player_body.advance_animation(
                  dt, ctx.controlled_tag.empty() ? false : ctx.hero_moving, ctx.jogging);
            }
            const auto pose = ctx.dialogue_camera_pose();
            eye_render = {pose[0], pose[2], -pose[1]};
            target_render = {pose[3], pose[5], -pose[4]};
            fov_degrees = pose[6];
          }
          const double cut_aspect = static_cast<double>(ctx.render_width) / ctx.render_height;
          const double cut_fov = std::clamp(
              (fov_degrees / cut_aspect) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
          const auto cut_view = make_look_at(eye_render, target_render, ctx.world_up);
          const auto cut_projection = Mat4::multiply(
              make_perspective(cut_fov, cut_aspect, ctx.near_plane, ctx.far_plane), cut_view);
          sync_menu_backdrop();
          ctx.draw_scene(cut_projection, eye_render, target_render);
          if (std::getenv("DAO_DRAW_PROFILE") != nullptr && ++prof_cut_frames % 120 == 0) {
            std::fprintf(stderr,
                         "cut profile: sample_playback %.2f lookat %.2f refresh_bodies %.2f ms\n",
                         prof_cut_sample_ms / 120.0, prof_cut_lookat_ms / 120.0,
                         prof_cut_refresh_ms / 120.0);
            prof_cut_sample_ms = prof_cut_lookat_ms = prof_cut_refresh_ms = 0.0;
          }
          bool cut_movie_drawn = false;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
          cut_movie_drawn = ctx.cut_movie_overlay.update(
              ctx.root, *ctx.cut_scene_data, ctx.cut_play_time, ctx.backend, ctx.cut_audio.get(),
              ctx.render_width, ctx.render_height);
#endif

          if (has_cut_scene) {
          const dao::world::ActorSample* line_actor = nullptr;
          for (const auto& candidate : ctx.cut_sample->actors) {
            if (candidate.speak_strref != 0) {
              line_actor = &candidate;
              break;
            }
          }
          if (line_actor != nullptr &&
              static_cast<std::size_t>(line_actor - ctx.cut_sample->actors.data()) <
                  ctx.cut_scene_data->actors.size()) {
            const std::string line_text = ctx.cut_line_text(line_actor->speak_strref);
            if (line_actor->speak_strref != ctx.cut_play_last_line) {
              std::printf("cut line %s strref=%d \"%s\"\n", line_actor->tag.c_str(),
                          line_actor->speak_strref, line_text.c_str());
              std::fflush(stdout);
              ctx.cut_play_last_line = line_actor->speak_strref;
            }
            if (!ctx.dialogue.active() && ctx.cut_subtitles && !line_text.empty()) {
              draw_cut_subtitle_overlay(ctx.backend, ctx.cut_play_subtitles, ctx.render_width, ctx.render_height,
                                        line_text, ctx.supersample, ctx.overlay_face.get());
            }
          } else {
            ctx.cut_play_last_line = 0;
          }
          // Engine RenderFrame::RenderMovieFrame draws only the movie while a
          // Bink PlayMovie is playing; framebuffer effects (da_colorfade on
          // bhn100cs_intro 0-5.2 s) are not applied over it.
          if (!cut_movie_drawn) {
            draw_cut_fade_overlay(ctx.backend, ctx.cut_play_fade, ctx.render_width, ctx.render_height,
                                  ctx.cut_sample->fade_active, ctx.cut_sample->fade_colour);
          }
          if (ctx.dialogue.active() && !ctx.no_hud) {
            const bool show_choices = !ctx.dialogue_cut_active || ctx.dialogue_cut_ended;
            const bool line_visible =
                !(ctx.subtitles_level <= 0 && ctx.dialogue_line_has_vo) ||
                (ctx.dialogue_reveal_at >= 0.0 && ctx.dialogue_ui_time >= ctx.dialogue_reveal_at);
            draw_dialogue_overlay(ctx.backend, ctx.dialogue_meshes, ctx.width, ctx.height, ctx.dialogue, 1,
                                  ctx.overlay_face.get(), show_choices, line_visible);
          }
          if (ctx.cut_hud_visible && ctx.cut_scene_data.has_value() && ctx.cut_sample.has_value()) {
            const double hud_duration =
                ctx.dialogue_cut_active ? ctx.dialogue_cut_duration : ctx.cut_scene_data->duration;
            draw_cut_debug_hud(ctx.backend, ctx.cut_play_hud, ctx.render_width, ctx.render_height,
                               ctx.active_cut_name, *ctx.cut_scene_data, *ctx.cut_sample,
                               ctx.cut_play_time, hud_duration, ctx.supersample, ctx.overlay_face.get());
          }
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
          if (ctx.cut_audio) {
            for (std::size_t actor_index = 0; actor_index < ctx.cut_scene_data->actors.size();
                 ++actor_index) {
              const auto& actor = ctx.cut_scene_data->actors[actor_index];
              for (std::size_t track_index = 0; track_index < actor.tracks.size();
                   ++track_index) {
                const auto& track = actor.tracks[track_index];
                if (track.type_id != 31 || track.sound.empty()) {
                  continue;
                }
                const auto key = std::make_pair(actor_index, track_index);
                if (ctx.cut_voice_triggered.count(key) != 0) {
                  continue;
                }
                const bool crossed = wrapped
                                         ? (track.start <= ctx.cut_play_time + 1e-6)
                                         : (track.start <= ctx.cut_play_time + 1e-6 &&
                                            track.start >= previous_time - 1e-6);
                if (!crossed) {
                  continue;
                }
                ctx.cut_voice_triggered.insert(key);
                const bool cut_bed = track.start <= 0.05 && track.end - track.start >= 5.0;
                ctx.cut_audio->play_cut_sound(track.sound, false, cut_bed);
                std::printf("cut sound %s t=%.2f '%s'\n", track.name.c_str(), track.start,
                            track.sound.c_str());
                std::fflush(stdout);
              }
            }
            for (std::size_t actor_index = 0; actor_index < ctx.cut_scene_data->actors.size();
                 ++actor_index) {
              const auto& actor = ctx.cut_scene_data->actors[actor_index];
              for (std::size_t track_index = 0; track_index < actor.tracks.size();
                   ++track_index) {
                const auto& track = actor.tracks[track_index];
                if (track.type_id != 23 || track.no_vo_in_game != 0 || track.strref == 0) {
                  continue;
                }
                const auto key = std::make_pair(actor_index, track_index);
                if (ctx.cut_voice_triggered.count(key) != 0) {
                  continue;
                }
                const auto [group, offset] = ctx.facial_group(track);
                if (group.empty()) {
                  continue;
                }
                const double trigger = track.start + offset;
                const bool crossed =
                    wrapped
                        ? (trigger <= ctx.cut_play_time + 1e-6)
                        : (trigger <= ctx.cut_play_time + 1e-6 &&
                           trigger >= previous_time - 1e-6);
                if (!crossed) {
                  continue;
                }
                ctx.cut_voice_triggered.insert(key);
                // Pre-rendered movies carry a silent Bink audio track (measured
                // -91 dB); cut dialogue VO always comes from the VO FSB banks
                // and plays alongside the movie and the area soundscape.
                const std::string cache_key = track.vo_bank + "\n" + group;
                auto cached = ctx.cut_voice_pcm.find(cache_key);
                if (cached == ctx.cut_voice_pcm.end()) {
                  cached = ctx.cut_voice_pcm
                               .emplace(cache_key,
                                        decode_voice_sample(ctx.root, track.vo_bank, group))
                               .first;
                }
                if (!cached->second.empty()) {
                  ctx.cut_audio->play(cached->second);
                  int peak = 0;
                  for (const auto sample : cached->second) {
                    peak = std::max(peak, std::abs(static_cast<int>(sample)));
                  }
                  std::printf("cut voice %s/%s frames=%zu peak=%d\n", track.vo_bank.c_str(),
                              group.c_str(), cached->second.size() / 2, peak);
                  std::fflush(stdout);
                }
              }
            }
            // Animation `.evt` sound events (event id 20): a cut actor's
            // animated clip (e.g. the dog's c_dog.com_cavort bark) fires a
            // sound event path at a clip time even when the cut has no VO.
            if (ctx.cut_sample.has_value()) {
              if (wrapped || ctx.active_cut_name != cut_anim_last_cut) {
                cut_anim_triggered_sounds.clear();
                cut_anim_prev_clip_time.clear();
                cut_anim_last_cut = ctx.active_cut_name;
                if (std::getenv("DAO_AUDIO_DEBUG") != nullptr) {
                  std::printf("cut anim sample actors=%zu\n", ctx.cut_sample->actors.size());
                  for (std::size_t debug_actor = 0;
                       debug_actor < ctx.cut_sample->actors.size(); ++debug_actor) {
                    const auto& debug_clips = ctx.cut_sample->actors[debug_actor].clips;
                    std::printf("cut anim actor %zu clips=%zu\n", debug_actor,
                                debug_clips.size());
                    for (const auto& debug_clip : debug_clips) {
                      std::printf("  clip track=%d '%s' t=%.3f w=%.2f\n",
                                  debug_clip.track_index, debug_clip.clip.c_str(),
                                  debug_clip.clip_time, debug_clip.weight);
                    }
                  }
                }
              }
              const auto sound_events_for = [&](const std::string& clip_name) {
                auto found = cut_anim_sound_cache.find(clip_name);
                if (found != cut_anim_sound_cache.end()) {
                  return std::cref(found->second);
                }
                std::vector<std::pair<double, std::string>> events;
                const std::string evt_name = cut_clip_event_resource(clip_name);
                const auto resolution = ctx.manager.resolve(evt_name);
                if (!resolution.missing() && resolution.winner.has_value()) {
                  try {
                    const auto payload = dao::content::read_entry_payload(
                        ctx.manager.root() / resolution.winner->container,
                        resolution.winner->name);
                    const auto parsed = dao::world::parse_evt(payload, evt_name);
                    for (const auto& evt_event : parsed.events) {
                      if (evt_event.id == 20 && !evt_event.value.empty()) {
                        events.emplace_back(evt_event.time, evt_event.value);
                      }
                    }
                    if (std::getenv("DAO_AUDIO_DEBUG") != nullptr) {
                      std::printf("cut anim evt clip=%s resource=%s sounds=%zu\n",
                                  clip_name.c_str(), evt_name.c_str(), events.size());
                    }
                  } catch (const std::exception& error) {
                    if (std::getenv("DAO_AUDIO_DEBUG") != nullptr) {
                      std::printf("cut anim evt error clip=%s resource=%s: %s\n",
                                  clip_name.c_str(), evt_name.c_str(), error.what());
                    }
                  }
                } else if (std::getenv("DAO_AUDIO_DEBUG") != nullptr) {
                  std::printf("cut anim evt missing clip=%s resource=%s\n",
                              clip_name.c_str(), evt_name.c_str());
                }
                return std::cref(cut_anim_sound_cache.emplace(clip_name, std::move(events))
                                     .first->second);
              };
              for (std::size_t actor_index = 0; actor_index < ctx.cut_sample->actors.size();
                   ++actor_index) {
                const auto& actor_sample = ctx.cut_sample->actors[actor_index];
                for (const auto& clip : actor_sample.clips) {
                  if (clip.weight <= 0.0 || clip.clip.empty()) {
                    continue;
                  }
                  const auto key =
                      std::make_tuple(actor_index, clip.track_index, clip.clip);
                  const double current = clip.clip_time;
                  auto previous_it = cut_anim_prev_clip_time.find(key);
                  double previous =
                      previous_it == cut_anim_prev_clip_time.end() ? current : previous_it->second;
                  if (current < previous - 1e-6) {
                    // Clip restarted inside a looping/re-used actor slot.
                    for (auto it = cut_anim_triggered_sounds.begin();
                         it != cut_anim_triggered_sounds.end();) {
                      if (std::get<0>(*it) == actor_index &&
                          std::get<1>(*it) == clip.track_index &&
                          std::get<2>(*it) == clip.clip) {
                        it = cut_anim_triggered_sounds.erase(it);
                      } else {
                        ++it;
                      }
                    }
                    previous = 0.0;
                  }
                  const auto& events = sound_events_for(clip.clip).get();
                  for (std::size_t event_index = 0; event_index < events.size();
                       ++event_index) {
                    const double event_time = events[event_index].first;
                    if (event_time <= previous + 1e-6 ||
                        event_time > current + 1e-6) {
                      continue;
                    }
                    const auto triggered_key =
                        std::make_tuple(actor_index, clip.track_index, clip.clip,
                                        static_cast<int>(event_index));
                    if (!cut_anim_triggered_sounds.insert(triggered_key).second) {
                      continue;
                    }
                    ctx.cut_audio->play_cut_sound(events[event_index].second, false, false);
                    if (std::getenv("DAO_AUDIO_DEBUG") != nullptr) {
                      std::printf(
                          "cut anim sound actor=%zu clip=%s clip_t=%.3f t=%.3f '%s'\n",
                          actor_index, clip.clip.c_str(), current, ctx.cut_play_time,
                          events[event_index].second.c_str());
                      std::fflush(stdout);
                    }
                  }
                  cut_anim_prev_clip_time[key] = current;
                }
              }
            }
          }
#endif
          } else if (ctx.dialogue.active() && !ctx.no_hud) {
            const bool line_visible =
                !(ctx.subtitles_level <= 0 && ctx.dialogue_line_has_vo) ||
                (ctx.dialogue_reveal_at >= 0.0 && ctx.dialogue_ui_time >= ctx.dialogue_reveal_at);
            draw_dialogue_overlay(ctx.backend, ctx.dialogue_meshes, ctx.width, ctx.height, ctx.dialogue, 1,
                                  ctx.overlay_face.get(), true, line_visible);
          }
          ctx.draw_ui_overlay();
          if (ctx.presenting) {
            const double resolve_begin = ctx.now_ms();
            ctx.backend.resolve();
            ctx.section_resolve += ctx.now_ms() - resolve_begin;
            ++ctx.frame;
            ctx.finish_frame();
            continue;
          }
          ctx.section_draw += ctx.now_ms() - draw_begin;
          const double resolve_begin = ctx.now_ms();
          auto live = ctx.backend.resolve();
          ctx.section_resolve += ctx.now_ms() - resolve_begin;
          if (ctx.dump_every > 0 && ctx.frame % ctx.dump_every == 0) {
            char name[512];
            std::snprintf(name, sizeof(name), "native/build/scratch/seq_%04d.bmp", ctx.frame);
            write_bmp(live, name);
          }
          SDL_UpdateTexture(ctx.texture, nullptr, live.rgba.data(), ctx.width * 4);
          SDL_RenderClear(ctx.renderer);
          SDL_RenderCopy(ctx.renderer, ctx.texture, nullptr, nullptr);
          SDL_RenderPresent(ctx.renderer);
          ++ctx.frame;
          if (!ctx.output.empty() && ctx.frames > 0 && ctx.frame == ctx.frames) {
            write_bmp(live, ctx.output);
          }
          ctx.finish_frame();
          continue;
        }
        ctx.player_moving = false;
        {
          const auto advance_begin = std::chrono::steady_clock::now();
          for (auto& actor : ctx.animated_actors) {
            actor->advance_animation(dt);
          }
          static double prof_advance_ms = 0.0;
          static int prof_advance_frames = 0;
          if (std::getenv("DAO_DRAW_PROFILE") != nullptr) {
            prof_advance_ms +=
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - advance_begin)
                    .count();
            if (++prof_advance_frames % 120 == 0) {
              std::fprintf(stderr, "advance profile: actors %.2f ms\n", prof_advance_ms / 120.0);
              prof_advance_ms = 0.0;
            }
          }
        }

        const double turn_rate = 1.9;  // radians per second
        const double tilt_rate = 1.2;  // radians per second
        ctx.cam_yaw += ((ctx.turn_right ? 1.0 : 0.0) - (ctx.turn_left ? 1.0 : 0.0)) * turn_rate * dt;
        ctx.cam_pitch += ((ctx.tilt_down ? 1.0 : 0.0) - (ctx.tilt_up ? 1.0 : 0.0)) * tilt_rate * dt;
        ctx.cam_pitch = std::clamp(ctx.cam_pitch, -1.35, 1.35);

        const double move_forward = (ctx.forward ? 1.0 : 0.0) - (ctx.backward ? 1.0 : 0.0) +
                                    (ctx.auto_forward ? 1.0 : 0.0);
        const double move_side = (ctx.strafe_right ? 1.0 : 0.0) - (ctx.strafe_left ? 1.0 : 0.0);
        const double lift = (ctx.up ? 1.0 : 0.0) - (ctx.down ? 1.0 : 0.0);

        {
          if (const char* mouse_override = std::getenv("DAO_MOUSE")) {
            int mouse_x = 0;
            int mouse_y = 0;
            if (std::sscanf(mouse_override, "%d,%d", &mouse_x, &mouse_y) == 2) {
              ctx.hover_mouse_x = mouse_x;
              ctx.hover_mouse_y = mouse_y;
              ctx.hover_mouse_valid = true;
            }
          } else {
            int mouse_x = 0;
            int mouse_y = 0;
            SDL_GetMouseState(&mouse_x, &mouse_y);
            int window_width = ctx.width;
            int window_height = ctx.height;
            if (ctx.window != nullptr) {
              SDL_GetWindowSize(ctx.window, &window_width, &window_height);
            }
            ctx.hover_mouse_valid = window_width > 0 && window_height > 0 && mouse_x >= 0 &&
                                mouse_y >= 0 && mouse_x < window_width &&
                                mouse_y < window_height;
            if (ctx.hover_mouse_valid) {
              ctx.hover_mouse_x = mouse_x * ctx.render_width / window_width;
              ctx.hover_mouse_y = mouse_y * ctx.render_height / window_height;
            }
          }
        }

        update_hud_hover();
        const double draw_begin = ctx.now_ms();
        static double prof_pick_ms = 0.0, prof_walk_scene_ms = 0.0, prof_post_ms = 0.0;
        auto prof_last = std::chrono::steady_clock::now();
        const auto prof_mark = [&](double& acc) {
          const auto sample_now = std::chrono::steady_clock::now();
          acc += std::chrono::duration<double, std::milli>(sample_now - prof_last).count();
          prof_last = sample_now;
        };
        if (ctx.fly_mode) {
          // Free camera: forward follows the look direction (Y-up render space),
          // right is its cross with world up, Q/E slide along world up.
          const double cp = std::cos(ctx.cam_pitch);
          const std::array<double, 3> look{
              cp * std::sin(ctx.cam_yaw), -std::sin(ctx.cam_pitch), -cp * std::cos(ctx.cam_yaw)};
          // Right of the look direction in the Y-up render space: yaw 0 looks
          // along -z, so right is +x.
          const std::array<double, 3> right{std::cos(ctx.cam_yaw), 0.0, std::sin(ctx.cam_yaw)};
          const double step = ctx.fly_speed * (ctx.boost ? 4.0 : 1.0) * dt;
          for (int axis = 0; axis < 3; ++axis) {
            ctx.fly_eye[axis] += look[axis] * move_forward * step + right[axis] * move_side * step;
          }
          ctx.fly_eye[1] += lift * step;
          const std::array<double, 3> look_target{ctx.fly_eye[0] + look[0], ctx.fly_eye[1] + look[1],
                                                  ctx.fly_eye[2] + look[2]};
          ctx.player_body.advance_animation(dt, false, ctx.jogging);
          ctx.hover_glow_tag.clear();
          sync_menu_backdrop();
          ctx.draw_scene(ctx.build_view(ctx.fly_eye, look_target), ctx.fly_eye, look_target);
        } else {
          if (ctx.dialogue.active()) {
            interact_requested = false;
          }
          if (interact_requested && !ctx.dialogue.active()) {
            interact_requested = false;
            const auto distance_to_bounds = [](const std::array<float, 3>& minimum,
                                               const std::array<float, 3>& maximum, double x,
                                               double y) {
              double dx = 0.0;
              double dy = 0.0;
              if (x < minimum[0]) {
                dx = minimum[0] - x;
              } else if (x > maximum[0]) {
                dx = x - maximum[0];
              }
              if (y < minimum[1]) {
                dy = minimum[1] - y;
              } else if (y > maximum[1]) {
                dy = y - maximum[1];
              }
              return std::sqrt(dx * dx + dy * dy);
            };
            int nearest_door = -1;
            int nearest_prop = -1;
            double nearest_distance = 3.5;
            for (std::size_t index = 0; index < ctx.doors.size(); ++index) {
              const auto& door = ctx.doors[index];
              if (!door.useable) {
                continue;
              }
              const double d = distance_to_bounds(door.bounds_min, door.bounds_max, ctx.player_x,
                                                  ctx.player_y);
              if (d < nearest_distance) {
                nearest_distance = d;
                nearest_door = static_cast<int>(index);
                nearest_prop = -1;
              }
            }
            for (std::size_t index = 0; index < ctx.interactable_props.size(); ++index) {
              const auto& prop = ctx.interactable_props[index];
              if (!prop.useable) {
                continue;
              }
              const double d = distance_to_bounds(prop.bounds_min, prop.bounds_max, ctx.player_x,
                                                  ctx.player_y);
              if (d < nearest_distance) {
                nearest_distance = d;
                nearest_prop = static_cast<int>(index);
                nearest_door = -1;
              }
            }
            if (nearest_door >= 0) {
              auto& door = ctx.doors[static_cast<std::size_t>(nearest_door)];
              if (door.locked) {
                if (door.key_required) {
                  std::printf("door %s is locked (requires key)\n", door.tag.c_str());
                } else {
                  std::printf("door %s is locked (pick lock level %d)\n", door.tag.c_str(),
                              door.pick_lock);
                }
              } else {
                door.open = !door.open;
                door.moving = true;
                door.clip_time = 0.0;
                if (ctx.walk_body && ctx.walk_body->world) {
                  if (door.open) {
                    for (const auto id : door.collision_bodies) {
                      ctx.walk_body->world->remove_body(id);
                    }
                    door.collision_bodies.clear();
                  } else {
                    door.collision_bodies = dao::physics::add_placeable_collision_bodies(
                        *ctx.walk_body->world, door.collision, false);
                  }
                }
                std::printf("door %s %s\n", door.tag.c_str(),
                            door.open ? "opened" : "closed");
                std::fflush(stdout);
                std::vector<dao::content::ConversationRequest> placeable_conversations;
                const auto requested = fire_placeable_use(
                    ctx.manager, ctx.area, door.object_index, ctx.area.tag.value_or(ctx.area_name),
                    ctx.player_template, ctx.plot_state, &ctx.module_variables,
                    &placeable_conversations, ctx.script_objects, ctx.script_state);
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && ctx.transition != nullptr) {
                    ctx.transition->requested = true;
                    ctx.transition->area = request.area;
                    ctx.transition->waypoint = request.waypoint;
                    ctx.running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
                for (const auto& conversation : placeable_conversations) {
                  if (ctx.dialogue.active() || ctx.dialogue_cut_active ||
                      ctx.dialogue_camera_active) {
                    std::printf("    placeable conversation skipped while a conversation is active\n");
                    break;
                  }
                  const AreaObject* speaker = nullptr;
                  for (const std::string& tag : {conversation.target, conversation.initiator}) {
                    if (tag.empty()) {
                      continue;
                    }
                    for (const auto* candidate : ctx.creatures) {
                      if (candidate != nullptr && candidate->tag.has_value() &&
                          lower_text(*candidate->tag) == lower_text(tag)) {
                        speaker = candidate;
                        break;
                      }
                    }
                    if (speaker != nullptr) {
                      break;
                    }
                  }
                  if (speaker == nullptr) {
                    std::printf("    placeable conversation target '%s' not placed in area\n",
                                conversation.target.c_str());
                    continue;
                  }
                  std::printf("    placeable conversation: speaker=%s%s%s\n",
                              speaker->tag.value_or("").c_str(),
                              conversation.dialog.empty() ? "" : " conversation=",
                              conversation.dialog.c_str());
                  ctx.start_talk_with(*speaker, conversation.dialog);
                  break;
                }
              }
              std::fflush(stdout);
            } else if (nearest_prop >= 0) {
              const auto& prop = ctx.interactable_props[static_cast<std::size_t>(nearest_prop)];
              if (prop.locked) {
                std::printf("%s is locked\n", prop.tag.c_str());
              } else {
                std::printf("used %s\n", prop.tag.c_str());
                std::fflush(stdout);
                std::vector<dao::content::ConversationRequest> placeable_conversations;
                const auto requested = fire_placeable_use(
                    ctx.manager, ctx.area, prop.object_index, ctx.area.tag.value_or(ctx.area_name),
                    ctx.player_template, ctx.plot_state, &ctx.module_variables,
                    &placeable_conversations, ctx.script_objects, ctx.script_state);
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && ctx.transition != nullptr) {
                    ctx.transition->requested = true;
                    ctx.transition->area = request.area;
                    ctx.transition->waypoint = request.waypoint;
                    ctx.running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
                for (const auto& conversation : placeable_conversations) {
                  if (ctx.dialogue.active() || ctx.dialogue_cut_active ||
                      ctx.dialogue_camera_active) {
                    std::printf("    placeable conversation skipped while a conversation is active\n");
                    break;
                  }
                  const AreaObject* speaker = nullptr;
                  for (const std::string& tag : {conversation.target, conversation.initiator}) {
                    if (tag.empty()) {
                      continue;
                    }
                    for (const auto* candidate : ctx.creatures) {
                      if (candidate != nullptr && candidate->tag.has_value() &&
                          lower_text(*candidate->tag) == lower_text(tag)) {
                        speaker = candidate;
                        break;
                      }
                    }
                    if (speaker != nullptr) {
                      break;
                    }
                  }
                  if (speaker == nullptr) {
                    std::printf("    placeable conversation target '%s' not placed in area\n",
                                conversation.target.c_str());
                    continue;
                  }
                  std::printf("    placeable conversation: speaker=%s%s%s\n",
                              speaker->tag.value_or("").c_str(),
                              conversation.dialog.empty() ? "" : " conversation=",
                              conversation.dialog.c_str());
                  ctx.start_talk_with(*speaker, conversation.dialog);
                  break;
                }
              }
              std::fflush(stdout);
            } else {
              std::printf("nothing to use\n");
              std::fflush(stdout);
            }
          }
          // Gait: default jog, Keypad / toggles a slower walk. Out of combat
          // speeds are apr_base Game_WalkSpeed/Game_RunSpeed (1.54 / 6.0 for
          // humans); in combat stance MovementController::GetSpeed uses
          // Game_CombatSpeed (4.66) or Game_CombatStrafeSpeed (3.5) while
          // hasMoveTarget is set near a locked combat target.
          const bool was_combat_strafing = ctx.player_body.combat_strafing;
          ctx.player_body.combat_strafing = false;
          ctx.player_body.combat_strafe_angle = 0.0;
          ctx.player_body.combat_strafe_right = false;
          bool target_lock_strafing = false;
          double lock_target_x = 0.0;
          double lock_target_y = 0.0;
          if (!target_lock_tag.empty() && target_lock_remaining > 0.0 &&
              ctx.player_body.combat_stance) {
            for (auto& object : ctx.area.objects) {
              if (object.kind != "creature" || !object.tag.has_value() ||
                  lower_text(*object.tag) != target_lock_tag) {
                continue;
              }
              if (!object.active.value_or(true) ||
                  (object.max_health.has_value() &&
                   object.max_health.value_or(0) > 0 && object.health.value_or(0) <= 0)) {
                break;
              }
              lock_target_x = object.position[0];
              lock_target_y = object.position[1];
              const double distance =
                  std::hypot(lock_target_x - ctx.player_x, lock_target_y - ctx.player_y);
              double target_space = 0.35;
              if (ActorBody* target_body = find_actor_body(target_lock_tag);
                  target_body != nullptr) {
                target_space = target_body->personal_space;
              }
              // CCCreature::IsWithinCombatApproachRange: target personal
              // space + own personal space + 1.5 slack (+0.25 once move-target
              // hasMoveTarget is active).
              const double range = 1.5 + ctx.player_body.personal_space +
                                   target_space + (was_combat_strafing ? 0.25 : 0.0);
              target_lock_strafing = distance <= range;
              break;
            }
          }
          double move_speed = ctx.jogging ? ctx.player_body.jog_speed : ctx.player_body.walk_speed;
          if (ctx.player_body.combat_stance) {
            const double combat_speed =
                target_lock_strafing
                    ? ctx.player_body.combat_strafe_speed
                    : (ctx.jogging ? ctx.player_body.combat_speed
                                   : ctx.player_body.combat_strafe_speed);
            if (combat_speed > 0.0) {
              move_speed = combat_speed;
            }
          }
          if (ctx.noclip) {
            // Debug noclip only: the character flies along the camera look vector
            // (including pitch), strafes, and climbs/descends with Space/Q, ignoring
            // collision and nav. Use/talk/area triggers still work off player_x/y.
            const double cp = std::cos(ctx.cam_pitch);
            const double fx = cp * std::sin(ctx.cam_yaw);
            const double fy = cp * std::cos(ctx.cam_yaw);
            const double fz = -std::sin(ctx.cam_pitch);
            const double rx = std::cos(ctx.cam_yaw);
            const double ry = -std::sin(ctx.cam_yaw);
            const double step = (ctx.boost ? 24.0 : 8.0) * dt;
            const double mx = fx * move_forward + rx * move_side;
            const double my = fy * move_forward + ry * move_side;
            const double mz = fz * move_forward + lift;
            if (mx != 0.0 || my != 0.0 || mz != 0.0) {
              ctx.player_x += mx * step;
              ctx.player_y += my * step;
              ctx.player_z += mz * step;
              if (std::hypot(mx, my) > 1e-6) {
                ctx.player_yaw = std::atan2(-mx, my);
              }
              ctx.player_moving = true;
              ctx.travelled += step * std::sqrt(mx * mx + my * my + mz * mz);
            }
          } else {
            const double dx =
                (std::sin(ctx.cam_yaw) * move_forward + std::cos(ctx.cam_yaw) * move_side) *
                move_speed * dt;
            const double dy =
                (std::cos(ctx.cam_yaw) * move_forward - std::sin(ctx.cam_yaw) * move_side) *
                move_speed * dt;
            if (!ctx.player_body.action_locks_movement && (dx != 0.0 || dy != 0.0)) {
              ctx.ensure_walk_body();
              const double step_length = std::hypot(dx, dy);
              const std::array<double, 3> direction{dx / step_length, dy / step_length, 0.0};
              // The nav grid is only a fallback for the null physics backend; with
              // Jolt the capsule itself decides what can be walked, including
              // sliding along walls instead of stopping at a nav-cell edge.
              if (ctx.navigation && !ctx.walk_body->collisions &&
                  !ctx.navigation->is_walkable(ctx.player_x + dx, ctx.player_y + dy)) {
                if (ctx.blocked == 0.0) {
                  std::printf(
                      "walk blocked: (%.2f, %.2f) is not walkable here (no nav cell) - press F "
                      "for the free camera\n",
                      ctx.player_x + dx, ctx.player_y + dy);
                }
                ctx.blocked += 1.0;
              } else {
                const auto before = ctx.walk_body->position();
                const auto after = ctx.walk_body->character->move(direction, move_speed, dt);
                const double moved = std::hypot(after[0] - before[0], after[1] - before[1]);
                // Face the direction the player asked for, not the tiny slide
                // vector: walking into a wall or prop should not snap the character
                // sideways (the original keeps the facing and slides along).
                // While a locked combat target is within approach range the
                // character keeps facing it and strafes (circles) along the
                // input direction instead.
                if (target_lock_strafing) {
                  const double face_x = lock_target_x - ctx.player_x;
                  const double face_y = lock_target_y - ctx.player_y;
                  const double face_len = std::hypot(face_x, face_y);
                  if (face_len > 1e-4) {
                    const double motion_x = dx / step_length;
                    const double motion_y = dy / step_length;
                    const double face_dx = face_x / face_len;
                    const double face_dy = face_y / face_len;
                    const double dot =
                        std::clamp(motion_x * face_dx + motion_y * face_dy, -1.0, 1.0);
                    ctx.player_body.combat_strafing = true;
                    ctx.player_body.combat_strafe_angle =
                        std::acos(dot) * (180.0 / std::acos(-1.0));
                    ctx.player_body.combat_strafe_right =
                        (motion_x * face_dy - motion_y * face_dx) > 0.0;
                    ctx.player_yaw = std::atan2(-face_x, face_y);
                  } else {
                    ctx.player_yaw = std::atan2(-dx, dy);
                  }
                } else {
                  ctx.player_yaw = std::atan2(-dx, dy);
                }
                if (moved > 1e-4) {
                  ctx.player_x = after[0];
                  ctx.player_y = after[1];
                  ctx.player_z = after[2];
                  ctx.player_moving = true;
                  ctx.travelled += moved;
                } else {
                  ctx.blocked += 1.0;
                }
              }
            }
          }
          if (ctx.controlled_tag.empty()) {
            ctx.hero_x = ctx.player_x;
            ctx.hero_y = ctx.player_y;
            ctx.hero_z = ctx.player_z;
            ctx.hero_yaw = ctx.player_yaw;
            ctx.hero_moving = ctx.player_moving;
            if (std::getenv("DAO_MOVE_DEBUG") != nullptr && ctx.frame % 10 == 0) {
              std::printf(
                  "move: frame=%d pos=(%.3f,%.3f) stance=%d lock=%d moving=%d strafe=%d "
                  "angle=%.0f right=%d target_lock=%s(%.1fs)\n",
                  ctx.frame, ctx.player_x, ctx.player_y,
                  ctx.player_body.combat_stance ? 1 : 0,
                  ctx.player_body.action_locks_movement ? 1 : 0,
                  ctx.player_moving ? 1 : 0,
                  ctx.player_body.combat_strafing ? 1 : 0,
                  ctx.player_body.combat_strafe_angle,
                  ctx.player_body.combat_strafe_right ? 1 : 0,
                  target_lock_tag.c_str(), target_lock_remaining);
              std::fflush(stdout);
            }
          } else {
            // Drive the selected party member's placed creature with the walk
            // capsule; the former leader follows the same nav-path/capsule
            // route as the companions (a bare straight-line step stopped at
            // door and doorway cells).
            const double half_yaw = 0.5 * ctx.player_yaw;
            for (auto& object : ctx.area.objects) {
              if (object.kind == "creature" && object.tag.has_value() &&
                  lower_text(*object.tag) == ctx.controlled_tag) {
                object.position = {ctx.player_x, ctx.player_y, ctx.player_z};
                object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
                break;
              }
            }
            if (!hero_follow_nav.character && ctx.walk_body && ctx.walk_body->world) {
              hero_follow_nav.character = ctx.walk_body->world->add_character(
                  walk_character_desc({ctx.hero_x, ctx.hero_y, ctx.hero_z}));
              if (hero_follow_nav.character) {
                for (int settle = 0; settle < 30; ++settle) {
                  hero_follow_nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
                }
                const auto settled = hero_follow_nav.character->position();
                ctx.hero_x = settled[0];
                ctx.hero_y = settled[1];
                ctx.hero_z = settled[2];
                if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
                  std::printf("follower hero capsule at (%.2f,%.2f,%.2f)\n", ctx.hero_x,
                              ctx.hero_y, ctx.hero_z);
                  std::fflush(stdout);
                }
              }
            }
            const int active_count = std::max(party_member_count(), ctx.controlled_member + 1);
            const int hero_slot =
                dao::world::follower_formation_slot(0, ctx.controlled_member, active_count);
            const std::array<double, 2> leader_pos{ctx.player_x, ctx.player_y};
            std::array<double, 2> hero_target{ctx.hero_x, ctx.hero_y};
            if (const auto slot_position = dao::world::formation_slot_position(
                    leader_pos, ctx.player_yaw, hero_slot, ctx.formation_table, ctx.formation_side)) {
              hero_target = *slot_position;
              if (ctx.navigation && !ctx.navigation->is_walkable(hero_target[0], hero_target[1])) {
                if (const auto snapped = nearest_walkable_nav_point(
                        *ctx.navigation, hero_target[0], hero_target[1], 4)) {
                  hero_target = *snapped;
                }
              }
            }
            const double hero_distance =
                std::hypot(hero_target[0] - ctx.hero_x, hero_target[1] - ctx.hero_y);
            const bool hero_should_move =
                hero_distance > (ctx.hero_moving ? 0.25 : 0.55);
            if (hero_should_move) {
              if (hero_follow_nav.repath_timer > 0.0) {
                hero_follow_nav.repath_timer -= dt;
              }
              const bool goal_moved =
                  !hero_follow_nav.has_planned_goal ||
                  std::hypot(hero_target[0] - hero_follow_nav.planned_goal[0],
                             hero_target[1] - hero_follow_nav.planned_goal[1]) > 0.75;
              if (ctx.navigation &&
                  (!hero_follow_nav.has_planned_goal || hero_follow_nav.repath_timer <= 0.0 ||
                   goal_moved ||
                   (!hero_follow_nav.path.empty() &&
                    hero_follow_nav.next_waypoint >= hero_follow_nav.path.size()))) {
                hero_follow_nav.path.clear();
                hero_follow_nav.has_planned_goal = true;
                hero_follow_nav.planned_goal = hero_target;
                hero_follow_nav.repath_timer = 0.35;
                const auto start = nearest_walkable_nav_point(*ctx.navigation, ctx.hero_x, ctx.hero_y);
                const auto goal = nearest_walkable_nav_point(
                    *ctx.navigation, hero_target[0], hero_target[1]);
                if (start && goal) {
                  try {
                    const auto path = dao::world::find_path(
                        *ctx.navigation, (*start)[0], (*start)[1], (*goal)[0], (*goal)[1]);
                    if (path) {
                      for (const auto& cell : path->cells) {
                        hero_follow_nav.path.push_back(
                            ctx.navigation->cell_center(cell.first, cell.second));
                      }
                    }
                  } catch (const dao::world::NavGridError&) {
                    hero_follow_nav.path.clear();
                  }
                }
                hero_follow_nav.next_waypoint =
                    hero_follow_nav.path.size() > 1 ? 1 : 0;
              }
              double target_x = hero_target[0];
              double target_y = hero_target[1];
              if (!hero_follow_nav.path.empty()) {
                while (hero_follow_nav.next_waypoint < hero_follow_nav.path.size() &&
                       std::hypot(
                           hero_follow_nav.path[hero_follow_nav.next_waypoint][0] - ctx.hero_x,
                           hero_follow_nav.path[hero_follow_nav.next_waypoint][1] - ctx.hero_y) <
                           0.30) {
                  ++hero_follow_nav.next_waypoint;
                }
                if (hero_follow_nav.next_waypoint < hero_follow_nav.path.size()) {
                  target_x = hero_follow_nav.path[hero_follow_nav.next_waypoint][0];
                  target_y = hero_follow_nav.path[hero_follow_nav.next_waypoint][1];
                } else {
                  hero_follow_nav.path.clear();
                }
              }
              const bool direct_final_approach =
                  std::hypot(hero_target[0] - ctx.hero_x, hero_target[1] - ctx.hero_y) <= 0.75;
              const bool navigation_blocked =
                  ctx.navigation && hero_follow_nav.path.empty() && !direct_final_approach;
              const double to_target_x = target_x - ctx.hero_x;
              const double to_target_y = target_y - ctx.hero_y;
              const double target_distance = std::hypot(to_target_x, to_target_y);
              if (!navigation_blocked && target_distance > 1e-4) {
                const double dir_x = to_target_x / target_distance;
                const double dir_y = to_target_y / target_distance;
                double hero_speed =
                    ctx.jogging ? ctx.player_body.jog_speed : ctx.player_body.walk_speed;
                if (ctx.player_body.combat_stance) {
                  const double combat_speed = ctx.jogging ? ctx.player_body.combat_speed
                                                          : ctx.player_body.combat_strafe_speed;
                  if (combat_speed > 0.0) {
                    hero_speed = combat_speed;
                  }
                }
                const double stop_margin = std::max(0.0, hero_distance - 0.10);
                const double move_dt =
                    stop_margin > 0.0 ? std::min(dt, stop_margin / hero_speed) : 0.0;
                bool moved = false;
                if (move_dt > 1e-6) {
                  if (hero_follow_nav.character) {
                    const auto try_step = [&](double steer_x, double steer_y) -> double {
                      const auto before = hero_follow_nav.character->position();
                      const auto after = hero_follow_nav.character->move(
                          {steer_x, steer_y, 0.0}, hero_speed, move_dt);
                      const double moved_distance =
                          std::hypot(after[0] - before[0], after[1] - before[1]);
                      const double forward = (after[0] - before[0]) * steer_x +
                                             (after[1] - before[1]) * steer_y;
                      if (moved_distance > 1e-4 && forward > 0.25 * moved_distance) {
                        ctx.hero_x = after[0];
                        ctx.hero_y = after[1];
                        ctx.hero_z = after[2];
                        return moved_distance;
                      }
                      return 0.0;
                    };
                    double steer_x = dir_x;
                    double steer_y = dir_y;
                    double step_moved = try_step(steer_x, steer_y);
                    if (step_moved <= 1e-4) {
                      // Waypoint centres can hug a wall/door corner the nav grid
                      // considers open; fan out so the capsule slides around it
                      // instead of stopping dead at the doorway.
                      constexpr std::array<double, 6> kFanAngles = {
                          0.55, -0.55, 1.05, -1.05, 1.45, -1.45};
                      for (const double angle : kFanAngles) {
                        const double cosine = std::cos(angle);
                        const double sine = std::sin(angle);
                        const double candidate_x = dir_x * cosine - dir_y * sine;
                        const double candidate_y = dir_x * sine + dir_y * cosine;
                        step_moved = try_step(candidate_x, candidate_y);
                        if (step_moved > 1e-4) {
                          steer_x = candidate_x;
                          steer_y = candidate_y;
                          break;
                        }
                      }
                    }
                    if (step_moved > 1e-4) {
                      ctx.hero_yaw = std::atan2(-steer_x, steer_y);
                      moved = true;
                    }
                  } else {
                    const double step = std::min(target_distance, hero_speed * move_dt);
                    const double next_x = ctx.hero_x + dir_x * step;
                    const double next_y = ctx.hero_y + dir_y * step;
                    if (!ctx.navigation || ctx.navigation->is_walkable(next_x, next_y)) {
                      ctx.hero_x = next_x;
                      ctx.hero_y = next_y;
                      ctx.hero_yaw = std::atan2(-dir_x, dir_y);
                      moved = true;
                    }
                  }
                }
                if (moved) {
                  hero_follow_nav.stuck_timer = 0.0;
                  ctx.hero_moving = true;
                } else {
                  hero_follow_nav.stuck_timer += dt;
                  if (hero_follow_nav.stuck_timer > 0.35) {
                    if (ctx.navigation && hero_follow_nav.character) {
                      const auto center = nearest_walkable_nav_point(
                          *ctx.navigation, ctx.hero_x, ctx.hero_y, 3);
                      if (center &&
                          std::hypot((*center)[0] - ctx.hero_x, (*center)[1] - ctx.hero_y) >
                              0.12) {
                        const std::array<double, 3> snapped{(*center)[0], (*center)[1],
                                                            ctx.hero_z};
                        hero_follow_nav.character->set_position(snapped);
                        for (int settle = 0; settle < 8; ++settle) {
                          hero_follow_nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
                        }
                        const auto settled = hero_follow_nav.character->position();
                        ctx.hero_x = settled[0];
                        ctx.hero_y = settled[1];
                        ctx.hero_z = settled[2];
                      }
                    }
                    hero_follow_nav.path.clear();
                    hero_follow_nav.repath_timer = 0.0;
                    hero_follow_nav.stuck_timer = 0.0;
                  }
                  ctx.hero_moving = false;
                }
              } else {
                hero_follow_nav.stuck_timer += dt;
                if (hero_follow_nav.stuck_timer > 0.35) {
                  hero_follow_nav.repath_timer = 0.0;
                  hero_follow_nav.stuck_timer = 0.0;
                }
                ctx.hero_moving = false;
              }
            } else {
              ctx.hero_moving = false;
              hero_follow_nav.stuck_timer = 0.0;
            }
            if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr && ctx.frame % 60 == 0) {
              std::printf(
                  "follower hero trace pos=(%.2f,%.2f,%.2f) distance=%.2f path=%zu "
                  "target=(%.2f,%.2f)\n",
                  ctx.hero_x, ctx.hero_y, ctx.hero_z, hero_distance,
                  hero_follow_nav.path.size(), hero_target[0], hero_target[1]);
              std::fflush(stdout);
            }
          }
          // Companions the running scripts put into the party follow the hero
          // in the area: keep each follower body about two metres behind the
          // player instead of staying frozen at its placed spot.
          if (ctx.plot_state != nullptr && !ctx.dialogue_cut_active &&
              !ctx.script_cut_playback) {
            const auto load_follower_clip =
                [&](const char* name) -> const dao::world::Animation* {
              auto cached = ctx.idle_cache.find(name);
              if (cached == ctx.idle_cache.end()) {
                const auto resolution = ctx.manager.resolve(name);
                if (resolution.missing()) {
                  return nullptr;
                }
                try {
                  cached = ctx.idle_cache
                               .emplace(name, dao::world::parse_ani(
                                                   dao::content::read_entry_payload(
                                                       ctx.manager.root() /
                                                           resolution.winner->container,
                                                       resolution.winner->name),
                                                   name))
                               .first;
                } catch (const std::exception&) {
                  return nullptr;
                }
              }
              return &cached->second;
            };
            const bool can_follow = !ctx.dialogue.active();
            const std::string hero_tag = lower_text(ctx.player_template);
            for (auto& body : ctx.animated_actors) {
              if (body == nullptr || body->source_tag.empty()) {
                continue;
              }
              const std::string tag = lower_text(body->source_tag);
              if (tag == hero_tag) {
                continue;
              }
              if (ctx.plot_state->followers.count(tag) == 0) {
                // A companion removed from the party while following must not
                // keep looping the walk/run clip after the follower loop stops
                // updating it (Gilmore leaving after the post-rats talk).
                if (body->follower_clips_initialized) {
                  body->follower_clips_initialized = false;
                  body->follower_running = false;
                  body->follower_moving = false;
                  if (body->idle_clip != nullptr && body->clip != body->idle_clip) {
                    body->switch_animation_clip(body->idle_clip, 1.0);
                  }
                  const auto nav_it = follower_nav.find(body.get());
                  if (nav_it != follower_nav.end()) {
                    nav_it->second.path.clear();
                    nav_it->second.next_waypoint = 0;
                    nav_it->second.repath_timer = 0.0;
                    nav_it->second.has_planned_goal = false;
                    nav_it->second.stuck_timer = 0.0;
                    nav_it->second.blocked_cooldown = 0.0;
                  }
                  if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
                    std::printf("follower %s left party; idle clip restored\n",
                                tag.c_str());
                    std::fflush(stdout);
                  }
                }
                continue;
              }
              for (auto& object : ctx.area.objects) {
                if (object.kind != "creature" || !object.tag.has_value() ||
                    lower_text(*object.tag) != tag) {
                  continue;
                }
                if (!body->follower_clips_initialized) {
                  body->follower_clips_initialized = true;
                  body->idle_clip = body->clip;
                  body->walk_clip = load_follower_clip("mov.walkf.ani");
                  body->run_clip = load_follower_clip("mov.runf.ani");
                }
                if (!ctx.controlled_tag.empty() && tag == ctx.controlled_tag) {
                  FollowerNavState& nav = follower_nav[body.get()];
                  if (nav.character) {
                    nav.character->set_position(object.position);
                  }
                  nav.path.clear();
                  nav.next_waypoint = 0;
                  nav.repath_timer = 0.0;
                  nav.has_planned_goal = false;
                  nav.stuck_timer = 0.0;
                  nav.blocked_cooldown = 0.0;
                  body->home_world = Mat4::multiply(
                      y_up_to_z_up(),
                      dao::render::placement_matrix(object.position, object.orientation));
                  body->world = body->home_world;
                  if (ctx.player_moving) {
                    const dao::world::Animation* wanted =
                        ctx.jogging ? body->run_clip : body->walk_clip;
                    if (wanted == nullptr) {
                      wanted = body->walk_clip != nullptr ? body->walk_clip : body->run_clip;
                    }
                    if (wanted != nullptr) {
                      const double rate =
                          body->combat_stance
                              ? (ctx.jogging ? body->combat_run_rate : body->combat_walk_rate)
                              : (ctx.jogging ? body->run_animation_rate
                                             : body->walk_animation_rate);
                      body->switch_animation_clip(wanted, rate);
                    }
                  } else {
                    body->follower_running = false;
                    if (body->idle_clip != nullptr && body->clip != body->idle_clip) {
                      body->switch_animation_clip(body->idle_clip, 1.0);
                    }
                  }
                  body->follower_moving = ctx.player_moving;
                  break;
                }
                FollowerNavState& nav = follower_nav[body.get()];
                if (nav.formation_slot < 0) {
                  int chosen_slot = -1;
                  bool pinned_slot = false;
                  for (const auto& override : ctx.party_slot_overrides) {
                    if (lower_text(override.first) == tag) {
                      chosen_slot = override.second;
                      pinned_slot = true;
                      break;
                    }
                  }
                  if (!pinned_slot) {
                    for (std::size_t index = 1; index < ctx.active_party.size(); ++index) {
                      if (lower_text(ctx.active_party[index].first) == tag) {
                        chosen_slot = static_cast<int>(index) - 1;
                        break;
                      }
                    }
                    const auto slot_available = [&](int slot) {
                      if (slot < 0 || slot >= dao::world::kMaxPartyFormationSlots) {
                        return false;
                      }
                      for (const auto& entry : follower_nav) {
                        if (entry.first != body.get() &&
                            entry.second.formation_slot == slot) {
                          return false;
                        }
                      }
                      return true;
                    };
                    if (!slot_available(chosen_slot)) {
                      if (chosen_slot < 0 || chosen_slot >= dao::world::kMaxPartyFormationSlots) {
                        // Deterministic fallback: sorted active follower order.
                        int rank = 0;
                        for (const auto& follower : ctx.plot_state->followers) {
                          if (follower == tag) {
                            break;
                          }
                          ++rank;
                        }
                        chosen_slot = rank;
                      }
                      if (!slot_available(chosen_slot)) {
                        chosen_slot = -1;
                        for (int candidate = 0;
                             candidate < dao::world::kMaxPartyFormationSlots; ++candidate) {
                          if (slot_available(candidate)) {
                            chosen_slot = candidate;
                            break;
                          }
                        }
                      }
                    }
                  }
                  if (chosen_slot < 0) {
                    chosen_slot = 0;  // More than 11 followers share rows; avoidance separates.
                  }
                  nav.formation_slot = chosen_slot;
                  if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
                    std::printf("follower %s formation slot=%d\n", tag.c_str(), chosen_slot);
                    std::fflush(stdout);
                  }
                }
                std::vector<dao::world::FollowerObstacle> actor_obstacles;
                if (can_follow) {
                  if (!hero_tag.empty() && hero_tag != tag) {
                    actor_obstacles.push_back(dao::world::FollowerObstacle{
                        ctx.player_x, ctx.player_y, dao::world::kFollowerCapsuleRadius});
                  }
                  for (const auto& other : ctx.area.objects) {
                    if (other.kind != "creature" || !other.tag.has_value()) {
                      continue;
                    }
                    const std::string other_tag = lower_text(*other.tag);
                    if (other_tag == tag || other_tag == hero_tag) {
                      continue;
                    }
                    if (ctx.plot_state->followers.count(other_tag) == 0) {
                      continue;
                    }
                    actor_obstacles.push_back(dao::world::FollowerObstacle{
                        other.position[0], other.position[1], dao::world::kFollowerCapsuleRadius});
                  }
                }
                if (!ctx.walk_body) {
                  ctx.ensure_walk_body();
                }
                if (!nav.character && ctx.walk_body && ctx.walk_body->world) {
                  nav.character = ctx.walk_body->world->add_character(walk_character_desc(
                      {object.position[0], object.position[1], object.position[2]}));
                  if (nav.character) {
                    for (int settle = 0; settle < 120; ++settle) {
                      nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
                    }
                    object.position = nav.character->position();
                    body->home_world = Mat4::multiply(
                        y_up_to_z_up(),
                        dao::render::placement_matrix(object.position, object.orientation));
                    body->world = body->home_world;
                  }
                }
                if (nav.character) {
                  const auto character_position = nav.character->position();
                  const double drift =
                      std::hypot(character_position[0] - object.position[0],
                                 character_position[1] - object.position[1]);
                  if (drift > 0.4) {
                    // A script/cut moved the placed object; snap the follower
                    // capsule and re-plan instead of letting it run back.
                    nav.character->set_position(object.position);
                    for (int settle = 0; settle < 10; ++settle) {
                      nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
                    }
                    nav.path.clear();
                    nav.next_waypoint = 0;
                    nav.repath_timer = 0.0;
                    nav.has_planned_goal = false;
                    nav.stuck_timer = 0.0;
                    nav.progress_anchor = {object.position[0], object.position[1]};
                    nav.progress_timer = 0.5;
                    body->home_world = Mat4::multiply(
                        y_up_to_z_up(),
                        dao::render::placement_matrix(object.position, object.orientation));
                    body->world = body->home_world;
                  } else {
                    object.position = character_position;
                  }
                }
                const double dx = ctx.player_x - object.position[0];
                const double dy = ctx.player_y - object.position[1];
                const double distance = std::hypot(dx, dy);
                const std::array<double, 2> leader_pos{ctx.player_x, ctx.player_y};
                std::array<double, 2> follow_target = leader_pos;
                if (const auto slot_position = dao::world::formation_slot_position(
                        leader_pos, ctx.player_yaw, nav.formation_slot, ctx.formation_table,
                        ctx.formation_side)) {
                  follow_target = *slot_position;
                  if (ctx.navigation &&
                      !ctx.navigation->is_walkable(follow_target[0], follow_target[1])) {
                    if (const auto snapped = nearest_walkable_nav_point(
                            *ctx.navigation, follow_target[0], follow_target[1], 4)) {
                      follow_target = *snapped;
                    }
                  }
                }
                const double slot_distance =
                    std::hypot(follow_target[0] - object.position[0],
                               follow_target[1] - object.position[1]);
                const bool moving =
                    can_follow && !body->action_locks_movement &&
                    slot_distance > (body->follower_moving ? 0.25 : 0.55);
                const bool was_moving = body->follower_moving;
                bool actual_moving = false;
                bool running = false;
                if (moving) {
                  if (!was_moving) {
                    nav.progress_anchor = {object.position[0], object.position[1]};
                    nav.progress_timer = 0.5;
                  }
                  running = body->follower_running ? distance > 3.3 : distance > 4.5;
                  body->follower_running = running;
                  if (nav.blocked_cooldown > 0.0) {
                    nav.blocked_cooldown -= dt;
                  } else {
                  nav.repath_timer -= dt;
                  const bool goal_moved =
                      !nav.has_planned_goal ||
                      std::hypot(follow_target[0] - nav.planned_goal[0],
                                 follow_target[1] - nav.planned_goal[1]) > 0.75;
                  if (ctx.navigation &&
                      (!nav.has_planned_goal || nav.repath_timer <= 0.0 || goal_moved ||
                       (!nav.path.empty() && nav.next_waypoint >= nav.path.size()))) {
                    nav.path.clear();
                    nav.has_planned_goal = true;
                    nav.planned_goal = follow_target;
                    nav.repath_timer = 0.35;
                    const auto start = nearest_walkable_nav_point(
                        *ctx.navigation, object.position[0], object.position[1]);
                    const auto goal = nearest_walkable_nav_point(
                        *ctx.navigation, follow_target[0], follow_target[1]);
                    if (start && goal) {
                      try {
                        const auto path = dao::world::find_path(
                            *ctx.navigation, (*start)[0], (*start)[1], (*goal)[0], (*goal)[1]);
                        if (path) {
                          for (const auto& cell : path->cells) {
                            nav.path.push_back(
                                ctx.navigation->cell_center(cell.first, cell.second));
                          }
                        }
                      } catch (const dao::world::NavGridError&) {
                        nav.path.clear();
                      }
                    }
                    nav.next_waypoint = nav.path.size() > 1 ? 1 : 0;
                  }
                  double target_x = follow_target[0];
                  double target_y = follow_target[1];
                  if (!nav.path.empty()) {
                    while (nav.next_waypoint < nav.path.size() &&
                           std::hypot(nav.path[nav.next_waypoint][0] - object.position[0],
                                      nav.path[nav.next_waypoint][1] - object.position[1]) <
                               0.30) {
                      ++nav.next_waypoint;
                    }
                    if (nav.next_waypoint < nav.path.size()) {
                      target_x = nav.path[nav.next_waypoint][0];
                      target_y = nav.path[nav.next_waypoint][1];
                    } else {
                      nav.path.clear();
                    }
                  }
                  const bool direct_final_approach =
                      std::hypot(follow_target[0] - object.position[0],
                                 follow_target[1] - object.position[1]) <= 0.75;
                  const bool navigation_blocked =
                      ctx.navigation && nav.path.empty() && !direct_final_approach;
                  const double to_target_x = target_x - object.position[0];
                  const double to_target_y = target_y - object.position[1];
                  const double target_distance = std::hypot(to_target_x, to_target_y);
                  if (!navigation_blocked && target_distance > 1e-4) {
                    const double dir_x = to_target_x / target_distance;
                    const double dir_y = to_target_y / target_distance;
                    double steer_x = dir_x;
                    double steer_y = dir_y;
                    double speed = running ? ctx.player_body.jog_speed
                                           : ctx.player_body.walk_speed;
                    if (body->combat_stance) {
                      if (running) {
                        if (body->combat_speed > 0.0) {
                          speed = body->combat_speed;
                        }
                      } else if (body->combat_strafe_speed > 0.0) {
                        speed = body->combat_strafe_speed;
                      } else if (body->combat_speed > 0.0) {
                        speed = body->combat_speed;
                      }
                    }
                    const double stop_margin = std::max(0.0, slot_distance - 0.10);
                    const double move_dt =
                        stop_margin > 0.0 ? std::min(dt, stop_margin / speed) : 0.0;
                    if (move_dt > 1e-6) {
                      const double probe =
                          std::max(0.65, std::min(2.0, speed * move_dt * 1.8));
                      const auto heading_is_clear = [&](double candidate_x,
                                                        double candidate_y) {
                        if (ctx.walk_body && ctx.walk_body->world &&
                            !follower_heading_clear(*ctx.walk_body->world, object.position,
                                                    candidate_x, candidate_y, probe)) {
                          return false;
                        }
                        const std::array<double, 2> from{object.position[0], object.position[1]};
                        const std::array<double, 2> to{object.position[0] + candidate_x * probe,
                                                       object.position[1] + candidate_y * probe};
                        return dao::world::obstacle_path_clear(
                            from, to, actor_obstacles, dao::world::kFollowerCapsuleRadius,
                            kFollowerObstacleMargin);
                      };
                      constexpr std::array<double, 8> kProbeAngles = {
                          0.0, 0.35, -0.35, 0.7, -0.7, 1.05, -1.05, 1.4};
                      for (const double angle : kProbeAngles) {
                        const double cosine = std::cos(angle);
                        const double sine = std::sin(angle);
                        const double candidate_x = dir_x * cosine - dir_y * sine;
                        const double candidate_y = dir_x * sine + dir_y * cosine;
                        if (heading_is_clear(candidate_x, candidate_y)) {
                          steer_x = candidate_x;
                          steer_y = candidate_y;
                          break;
                        }
                      }
                    }
                    if (nav.character) {
                      auto try_step = [&](double move_x, double move_y) {
                        const auto before = nav.character->position();
                        const double predicted_x = before[0] + move_x * speed * move_dt;
                        const double predicted_y = before[1] + move_y * speed * move_dt;
                        if (!dao::world::obstacle_path_clear(
                                {before[0], before[1]}, {predicted_x, predicted_y},
                                actor_obstacles, dao::world::kFollowerCapsuleRadius,
                                kFollowerObstacleMargin)) {
                          return 0.0;
                        }
                        const auto after =
                            nav.character->move({move_x, move_y, 0.0}, speed, move_dt);
                        const double step_moved =
                            std::hypot(after[0] - before[0], after[1] - before[1]);
                        const double forward =
                            (after[0] - before[0]) * move_x + (after[1] - before[1]) * move_y;
                        if (step_moved > 1e-4 && forward > 0.25 * step_moved) {
                          if (!dao::world::obstacle_point_clear(
                                  {after[0], after[1]}, actor_obstacles,
                                  dao::world::kFollowerCapsuleRadius,
                                  kFollowerObstacleMargin)) {
                            nav.character->set_position(before);
                            return 0.0;
                          }
                          object.position = after;
                          return step_moved;
                        }
                        return 0.0;
                      };
                      double step_moved = try_step(steer_x, steer_y);
                      if (step_moved <= 1e-4) {
                        // Waypoint centres can hug a wall/table collider the
                        // nav grid considers open. Fan out a few headings so
                        // the capsule slides around the concrete obstacle.
                        constexpr std::array<double, 4> kFanAngles = {0.65, -0.65, 1.3, -1.3};
                        for (const double angle : kFanAngles) {
                          const double cosine = std::cos(angle);
                          const double sine = std::sin(angle);
                          const double candidate_x = dir_x * cosine - dir_y * sine;
                          const double candidate_y = dir_x * sine + dir_y * cosine;
                          step_moved = try_step(candidate_x, candidate_y);
                          if (step_moved > 1e-4) {
                            steer_x = candidate_x;
                            steer_y = candidate_y;
                            break;
                          }
                        }
                      }
                      if (step_moved > 1e-4) {
                        actual_moving = true;
                        nav.stuck_timer = 0.0;
                      } else {
                        nav.stuck_timer += dt;
                        if (nav.stuck_timer > 0.35) {
                          if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
                            std::printf(
                                "follower %s blocked at (%.2f,%.2f) target=(%.2f,%.2f) next=%zu/%zu\n",
                                tag.c_str(), object.position[0], object.position[1], target_x,
                                target_y, nav.next_waypoint, nav.path.size());
                            std::fflush(stdout);
                          }
                          nav.path.clear();
                          nav.repath_timer = 0.0;
                        }
                      }
                    } else {
                      const double step = std::min(target_distance, speed * move_dt);
                      const double next_x = object.position[0] + dir_x * step;
                      const double next_y = object.position[1] + dir_y * step;
                      if ((ctx.navigation && !ctx.navigation->is_walkable(next_x, next_y)) ||
                          !dao::world::obstacle_point_clear(
                              {next_x, next_y}, actor_obstacles,
                              dao::world::kFollowerCapsuleRadius, kFollowerObstacleMargin)) {
                        nav.path.clear();
                        nav.repath_timer = 0.0;
                        nav.stuck_timer += dt;
                      } else {
                        object.position[0] = next_x;
                        object.position[1] = next_y;
                        actual_moving = true;
                        nav.stuck_timer = 0.0;
                      }
                    }
                    if (actual_moving) {
                      const double half_yaw = 0.5 * std::atan2(-steer_x, steer_y);
                      object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
                      body->home_world = Mat4::multiply(
                          y_up_to_z_up(),
                          dao::render::placement_matrix(object.position, object.orientation));
                      body->world = body->home_world;
                    }
                  }
                  nav.progress_timer -= dt;
                  if (nav.progress_timer <= 0.0) {
                    const double net_progress =
                        std::hypot(object.position[0] - nav.progress_anchor[0],
                                   object.position[1] - nav.progress_anchor[1]);
                    if (net_progress < 0.08) {
                      if (ctx.navigation) {
                        const auto center = nearest_walkable_nav_point(
                            *ctx.navigation, object.position[0], object.position[1], 3);
                        if (center &&
                            dao::world::obstacle_point_clear(
                                {(*center)[0], (*center)[1]}, actor_obstacles,
                                dao::world::kFollowerCapsuleRadius, kFollowerObstacleMargin) &&
                            std::hypot((*center)[0] - object.position[0],
                                       (*center)[1] - object.position[1]) > 0.12) {
                          const std::array<double, 3> snapped{(*center)[0], (*center)[1],
                                                              object.position[2]};
                          if (nav.character) {
                            nav.character->set_position(snapped);
                            for (int settle = 0; settle < 8; ++settle) {
                              nav.character->move({0.0, 0.0, 0.0}, 0.0, 1.0 / 60.0);
                            }
                            object.position = nav.character->position();
                          } else {
                            object.position = snapped;
                          }
                          body->home_world = Mat4::multiply(
                              y_up_to_z_up(),
                              dao::render::placement_matrix(object.position, object.orientation));
                          body->world = body->home_world;
                        }
                      }
                      nav.path.clear();
                      nav.repath_timer = 0.0;
                      nav.stuck_timer = 0.4;
                      nav.blocked_cooldown = 0.7;
                      if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr) {
                        std::printf("follower %s no progress at (%.2f,%.2f); waiting\n",
                                    tag.c_str(), object.position[0], object.position[1]);
                        std::fflush(stdout);
                      }
                    }
                    nav.progress_anchor = {object.position[0], object.position[1]};
                    nav.progress_timer = 0.5;
                  }
                  }
                }
                if (can_follow && !body->action_locks_movement && nav.character &&
                    (!moving || !actual_moving)) {
                  const std::array<double, 2> point{object.position[0], object.position[1]};
                  if (const auto avoid = dao::world::obstacle_avoid_direction(
                          point, actor_obstacles, dao::world::kFollowerCapsuleRadius,
                          kFollowerObstacleMargin)) {
                    const auto before = nav.character->position();
                    const double separation_speed =
                        std::max(0.25, ctx.player_body.walk_speed * 0.4);
                    const double step_length = separation_speed * dt;
                    const std::array<double, 2> from{before[0], before[1]};
                    const std::array<double, 2> to{
                        before[0] + (*avoid)[0] * step_length,
                        before[1] + (*avoid)[1] * step_length};
                    if (dao::world::obstacle_path_clear(
                            from, to, actor_obstacles, dao::world::kFollowerCapsuleRadius,
                            kFollowerObstacleMargin)) {
                      const auto after =
                          nav.character->move({(*avoid)[0], (*avoid)[1], 0.0},
                                              separation_speed, dt);
                      if (std::hypot(after[0] - before[0], after[1] - before[1]) > 1e-4) {
                        object.position = after;
                        body->home_world = Mat4::multiply(
                            y_up_to_z_up(),
                            dao::render::placement_matrix(object.position, object.orientation));
                        body->world = body->home_world;
                      }
                    }
                  }
                }
                if (moving && actual_moving) {
                  const dao::world::Animation* wanted =
                      running ? body->run_clip : body->walk_clip;
                  if (wanted == nullptr) {
                    wanted = body->walk_clip != nullptr ? body->walk_clip : body->run_clip;
                  }
                  const double rate =
                      body->combat_stance
                          ? (running ? body->combat_run_rate : body->combat_walk_rate)
                          : (running ? body->run_animation_rate : body->walk_animation_rate);
                  body->switch_animation_clip(wanted, rate);
                } else {
                  if (!moving) {
                    nav.path.clear();
                    nav.next_waypoint = 0;
                    nav.repath_timer = 0.0;
                    nav.has_planned_goal = false;
                    nav.stuck_timer = 0.0;
                    nav.blocked_cooldown = 0.0;
                    nav.progress_timer = 0.5;
                  }
                  if (!moving || !actual_moving) {
                    if (!moving) {
                      body->follower_running = false;
                    }
                    if (body->idle_clip != nullptr && body->clip != body->idle_clip) {
                      body->switch_animation_clip(body->idle_clip, 1.0);
                    }
                  }
                }
                if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr && was_moving != moving) {
                  std::printf("follower %s %s distance=%.2f clip=%s\n", tag.c_str(),
                              moving ? "moving" : "stopped", distance,
                              body->clip == body->run_clip
                                  ? "run"
                                  : (body->clip == body->walk_clip ? "walk" : "idle"));
                  std::fflush(stdout);
                }
                if (std::getenv("DAO_FOLLOWER_DEBUG") != nullptr && ctx.frame % 60 == 0) {
                  std::printf(
                      "follower %s trace pos=(%.2f,%.2f,%.2f) distance=%.2f path=%zu actual=%d "
                      "slot=%d target=(%.2f,%.2f)\n",
                      tag.c_str(), object.position[0], object.position[1], object.position[2],
                      distance, nav.path.size(), actual_moving ? 1 : 0, nav.formation_slot,
                      follow_target[0], follow_target[1]);
                  std::fflush(stdout);
                }
                body->follower_moving = moving;
                break;
              }
            }
          }
          if (ctx.triggers_ready && !(ctx.transition != nullptr && ctx.transition->requested)) {
            for (std::size_t index = 0; index < ctx.trigger_volumes.size(); ++index) {
              auto& trigger_object = ctx.area.objects[ctx.trigger_volumes[index].object_index];
              const bool trigger_active =
                  !trigger_object.active.has_value() || *trigger_object.active;
              const bool in_volume = dao::world::trigger_contains(
                  ctx.trigger_volumes[index], ctx.player_x, ctx.player_y);
              const bool inside = trigger_active && in_volume;
              if (inside && !ctx.trigger_inside[index]) {
                std::printf("trigger entered: %s at (%.2f, %.2f)\n",
                            ctx.trigger_volumes[index].tag.c_str(), ctx.player_x, ctx.player_y);
                std::fflush(stdout);
                std::vector<dao::content::AreaTransitionRequest> requested;
                std::vector<dao::content::ConversationRequest> requested_conversations;
                const auto talk_plan = plan_trigger_talk(
                    ctx.manager, ctx.area, ctx.trigger_volumes[index], ctx.plot_state);
                if (talk_plan.talk_script) {
                  const auto& tag = ctx.trigger_volumes[index].tag;
                  if (!talk_plan.active) {
                    std::printf("    trigger talk: %s inactive (%s)\n", tag.c_str(),
                                talk_plan.reason.empty() ? "condition" : talk_plan.reason.c_str());
                  } else if (!talk_plan.repeat && ctx.fired_talk_triggers.count(tag) != 0) {
                    std::printf("    trigger talk: %s repeat disabled, already fired\n",
                                tag.c_str());
                  } else if (ctx.dialogue.active() || ctx.dialogue_cut_active || ctx.dialogue_camera_active) {
                    std::printf("    trigger talk: %s skipped while a conversation is active\n",
                                tag.c_str());
                  } else {
                    for (const auto& [plot_guid, plot_flag] : talk_plan.set_plots) {
                      const bool applied = ctx.plot_state != nullptr &&
                                           ctx.plot_state->set_flag(plot_guid, plot_flag, true);
                      std::printf("    trigger talk: set plot %s[%d] = 1%s\n", plot_guid.c_str(),
                                  plot_flag,
                                  applied ? "" : " (undeclared/persisted flag not written)");
                    }
                    const AreaObject* speaker = nullptr;
                    for (const auto* candidate : ctx.creatures) {
                      if (candidate != nullptr && candidate->tag.has_value() &&
                          lower_text(*candidate->tag) == lower_text(talk_plan.speaker)) {
                        speaker = candidate;
                        break;
                      }
                    }
                    ctx.fired_talk_triggers.insert(tag);
                    if (speaker != nullptr) {
                      std::printf("    trigger talk: %s speaker=%s%s%s\n", tag.c_str(),
                                  talk_plan.speaker.c_str(),
                                  talk_plan.conversation_override.empty() ? "" : " conversation=",
                                  talk_plan.conversation_override.c_str());
                      ctx.start_talk_with(*speaker, talk_plan.conversation_override);
                      if (!talk_plan.repeat) {
                        // gen00tr_talk calls SetObjectActive(OBJECT_SELF, 0) when
                        // TRIG_TALK_REPEAT == 0; the trigger stays disabled in the
                        // area and in the save's SavegameAreaTriggers row.
                        trigger_object.active = false;
                        std::printf("    trigger talk: %s disabled (repeat 0)\n", tag.c_str());
                      }
                    } else {
                      std::printf("    trigger talk: %s speaker '%s' not placed in area\n",
                                  tag.c_str(), talk_plan.speaker.c_str());
                    }
                  }
                } else {
                  auto fired = fire_trigger_volume(
                      ctx.manager, ctx.area, ctx.trigger_volumes[index],
                      ctx.area.tag.value_or(ctx.area_name), ctx.player_template, ctx.plot_state,
                      &ctx.module_variables, ctx.script_objects, ctx.script_state,
                      &ctx.pending_script_requests);
                  requested = std::move(fired.transitions);
                  requested_conversations = std::move(fired.conversations);
                }
                for (const auto& request : requested) {
                  if (!request.area.empty() && request.area != "world_map" && ctx.transition != nullptr) {
                    ctx.transition->requested = true;
                    ctx.transition->area = request.area;
                    ctx.transition->waypoint = request.waypoint;
                    ctx.running = false;
                    std::printf("area transition requested: %s @ %s\n", request.area.c_str(),
                                request.waypoint.c_str());
                    break;
                  }
                }
                for (const auto& conversation : requested_conversations) {
                  if (ctx.dialogue.active() || ctx.dialogue_cut_active ||
                      ctx.dialogue_camera_active) {
                    std::printf("    trigger conversation skipped while a conversation is active\n");
                    break;
                  }
                  const AreaObject* speaker = nullptr;
                  for (const std::string& tag :
                       {conversation.target, conversation.initiator}) {
                    if (tag.empty()) {
                      continue;
                    }
                    for (const auto* candidate : ctx.creatures) {
                      if (candidate != nullptr && candidate->tag.has_value() &&
                          lower_text(*candidate->tag) == lower_text(tag)) {
                        speaker = candidate;
                        break;
                      }
                    }
                    if (speaker != nullptr) {
                      break;
                    }
                  }
                  if (speaker == nullptr) {
                    std::printf("    trigger conversation target '%s' not placed in area\n",
                                conversation.target.c_str());
                    continue;
                  }
                  std::printf("    trigger conversation: speaker=%s%s%s\n",
                              speaker->tag.value_or("").c_str(),
                              conversation.dialog.empty() ? "" : " conversation=",
                              conversation.dialog.c_str());
                  ctx.start_talk_with(*speaker, conversation.dialog);
                  break;
                }
                std::fflush(stdout);
              }
              ctx.trigger_inside[index] = in_volume;
            }
          }
          // Combat contact tick: hostile creatures in reach exchange provisional
          // 1-point contact hits with the controlled party member; dead targets
          // clear their active flag and body.
          if (!ctx.dialogue.active() && !ctx.dialogue_cut_active &&
              !ctx.dialogue_camera_active && !ctx.script_cut_playback && !ctx.cut_playback) {
            // Shared melee damage resolution: apply integer damage, log the
            // health change, and on death play the fall/hide + death event.
            // Used by the controlled attacker and follower auto-attacks.
            const auto finalize_creature_death = [&](dao::world::AreaObject& target,
                                                     const std::string& dead_tag) {
              target.active = false;
              target.health = 0;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
              if (ctx.cut_audio != nullptr) {
                ctx.cut_audio->notify_creature_dead(dead_tag);
              }
#endif
              if (!target.max_health.has_value() || target.max_health.value_or(0) <= 0) {
                target.max_health = std::max(1, target.max_health.value_or(1));
              }
              // Death animation fallback: hide immediately if no die clip.
              if (!trigger_death_animation(dead_tag)) {
                for (auto& body : ctx.animated_actors) {
                  if (body != nullptr && !body->equip_weapon_model &&
                      lower_text(body->source_tag) == dead_tag) {
                    body->dead = true;
                    body->cut_actor_visible = false;
                  }
                }
              }
              if (ctx.script_objects != nullptr) {
                for (auto& object : *ctx.script_objects) {
                  if (lower_text(object.tag) == dead_tag) {
                    object.alive = false;
                    object.active = false;
                    break;
                  }
                }
              }
              // EVENT_TYPE_DEATH (4): the target's own event script owns
              // corpse cleanup and, for the larder rats, the area event that
              // reports its team wiped out.
              const std::string event_script = resolve_event_script(dead_tag);
              if (!event_script.empty()) {
                dao::content::GameEvent death_event;
                death_event.kind = "death";
                death_event.type_id = 4;  // EVENT_TYPE_DEATH
                death_event.creator =
                    dao::content::ObjectRef{ctx.player_template, "creature"};
                death_event.objects.push_back(
                    dao::content::ObjectRef{dead_tag, "creature"});
                (void)run_script_event(event_script, dead_tag, death_event);
              }
            };
            const auto apply_creature_damage = [&](dao::world::AreaObject& target,
                                                   const std::string& attacker_name,
                                                   int damage) -> bool {
              const std::string target_tag = lower_text(target.tag.value_or(""));
              const int max_hp = std::max(1, target.max_health.value_or(1));
              const int before = target.health.value_or(max_hp);
              const int after = std::max(0, before - damage);
              target.max_health = max_hp;
              target.health = after;
              const bool dead = after <= 0;
              std::printf("combat: %s hits %s for %d damage (health %d/%d%s)\n",
                          attacker_name.c_str(), target_tag.c_str(), damage, after, max_hp,
                          dead ? " dead" : "");
              std::fflush(stdout);
              if (dead) {
                finalize_creature_death(target, target_tag);
              } else {
                trigger_hit_reaction(target_tag);
              }
              return dead;
            };
            const auto apply_damage_to_controlled = [&](const std::string& attacker_name,
                                                        int damage) {
              if (controlled_health <= 0.0) {
                return;
              }
              controlled_health =
                  std::max(0.0, controlled_health - static_cast<double>(damage));
              std::printf("combat: %s hits %s for %d damage (health %.0f/%.0f)\n",
                          attacker_name.c_str(), controlled_name().c_str(), damage,
                          controlled_health, controlled_max_health);
              std::fflush(stdout);
              if (controlled_health > 0.0) {
                trigger_hit_reaction(controlled_name());
              }
              if (controlled_health <= 0.0 && !combat_defeat_logged) {
                combat_defeat_logged = true;
                std::printf("combat: %s defeated\n", controlled_name().c_str());
                std::fflush(stdout);
              }
            };
            // Combat-ready stance: while any active hostile is within the
            // party's stance radius (or an attack order is active), the hero
            // and companions swap exploration idle/walk/run clips for the
            // weapon set's ready/pause clip and combat movement clips so the
            // equipped weapon sits in the Prop01/Prop02 hand sockets.
            constexpr double kCombatStanceRange = 16.0;
            bool party_in_combat = !combat_target_tag.empty();
            if (!party_in_combat) {
              for (auto& object : ctx.area.objects) {
                if (object.kind != "creature" || !object.tag.has_value()) {
                  continue;
                }
                if (!is_hostile_object(object)) {
                  continue;
                }
                if (std::hypot(object.position[0] - ctx.player_x,
                               object.position[1] - ctx.player_y) <= kCombatStanceRange) {
                  party_in_combat = true;
                  break;
                }
              }
            }
            if (party_in_combat != combat_stance_announced) {
              combat_stance_announced = party_in_combat;
              if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
                std::printf("combat: party stance=%d (ready=%d combat_walk=%d combat_run=%d)\n",
                            party_in_combat ? 1 : 0,
                            ctx.player_body.ready_clip.has_value() ? 1 : 0,
                            ctx.player_body.combat_walk_clip.has_value() ? 1 : 0,
                            ctx.player_body.combat_run_clip.has_value() ? 1 : 0);
                std::printf(
                    "combat: speeds walk=%.2f jog=%.2f combat=%.2f strafe=%.2f "
                    "combat_rates walk=%.3f jog=%.3f\n",
                    ctx.player_body.walk_speed, ctx.player_body.jog_speed,
                    ctx.player_body.combat_speed, ctx.player_body.combat_strafe_speed,
                    ctx.player_body.combat_walk_animation_rate,
                    ctx.player_body.combat_jog_animation_rate);
                std::fflush(stdout);
              }
            }
            ctx.player_body.combat_stance = party_in_combat;
            for (const auto& companion_tag : active_companion_tags()) {
              if (ActorBody* body = find_actor_body(companion_tag);
                  body != nullptr && !body->dead) {
                set_actor_combat_stance(*body, party_in_combat);
              }
            }
            controlled_attack_cooldown = std::max(0.0, controlled_attack_cooldown - dt);
            for (auto& entry : hostile_attack_cooldowns) {
              entry.second = std::max(0.0, entry.second - dt);
            }
            for (auto& entry : follower_attack_cooldowns) {
              entry.second = std::max(0.0, entry.second - dt);
            }
            for (auto it = recent_hostile_attackers.begin();
                 it != recent_hostile_attackers.end();) {
              it->second -= dt;
              if (it->second <= 0.0) {
                it = recent_hostile_attackers.erase(it);
              } else {
                ++it;
              }
            }
            const bool player_move_input =
                std::abs(move_forward) > 1e-6 || std::abs(move_side) > 1e-6;
            if (player_move_input && !ctx.player_body.action_locks_movement) {
              // A movement command drops auto-retaliation until the next hit;
              // it also cancels any current attack order below.
              auto_retaliate_suppressed = true;
              auto_retaliate_target.clear();
            }
            // Movement command (Drive) cancels the active Attack command:
            // the current swing blends out instead of snapping, its not-yet-
            // landed impact is dropped, and the target id is retained for a
            // few seconds so moving near it strafes/circles while facing it.
            if (player_move_input && !ctx.player_body.action_locks_movement &&
                !combat_target_tag.empty()) {
              const std::string cancelled_target = combat_target_tag;
              bool cancelled_swing = false;
              if (controlled_swing_clip != nullptr) {
                if (controlled_swing_actor == nullptr &&
                    ctx.player_body.action_clip == controlled_swing_clip) {
                  ctx.player_body.cancel_action(kAttackCancelBlendSeconds);
                  cancelled_swing = true;
                } else if (controlled_swing_actor != nullptr &&
                           controlled_swing_actor->action_clip == controlled_swing_clip) {
                  controlled_swing_actor->cancel_action();
                  cancelled_swing = true;
                }
              }
              if (cancelled_swing) {
                for (auto it = pending_attacks.begin(); it != pending_attacks.end();) {
                  if (it->attacker == controlled_name() && !it->target_is_controlled) {
                    it = pending_attacks.erase(it);
                  } else {
                    ++it;
                  }
                }
              }
              combat_target_tag.clear();
              controlled_swing_clip = nullptr;
              controlled_swing_actor = nullptr;
              controlled_swing_target.clear();
              target_lock_tag = cancelled_target;
              target_lock_remaining = kTargetLockSeconds;
              if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
                std::printf(
                    "combat: %s movement cancels attack on %s%s target lock %.1fs\n",
                    controlled_name().c_str(), cancelled_target.c_str(),
                    cancelled_swing ? " (swing blended out)" : "", kTargetLockSeconds);
                std::fflush(stdout);
              }
            }
            if (target_lock_remaining > 0.0) {
              target_lock_remaining = std::max(0.0, target_lock_remaining - dt);
              dao::world::AreaObject* locked_target = nullptr;
              for (auto& object : ctx.area.objects) {
                if (object.kind == "creature" && object.tag.has_value() &&
                    lower_text(*object.tag) == target_lock_tag) {
                  locked_target = &object;
                  break;
                }
              }
              if (target_lock_remaining <= 0.0 || locked_target == nullptr ||
                  !locked_target->active.value_or(true) ||
                  (locked_target->max_health.has_value() &&
                   locked_target->max_health.value_or(0) > 0 &&
                   locked_target->health.value_or(0) <= 0)) {
                target_lock_tag.clear();
                target_lock_remaining = 0.0;
              }
            }
            // Resolve swings whose impact event time has elapsed. Hits land at
            // the clip's `.evt` event id 1 (attack impact), not at swing start.
            for (auto it = pending_attacks.begin(); it != pending_attacks.end();) {
              it->delay -= dt;
              if (it->delay > 0.0) {
                ++it;
                continue;
              }
              PendingAttack attack = std::move(*it);
              it = pending_attacks.erase(it);
              if (attack.target_is_controlled) {
                bool attacker_alive = false;
                for (auto& object : ctx.area.objects) {
                  if (object.kind == "creature" && object.tag.has_value() &&
                      lower_text(*object.tag) == attack.attacker && object.active) {
                    attacker_alive = true;
                    break;
                  }
                }
                if (!attacker_alive) {
                  continue;
                }
                apply_damage_to_controlled(attack.attacker, attack.damage);
                const std::string attacker_tag = lower_text(attack.attacker);
                recent_hostile_attackers[attacker_tag] = kAutoRetaliateWindow;
                if (!player_move_input) {
                  auto_retaliate_suppressed = false;
                  if (auto_retaliate_target.empty()) {
                    for (auto& object : ctx.area.objects) {
                      if (object.kind == "creature" && object.tag.has_value() &&
                          lower_text(*object.tag) == attacker_tag &&
                          object.active && is_hostile_object(object)) {
                        auto_retaliate_target = attacker_tag;
                        break;
                      }
                    }
                  }
                }
              } else {
                dao::world::AreaObject* target = nullptr;
                for (auto& object : ctx.area.objects) {
                  if (object.kind == "creature" && object.tag.has_value() &&
                      lower_text(*object.tag) == attack.target_tag &&
                      is_hostile_object(object)) {
                    target = &object;
                    break;
                  }
                }
                if (target == nullptr) {
                  continue;
                }
                const bool dead = apply_creature_damage(*target, attack.attacker, attack.damage);
                if (dead) {
                  if (attack.target_tag == combat_target_tag) {
                    combat_target_tag.clear();
                  }
                  if (attack.target_tag == target_lock_tag) {
                    target_lock_tag.clear();
                    target_lock_remaining = 0.0;
                  }
                }
              }
            }
            // Auto-retaliation: keep the current auto target if it is still
            // an active hostile, otherwise fall back to a recently attacking
            // hostile nearby. A movement command suppressed auto-retaliation
            // until the controlled character is hit again.
            if (!auto_retaliate_target.empty()) {
              bool alive = false;
              for (auto& object : ctx.area.objects) {
                if (object.kind == "creature" && object.tag.has_value() &&
                    lower_text(*object.tag) == auto_retaliate_target && object.active &&
                    is_hostile_object(object) &&
                    !(object.max_health.has_value() &&
                      object.max_health.value_or(0) > 0 && object.health.value_or(0) <= 0)) {
                  alive = true;
                  break;
                }
              }
              if (!alive) {
                auto_retaliate_target.clear();
              }
            }
            if (auto_retaliate_target.empty() && !auto_retaliate_suppressed &&
                controlled_health > 0.0 && party_in_combat) {
              double best_distance = kCombatStanceRange;
              for (const auto& [recent_tag, ttl] : recent_hostile_attackers) {
                (void)ttl;
                for (auto& object : ctx.area.objects) {
                  if (object.kind != "creature" || !object.tag.has_value() ||
                      lower_text(*object.tag) != recent_tag || !object.active ||
                      !is_hostile_object(object) ||
                      (object.max_health.has_value() &&
                       object.max_health.value_or(0) > 0 &&
                       object.health.value_or(0) <= 0)) {
                    continue;
                  }
                  const double distance =
                      std::hypot(object.position[0] - ctx.player_x,
                                 object.position[1] - ctx.player_y);
                  if (distance <= best_distance) {
                    best_distance = distance;
                    auto_retaliate_target = recent_tag;
                  }
                  break;
                }
              }
            }
            if (!auto_retaliate_target.empty() && combat_target_tag.empty() &&
                controlled_health > 0.0 && party_in_combat && !player_move_input &&
                !ctx.player_body.action_locks_movement) {
              double distance = 0.0;
              for (auto& object : ctx.area.objects) {
                if (object.kind == "creature" && object.tag.has_value() &&
                    lower_text(*object.tag) == auto_retaliate_target) {
                  distance =
                      std::hypot(object.position[0] - ctx.player_x,
                                 object.position[1] - ctx.player_y);
                  break;
                }
              }
              combat_target_tag = auto_retaliate_target;
              target_lock_tag.clear();
              target_lock_remaining = 0.0;
              std::printf("combat: %s auto-retaliates against %s distance=%.2f\n",
                          controlled_name().c_str(), auto_retaliate_target.c_str(),
                          distance);
              std::fflush(stdout);
            }
            constexpr double kMeleeReach = 1.8;
            if (!combat_target_tag.empty()) {
              dao::world::AreaObject* target = nullptr;
              for (auto& object : ctx.area.objects) {
                if (object.kind == "creature" && object.tag.has_value() &&
                    lower_text(*object.tag) == combat_target_tag) {
                  target = &object;
                  break;
                }
              }
              if (target == nullptr ||
                  (target->max_health.has_value() && target->max_health.value_or(0) > 0 &&
                   target->health.value_or(0) <= 0)) {
                std::printf("combat: target %s is gone\n", combat_target_tag.c_str());
                std::fflush(stdout);
                combat_target_tag.clear();
                controlled_swing_clip = nullptr;
                controlled_swing_actor = nullptr;
                controlled_swing_target.clear();
              } else {
                const double distance = std::hypot(
                    target->position[0] - ctx.player_x, target->position[1] - ctx.player_y);
                if (!ctx.player_body.action_locks_movement && distance > kMeleeReach &&
                    ctx.walk_body && ctx.walk_body->character) {
                  const double dir_x = (target->position[0] - ctx.player_x) / distance;
                  const double dir_y = (target->position[1] - ctx.player_y) / distance;
                  double speed = ctx.jogging ? ctx.player_body.jog_speed
                                             : ctx.player_body.walk_speed;
                  if (ctx.player_body.combat_stance) {
                    const double combat_speed = ctx.jogging ? ctx.player_body.combat_speed
                                                            : ctx.player_body.combat_strafe_speed;
                    if (combat_speed > 0.0) {
                      speed = combat_speed;
                    }
                  }
                  const double step = std::min(distance - kMeleeReach + 0.15, speed * dt);
                  if (step > 1e-5) {
                    const auto before = ctx.walk_body->character->position();
                    const auto after = ctx.walk_body->character->move(
                        {dir_x, dir_y, 0.0}, speed, step / speed);
                    if (std::hypot(after[0] - before[0], after[1] - before[1]) > 1e-4) {
                      ctx.player_x = after[0];
                      ctx.player_y = after[1];
                      ctx.player_z = after[2];
                      ctx.player_yaw = std::atan2(-dir_x, dir_y);
                      ctx.player_moving = true;
                      if (!ctx.controlled_tag.empty()) {
                        for (auto& object : ctx.area.objects) {
                          if (object.kind == "creature" && object.tag.has_value() &&
                              lower_text(*object.tag) == ctx.controlled_tag) {
                            object.position = {ctx.player_x, ctx.player_y, ctx.player_z};
                            const double half_yaw = 0.5 * ctx.player_yaw;
                            object.orientation = {0.0, 0.0, std::sin(half_yaw),
                                                  std::cos(half_yaw)};
                            break;
                          }
                        }
                      }
                    }
                  }
                }
                if (distance <= kMeleeReach && controlled_attack_cooldown <= 0.0) {
                  // Face the target on the swing (hero yaw drives the player
                  // body; controlled companions also update their area row).
                  if (distance > 1e-4) {
                    const double face_x = target->position[0] - ctx.player_x;
                    const double face_y = target->position[1] - ctx.player_y;
                    const double yaw = std::atan2(-face_x, face_y);
                    const double half_yaw = 0.5 * yaw;
                    if (ctx.controlled_tag.empty()) {
                      ctx.player_yaw = yaw;
                      ctx.hero_yaw = yaw;
                    } else {
                      for (auto& object : ctx.area.objects) {
                        if (object.kind == "creature" && object.tag.has_value() &&
                            lower_text(*object.tag) == ctx.controlled_tag) {
                          object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
                          if (ActorBody* body = find_actor_body(ctx.controlled_tag);
                              body != nullptr) {
                            body->home_world = Mat4::multiply(
                                y_up_to_z_up(),
                                dao::render::placement_matrix(object.position, object.orientation));
                            body->world = body->home_world;
                          }
                          break;
                        }
                      }
                    }
                  }
                  const AttackAnimResult attack_anim = trigger_attack_animation(
                      ctx.controlled_tag.empty() ? std::string() : ctx.controlled_tag);
                  controlled_attack_cooldown = std::max(1.2, attack_anim.clip_length);
                  controlled_swing_clip = attack_anim.clip;
                  controlled_swing_target = combat_target_tag;
                  ActorBody* controlled_body = nullptr;
                  if (!ctx.controlled_tag.empty()) {
                    const std::string ct = lower_text(ctx.controlled_tag);
                    if (ct != lower_text(ctx.player_template)) {
                      controlled_body = find_actor_body(ct);
                    }
                  }
                  controlled_swing_actor = controlled_body;
                  pending_attacks.push_back(PendingAttack{attack_anim.impact_time,
                                                          controlled_name(), combat_target_tag, 1,
                                                          false});
                }
              }
            }
            // Follower auto-attack: non-controlled party companions swing at
            // the nearest hostile creature in melee reach on their own cooldown.
            {
              std::vector<std::string> companion_tags = active_companion_tags();
              const std::string hero_tag = lower_text(ctx.player_template);
              const std::string controlled_tag = lower_text(ctx.controlled_tag);
              for (const auto& companion_tag : companion_tags) {
                if (companion_tag.empty() || companion_tag == hero_tag ||
                    companion_tag == controlled_tag) {
                  continue;
                }
                double& cooldown = follower_attack_cooldowns[companion_tag];
                if (cooldown > 0.0) {
                  continue;
                }
                ActorBody* body = find_actor_body(companion_tag);
                if (body == nullptr || body->dead) {
                  continue;
                }
                dao::world::AreaObject* follower_object = nullptr;
                for (auto& object : ctx.area.objects) {
                  if (object.kind == "creature" && object.tag.has_value() &&
                      lower_text(*object.tag) == companion_tag) {
                    follower_object = &object;
                    break;
                  }
                }
                if (follower_object == nullptr) {
                  continue;
                }
                dao::world::AreaObject* target = nullptr;
                double best_distance = kMeleeReach;
                for (auto& object : ctx.area.objects) {
                  if (object.kind != "creature" || !object.tag.has_value() ||
                      !is_hostile_object(object)) {
                    continue;
                  }
                  const double distance =
                      std::hypot(object.position[0] - follower_object->position[0],
                                 object.position[1] - follower_object->position[1]);
                  if (distance <= best_distance) {
                    best_distance = distance;
                    target = &object;
                  }
                }
                if (target == nullptr) {
                  continue;
                }
                if (best_distance > 1e-4) {
                  const double face_x = target->position[0] - follower_object->position[0];
                  const double face_y = target->position[1] - follower_object->position[1];
                  const double yaw = std::atan2(-face_x, face_y);
                  const double half_yaw = 0.5 * yaw;
                  follower_object->orientation = {0.0, 0.0, std::sin(half_yaw),
                                                  std::cos(half_yaw)};
                  body->home_world = Mat4::multiply(
                      y_up_to_z_up(),
                      dao::render::placement_matrix(follower_object->position,
                                                    follower_object->orientation));
                  body->world = body->home_world;
                }
                const AttackAnimResult attack_anim = trigger_attack_animation(companion_tag);
                cooldown = std::max(1.2, attack_anim.clip_length);
                pending_attacks.push_back(
                    PendingAttack{attack_anim.impact_time, companion_tag,
                                  lower_text(target->tag.value_or("")), 1, false});
              }
            }
            if (controlled_health > 0.0) {
              // Hostile AI: active hostile creatures that perceive the
              // controlled character aggro, nav-path toward them and stop at
              // melee reach, switching to the combat movement clips while
              // moving and restoring their idle clip once in reach.
              constexpr double kHostileAggroRange = 22.0;
              constexpr double kHostileRunThreshold = 4.5;
              for (auto& object : ctx.area.objects) {
                if (object.kind != "creature" || !object.tag.has_value()) {
                  continue;
                }
                const std::string hostile_tag = lower_text(*object.tag);
                if (hostile_tag == controlled_name()) {
                  continue;
                }
                if (!is_hostile_object(object)) {
                  continue;
                }
                ActorBody* body = find_actor_body(hostile_tag);
                if (body == nullptr) {
                  continue;
                }
                const double to_player_x = ctx.player_x - object.position[0];
                const double to_player_y = ctx.player_y - object.position[1];
                const double distance = std::hypot(to_player_x, to_player_y);
                HostileChaseState& chase = hostile_chase[hostile_tag];
                if (distance > kHostileAggroRange) {
                  set_actor_combat_stance(*body, false);
                  chase.aggro_logged = false;
                  chase.stuck_timer = 0.0;
                  chase.direct_fallback = false;
                  continue;
                }
                // Aggro acquisition stays distance-based (phase 114): a
                // strict physics-ray line-of-sight gate here left larder rats
                // standing in place when props/walls sat between them and the
                // player; kept disabled after the phase 119 regression.
                set_actor_combat_stance(*body, true);
                if (body->action_locks_movement) {
                  continue;
                }
                if (!chase.aggro_logged && distance > kMeleeReach) {
                  chase.aggro_logged = true;
                  std::printf("combat: %s aggros %s distance=%.2f\n", hostile_tag.c_str(),
                              controlled_name().c_str(), distance);
                  std::fflush(stdout);
                }
                if (distance <= kMeleeReach) {
                  if (distance > 1e-4) {
                    const double yaw = std::atan2(-to_player_x, to_player_y);
                    const double half_yaw = 0.5 * yaw;
                    object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
                    body->home_world = Mat4::multiply(
                        y_up_to_z_up(),
                        dao::render::placement_matrix(object.position, object.orientation));
                    body->world = body->home_world;
                  }
                  chase.path.clear();
                  chase.has_planned_goal = false;
                  chase.stuck_timer = 0.0;
                  chase.direct_fallback = false;
                  if (body->action_clip == nullptr && body->idle_clip != nullptr &&
                      body->clip != body->idle_clip) {
                    body->switch_animation_clip(body->idle_clip, 1.0);
                  }
                  continue;
                }
                const bool running = distance > kHostileRunThreshold;
                const auto note_stuck = [&] {
                  chase.stuck_timer += dt;
                  if (chase.stuck_timer >= 0.75) {
                    chase.direct_fallback = !chase.direct_fallback;
                    chase.stuck_timer = 0.0;
                    chase.path.clear();
                    chase.has_planned_goal = false;
                    chase.repath_timer = 0.0;
                    if (std::getenv("DAO_COMBAT_DEBUG") != nullptr) {
                      std::printf("hostile chase %s %s dist=%.2f\n", hostile_tag.c_str(),
                                  chase.direct_fallback ? "direct fallback" : "retry nav path",
                                  distance);
                      std::fflush(stdout);
                    }
                  }
                };
                if (std::getenv("DAO_COMBAT_DEBUG") != nullptr && ctx.frame % 20 == 0) {
                  std::printf(
                      "hostile chase %s pos=(%.2f,%.2f) dist=%.2f path=%zu wp=%zu planned=%d "
                      "running=%d\n",
                      hostile_tag.c_str(), object.position[0], object.position[1], distance,
                      chase.path.size(), chase.next_waypoint, chase.has_planned_goal ? 1 : 0,
                      running ? 1 : 0);
                  std::fflush(stdout);
                }
                chase.repath_timer = std::max(0.0, chase.repath_timer - dt);
                double target_x = ctx.player_x;
                double target_y = ctx.player_y;
                if (ctx.navigation && !chase.direct_fallback) {
                  const bool goal_moved =
                      !chase.has_planned_goal ||
                      std::hypot(ctx.player_x - chase.planned_goal[0],
                                 ctx.player_y - chase.planned_goal[1]) > 0.65;
                  const bool path_done =
                      !chase.path.empty() && chase.next_waypoint >= chase.path.size();
                  const bool need_plan =
                      !chase.has_planned_goal || goal_moved || path_done ||
                      (chase.path.empty() && chase.repath_timer <= 0.0);
                  if (need_plan) {
                    chase.path.clear();
                    chase.has_planned_goal = true;
                    chase.planned_goal = {ctx.player_x, ctx.player_y};
                    chase.repath_timer = 0.5;
                    const auto start = nearest_walkable_nav_point(
                        *ctx.navigation, object.position[0], object.position[1]);
                    const auto goal = nearest_walkable_nav_point(
                        *ctx.navigation, ctx.player_x, ctx.player_y);
                    if (start && goal) {
                      try {
                        const auto path = dao::world::find_path(*ctx.navigation, (*start)[0],
                                                                (*start)[1], (*goal)[0],
                                                                (*goal)[1]);
                        if (path) {
                          for (const auto& cell : path->cells) {
                            chase.path.push_back(
                                ctx.navigation->cell_center(cell.first, cell.second));
                          }
                        }
                      } catch (const dao::world::NavGridError&) {
                        chase.path.clear();
                      }
                    }
                    chase.next_waypoint = chase.path.size() > 1 ? 1 : 0;
                  }
                  if (!chase.path.empty()) {
                    while (chase.next_waypoint < chase.path.size() &&
                           std::hypot(chase.path[chase.next_waypoint][0] - object.position[0],
                                      chase.path[chase.next_waypoint][1] - object.position[1]) <
                               0.30) {
                      ++chase.next_waypoint;
                    }
                    if (chase.next_waypoint < chase.path.size()) {
                      target_x = chase.path[chase.next_waypoint][0];
                      target_y = chase.path[chase.next_waypoint][1];
                    } else {
                      chase.path.clear();
                      chase.has_planned_goal = false;
                    }
                  } else if (distance > 2.5) {
                    // No nav route from the hostile's cell (e.g. the player
                    // stands in an off-grid pocket): try direct steering
                    // toward the player; the nav-cell and physics-ray checks
                    // below still prevent walking through walls/props.
                    target_x = ctx.player_x;
                    target_y = ctx.player_y;
                    if (std::getenv("DAO_COMBAT_DEBUG") != nullptr && ctx.frame % 60 == 0) {
                      std::printf("hostile chase %s direct fallback dist=%.2f\n",
                                  hostile_tag.c_str(), distance);
                      std::fflush(stdout);
                    }
                  }
                }
                const double to_target_x = target_x - object.position[0];
                const double to_target_y = target_y - object.position[1];
                const double target_distance = std::hypot(to_target_x, to_target_y);
                if (target_distance <= 1e-4) {
                  continue;
                }
                const double dir_x = to_target_x / target_distance;
                const double dir_y = to_target_y / target_distance;
                double speed =
                    running ? std::max(1.0, body->run_speed) : std::max(0.5, body->walk_speed);
                if (body->combat_stance) {
                  if (running) {
                    if (body->combat_speed > 0.0) {
                      speed = body->combat_speed;
                    }
                  } else if (body->combat_strafe_speed > 0.0) {
                    speed = body->combat_strafe_speed;
                  } else if (body->combat_speed > 0.0) {
                    speed = body->combat_speed;
                  }
                }
                const double step = std::min(
                    {speed * dt, target_distance, std::max(0.0, distance - 1.65)});
                if (step <= 1e-5) {
                  if (std::getenv("DAO_COMBAT_DEBUG") != nullptr && ctx.frame % 20 == 0) {
                    std::printf("hostile chase %s blocked: step=%.4f dt=%.3f target=(%.2f,%.2f)\n",
                                hostile_tag.c_str(), step, dt, target_x, target_y);
                    std::fflush(stdout);
                  }
                  note_stuck();
                  continue;
                }
                const double next_x = object.position[0] + dir_x * step;
                const double next_y = object.position[1] + dir_y * step;
                if (ctx.navigation && !chase.direct_fallback &&
                    !ctx.navigation->is_walkable(next_x, next_y)) {
                  if (std::getenv("DAO_COMBAT_DEBUG") != nullptr && ctx.frame % 20 == 0) {
                    std::printf("hostile chase %s blocked: next=(%.2f,%.2f) off-nav\n",
                                hostile_tag.c_str(), next_x, next_y);
                    std::fflush(stdout);
                  }
                  note_stuck();
                  continue;
                }
                const bool following_nav_waypoint =
                    ctx.navigation && !chase.direct_fallback && !chase.path.empty();
                if (!following_nav_waypoint && ctx.walk_body && ctx.walk_body->world &&
                    !follower_heading_clear(*ctx.walk_body->world, object.position, dir_x, dir_y,
                                            std::max(0.25, step + 0.2))) {
                  if (std::getenv("DAO_COMBAT_DEBUG") != nullptr && ctx.frame % 20 == 0) {
                    std::printf("hostile chase %s blocked: ray dir=(%.2f,%.2f)\n",
                                hostile_tag.c_str(), dir_x, dir_y);
                    std::fflush(stdout);
                  }
                  note_stuck();
                  continue;
                }
                chase.stuck_timer = 0.0;
                const double yaw = std::atan2(-dir_x, dir_y);
                const double half_yaw = 0.5 * yaw;
                object.position[0] = next_x;
                object.position[1] = next_y;
                object.orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
                body->home_world = Mat4::multiply(
                    y_up_to_z_up(),
                    dao::render::placement_matrix(object.position, object.orientation));
                body->world = body->home_world;
                if (body->walk_clip == nullptr && body->run_clip == nullptr) {
                  if (const CombatAnimSet* set = combat_set_for(
                          body->combat_tree, body->die_tree, body->movement_tree,
                          body->overlay_tree);
                      set != nullptr) {
                    body->walk_clip = set->walk;
                    body->run_clip = set->run;
                  }
                }
                {
                  const dao::world::Animation* move_clip = nullptr;
                  double rate = 1.0;
                  if (running && body->run_clip != nullptr) {
                    move_clip = body->run_clip;
                    rate = body->combat_stance ? body->combat_run_rate
                                               : body->run_animation_rate;
                  } else if (body->walk_clip != nullptr) {
                    move_clip = body->walk_clip;
                    rate = body->combat_stance ? body->combat_walk_rate
                                               : body->walk_animation_rate;
                  } else if (body->run_clip != nullptr) {
                    move_clip = body->run_clip;
                    rate = body->combat_stance ? body->combat_run_rate
                                               : body->run_animation_rate;
                  }
                  if (move_clip != nullptr) {
                    body->switch_animation_clip(move_clip, rate);
                  }
                }
              }
              for (auto& object : ctx.area.objects) {
                if (object.kind != "creature" || !object.tag.has_value() ||
                    lower_text(*object.tag) == controlled_name()) {
                  continue;
                }
                if (!is_hostile_object(object)) {
                  continue;
                }
                const double distance =
                    std::hypot(object.position[0] - ctx.player_x, object.position[1] - ctx.player_y);
                if (distance > kMeleeReach) {
                  continue;
                }
                const std::string attacker_tag = lower_text(*object.tag);
                double& cooldown = hostile_attack_cooldowns[attacker_tag];
                if (cooldown > 0.0) {
                  continue;
                }
                const AttackAnimResult attack_anim = trigger_attack_animation(attacker_tag);
                cooldown = std::max(1.5, attack_anim.clip_length);
                pending_attacks.push_back(PendingAttack{attack_anim.impact_time, attacker_tag,
                                                        controlled_name(), 1, true});
              }
            }
            // Weapon draw/sheath animations and socket switching. The weapon
            // tree's enter/exit clips carry Equip Right/Left (event ids 3/4)
            // and Unequip Right/Left (5/6) events; the model switches from
            // its bitm_base sheathed node (back/hip) to the drawn hand node
            // at the event time.
            {
              std::map<const void*, bool> handled_owners;
              const bool equip_debug = std::getenv("DAO_COMBAT_DEBUG") != nullptr;
              for (auto& weapon : ctx.animated_actors) {
                if (!weapon || !weapon->equip_weapon_model) {
                  continue;
                }
                const void* key =
                    weapon->equip_weapon_owner_player
                        ? static_cast<const void*>(&ctx.player_body)
                        : static_cast<const void*>(weapon->equip_owner_body);
                if (key == nullptr || handled_owners.find(key) != handled_owners.end()) {
                  continue;
                }
                handled_owners.emplace(key, true);
                PlayerBody* pb = weapon->equip_weapon_owner_player ? &ctx.player_body : nullptr;
                ActorBody* ab = weapon->equip_weapon_owner_player ? nullptr : weapon->equip_owner_body;
                if (pb != nullptr && !pb->active) {
                  continue;
                }
                if (ab != nullptr && (!ab->actor_active || ab->dead)) {
                  continue;
                }
                const bool desired_drawn =
                    pb != nullptr ? pb->combat_stance : ab->combat_stance;
                const CombatAnimSet* set =
                    pb != nullptr
                        ? combat_set_for(pb->combat_tree, pb->die_tree, {},
                                         pb->overlay_tree)
                        : combat_set_for(ab->combat_tree, ab->die_tree, ab->movement_tree,
                                         ab->overlay_tree);
                const dao::world::Animation* action_clip =
                    pb != nullptr ? pb->action_clip : ab->action_clip;
                const double action_time =
                    pb != nullptr ? pb->action_time : ab->action_time;
                const bool playing =
                    pb != nullptr ? pb->action_playing() : ab->action_playing();
                const std::string owner_label =
                    pb != nullptr ? controlled_name() : lower_text(ab->source_tag);
                WeaponDrawState& st = weapon_draw_states[key];
                const auto start_action = [&](const dao::world::Animation* clip) {
                  if (pb != nullptr) {
                    pb->play_action_clip(clip, 1.0, false, false, false);
                  } else {
                    ab->play_action_clip(clip, 1.0, false, false, false);
                  }
                };
                bool just_started = false;
                if (st.phase == 0 && desired_drawn && !playing) {
                  if (set != nullptr && set->enter != nullptr) {
                    start_action(set->enter);
                    if (pb != nullptr) {
                      pb->action_locks_movement = true;
                    } else {
                      ab->action_locks_movement = true;
                    }
                    st.phase = 1;
                    just_started = true;
                    if (equip_debug) {
                      std::printf("equip: %s draws weapon clip=%s\n", owner_label.c_str(),
                                  set->enter->name.c_str());
                      std::fflush(stdout);
                    }
                  } else {
                    st.main_drawn = true;
                    st.off_drawn = true;
                    st.phase = 2;
                  }
                } else if (st.phase == 0 && desired_drawn && playing) {
                  // An attack/hit action started while still sheathed: don't
                  // interrupt it, but put the weapon in the hand immediately.
                  if (equip_debug) {
                    std::printf("equip: %s busy action while sheathed; drawing immediately\n",
                                owner_label.c_str());
                    std::fflush(stdout);
                  }
                  st.main_drawn = true;
                  st.off_drawn = true;
                  st.phase = 2;
                } else if (st.phase == 2 && !desired_drawn && !playing) {
                  if (set != nullptr && set->exit != nullptr) {
                    start_action(set->exit);
                    if (pb != nullptr) {
                      pb->action_locks_movement = true;
                    } else {
                      ab->action_locks_movement = true;
                    }
                    st.phase = 3;
                    just_started = true;
                    if (equip_debug) {
                      std::printf("equip: %s sheathes weapon clip=%s\n", owner_label.c_str(),
                                  set->exit->name.c_str());
                      std::fflush(stdout);
                    }
                  } else {
                    st.main_drawn = false;
                    st.off_drawn = false;
                    st.phase = 0;
                  }
                }
                if (just_started) {
                  // The action started this tick; event timing is checked on
                  // subsequent frames once advance_animation has advanced it.
                } else if (st.phase == 1) {
                  const bool enter_playing = set != nullptr && set->enter != nullptr &&
                                             playing && action_clip == set->enter;
                  if (enter_playing) {
                    if (!st.main_drawn && set->enter_main_time >= 0.0 &&
                        action_time >= set->enter_main_time) {
                      st.main_drawn = true;
                      if (equip_debug) {
                        std::printf("equip: %s main weapon drawn t=%.2f\n", owner_label.c_str(),
                                    action_time);
                        std::fflush(stdout);
                      }
                    }
                    if (!st.off_drawn && set->enter_off_time >= 0.0 &&
                        action_time >= set->enter_off_time) {
                      st.off_drawn = true;
                      if (equip_debug) {
                        std::printf("equip: %s offhand weapon drawn t=%.2f\n",
                                    owner_label.c_str(), action_time);
                        std::fflush(stdout);
                      }
                    }
                  } else {
                    if (equip_debug) {
                      std::printf("equip: %s draw action ended/overridden (playing=%d)\n",
                                  owner_label.c_str(), playing ? 1 : 0);
                      std::fflush(stdout);
                    }
                    st.main_drawn = true;
                    st.off_drawn = true;
                    st.phase = 2;
                    if (pb != nullptr) {
                      pb->action_locks_movement = false;
                    } else {
                      ab->action_locks_movement = false;
                    }
                  }
                } else if (st.phase == 3) {
                  const bool exit_playing = set != nullptr && set->exit != nullptr &&
                                            playing && action_clip == set->exit;
                  if (exit_playing) {
                    if (st.main_drawn && set->exit_main_time >= 0.0 &&
                        action_time >= set->exit_main_time) {
                      st.main_drawn = false;
                      if (equip_debug) {
                        std::printf("equip: %s main weapon sheathed t=%.2f\n",
                                    owner_label.c_str(), action_time);
                        std::fflush(stdout);
                      }
                    }
                    if (st.off_drawn && set->exit_off_time >= 0.0 &&
                        action_time >= set->exit_off_time) {
                      st.off_drawn = false;
                      if (equip_debug) {
                        std::printf("equip: %s offhand weapon sheathed t=%.2f\n",
                                    owner_label.c_str(), action_time);
                        std::fflush(stdout);
                      }
                    }
                  } else {
                    if (equip_debug) {
                      std::printf("equip: %s sheathe action ended/overridden (playing=%d)\n",
                                  owner_label.c_str(), playing ? 1 : 0);
                      std::fflush(stdout);
                    }
                    st.main_drawn = false;
                    st.off_drawn = false;
                    st.phase = 0;
                    if (pb != nullptr) {
                      pb->action_locks_movement = false;
                    } else {
                      ab->action_locks_movement = false;
                    }
                  }
                }
              }
              for (auto& weapon : ctx.animated_actors) {
                if (!weapon || !weapon->equip_weapon_model) {
                  continue;
                }
                const void* key =
                    weapon->equip_weapon_owner_player
                        ? static_cast<const void*>(&ctx.player_body)
                        : static_cast<const void*>(weapon->equip_owner_body);
                const auto found = weapon_draw_states.find(key);
                if (found == weapon_draw_states.end()) {
                  continue;
                }
                const bool drawn = weapon->equip_weapon_slot == 0 ? found->second.main_drawn
                                                                  : found->second.off_drawn;
                weapon->equip_weapon_node = drawn ? weapon->equip_weapon_drawn_node
                                                  : weapon->equip_weapon_sheathed_node;
              }
            }
          }
          // Story triggers for the Highever kitchen larder (bhn100pt_cook):
          // agreeing to fetch the dog (flag 4) moves the two kitchen servants
          // to their waypoints and auto-starts the dog sniff conversation when
          // the controlled character enters the larder.
          if (!ctx.dialogue.active() && !ctx.dialogue_cut_active &&
              !ctx.dialogue_camera_active && !ctx.script_cut_playback && !ctx.cut_playback &&
              ctx.plot_state != nullptr) {
            // ``bhn100pt_cook`` flag 3 is BHN_COOK_DOG_PLOT_GIVEN (the cook
            // agreement response). Scripted AddCommand requests now drive the
            // servants toward bhn100wp_servantf/m and the ambient pattern
            // variables select their chore clips.
            const auto waypoint_position = [&](const std::string& tag)
                -> std::optional<std::array<double, 2>> {
              for (const auto& object : ctx.area.objects) {
                if (object.tag.has_value() && lower_text(*object.tag) == tag) {
                  return std::array<double, 2>{object.position[0], object.position[1]};
                }
              }
              return std::nullopt;
            };
            const auto load_command_clip =
                [&](const char* name) -> const dao::world::Animation* {
              auto cached = ctx.idle_cache.find(name);
              if (cached == ctx.idle_cache.end()) {
                const auto resolution = ctx.manager.resolve(name);
                if (resolution.missing()) {
                  return nullptr;
                }
                try {
                  cached = ctx.idle_cache
                               .emplace(name, dao::world::parse_ani(
                                                  dao::content::read_entry_payload(
                                                      ctx.manager.root() /
                                                          resolution.winner->container,
                                                      resolution.winner->name),
                                                  name))
                               .first;
                } catch (const std::exception&) {
                  return nullptr;
                }
              }
              return &cached->second;
            };
            const auto complete_command = [&](const std::string& tag) {
              auto queue_it = command_queues.find(tag);
              if (queue_it == command_queues.end() || queue_it->second.empty()) {
                return;
              }
              const auto command = queue_it->second.front();
              queue_it->second.pop_front();
              command_wait_remaining.erase(tag);
              std::printf("command: %s complete type=%d\n", tag.c_str(), command.type);
              std::fflush(stdout);
              dao::content::GameEvent complete_event;
              complete_event.kind = "command_complete";
              complete_event.type_id = 36;  // EVENT_TYPE_COMMAND_COMPLETE
              complete_event.creator = dao::content::ObjectRef{tag, "creature"};
              complete_event.objects.push_back(dao::content::ObjectRef{tag, "creature"});
              const auto command_object = command.objects.find(0);
              if (command_object != command.objects.end()) {
                complete_event.objects.push_back(command_object->second);
              }
              complete_event.integers[0] = command.type;
              complete_event.integers[1] = 1;  // COMMAND_SUCCESSFUL
              dao::content::SignalEventRequest signal;
              signal.object = dao::content::ObjectRef{tag, "creature"};
              signal.event = std::move(complete_event);
              ctx.pending_script_requests.signals.push_back(std::move(signal));
            };
            for (auto& [command_tag, commands] : command_queues) {
              if (commands.empty()) {
                continue;
              }
              auto& command = commands.front();
              if (command.type == 20 || command.type == 21) {
                bool already_moving = false;
                for (const auto& move : servant_moves) {
                  if (move.tag == command_tag && move.next_waypoint < move.path.size()) {
                    already_moving = true;
                    break;
                  }
                }
                if (already_moving) {
                  continue;
                }
                if (command.type == 20) {
                  std::printf("command: %s MoveToLocation unsupported; completing\n",
                              command_tag.c_str());
                  std::fflush(stdout);
                  complete_command(command_tag);
                  continue;
                }
                std::string target_tag;
                const auto object_it = command.objects.find(0);
                if (object_it != command.objects.end()) {
                  target_tag = lower_text(object_it->second.tag);
                }
                const auto target = waypoint_position(target_tag);
                const dao::world::AreaObject* creature = nullptr;
                for (const auto& object : ctx.area.objects) {
                  if (object.kind == "creature" && object.tag.has_value() &&
                      lower_text(*object.tag) == command_tag) {
                    creature = &object;
                    break;
                  }
                }
                if (!target || creature == nullptr) {
                  std::printf("command: %s MoveToObject target '%s' not found\n",
                              command_tag.c_str(), target_tag.c_str());
                  std::fflush(stdout);
                  complete_command(command_tag);
                  continue;
                }
                ServantMove move;
                move.tag = command_tag;
                move.target = *target;
                if (ctx.navigation) {
                  try {
                    const auto start = nearest_walkable_nav_point(
                        *ctx.navigation, creature->position[0], creature->position[1]);
                    const auto goal =
                        nearest_walkable_nav_point(*ctx.navigation, (*target)[0], (*target)[1]);
                    if (start && goal) {
                      const auto path = dao::world::find_path(
                          *ctx.navigation, (*start)[0], (*start)[1], (*goal)[0], (*goal)[1]);
                      if (path) {
                        for (const auto& cell : path->cells) {
                          move.path.push_back(
                              ctx.navigation->cell_center(cell.first, cell.second));
                        }
                      }
                    }
                  } catch (const dao::world::NavGridError&) {
                    move.path.clear();
                  }
                }
                if (move.path.empty()) {
                  move.path.push_back(*target);
                }
                move.next_waypoint = 0;
                ambient_applied_pattern[command_tag] = 0;
                std::printf("command: %s MoveToObject -> %s\n", command_tag.c_str(),
                            target_tag.c_str());
                std::fflush(stdout);
                servant_moves.push_back(std::move(move));
              } else if (command.type == 14) {
                const auto anim_id = command.integers.empty()
                                         ? 0
                                         : static_cast<int>(command.integers.begin()->second);
                const std::string clip_name = ctx.ambient_animations.clip_for_anim_id(anim_id);
                const dao::world::Animation* clip =
                    clip_name.empty() ? nullptr : load_command_clip(clip_name.c_str());
                if (clip != nullptr) {
                  for (auto& body : ctx.animated_actors) {
                    if (body != nullptr && lower_text(body->source_tag) == command_tag) {
                      body->switch_animation_clip(clip, 1.0);
                      body->idle_clip = clip;
                      break;
                    }
                  }
                }
                std::printf("command: %s PlayAnimation id=%d clip=%s\n", command_tag.c_str(),
                            anim_id, clip_name.c_str());
                std::fflush(stdout);
                complete_command(command_tag);
              } else if (command.type == 13) {
                double& remaining = command_wait_remaining[command_tag];
                if (remaining <= 0.0) {
                  const auto wait_it = command.floats.find(0);
                  remaining = wait_it != command.floats.end() ? wait_it->second : 0.0;
                }
                remaining -= dt;
                if (remaining <= 0.0) {
                  complete_command(command_tag);
                }
              } else if (command.type == 9) {
                // COMMAND_TYPE_JUMP_TO_OBJECT (580): teleport the creature to
                // the target object's position, keeping its own z/yaw. Used by
                // gen00pt_party to pull the recruited dog next to the hero.
                std::string target_tag;
                const auto object_it = command.objects.find(0);
                if (object_it != command.objects.end()) {
                  target_tag = lower_text(object_it->second.tag);
                }
                dao::world::AreaObject* creature = nullptr;
                dao::world::AreaObject* target_obj = nullptr;
                for (auto& object : ctx.area.objects) {
                  if (!object.tag.has_value()) {
                    continue;
                  }
                  if (object.kind == "creature" && lower_text(*object.tag) == command_tag) {
                    creature = &object;
                  } else if (lower_text(*object.tag) == target_tag) {
                    target_obj = &object;
                  }
                }
                if (creature != nullptr && target_obj != nullptr && creature != target_obj) {
                  creature->position[0] = target_obj->position[0];
                  creature->position[1] = target_obj->position[1];
                  creature->position[2] = target_obj->position[2];
                  creature->orientation = target_obj->orientation;
                  for (auto& body : ctx.animated_actors) {
                    if (body != nullptr && lower_text(body->source_tag) == command_tag) {
                      body->home_world =
                          Mat4::multiply(y_up_to_z_up(),
                                         dao::render::placement_matrix(creature->position,
                                                                     creature->orientation));
                      body->world = body->home_world;
                      break;
                    }
                  }
                  std::printf("command: %s JumpToObject -> %s (%.2f, %.2f)\n",
                              command_tag.c_str(), target_tag.c_str(), creature->position[0],
                              creature->position[1]);
                } else {
                  std::printf("command: %s JumpToObject target '%s' unavailable\n",
                              command_tag.c_str(), target_tag.c_str());
                }
                std::fflush(stdout);
                complete_command(command_tag);
              } else {
                std::printf("command: %s unhandled type=%d; completing\n",
                            command_tag.c_str(), command.type);
                std::fflush(stdout);
                complete_command(command_tag);
              }
            }
            for (auto& move : servant_moves) {
              if (move.next_waypoint >= move.path.size()) {
                continue;
              }
              dao::world::AreaObject* creature = nullptr;
              for (auto& object : ctx.area.objects) {
                if (object.kind == "creature" && object.tag.has_value() &&
                    lower_text(*object.tag) == move.tag) {
                  creature = &object;
                  break;
                }
              }
              if (creature == nullptr) {
                continue;
              }
              const auto waypoint = move.path[move.next_waypoint];
              const double dx = waypoint[0] - creature->position[0];
              const double dy = waypoint[1] - creature->position[1];
              const double distance = std::hypot(dx, dy);
              if (distance <= 0.30) {
                ++move.next_waypoint;
                if (move.next_waypoint >= move.path.size()) {
                  complete_command(move.tag);
                }
                for (auto& body : ctx.animated_actors) {
                  if (body != nullptr && lower_text(body->source_tag) == move.tag) {
                    if (body->idle_clip != nullptr && body->clip != body->idle_clip) {
                      body->switch_animation_clip(body->idle_clip, 1.0);
                    }
                    break;
                  }
                }
                continue;
              }
              const double speed = 1.2;
              const double step = std::min(distance, speed * dt);
              const double dir_x = dx / distance;
              const double dir_y = dy / distance;
              creature->position[0] += dir_x * step;
              creature->position[1] += dir_y * step;
              const double yaw = std::atan2(-dir_x, dir_y);
              const double half_yaw = 0.5 * yaw;
              creature->orientation = {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)};
              const dao::world::Animation* walk_clip = load_command_clip("mov.walkf.ani");
              for (auto& body : ctx.animated_actors) {
                if (body != nullptr && lower_text(body->source_tag) == move.tag) {
                  if (body->idle_clip == nullptr) {
                    body->idle_clip = body->clip;
                  }
                  if (walk_clip != nullptr && body->clip != walk_clip) {
                    body->switch_animation_clip(walk_clip, 1.0);
                  }
                  body->home_world = Mat4::multiply(
                      y_up_to_z_up(),
                      dao::render::placement_matrix(creature->position, creature->orientation));
                  body->world = body->home_world;
                  break;
                }
              }
            }
            servant_moves.erase(
                std::remove_if(servant_moves.begin(), servant_moves.end(),
                               [](const ServantMove& move) {
                                 return move.next_waypoint >= move.path.size();
                               }),
                servant_moves.end());
            if (ctx.script_objects != nullptr) {
              for (const auto& object : *ctx.script_objects) {
                const std::string tag = lower_text(object.tag);
                const auto queue_it = command_queues.find(tag);
                if (queue_it != command_queues.end() && !queue_it->second.empty()) {
                  continue;
                }
                bool moving = false;
                for (const auto& move : servant_moves) {
                  if (move.tag == tag && move.next_waypoint < move.path.size()) {
                    moving = true;
                    break;
                  }
                }
                if (moving) {
                  continue;
                }
                const auto pattern_it = object.variables.find("AMBIENT_ANIM_PATTERN");
                if (pattern_it == object.variables.end()) {
                  continue;
                }
                int pattern = 0;
                try {
                  pattern = std::stoi(pattern_it->second);
                } catch (const std::exception&) {
                  continue;
                }
                if (pattern <= 0 || ambient_applied_pattern[tag] == pattern) {
                  continue;
                }
                const auto [clip_name, phase] =
                    ctx.ambient_animations.ambient_for(tag, pattern, {}, &ctx.manager);
                (void)phase;
                const dao::world::Animation* clip =
                    clip_name.empty() ? nullptr : load_command_clip(clip_name.c_str());
                if (clip == nullptr) {
                  std::printf("ambient: %s pattern=%d clip=%s unavailable\n", tag.c_str(),
                              pattern, clip_name.c_str());
                  std::fflush(stdout);
                  ambient_applied_pattern[tag] = pattern;
                  continue;
                }
                for (auto& body : ctx.animated_actors) {
                  if (body != nullptr && lower_text(body->source_tag) == tag) {
                    body->switch_animation_clip(clip, 1.0);
                    body->idle_clip = clip;
                    break;
                  }
                }
                ambient_applied_pattern[tag] = pattern;
                std::printf("ambient: %s pattern=%d clip=%s\n", tag.c_str(), pattern,
                            clip_name.c_str());
                std::fflush(stdout);
              }
            }
          }
          if (ctx.player_body.active) {
            const double body_x = ctx.controlled_tag.empty() ? ctx.player_x : ctx.hero_x;
            const double body_y = ctx.controlled_tag.empty() ? ctx.player_y : ctx.hero_y;
            const double body_z = ctx.controlled_tag.empty() ? ctx.player_z : ctx.hero_z;
            const double body_yaw = ctx.controlled_tag.empty() ? ctx.player_yaw : ctx.hero_yaw;
            const double half_yaw = 0.5 * body_yaw;
            ctx.player_body.set_pose({body_x, body_y, body_z},
                                 {0.0, 0.0, std::sin(half_yaw), std::cos(half_yaw)});
          }
          // Area (x, y, z) -> render (x, z, -y); look a little above the feet.
          const std::array<double, 3> walk_target{ctx.player_x, ctx.player_z + 1.5, -ctx.player_y};
          const double follow_distance = std::max(2.0, static_cast<double>(ctx.distance));
          ctx.player_body.advance_animation(
              dt, ctx.controlled_tag.empty() ? ctx.player_moving : ctx.hero_moving, ctx.jogging);
          // Walk-mode camera collision: keep the original third-person orbit,
          // but do not let the eye pass into walls/floor/roof. Cast a ray from
          // the player's head to the desired eye in the same Jolt world the
          // capsule walks in and pull the camera in before any hit.
          double effective_distance = follow_distance;
          const std::array<double, 3> head_area{ctx.player_x, ctx.player_y, ctx.player_z + 1.5};
          const auto desired_eye = ctx.orbit_eye(walk_target, ctx.cam_yaw, ctx.cam_pitch, follow_distance);
          const std::array<double, 3> desired_eye_area{desired_eye[0], -desired_eye[2],
                                                       desired_eye[1]};
          {
            std::array<double, 3> offset_area{desired_eye_area[0] - head_area[0],
                                              desired_eye_area[1] - head_area[1],
                                              desired_eye_area[2] - head_area[2]};
            const double length = std::sqrt(offset_area[0] * offset_area[0] +
                                            offset_area[1] * offset_area[1] +
                                            offset_area[2] * offset_area[2]);
            if (length > 1e-4) {
              const std::array<double, 3> direction{offset_area[0] / length,
                                                    offset_area[1] / length,
                                                    offset_area[2] / length};
              if (!ctx.noclip && ctx.walk_body && ctx.walk_body->world) {
                dao::physics::RaycastHit hit;
                if (ctx.walk_body->world->raycast(head_area, direction, length, hit)) {
                  effective_distance = std::clamp(hit.distance - 0.25, 0.25, follow_distance);
                }
              }
            }
          }
          // Keep the eye above the floor even if collision geometry is sparse:
          // with a downward pitch the orbit lowers the eye, so cap the distance
          // at the point where it would reach the player's foot height + margin.
          const double min_eye_height = ctx.player_z + 0.35;
          const double sin_pitch = std::sin(ctx.cam_pitch);
          if (!ctx.noclip && sin_pitch < -1e-3 &&
              walk_target[1] + effective_distance * sin_pitch < min_eye_height) {
            const double max_distance =
                (min_eye_height - walk_target[1]) / sin_pitch;
            if (max_distance > 0.0) {
              effective_distance = std::min(effective_distance, max_distance);
            }
          }
          const auto walk_eye = ctx.orbit_eye(walk_target, ctx.cam_yaw, ctx.cam_pitch, effective_distance);
          if (std::getenv("DAO_CAM_DEBUG") != nullptr) {
            std::cerr << "camera walk eye " << walk_eye[0] << ' ' << walk_eye[1] << ' '
                      << walk_eye[2] << " target " << walk_target[0] << ' ' << walk_target[1]
                      << ' ' << walk_target[2] << " desired " << follow_distance << " actual "
                      << effective_distance << std::endl;
          }
          const auto walk_projection =
              ctx.build_projection(walk_target, ctx.cam_yaw, ctx.cam_pitch, effective_distance);
          const AreaObject* new_hovered = nullptr;
          if (!ctx.game_menu.active() && ctx.hover_mouse_valid && !ctx.no_hud && !ctx.noclip &&
              !ctx.mouse_look && !ctx.dialogue.active() && !ctx.dialogue_cut_active &&
              !ctx.dialogue_camera_active && !hud_pointer_over_main()) {
            std::array<double, 3> forward{walk_target[0] - walk_eye[0],
                                          walk_target[1] - walk_eye[1],
                                          walk_target[2] - walk_eye[2]};
            const double forward_len = std::sqrt(forward[0] * forward[0] +
                                                  forward[1] * forward[1] +
                                                  forward[2] * forward[2]);
            if (forward_len > 1e-9) {
              for (double& value : forward) {
                value /= forward_len;
              }
              std::array<double, 3> right{
                  forward[1] * ctx.world_up[2] - forward[2] * ctx.world_up[1],
                  forward[2] * ctx.world_up[0] - forward[0] * ctx.world_up[2],
                  forward[0] * ctx.world_up[1] - forward[1] * ctx.world_up[0]};
              const double right_len = std::sqrt(right[0] * right[0] + right[1] * right[1] +
                                                 right[2] * right[2]);
              if (right_len > 1e-9) {
                for (double& value : right) {
                  value /= right_len;
                }
                const std::array<double, 3> up{right[1] * forward[2] - right[2] * forward[1],
                                               right[2] * forward[0] - right[0] * forward[2],
                                               right[0] * forward[1] - right[1] * forward[0]};
                const double aspect = static_cast<double>(ctx.render_width) / ctx.render_height;
                const double tan_half = std::tan(0.45);
                const double ndc_x =
                    static_cast<double>(ctx.hover_mouse_x) / ctx.render_width * 2.0 - 1.0;
                const double ndc_y =
                    1.0 - static_cast<double>(ctx.hover_mouse_y) / ctx.render_height * 2.0;
                std::array<double, 3> direction{
                    forward[0] + right[0] * ndc_x * aspect * tan_half + up[0] * ndc_y * tan_half,
                    forward[1] + right[1] * ndc_x * aspect * tan_half + up[1] * ndc_y * tan_half,
                    forward[2] + right[2] * ndc_x * aspect * tan_half + up[2] * ndc_y * tan_half};
                const double direction_len =
                    std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                              direction[2] * direction[2]);
                if (direction_len > 1e-9) {
                  for (double& value : direction) {
                    value /= direction_len;
                  }
                  // Render (x, y, z) = area (x, z, -y).
                  const std::array<double, 3> origin{walk_eye[0], -walk_eye[2], walk_eye[1]};
                  const std::array<double, 3> ray{direction[0], -direction[2], direction[1]};
                  double best_t = std::numeric_limits<double>::max();
                  for (const auto* creature : ctx.creatures) {
                    if (!creature->active.value_or(true)) {
                      continue;
                    }
                    if (creature->max_health.value_or(0) > 0 &&
                        creature->health.value_or(0) <= 0) {
                      continue;
                    }
                    if (creature->tag.has_value()) {
                      ActorBody* body = find_actor_body(lower_text(*creature->tag));
                      if (body != nullptr && (body->dead || !body->actor_active)) {
                        continue;
                      }
                    }
                    std::array<double, 3> minimum{};
                    std::array<double, 3> maximum{};
                    if (!creature_pick_bounds(*creature, minimum, maximum)) {
                      continue;
                    }
                    double t_min = 0.0;
                    double t_max = std::numeric_limits<double>::max();
                    bool hit = true;
                    for (int axis = 0; axis < 3; ++axis) {
                      if (std::abs(ray[axis]) < 1e-9) {
                        if (origin[axis] < minimum[axis] || origin[axis] > maximum[axis]) {
                          hit = false;
                        }
                        continue;
                      }
                      double t1 = (minimum[axis] - origin[axis]) / ray[axis];
                      double t2 = (maximum[axis] - origin[axis]) / ray[axis];
                      if (t1 > t2) {
                        std::swap(t1, t2);
                      }
                      t_min = std::max(t_min, t1);
                      t_max = std::min(t_max, t2);
                      if (t_min > t_max) {
                        hit = false;
                      }
                    }
                    if (!hit || t_max < 0.0 || t_max > 25.0 || t_min >= best_t) {
                      continue;
                    }
                    if (ctx.walk_body && ctx.walk_body->world && t_min > 0.0) {
                      dao::physics::RaycastHit occluder;
                      if (ctx.walk_body->world->raycast(origin, ray, t_min, occluder) &&
                          occluder.distance < t_min - 0.05) {
                        continue;
                      }
                    }
                    const double distance_to_player =
                        std::hypot(creature->position[0] - ctx.player_x,
                                   creature->position[1] - ctx.player_y);
                    if (distance_to_player > 20.0) {
                      continue;
                    }
                    best_t = t_min;
                    new_hovered = creature;
                  }
                }
              }
            }
          }
          ctx.hovered_creature = new_hovered;
          ctx.hover_glow_tag.clear();
          ctx.hover_glow_hostile = false;
          if (!ctx.dialogue.active() && ctx.hovered_creature != nullptr &&
              ctx.hovered_creature->tag.has_value()) {
            ctx.hover_glow_tag = lower_text(*ctx.hovered_creature->tag);
            ctx.hover_glow_hostile = is_hostile_object(*ctx.hovered_creature);
          }
          if (std::getenv("DAO_HOVER_DEBUG") != nullptr &&
              (ctx.hovered_creature != ctx.last_debug_hovered || ctx.frame <= 2)) {
            ctx.last_debug_hovered = ctx.hovered_creature;
            std::fprintf(stderr, "hover: frame=%d mouse=(%d,%d) tag=%s\n", ctx.frame,
                         ctx.hover_mouse_x, ctx.hover_mouse_y,
                         ctx.hovered_creature != nullptr
                             ? ctx.hovered_creature->tag.value_or("(untagged)").c_str()
                             : "(none)");
          }
          prof_mark(prof_pick_ms);
          sync_menu_backdrop();
          ctx.draw_scene(walk_projection, walk_eye, walk_target);
          prof_mark(prof_walk_scene_ms);
          if (ctx.hovered_creature != nullptr && ctx.hover_face != nullptr) {
            const TalkTexts& texts = ctx.load_texts();
            std::string display_name;
            if (ctx.hovered_creature->template_resref.has_value()) {
              display_name = resolve_template_display_name(
                  ctx.manager, texts, *ctx.hovered_creature->template_resref, ctx.dialogue_name_cache);
            }
            if (display_name.empty()) {
              display_name = ctx.hovered_creature->tag.value_or("");
            }
            if (!display_name.empty()) {
              int rank = 0;
              if (ctx.hovered_creature->template_resref.has_value()) {
                rank = resolve_template_rank(ctx.manager, *ctx.hovered_creature->template_resref,
                                             ctx.hover_rank_cache);
              }
              std::array<float, 3> name_rgb{1.0F, 1.0F, 1.0F};
              if (ctx.creature_ranks.has_value()) {
                for (const auto& row : ctx.creature_ranks->rows) {
                  const auto id_hash = ctx.creature_ranks->columns.empty()
                                           ? 0u
                                           : ctx.creature_ranks->columns.front();
                  const double row_id =
                      la_gda_number(*ctx.creature_ranks, row, id_hash, -1.0);
                  if (static_cast<int>(std::lround(row_id)) != rank) {
                    continue;
                  }
                  const double colour_value =
                      la_gda_number(*ctx.creature_ranks, row, 3521861138u, 16777215.0);
                  const auto packed = static_cast<std::uint32_t>(std::lround(colour_value));
                  name_rgb = {static_cast<float>((packed >> 16) & 0xFF) / 255.0F,
                              static_cast<float>((packed >> 8) & 0xFF) / 255.0F,
                              static_cast<float>(packed & 0xFF) / 255.0F};
                  break;
                }
              }
              const auto& pos = ctx.hovered_creature->position;
              double point_x = pos[0];
              double point_y = pos[2] + 1.75 + 0.1;
              double point_z = -pos[1];
              std::array<double, 3> name_min{};
              std::array<double, 3> name_max{};
              if (creature_pick_bounds(*ctx.hovered_creature, name_min, name_max)) {
                point_x = 0.5 * (name_min[0] + name_max[0]);
                point_y = name_max[2] + 0.10;
                point_z = -0.5 * (name_min[1] + name_max[1]);
              }
              const auto& m = walk_projection;
              const float cx = m.m[0] * point_x + m.m[4] * point_y + m.m[8] * point_z + m.m[12];
              const float cy = m.m[1] * point_x + m.m[5] * point_y + m.m[9] * point_z + m.m[13];
              const float cw = m.m[3] * point_x + m.m[7] * point_y + m.m[11] * point_z + m.m[15];
              if (cw > 1e-4F) {
                const int sx =
                    static_cast<int>(std::lround((cx / cw * 0.5F + 0.5F) * ctx.render_width));
                const int sy =
                    static_cast<int>(std::lround((0.5F - cy / cw * 0.5F) * ctx.render_height));
                if (sx >= -ctx.render_width && sx <= ctx.render_width * 2 && sy >= -ctx.render_height &&
                    sy <= ctx.render_height * 2) {
                  const double scale =
                      static_cast<double>(ctx.render_height) / 768.0;
                  const int baseline =
                      sy - static_cast<int>(std::lround(4.0 * scale));
                  draw_floating_name_overlay(ctx.backend, ctx.hover_meshes, ctx.render_width, ctx.render_height,
                                             sx, baseline, display_name, 1, ctx.hover_face.get(),
                                             name_rgb);
                }
              }
            }
          }
        }

        {
          // Nearest creature to the player, so the HUD answers "who is that?" without a
          // name table: tags are always present even when ``FirstName`` is empty.
          std::string target;
          double best = 12.0;
          for (const auto* creature : ctx.creatures) {
            if (!creature->tag.has_value()) {
              continue;
            }
            const double dx = creature->position[0] - ctx.player_x;
            const double dy = creature->position[1] - ctx.player_y;
            const double distance = std::sqrt(dx * dx + dy * dy);
            if (distance < best) {
              best = distance;
              char line_buffer[128];
              std::snprintf(line_buffer, sizeof(line_buffer), "NEAREST %.1f M", distance);
              target = std::string("TARGET ") + *creature->tag + " " + line_buffer;
            }
          }
          const double eye[3] = {ctx.fly_eye[0], ctx.fly_eye[1], ctx.fly_eye[2]};
          const double player[2] = {ctx.player_x, ctx.player_y};
          const bool hide_hud_for_menu =
              ctx.game_menu.active() &&
              ctx.game_menu.screen != dao::ui::GameMenuScreen::Saving &&
              ctx.game_menu.screen != dao::ui::GameMenuScreen::Inventory;
          if (!ctx.no_hud && !hide_hud_for_menu) {
            const auto hud_t0 = std::chrono::steady_clock::now();
            const char* mode = ctx.noclip ? "NOCLIP" : (ctx.fly_mode ? "FLY" : "WALK");
            if (ctx.main_hud_renderer.ready()) {
              if (hud_main_visible()) {
                ctx.main_hud_renderer.draw(ctx.backend, ctx.main_hud_state, ctx.width,
                                           ctx.height, ctx.ui_time_seconds);
              }
              if (ctx.debug_options) {
                // --debug keeps the old text overlay (area/mode/frame/target)
                // on top of the real HUD; default gameplay is text-free.
                draw_hud_overlay(ctx.backend, ctx.hud_meshes, ctx.width, ctx.height,
                                 ctx.area_name, mode, eye, player, ctx.travelled,
                                 ctx.blocked, ctx.frame, target, 1, ctx.hud_face.get());
              }
            } else {
              // Art not baked yet: keep the diagnostic text HUD so the viewer
              // still reports area/mode/position (run bake_hud.py for the HUD).
              draw_hud_overlay(ctx.backend, ctx.hud_meshes, ctx.width, ctx.height, ctx.area_name,
                               mode, eye, player, ctx.travelled, ctx.blocked, ctx.frame, target,
                               1, ctx.hud_face.get());
            }
            static double prof_hud_ms = 0.0;
            prof_hud_ms += std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - hud_t0).count();
            if (std::getenv("DAO_DRAW_PROFILE") != nullptr && ctx.frame % 120 == 119) {
              std::fprintf(stderr, "hud profile: draw_hud %.2f ms\n", prof_hud_ms / 120.0);
              prof_hud_ms = 0.0;
            }
            if (ctx.dialogue.active()) {
              const bool line_visible =
                  !(ctx.subtitles_level <= 0 && ctx.dialogue_line_has_vo) ||
                  (ctx.dialogue_reveal_at >= 0.0 && ctx.dialogue_ui_time >= ctx.dialogue_reveal_at);
              draw_dialogue_overlay(ctx.backend, ctx.dialogue_meshes, ctx.width, ctx.height, ctx.dialogue, 1,
                                    ctx.overlay_face.get(), true, line_visible);
            }
          }
        }

        ctx.draw_ui_overlay();
        prof_mark(prof_post_ms);
        if (std::getenv("DAO_DRAW_PROFILE") != nullptr && ctx.frame % 120 == 119) {
          std::fprintf(stderr, "walk profile: pre+pick %.2f scene %.2f post %.2f ms\n",
                       prof_pick_ms / 120.0, prof_walk_scene_ms / 120.0, prof_post_ms / 120.0);
          prof_pick_ms = prof_walk_scene_ms = prof_post_ms = 0.0;
        }
        if (ctx.presenting) {
          // The backend blits to the swapchain and presents inside resolve().
          const double resolve_begin = ctx.now_ms();
          ctx.backend.resolve();
          ctx.section_resolve += ctx.now_ms() - resolve_begin;
          ++ctx.frame;
          if (!ctx.output.empty() && ctx.frames > 0 && ctx.frame == ctx.frames) {
            // Presenting gives no pixels back; nothing to write.
          }
          ctx.finish_frame();
          continue;
        }
        ctx.section_draw += ctx.now_ms() - draw_begin;
        const double resolve_begin = ctx.now_ms();
        auto live = ctx.backend.resolve();
        ctx.section_resolve += ctx.now_ms() - resolve_begin;
        if (ctx.dump_every > 0 && ctx.frame % ctx.dump_every == 0) {
          char name[512];
          std::snprintf(name, sizeof(name), "native/build/scratch/seq_%04d.bmp", ctx.frame);
          write_bmp(live, name);
        }
        // ``ABGR8888`` is byte order R,G,B,A, which is exactly ``Surface::rgba``: the
        // frame is uploaded as-is. The old path converted a full frame to BGRA on the CPU
        // every frame — a million pixel swizzles for nothing, and the reason the software
        // window ran hot.
        SDL_UpdateTexture(ctx.texture, nullptr, live.rgba.data(), ctx.width * 4);
        SDL_RenderClear(ctx.renderer);
        SDL_RenderCopy(ctx.renderer, ctx.texture, nullptr, nullptr);
        SDL_RenderPresent(ctx.renderer);
        ++ctx.frame;
        if (ctx.frame % 120 == 0) {
          std::printf("t=%d mode %s camera (%.2f, %.2f, %.2f) yaw %.2f pitch %.2f\n", ctx.frame,
                      ctx.noclip ? "noclip" : (ctx.fly_mode ? "fly" : "walk"), ctx.fly_eye[0], ctx.fly_eye[1],
                      ctx.fly_eye[2], ctx.cam_yaw, ctx.cam_pitch);
          std::fflush(stdout);
        }
        // ``--offscreen`` together with ``--interactive`` keeps the last frame,
        // which is how the loop is verified without a display.
        if (!ctx.output.empty() && ctx.frames > 0 && ctx.frame == ctx.frames) {
          write_bmp(live, ctx.output);
        }
        ctx.finish_frame();
      }
}

}  // namespace dao::viewer
