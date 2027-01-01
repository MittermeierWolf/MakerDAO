#include "viewer/chargen_backdrop.hpp"
#include "viewer/camera_projection.hpp"
#include "viewer/lighting.hpp"
#include "viewer/material_loading.hpp"
#include "viewer/room_assembly.hpp"

namespace dao::viewer {
namespace {

[[nodiscard]] std::vector<dao::render::WorldLight> chargen_light_rig_lights(
    const ResourceManager& manager) {
  std::vector<dao::render::WorldLight> result;
  const auto resolution = manager.resolve("el_lr_new_day2.mmh");
  if (resolution.missing()) {
    return result;
  }
  try {
    const auto document =
        dao::gff4::parse_gff4(manager.read_resolution(resolution), "el_lr_new_day2.mmh");
    if (!document.top_level) {
      return result;
    }
    dao::gff4::Value4 root;
    root.kind = dao::gff4::ValueKind::struct_value;
    root.structure = document.top_level;
    std::vector<CharacterPointLight> character_lights;
    std::vector<CharacterPointLight> level_lights;
    collect_character_point_lights(root, {0.0F, 0.0F, 0.0F}, character_lights, nullptr,
                                   &level_lights);
    // The paperdoll rig's domain-2 (``*_L``) lights illuminate the stage room;
    // domain-1 (``*_C``) lights are the character/portrait rig.
    for (const auto& source : level_lights) {
      dao::render::WorldLight light;
      light.position[0] = source.position[0];
      light.position[1] = source.position[1];
      light.position[2] = source.position[2];
      light.reach = source.reach;
      for (std::size_t channel = 0; channel < 4; ++channel) {
        light.colour[channel] = source.colour[channel];
      }
      result.push_back(light);
    }
  } catch (const std::exception&) {
    result.clear();
  }
  return result;
}

}  // namespace

bool build_chargen_backdrop(const ResourceManager& manager, int width, int height,
                            std::vector<std::uint8_t>& out_rgba) {
  if (width <= 0 || height <= 0) {
    return false;
  }
  const auto area_resolution = manager.resolve("char_stage.are");
  if (area_resolution.missing() || !area_resolution.winner.has_value()) {
    return false;
  }
  std::string area_env;
  std::unique_ptr<dao::world::AreaObjects> area;
  std::array<double, 3> waypoint{0.0, 0.0, 0.0};
  try {
    const auto document = dao::gff3::parse_gff3(manager.read_resolution(area_resolution),
                                                area_resolution.winner->name);
    if (!document.root) {
      return false;
    }
    if (const auto* layout = document.root->find("Layout"); layout != nullptr) {
      if (const auto* text = std::get_if<std::string>(&layout->value.storage);
          text != nullptr) {
        area_env = *text;
        while (!area_env.empty() && (area_env.back() == '\0' || area_env.back() == ' ')) {
          area_env.pop_back();
        }
      }
    }
    auto parsed = dao::world::parse_area_objects(document);
    for (const auto& object : parsed.objects) {
      if (object.kind == "waypoint" && object.tag.has_value() &&
          *object.tag == "char_player") {
        waypoint = object.position;
        break;
      }
    }
    area = std::make_unique<dao::world::AreaObjects>(std::move(parsed));
  } catch (const std::exception&) {
    return false;
  }
  if (area_env.empty() || !area) {
    return false;
  }

  dao::viewer::Accumulator accumulator;
  CollisionSoup collision;
  std::vector<const AreaObject*> creatures;
  std::vector<std::int64_t> exclude_flags;
  std::vector<std::string> exclude_models{"fxe_"};
  bool render_rooms = true;
  bool interactive = false;
  bool cut_requested = false;
  double cut_time = 0.0;
  std::optional<dao::world::PlaybackSample> cut_sample;
  std::optional<dao::world::CutScene> cut_scene_data;
  std::optional<dao::world::Stage> cut_stage_data;
  bool cut_has_stage = false;
  dao::world::StagePlacement cut_stage_placement;
  std::map<std::string, dao::world::CubNode> cut_cub_nodes;
  std::map<int, std::string> cut_weapon_part_names;
  std::vector<double> cut_actor_heights;
  std::optional<dao::content::SaveGame> loaded_save;
  std::vector<FxInstance> fx_instances;
  std::map<std::string, FxKind> fx_kinds;
  std::map<std::string, dao::render::Texture> fx_textures;
  dao::render::MeshData sky_mesh;
  dao::render::Texture sky_texture;
  bool has_sky = false;
  bool sky_textured = false;
  const std::array<double, 3> no_look_at{0.0, 0.0, 0.0};
  bool no_has_look_at = false;
  float room_radius = 0.0F;
  double room_scale = 1.0;
  double tile_shrink = 1.0;

  RoomAssemblyState room_state{
      .area = *area,
      .manager = const_cast<ResourceManager&>(manager),
      .area_env = area_env,
      .creatures = creatures,
      .collision = collision,
      .accumulator = accumulator,
      .look_at = no_look_at,
      .has_look_at = no_has_look_at,
      .room_radius = room_radius,
      .room_scale = room_scale,
      .tile_shrink = tile_shrink,
      .exclude_flags = exclude_flags,
      .exclude_models = exclude_models,
      .render_rooms = render_rooms,
      .interactive = interactive,
      .cut_requested = cut_requested,
      .cut_time = cut_time,
      .cut_sample = cut_sample,
      .cut_scene_data = cut_scene_data,
      .cut_stage_data = cut_stage_data,
      .cut_has_stage = cut_has_stage,
      .cut_stage_placement = cut_stage_placement,
      .cut_cub_nodes = cut_cub_nodes,
      .cut_weapon_part_names = cut_weapon_part_names,
      .cut_actor_heights = cut_actor_heights,
      .loaded_save = loaded_save,
      .fx_instances = fx_instances,
      .fx_kinds = fx_kinds,
      .fx_textures = fx_textures,
      .sky_mesh = sky_mesh,
      .sky_texture = sky_texture,
      .has_sky = has_sky,
      .sky_textured = sky_textured};
  try {
    assemble_area_rooms(room_state);
  } catch (const std::exception&) {
    return false;
  }
  if (accumulator.batches.empty()) {
    return false;
  }

  std::vector<dao::render::MeshData> meshes;
  std::size_t tinted = 0;
  std::size_t textured = 0;
  const std::string no_tint;
  MaterialLoadingState material_state{.manager = manager,
                                      .accumulator = accumulator,
                                      .hair_tint = no_tint,
                                      .skin_tint = no_tint,
                                      .eye_tint = no_tint,
                                      .meshes = meshes,
                                      .tinted = tinted,
                                      .textured = textured};
  load_area_materials(material_state);

  const auto rig_lights = chargen_light_rig_lights(manager);
  const double aspect = static_cast<double>(width) / static_cast<double>(height);
  // Match the retail chargen stage camera: standing at the char_player
  // waypoint looking at the front of the stone arches, with the flagstone
  // floor visible under the character's feet.
  // Room, waypoint and light positions are assembled in render space (Y-up,
  // y_up_to_z_up applied): area (x, y, z) -> (x, z, -y).
  const std::array<double, 3> target{waypoint[0], waypoint[2] + 0.0, -waypoint[1]};
  const Mat4 view_projection =
      camera_build_projection(true, target, 3.14159265358979323846, 0.22, 5.4,
                              {0.0, 0.0, 1.0}, aspect, 60.0);

  dao::render::SoftwareBackend backend;
  backend.begin_frame(width, height, dao::render::Color{7, 8, 10, 255});
  std::size_t mesh_index = 0;
  for (auto& [name, batch] : accumulator.batches) {
    if (mesh_index >= meshes.size()) {
      break;
    }
    dao::render::DrawItem item;
    item.mesh = &meshes[mesh_index];
    const MaterialResources* resources = batch.material_res;
    const dao::render::Texture* diffuse =
        resources != nullptr ? &resources->texture
                             : (batch.texture.width > 0 ? &batch.texture : nullptr);
    item.texture = diffuse != nullptr && diffuse->width > 0 ? diffuse : nullptr;
    item.transform = view_projection;
    item.normals = Mat4{};
    item.lit = true;
    item.world_lit = true;
    item.world = Mat4{};
    item.lightmapped = false;
    item.lightmap = nullptr;
    auto lighting = level_lighting_for_room(batch.lighting_room);
    // Low-key studio fill matching the retail chargen chamber; the room's own
    // lightmaps/light rig alone leave the stone almost black in software.
    lighting.ambient[0] = 0.060F;
    lighting.ambient[1] = 0.052F;
    lighting.ambient[2] = 0.040F;
    // Overhead stage key from the paperdoll light rig shape: horizontal floor
    // catches a warm pool while vertical walls/columns stay in low ambient.
    lighting.sun_direction[0] = 0.0F;
    lighting.sun_direction[1] = -1.0F;
    lighting.sun_direction[2] = 0.0F;
    lighting.sun_colour[0] = 0.55F;
    lighting.sun_colour[1] = 0.45F;
    lighting.sun_colour[2] = 0.33F;
    if (!rig_lights.empty()) {
      lighting.count = 0;
      for (const auto& source : rig_lights) {
        if (lighting.count >= 4) {
          break;
        }
        auto light = source;
        // The rig is authored for the full paperdoll renderer; the backdrop
        // plate keeps its directional shape at low intensity so the stone
        // wall/columns stay dim while the floor pool reads.
        for (float& channel : light.colour) {
          channel *= 0.12F;
        }
        lighting.lights[lighting.count++] = light;
      }
      // Keep one room-local fill light in the remaining slot.
      if (lighting.count < 4) {
        const auto base = level_lighting_for_room(batch.lighting_room);
        if (base.count > 0) {
          lighting.lights[lighting.count++] = base.lights[0];
        }
      }
    }
    item.lighting = lighting;
    item.alpha_test = batch.alpha_test;
    item.debug_name = name.c_str();
    std::copy(std::begin(batch.tint), std::end(batch.tint), item.tint);
    item.tint_luminance = batch.tint_luminance;
    item.colour = batch.colour;
    if (resources != nullptr) {
      item.tint_mask = resources->tint_mask.width > 0 ? &resources->tint_mask : nullptr;
      item.normal_map = resources->normal_map.width > 0 ? &resources->normal_map : nullptr;
      item.specular_mask =
          resources->specular_mask.width > 0 ? &resources->specular_mask : nullptr;
      std::copy(std::begin(resources->falloff), std::end(resources->falloff), item.falloff);
      item.specular_mult = resources->specular_mult;
    } else if (batch.tint_mask.width > 0) {
      item.tint_mask = &batch.tint_mask;
    }
    item.fog_enabled = false;
    item.glow[0] = item.glow[1] = item.glow[2] = item.glow[3] = 0.0F;
    backend.draw(item);
    ++mesh_index;
  }
  auto surface = backend.resolve();
  if (surface.width != width || surface.height != height) {
    return false;
  }
  out_rgba = std::move(surface.rgba);
  // Low-key stage grade: lift the dim stone floor/wall just enough to read
  // behind the key-lit character, then vignette the edges to black so the
  // strip blends into the UI panel like the retail chargen plate.
  const float exposure = 1.35F;
  const float gamma = 0.90F;
  for (int y = 0; y < height; ++y) {
    const float ny = (static_cast<float>(y) / static_cast<float>(height - 1) - 0.55F) * 2.0F;
    for (int x = 0; x < width; ++x) {
      const float nx = (static_cast<float>(x) / static_cast<float>(width - 1) - 0.5F) * 2.0F;
      const float radius2 = nx * nx * 0.72F + ny * ny * 0.30F;
      const float vignette = std::clamp(1.0F - 0.52F * radius2, 0.30F, 1.0F);
      const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
      for (int channel = 0; channel < 3; ++channel) {
        float value = static_cast<float>(out_rgba[index + channel]) / 255.0F;
        value = std::pow(value, gamma) * exposure * vignette;
        out_rgba[index + channel] =
            static_cast<std::uint8_t>(std::clamp(value * 255.0F, 0.0F, 255.0F));
      }
      out_rgba[index + 3] = 255;
    }
  }
  return true;
}

}  // namespace dao::viewer
