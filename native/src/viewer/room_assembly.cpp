#include "viewer/room_assembly.hpp"
#include "viewer/lighting.hpp"

namespace dao::viewer {

void assemble_area_rooms(RoomAssemblyState& state) {
  auto& manager = state.manager;
  const auto& area_env = state.area_env;
  const auto& creatures = state.creatures;
  auto& collision = state.collision;
  auto& accumulator = state.accumulator;
  const auto& look_at = state.look_at;
  const auto& has_look_at = state.has_look_at;
  const auto& room_radius = state.room_radius;
  const auto& room_scale = state.room_scale;
  const auto& tile_shrink = state.tile_shrink;
  const auto& exclude_flags = state.exclude_flags;
  const auto& exclude_models = state.exclude_models;
  const bool render_rooms = state.render_rooms;
  auto& fx_instances = state.fx_instances;
  auto& fx_kinds = state.fx_kinds;
  auto& fx_textures = state.fx_textures;
  auto& sky_mesh = state.sky_mesh;
  auto& sky_texture = state.sky_texture;
  auto& has_sky = state.has_sky;
  auto& sky_textured = state.sky_textured;
  if (render_rooms) {
    // The ARE names its environment (``Layout``); the rooms are
    // ``<env>_*.rml`` inside the env container. Geometry is static, so it is
    // appended once, before the mesh batches are cut.
    const std::string& env = area_env;
    // Distance culling around the first placed creature: a level has tens of
    // thousands of models and only the ones near the viewpoint matter.
    std::optional<std::array<double, 3>> room_anchor;
    if (room_radius > 0.0F) {
      if (has_look_at) {
        room_anchor = look_at;
      } else if (!creatures.empty()) {
        room_anchor = creatures.front()->position;
      }
    }
    std::size_t rooms = 0;
    std::size_t culled = 0;
    std::size_t room_models = 0;
    std::size_t room_missing = 0;
    // The same prop mesh is placed hundreds of times per environment; parsing
    // it once and reusing the geometry is the difference between seconds and
    // minutes here.
    append_opf_soup(collision, manager, area_env);
    std::map<std::string, dao::world::RenderModel> room_geometry;
    // Parallel cache of each hierarchy's chunk -> LMAT suffix (``_5e`` etc).
    std::map<std::string, std::map<std::string, std::string>> room_suffixes;
    // Baked room lightmap atlases (``hrt201d_Room400.dds`` and friends), kept
    // alive in the persistent cache so batches/items can point at them.
    auto& lightmap_textures = lightmap_atlas_cache();
    const auto build_fx_kind = [&](const std::string& material, int cols, int rows) -> bool {
      if (fx_kinds.find(material) != fx_kinds.end()) {
        return true;
      }
      const auto blend_mode = fx_material_blend(manager, material);
      if (!blend_mode) {
        return false;
      }
      dao::render::Texture texture;
      bool alpha_test = false;
      int alpha_class = 0;
      dao::render::Texture mask;
      if (!load_diffuse(manager, material, texture, alpha_test, alpha_class, mask) ||
          texture.width <= 0 || texture.height <= 0) {
        return false;
      }
      // dot_blur.dds is a white RGB disc with the shape in alpha. The additive
      // blend state is SRC_ALPHA/ONE (original vfx0_addv.psh), so the texture's
      // alpha modulates the card directly; no RGB premultiply is needed.
      FxKind kind;
      kind.material = material;
      kind.blend = *blend_mode;
      // VolTexBlend cloud textures are one continuous cloud animation volume,
      // not a contact sheet; their emitter 6181/6182 grid describes the
      // volume slicing, so draw the whole mask as a single soft card.
      if (*blend_mode == dao::render::Blend::Alpha) {
        cols = 1;
        rows = 1;
      }
      const int frame_count = std::max(1, cols) * std::max(1, rows);
      kind.frames.reserve(static_cast<std::size_t>(frame_count));
      for (int frame = 0; frame < frame_count; ++frame) {
        const int col = frame % cols;
        const int row = frame / cols;
        const float u0 = static_cast<float>(col) / static_cast<float>(cols);
        const float v0 = static_cast<float>(row) / static_cast<float>(rows);
        const float du = 1.0F / static_cast<float>(cols);
        const float dv = 1.0F / static_cast<float>(rows);
        dao::render::MeshData mesh;
        // Unit billboard in render space: X is width, Y is height from the
        // emitter position (0 at the bottom, 1 at the top), Z is unused; the
        // per-particle transform orients it.
        const std::array<std::array<float, 3>, 4> corners = {{
            {-0.5F, 0.0F, 0.0F},
            {0.5F, 0.0F, 0.0F},
            {0.5F, 1.0F, 0.0F},
            {-0.5F, 1.0F, 0.0F},
        }};
        // Bottom of the quad samples the lower image row (the flame base),
        // top samples v0 (the flame tip).
        const std::array<std::array<float, 2>, 4> uvs = {{
            {u0, v0 + dv},
            {u0 + du, v0 + dv},
            {u0 + du, v0},
            {u0, v0},
        }};
        for (std::size_t corner = 0; corner < 4; ++corner) {
          dao::render::Vertex vertex;
          vertex.px = corners[corner][0];
          vertex.py = corners[corner][1];
          vertex.pz = corners[corner][2];
          vertex.nx = 0.0F;
          vertex.ny = 0.0F;
          vertex.nz = 1.0F;
          vertex.u = uvs[corner][0];
          vertex.v = uvs[corner][1];
          mesh.vertices.push_back(vertex);
        }
        mesh.indices = {0, 1, 2, 0, 2, 3};
        kind.frames.push_back(std::move(mesh));
      }
      fx_textures.emplace(material, std::move(texture));
      fx_kinds.emplace(material, std::move(kind));
      return true;
    };
    std::size_t cache_hits = 0;
    // Rooms list some models twice at the identical transform (21 in this
    // environment). Drawing both leaves two coincident surfaces fighting for
    // pixels, which shows up as flickering floor. The key is file + position +
    // orientation, so distinct placements are never dropped.
    std::set<std::string> placed_once;
    std::map<std::string, int> room_id_by_file;
    PhySceneCache phy_scene_cache;
    reset_scene_shadow_state();
    const auto room_load_started = std::chrono::steady_clock::now();
    double room_layout_ms = 0.0;
    double room_phy_ms = 0.0;
    if (!area_env.empty()) {
      if (const auto area_path = find_area_layout(manager.root(), area_env)) {
        try {
          std::ifstream input(*area_path, std::ios::binary);
          std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                                  std::istreambuf_iterator<char>());
          const auto document = dao::gff4::parse_gff4(
              std::as_bytes(std::span(bytes.data(), bytes.size())), *area_path);
          if (document.top_level) {
            if (const auto* rooms_field = document.top_level->get(3016);
                rooms_field != nullptr && rooms_field->value.kind == dao::gff4::ValueKind::list) {
              for (const auto& room_value : rooms_field->value.list) {
                if (room_value.kind != dao::gff4::ValueKind::struct_value ||
                    !room_value.structure) {
                  continue;
                }
                const auto* id_field = room_value.structure->get(3031);
                const auto* file_field = room_value.structure->get(3033);
                if (id_field == nullptr || file_field == nullptr ||
                    id_field->value.kind != dao::gff4::ValueKind::integer) {
                  continue;
                }
                std::string file = file_field->value.text;
                while (!file.empty() && file.back() == '\0') {
                  file.pop_back();
                }
                room_id_by_file[file] = static_cast<int>(id_field->value.integer);
              }
            }
          }
        } catch (const std::exception&) {
        }
      }
    }
    const auto room_id_for_layout = [&](const std::string& entry, const std::string& source) {
      const auto found = room_id_by_file.find(source);
      if (found != room_id_by_file.end()) {
        return found->second;
      }
      std::string stem = entry;
      if (const auto dot = stem.find_last_of('.'); dot != std::string::npos) {
        stem = stem.substr(0, dot);
      }
      const auto by_name = room_id_by_file.find(stem);
      if (by_name != room_id_by_file.end()) {
        return by_name->second;
      }
      // Room layout names end in ``_<EnvRoomID>`` for standard interiors.
      const auto underscore = stem.find_last_of('_');
      if (underscore != std::string::npos) {
        try {
          return std::stoi(stem.substr(underscore + 1));
        } catch (const std::exception&) {
        }
      }
      return -1;
    };
    if (!env.empty()) {
      for (const auto& [container, entries] : room_layouts_of(manager, env)) {
        for (const auto& entry : entries) {
          dao::world::RoomLayout layout;
          const auto layout_started = std::chrono::steady_clock::now();
          try {
            layout = dao::world::read_room_layout(manager.root() / container, entry);
          } catch (const std::exception&) {
            continue;
          }
          room_layout_ms += std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - layout_started)
                                .count();
          const std::string source_name = container;
          const int layout_room_id = room_id_for_layout(entry, source_name);
          {
            // ``EnvRoomDynShadowEnabled`` / ``EnvRoomDynShadowDirection`` /
            // ``DynamicShadowVectorGame``: the room's runtime shadow record.
            RoomShadowInfo shadow;
            shadow.enabled = layout.dyn_shadow_enabled.value_or(false);
            if (layout.dyn_shadow_dynamic_vector.has_value()) {
              const auto& v = *layout.dyn_shadow_dynamic_vector;
              shadow.direction = {static_cast<float>(v[0]), static_cast<float>(v[1]),
                                  static_cast<float>(v[2]), static_cast<float>(v[3])};
            } else if (layout.dyn_shadow_direction.has_value()) {
              const auto& v = *layout.dyn_shadow_direction;
              shadow.direction = {static_cast<float>(v[0]), static_cast<float>(v[1]),
                                  static_cast<float>(v[2]), 0.0F};
            }
            set_room_shadow_info(layout_room_id, shadow);
          }
          ++rooms;
          for (const auto& model : layout.models) {
            {
              const auto& p = model.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0});
              auto q = model.orientation.value_or(std::array<double, 4>{0.0, 0.0, 0.0, 1.0});
              const auto& room = layout.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0});
              // q and -q are the same rotation, and the room offset belongs in the
              // key: the same model placed by two rooms at one world position is
              // still double geometry.
              if (q[3] < 0.0) {
                q = {-q[0], -q[1], -q[2], -q[3]};
              }
              char placement[320];
              std::snprintf(placement, sizeof(placement), "%s|%.3f,%.3f,%.3f|%.2f,%.2f,%.2f,%.2f",
                            model.file.c_str(), p[0] + room[0], p[1] + room[1], p[2] + room[2],
                            q[0], q[1], q[2], q[3]);
              if (!placed_once.insert(placement).second) {
                ++culled;
                if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                  std::cerr << "duplicate placement skipped: " << model.file << '\n';
                }
                continue;
              }
            }
            // Collision is assembled for every placement, cached geometry or
            // not, because the cache only reuses the mesh while the transform
            // (and therefore the collision) differs per placement.
            {
              // The oracle's composition, not the render matrix: room pose then
              // model pose, with neither tile shrink nor the stacked offset
              // (both are render workarounds, and the oracle does not know them).
              const std::optional<std::array<double, 3>>* room_position = &layout.position;
              const std::optional<std::array<double, 4>>* room_orientation = &layout.orientation;
              const auto room_pose = pose_from(room_position, room_orientation, 1.0);
              const std::optional<std::array<double, 3>>* model_position = &model.position;
              const std::optional<std::array<double, 4>>* model_orientation = &model.orientation;
              const auto model_pose =
                  pose_from(model_position, model_orientation, model.scale.value_or(1.0));
              const auto phy_started = std::chrono::steady_clock::now();
              append_phy_soup(collision, manager, model.file, compose_pose(room_pose, model_pose),
                              layout_room_id, &phy_scene_cache);
              room_phy_ms += std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - phy_started)
                                 .count();
            }
            if (room_anchor.has_value()) {
              const auto& anchor = *room_anchor;
              // ``bounds_center`` is already in area/world space (room transform
              // included), so do not add ``layout.position`` again.
              const bool has_bounds = model.bounds_center.has_value();
              const auto center = model.bounds_center.value_or(
                  model.position.value_or(std::array<double, 3>{0.0, 0.0, 0.0}));
              const auto dx = center[0] +
                              (has_bounds || !layout.position ? 0.0 : (*layout.position)[0]) -
                              anchor[0];
              const auto dy = center[1] +
                              (has_bounds || !layout.position ? 0.0 : (*layout.position)[1]) -
                              anchor[1];
              const auto dz = center[2] +
                              (has_bounds || !layout.position ? 0.0 : (*layout.position)[2]) -
                              anchor[2];
              const auto reach =
                  room_radius + static_cast<float>(model.bounds_radius.value_or(0.0));
              if (dx * dx + dy * dy + dz * dz > static_cast<double>(reach) * reach) {
                ++culled;
                continue;
              }
            }
            if (model.file.empty()) {
              continue;
            }
            if (!exclude_flags.empty() && model.flag.has_value() &&
                std::find(exclude_flags.begin(), exclude_flags.end(), *model.flag) !=
                    exclude_flags.end()) {
              ++culled;
              continue;
            }
            if (!exclude_models.empty()) {
              const bool skipped = std::any_of(
                  exclude_models.begin(), exclude_models.end(), [&](const std::string& needle) {
                    return model.file.find(needle) != std::string::npos;
                  });
              if (skipped) {
                ++culled;
                continue;
              }
            }
            std::string mesh_name = model.file;
            std::transform(mesh_name.begin(), mesh_name.end(), mesh_name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (mesh_name.size() < 4 || mesh_name.compare(mesh_name.size() - 4, 4, ".mmh") != 0) {
              mesh_name += ".mmh";
            }
            if (mesh_name.find("_lc.mmh") != std::string::npos ||
                mesh_name.find("_ll.mmh") != std::string::npos) {
              // Room light hierarchies: no renderable mesh. ``_lc`` carries
              // the static figure lights (`Char_*`, affectDomain 1); ``_ll``
              // carries the room's `nalt` ambient light (used by figures too).
              try {
                const auto light_resolution = manager.resolve(mesh_name);
                if (!light_resolution.missing()) {
                  const auto light_document =
                      dao::gff4::parse_gff4(manager.read_resolution(light_resolution), mesh_name);
                  if (light_document.top_level) {
                    CharacterLightSet* target = nullptr;
                    auto& light_sets = character_light_sets();
                    for (auto& existing : light_sets) {
                      if (existing.entry == layout.entry) {
                        target = &existing;
                        break;
                      }
                    }
                    if (target == nullptr) {
                      light_sets.emplace_back();
                      target = &light_sets.back();
                      target->entry = layout.entry;
                      target->room_id = layout_room_id;
                    }
                    std::vector<CharacterPointLight> lights;
                    std::vector<CharacterPointLight> level_lights;
                    dao::gff4::Value4 light_root;
                    light_root.kind = dao::gff4::ValueKind::struct_value;
                    light_root.structure = light_document.top_level;
                    collect_character_point_lights(light_root, {0.0F, 0.0F, 0.0F}, lights, target,
                                                   &level_lights);
                    if (!lights.empty() || !level_lights.empty() || target->has_ambient) {
                      const Mat4 light_world = Mat4::multiply(
                          y_up_to_z_up(), room_model_matrix(layout, model, room_scale));
                      if (!target->has_anchor) {
                        target->anchor = {light_world.m[12], light_world.m[13], light_world.m[14]};
                        target->has_anchor = true;
                      }
                      for (auto light : lights) {
                        light.position = transform_point(light_world, light.position);
                        target->lights.push_back(light);
                      }
                      for (auto light : level_lights) {
                        light.position = transform_point(light_world, light.position);
                        target->level_lights.push_back(light);
                      }
                      if (std::getenv("DAO_LIGHT_DEBUG") != nullptr) {
                        std::cerr << "char light set " << layout.entry << " room "
                                  << target->room_id << ' ' << model.file << " anchor "
                                  << target->anchor[0] << ' ' << target->anchor[1] << ' '
                                  << target->anchor[2] << " lights " << target->lights.size()
                                  << " level " << target->level_lights.size() << " ambient "
                                  << (target->has_ambient ? 1 : 0);
                        if (target->has_ambient) {
                          std::cerr << " nalt " << target->ambient[0] << ' ' << target->ambient[1]
                                    << ' ' << target->ambient[2] << ' ' << target->ambient[3];
                        }
                        std::cerr << '\n';
                        for (const auto& light : target->lights) {
                          std::cerr << "  light " << light.position[0] << ' ' << light.position[1]
                                    << ' ' << light.position[2] << " reach " << light.reach
                                    << " colour " << light.colour[0] << ' ' << light.colour[1]
                                    << ' ' << light.colour[2] << '\n';
                        }
                        for (const auto& light : target->level_lights) {
                          std::cerr << "  level light " << light.position[0] << ' '
                                    << light.position[1] << ' ' << light.position[2] << " reach "
                                    << light.reach << " colour " << light.colour[0] << ' '
                                    << light.colour[1] << ' ' << light.colour[2] << '\n';
                        }
                      }
                    }
                  }
                }
              } catch (const std::exception&) {
              }
              continue;
            }
            if (mesh_name.rfind("fxe_", 0) == 0) {
              try {
                const auto fx_resolution = manager.resolve(mesh_name);
                if (!fx_resolution.missing()) {
                  const auto fx_file =
                      dao::gff4::parse_gff4(manager.read_resolution(fx_resolution), mesh_name);
                  std::vector<FxEmitterDef> emitters;
                  if (fx_file.top_level) {
                    collect_fx_emitters(*fx_file.top_level, emitters);
                  }
                  const auto fx_world =
                      Mat4::multiply(y_up_to_z_up(), room_model_matrix(layout, model, room_scale));
                  float scale = 1.0F;
                  {
                    const auto axis = fx_transform_direction(fx_world, {1.0F, 0.0F, 0.0F});
                    scale = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
                    if (scale < 1e-4F) {
                      scale = 1.0F;
                    }
                  }
                  for (const auto& emitter : emitters) {
                    std::string emitter_model = emitter.model;
                    std::transform(
                        emitter_model.begin(), emitter_model.end(), emitter_model.begin(),
                        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (emitter_model.empty() || emitter_model.find("dis") != std::string::npos) {
                      continue;
                    }
                    if (!build_fx_kind(emitter_model, emitter.sheet_cols, emitter.sheet_rows)) {
                      continue;
                    }
                    FxInstance instance;
                    instance.kind = emitter_model;
                    instance.name = emitter.name;
                    instance.source = mesh_name;
                    instance.world = fx_world;
                    instance.local_offset = emitter.offset;
                    instance.local_rotation = emitter.rotation;
                    instance.particle_count = std::clamp(emitter.particle_count, 1, 64);
                    instance.lifetime = emitter.lifetime;
                    instance.spawn_radius = emitter.spawn_radius;
                    instance.spawn_height = emitter.spawn_height;
                    instance.base_width = emitter.base_width;
                    instance.base_height = emitter.base_height;
                    instance.color = emitter.color;
                    instance.fps = emitter.fps;
                    instance.keys = emitter.keys;
                    instance.oriented = emitter_model.find("day_beam") != std::string::npos;
                    instance.scale = scale;
                    // Hanging-lamp flame/fire sheets rise from their emitter
                    // base (bottom-anchored) so the flame sits in the neck
                    // under the cap; the radial dotblur halo is centred on its
                    // authored offset (+0.314 m, around the lantern), and only
                    // ground-hugging fog cards stand on the floor.
                    const bool lamp_flame = mesh_name.find("fire_small") != std::string::npos;
                    const bool fog = emitter_model.find("smoke_vol") != std::string::npos;
                    const bool radial_glow = emitter_model.find("dotblur") != std::string::npos;
                    instance.bottom_anchor = fog || (lamp_flame && !radial_glow);
                    if (fog) {
                      instance.brightness = 0.8F;
                    } else if (emitter_model.find("fire") != std::string::npos) {
                      instance.brightness = 2.4F;
                    } else if (emitter_model.find("dotblur") != std::string::npos) {
                      instance.brightness = 12.0F;
                    } else if (emitter_model.find("dust") != std::string::npos) {
                      instance.brightness = 1.5F;
                    } else if (emitter_model.find("day_beam") != std::string::npos) {
                      instance.brightness = 4.5F;
                    } else if (emitter_model.find("sunshine") != std::string::npos) {
                      instance.brightness = 6.0F;
                    } else {
                      instance.brightness = 1.6F;
                    }
                    instance.seed =
                        0x9E3779B9U * (static_cast<std::uint32_t>(fx_instances.size()) + 1U);
                    if (std::getenv("DAO_FX_DEBUG") != nullptr) {
                      const auto p = fx_transform_point(fx_world, emitter.offset);
                      const auto o = fx_transform_point(fx_world, {0.0F, 0.0F, 0.0F});
                      std::cerr << "fx " << mesh_name << " " << emitter.name << " " << emitter_model
                                << " origin " << o[0] << ' ' << o[1] << ' ' << o[2] << " pos "
                                << p[0] << ' ' << p[1] << ' ' << p[2] << " count "
                                << instance.particle_count << " size " << emitter.base_width << 'x'
                                << emitter.base_height << " keys " << emitter.keys.size()
                                << " spawn " << emitter.spawn_radius << 'x' << emitter.spawn_height
                                << std::endl;
                    }
                    fx_instances.push_back(std::move(instance));
                  }
                }
              } catch (const std::exception&) {
              }
              continue;
            }
            for (const auto& lightmap : model.lightmaps) {
              if (lightmap.atlas.empty()) {
                continue;
              }
              std::string key = lightmap.atlas;
              std::transform(key.begin(), key.end(), key.begin(),
                             [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
              if (lightmap_textures.find(key) == lightmap_textures.end()) {
                dao::render::Texture texture;
                if (load_dds_resource(manager, lightmap.atlas, texture)) {
                  lightmap_textures.emplace(key, std::move(texture));
                }
              }
            }
            const auto cached = room_geometry.find(mesh_name);
            if (cached != room_geometry.end()) {
              ++cache_hits;
              accumulator.begin_actor();
              accumulator.append(
                  cached->second,
                  Mat4::multiply(y_up_to_z_up(), room_model_matrix(layout, model, room_scale)),
                  nullptr, nullptr, &model.lightmaps, &lightmap_textures,
                  room_suffixes.find(mesh_name) != room_suffixes.end() ? &room_suffixes[mesh_name]
                                                                       : nullptr,
                  layout_room_id, true);
              ++room_models;
              continue;
            }
            // Room models name their mesh literally (``lak401d_0_ll``); the
            // ``_0``/``_2``/``_3`` variant only exists for some props, so try
            // the literal name first and the variant second.
            auto resolution = manager.resolve(mesh_name);
            if (resolution.missing() && mesh_name.size() > 4) {
              const auto second =
                  manager.resolve(mesh_name.substr(0, mesh_name.size() - 4) + "_0.mmh");
              if (!second.missing()) {
                mesh_name = mesh_name.substr(0, mesh_name.size() - 4) + "_0.mmh";
                resolution = second;
              }
            }
            if (resolution.missing()) {
              if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                std::cerr << "  room miss " << mesh_name << std::endl;
              }
              ++room_missing;
              continue;
            }
            dao::world::ModelHierarchy hierarchy;
            dao::world::Mesh mesh;
            try {
              hierarchy = dao::world::parse_mmh(manager.read_resolution(resolution), mesh_name);
              const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
              if (mesh_resolution.missing()) {
                if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                  std::cerr << "  room mesh miss " << hierarchy.mesh_name << " for " << mesh_name
                            << std::endl;
                }
                ++room_missing;
                continue;
              }
              mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                           hierarchy.mesh_name);
            } catch (const std::exception& error) {
              if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                std::cerr << "  room error " << mesh_name << ": " << error.what() << std::endl;
              }
              ++room_missing;
              continue;
            }
            auto geometry = dao::world::build_render_model(mesh, hierarchy);
            apply_submesh_node_transforms(geometry, hierarchy);
            // ``BLK_Master``/``black`` are blockout/collision submeshes with no
            // texture bindings at all (``BLK_Master.mao`` has zero texture
            // entries). They are not visible geometry, but many architectural
            // meshes (walls, pillars, arches) carry one blockout submesh *next
            // to* their visible submeshes: drop only the blockout submesh, never
            // the whole model, or the walls and roofs disappear.
            if (std::getenv("DAO_SHOW_BLOCKOUT") == nullptr) {
              geometry.submeshes.erase(
                  std::remove_if(geometry.submeshes.begin(), geometry.submeshes.end(),
                                 [](const auto& submesh) {
                                   return submesh.material == "BLK_Master" ||
                                          submesh.material == "black";
                                 }),
                  geometry.submeshes.end());
              if (geometry.submeshes.empty()) {
                ++room_missing;
                continue;
              }
            }
            // A bad scale/orientation in one row must not paint over the whole
            // frame (a stretched water or "sky" plane does exactly that).
            float lo[3] = {1e9F, 1e9F, 1e9F};
            float hi[3] = {-1e9F, -1e9F, -1e9F};
            for (const auto& submesh : geometry.submeshes) {
              for (const auto& vertex : submesh.vertices) {
                const float px = vertex.px;
                const float py = vertex.py;
                const float pz = vertex.pz;
                lo[0] = std::min(lo[0], px);
                hi[0] = std::max(hi[0], px);
                lo[1] = std::min(lo[1], py);
                hi[1] = std::max(hi[1], py);
                lo[2] = std::min(lo[2], pz);
                hi[2] = std::max(hi[2], pz);
              }
            }
            const float diagonal =
                std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) +
                          (hi[2] - lo[2]) * (hi[2] - lo[2]));
            // Some room models (FX and ``prp_collision_wall``) decode to a
            // degenerate extent of ~3.5e9 units; drawn as-is they envelop the
            // camera and the frame becomes a flat wall. Skip them by extent.
            if (!std::isfinite(diagonal) || diagonal > 5000.0F) {
              if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
                std::cerr << "  degenerate " << mesh_name << " diag " << diagonal << std::endl;
              }
              ++room_missing;
              continue;
            }
            if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
              // Floor tiles in this environment are 8.23 wide on an 8.00 grid, so
              // neighbours overlap by 23 cm at identical height and fight for
              // pixels. ``--tile-shrink 0.97`` trims them back to the grid cell.
              double extra_scale = 1.0;
              if (tile_shrink != 1.0) {
                std::string lower = model.file;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (lower.find("floor") != std::string::npos) {
                  extra_scale = tile_shrink;
                }
              }
              const float world_diagonal = diagonal *
                                           static_cast<float>(model.scale.value_or(1.0)) *
                                           static_cast<float>(extra_scale);
              std::cerr << "  room mesh " << mesh_name << " diag " << diagonal << " world "
                        << world_diagonal << std::endl;
              if (world_diagonal > 200.0F) {
                std::cerr << "LARGE " << mesh_name << " world " << world_diagonal << " pos "
                          << model.position.value_or(std::array<double, 3>{0, 0, 0})[0] << ' '
                          << model.position.value_or(std::array<double, 3>{0, 0, 0})[1] << ' '
                          << model.position.value_or(std::array<double, 3>{0, 0, 0})[2]
                          << std::endl;
              }
            }
            const auto world = Mat4::multiply(
                y_up_to_z_up(),
                room_model_matrix(layout, model,
                                  room_scale * tile_shrink_for(model.file, tile_shrink),
                                  stacked_offset(model)));
            std::map<std::string, std::string> suffix_map;
            for (const auto& submesh_entry : hierarchy.submeshes) {
              suffix_map[submesh_entry.name] = submesh_entry.suffix;
            }
            room_suffixes.emplace(mesh_name, suffix_map);
            accumulator.begin_actor();
            accumulator.append(geometry, world, nullptr, nullptr, &model.lightmaps,
                               &lightmap_textures, &room_suffixes[mesh_name], layout_room_id,
                               true);
            room_geometry.emplace(mesh_name, std::move(geometry));
            ++room_models;
          }
        }
      }
    }
    if (std::getenv("DAO_LOAD_TIMING") != nullptr) {
      const double total_ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - room_load_started)
                                  .count();
      std::fprintf(stderr, "load timing: rooms %.0f ms (layout %.0f, phy %.0f, other %.0f)\n",
                   total_ms, room_layout_ms, room_phy_ms, total_ms - room_layout_ms - room_phy_ms);
    }
    std::cout << "rooms " << rooms << " models " << room_models << " culled " << culled
              << " missing " << room_missing << " unique " << room_geometry.size() << " cache "
              << cache_hits << " env " << (env.empty() ? "-" : env) << std::endl;
    // The ARL names the skydome model (``sb_day`` for this environment) and
    // the sunlight direction. Build the dome mesh in render space, centred on
    // the camera in the draw path; the sky material is procedural (Sky.mat),
    // so drive it with vertex colours from the ARL sun/sky parameters.
    if (const auto layout_path = find_area_layout(manager.root(), area_env)) {
      const auto sky = read_sky_settings(*layout_path);
      // static1.psh mml_vFogParams: density is AtmoFogIntensity (fogBlend held
      // at full here), cap is AtmoFogCap (minimum scene factor = 1 - cap).
      set_scene_fog(sky.fog_intensity > 0.0F, sky.fog_color, sky.fog_cap,
                    sky.fog_intensity);
      if (sky.is_chunk) {
        set_scene_sun(true, sky.sun_direction, sky.sun_color, sky.sun_color_char);
      } else {
        set_scene_sun(false, sky.sun_direction, sky.sun_color, sky.sun_color_char);
      }
      if (!sky.skydome_model.empty()) {
        try {
          const auto sky_model = sky.skydome_model + ".mmh";
          const auto sky_resolution = manager.resolve(sky_model);
          if (!sky_resolution.missing()) {
            const auto hierarchy =
                dao::world::parse_mmh(manager.read_resolution(sky_resolution), sky_model);
            const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
            if (!mesh_resolution.missing()) {
              const auto mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                                      hierarchy.mesh_name);
              auto model = dao::world::build_render_model(mesh, hierarchy);
              apply_submesh_node_transforms(model, hierarchy);
              const dao::world::RenderSubmesh* sky_submesh = nullptr;
              for (const auto& submesh : model.submeshes) {
                if (submesh.material.find("sb_") == 0 ||
                    submesh.material.find("Sky") != std::string::npos) {
                  sky_submesh = &submesh;
                  break;
                }
              }
              if (sky_submesh == nullptr && !model.submeshes.empty()) {
                sky_submesh = &model.submeshes.front();
              }
              if (sky_submesh != nullptr && !sky_submesh->indices.empty()) {
                bool alpha_test = false;
                int alpha_class = 0;
                dao::render::Texture mask;
                sky_textured = load_diffuse(manager, sky_submesh->material, sky_texture, alpha_test,
                                            alpha_class, mask);
                const auto sun_travel =
                    fx_normalise(fx_transform_direction(y_up_to_z_up(), sky.sun_direction));
                const std::array<float, 3> sun_position{
                    -sun_travel[0] * 1.0F, -sun_travel[1] * 1.0F, -sun_travel[2] * 1.0F};
                sky_mesh.vertices.reserve(sky_submesh->vertices.size());
                for (const auto& source : sky_submesh->vertices) {
                  dao::render::Vertex vertex;
                  const std::array<float, 3> p =
                      fx_transform_point(y_up_to_z_up(), {source.px, source.py, source.pz});
                  vertex.px = p[0];
                  vertex.py = p[1];
                  vertex.pz = p[2];
                  vertex.nx = 0.0F;
                  vertex.ny = 1.0F;
                  vertex.nz = 0.0F;
                  vertex.u = source.u;
                  vertex.v = source.v;
                  const auto direction = fx_normalise(p);
                  const float altitude = std::clamp(direction[1], 0.0F, 1.0F);
                  const float t = std::pow(altitude, 0.45F);
                  std::array<float, 3> colour{0.95F + (0.46F - 0.95F) * t,
                                              0.88F + (0.62F - 0.88F) * t,
                                              0.78F + (0.88F - 0.78F) * t};
                  const float d = std::max(0.0F, direction[0] * sun_position[0] +
                                                     direction[1] * sun_position[1] +
                                                     direction[2] * sun_position[2]);
                  const float glow = std::pow(d, 5.0F) * 0.7F + std::pow(d, 28.0F) * 1.6F;
                  colour[0] = std::min(2.0F, colour[0] + sky.sun_color[0] * 2.0F * glow);
                  colour[1] = std::min(2.0F, colour[1] + sky.sun_color[1] * 2.0F * glow);
                  colour[2] = std::min(2.0F, colour[2] + sky.sun_color[2] * 2.0F * glow);
                  vertex.lr = colour[0];
                  vertex.lg = colour[1];
                  vertex.lb = colour[2];
                  sky_mesh.vertices.push_back(vertex);
                }
                sky_mesh.indices = sky_submesh->indices;
                has_sky = true;
              }
            }
          }
        } catch (const std::exception&) {
        }
      }
    }
  }
}

}  // namespace dao::viewer
