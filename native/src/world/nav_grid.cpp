#include "dao/world/nav_grid.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace dao::world {
namespace {

[[nodiscard]] double number_field(const gff4::Struct4& grid, std::uint32_t label,
                                  double fallback) {
  const auto* field = grid.get(label);
  if (field == nullptr) {
    return fallback;
  }
  if (field->value.kind == gff4::ValueKind::integer) {
    return static_cast<double>(field->value.integer);
  }
  if (field->value.kind == gff4::ValueKind::number) {
    return field->value.number;
  }
  return fallback;
}

[[nodiscard]] std::array<double, 3> vector_field(const gff4::Struct4& grid,
                                                 std::uint32_t label,
                                                 std::array<double, 3> fallback) {
  const auto* field = grid.get(label);
  if (field == nullptr || field->value.kind != gff4::ValueKind::numbers ||
      field->value.numbers.size() < 3) {
    return fallback;
  }
  return {field->value.numbers[0], field->value.numbers[1], field->value.numbers[2]};
}

[[nodiscard]] std::vector<int> int_list_field(const gff4::Struct4& grid,
                                              std::uint32_t label) {
  std::vector<int> out;
  const auto* field = grid.get(label);
  if (field == nullptr) {
    return out;
  }
  if (field->value.kind == gff4::ValueKind::list) {
    out.reserve(field->value.list.size());
    for (const auto& entry : field->value.list) {
      if (entry.kind == gff4::ValueKind::integer) {
        out.push_back(static_cast<int>(entry.integer));
      } else if (entry.kind == gff4::ValueKind::number) {
        out.push_back(static_cast<int>(entry.number));
      } else {
        out.push_back(0);
      }
    }
    return out;
  }
  if (field->value.kind == gff4::ValueKind::numbers) {
    out.reserve(field->value.numbers.size());
    for (const auto number : field->value.numbers) {
      out.push_back(static_cast<int>(number));
    }
  }
  return out;
}

void fnv_u32(std::uint64_t& hash, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    hash ^= static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    hash *= 1099511628211ULL;
  }
}

}  // namespace

NavGrid NavGrid::parse(const gff4::Struct4& grid, std::string /*source*/) {
  NavGrid nav;
  nav.columns_ = static_cast<int>(number_field(grid, kNavColumns, 0.0));
  nav.rows_ = static_cast<int>(number_field(grid, kNavRows, 0.0));
  if (nav.columns_ <= 0 || nav.rows_ <= 0) {
    throw NavGridError("navigation grid has no dimensions");
  }
  nav.cell_size_ = number_field(grid, kNavCellSize, 0.5);
  nav.clearance_ = number_field(grid, kNavClearance, 0.0);
  nav.base_position_ = vector_field(grid, kNavBasePosition, {0.0, 0.0, 0.0});
  nav.normal_ = vector_field(grid, kNavNormal, {0.0, 0.0, 1.0});
  nav.flags_ = int_list_field(grid, kNavCellFlags);
  nav.heights_ = int_list_field(grid, kNavCellHeight);
  nav.regions_ = int_list_field(grid, kNavCellRegion);
  nav.links_ = int_list_field(grid, kNavCellLink);

  const auto expected = static_cast<std::size_t>(nav.columns_) * nav.rows_;
  if (nav.flags_.size() != expected) {
    throw NavGridError("navigation grid flags do not match its dimensions");
  }
  return nav;
}

NavGrid NavGrid::make(std::int32_t columns, std::int32_t rows, double cell_size,
                      std::array<double, 3> base_position,
                      std::vector<std::int32_t> flags,
                      std::vector<std::int32_t> regions) {
  NavGrid grid;
  grid.columns_ = columns;
  grid.rows_ = rows;
  grid.cell_size_ = cell_size;
  grid.base_position_ = base_position;
  grid.flags_ = std::move(flags);
  grid.regions_ = std::move(regions);
  return grid;
}

NavGrid NavGrid::parse_from_arl(std::span<const std::byte> data, std::string source) {
  const auto document = gff4::parse_gff4(data, source, 5'000'000);
  if (!document.top_level) {
    throw NavGridError("ARL has no top-level struct");
  }
  const auto* wrapper = document.top_level->get(3020);
  if (wrapper == nullptr || wrapper->value.kind != gff4::ValueKind::struct_value ||
      !wrapper->value.structure) {
    throw NavGridError("ARL has no navigation wrapper (3020)");
  }
  const auto* grid = wrapper->value.structure->get(kAreaGrid);
  if (grid == nullptr || grid->value.kind != gff4::ValueKind::struct_value ||
      !grid->value.structure) {
    throw NavGridError("ARL has no area grid (3110)");
  }
  return parse(*grid->value.structure, std::move(source));
}

std::int64_t NavGrid::index(double x, double y) const noexcept {
  if (cell_size_ <= 0.0) {
    return -1;
  }
  const auto column = static_cast<int>(std::floor((x - base_position_[0]) / cell_size_));
  const auto row = static_cast<int>(std::floor((y - base_position_[1]) / cell_size_));
  if (column < 0 || column >= columns_ || row < 0 || row >= rows_) {
    return -1;
  }
  return static_cast<std::int64_t>(row) * columns_ + column;
}

NavCell NavGrid::cell_at(double x, double y) const {
  const auto flat = index(x, y);
  if (flat < 0) {
    return NavCell{};
  }
  const auto offset = static_cast<std::size_t>(flat);
  NavCell cell;
  cell.column = static_cast<int>(offset % static_cast<std::size_t>(columns_));
  cell.row = static_cast<int>(offset / static_cast<std::size_t>(columns_));
  cell.flag = offset < flags_.size() ? flags_[offset] : 0;
  cell.height = offset < heights_.size() ? heights_[offset] : 0;
  cell.region = offset < regions_.size() ? regions_[offset] : -1;
  cell.link = offset < links_.size() ? links_[offset] : 0;
  return cell;
}

std::array<double, 2> NavGrid::cell_center(int column, int row) const {
  return {base_position_[0] + (static_cast<double>(column) + 0.5) * cell_size_,
          base_position_[1] + (static_cast<double>(row) + 0.5) * cell_size_};
}

bool NavGrid::is_walkable(double x, double y) const {
  return cell_at(x, y).walkable();
}

std::size_t NavGrid::walkable_count() const noexcept {
  if (regions_.empty()) {
    return static_cast<std::size_t>(
        std::count(flags_.begin(), flags_.end(), kNavWalkableFlag));
  }
  return static_cast<std::size_t>(
      std::count_if(regions_.begin(), regions_.end(), [](int region) { return region >= 0; }));
}

std::uint64_t NavGrid::digest() const noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  fnv_u32(hash, static_cast<std::uint32_t>(columns_));
  fnv_u32(hash, static_cast<std::uint32_t>(rows_));
  fnv_u32(hash, static_cast<std::uint32_t>(flags_.size()));
  for (const auto flag : flags_) {
    fnv_u32(hash, static_cast<std::uint32_t>(flag));
  }
  for (const auto region : regions_) {
    fnv_u32(hash, static_cast<std::uint32_t>(region));
  }
  return hash;
}

}  // namespace dao::world
