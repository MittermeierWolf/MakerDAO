#include "viewer/actor_binding.hpp"
#include <unordered_map>
#include "viewer/equipment.hpp"
#include "dao/world/actor_binding.hpp"

namespace dao::viewer {

void bind_placed_creatures(ActorBindingState& state) {
  dao::world::ItemDefs item_defs;
  static_cast<void>(dao::world::load_item_defs(state.manager, item_defs));
  auto& creatures = state.creatures;
  auto& limit = state.limit;
  auto& placed = state.placed;
  auto& bound = state.bound;
  auto& morphs = state.morphs;
  auto& parts = state.parts;
  auto& unreadable_models = state.unreadable_models;
  const auto& tag_filter = state.tag_filter;
  auto& cut_requested = state.cut_requested;
  const auto& synthetic_cut_objects = state.synthetic_cut_objects;
  const auto& cut_object_alias = state.cut_object_alias;
  const auto& cut_actor_by_tag = state.cut_actor_by_tag;
  const auto& cut_actor_by_suffix = state.cut_actor_by_suffix;
  auto& manager = state.manager;
  const auto& appearances = state.appearances;
  auto& cut_actor_heights = state.cut_actor_heights;
  const auto& cut_sample = state.cut_sample;
  auto& hair_tint = state.hair_tint;
  auto& skin_tint = state.skin_tint;
  auto& eye_tint = state.eye_tint;
  auto& tables = state.tables;
  const auto& look_at_resources = state.look_at_resources;
  auto& interactive = state.interactive;
  const auto& anim_name = state.anim_name;
  const auto& anim_time = state.anim_time;
  const auto& idle = state.idle;
  const auto& animation = state.animation;
  auto& ambient_animations = state.ambient_animations;
  auto& idle_cache = state.idle_cache;
  auto& skeletons = state.skeletons;
  auto& accumulator = state.accumulator;
  auto& animated_actors = state.animated_actors;
  auto& cut_scene_data = state.cut_scene_data;
  const auto& cut_time = state.cut_time;
  auto& actor_materials = state.actor_materials;
  auto find_cut_actor = [&state](const std::string& tag) { return state.find_cut_actor(tag); };
  auto apply_cut_body_layers = [&state](ActorBody& body, const dao::world::ActorSample& sample,
                                        double time) {
    state.apply_cut_body_layers(body, sample, time);
  };
  auto face_blueprint_for = [&state](const std::string& name) {
    return state.face_blueprint_for(name);
  };
  auto update_cut_face_pose = [&state](ActorBody& body, const dao::world::CutActor& actor,
                                       double time) {
    state.update_cut_face_pose(body, actor, time);
  };
  auto spawn_cut_weapons = [&state](int slot, const std::string& utc) {
    state.spawn_cut_weapons(slot, utc);
  };
  for (const auto* object : creatures) {
    // ``--limit`` caps the ambient area creatures (loading-screen budget), not
    // cut-only role bodies requested with ``--cut-role`` / synthesized for the
    // active cut.  Those were appended after the area rows, so a limit below
    // creatures.size() used to stop before them (e.g. opening line 61's
    // CamFollowSoldier/GatesSoldier guards never bound with the default 40).
    const bool synthetic_cut = synthetic_cut_objects.count(object) != 0;
    if (!dao::world::creature_slot_within_limit(synthetic_cut, static_cast<int>(placed), limit)) {
      continue;
    }
    if (!tag_filter.empty() && object->tag.value_or("").find(tag_filter) == std::string::npos) {
      continue;
    }
    const dao::world::ActorSample* cut_actor =
        cut_requested ? find_cut_actor(object->tag.value_or("")) : nullptr;
    const bool ambient_cut_creature =
        cut_requested && cut_actor == nullptr && synthetic_cut_objects.count(object) == 0 &&
        cut_object_alias.count(lower_text(object->tag.value_or(""))) == 0 &&
        cut_actor_by_tag.count(lower_text(object->tag.value_or(""))) == 0 &&
        cut_actor_by_suffix.count(lower_text(object->tag.value_or(""))) == 0;
    if (cut_requested && cut_actor == nullptr && !ambient_cut_creature) {
      continue;
    }
    const std::array<double, 3> object_position =
        cut_actor != nullptr ? cut_actor->position : object->position;
    const std::array<double, 4> object_orientation =
        cut_actor != nullptr ? cut_actor->orientation : object->orientation;
    const auto template_resolution = manager.resolve(*object->template_resref + ".utc");
    ++placed;
    if (template_resolution.missing()) {
      continue;
    }
    dao::gff3::GFF3File document;
    try {
      document = dao::gff3::parse_gff3(manager.read_resolution(template_resolution),
                                       template_resolution.winner->name);
    } catch (const std::exception&) {
      continue;
    }
    if (!document.root) {
      continue;
    }
    // Creature ambient state: AMBIENT_ANIM_PATTERN selects a pattern row in
    // ambient_anim_patterns.gda; 0 lets the engine pick a standing pattern.
    int ambient_pattern_id = 0;
    if (const auto* var_table = document.root->find("VarTable"); var_table != nullptr) {
      if (const auto* entries =
              std::get_if<std::vector<dao::gff3::StructPtr>>(&var_table->value.storage);
          entries != nullptr) {
        for (const auto& entry : *entries) {
          if (!entry) {
            continue;
          }
          const auto* name_field = entry->find("Name");
          if (name_field == nullptr) {
            continue;
          }
          const auto* name = std::get_if<std::string>(&name_field->value.storage);
          if (name == nullptr) {
            continue;
          }
          std::string variable = *name;
          const auto nul = variable.find('\0');
          if (nul != std::string::npos) {
            variable.resize(nul);
          }
          if (variable != "AMBIENT_ANIM_PATTERN") {
            continue;
          }
          if (const auto* value_field = entry->find("Value"); value_field != nullptr) {
            if (const auto* number = std::get_if<std::int64_t>(&value_field->value.storage)) {
              ambient_pattern_id = static_cast<int>(*number);
            } else if (const auto* real = std::get_if<double>(&value_field->value.storage)) {
              ambient_pattern_id = static_cast<int>(*real);
            } else if (const auto* text = std::get_if<std::string>(&value_field->value.storage)) {
              try {
                ambient_pattern_id = std::stoi(*text);
              } catch (const std::exception&) {
                ambient_pattern_id = 0;
              }
            }
          }
          break;
        }
      }
    }
    // A placed creature's own VarTable overrides the template's ambient
    // settings; bhn100ar_castle_cousland places each NPC with
    // AMBIENT_ANIM_PATTERN (Duncan 19 arms_crossed, father 34 hands behind
    // back, Howe 11 arms_crossed, guards 24/28/29, ...) while the shared
    // .utc templates leave the pattern at 0.
    for (const auto& variable : object->variables) {
      std::string variable_name = variable.name;
      const auto variable_nul = variable_name.find('\0');
      if (variable_nul != std::string::npos) {
        variable_name.resize(variable_nul);
      }
      if (variable_name != "AMBIENT_ANIM_PATTERN") {
        continue;
      }
      if (const auto* number = std::get_if<std::int64_t>(&variable.value.storage)) {
        ambient_pattern_id = static_cast<int>(*number);
      } else if (const auto* real = std::get_if<double>(&variable.value.storage)) {
        ambient_pattern_id = static_cast<int>(*real);
      } else if (const auto* text = std::get_if<std::string>(&variable.value.storage)) {
        try {
          ambient_pattern_id = std::stoi(*text);
        } catch (const std::exception&) {
          ambient_pattern_id = 0;
        }
      }
      break;
    }
    const auto type_id = appearance_type(*document.root);
    const auto* appearance = type_id ? appearances.lookup(*type_id) : nullptr;
    if (appearance == nullptr) {
      continue;
    }
    if (cut_actor != nullptr && !cut_actor_heights.empty()) {
      const auto slot = cut_actor - cut_sample->actors.data();
      if (slot >= 0 && static_cast<std::size_t>(slot) < cut_actor_heights.size()) {
        const bool female = dao::world::gender_code(*document.root) == "hf";
        const double row_height = female ? appearance->height_female : appearance->height_male;
        if (row_height > 0.0) {
          cut_actor_heights[static_cast<std::size_t>(slot)] = row_height;
        }
      }
    }
    std::string object_tag = object->tag.value_or("");
    if (const auto nul = object_tag.find('\0'); nul != std::string::npos) {
      object_tag.resize(nul);
    }
    const bool is_player_actor = lower_text(object_tag) == "player";
    HeadMorph morph;
    if (is_player_actor && state.saved_morph != nullptr && !state.saved_morph->meshes.empty()) {
      morph = *state.saved_morph;
    } else if (is_player_actor && !state.player_morph.empty()) {
      try {
        morph = read_head_morph(manager, state.player_morph);
        if (std::getenv("DAO_TRACE_VIEWER") != nullptr) {
          std::printf("actor binding: PLAYER uses morph %s (%zu meshes)\n",
                      state.player_morph.c_str(), morph.meshes.size());
          std::fflush(stdout);
        }
      } catch (const std::exception&) {
        morph = {};
      }
    } else if (const auto* appearance_data = document.root->find("Appearance Data");
               appearance_data != nullptr) {
      if (const auto* structure =
              std::get_if<dao::gff3::StructPtr>(&appearance_data->value.storage);
          structure != nullptr && *structure) {
        if (const auto* head_morph = (*structure)->find("HeadMorph"); head_morph != nullptr) {
          morph =
              read_head_morph(manager, trim_nul(std::get<std::string>(head_morph->value.storage)));
        }
      }
    }
    if (morph.meshes.empty() && appearance->model.empty()) {
      morph = default_head_morph(manager, *appearance, dao::world::gender_code(*document.root));
    }
    if (is_player_actor && state.morph_overrides != nullptr) {
      apply_head_morph_overrides(manager, *state.morph_overrides, morph);
    }
    if (!morph.meshes.empty()) {
      ++morphs;
    }
    if (hair_tint.empty()) {
      hair_tint = morph.hair_tint;
      skin_tint = morph.skin_tint;
      eye_tint = morph.eye_tint;
    }
    std::vector<std::string> meshes = appearance->mesh_names();
    bool wears_helmet = false;
    if (appearance->model.empty()) {
      const auto body = dao::world::assemble_body(
          document, *appearance, dao::world::gender_code(*document.root), manager, tables);
      meshes.clear();
      for (const auto& part : body) {
        // A ``.mor`` replaces the generic face/eye/lash placeholders.
        if (!morph.meshes.empty() && part.item.rfind("head:", 0) == 0) {
          continue;
        }
        meshes.insert(meshes.end(), part.meshes.begin(), part.meshes.end());
      }
      for (const auto& part : body) {
        if ((part.variation.slot == "hlm" || part.variation.slot == "hlh") &&
            !part.meshes.empty()) {
          wears_helmet = true;
          break;
        }
      }
      ++parts;
    }
    // The ``.mor`` owns the head whether the body came from modular parts or from a
    // single pre-modelled body. ``bhn100cr_duncan`` names ``nm_bdy_duna`` as its body
    // and ``hm_gen_duncan.mor`` as its head; keeping this inside the parts branch left
    // him headless, which is how he was reported.
    if (!morph.meshes.empty()) {
      std::vector<std::string> morph_entries;
      for (const auto& mesh : morph.meshes) {
        // Hair would poke through a helmet/hood that covers the head.
        if (wears_helmet && mesh.find("_har_") != std::string::npos) {
          continue;
        }
        morph_entries.push_back(mesh + ".mmh");
      }
      // Drop any generic face/eye/lash mesh and anything the morph already names,
      // then de-duplicate.
      const auto is_generic_head = [](const std::string& entry) {
        return entry.find("_uhm_") != std::string::npos ||
               entry.find("_uem_") != std::string::npos || entry.find("_ulm_") != std::string::npos;
      };
      meshes.erase(std::remove_if(meshes.begin(), meshes.end(), is_generic_head), meshes.end());
      for (const auto& entry : morph_entries) {
        if (std::find(meshes.begin(), meshes.end(), entry) == meshes.end()) {
          meshes.push_back(entry);
        }
      }
    }
    // Pre-baked creature bodies name their head in ``apr_base`` Head
    // (``HED_DHLa`` -> ``cn_hed_dhla_0.mmh``) instead of a ``.mor``.
    if (morph.meshes.empty()) {
      std::string head_ref = trim_nul(appearance->head);
      if (head_ref.size() > 4 && lower_text(head_ref.substr(0, 4)) == "hed_" &&
          lower_text(head_ref.substr(4, 3)) != "dcp") {
        const std::string head_entry = "cn_hed_" + lower_text(head_ref.substr(4)) + "_0.mmh";
        if (!manager.resolve(head_entry).missing() &&
            std::find(meshes.begin(), meshes.end(), head_entry) == meshes.end()) {
          meshes.push_back(head_entry);
        }
      }
    }
    const auto placement = dao::render::placement_matrix(object_position, object_orientation);
    const auto world = Mat4::multiply(y_up_to_z_up(), placement);
    accumulator.begin_actor();
    bool any = false;
    // In the interactive shell the placed NPCs are live bodies so their
    // skeletons idle instead of being frozen into one static batch.  A
    // cutscene actor is always a live body: its clips are posed at cut time.
    // Ambient area NPCs visible during cut playback (e.g. the praying
    // Chantry crowd) are also live bodies with a deterministic idle clip.
    const bool live_actor = (interactive && anim_name.empty()) || cut_actor != nullptr ||
                            (ambient_cut_creature && anim_name.empty());
    std::unique_ptr<ActorBody> live_body;
    if (live_actor) {
      live_body = std::make_unique<ActorBody>();
      live_body->world = world;
      live_body->home_world = world;
      live_body->source_tag = object->tag.value_or("");
      live_body->look_at = look_at_resources ? &*look_at_resources : nullptr;
      live_body->hair_tint = morph.hair_tint;
      live_body->skin_tint = morph.skin_tint;
      live_body->eye_tint = morph.eye_tint;
      live_body->face_diffuse_override = morph.face_diffuse;
      live_body->face_age_diffuse_override = morph.face_age_diffuse;
      live_body->face_normal_override = morph.face_normal;
      live_body->face_age_normal_override = morph.face_age_normal;
      live_body->face_age_weight = morph.face_age_weight;
      live_body->face_tint_mask_colours = morph.tint_mask_colours;
      live_body->has_face_tint_mask_colours = morph.has_tint_mask_colours;
      live_body->face_brow_stubble_override = morph.face_brow_stubble;
      live_body->face_tattoo_mask_override = morph.tattoo_mask;
      live_body->face_tattoo_weights = morph.tattoo_weights;
      live_body->face_tattoo_colour = morph.tattoo_colour;
      live_body->has_face_tattoo = morph.has_tattoo;
      live_body->facial_hair_weights = morph.facial_hair_weights;
      live_body->facial_hair_colour = morph.facial_hair_colour;
      live_body->has_facial_hair = morph.has_facial_hair;
      // Hidden ARE creatures (e.g. the larder rats placed Active=0) stay
    // invisible until a script SetObjectActive reactivates them; cut actors
    // ignore the area active row.
    live_body->actor_active = cut_actor != nullptr ? true : object->active.value_or(true);
    live_body->geometry.begin_actor();
    }
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "actor " << object->tag.value_or("-") << " meshes:";
      for (const auto& entry : meshes) {
        std::cerr << ' ' << entry;
      }
      std::cerr << '\n';
    }
    // ``mesh_names`` lists every variant (``_0``, ``_2``, ``_3``): they are the
    // same geometry at different detail levels, and drawing all of them at
    // once doubles surfaces (clipping, "two hands"). Keep the first per base.
    {
      std::vector<std::string> unique;
      std::set<std::string> seen;
      for (const auto& entry : meshes) {
        std::string base = entry;
        const auto dot = base.rfind(".mmh");
        if (dot != std::string::npos) {
          base.resize(dot);
        }
        const auto underscore = base.rfind('_');
        if (underscore != std::string::npos) {
          const auto suffix = base.substr(underscore + 1);
          if (!suffix.empty() && std::all_of(suffix.begin(), suffix.end(), [](unsigned char c) {
                return std::isdigit(c) != 0;
              })) {
            base.resize(underscore);
          }
        }
        if (!seen.insert(base).second) {
          continue;
        }
        unique.push_back(entry);
      }
      meshes = std::move(unique);
    }
    // A floor-length robe already covers the boots; drawing them makes the
    // boot poke through the hem. Decide from the actual meshes: if some
    // ``rob``/``cth`` mesh reaches as low as a ``boo`` mesh, drop the boots.
    double lowest_cover = 1e9;
    double lowest_boot = 1e9;
    for (const auto& candidate : meshes) {
      const bool is_boot = candidate.find("_boo_") != std::string::npos;
      const bool is_cover = candidate.find("_rob_") != std::string::npos ||
                            candidate.find("_cth_") != std::string::npos;
      if (!is_boot && !is_cover) {
        continue;
      }
      const auto resolution = manager.resolve(candidate);
      if (resolution.missing()) {
        continue;
      }
      const auto bytes = manager.read_resolution(resolution);
      dao::world::ModelHierarchy hierarchy;
      try {
        hierarchy = dao::world::parse_mmh(bytes, candidate);
      } catch (const std::exception&) {
        // Addin containers carry protected payloads (the ``dao_prc_cp_2`` ones start
        // with a hash, not a GFF signature). One unreadable model must not abort the
        // whole area: skip it and count it.
        ++unreadable_models;
        continue;
      }
      const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
      if (mesh_resolution.missing()) {
        continue;
      }
      const auto mesh_bytes = manager.read_resolution(mesh_resolution);
      dao::world::Mesh mesh;
      try {
        mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
      } catch (const std::exception&) {
        ++unreadable_models;
        continue;
      }
      // Cheap bound: both meshes live in the same rig space, so the stored
      // chunk bounds are directly comparable.
      double low = 1e9;
      for (const auto& chunk : mesh.chunks) {
        if (chunk.bounds.has_value()) {
          const double candidate_low = chunk.bounds->minimum[1];
          low = std::min(low, candidate_low);
        }
      }
      if (is_boot) {
        lowest_boot = std::min(lowest_boot, low);
      } else {
        lowest_cover = std::min(lowest_cover, low);
      }
    }
    if (lowest_cover <= lowest_boot + 0.05) {
      meshes.erase(std::remove_if(meshes.begin(), meshes.end(),
                                  [](const std::string& entry) {
                                    return entry.find("_boo_") != std::string::npos;
                                  }),
                   meshes.end());
    }
    std::unordered_map<std::string, dao::world::RenderModel> morph_target_cache;
    for (const auto& mesh_name : meshes) {
      const auto hierarchy_resolution = manager.resolve(mesh_name);
      if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 3) {
        std::cerr << "  mesh " << mesh_name << " -> "
                  << (hierarchy_resolution.winner ? hierarchy_resolution.winner->name
                                                  : std::string("MISSING"))
                  << '\n';
      }
      if (hierarchy_resolution.missing()) {
        continue;
      }
      const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
      dao::world::ModelHierarchy hierarchy;
      try {
        hierarchy = dao::world::parse_mmh(hierarchy_bytes, mesh_name);
      } catch (const std::exception&) {
        ++unreadable_models;
        continue;
      }
      const std::string mesh_entry = hierarchy.mesh_name.find('.') == std::string::npos
                                         ? hierarchy.mesh_name + ".msh"
                                         : hierarchy.mesh_name;
      const auto mesh_resolution = manager.resolve(mesh_entry);
      if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 3) {
        std::cerr << "    msh " << mesh_entry << " -> "
                  << (mesh_resolution.winner ? mesh_resolution.winner->name
                                             : std::string("MISSING"))
                  << '\n';
      }
      if (mesh_resolution.missing()) {
        continue;
      }
      const auto mesh_bytes = manager.read_resolution(mesh_resolution);
      dao::world::Mesh mesh;
      try {
        mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
      } catch (const std::exception&) {
        ++unreadable_models;
        continue;
      }
      auto model = dao::world::build_render_model(mesh, hierarchy);
      if (is_player_actor && !morph.morph_weights.empty()) {
        apply_head_morph_targets(manager, morph, model, morph_target_cache);
      }
      if (live_body != nullptr && !hierarchy.facial_blueprint.empty() &&
          live_body->facial_blueprint_name.empty()) {
        live_body->facial_blueprint_name = hierarchy.facial_blueprint;
      }

      const dao::world::Animation* active = animation ? &*animation : nullptr;
      double active_time = anim_time;
      std::string active_clip = anim_name;
      if (idle && !animation && object->tag) {
        const auto [clip, phase] = ambient_animations.ambient_for(*object->tag, ambient_pattern_id,
                                                                  appearance->model, &manager);
        auto cached = idle_cache.find(clip);
        if (cached == idle_cache.end()) {
          const auto resolution = manager.resolve(clip);
          if (resolution.missing()) {
            active = nullptr;
          } else {
            cached = idle_cache
                         .emplace(clip, dao::world::parse_ani(
                                            dao::content::read_entry_payload(
                                                manager.root() / resolution.winner->container,
                                                resolution.winner->name),
                                            clip))
                         .first;
            active = &cached->second;
          }
        } else {
          active = &cached->second;
        }
        active_time = phase;
        active_clip = clip;
      }
      if (live_body == nullptr && active != nullptr) {
        auto it = skeletons.find(mesh_name);
        if (it == skeletons.end()) {
          it = skeletons.emplace(mesh_name, dao::world::parse_skeleton(hierarchy_bytes, mesh_name))
                   .first;
        }
        const auto& skeleton = it->second;
        if (skeleton.bone_count > 0) {
          const auto worlds = dao::world::node_world_poses(
              skeleton, dao::world::sample_poses(*active, skeleton, active_time));
          const auto skin = dao::world::read_skin_data(mesh);
          const auto positions = dao::world::deform(model, skin, hierarchy, skeleton, worlds);
          const auto normals = dao::world::deform_normals(model, skin, hierarchy, skeleton, worlds);
          for (std::size_t submesh_index = 0; submesh_index < model.submeshes.size();
               ++submesh_index) {
            if (submesh_index >= positions.size()) {
              break;
            }
            auto& vertices = model.submeshes[submesh_index].vertices;
            const auto& xyz = positions[submesh_index];
            for (std::size_t vertex = 0; vertex < vertices.size() && vertex * 3 + 2 < xyz.size();
                 ++vertex) {
              vertices[vertex].px = xyz[vertex * 3];
              vertices[vertex].py = xyz[vertex * 3 + 1];
              vertices[vertex].pz = xyz[vertex * 3 + 2];
              if (submesh_index < normals.size() &&
                  vertex * 3 + 2 < normals[submesh_index].size()) {
                vertices[vertex].nx = normals[submesh_index][vertex * 3];
                vertices[vertex].ny = normals[submesh_index][vertex * 3 + 1];
                vertices[vertex].nz = normals[submesh_index][vertex * 3 + 2];
              }
            }
          }
        }
      }

      // Carry skin weights and the mapped bone ids per vertex so the same
      // geometry can be posed on the GPU later (bind pose draws unchanged).
      const auto skin = dao::world::read_skin_data(mesh);
      if (std::getenv("DAO_AREA_DEBUG") != nullptr && bound < 1) {
        float lo[3] = {1e9F, 1e9F, 1e9F};
        float hi[3] = {-1e9F, -1e9F, -1e9F};
        for (const auto& submesh : model.submeshes) {
          for (const auto& vertex : submesh.vertices) {
            const float px = world.m[0] * vertex.px + world.m[4] * vertex.py +
                             world.m[8] * vertex.pz + world.m[12];
            const float py = world.m[1] * vertex.px + world.m[5] * vertex.py +
                             world.m[9] * vertex.pz + world.m[13];
            const float pz = world.m[2] * vertex.px + world.m[6] * vertex.py +
                             world.m[10] * vertex.pz + world.m[14];
            lo[0] = std::min(lo[0], px);
            hi[0] = std::max(hi[0], px);
            lo[1] = std::min(lo[1], py);
            hi[1] = std::max(hi[1], py);
            lo[2] = std::min(lo[2], pz);
            hi[2] = std::max(hi[2], pz);
          }
        }
        std::cerr << "  aabb " << mesh_name << " x[" << lo[0] << ',' << hi[0] << "] y[" << lo[1]
                  << ',' << hi[1] << "] z[" << lo[2] << ',' << hi[2] << "]\n";
      }
      Mat4 part_world = world;
      if (const char* lift_env = std::getenv("DAO_HEAD_LIFT")) {
        // Experiment hook: raise the head parts by N metres to see how much of the
        // "no neck" is placement and how much is the garment's collar. Not a fix.
        const bool head_part = mesh_name.find("_hed_") != std::string::npos ||
                               mesh_name.find("_uhm_") != std::string::npos ||
                               mesh_name.find("_uem_") != std::string::npos ||
                               mesh_name.find("_ulm_") != std::string::npos ||
                               mesh_name.find("_har_") != std::string::npos;
        if (head_part) {
          part_world.m[13] += std::strtof(lift_env, nullptr);
        }
      }
      if (live_body != nullptr) {
        // Search every body part, preferring hook 5 (eyes) wherever it is
        // attached over the fallback hooks 6 then 1 on other parts.
        for (const int hook_id : {5, 6, 1}) {
          const int priority = hook_id == 5 ? 0 : (hook_id == 6 ? 1 : 2);
          if (priority >= live_body->eye_hook_priority) {
            continue;
          }
          const auto hook = find_crust_hook(hierarchy_bytes, hook_id);
          if (hook) {
            live_body->has_eye_hook = true;
            live_body->eye_hook_priority = priority;
            live_body->eye_hook_parent = hook->parent_node;
            live_body->eye_hook_parent_index = -1;
            live_body->eye_hook_translation = hook->translation;
            live_body->eye_hook_local_rotation = hook->rotation;
            break;
          }
        }
        try {
          auto it = skeletons.find(mesh_name);
          if (it == skeletons.end()) {
            it =
                skeletons.emplace(mesh_name, dao::world::parse_skeleton(hierarchy_bytes, mesh_name))
                    .first;
          }
          if (live_body->skeleton == nullptr && !it->second.nodes.empty()) {
            live_body->skeleton = &it->second;
          }
        } catch (const std::exception&) {
          // A part without a readable skeleton still draws in bind pose;
          // other parts of the same actor may carry the rig.
        }
        live_body->geometry.append(model, Mat4{}, &skin, &hierarchy);
      } else {
        accumulator.append(model, part_world, &skin, &hierarchy);
      }
      any = true;
    }
    if (live_body != nullptr && any) {
      if (cut_actor != nullptr) {
        live_body->cut_actor_tag = cut_actor->tag;
        live_body->cut_actor_index = static_cast<int>(cut_actor - cut_sample->actors.data());
        live_body->cut_actor_visible = cut_actor->visible;
        // Cut actors with pose == -1 (and gaps between action clips) keep the
        // mapped creature's ambient idle as their base layer; without this
        // body.clip the cut layer mixer had no base animation and fell back
        // to the skeleton bind/T-pose while no ActionPlayAnimation clip was
        // active (phase 47 T-pose in bhn100cs_intro).
        const auto [ambient_clip_name, ambient_phase] =
            ambient_animations.ambient_for(object->tag.value_or(""), ambient_pattern_id,
                                           appearance->model, &manager);
        auto ambient_cached = idle_cache.find(ambient_clip_name);
        if (ambient_cached == idle_cache.end()) {
          const auto resolution = manager.resolve(ambient_clip_name);
          if (!resolution.missing()) {
            try {
              ambient_cached = idle_cache
                                   .emplace(ambient_clip_name,
                                            dao::world::parse_ani(
                                                dao::content::read_entry_payload(
                                                    manager.root() / resolution.winner->container,
                                                    resolution.winner->name),
                                                ambient_clip_name))
                                   .first;
            } catch (const std::exception&) {
              ambient_cached = idle_cache.end();
            }
          }
        }
        if (ambient_cached != idle_cache.end()) {
          live_body->clip = &ambient_cached->second;
          live_body->animation_time = ambient_phase;
          live_body->ambient_base_time = ambient_phase;
        }
        apply_cut_body_layers(*live_body, *cut_actor, cut_time);
        live_body->finalize(manager, actor_materials);
        if (!live_body->facial_blueprint_name.empty() && live_body->skeleton != nullptr) {
          if (const auto* blueprint = face_blueprint_for(live_body->facial_blueprint_name)) {
            bind_face_rig(*live_body, *blueprint);
            if (std::getenv("DAO_CUT_DEBUG") != nullptr) {
              std::fprintf(stderr, "cut face rig %s blueprint=%s bindings=%zu\n",
                           live_body->cut_actor_tag.c_str(),
                           live_body->facial_blueprint_name.c_str(),
                           live_body->face_bindings.size());
            }
          }
        }
        if (cut_scene_data.has_value()) {
          const auto actor_index = static_cast<std::size_t>(cut_actor - cut_sample->actors.data());
          if (actor_index < cut_scene_data->actors.size()) {
            update_cut_face_pose(*live_body, cut_scene_data->actors[actor_index], cut_time);
          }
        }
        live_body->apply_cut_layers();
        std::cout << "cut actor " << object->tag.value_or("-")
                  << " clips=" << live_body->cut_layers.size()
                  << " visible=" << (cut_actor->visible ? 1 : 0)
                  << " pos=" << cut_actor->position[0] << ' ' << cut_actor->position[1] << ' '
                  << cut_actor->position[2] << '\n';
      } else {
        const auto [clip_name, phase] =
            ambient_animations.ambient_for(object->tag.value_or(""), ambient_pattern_id,
                                           appearance->model, &manager);
        auto cached = idle_cache.find(clip_name);
        if (cached == idle_cache.end()) {
          const auto resolution = manager.resolve(clip_name);
          if (!resolution.missing()) {
            try {
              cached =
                  idle_cache
                      .emplace(clip_name, dao::world::parse_ani(
                                              dao::content::read_entry_payload(
                                                  manager.root() / resolution.winner->container,
                                                  resolution.winner->name),
                                              clip_name))
                      .first;
            } catch (const std::exception&) {
              cached = idle_cache.end();
            }
          }
        }
        if (cached != idle_cache.end()) {
          live_body->clip = &cached->second;
          live_body->idle_clip = &cached->second;
          live_body->animation_time = phase;
          live_body->ambient_base_time = phase;
        }
        live_body->finalize(manager, actor_materials);
        live_body->advance_animation(0.0);
      }
      if (!live_body->geometry.actor_bounds.empty()) {
        const auto& box = live_body->geometry.actor_bounds.back();
        const float xs[2] = {box[0], box[3]};
        const float ys[2] = {box[1], box[4]};
        const float zs[2] = {box[2], box[5]};
        for (const float x : xs) {
          for (const float y : ys) {
            for (const float z : zs) {
              const float wx = world.m[0] * x + world.m[4] * y + world.m[8] * z + world.m[12];
              const float wy = world.m[1] * x + world.m[5] * y + world.m[9] * z + world.m[13];
              const float wz = world.m[2] * x + world.m[6] * y + world.m[10] * z + world.m[14];
              accumulator.grow_actor(wx, wy, wz);
              accumulator.minimum[0] = std::min(accumulator.minimum[0], wx);
              accumulator.minimum[1] = std::min(accumulator.minimum[1], wy);
              accumulator.minimum[2] = std::min(accumulator.minimum[2], wz);
              accumulator.maximum[0] = std::max(accumulator.maximum[0], wx);
              accumulator.maximum[1] = std::max(accumulator.maximum[1], wy);
              accumulator.maximum[2] = std::max(accumulator.maximum[2], wz);
            }
          }
        }
      }
      const bool cut_actor_weapons = cut_requested && cut_actor != nullptr &&
                                     cut_scene_data.has_value() && cut_sample.has_value();
      const int cut_actor_slot_for_weapons =
          cut_actor_weapons ? static_cast<int>(cut_actor - cut_sample->actors.data()) : -1;
      const std::string weapon_template =
          cut_actor_weapons ? object->template_resref.value_or("") : std::string();
      animated_actors.push_back(std::move(live_body));
      ActorBody* spawned_owner = animated_actors.back().get();
      if (cut_actor_weapons && !weapon_template.empty()) {
        spawn_cut_weapons(cut_actor_slot_for_weapons, weapon_template);
      } else if (live_actor && interactive && spawned_owner != nullptr) {
        // Gameplay equipment: show the creature's equipped main/offhand items
        // and remember its weapon-set combat animation tree.
        const CombatLoadout loadout =
            resolve_combat_loadout(manager, document, item_defs, appearance);
        spawned_owner->combat_tree = loadout.combat_tree;
        spawned_owner->die_tree = loadout.die_tree;
        spawned_owner->movement_tree = loadout.movement_tree;
        spawned_owner->overlay_tree = loadout.overlay_tree;
        if (appearance != nullptr) {
          if (appearance->height_male > 0.0) {
            spawned_owner->height = appearance->height_male;
          } else if (appearance->height_female > 0.0) {
            spawned_owner->height = appearance->height_female;
          }
          if (appearance->game_walk_speed > 0.0) {
            spawned_owner->walk_speed = appearance->game_walk_speed;
          }
          if (appearance->game_run_speed > 0.0) {
            spawned_owner->run_speed = appearance->game_run_speed;
          }
          if (appearance->anim_walk_speed > 0.0 && appearance->game_walk_speed > 0.0) {
            spawned_owner->walk_animation_rate =
                appearance->game_walk_speed / appearance->anim_walk_speed;
          }
          if (appearance->anim_run_speed > 0.0 && appearance->game_run_speed > 0.0) {
            spawned_owner->run_animation_rate =
                appearance->game_run_speed / appearance->anim_run_speed;
          }
          if (appearance->game_combat_speed > 0.0) {
            spawned_owner->combat_speed = appearance->game_combat_speed;
          }
          if (appearance->radius > 0.0) {
            spawned_owner->personal_space = appearance->radius;
          }
          if (appearance->game_combat_strafe_speed > 0.0) {
            spawned_owner->combat_strafe_speed = appearance->game_combat_strafe_speed;
          }
          if (appearance->anim_combat_speed > 0.0 && appearance->game_combat_speed > 0.0) {
            spawned_owner->combat_run_rate =
                appearance->game_combat_speed / appearance->anim_combat_speed;
          }
          if (appearance->anim_combat_strafe_speed > 0.0 &&
              appearance->game_combat_strafe_speed > 0.0) {
            spawned_owner->combat_walk_rate =
                appearance->game_combat_strafe_speed /
                appearance->anim_combat_strafe_speed;
          }
        }
        spawn_equipped_weapons(manager, tables, actor_materials, loadout, spawned_owner, false,
                               animated_actors);
      }
    }
    if (any) {
      ++bound;
    }
  }
}

}  // namespace dao::viewer
