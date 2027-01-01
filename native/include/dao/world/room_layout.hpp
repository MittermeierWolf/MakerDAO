#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::world {

/// One entry of ``EnvModelLightmapAtlasList``: maps a sub-mesh suffix (for
/// example ``_5e``) to a rectangle inside a baked lightmap atlas.
struct RoomLightmapAtlas {
  std::string suffix;
  std::string atlas;
  std::array<float, 4> rectangle{0.0F, 0.0F, 1.0F, 1.0F};
};

/// One model placement inside a room layout (GFF4 ``RML V4.0``, ``MDL``).
struct RoomModel {
  std::optional<std::int64_t> model_id;
  std::string name;
  std::string file;
  std::optional<double> scale;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  std::optional<std::array<double, 3>> bounds_center;
  std::optional<double> bounds_radius;
  std::string instance_id;
  std::string default_animation;
  std::string blend_tree;
  /// Per-model flag (``3109``); ``2`` is used by FX, snow props and hangings.
  std::optional<std::int64_t> flag;
  /// Baked lightmap atlas rectangles (``3326``), keyed by sub-mesh suffix.
  std::vector<RoomLightmapAtlas> lightmaps;
};

/// Fog metadata of a room. Values are optional because the template may omit
/// them.
struct FogInfo {
  std::optional<bool> enabled;
  std::optional<std::array<double, 3>> color;
  std::optional<double> min_distance;
  std::optional<double> max_distance;
  std::optional<double> max_intensity;
};

/// A room layout read from an environment container, never extracted to disk.
struct RoomLayout {
  std::string container;
  std::string entry;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  /// ``3055``: ``EnvRoomDynShadowEnabled``.
  std::optional<bool> dyn_shadow_enabled;
  /// ``3054``: ``EnvRoomDynShadowDirection`` (area Z-up direction, implicit w=0).
  std::optional<std::array<double, 3>> dyn_shadow_direction;
  /// ``3107``: ``DynamicShadowVectorGame`` (xyz + w; w == 1 means the
  /// direction points from the player to the xyz focus point).
  std::optional<std::array<double, 4>> dyn_shadow_dynamic_vector;
  std::vector<RoomModel> models;
  FogInfo fog;
  std::string scatter_prototype;
  std::string scatter_msi_data;
};

class RoomLayoutError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// List the ``.rml`` entries of an environment container in table order.
[[nodiscard]] std::vector<std::string> list_room_layouts(
    const std::filesystem::path& container);

/// Decode one in-memory ``RML V4.0`` payload.
[[nodiscard]] RoomLayout parse_room_layout(std::span<const std::byte> data,
                                           std::string entry = {});

/// Read one room layout from a RIM/ERF container in memory.
[[nodiscard]] RoomLayout read_room_layout(const std::filesystem::path& container,
                                          std::string_view entry);

}  // namespace dao::world
