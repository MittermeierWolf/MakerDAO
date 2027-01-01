// lighting viewer module implementation.
#include "viewer/lighting.hpp"

#include <algorithm>
#include "viewer/common.hpp"

namespace dao::viewer {
namespace {
bool g_scene_fog_enabled = false;
float g_scene_fog_colour[3] = {0.0F, 0.0F, 0.0F};
float g_scene_fog_cap = 1.0F;
float g_scene_fog_density = 0.0F;
}  // namespace

void set_scene_fog(bool enabled, const std::array<float, 3>& colour, float cap, float density) {
  g_scene_fog_enabled = enabled && density > 0.0F;
  for (int channel = 0; channel < 3; ++channel) {
    g_scene_fog_colour[channel] = colour[static_cast<std::size_t>(channel)];
  }
  g_scene_fog_cap = std::clamp(cap, 0.0F, 1.0F);
  g_scene_fog_density = density;
}

void apply_scene_fog(dao::render::DrawItem& item) {
  item.fog_enabled = g_scene_fog_enabled;
  if (!g_scene_fog_enabled) {
    return;
  }
  item.fog_colour[0] = g_scene_fog_colour[0];
  item.fog_colour[1] = g_scene_fog_colour[1];
  item.fog_colour[2] = g_scene_fog_colour[2];
  item.fog_colour[3] = 1.0F;
  item.fog_params[0] = 1.0F - g_scene_fog_cap;
  item.fog_params[1] = g_scene_fog_density * g_scene_fog_density;
}
[[nodiscard]] float gff4_number(const dao::gff4::Value4& value, std::size_t index) {
  if (index < value.numbers.size()) {
    return static_cast<float>(value.numbers[index]);
  }
  if (index == 0) {
    if (value.kind == dao::gff4::ValueKind::number) {
      return static_cast<float>(value.number);
    }
    if (value.kind == dao::gff4::ValueKind::integer) {
      return static_cast<float>(value.integer);
    }
  }
  return 0.0F;
}

[[nodiscard]] bool find_trsl_translation(const dao::gff4::Value4& value,
                                         std::array<float, 3>& out) {
  if (value.kind == dao::gff4::ValueKind::list) {
    for (const auto& item : value.list) {
      if (find_trsl_translation(item, out)) {
        return true;
      }
    }
    return false;
  }
  if (value.kind != dao::gff4::ValueKind::struct_value || !value.structure) {
    return false;
  }
  const auto& structure = *value.structure;
  if (structure.label_tag && *structure.label_tag == "trsl") {
    if (const auto* trsl = structure.get(6047); trsl != nullptr && trsl->value.numbers.size() >= 3) {
      for (std::size_t index = 0; index < 3; ++index) {
        out[index] = static_cast<float>(trsl->value.numbers[index]);
      }
      return true;
    }
  }
  for (const auto& field : structure.fields) {
    if (find_trsl_translation(field.value, out)) {
      return true;
    }
  }
  return false;
}

void collect_character_point_lights(const dao::gff4::Value4& value,
                                    const std::array<float, 3>& base,
                                    std::vector<CharacterPointLight>& out,
                                    CharacterLightSet* ambient_target,
                                    std::vector<CharacterPointLight>* level_out) {
  if (value.kind == dao::gff4::ValueKind::list) {
    for (const auto& item : value.list) {
      collect_character_point_lights(item, base, out, ambient_target, level_out);
    }
    return;
  }
  if (value.kind != dao::gff4::ValueKind::struct_value || !value.structure) {
    return;
  }
  const auto& structure = *value.structure;
  const std::string tag =
      structure.label_tag ? *structure.label_tag : std::string{};
  if (tag == "nalt") {
    if (ambient_target != nullptr) {
      if (const auto* colour_field = structure.get(6010); colour_field != nullptr) {
        for (std::size_t index = 0; index < 4; ++index) {
          ambient_target->ambient[index] = gff4_number(colour_field->value, index);
        }
        ambient_target->has_ambient = true;
      }
    }
    return;
  }
  if (tag == "nplt") {
    const auto* colour_field = structure.get(6007);
    const auto* radius_field = structure.get(6008);
    const auto* static_field = structure.get(6009);
    const auto* domain_field = structure.get(6296);
    if (colour_field == nullptr || radius_field == nullptr) {
      return;
    }
    const float radius = gff4_number(radius_field->value);
    const bool is_static = static_field == nullptr || gff4_number(static_field->value) != 0.0F;
    const int domain = domain_field == nullptr
                           ? 0
                           : static_cast<int>(gff4_number(domain_field->value));
    if (!is_static || radius <= 0.0F || (domain != 1 && level_out == nullptr)) {
      return;
    }
    CharacterPointLight light;
    for (std::size_t index = 0; index < 4; ++index) {
      light.colour[index] = gff4_number(colour_field->value, index);
    }
    std::array<float, 3> local{};
    // The light's trsl lives in the node's generic child list (field 6999).
    for (const auto& field : structure.fields) {
      if (find_trsl_translation(field.value, local)) {
        break;
      }
    }
    for (std::size_t index = 0; index < 3; ++index) {
      light.position[index] = base[index] + local[index];
    }
    light.reach = radius;
    if (domain == 1) {
      out.push_back(light);
    } else {
      level_out->push_back(light);
    }
    return;
  }
  if (tag == "trsl") {
    return;
  }
  for (const auto& field : structure.fields) {
    collect_character_point_lights(field.value, base, out, ambient_target, level_out);
  }
}

[[nodiscard]] std::array<float, 3> transform_point(const Mat4& matrix,
                                                  const std::array<float, 3>& point) {
  return {matrix.m[0] * point[0] + matrix.m[4] * point[1] + matrix.m[8] * point[2] +
              matrix.m[12],
          matrix.m[1] * point[0] + matrix.m[5] * point[1] + matrix.m[9] * point[2] +
              matrix.m[13],
          matrix.m[2] * point[0] + matrix.m[6] * point[1] + matrix.m[10] * point[2] +
              matrix.m[14]};
}

/// Pick the room char-light recipe nearest the actor and fill the draw item's
/// world-lit block. Rooms whose ``_lc`` anchors are closest are the actor's
/// room; each room's three ``Char_*`` lights are then evaluated in world space.
dao::render::WorldLighting level_lighting_for_room(int room_id) {
  dao::render::WorldLighting lighting{};
  const CharacterLightSet* best = nullptr;
  if (room_id >= 0) {
    for (const auto& set : character_light_sets()) {
      if (set.room_id != room_id) {
        continue;
      }
      if (!set.level_lights.empty() || set.has_ambient) {
        best = &set;
        break;
      }
    }
  }
  // Fallback ambient for rooms without an _ll set: the analysed interiors sit
  // around 0.22 in the nalt ambient light (e.g. hrt201d._ll).
  const float fallback_ambient = 0.22F;
  for (int channel = 0; channel < 3; ++channel) {
    lighting.ambient[channel] =
        best != nullptr && best->has_ambient ? best->ambient[static_cast<std::size_t>(channel)]
                                             : fallback_ambient;
  }
  lighting.ambient[3] = 1.0F;
  if (best == nullptr) {
    return lighting;
  }
  // Static1 gets the room's levelStatic group (up to three) plus one dynamic
  // slot. We have up to four: prefer the strongest (reach * colour) lights so
  // hearths/torches survive the cut instead of dim fill lights.
  std::vector<const CharacterPointLight*> candidates;
  candidates.reserve(best->level_lights.size());
  for (const auto& light : best->level_lights) {
    if (light.reach > 0.0F) {
      candidates.push_back(&light);
    }
  }
  const auto score = [](const CharacterPointLight* light) {
    return light->reach * std::max({light->colour[0], light->colour[1], light->colour[2]});
  };
  std::sort(candidates.begin(), candidates.end(),
            [&](const CharacterPointLight* a, const CharacterPointLight* b) {
              return score(a) > score(b);
            });
  const int count = static_cast<int>(std::min<std::size_t>(candidates.size(), 4));
  lighting.count = count;
  for (int index = 0; index < count; ++index) {
    const auto& source = *candidates[static_cast<std::size_t>(index)];
    auto& destination = lighting.lights[static_cast<std::size_t>(index)];
    // Lights and room vertices are both already in render space (Y-up):
    // room_assembly transformed each `_ll` light with y_up_to_z_up() before
    // storing it. Swapping Y/Z here again put the stage/room lights behind
    // the camera and left the room lit only by its tiny nalt ambient.
    destination.position[0] = source.position[0];
    destination.position[1] = source.position[1];
    destination.position[2] = source.position[2];
    destination.reach = source.reach;
    for (std::size_t component = 0; component < 4; ++component) {
      destination.colour[component] = source.colour[component];
    }
  }
  return lighting;
}

CharacterLighting sample_character_lighting(const Mat4& world,
                                            const std::array<double, 3>& actor_render_position,
                                            const std::array<double, 3>& actor_area_position,
                                            bool cut_actor) {
  CharacterLighting result;
  if (character_light_sets().empty()) {
    return result;
  }
  const CharacterLightSet* best = nullptr;
  const int actor_room = collision_room_at(actor_area_position[0], actor_area_position[1],
                                           actor_area_position[2]);
  bool use_level_lights = false;
  // Walking creatures are rendered with flag 0x4000: ChooseForMoving picks the
  // room's affectDomain-1 figure lights (`_lc`). Cutscene actors are level
  // objects: ChooseForLevel normally uses the room's affectDomain!=1
  // levelStatic lights (`_ll`); when a room only has figure lights, those still
  // apply. Prefer figure lights when present so existing validated rooms keep
  // their look, and fall back to the room's level lights in rooms without `_lc`.
  const auto find_room_set = [&](bool level) -> const CharacterLightSet* {
    if (actor_room < 0) {
      return nullptr;
    }
    for (const auto& set : character_light_sets()) {
      if (set.room_id != actor_room) {
        continue;
      }
      if ((level ? !set.level_lights.empty() : !set.lights.empty())) {
        return &set;
      }
    }
    return nullptr;
  };
  best = find_room_set(false);
  if (best == nullptr && cut_actor) {
    best = find_room_set(true);
    use_level_lights = best != nullptr;
  }
  if (best == nullptr) {
    const auto nearest = [&](bool level) -> const CharacterLightSet* {
      const CharacterLightSet* closest = nullptr;
      float best_distance = std::numeric_limits<float>::max();
      for (const auto& set : character_light_sets()) {
        if (level ? set.level_lights.empty() : set.lights.empty()) {
          continue;
        }
        const float dx = set.anchor[0] - static_cast<float>(actor_render_position[0]);
        const float dy = set.anchor[1] - static_cast<float>(actor_render_position[1]);
        const float dz = set.anchor[2] - static_cast<float>(actor_render_position[2]);
        const float distance = dx * dx + dy * dy + dz * dz;
        if (distance < best_distance) {
          best_distance = distance;
          closest = &set;
        }
      }
      return closest;
    };
    best = nearest(false);
    if (best == nullptr && cut_actor) {
      best = nearest(true);
      use_level_lights = best != nullptr;
    }
  }
  if (best == nullptr) {
    return result;
  }
  result.enabled = true;
  result.world = world;
  const auto& source_lights = use_level_lights ? best->level_lights : best->lights;
  result.lighting.count = static_cast<int>(std::min<std::size_t>(source_lights.size(), 3));
  for (int index = 0; index < result.lighting.count; ++index) {
    const auto& source = source_lights[static_cast<std::size_t>(index)];
    auto& destination = result.lighting.lights[index];
    for (std::size_t component = 0; component < 3; ++component) {
      destination.position[component] = source.position[component];
      destination.colour[component] = source.colour[component];
    }
    destination.reach = source.reach;
    destination.colour[3] = source.colour[3];
  }
  // `ChooseForMoving` is called with `chooseAmbient=false`; the vertex shader's
  // ambient comes from the light-probe irradiance + RenderContext ambient
  // (0.0 at normal detail), not from the `_ll` nalt ambient group. Keep ambient
  // zero for moving actors.
  // `ChooseForMoving` asks for zero RenderContext ambient, but the engine's
  // probeGroup still supplies irradiance fill. We have no light probes, so use
  // the room's `_ll` nalt ambient (0.225, 0.225, 0.2475 in hrt201d) as the
  // missing indirect fill; without it the shadowed sides of moving actors went
  // black.
  const auto room_fill = level_lighting_for_room(actor_room);
  result.lighting.ambient[0] = room_fill.ambient[0];
  result.lighting.ambient[1] = room_fill.ambient[1];
  result.lighting.ambient[2] = room_fill.ambient[2];
  result.lighting.ambient[3] = 1.0F;
  if (use_level_lights && best->has_ambient) {
    for (int channel = 0; channel < 3; ++channel) {
      result.lighting.ambient[channel] = best->ambient[static_cast<std::size_t>(channel)];
    }
  }
  if (std::getenv("DAO_LIGHT_DEBUG") != nullptr) {
    std::fprintf(stderr, "char lights %s anchor %.2f %.2f %.2f count=%d ambient=%.3f\n",
                 best->entry.c_str(), best->anchor[0], best->anchor[1], best->anchor[2],
                 result.lighting.count, result.lighting.ambient[0]);
  }
  return result;
}

void apply_character_lighting(dao::render::DrawItem& item, const CharacterLighting& lighting) {
  if (!lighting.enabled) {
    return;
  }
  item.world = lighting.world;
  item.world_lit = true;
  item.lighting = lighting.lighting;
}

void apply_character_lighting(dao::render::DrawItem& item, const Mat4& world,
                              const std::array<double, 3>& actor_render_position,
                              const std::array<double, 3>& actor_area_position,
                              bool cut_actor) {
  apply_character_lighting(
      item, sample_character_lighting(world, actor_render_position, actor_area_position,
                                      cut_actor));
}

std::vector<CharacterLightSet>& character_light_sets() {
  static std::vector<CharacterLightSet> sets;
  return sets;
}

}  // namespace dao::viewer
