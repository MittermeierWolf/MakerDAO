#include "viewer/area_queries.hpp"

namespace dao::viewer {

AreaQueriesResult run_area_queries(AreaQueriesState& state) {
  const auto& path_query = state.path_query;
  const auto& floor_probes = state.floor_probes;
  const auto& walk_test_steps = state.walk_test_steps;
  const auto& navigation = state.navigation;
  auto& manager = state.manager;
  const auto& area = state.area;
  const auto& area_env = state.area_env;
  const auto& area_name = state.area_name;
  auto& collision = state.collision;
  const auto& plot_state = state.plot_state;
  const auto& player_template = state.player_template;
  const auto& has_look_at = state.has_look_at;
  const auto& look_at = state.look_at;
  const auto& creatures = state.creatures;
  if (path_query) {
    if (!navigation) {
      std::printf("path: no nav grid for this area\n");
      return {true, 1};
    }
    const auto& query = *path_query;
    std::optional<dao::world::NavPath> path;
    try {
      path = dao::world::find_path(*navigation, query[0], query[1], query[2], query[3]);
    } catch (const dao::world::NavGridError& error) {
      std::printf("path: %s\n", error.what());
      return {true, 2};
    }
    if (!path) {
      std::printf("path: none between (%.2f, %.2f) and (%.2f, %.2f)\n", query[0], query[1],
                  query[2], query[3]);
      return {true, 1};
    }
    std::printf("path cells %zu cost %lld digest %016llx\n", path->cells.size(),
                static_cast<long long>(path->cost),
                static_cast<unsigned long long>(dao::world::path_digest(*path)));
    // Walk the path with the physics capsule: the route comes from the grid,
    // the character controller decides every step and the floor height.
    const auto start_floor = collision.height_at(query[0], query[1]);
    const std::array<double, 3> start{query[0], query[1],
                                      start_floor ? static_cast<double>(*start_floor) : 0.0};
    WalkBody body = build_walk_body(manager, area, area_env, start);
    body.settle(120);
    double px = body.position()[0];
    double py = body.position()[1];
    double pz = body.position()[2];
    double travelled = 0.0;
    // The route as walked, so gameplay objects can be tested against the exact
    // line the player takes rather than the straight line between endpoints.
    std::vector<std::array<double, 2>> route;
    route.push_back({px, py});
    float floor_min = static_cast<float>(pz);
    float floor_max = static_cast<float>(pz);
    int refused = 0;
    bool blocked = false;
    for (std::size_t index = 1; index < path->cells.size() && !blocked; ++index) {
      const auto target =
          navigation->cell_center(path->cells[index].first, path->cells[index].second);
      const auto here = body.position();
      const double dx = target[0] - here[0];
      const double dy = target[1] - here[1];
      const double length = std::hypot(dx, dy);
      if (length <= 1e-9) {
        continue;
      }
      // Walk the segment in 10 cm capsule steps (0.05 s at 2 m/s).
      const int steps = std::max(1, static_cast<int>(std::ceil(length / 0.1)));
      const double ux = dx / length;
      const double uy = dy / length;
      const double step_length = length / static_cast<double>(steps);
      for (int step = 0; step < steps; ++step) {
        const auto before = body.position();
        const auto after = body.character->move({ux, uy, 0.0}, 2.0, step_length / 2.0);
        const double moved = std::hypot(after[0] - before[0], after[1] - before[1]);
        if (moved < 0.25 * step_length) {
          if (refused == 0 && std::getenv("DAO_WALK_DEBUG") != nullptr) {
            std::printf("first refusal at (%.3f, %.3f) -> (%.3f, %.3f)\n", before[0], before[1],
                        after[0], after[1]);
          }
          ++refused;
          blocked = true;
          break;
        }
        px = after[0];
        py = after[1];
        pz = after[2];
        travelled += moved;
        route.push_back({px, py});
        floor_min = std::min(floor_min, static_cast<float>(pz));
        floor_max = std::max(floor_max, static_cast<float>(pz));
      }
    }
    std::printf("walk path travelled %.2f m refused %d end %.2f %.2f floor %.2f (%.2f..%.2f)\n",
                travelled, refused, px, py, pz, static_cast<double>(floor_min),
                static_cast<double>(floor_max));
    // Which gameplay trigger volumes the route actually enters. The polygon comes
    // from the ARE row's Geometry list; a trigger is what turns a walk into an
    // area transition, so knowing the route enters none is a result.
    struct Crossing {
      std::size_t step = 0;
      double distance = 0.0;
      std::string label;
      std::string template_resref;
      std::array<double, 3> position{0.0, 0.0, 0.0};
      std::size_t volume_index = 0;
    };
    const auto trigger_volumes = dao::world::read_trigger_volumes(area);
    std::vector<Crossing> crossings;
    std::size_t triggers = 0;
    for (const auto& object : area.objects) {
      if (object.kind == "trigger") {
        ++triggers;
      }
    }
    for (std::size_t volume_index = 0; volume_index < trigger_volumes.size(); ++volume_index) {
      const auto& volume = trigger_volumes[volume_index];
      for (std::size_t step = 0; step < route.size(); ++step) {
        if (!dao::world::trigger_contains(volume, route[step][0], route[step][1])) {
          continue;
        }
        const double trigger_distance =
            std::hypot(route[step][0] - volume.position[0], route[step][1] - volume.position[1]);
        crossings.push_back({step, trigger_distance, volume.tag, volume.template_resref,
                             volume.position, volume_index});
        break;
      }
    }
    std::sort(crossings.begin(), crossings.end(),
              [](const Crossing& left, const Crossing& right) { return left.step < right.step; });
    std::printf("triggers %zu crossed %zu\n", triggers, crossings.size());
    for (const auto& crossing : crossings) {
      std::printf("  trigger %s at (%.2f, %.2f, %.2f) step %zu distance %.2f\n",
                  crossing.label.c_str(), crossing.position[0], crossing.position[1],
                  crossing.position[2], crossing.step, crossing.distance);
      // A trigger only matters through its template's EventScript: the ARE row
      // carries no script field at all, so follow the resref and report what would
      // run, with the script's size and digest.
      if (crossing.template_resref.empty()) {
        continue;
      }
      const auto text_of = [](const dao::gff3::Field3* field) -> std::string {
        if (field == nullptr) {
          return {};
        }
        if (const auto* text = std::get_if<std::string>(&field->value.storage)) {
          return *text;
        }
        return {};
      };
      const auto template_resolution = manager.resolve(crossing.template_resref + ".utt");
      if (template_resolution.missing()) {
        std::printf("    template %s.utt missing\n", crossing.template_resref.c_str());
        continue;
      }
      std::string event_script;
      dao::gff3::StructPtr document_root;
      try {
        const auto document = dao::gff3::parse_gff3(manager.read_resolution(template_resolution),
                                                    crossing.template_resref + ".utt");
        document_root = document.root;
        if (document_root) {
          event_script = text_of(document_root->find("EventScript"));
        }
      } catch (const std::exception& error) {
        std::printf("    template %s.utt unreadable: %s\n", crossing.template_resref.c_str(),
                    error.what());
        continue;
      }
      if (event_script.empty()) {
        std::printf("    template %s.utt has no EventScript\n", crossing.template_resref.c_str());
        continue;
      }
      const auto script_resolution = manager.resolve(event_script + ".ncs");
      if (script_resolution.missing()) {
        std::printf("    script %s.ncs missing\n", event_script.c_str());
        continue;
      }
      const auto script_bytes = manager.read_resolution(script_resolution);
      dao::hash::Fnv1a64 script_hash;
      script_hash.add(std::span<const std::byte>(script_bytes.data(), script_bytes.size()));
      std::printf("    script %s.ncs %zu bytes digest %016llx in %s\n", event_script.c_str(),
                  script_bytes.size(), static_cast<unsigned long long>(script_hash.value()),
                  script_resolution.winner->container.c_str());
      // The template's variable table is what the script will read: the trigger's
      // speaker, its plot gate and its repeat flag all live here, not in the ARE.
      if (document_root != nullptr) {
        const auto* table = document_root->find("VarTable");
        if (table != nullptr) {
          if (const auto* list =
                  std::get_if<std::vector<dao::gff3::StructPtr>>(&table->value.storage)) {
            std::printf("    variables %zu\n", list->size());
            for (const auto& entry : *list) {
              if (!entry) {
                continue;
              }
              const auto name = text_of(entry->find("Name"));
              const auto* type_field = entry->find("Type");
              const auto type = type_field != nullptr
                                    ? std::get_if<std::int64_t>(&type_field->value.storage)
                                    : nullptr;
              // ``Value`` is stored with the field's own type: integers are
              // int64, floats are double, text is a string. Printing only text
              // made every integer variable look empty.
              std::string value;
              if (const auto* field = entry->find("Value")) {
                if (const auto* number = std::get_if<std::int64_t>(&field->value.storage)) {
                  value = std::to_string(*number);
                } else if (const auto* real = std::get_if<double>(&field->value.storage)) {
                  char buffer[64];
                  std::snprintf(buffer, sizeof(buffer), "%g", *real);
                  value = buffer;
                } else {
                  value = text_of(field);
                }
              }
              std::printf("      %-40s type %lld = %s\n", name.c_str(),
                          type != nullptr ? static_cast<long long>(*type) : -1LL, value.c_str());
            }
          }
        }
      }

      (void)fire_trigger_volume(manager, area, trigger_volumes[crossing.volume_index],
                                area.tag.value_or(area_name), player_template, plot_state,
                                state.module_variables);
    }
    return {true, 0};
  }
  if (walk_test_steps > 0) {
    // Start where the player would: the requested point, else the first placed
    // creature (the party's spawn). The capsule settles onto the collision floor.
    const double origin_x =
        has_look_at ? look_at[0] : (creatures.empty() ? 0.0 : creatures.front()->position[0]);
    const double origin_y =
        has_look_at ? look_at[1] : (creatures.empty() ? 0.0 : creatures.front()->position[1]);
    const double origin_z =
        has_look_at ? look_at[2] : (creatures.empty() ? 0.0 : creatures.front()->position[2]);
    WalkBody probe = build_walk_body(manager, area, area_env, {origin_x, origin_y, origin_z});
    probe.settle(120);
    const auto rested = probe.position();
    const bool has_floor = probe.collisions && probe.character->on_ground();
    std::printf("walk-test collision %zu triangles, %zu models, physics bodies %zu\n",
                collision.triangles.size() / 3, collision.models, probe.world->body_count());
    std::printf("start %.3f %.3f floor %s\n", origin_x, origin_y,
                has_floor ? std::to_string(rested[2]).c_str() : "none");
    if (!has_floor) {
      std::printf("walk-test: no floor at the start point, nothing to walk\n");
      return {true, 1};
    }
    // Fan out: walking a real path means knowing which directions the player can
    // actually leave the spawn in, so each heading is walked until it is refused.
    constexpr int kHeadings = 16;
    constexpr double kStep = 0.1;
    double best = 0.0;
    int reachable = 0;
    for (int heading = 0; heading < kHeadings; ++heading) {
      const double angle = 2.0 * 3.14159265358979323846 * static_cast<double>(heading) /
                           static_cast<double>(kHeadings);
      const double dx = std::cos(angle) * kStep;
      const double dy = std::sin(angle) * kStep;
      const std::array<double, 3> unit{std::cos(angle), std::sin(angle), 0.0};
      auto character = probe.world->add_character(walk_character_desc(rested));
      double px = rested[0];
      double py = rested[1];
      double pz = rested[2];
      int moved = 0;
      const char* reason = "open";
      for (int step = 0; step < walk_test_steps; ++step) {
        // The nav grid owns "is walkable" and is consulted first.
        if (navigation && !navigation->is_walkable(px + dx, py + dy)) {
          reason = "nav";
          break;
        }
        const auto after = character->move(unit, 2.0, kStep / 2.0);
        const double advance = std::hypot(after[0] - px, after[1] - py);
        if (advance < 0.5 * kStep) {
          reason = "wall";
          break;
        }
        if (after[2] < pz - kWalkFallLimit) {
          reason = "fall";
          break;
        }
        px = after[0];
        py = after[1];
        pz = after[2];
        ++moved;
      }
      // The same heading walked on the nav grid alone, to see which source is
      // the binding constraint.
      double nav_px = origin_x;
      double nav_py = origin_y;
      int nav_moved = 0;
      if (navigation) {
        for (int step = 0; step < walk_test_steps; ++step) {
          if (!navigation->is_walkable(nav_px + dx, nav_py + dy)) {
            break;
          }
          nav_px += dx;
          nav_py += dy;
          ++nav_moved;
        }
      }
      const double nav_distance = static_cast<double>(nav_moved) * kStep;
      const double moved_distance = static_cast<double>(moved) * kStep;
      best = std::max(best, moved_distance);
      if (moved > 0) {
        ++reachable;
      }
      std::printf(
          "heading %2d %6.2f deg collision %5.2f m (%s) nav %5.2f m end %.3f %.3f floor %.3f\n",
          heading, angle * 180.0 / 3.14159265358979323846, moved_distance, reason, nav_distance, px,
          py, pz);
    }
    std::printf("walk-test reachable %d/%d headings, best %.2f m\n", reachable, kHeadings, best);
    return {true, 0};
  }
  if (!floor_probes.empty()) {
    std::cout << "collision models " << collision.models << " shapes " << collision.shapes
              << " static scenes " << collision.static_scenes << " triangles "
              << collision.triangles.size() / 3 << std::endl;
    for (const auto& probe : floor_probes) {
      const auto floor_height = collision.height_at(probe[0], probe[1]);
      if (floor_height) {
        std::printf("floor %.3f %.3f %.3f\n", probe[0], probe[1],
                    static_cast<double>(*floor_height));
      } else {
        std::printf("floor %.3f %.3f none\n", probe[0], probe[1]);
      }
    }
    return {true, 0};
  }
  return {false, 0};
}

}  // namespace dao::viewer
