#include "viewer/cut_roles.hpp"

namespace dao::viewer {

void setup_cut_roles(CutRoleSetupState& state) {
  const ResourceManager& manager = state.manager;
  const std::vector<AreaObject>& area_objects = state.area_objects;
  const std::optional<dao::world::PlaybackSample>& cut_sample = state.cut_sample;
  const std::optional<dao::world::CutScene>& cut_scene_data = state.cut_scene_data;
  const std::vector<std::pair<std::string, std::string>>& effective_roles = state.effective_roles;
  const std::vector<std::pair<std::string, std::string>>& active_party = state.active_party;
  const std::string& requested_owner = state.requested_owner;
  const std::vector<std::pair<std::string, std::string>>& cut_roles = state.cut_roles;
  const bool cut_requested = state.cut_requested;
  CutPoseBinder& cut_pose_binder = state.cut_pose_binder;
  MaterialCache& actor_materials = state.actor_materials;
  std::map<std::string, dao::world::Skeleton>& skeletons = state.skeletons;
  std::vector<std::unique_ptr<ActorBody>>& animated_actors = state.animated_actors;
  std::vector<AreaObject>& cut_role_objects = state.cut_role_objects;
  std::set<const AreaObject*>& synthetic_cut_objects = state.synthetic_cut_objects;
  std::vector<const AreaObject*>& creatures = state.creatures;
  std::set<std::string>& preloaded_role_tags = state.preloaded_role_tags;
  std::set<std::size_t>& cut_hidden_slots = state.cut_hidden_slots;
  std::map<std::string, std::size_t>& cut_object_alias = state.cut_object_alias;
  std::vector<DoorBody>& cut_rigid_models = state.cut_rigid_models;
  std::set<std::string>& cut_bound_placeables = state.cut_bound_placeables;
  if (!cut_role_objects.empty()) {
    // Stable addresses: synthetic_cut_objects and creatures hold pointers into
    // this vector through binding.
    const std::size_t extra = cut_sample.has_value() ? cut_sample->actors.size() : 0;
    const std::size_t wanted = cut_role_objects.size() + extra + cut_roles.size();
    if (cut_role_objects.capacity() < wanted) {
      cut_role_objects.reserve(wanted);
    }
  } else {
    const std::size_t extra = cut_sample.has_value() ? cut_sample->actors.size() : 0;
    cut_role_objects.reserve(extra + cut_roles.size());
  }
  if (cut_sample.has_value()) {
    for (std::size_t slot = 0; slot < cut_sample->actors.size(); ++slot) {
      const auto& actor = cut_sample->actors[slot];
      const std::string actor_tag_trim = trim_nul(actor.tag);
      const std::string tag_lower = lower_text(actor_tag_trim);
      const auto colon = actor_tag_trim.find(':');
      const std::string suffix =
          colon == std::string::npos ? std::string() : actor_tag_trim.substr(colon + 1);
      const std::string prefix_lower =
          colon == std::string::npos ? tag_lower : lower_text(actor_tag_trim.substr(0, colon));
      std::string mapping_tag_lower;
      std::string explicit_template;
      std::string creature_resref;
      if (cut_scene_data.has_value() && slot < cut_scene_data->actors.size()) {
        const auto& scene_actor = cut_scene_data->actors[slot];
        mapping_tag_lower = lower_text(trim_nul(scene_actor.mapping_tag));
        explicit_template = trim_nul(scene_actor.template_name);
        creature_resref = trim_nul(scene_actor.creature);
        while (!creature_resref.empty() &&
               (creature_resref.back() == '\0' || creature_resref.back() == ' ')) {
          creature_resref.pop_back();
        }
        if (creature_resref.size() > 4 &&
            lower_text(creature_resref.substr(creature_resref.size() - 4)) == ".utc") {
          creature_resref.resize(creature_resref.size() - 4);
        }
        if (creature_resref == "tools_null") {
          creature_resref.clear();
        }
        if (explicit_template == "tools_null") {
          explicit_template.clear();
        }
        while (!explicit_template.empty() &&
               (explicit_template.back() == '\0' || explicit_template.back() == ' ')) {
          explicit_template.pop_back();
        }
        if (explicit_template.size() > 4 &&
            explicit_template.substr(explicit_template.size() - 4) == ".utc") {
          explicit_template.resize(explicit_template.size() - 4);
        }
        if (explicit_template == "tools_null") {
          explicit_template.clear();
        }
      }
      std::string template_resref;
      bool from_role = false;
      for (const auto& [role, utc] : effective_roles) {
        const std::string key = lower_text(role);
        if (key == tag_lower || key == prefix_lower) {
          template_resref = utc;
          from_role = true;
          break;
        }
      }
      const std::string role_lower = lower_text(template_resref);
      const bool role_is_placeholder = role_lower.rfind("player_placeholder", 0) == 0;
      const bool conditional_hench = mapping_tag_lower.rfind("hench:", 0) == 0 ||
                                     mapping_tag_lower.rfind("henchman ", 0) == 0 ||
                                     tag_lower.rfind("hench:", 0) == 0 ||
                                     tag_lower.rfind("henchman ", 0) == 0;
      // OWNER resolves to the conversation owner, or nearest plain tag to
      // it. Without a conversation/--owner, bind OWNER to the nearest
      // active area creature at the actor's sampled world position.
      const bool owner_mapping = mapping_tag_lower == "owner" || tag_lower == "owner";
      const AreaObject* area_binding = nullptr;
      double binding_distance = 0.0;
      bool owner_explicit = false;
      bool from_party = false;
      std::string hench_resname;
      if (conditional_hench && template_resref.empty()) {
        // Party slots resolve like Conversation::ResolveObjectTag:
        // HENCH:<resname> scans activePartyIds from slot 1 by creature tag;
        // HENCHMAN <n> uses activePartyIds[n].  A placed area creature with
        // that tag is bound directly when the active party has no template.
        const auto starts_with = [](const std::string& text, const char* prefix) {
          return text.rfind(prefix, 0) == 0;
        };
        int henchman_slot = -1;
        if (starts_with(mapping_tag_lower, "hench:")) {
          hench_resname = mapping_tag_lower.substr(6);
        } else if (starts_with(tag_lower, "hench:")) {
          hench_resname = tag_lower.substr(6);
        } else if (starts_with(mapping_tag_lower, "henchman ")) {
          try {
            henchman_slot = std::stoi(mapping_tag_lower.substr(9));
          } catch (const std::exception&) {
            henchman_slot = -1;
          }
        } else if (starts_with(tag_lower, "henchman ")) {
          try {
            henchman_slot = std::stoi(tag_lower.substr(9));
          } catch (const std::exception&) {
            henchman_slot = -1;
          }
        }
        if (!hench_resname.empty()) {
          for (std::size_t member = 1; member < active_party.size(); ++member) {
            if (active_party[member].first == hench_resname ||
                lower_text(active_party[member].second) == hench_resname) {
              template_resref = active_party[member].second;
              from_party = true;
              break;
            }
          }
        } else if (henchman_slot > 0 &&
                   static_cast<std::size_t>(henchman_slot) < active_party.size()) {
          template_resref = active_party[static_cast<std::size_t>(henchman_slot)].second;
          from_party = true;
        }
        if (template_resref.empty() && !hench_resname.empty()) {
          for (const auto& candidate : area_objects) {
            if (candidate.kind != "creature" || !candidate.template_resref ||
                lower_text(candidate.tag.value_or("")) != hench_resname) {
              continue;
            }
            area_binding = &candidate;
            break;
          }
        }
        if (from_party) {
          std::cout << "cut party " << actor_tag_trim << " -> template=" << template_resref << '\n';
        }
        if (template_resref.empty() && area_binding == nullptr) {
          // No active party member and no placed creature for this slot.
          cut_hidden_slots.insert(slot);
          std::cout << "cut hide " << actor_tag_trim
                    << " (party companion; no active party supplied)\n";
          continue;
        }
      }
      if (owner_mapping) {
        if (!requested_owner.empty()) {
          owner_explicit = true;
          const std::string owner_lower = lower_text(requested_owner);
          for (const auto& candidate : area_objects) {
            if (candidate.kind != "creature" || !candidate.template_resref) {
              continue;
            }
            if (lower_text(candidate.tag.value_or("")) != owner_lower) {
              continue;
            }
            area_binding = &candidate;
            const double dx = actor.position[0] - candidate.position[0];
            const double dy = actor.position[1] - candidate.position[1];
            const double dz = actor.position[2] - candidate.position[2];
            binding_distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            break;
          }
          if (area_binding == nullptr && template_resref.empty()) {
            const auto owner_res = manager.resolve(requested_owner + ".utc");
            if (!owner_res.missing() &&
                !(owner_res.winner->version && *owner_res.winner->version == "V2.2")) {
              template_resref = requested_owner;
            } else {
              std::cerr << "dao-area-view: --owner " << requested_owner
                        << " matches no area creature tag or readable .utc; OWNER hidden\n";
              cut_hidden_slots.insert(slot);
              continue;
            }
          }
        } else {
          double best = 1.0e30;
          for (const auto& candidate : area_objects) {
            if (candidate.kind != "creature" || !candidate.template_resref) {
              continue;
            }
            if (candidate.active.has_value() && !*candidate.active) {
              continue;
            }
            const double dx = actor.position[0] - candidate.position[0];
            const double dy = actor.position[1] - candidate.position[1];
            const double dz = actor.position[2] - candidate.position[2];
            const double square = dx * dx + dy * dy + dz * dz;
            if (square < best) {
              best = square;
              area_binding = &candidate;
              binding_distance = std::sqrt(square);
            }
          }
          if (area_binding != nullptr && binding_distance > 8.0) {
            area_binding = nullptr;
          }
        }
      } else if (!mapping_tag_lower.empty() && mapping_tag_lower != "player" &&
                 mapping_tag_lower.rfind("hench", 0) != 0) {
        double best = 1.0e30;
        for (const auto& candidate : area_objects) {
          if (candidate.kind != "creature" || !candidate.template_resref) {
            continue;
          }
          if (candidate.active.has_value() && !*candidate.active) {
            continue;
          }
          if (lower_text(candidate.tag.value_or("")) != mapping_tag_lower) {
            continue;
          }
          const double dx = actor.position[0] - candidate.position[0];
          const double dy = actor.position[1] - candidate.position[1];
          const double dz = actor.position[2] - candidate.position[2];
          const double square = dx * dx + dy * dy + dz * dz;
          if (square < best) {
            best = square;
            area_binding = &candidate;
            binding_distance = std::sqrt(square);
          }
        }
      }
      if (area_binding != nullptr && (role_lower.empty() || role_is_placeholder)) {
        const std::string object_tag = lower_text(area_binding->tag.value_or(""));
        if (!object_tag.empty()) {
          cut_object_alias[object_tag] = slot;
          std::cout << "cut map " << actor_tag_trim << " -> " << *area_binding->tag << " ("
                    << (owner_mapping ? (owner_explicit ? "explicit owner" : "nearest owner")
                                      : "mapping tag")
                    << " " << binding_distance << " m)\n";
          continue;
        }
      }
      if (template_resref.empty()) {
        // The cut actor itself may name a creature template directly, or
        // carry a ``<role>:<template>`` tag (HENCH:gen00fl_dog, ...).
        bool model_spawned = false;
        if (!explicit_template.empty() && !manager.resolve(explicit_template + ".utc").missing()) {
          template_resref = explicit_template;
        } else if (!conditional_hench && !explicit_template.empty()) {
          // Actor::Bind modelResRef path: a non-empty CutsceneActorModelResRef
          // creates a standalone model node (VFX, props, doors) rather than a
          // creature. Render its bind/animated model as a cut actor body.
          const auto hierarchy_resolution = manager.resolve(explicit_template + ".mmh");
          if (!hierarchy_resolution.missing()) {
            try {
              const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
              auto hierarchy = dao::world::parse_mmh(hierarchy_bytes, explicit_template + ".mmh");
              const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
              if (!mesh_resolution.missing()) {
                const auto mesh_bytes = manager.read_resolution(mesh_resolution);
                auto mesh = dao::world::parse_msh(mesh_bytes, hierarchy.mesh_name);
                auto model = dao::world::build_render_model(mesh, hierarchy);
                apply_submesh_node_transforms(model, hierarchy);
                bool rigid_animated = false;
                if (hierarchy.bone_count == 0 && cut_scene_data.has_value() &&
                    slot < cut_scene_data->actors.size()) {
                  const auto& cut_actor_scene = cut_scene_data->actors[slot];
                  for (const auto& cut_track : cut_actor_scene.tracks) {
                    if (cut_track.type_id != 4 || cut_track.clip.empty() || rigid_animated) {
                      continue;
                    }
                    const auto* anim = cut_pose_binder.resolve_cut_clip_anim(cut_track.clip);
                    if (anim == nullptr) {
                      continue;
                    }
                    for (const auto& channel : anim->channels) {
                      if (!channel.rotation) {
                        continue;
                      }
                      const std::string node =
                          lower_text(dao::world::channel_node_name(channel.name));
                      for (const auto& submesh : hierarchy.submeshes) {
                        if (lower_text(submesh.name) == node) {
                          rigid_animated = true;
                          break;
                        }
                      }
                      if (rigid_animated) {
                        break;
                      }
                    }
                  }
                }
                if (rigid_animated) {
                  DoorBody cutdoor;
                  cutdoor.tag = actor_tag_trim;
                  cutdoor.mesh_name = explicit_template;
                  cutdoor.cut_animated = true;
                  cutdoor.cut_actor_slot = static_cast<int>(slot);
                  bool has_area_placeable = false;
                  for (const auto& area_object : area_objects) {
                    if (area_object.kind == "placeable" &&
                        lower_text(area_object.tag.value_or("")) == lower_text(actor_tag_trim)) {
                      has_area_placeable = true;
                      break;
                    }
                  }
                  if (has_area_placeable) {
                    cut_bound_placeables.insert(lower_text(actor_tag_trim));
                  }
                  for (const auto& submesh : model.submeshes) {
                    DoorBody::Leaf leaf;
                    leaf.mesh.vertices.reserve(submesh.vertices.size());
                    for (const auto& vertex : submesh.vertices) {
                      dao::render::Vertex converted;
                      converted.px = vertex.px;
                      converted.py = vertex.py;
                      converted.pz = vertex.pz;
                      converted.nx = vertex.nx;
                      converted.ny = vertex.ny;
                      converted.nz = vertex.nz;
                      converted.u = vertex.u;
                      converted.v = vertex.v;
                      leaf.mesh.vertices.push_back(converted);
                    }
                    leaf.mesh.indices = submesh.indices;
                    leaf.cast_shadow = submesh.cast_runtime_shadow;
                    leaf.receive_shadow = submesh.receive_runtime_shadow;
                    static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture,
                                                   leaf.alpha_test, leaf.tint_class,
                                                   leaf.tint_mask));
                    const std::string lowered_name = lower_text(submesh.name);
                    float hinge_x = 0.0F;
                    for (const auto& node : hierarchy.submeshes) {
                      if (lower_text(node.name) == lowered_name) {
                        hinge_x = node.translation[0];
                        break;
                      }
                    }
                    leaf.hinge_x = hinge_x;
                    leaf.channel = lowered_name;
                    cutdoor.leaves.push_back(std::move(leaf));
                  }
                  if (!cutdoor.leaves.empty()) {
                    std::cout << "cut animated model " << actor_tag_trim
                              << " template=" << explicit_template
                              << " leaves=" << cutdoor.leaves.size()
                              << " area_placeable=" << (has_area_placeable ? 1 : 0) << '\n';
                    cut_rigid_models.push_back(std::move(cutdoor));
                    model_spawned = true;
                  }
                }
                if (!model_spawned) {
                  auto body = std::make_unique<ActorBody>();
                  const auto skin = dao::world::read_skin_data(mesh);
                  body->geometry.begin_actor();
                  body->geometry.append(model, Mat4{}, &skin, &hierarchy);
                  try {
                    auto skeleton =
                        dao::world::parse_skeleton(hierarchy_bytes, hierarchy.mesh_name);
                    if (!skeleton.nodes.empty()) {
                      const auto [it, inserted] =
                          skeletons.emplace(lower_text(explicit_template), std::move(skeleton));
                      body->skeleton = &it->second;
                    }
                  } catch (const std::exception&) {
                  }
                  body->cut_actor_index = static_cast<int>(slot);
                  body->cut_actor_tag = actor_tag_trim;
                  body->cut_static_model = true;
                  body->finalize(manager, actor_materials);
                  if (body->active) {
                    animated_actors.push_back(std::move(body));
                    std::cout << "cut model " << actor_tag_trim << " template=" << explicit_template
                              << '\n';
                    model_spawned = true;
                  }
                }
              }
            } catch (const std::exception&) {
            }
          }
        }
        if (!model_spawned && template_resref.empty() && !creature_resref.empty() &&
            !conditional_hench && !manager.resolve(creature_resref + ".utc").missing()) {
          // Actor::Bind: when no mapped/role template is bound, a non-empty
          // CutsceneActorCreatureResRef is assembled from its .utc via
          // CAppearance::LoadFromCreatureTemplate.
          template_resref = creature_resref;
        } else if (!model_spawned && template_resref.empty() && !conditional_hench &&
                   !suffix.empty() && !manager.resolve(suffix + ".utc").missing()) {
          template_resref = suffix;
        } else if (!model_spawned && template_resref.empty() && !conditional_hench &&
                   !manager.resolve(actor_tag_trim + ".utc").missing()) {
          template_resref = actor_tag_trim;
        }
        if (model_spawned) {
          continue;
        }
      }
      if (template_resref.empty()) {
        continue;
      }
      if (template_resref.size() > 4 &&
          template_resref.substr(template_resref.size() - 4) == ".utc") {
        template_resref.resize(template_resref.size() - 4);
      }
      // Skip when the area already places a creature with this tag/suffix.
      bool already_placed = false;
      for (const auto& object : area_objects) {
        if (object.kind != "creature") {
          continue;
        }
        const std::string object_tag = lower_text(object.tag.value_or(""));
        if (object_tag == tag_lower ||
            (colon != std::string::npos && object_tag == lower_text(actor.tag.substr(colon + 1)))) {
          already_placed = true;
          break;
        }
      }
      if (already_placed) {
        continue;
      }
      AreaObject synthetic;
      synthetic.kind = "creature";
      synthetic.template_resref = template_resref;
      synthetic.tag = actor.tag;
      synthetic.position = actor.position;
      synthetic.orientation = actor.orientation;
      cut_role_objects.push_back(std::move(synthetic));
      synthetic_cut_objects.insert(&cut_role_objects.back());
      creatures.push_back(&cut_role_objects.back());
      std::cout << (from_role ? "cut role " : "cut auto ") << actor.tag
                << " template=" << template_resref << '\n';
    }
  }
  if (!cut_requested) {
    for (const auto& role : cut_roles) {
      std::string role_tag = role.first;
      std::string utc = role.second;
      while (!role_tag.empty() && (role_tag.back() == ' ' || role_tag.back() == '\0')) {
        role_tag.pop_back();
      }
      while (!utc.empty() && (utc.back() == ' ' || utc.back() == '\0')) {
        utc.pop_back();
      }
      if (role_tag.empty() || utc.empty() || lower_text(role_tag) == "player") {
        continue;
      }
      if (utc.size() > 4 && lower_text(utc.substr(utc.size() - 4)) == ".utc") {
        utc.resize(utc.size() - 4);
      }
      bool already_placed = false;
      for (const auto& object : area_objects) {
        if (object.kind == "creature" &&
            lower_text(object.tag.value_or("")) == lower_text(role_tag)) {
          already_placed = true;
          break;
        }
      }
      if (already_placed) {
        continue;
      }
      AreaObject synthetic;
      synthetic.kind = "creature";
      synthetic.template_resref = utc;
      synthetic.tag = role_tag;
      synthetic.position = {0.0, 0.0, 0.0};
      synthetic.orientation = {0.0, 0.0, 0.0, 1.0};
      cut_role_objects.push_back(std::move(synthetic));
      synthetic_cut_objects.insert(&cut_role_objects.back());
      preloaded_role_tags.insert(lower_text(role_tag));
      creatures.push_back(&cut_role_objects.back());
      std::cout << "cut role preload " << role_tag << " template=" << utc << '\n';
    }
  }
}

}  // namespace dao::viewer
