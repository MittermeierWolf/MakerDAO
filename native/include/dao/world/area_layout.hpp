#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "dao/gff4/gff4.hpp"

namespace dao::world {

// AREA template fields.
inline constexpr std::uint32_t kAreaId = 3011;
inline constexpr std::uint32_t kAreaName = 3012;
inline constexpr std::uint32_t kAreaRoomList = 3016;
inline constexpr std::uint32_t kAreaPathfindExport = 3020;
inline constexpr std::uint32_t kAreaCenter = 3024;
inline constexpr std::uint32_t kAreaSkydomeModel = 3025;
inline constexpr std::uint32_t kAreaFrameBufEffectList = 3026;
inline constexpr std::uint32_t kAreaGlobalWind = 3027;
inline constexpr std::uint32_t kAreaLocalWindList = 3028;
inline constexpr std::uint32_t kAreaChunkIsChunk = 3122;
inline constexpr std::uint32_t kAreaChunkRows = 3123;
inline constexpr std::uint32_t kAreaChunkColumns = 3124;
inline constexpr std::uint32_t kAreaChunkWidth = 3125;
inline constexpr std::uint32_t kAreaChunkHeight = 3126;
inline constexpr std::uint32_t kAreaLayoutName = 3127;
inline constexpr std::uint32_t kAreaStartPointName = 3128;
inline constexpr std::uint32_t kAreaCutoffHeight = 3129;
inline constexpr std::uint32_t kAreaCutoffEnabled = 3134;
inline constexpr std::uint32_t kAreaMinimapLowerLeft = 3138;
inline constexpr std::uint32_t kAreaMinimapUpperRight = 3139;
inline constexpr std::uint32_t kAreaSunlightCanBeOccluded = 3148;
inline constexpr std::uint32_t kAreaSunlightColorChar = 3149;
inline constexpr std::uint32_t kAreaSunlightDirection = 3150;
inline constexpr std::uint32_t kAreaSunlightColor = 3152;
inline constexpr std::uint32_t kAreaTreeControllerList = 3355;
inline constexpr std::uint32_t kAreaTreeColorLevelTint = 3377;
inline constexpr std::uint32_t kAreaLightSubsetList = 3800;
inline constexpr std::uint32_t kAreaLightSubsetTotal = 3802;
inline constexpr std::uint32_t kAreaAtmosphere = 22500;
inline constexpr std::uint32_t kAreaClouds = 22600;

// ROOM template fields.
inline constexpr std::uint32_t kRoomId = 3031;
inline constexpr std::uint32_t kRoomFile = 3033;
inline constexpr std::uint32_t kRoomLowerLeft = 3140;
inline constexpr std::uint32_t kRoomUpperRight = 3141;

// ARPA template fields: the pathfind export wraps the actual NAVI struct.
inline constexpr std::uint32_t kArpaAreaGrid = 3110;

// NAVI template fields.
inline constexpr std::uint32_t kNavColumns = 3086;
inline constexpr std::uint32_t kNavRows = 3087;
inline constexpr std::uint32_t kNavCellSize = 3088;
inline constexpr std::uint32_t kNavClearance = 3089;
inline constexpr std::uint32_t kNavBasePosition = 3090;
inline constexpr std::uint32_t kNavNormal = 3091;
inline constexpr std::uint32_t kNavGridData = 3092;
inline constexpr std::uint32_t kNavGridHeight = 3093;
inline constexpr std::uint32_t kNavAbstractSectorSize = 3094;
inline constexpr std::uint32_t kNavAbstractSectors = 3095;
inline constexpr std::uint32_t kNavAbstractMemory = 3096;
inline constexpr std::uint32_t kNavRoomId = 3114;
inline constexpr std::uint32_t kNavLink = 3117;
inline constexpr std::uint32_t kNavLinkId = 3118;
inline constexpr std::uint32_t kNavLinkRoomId = 3120;
inline constexpr std::uint32_t kNavStaticPhysics = 3744;

// SPHY template fields.
inline constexpr std::uint32_t kSphyData = 3745;

/// Top-level AREA labels read for the metadata pass. Bulk navigation lists are
/// skipped so a layout can be inspected without decoding the grid.
[[nodiscard]] gff4::LabelSet area_metadata_labels();

/// Navigation lists that grow with the grid, skipped by the metadata pass.
[[nodiscard]] gff4::LabelSet navi_bulk_labels();

using Vector3 = std::array<double, 3>;

/// One room declaration inside the AREA room list.
struct RoomInfo {
  std::optional<std::int64_t> room_id;
  std::string file;
  std::optional<Vector3> lower_left;
  std::optional<Vector3> upper_right;
};

/// Scalar description of the navigation grid. The per-cell arrays are read by
/// ``navigation.hpp``.
struct NavigationInfo {
  std::optional<std::int64_t> columns;
  std::optional<std::int64_t> rows;
  std::optional<double> cell_size;
  std::optional<double> clearance;
  std::optional<Vector3> base_position;
  std::optional<Vector3> normal;
  std::optional<std::int64_t> abstract_sector_size;
  std::optional<double> link_room_id;
  bool has_static_physics = false;
  bool bulk_lists_skipped = true;
};

/// Chunk metadata of an environment. ``is_chunk`` is present whenever the
/// AREA template carries the chunk flag.
struct ChunkInfo {
  bool is_chunk = false;
  std::optional<std::int64_t> rows;
  std::optional<std::int64_t> columns;
  std::optional<double> width;
  std::optional<double> height;
};

/// Metadata of one ``ARL V4.0`` payload (``packages/core/env/<env>.arl``).
struct AreaLayout {
  std::string source;
  std::optional<std::int64_t> area_id;
  std::string area_name;
  std::string layout_name;
  std::string start_point_name;
  std::string skydome_model;
  std::string global_wind;
  std::optional<Vector3> center;
  std::optional<Vector3> minimap_lower_left;
  std::optional<Vector3> minimap_upper_right;
  std::optional<std::int64_t> cutoff_height;
  std::optional<bool> cutoff_enabled;
  std::vector<RoomInfo> rooms;
  std::optional<NavigationInfo> navigation;
  std::optional<ChunkInfo> chunk;
  std::optional<std::int64_t> light_subset_entries;
};

class AreaLayoutError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode the metadata of an in-memory ``ARL V4.0`` payload without reading the
/// navigation grid lists.
[[nodiscard]] AreaLayout parse_area_layout(std::span<const std::byte> data,
                                           std::string source = {});

/// Read one ``.arl`` file from disk, in memory only.
[[nodiscard]] AreaLayout read_area_layout(const std::filesystem::path& path);

}  // namespace dao::world
