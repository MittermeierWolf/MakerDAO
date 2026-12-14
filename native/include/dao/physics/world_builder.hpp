#pragma once

#include "dao/physics/opf_scene.hpp"
#include "dao/physics/world.hpp"
#include "dao/world/model_collision.hpp"

namespace dao::physics {

/// Add every static shape of a ``.opf`` collision scene to ``world`` as static
/// bodies: triangle meshes (mesh-local geometry placed at the instance world
/// pose) and box/capsule/sphere primitives (placed at their world pose).
void add_collision_scene(World& world, const CollisionScene& scene);

/// Add one placed ``.phy`` model collision as static bodies. The meshes are
/// already in world space (identity pose); primitives carry their own world
/// pose. Box dimensions are the game's full extents, so they are halved.
void add_model_collision(World& world, const world::ModelCollision& model);

}  // namespace dao::physics
