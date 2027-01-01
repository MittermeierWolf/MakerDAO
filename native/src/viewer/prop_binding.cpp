#include "viewer/prop_binding.hpp"

namespace dao::viewer {

void bind_area_props(PropBindingState& state) {
  const auto& area = state.area;
  auto& manager = state.manager;
  const auto& tag_filter = state.tag_filter;
  auto& limit = state.limit;
  const bool render_props = state.render_props;
  const bool show_markers = state.show_markers;
  const auto& cut_bound_placeables = state.cut_bound_placeables;
  const auto& loaded_save = state.loaded_save;
  auto& accumulator = state.accumulator;
  auto& doors = state.doors;
  auto& interactable_props = state.interactable_props;
  if (render_props) {
    const auto placeables = dao::world::load_placeable_table(manager);
    const auto prop_collisions = dao::world::read_placeable_collisions(area, manager, placeables);
    std::map<std::size_t, dao::world::PlaceableCollision> collision_by_object;
    for (const auto& prop : prop_collisions.placeables) {
      collision_by_object.emplace(prop.object_index, prop);
    }
    std::map<std::string, DoorClipSet> door_clip_cache;
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "placeable table rows " << placeables.models.size() << ' '
                << placeables.animations.size() << '\n';
    }
    std::size_t prop_count = 0;
    std::size_t prop_models = 0;
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::set<std::string> kinds;
      for (const auto& object : area.objects) {
        kinds.insert(object.kind);
      }
      std::size_t with_template = 0;
      for (const auto& object : area.objects) {
        if (object.kind == "placeable" && object.template_resref) {
          ++with_template;
        }
      }
      std::cerr << "placeables with template " << with_template << '\n';
      std::cerr << "kinds:";
      for (const auto& kind : kinds) {
        std::cerr << ' ' << kind;
      }
      std::cerr << '\n';
    }
    std::size_t prop_object_index = 0;
    for (const auto& object : area.objects) {
      const std::size_t current_object_index = prop_object_index++;
      if (object.kind != "placeable" || !object.template_resref) {
        continue;
      }
      if (!tag_filter.empty() && object.tag.value_or("").find(tag_filter) == std::string::npos) {
        continue;
      }
      if (static_cast<int>(prop_count) >= limit) {
        break;
      }
      const auto template_resolution = manager.resolve(*object.template_resref + ".utp");
      if (template_resolution.missing()) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " utp missing\n";
        }
        continue;
      }
      dao::gff3::GFF3File document;
      try {
        document = dao::gff3::parse_gff3(manager.read_resolution(template_resolution),
                                         *object.template_resref + ".utp");
      } catch (const std::exception&) {
        continue;
      }
      if (!document.root) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " no root\n";
        }
        continue;
      }
      const auto* appearance = document.root->find("Appearance");
      if (appearance == nullptr) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " no Appearance\n";
        }
        continue;
      }
      const auto* appearance_id = std::get_if<std::int64_t>(&appearance->value.storage);
      if (appearance_id == nullptr) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " Appearance not int\n";
        }
        continue;
      }
      const bool template_useable = gff3_integer(*document.root, "Useable", 0) != 0;
      const bool template_key_required = gff3_integer(*document.root, "KeyRequired", 0) != 0;
      const int template_pick_lock = static_cast<int>(gff3_integer(*document.root, "PickLock", 0));
      const int initial_state = static_cast<int>(object.initial_state.value_or(0));
      const auto found = placeables.models.find(static_cast<std::uint32_t>(*appearance_id));
      if (found == placeables.models.end()) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " appearance " << *appearance_id
                    << " not in table\n";
        }
        continue;
      }
      ++prop_count;
      std::string mesh_name = found->second;
      std::transform(mesh_name.begin(), mesh_name.end(), mesh_name.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      // ``10008`` already carries the variant suffix (``PLC_rowboat01_0``);
      // only add one when the table row omits it.
      if (mesh_name.back() < '0' || mesh_name.back() > '9') {
        mesh_name += "_0";
      }
      mesh_name += ".mmh";
      const auto hierarchy_resolution = manager.resolve(mesh_name);
      if (hierarchy_resolution.missing()) {
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  prop " << object.tag.value_or("-") << " mesh missing " << mesh_name
                    << '\n';
        }
        continue;
      }
      const auto hierarchy =
          dao::world::parse_mmh(manager.read_resolution(hierarchy_resolution), mesh_name);
      const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
      if (mesh_resolution.missing()) {
        continue;
      }
      const auto mesh =
          dao::world::parse_msh(manager.read_resolution(mesh_resolution), hierarchy.mesh_name);
      if (std::getenv("DAO_DUMP_PROPS") != nullptr) {
        std::cout << "PROP " << object.tag.value_or("-") << ' ' << *appearance_id << ' '
                  << found->second << '\n';
      }
      auto model = dao::world::build_render_model(mesh, hierarchy);
      apply_submesh_node_transforms(model, hierarchy);
      std::size_t prop_vertices = 0;
      bool finite = true;
      for (const auto& submesh : model.submeshes) {
        prop_vertices += submesh.vertices.size();
        for (const auto& vertex : submesh.vertices) {
          if (!std::isfinite(vertex.px) || !std::isfinite(vertex.py) || !std::isfinite(vertex.pz)) {
            finite = false;
            break;
          }
        }
        if (!finite) {
          break;
        }
      }
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "  prop " << object.tag.value_or("-") << ' ' << mesh_name << " verts "
                  << prop_vertices << " finite " << finite << '\n';
      }
      // Index streams must stay inside the vertex range: a corrupt chunk
      // would otherwise reach the renderer as a 32-bit runaway index.
      bool indices_ok = true;
      for (const auto& submesh : model.submeshes) {
        for (const auto index : submesh.indices) {
          if (index >= submesh.vertices.size()) {
            indices_ok = false;
            break;
          }
        }
        if (!indices_ok) {
          break;
        }
      }
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        std::cerr << "  prop " << object.tag.value_or("-") << " indices ok " << indices_ok << '\n';
      }
      if (!finite || prop_vertices == 0 || !indices_ok) {
        continue;
      }
      const auto placement = dao::render::placement_matrix(object.position, object.orientation);
      bool is_door = false;
      std::string door_animation;
      if (const auto animation_it =
              placeables.animations.find(static_cast<std::uint32_t>(*appearance_id));
          animation_it != placeables.animations.end()) {
        std::string lowered = animation_it->second;
        std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lowered.find("door") != std::string::npos) {
          is_door = true;
          door_animation = animation_it->second;
        }
      }
      if (is_door) {
        if (cut_bound_placeables.count(lower_text(object.tag.value_or("")))) {
          // The cut actor drives this placeable's model as an animated
          // rigid body (its own .ani channels); do not draw the ARE door's
          // static closed duplicate over it.
          continue;
        }
        // Door models are pivoted on their left edge in the original engine;
        // applying each sub-mesh's `trsl` node put a double door at 0..4 m
        // already, so this is now only a sub-centimetre snap.
        float min_x = std::numeric_limits<float>::max();
        for (const auto& submesh : model.submeshes) {
          for (const auto& vertex : submesh.vertices) {
            min_x = std::min(min_x, vertex.px);
          }
        }
        const float shift = std::isfinite(min_x) ? -min_x : 0.0F;
        Mat4 local_shift{};
        local_shift.m[12] = shift;
        const Mat4 shifted_placement = Mat4::multiply(placement, local_shift);
        DoorBody door;
        door.object_index = current_object_index;
        door.tag = object.tag.value_or("");
        door.template_resref = *object.template_resref;
        door.mesh_name = mesh_name;
        door.position = {shifted_placement.m[12], shifted_placement.m[13], shifted_placement.m[14]};
        door.orientation = object.orientation;
        door.base = Mat4::multiply(y_up_to_z_up(), shifted_placement);
        door.lighting_room = object.room_id.value_or(-1);
        door.useable = template_useable && initial_state < 3;
        // Door state table (StateCnt_Door): 0 Closed_Unlocked, 1
        // Closed_Locked, 2 Open, 3 Dead, 4 Open_1, 5 Dead_2. The ARE
        // instance carries the real initial state; the UTP only carries
        // defaults such as PickLock/KeyRequired.
        door.locked = initial_state == 1;
        door.open = initial_state == 2 || initial_state == 4;
        if (loaded_save) {
          // Saved placeable state (SavegameAreaPlaceableState, field 16100)
          // uses the same StateCnt_Door enum: 0 Closed_Unlocked, 1
          // Closed_Locked, 2 Open, 3 Dead, 4 Open_1, 5 Dead_2. Match the
          // save placeable by template resref and world position.
          const auto& saved_placeables = loaded_save->area().placeables;
          for (const auto& saved : saved_placeables) {
            if (lower_text(saved.template_resref) != lower_text(*object.template_resref)) {
              continue;
            }
            const double dx = saved.position[0] - object.position[0];
            const double dy = saved.position[1] - object.position[1];
            const double dz = saved.position[2] - object.position[2];
            if (dx * dx + dy * dy + dz * dz > 0.01 * 0.01) {
              continue;
            }
            door.locked = saved.state == 1;
            door.open = saved.state == 2 || saved.state == 4;
            door.useable = saved.usable && saved.state < 3;
            break;
          }
        }
        door.moving = false;
        door.key_required = template_key_required;
        door.pick_lock = template_pick_lock;
        const auto door_bounds = transformed_model_bounds(model, shifted_placement);
        door.bounds_min = door_bounds.minimum;
        door.bounds_max = door_bounds.maximum;
        const float center_x = 0.5F * (door_bounds.minimum[0] + door_bounds.maximum[0]);
        const float center_y = 0.5F * (door_bounds.minimum[1] + door_bounds.maximum[1]);
        const float center_z = 0.5F * (door_bounds.minimum[2] + door_bounds.maximum[2]);
        door.render_center = {center_x, center_z, -center_y};
        if (const auto collision_it = collision_by_object.find(current_object_index);
            collision_it != collision_by_object.end()) {
          door.collision = collision_it->second;
          const double dx = shifted_placement.m[12] - placement.m[12];
          const double dy = shifted_placement.m[13] - placement.m[13];
          const double dz = shifted_placement.m[14] - placement.m[14];
          door.collision.pose[9] += dx;
          door.collision.pose[10] += dy;
          door.collision.pose[11] += dz;
        }
        const auto clip_found = door_clip_cache.find(door_animation);
        if (clip_found == door_clip_cache.end()) {
          door.clips = load_door_clips(manager, door_animation);
          door_clip_cache.emplace(door_animation, door.clips);
        } else {
          door.clips = clip_found->second;
        }
        // Only the submeshes named by the game's door clips are animated
        // leaves; frames or bolts stay rigid. The game's channel names match
        // the sub-mesh node names exactly (``prp_lrgferdbledr`` /
        // ``prp_lrgferdbledr04`` / ``doorlow``).
        std::set<std::string> animated_names;
        const auto* reference_clip = door.clips.open ? &*door.clips.open : nullptr;
        if (reference_clip != nullptr) {
          for (const auto& channel : reference_clip->channels) {
            if (!channel.rotation) {
              continue;
            }
            std::string node = dao::world::channel_node_name(channel.name);
            std::transform(node.begin(), node.end(), node.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            animated_names.insert(node);
          }
        }
        for (const auto& submesh : model.submeshes) {
          std::string lowered_name = submesh.name;
          std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
          const bool animated = animated_names.empty() || animated_names.count(lowered_name) != 0;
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
          static_cast<void>(load_diffuse(manager, submesh.material, leaf.texture, leaf.alpha_test,
                                         leaf.tint_class, leaf.tint_mask));
          if (animated) {
            float hinge_x = 0.0F;
            for (const auto& node : hierarchy.submeshes) {
              if (node.name.size() == submesh.name.size() &&
                  std::equal(node.name.begin(), node.name.end(), submesh.name.begin(),
                             [](unsigned char a, unsigned char b) {
                               return std::tolower(a) == std::tolower(b);
                             })) {
                hinge_x = node.translation[0];
                break;
              }
            }
            leaf.hinge_x = hinge_x;
            leaf.channel = lowered_name;
          }
          door.leaves.push_back(std::move(leaf));
        }
        if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
          std::cerr << "  door " << door.tag << ' ' << mesh_name << " leaves " << door.leaves.size()
                    << " shift " << shift << " open "
                    << (door.clips.open.has_value() ? "yes" : "no") << " close "
                    << (door.clips.close.has_value() ? "yes" : "no") << " len "
                    << (door.clips.open ? door.clips.open->length : 0.0) << '\n';
        }
        doors.push_back(std::move(door));
        ++prop_models;
        continue;
      }
      const auto world = Mat4::multiply(y_up_to_z_up(), placement);
      if (template_useable) {
        InteractableProp prop;
        prop.object_index = current_object_index;
        prop.tag = object.tag.value_or("");
        prop.useable = template_useable;
        prop.locked = initial_state == 1;
        prop.key_required = template_key_required;
        prop.pick_lock = template_pick_lock;
        const auto bounds = transformed_model_bounds(model, placement);
        prop.bounds_min = bounds.minimum;
        prop.bounds_max = bounds.maximum;
        const float center_x = 0.5F * (bounds.minimum[0] + bounds.maximum[0]);
        const float center_y = 0.5F * (bounds.minimum[1] + bounds.maximum[1]);
        const float center_z = 0.5F * (bounds.minimum[2] + bounds.maximum[2]);
        prop.render_center = {center_x, center_z, -center_y};
        prop.base = world;
        for (const auto& submesh : model.submeshes) {
          InteractableProp::Part part;
          part.mesh.vertices.reserve(submesh.vertices.size());
          for (const auto& vertex : submesh.vertices) {
            dao::render::Vertex converted;
            converted.px = vertex.px;
            converted.py = vertex.py;
            converted.pz = vertex.pz;
            part.mesh.vertices.push_back(converted);
          }
          part.mesh.indices = submesh.indices;
          static_cast<void>(load_diffuse(manager, submesh.material, part.texture, part.alpha_test,
                                         part.tint_class, part.tint_mask));
          prop.parts.push_back(std::move(part));
        }
        interactable_props.push_back(std::move(prop));
      }
      accumulator.begin_actor();
      accumulator.append(model, world, nullptr, nullptr, nullptr, nullptr, nullptr,
                         object.room_id.value_or(-1), true);
      if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
        const auto& box = accumulator.actor_bounds.back();
        std::cerr << "  prop box " << mesh_name << " size " << (box[3] - box[0]) << ' '
                  << (box[4] - box[1]) << ' ' << (box[5] - box[2]) << '\n';
      }
      ++prop_models;
    }
    std::cout << "props " << prop_count << " with model " << prop_models << '\n';
  }
  if (show_markers) {
    // Waypoints, sound emitters, triggers and stages carry no model: draw an
    // octahedron per object so the placement is visible and countable.
    struct MarkerStyle {
      const char* kind;
      const char* material;
      dao::render::Color colour;
    };
    static const MarkerStyle kStyles[] = {
        {"waypoint", "marker_waypoint", dao::render::Color{80, 150, 255, 255}},
        {"sound", "marker_sound", dao::render::Color{80, 220, 110, 255}},
        {"trigger", "marker_trigger", dao::render::Color{235, 90, 70, 255}},
        {"stage", "marker_stage", dao::render::Color{240, 215, 70, 255}},
    };
    std::size_t marker_counts[4] = {0, 0, 0, 0};
    for (const auto& object : area.objects) {
      for (std::size_t style_index = 0; style_index < 4; ++style_index) {
        if (object.kind != kStyles[style_index].kind) {
          continue;
        }
        const auto placement = dao::render::placement_matrix(object.position, object.orientation);
        const auto world = Mat4::multiply(y_up_to_z_up(), placement);
        accumulator.append_marker(world, kStyles[style_index].material, kStyles[style_index].colour,
                                  0.60F);
        ++marker_counts[style_index];
        break;
      }
    }
    std::cout << "markers waypoint " << marker_counts[0] << " sound " << marker_counts[1]
              << " trigger " << marker_counts[2] << " stage " << marker_counts[3] << '\n';
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "props appended, batches " << accumulator.batches.size() << '\n';
    }
  }
}

}  // namespace dao::viewer
