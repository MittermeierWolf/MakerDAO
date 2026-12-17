#pragma once

#include <vector>

#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/world/actor_collision.hpp"
#include "dao/world/model_collision.hpp"
#include "dao/world/placeable_collision.hpp"

namespace dao::physics {

/// Add every static shape of a ``.opf`` collision scene to ``world`` as static
/// bodies: triangle meshes (mesh-local geometry placed at the instance world
/// pose) and box/capsule/sphere primitives (placed at their world pose).
void add_collision_scene(World& world, const CollisionScene& scene);

/// Add one placed ``.phy`` model collision as static bodies. The meshes are
/// already in world space (identity pose); primitives carry their own world
/// pose. Box dimensions are the game's full extents, so they are halved.
void add_model_collision(World& world, const world::ModelCollision& model);

/// Add one placed creature as a compound body built from the capsules, boxes and
/// spheres of its body-part ``.phy`` files. The actor placement is the body pose
/// and each shape is placed through its bone's bind pose. ``dynamic`` true
/// (the default) makes a pushable dynamic compound body; false makes one static
/// body (an immovable NPC collider). Returns ``World::kInvalid`` when the
/// creature has no usable shape.
World::BodyId add_actor_collision(World& world, const world::ActorCollision& actor,
                                  double density = 1000.0, double friction = 0.5,
                                  double restitution = 0.0, bool dynamic = true);

/// Add one placed prop (an ARE placeable) from the boxes, spheres and capsules
/// of its `.phy`. Static bodies when ``dynamic`` is false (the game's
/// placeables are immovable); otherwise one dynamic compound body at the ARE
/// pose, whose id is returned. Returns ``World::kInvalid`` when nothing was
/// added (or for the static case, where several bodies can be created).
World::BodyId add_placeable_collision(World& world,
                                      const world::PlaceableCollision& placeable,
                                      bool dynamic = false, double density = 1000.0,
                                      double friction = 0.5, double restitution = 0.0);

/// Same as ``add_placeable_collision`` for static placeables, but returns the
/// ids of every body it created so a door can remove its colliders when opened
/// and add them back when closed.
std::vector<World::BodyId> add_placeable_collision_bodies(
    World& world, const world::PlaceableCollision& placeable, bool dynamic = false,
    double density = 1000.0, double friction = 0.5, double restitution = 0.0);

}  // namespace dao::physics
