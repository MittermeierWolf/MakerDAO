#pragma once
// room viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"

namespace dao::viewer {
/// Containers holding the room layouts of one environment (``<env>_*.rml``).
[[nodiscard]] std::map<std::string, std::vector<std::string>> room_layouts_of(
    const ResourceManager& manager, std::string prefix);

/// Models stacked at the same spot with touching faces (a floor slab above another
/// slab) share an exactly coplanar plane, which flickers. Each repeat at the same
/// footprint is nudged down a millimetre: invisible, and enough to separate them.
[[nodiscard]] double stacked_offset(const dao::world::RoomModel& model);

/// Floor tiles are modelled 8.23 wide but placed on an 8.00 grid, so neighbours
/// overlap at the same height and z-fight. ``--tile-shrink`` scales them back to
/// the grid cell; every other model is left alone.
[[nodiscard]] double tile_shrink_for(const std::string& file, double shrink);

/// Area (Z-up) <- room <- model, with the model's own scale.
///
/// Correct TRS order: ``T(room) * R(room) * T(model) * R(model) * S(model)``.
/// The model's position must NOT be rotated by the model's own orientation
/// (the earlier composition did ``R(model) * T(model)``, which rotated every
/// rotated wall/pillar/prop around the room origin and scrambled the map).
[[nodiscard]] Mat4 room_model_matrix(const dao::world::RoomLayout& room,
                                    const dao::world::RoomModel& model,
                                    double extra_scale = 1.0,
                                    double z_offset = 0.0);

/// The navigation grid lives in a loose ``.arl`` next to the env directory, not
/// in a container, so it is looked up on disk (base game and Addins).
[[nodiscard]] std::optional<std::string> find_area_layout(const fs::path& root,
                                                          const std::string& env);

}  // namespace dao::viewer
