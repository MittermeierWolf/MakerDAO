#include "dao/world/navigation.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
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

[[nodiscard]] std::uint64_t load_unsigned(const std::byte* data, std::size_t width) {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < width; ++index) {
    value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(data[index]))
             << (8 * index);
  }
  return value;
}

[[nodiscard]] std::int64_t sign_extend(std::uint64_t value, std::size_t width) {
  if (width >= 8) {
    return static_cast<std::int64_t>(value);
  }
  const auto bits = static_cast<unsigned>(width * 8);
  const auto sign = std::uint64_t{1} << (bits - 1);
  if ((value & sign) != 0) {
    value |= ~((std::uint64_t{1} << bits) - 1);
  }
  return static_cast<std::int64_t>(value);
}

[[nodiscard]] bool supported_array_type(std::uint16_t element_type) {
  return element_type <= 9;
}

[[nodiscard]] std::optional<TypedArray> read_array(std::span<const std::byte> data,
                                                   const std::optional<gff4::RawList>& raw) {
  if (!raw || !supported_array_type(raw->element_type)) {
    return std::nullopt;
  }
  const auto length = static_cast<std::size_t>(raw->count) * raw->element_size;
  if (raw->offset > data.size() || length > data.size() - raw->offset) {
    throw NavigationError("navigation list data exceeds the payload size");
  }
  TypedArray array;
  array.element_type = raw->element_type;
  array.element_size = raw->element_size;
  array.count = raw->count;
  array.bytes.assign(data.begin() + static_cast<std::ptrdiff_t>(raw->offset),
                     data.begin() + static_cast<std::ptrdiff_t>(raw->offset + length));
  return array;
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw NavigationError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto size = stream.tellg();
  if (size < 0) {
    throw NavigationError("cannot size " + path.string());
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> data(static_cast<std::size_t>(size));
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()),
                static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw NavigationError("cannot read " + path.string());
    }
  }
  return data;
}

}  // namespace

std::optional<std::int64_t> TypedArray::integer_at(std::uint32_t index) const {
  if (index >= count || !is_integer() || element_size == 0 ||
      element_size > 8) {
    return std::nullopt;
  }
  const auto offset = static_cast<std::size_t>(index) * element_size;
  if (offset + element_size > bytes.size()) {
    return std::nullopt;
  }
  const auto value = load_unsigned(bytes.data() + offset, element_size);
  switch (element_type) {
    case 0:
    case 2:
    case 4:
      return static_cast<std::int64_t>(value);
    case 1:
    case 3:
    case 5:
    case 7:
      return sign_extend(value, element_size);
    case 6:
      return static_cast<std::int64_t>(value);
    default:
      return std::nullopt;
  }
}

std::optional<double> TypedArray::number_at(std::uint32_t index) const {
  if (index >= count || !is_number() || element_size == 0 ||
      element_size > 8) {
    return std::nullopt;
  }
  const auto offset = static_cast<std::size_t>(index) * element_size;
  if (offset + element_size > bytes.size()) {
    return std::nullopt;
  }
  const auto value = load_unsigned(bytes.data() + offset, element_size);
  if (element_type == 8 && element_size == 4) {
    return static_cast<double>(std::bit_cast<float>(static_cast<std::uint32_t>(value)));
  }
  if (element_type == 9 && element_size == 8) {
    return std::bit_cast<double>(value);
  }
  return std::nullopt;
}

std::optional<std::string> TypedArray::range_text() const {
  if (count == 0) {
    return std::nullopt;
  }
  std::ostringstream text;
  if (is_integer()) {
    if (element_type == 6 && element_size == 8) {
      std::uint64_t minimum = load_unsigned(bytes.data(), element_size);
      std::uint64_t maximum = minimum;
      for (std::uint32_t index = 1; index < count; ++index) {
        const auto value =
            load_unsigned(bytes.data() + static_cast<std::size_t>(index) * element_size,
                          element_size);
        minimum = std::min(minimum, value);
        maximum = std::max(maximum, value);
      }
      text << minimum << ' ' << maximum;
      return text.str();
    }
    const auto first = integer_at(0);
    if (!first) {
      return std::nullopt;
    }
    std::int64_t minimum = *first;
    std::int64_t maximum = *first;
    for (std::uint32_t index = 1; index < count; ++index) {
      const auto value = integer_at(index);
      if (!value) {
        return std::nullopt;
      }
      minimum = std::min(minimum, *value);
      maximum = std::max(maximum, *value);
    }
    text << minimum << ' ' << maximum;
    return text.str();
  }
  if (is_number()) {
    const auto first = number_at(0);
    if (!first) {
      return std::nullopt;
    }
    double minimum = *first;
    double maximum = *first;
    for (std::uint32_t index = 1; index < count; ++index) {
      const auto value = number_at(index);
      if (!value) {
        return std::nullopt;
      }
      minimum = std::min(minimum, *value);
      maximum = std::max(maximum, *value);
    }
    text << std::fixed << std::setprecision(6) << minimum << ' ' << maximum;
    return text.str();
  }
  return std::nullopt;
}

NavigationGrid parse_navigation(std::span<const std::byte> data, std::string source,
                                bool load_grid, std::uint32_t max_cells) {
  gff4::GFF4File document;
  const gff4::LabelSet include = {kAreaPathfindExport};
  const auto skip = navi_bulk_labels();
  try {
    document = gff4::parse_gff4_selected(data, &include, skip, source);
  } catch (const gff4::GFF4Error& error) {
    throw NavigationError(std::string("not a readable ARL payload: ") + error.what());
  }
  if (document.header.file_type != "ARL ") {
    throw NavigationError("not an ARL file: '" + document.header.file_type + "'");
  }
  if (!document.top_level) {
    throw NavigationError("ARL payload has no top-level struct");
  }

  const auto* pathfind_value = field_value(*document.top_level, kAreaPathfindExport);
  if (pathfind_value == nullptr || pathfind_value->kind != gff4::ValueKind::struct_value ||
      !pathfind_value->structure) {
    throw NavigationError("ARL has no pathfind export");
  }
  const auto* grid_value = field_value(*pathfind_value->structure, kArpaAreaGrid);
  if (grid_value == nullptr || grid_value->kind != gff4::ValueKind::struct_value ||
      !grid_value->structure) {
    throw NavigationError("pathfind export has no navigation grid");
  }
  const auto& navi = *grid_value->structure;

  NavigationGrid grid;
  grid.source = std::move(source);
  grid.columns = integer_of(field_value(navi, kNavColumns));
  grid.rows = integer_of(field_value(navi, kNavRows));
  if (const auto cells = grid.cells(); cells && *cells > static_cast<std::int64_t>(max_cells)) {
    throw NavigationError("grid with " + std::to_string(*cells) +
                          " cells exceeds the caller limit");
  }
  grid.cell_size = number_of(field_value(navi, kNavCellSize));
  grid.clearance = number_of(field_value(navi, kNavClearance));
  grid.base_position = vector_of(field_value(navi, kNavBasePosition));
  grid.normal = vector_of(field_value(navi, kNavNormal));
  grid.abstract_sector_size = integer_of(field_value(navi, kNavAbstractSectorSize));
  grid.link_room_id = number_of(field_value(navi, kNavLinkRoomId));

  const auto raw_data = load_grid ? gff4::locate_list(data, document, navi, kNavGridData)
                                  : std::nullopt;
  const auto raw_heights =
      load_grid ? gff4::locate_list(data, document, navi, kNavGridHeight) : std::nullopt;
  const auto raw_rooms =
      load_grid ? gff4::locate_list(data, document, navi, kNavRoomId) : std::nullopt;
  const auto raw_links =
      load_grid ? gff4::locate_list(data, document, navi, kNavLink) : std::nullopt;
  const auto raw_link_ids =
      load_grid ? gff4::locate_list(data, document, navi, kNavLinkId) : std::nullopt;

  grid.data = read_array(data, raw_data);
  grid.heights = read_array(data, raw_heights);
  grid.room_ids = read_array(data, raw_rooms);
  grid.links = read_array(data, raw_links);
  grid.link_ids = read_array(data, raw_link_ids);

  grid.data_count = raw_data ? raw_data->count : 0;
  grid.height_count = raw_heights ? raw_heights->count : 0;
  grid.room_id_count = raw_rooms ? raw_rooms->count : 0;
  grid.link_count = raw_links ? raw_links->count : 0;
  grid.link_id_count = raw_link_ids ? raw_link_ids->count : 0;
  return grid;
}

NavigationGrid read_navigation(const std::filesystem::path& path, bool load_grid,
                               std::uint32_t max_cells) {
  const auto data = read_file_bytes(path);
  return parse_navigation(data, path.string(), load_grid, max_cells);
}

}  // namespace dao::world
