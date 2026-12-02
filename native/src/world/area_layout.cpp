#include "dao/world/area_layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace dao::world {
namespace {

[[nodiscard]] const gff4::Value4* field_value(const gff4::Struct4& structure,
                                              std::uint32_t label) {
  const auto* field = structure.get(label);
  if (field == nullptr || field->value.kind == gff4::ValueKind::none) {
    return nullptr;
  }
  return &field->value;
}

[[nodiscard]] std::string text_of(const gff4::Value4* value) {
  if (value == nullptr || value->kind != gff4::ValueKind::text) {
    return {};
  }
  std::string result = value->text;
  while (!result.empty() && result.back() == '\0') {
    result.pop_back();
  }
  return result;
}

[[nodiscard]] std::optional<std::int64_t> integer_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind == gff4::ValueKind::integer) {
    return value->integer;
  }
  if (value->kind == gff4::ValueKind::number) {
    return static_cast<std::int64_t>(value->number);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<double> number_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind == gff4::ValueKind::number) {
    return value->number;
  }
  if (value->kind == gff4::ValueKind::integer) {
    return static_cast<double>(value->integer);
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<Vector3> vector_of(const gff4::Value4* value) {
  if (value == nullptr || value->kind != gff4::ValueKind::numbers ||
      value->numbers.size() < 3) {
    return std::nullopt;
  }
  return Vector3{value->numbers[0], value->numbers[1], value->numbers[2]};
}

[[nodiscard]] RoomInfo read_room(const gff4::Struct4& structure) {
  RoomInfo room;
  room.room_id = integer_of(field_value(structure, kRoomId));
  room.file = text_of(field_value(structure, kRoomFile));
  room.lower_left = vector_of(field_value(structure, kRoomLowerLeft));
  room.upper_right = vector_of(field_value(structure, kRoomUpperRight));
  return room;
}

[[nodiscard]] std::optional<NavigationInfo> read_navigation(const gff4::Struct4& wrapper) {
  const auto* grid_value = field_value(wrapper, kArpaAreaGrid);
  if (grid_value == nullptr || grid_value->kind != gff4::ValueKind::struct_value ||
      !grid_value->structure) {
    return std::nullopt;
  }
  const auto& grid = *grid_value->structure;
  NavigationInfo navigation;
  navigation.columns = integer_of(field_value(grid, kNavColumns));
  navigation.rows = integer_of(field_value(grid, kNavRows));
  navigation.cell_size = number_of(field_value(grid, kNavCellSize));
  navigation.clearance = number_of(field_value(grid, kNavClearance));
  navigation.base_position = vector_of(field_value(grid, kNavBasePosition));
  navigation.normal = vector_of(field_value(grid, kNavNormal));
  navigation.abstract_sector_size = integer_of(field_value(grid, kNavAbstractSectorSize));
  navigation.link_room_id = number_of(field_value(grid, kNavLinkRoomId));
  const auto* physics = field_value(grid, kNavStaticPhysics);
  navigation.has_static_physics =
      physics != nullptr && physics->kind == gff4::ValueKind::struct_value &&
      physics->structure != nullptr;
  navigation.bulk_lists_skipped = true;
  return navigation;
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw AreaLayoutError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto size = stream.tellg();
  if (size < 0) {
    throw AreaLayoutError("cannot size " + path.string());
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw AreaLayoutError("cannot read " + path.string());
    }
  }
  return data;
}

}  // namespace

gff4::LabelSet area_metadata_labels() {
  return {
      kAreaId,
      kAreaName,
      kAreaRoomList,
      kAreaPathfindExport,
      kAreaCenter,
      kAreaSkydomeModel,
      kAreaGlobalWind,
      kAreaChunkIsChunk,
      kAreaChunkRows,
      kAreaChunkColumns,
      kAreaChunkWidth,
      kAreaChunkHeight,
      kAreaLayoutName,
      kAreaStartPointName,
      kAreaCutoffHeight,
      kAreaCutoffEnabled,
      kAreaMinimapLowerLeft,
      kAreaMinimapUpperRight,
      kAreaSunlightCanBeOccluded,
      kAreaSunlightColorChar,
      kAreaSunlightDirection,
      kAreaSunlightColor,
      kAreaTreeColorLevelTint,
      kAreaLightSubsetTotal,
  };
}

gff4::LabelSet navi_bulk_labels() {
  return {
      kNavGridData,
      kNavGridHeight,
      kNavAbstractSectors,
      kNavAbstractMemory,
      kNavRoomId,
      kNavLink,
      kNavLinkId,
      kSphyData,
  };
}

AreaLayout parse_area_layout(std::span<const std::byte> data, std::string source) {
  gff4::GFF4File document;
  const auto include = area_metadata_labels();
  const auto skip = navi_bulk_labels();
  try {
    document = gff4::parse_gff4_selected(data, &include, skip, source);
  } catch (const gff4::GFF4Error& error) {
    throw AreaLayoutError(std::string("not a readable GFF V4 area layout: ") + error.what());
  }
  if (document.header.file_type != "ARL ") {
    throw AreaLayoutError("not an ARL file: '" + document.header.file_type + "'");
  }
  if (!document.top_level) {
    throw AreaLayoutError("ARL payload has no top-level struct");
  }

  const auto& top = *document.top_level;
  AreaLayout layout;
  layout.source = std::move(source);
  layout.area_id = integer_of(field_value(top, kAreaId));
  layout.area_name = text_of(field_value(top, kAreaName));
  layout.layout_name = text_of(field_value(top, kAreaLayoutName));
  layout.start_point_name = text_of(field_value(top, kAreaStartPointName));
  layout.skydome_model = text_of(field_value(top, kAreaSkydomeModel));
  layout.global_wind = text_of(field_value(top, kAreaGlobalWind));
  layout.center = vector_of(field_value(top, kAreaCenter));
  layout.minimap_lower_left = vector_of(field_value(top, kAreaMinimapLowerLeft));
  layout.minimap_upper_right = vector_of(field_value(top, kAreaMinimapUpperRight));
  layout.cutoff_height = integer_of(field_value(top, kAreaCutoffHeight));
  layout.light_subset_entries = integer_of(field_value(top, kAreaLightSubsetTotal));

  if (const auto cutoff = integer_of(field_value(top, kAreaCutoffEnabled))) {
    layout.cutoff_enabled = *cutoff != 0;
  }

  if (const auto* rooms = field_value(top, kAreaRoomList);
      rooms != nullptr && rooms->kind == gff4::ValueKind::list) {
    layout.rooms.reserve(rooms->list.size());
    for (const auto& item : rooms->list) {
      if (item.kind == gff4::ValueKind::struct_value && item.structure) {
        layout.rooms.push_back(read_room(*item.structure));
      }
    }
  }

  if (const auto* pathfind = field_value(top, kAreaPathfindExport);
      pathfind != nullptr && pathfind->kind == gff4::ValueKind::struct_value &&
      pathfind->structure) {
    layout.navigation = read_navigation(*pathfind->structure);
  }

  if (const auto chunk_flag = integer_of(field_value(top, kAreaChunkIsChunk))) {
    ChunkInfo chunk;
    chunk.is_chunk = *chunk_flag != 0;
    chunk.rows = integer_of(field_value(top, kAreaChunkRows));
    chunk.columns = integer_of(field_value(top, kAreaChunkColumns));
    chunk.width = number_of(field_value(top, kAreaChunkWidth));
    chunk.height = number_of(field_value(top, kAreaChunkHeight));
    layout.chunk = chunk;
  }

  return layout;
}

AreaLayout read_area_layout(const std::filesystem::path& path) {
  const auto data = read_file_bytes(path);
  return parse_area_layout(data, path.string());
}

}  // namespace dao::world
