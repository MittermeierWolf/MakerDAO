#include "viewer/player_setup.hpp"
#include "viewer/equipment.hpp"

namespace dao::viewer {

PlayerSetupResult setup_player_body(PlayerSetupState& state) {
  auto& player_body = state.player_body;
  const auto& manager = state.manager;
  const auto& area = state.area;
  const auto& spawn_waypoint = state.spawn_waypoint;
  const auto& area_name = state.area_name;
  const bool has_look_at = state.has_look_at;
  const auto& look_at = state.look_at;
  const auto& creatures = state.creatures;
  const float center_x = state.center_x;
  const float center_y = state.center_y;
  const float center_z = state.center_z;
  const bool interactive = state.interactive;
  const auto& player_template = state.player_template;
  const bool cut_requested = state.cut_requested;
  const auto& appearances = state.appearances;
  auto& tables = state.tables;
  const auto& player_morph = state.player_morph;
  // Body below declares player_start/spawn_yaw.
  std::array<double, 3> player_start{0.0, 0.0, 0.0};
  double spawn_yaw = state.loaded_yaw.value_or(0.0);
  if (!spawn_waypoint.empty()) {
    const auto same_tag = [&](const std::optional<std::string>& tag) {
      if (!tag.has_value()) {
        return false;
      }
      auto a = *tag;
      auto b = spawn_waypoint;
      std::transform(a.begin(), a.end(), a.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      std::transform(b.begin(), b.end(), b.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return a == b;
    };
    const dao::world::AreaObject* waypoint = nullptr;
    for (const auto& object : area.objects) {
      if (object.kind == "waypoint" && same_tag(object.tag)) {
        waypoint = &object;
        break;
      }
    }
    if (waypoint == nullptr) {
      std::cerr << "dao-area-view: waypoint '" << spawn_waypoint << "' not found in area "
                << area_name << '\n';
      return PlayerSetupResult{false, player_start, spawn_yaw};
    }
    player_start = waypoint->position;
    // Waypoint orientation is a Z-up quaternion (x, y, z, w); its yaw is the
    // heading around Z, matching the player body's yaw convention.
    spawn_yaw = 2.0 * std::atan2(waypoint->orientation[2], waypoint->orientation[3]);
    std::cout << "spawn waypoint " << spawn_waypoint << " at " << player_start[0] << " "
              << player_start[1] << " " << player_start[2] << " yaw " << spawn_yaw << '\n';
  } else if (has_look_at) {
    player_start = look_at;
  } else if (!creatures.empty()) {
    player_start = creatures.front()->position;
  } else {
    player_start = {static_cast<double>(center_x), -static_cast<double>(center_z),
                    static_cast<double>(center_y)};
  }
  if (interactive && player_template.empty()) {
    std::cout << "note: --player not given, so no player body is drawn and the camera starts "
                 "at the area's first placed creature; pass --player <utc> and/or "
                 "--waypoint <tag>\n";
  }
  if (!player_template.empty() && !cut_requested) {
    std::string player_error;
    if (!build_player_body(player_body, manager, appearances, tables, player_template, player_error,
                           player_morph, state.morph_overrides, state.saved_morph)) {
      std::cerr << "dao-area-view: " << player_error << '\n';
      return PlayerSetupResult{false, player_start, spawn_yaw};
    }
    // Humanoid animation clips: idle while standing, walk while moving.
    const auto load_clip = [&](const char* name) -> std::optional<dao::world::Animation> {
      const auto clip_resolution = manager.resolve(name);
      if (clip_resolution.missing()) {
        return std::nullopt;
      }
      try {
        return dao::world::parse_ani(
            dao::content::read_entry_payload(manager.root() / clip_resolution.winner->container,
                                             clip_resolution.winner->name),
            name);
      } catch (const std::exception&) {
        return std::nullopt;
      }
    };
    player_body.idle_clip = load_clip("mh_m.p.ani");
    player_body.walk_clip = load_clip("mov.walkf.ani");
    player_body.jog_clip = load_clip("mov.runf.ani");
    player_body.advance_animation(0.0, false, true);
    player_body.set_pose(player_start, {0.0, 0.0, 0.0, 1.0});
    // Gameplay equipment: visible weapon meshes on Prop01/Prop02 and the
    // weapon-set combat animation tree (OW/WS/TW/DW, Bow/Staff, or unarmed).
    {
      std::string entry = player_template;
      if (entry.find('.') == std::string::npos) {
        entry += ".utc";
      }
      const auto utc_resolution = manager.resolve(entry);
      if (!utc_resolution.missing() && utc_resolution.winner.has_value()) {
        try {
          const auto document = dao::gff3::parse_gff3(manager.read_resolution(utc_resolution),
                                                      utc_resolution.winner->name);
          if (document.root) {
            const auto type_id = appearance_type(*document.root);
            const auto* appearance =
                type_id ? state.appearances.lookup(*type_id) : nullptr;
            dao::world::ItemDefs item_defs;
            static_cast<void>(dao::world::load_item_defs(manager, item_defs));
            const CombatLoadout loadout =
                resolve_combat_loadout(manager, document, item_defs, appearance);
            player_body.combat_tree = loadout.combat_tree;
            player_body.die_tree = loadout.die_tree;
            player_body.overlay_tree = loadout.overlay_tree;
            const CombatAnimSet combat_set = load_combat_anim_set(
                manager, state.idle_cache, loadout.combat_tree, loadout.die_tree,
                loadout.movement_tree, loadout.overlay_tree);
            if (combat_set.ready != nullptr) {
              player_body.ready_clip = *combat_set.ready;
            }
            if (combat_set.walk != nullptr) {
              player_body.combat_walk_clip = *combat_set.walk;
            }
            if (combat_set.run != nullptr) {
              player_body.combat_run_clip = *combat_set.run;
            }
            if (combat_set.strafe_forward_left != nullptr) {
              player_body.combat_strafe_forward_left_clip = *combat_set.strafe_forward_left;
            }
            if (combat_set.strafe_forward_right != nullptr) {
              player_body.combat_strafe_forward_right_clip = *combat_set.strafe_forward_right;
            }
            if (combat_set.strafe_backward != nullptr) {
              player_body.combat_strafe_backward_clip = *combat_set.strafe_backward;
            }
            if (combat_set.strafe_backward_left != nullptr) {
              player_body.combat_strafe_backward_left_clip = *combat_set.strafe_backward_left;
            }
            if (combat_set.strafe_backward_right != nullptr) {
              player_body.combat_strafe_backward_right_clip = *combat_set.strafe_backward_right;
            }
            if (combat_set.hit != nullptr) {
              player_body.hit_clip = *combat_set.hit;
            }
            if (appearance != nullptr) {
              if (appearance->game_combat_speed > 0.0) {
                player_body.combat_speed = appearance->game_combat_speed;
              }
              if (appearance->game_combat_strafe_speed > 0.0) {
                player_body.combat_strafe_speed = appearance->game_combat_strafe_speed;
              }
              if (appearance->anim_combat_speed > 0.0 &&
                  appearance->game_combat_speed > 0.0) {
                player_body.combat_jog_animation_rate =
                    appearance->game_combat_speed / appearance->anim_combat_speed;
              }
              if (appearance->anim_combat_strafe_speed > 0.0 &&
                  appearance->game_combat_strafe_speed > 0.0) {
                player_body.combat_walk_animation_rate =
                    appearance->game_combat_strafe_speed /
                    appearance->anim_combat_strafe_speed;
              }
            }
            spawn_equipped_weapons(manager, state.tables, state.actor_materials, loadout, nullptr,
                                   true, state.animated_actors);
          }
        } catch (const std::exception&) {
        }
      }
    }
    std::cout << "player " << player_template << " meshes " << player_body.geometry.batches.size()
              << " vertices " << player_body.geometry.vertices.size() << " bones "
              << player_body.skeleton.nodes.size() << " idle "
              << (player_body.idle_clip.has_value() ? "yes" : "no") << " walk "
              << (player_body.walk_clip.has_value() ? "yes" : "no") << " jog "
              << (player_body.jog_clip.has_value() ? "yes" : "no") << " speed "
              << player_body.walk_speed << '/' << player_body.jog_speed << " rate "
              << player_body.walk_animation_rate << '/' << player_body.jog_animation_rate << " at ("
              << player_start[0] << ", " << player_start[1] << ", " << player_start[2] << ")\n";
  }
  return PlayerSetupResult{true, player_start, spawn_yaw};
}

}  // namespace dao::viewer
