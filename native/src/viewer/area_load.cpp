#include "viewer/area_load.hpp"
#include "dao/world/area_templates.hpp"

namespace dao::viewer {

AreaLoadOutput prepare_area_objects(AreaLoadInput& input) {
  AreaLoadOutput out;
  ResourceManager& manager = *input.manager;
  const std::string& area_name = *input.area_name;
  const std::optional<dao::content::SaveGame>& loaded_save = *input.loaded_save;
  const std::string& apply_cut_final_name = *input.apply_cut_final_name;
  const std::string& use_object_tag = *input.use_object_tag;
  const std::string& player_template = *input.player_template;
  const std::shared_ptr<dao::content::PlotState>& plot_state = *input.plot_state;
  const std::string& area_entry = *input.area_entry;
  const dao::content::Resolution& area_resolution = *input.area_resolution;
  dao::runtime::AreaTransitionOutcome* transition = input.transition;
  if (area_resolution.missing()) {
    std::cerr << "dao-area-view: area not found: " << area_entry << '\n';
    out.status = AreaLoadStatus::Failed;
    out.exit_code = 1;
    return out;
  }
  auto area = dao::world::read_area_objects_from_rim(
      manager.root() / area_resolution.winner->container, area_resolution.winner->name);
  const std::size_t template_script_objects =
      dao::world::apply_area_template_script_metadata(area, manager);
  if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
    std::printf("viewer-trace: template script metadata applied to %zu objects\n",
                template_script_objects);
    std::fflush(stdout);
  }
  if (loaded_save) {
    // Restore saved creature positions, orientations and active flags onto
    // the ARE creature rows.  Saved creatures are not necessarily in ARE
    // order and their saved Tag field is often empty; match by tag first
    // when present, else by template resref + exact position, else nearest
    // same-template row.
    const auto& saved_creatures = loaded_save->area().creatures;
    std::vector<bool> matched_saved(saved_creatures.size(), false);
    auto distance_sq = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
      const double dx = a[0] - b[0];
      const double dy = a[1] - b[1];
      const double dz = a[2] - b[2];
      return dx * dx + dy * dy + dz * dz;
    };
    std::size_t matched = 0;
    for (auto& object : area.objects) {
      if (object.kind != "creature" || !object.template_resref) {
        continue;
      }
      const std::string wanted_template = lower_text(*object.template_resref);
      const std::string wanted_tag = lower_text(object.tag.value_or(""));
      std::optional<std::size_t> best;
      double best_score = 1e30;
      for (std::size_t index = 0; index < saved_creatures.size(); ++index) {
        if (matched_saved[index]) {
          continue;
        }
        const auto& saved = saved_creatures[index];
        if (lower_text(saved.template_resref) != wanted_template) {
          continue;
        }
        const std::string saved_tag = lower_text(saved.tag);
        double score = distance_sq(saved.position, object.position);
        if (!wanted_tag.empty() && saved_tag == wanted_tag) {
          score = -1.0;  // exact tag match wins
        } else if (score <= 0.01 * 0.01) {
          score = 0.0;  // exact position match next
        } else {
          score += 1000.0;  // moved/ambiguous fallback: nearest same template
        }
        if (!best.has_value() || score < best_score) {
          best = index;
          best_score = score;
        }
      }
      if (!best.has_value()) {
        continue;
      }
      matched_saved[*best] = true;
      const auto& saved = saved_creatures[*best];
      object.position = saved.position;
      object.orientation = saved.orientation;
      object.active = saved.active;
      if (saved.max_health > 0 && saved.health > 0) {
        object.health = saved.health;
        object.max_health = saved.max_health;
      }
      if (!object.group.has_value()) {
        object.group = saved.group_id;
      }
      if (!object.team_id.has_value()) {
        object.team_id = saved.team_id;
      }
      ++matched;
    }
    std::printf("save: applied %zu/%zu saved creatures to area rows\n", matched,
                saved_creatures.size());
    const auto& saved_triggers = loaded_save->area().triggers;
    if (!saved_triggers.empty()) {
      std::vector<bool> matched_triggers(saved_triggers.size(), false);
      std::size_t applied_triggers = 0;
      for (auto& object : area.objects) {
        if (object.kind != "trigger") {
          continue;
        }
        const std::string wanted_tag = lower_text(object.tag.value_or(""));
        const std::string wanted_template = lower_text(object.template_resref.value_or(""));
        std::optional<std::size_t> best;
        double best_distance = 1e30;
        for (std::size_t index = 0; index < saved_triggers.size(); ++index) {
          if (matched_triggers[index]) {
            continue;
          }
          const auto& saved = saved_triggers[index];
          if (!wanted_tag.empty() && lower_text(saved.tag) == wanted_tag) {
            best = index;
            break;
          }
          if (lower_text(saved.template_resref) != wanted_template) {
            continue;
          }
          const double distance = distance_sq(saved.position, object.position);
          if (distance < best_distance) {
            best_distance = distance;
            best = index;
          }
        }
        if (!best.has_value()) {
          continue;
        }
        matched_triggers[*best] = true;
        object.active = saved_triggers[*best].active;
        ++applied_triggers;
      }
      std::printf("save: applied %zu/%zu saved triggers to area rows\n", applied_triggers,
                  saved_triggers.size());
    }
    std::fflush(stdout);
    if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      std::printf("viewer-trace: after creature apply\n");
      std::fflush(stdout);
    }
  }

  if (!apply_cut_final_name.empty()) {
    // After a standalone cutscene the original moves bound creatures to the
    // cut actor's FinalPos/FinalOri (stage placement applied) rather than
    // leaving them at their pre-cutscene spawn rows.  New-game flow passes
    // this for the origin intro cut so the courtyard actors stay where the
    // cutscene left them, and new saves capture those positions.
    std::string entry = apply_cut_final_name;
    if (entry.find('.') == std::string::npos) {
      entry += ".cut";
    }
    const auto resolution = manager.resolve(entry);
    if (resolution.missing()) {
      std::cerr << "dao-area-view: cut not found for --apply-cut-final: " << entry << '\n';
      out.status = AreaLoadStatus::Failed;
      out.exit_code = 1;
      return out;
    }
    try {
      const auto bytes = manager.read_resolution(resolution);
      const auto scene = dao::world::parse_cut(bytes, entry);
      std::string final_area = scene.area.empty() ? area_name : scene.area;
      if (final_area.size() < 4 || final_area.substr(final_area.size() - 4) != ".are") {
        final_area += ".are";
      }
      const auto placement = dao::world::stage_world_placement(manager, final_area, scene.stage);
      std::size_t applied = 0;
      for (const auto& actor : scene.actors) {
        const std::string target_tag =
            lower_text(actor.mapping_tag.empty() ? actor.tag : actor.mapping_tag);
        if (target_tag.empty()) {
          continue;
        }
        for (auto& object : area.objects) {
          if (object.kind != "creature" || !object.tag.has_value() ||
              lower_text(*object.tag) != target_tag) {
            continue;
          }
          const auto rotated = rotate_vector(placement.orientation, actor.final_pos);
          object.position = {placement.position[0] + rotated[0], placement.position[1] + rotated[1],
                             placement.position[2] + rotated[2]};
          object.orientation = quat_mul_xyzw(placement.orientation, actor.final_ori);
          ++applied;
          std::printf("cut-final: %s -> %s pos=(%.2f, %.2f, %.2f)\n", actor.tag.c_str(),
                      target_tag.c_str(), object.position[0], object.position[1],
                      object.position[2]);
          break;
        }
      }
      std::printf("cut-final: applied %zu placements from %s\n", applied, entry.c_str());
      std::fflush(stdout);
    } catch (const std::exception& error) {
      std::cerr << "dao-area-view: cannot apply cut final transforms from " << entry << ": "
                << error.what() << '\n';
      out.status = AreaLoadStatus::Failed;
      out.exit_code = 1;
      return out;
    }
  }

  if (!use_object_tag.empty()) {
    const auto equal_tag = [](std::string a, std::string b) {
      std::transform(a.begin(), a.end(), a.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      std::transform(b.begin(), b.end(), b.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return a == b;
    };
    std::optional<std::size_t> index;
    for (std::size_t object_index = 0; object_index < area.objects.size(); ++object_index) {
      const auto& object = area.objects[object_index];
      if (object.tag.has_value() && equal_tag(*object.tag, use_object_tag)) {
        index = object_index;
        break;
      }
    }
    if (!index.has_value()) {
      std::cerr << "dao-area-view: object '" << use_object_tag << "' not found in area "
                << area_name << '\n';
      out.status = AreaLoadStatus::Failed;
      out.exit_code = 1;
      return out;
    }
    const auto requested = fire_placeable_use(manager, area, *index, area.tag.value_or(area_name),
                                              player_template, plot_state, input.module_variables);
    for (const auto& request : requested) {
      if (!request.area.empty() && request.area != "world_map" && transition != nullptr) {
        transition->requested = true;
        transition->area = request.area;
        transition->waypoint = request.waypoint;
        break;
      }
    }
    out.status = AreaLoadStatus::Done;
    out.exit_code = 0;
    return out;
  }

  out.area = std::move(area);
  return out;
}

}  // namespace dao::viewer
