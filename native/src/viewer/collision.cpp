// collision viewer module implementation.
#include "viewer/collision.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
namespace {
const CollisionSoup* g_collision_soup = nullptr;

}  // namespace
int collision_room_at(double x, double y, double z) {
  return g_collision_soup != nullptr ? g_collision_soup->room_at(x, y, z) : -1;
}

/// Add the environment's static PhysX scene (``<env>.opf``) to the soup.
void append_opf_soup(CollisionSoup& soup, const ResourceManager& manager,
                     const std::string& env) {
  if (env.empty()) {
    return;
  }
  const std::string opf_name = env + ".opf";
  // The `.opf` ships loose beside the environment, not inside a container, so the
  // resource index never lists it. Fall back to the known path before giving up.
  std::vector<std::byte> payload;
  const auto resolution = manager.resolve(opf_name);
  if (!resolution.missing()) {
    payload = manager.read_resolution(resolution);
  } else {
    const auto loose = manager.root() / "packages" / "core" / "env" / opf_name;
    std::error_code ec;
    const auto size = std::filesystem::file_size(loose, ec);
    if (ec || size == 0) {
      if (std::getenv("DAO_COLLISION_DEBUG") != nullptr) {
        std::cerr << "collision: " << opf_name << " missing (index and loose)" << std::endl;
      }
      return;
    }
    payload.resize(size);
    std::ifstream stream(loose, std::ios::binary);
    stream.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(size));
    if (std::getenv("DAO_COLLISION_DEBUG") != nullptr) {
      std::cerr << "collision: " << opf_name << " loose " << size << " bytes" << std::endl;
    }
  }
  dao::physics::TriangleSoup static_soup;
  try {
    const auto scene = dao::physics::parse_collision_scene(payload, opf_name);
    static_soup = dao::physics::build_triangle_soup(scene);
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: cannot read " << opf_name << ": " << error.what()
              << std::endl;
    return;
  }
  if (static_soup.triangles.empty()) {
    return;
  }
  const auto base = static_cast<std::uint32_t>(soup.vertices.size() / 3);
  soup.vertices.insert(soup.vertices.end(), static_soup.vertices.begin(),
                       static_soup.vertices.end());
  for (std::size_t index = 0; index + 2 < static_soup.triangles.size(); index += 3) {
    soup.triangles.push_back(base + static_cast<std::uint32_t>(static_soup.triangles[index]));
    soup.triangles.push_back(
        base + static_cast<std::uint32_t>(static_soup.triangles[index + 1]));
    soup.triangles.push_back(
        base + static_cast<std::uint32_t>(static_soup.triangles[index + 2]));
    soup.triangle_room.push_back(-1);
  }
  ++soup.static_scenes;
  if (std::getenv("DAO_COLLISION_DEBUG") != nullptr) {
    std::cerr << "collision: " << opf_name << " static triangles "
              << static_soup.triangle_count() << std::endl;
  }
}

/// Description of the shell's walking capsule: 1.8 m tall, 0.3 m radius, feet at
/// ``position`` (the same capsule `dao-physics-walk` spawns).
[[nodiscard]] dao::physics::CharacterDesc walk_character_desc(
    const std::array<double, 3>& feet) {
  dao::physics::CharacterDesc desc;
  desc.radius = 0.3;
  desc.height = 1.8;
  desc.position = feet;
  return desc;
}

/// Build the walking body over ``area_env``'s static collision. Falls back to the
/// null backend (a kinematic capsule, nav only) when the environment cannot be
/// loaded, so the shell still runs without physics.
[[nodiscard]] WalkBody build_walk_body(const ResourceManager& manager,
                                       const dao::world::AreaObjects& area,
                                       const std::string& area_env,
                                       const std::array<double, 3>& feet,
                                       const std::set<std::size_t>* skip_placeables) {
  const auto desc = walk_character_desc(feet);
  WalkBody body;
  if (const auto layout_path = find_area_layout(manager.root(), area_env)) {
    try {
      // The environment directory sits beside its `.arl`, named after it.
      const fs::path directory = fs::path(*layout_path).parent_path() / area_env;
      dao::world::AreaCollisionOptions options;
      options.root = manager.root();
      options.index = &manager.index();
      options.include_static = false;
      options.include_models = true;
      const auto collision = dao::world::read_area_collision(directory, options);
      auto world = dao::physics::make_jolt_world();
      if (collision.static_path) {
        const auto scene = dao::physics::read_collision_scene(*collision.static_path);
        dao::physics::add_collision_scene(*world, scene);
      }
      for (const auto& model : collision.models) {
        dao::physics::add_model_collision(*world, model.collision);
      }
      // Several wall / corridor / blockout models ship without a usable `.phy`
      // (or with a `.phy` that only covers part of the visible wall). Build a
      // static mesh collider from their visible geometry as well, so every
      // visible structural surface blocks the capsule. Only the structural
      // families are included so ceilings and tiny decorations do not bloat
      // the physics world.
      {
        std::map<std::string, dao::world::RenderModel> fallback_cache;
        std::size_t fallback_instances = 0;
        for (const auto& instance : collision.models) {
          std::string lowered = instance.model;
          std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
          const bool structural =
              lowered.rfind("blk_", 0) == 0 ||
              (lowered.rfind("fca_", 0) == 0 &&
               (lowered.find("wall") != std::string::npos ||
                lowered.find("arch") != std::string::npos ||
                lowered.find("pillar") != std::string::npos ||
                lowered.find("tower") != std::string::npos));
          if (!structural) {
            continue;
          }
          auto found = fallback_cache.find(lowered);
          if (found == fallback_cache.end()) {
            const auto hierarchy_resolution = manager.resolve(lowered + ".mmh");
            if (hierarchy_resolution.missing()) {
              continue;
            }
            try {
              const auto hierarchy =
                  dao::world::parse_mmh(manager.read_resolution(hierarchy_resolution),
                                        lowered + ".mmh");
              const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
              if (mesh_resolution.missing()) {
                continue;
              }
              const auto mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                                      hierarchy.mesh_name);
              auto fallback_model = dao::world::build_render_model(mesh, hierarchy);
              apply_submesh_node_transforms(fallback_model, hierarchy);
              found = fallback_cache.emplace(lowered, std::move(fallback_model)).first;
            } catch (const std::exception&) {
              continue;
            }
          }
          std::vector<float> vertices;
          std::vector<std::uint32_t> triangles;
          for (const auto& submesh : found->second.submeshes) {
            const auto base = static_cast<std::uint32_t>(vertices.size() / 3);
            for (const auto& vertex : submesh.vertices) {
              vertices.push_back(vertex.px);
              vertices.push_back(vertex.py);
              vertices.push_back(vertex.pz);
            }
            for (const auto index : submesh.indices) {
              triangles.push_back(base + index);
            }
          }
          if (vertices.empty() || triangles.empty()) {
            continue;
          }
          dao::physics::BodyDesc mesh_desc;
          mesh_desc.shape = dao::physics::BodyShape::mesh;
          mesh_desc.dynamic = false;
          mesh_desc.pose = dao::physics::kIdentityPose;
          mesh_desc.vertices =
              dao::physics::transform_points(vertices, instance.collision.pose);
          mesh_desc.triangles = std::move(triangles);
          world->add_body(mesh_desc);
          ++fallback_instances;
        }
        if (std::getenv("DAO_COLLISION_DEBUG") != nullptr && fallback_instances > 0) {
          std::cerr << "collision: " << fallback_instances
                    << " wall fallback mesh(es) from visible geometry\n";
        }
      }
      // The ARE placeables (doors, chests, braziers, walls) carry their own
      // `.phy` colliders, which the room models do not include. In the game
      // they are immovable, so they enter as static bodies.
      const auto table = dao::world::load_placeable_table(manager);
      const auto props = dao::world::read_placeable_collisions(area, manager, table);
      for (const auto& prop : props.placeables) {
        if (skip_placeables != nullptr && skip_placeables->count(prop.object_index) != 0) {
          continue;  // doors are added by attach_door_collisions so they can open
        }
        dao::physics::add_placeable_collision(*world, prop, false);
      }
      // Placed creatures (NPCs) get one static compound collider each from their
      // body-part `.phy` shapes: the environment placeables already stop the
      // walking capsule, but without these it walked through every actor.
      const auto appearance_resolution = manager.resolve("apr_base.gda");
      if (!appearance_resolution.missing()) {
        const auto appearances = AppearanceTable::parse(
            manager.read_resolution(appearance_resolution), "apr_base.gda");
        dao::world::VariationTables variations(manager);
        const auto actors = dao::world::read_actor_collisions(area, manager, appearances,
                                                              variations);
        for (const auto& actor : actors.actors) {
          dao::physics::add_actor_collision(*world, actor, 1000.0, 0.5, 0.0, false);
        }
      }
      body.character = world->add_character(desc);
      body.collisions = true;
      body.world = std::move(world);
      return body;
    } catch (const std::exception& error) {
      std::cerr << "walk: physics unavailable (" << error.what()
                << "), falling back to nav only\n";
    }
  }
  body.world = dao::physics::make_null_world();
  body.character = body.world->add_character(desc);
  return body;
}

/// Add one placed model's static collision meshes to the soup.
void append_phy_soup(CollisionSoup& soup, const ResourceManager& manager,
                     const std::string& model_file, const Pose& world,
                     int room_id, PhySceneCache* cache) {
  std::string stem = model_file;
  const auto slash = stem.find_last_of("/\\");
  if (slash != std::string::npos) {
    stem = stem.substr(slash + 1);
  }
  const auto dot = stem.find_last_of('.');
  if (dot != std::string::npos) {
    stem = stem.substr(0, dot);
  }
  if (stem.empty()) {
    return;
  }
  const std::string phy_name = stem + ".phy";
  const dao::physics::PhyScene* parsed = nullptr;
  std::optional<dao::physics::PhyScene> uncached;
  if (cache != nullptr) {
    auto found = cache->find(stem);
    if (found == cache->end()) {
      const auto resolution = manager.resolve(phy_name);
      if (std::getenv("DAO_COLLISION_DEBUG") != nullptr) {
        std::cerr << "collision: " << phy_name
                  << (resolution.missing() ? " missing" : " found") << std::endl;
      }
      std::optional<dao::physics::PhyScene> loaded;
      if (!resolution.missing()) {
        try {
          loaded = dao::physics::parse_phy(manager.read_resolution(resolution), phy_name);
        } catch (const std::exception&) {
          loaded.reset();
        }
      }
      found = cache->emplace(stem, std::move(loaded)).first;
    }
    if (found->second.has_value()) {
      parsed = &*found->second;
    }
  } else {
    const auto resolution = manager.resolve(phy_name);
    if (std::getenv("DAO_COLLISION_DEBUG") != nullptr) {
      std::cerr << "collision: " << phy_name
                << (resolution.missing() ? " missing" : " found") << std::endl;
    }
    if (!resolution.missing()) {
      try {
        uncached = dao::physics::parse_phy(manager.read_resolution(resolution), phy_name);
        parsed = &*uncached;
      } catch (const std::exception&) {
      }
    }
  }
  if (parsed == nullptr) {
    return;
  }
  const auto& scene = *parsed;
  bool contributed = false;
  for (const auto& shape : scene.shapes) {
    if ((shape.collision_mask & 0x24U) == 0 ||
        (shape.collision_mask & 0x01000000U) != 0) {
      // Actor::TraceGroundHeight raycasts downward with query mask 0x24 and
      // discards hits whose collisionMask high-byte bit 0 is set
      // (GetFlagByte(collisionMask) & 1, i.e. 0x01000000).
      continue;
    }
    const auto shape_orientation = shape.rotation;
    const auto shape_position = shape.position;
    const Pose placed =
        compose_pose(world, pose_from(&shape_position, &shape_orientation, 1.0));
    if (!shape.mesh || shape.mesh->vertices.empty() || shape.mesh->triangles.empty()) {
      if (shape.kind != dao::physics::ShapeKind::box || !shape.dimensions) {
        continue;
      }
      // ``.phy`` box dimensions are half extents; tessellate the 12 faces so
      // room raycasts (``IAreaLayout::RoomAt``) can hit convex room geometry.
      const double hx = std::abs((*shape.dimensions)[0]);
      const double hy = std::abs((*shape.dimensions)[1]);
      const double hz = std::abs((*shape.dimensions)[2]);
      if (!(hx > 0.0) || !(hy > 0.0) || !(hz > 0.0)) {
        continue;
      }
      static constexpr double kCorners[8][3] = {
          {-1, -1, -1}, {1, -1, -1}, {-1, 1, -1}, {1, 1, -1},
          {-1, -1, 1},  {1, -1, 1},  {-1, 1, 1},  {1, 1, 1}};
      static constexpr int kFaces[12][3] = {
          {0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4},
          {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
      const auto base = static_cast<std::uint32_t>(soup.vertices.size() / 3);
      for (const auto& corner : kCorners) {
        const double x = corner[0] * hx;
        const double y = corner[1] * hy;
        const double z = corner[2] * hz;
        const double wx = placed.r[0] * x + placed.r[1] * y + placed.r[2] * z + placed.t[0];
        const double wy = placed.r[3] * x + placed.r[4] * y + placed.r[5] * z + placed.t[1];
        const double wz = placed.r[6] * x + placed.r[7] * y + placed.r[8] * z + placed.t[2];
        soup.vertices.insert(soup.vertices.end(),
                             {static_cast<float>(wx), static_cast<float>(wy),
                              static_cast<float>(wz)});
      }
      for (const auto& face : kFaces) {
        soup.triangles.push_back(base + static_cast<std::uint32_t>(face[0]));
        soup.triangles.push_back(base + static_cast<std::uint32_t>(face[1]));
        soup.triangles.push_back(base + static_cast<std::uint32_t>(face[2]));
        soup.triangle_room.push_back(room_id);
      }
      ++soup.shapes;
      contributed = true;
      continue;
    }
    const auto base = static_cast<std::uint32_t>(soup.vertices.size() / 3);
    const auto& source = shape.mesh->vertices;
    for (std::size_t v = 0; v + 2 < source.size(); v += 3) {
      const double x = source[v];
      const double y = source[v + 1];
      const double z = source[v + 2];
      const double wx = placed.r[0] * x + placed.r[1] * y + placed.r[2] * z + placed.t[0];
      const double wy = placed.r[3] * x + placed.r[4] * y + placed.r[5] * z + placed.t[1];
      const double wz = placed.r[6] * x + placed.r[7] * y + placed.r[8] * z + placed.t[2];
      if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) {
        continue;
      }
      soup.vertices.insert(soup.vertices.end(),
                           {static_cast<float>(wx), static_cast<float>(wy),
                            static_cast<float>(wz)});
    }
    for (std::size_t index = 0; index + 2 < shape.mesh->triangles.size(); index += 3) {
      soup.triangles.push_back(base + shape.mesh->triangles[index]);
      soup.triangles.push_back(base + shape.mesh->triangles[index + 1]);
      soup.triangles.push_back(base + shape.mesh->triangles[index + 2]);
      soup.triangle_room.push_back(room_id);
    }
    ++soup.shapes;
    contributed = true;
  }
  if (contributed) {
    ++soup.models;
  }
}

void set_collision_soup(const CollisionSoup* soup) { g_collision_soup = soup; }

}  // namespace dao::viewer
