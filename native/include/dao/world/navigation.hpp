#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/area_layout.hpp"

namespace dao::world {

/// One homogeneous list block of the ``NAVI`` template, kept as raw
/// little-endian bytes. The Python oracle stores the same values in
/// ``array`` objects; this type keeps the element type and size so callers can
/// decode or compare the payload without materializing a million values.
struct TypedArray {
  std::uint16_t element_type = 0xFFFF;
  std::size_t element_size = 0;
  std::uint32_t count = 0;
  std::vector<std::byte> bytes;

  [[nodiscard]] bool empty() const noexcept { return count == 0; }

  [[nodiscard]] bool is_integer() const noexcept { return element_type <= 7; }
  [[nodiscard]] bool is_number() const noexcept {
    return element_type == 8 || element_type == 9;
  }

  [[nodiscard]] std::optional<std::int64_t> integer_at(std::uint32_t index) const;
  [[nodiscard]] std::optional<double> number_at(std::uint32_t index) const;

  /// ``"min max"`` for a non-empty array, using integers for integer element
  /// types and six decimals for floating point. Matches the Python scan.
  [[nodiscard]] std::optional<std::string> range_text() const;
};

/// Empirically confirmed against the ``.opf`` collision bounds of 116
/// environments: ``height / 16`` matches world-space Z of static collision.
inline constexpr double kHeightScale = 16.0;

/// The navigation grid of one ``ARL`` (``NAVI`` template under ``ARPA``).
struct NavigationGrid {
  std::string source;
  std::optional<std::int64_t> columns;
  std::optional<std::int64_t> rows;
  std::optional<double> cell_size;
  std::optional<double> clearance;
  std::optional<Vector3> base_position;
  std::optional<Vector3> normal;
  std::optional<std::int64_t> abstract_sector_size;
  std::optional<double> link_room_id;

  std::optional<TypedArray> data;
  std::optional<TypedArray> heights;
  std::optional<TypedArray> room_ids;
  std::optional<TypedArray> links;
  std::optional<TypedArray> link_ids;

  std::uint32_t data_count = 0;
  std::uint32_t height_count = 0;
  std::uint32_t room_id_count = 0;
  std::uint32_t link_count = 0;
  std::uint32_t link_id_count = 0;

  [[nodiscard]] std::optional<std::int64_t> cells() const {
    if (!columns || !rows) {
      return std::nullopt;
    }
    return *columns * *rows;
  }
};

class NavigationError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode the ``NAVI`` metadata and, when ``load_grid`` is true, locate the raw
/// per-cell arrays. ``max_cells`` bounds the declared grid size.
[[nodiscard]] NavigationGrid parse_navigation(std::span<const std::byte> data,
                                              std::string source = {},
                                              bool load_grid = true,
                                              std::uint32_t max_cells = 4'000'000);

/// Read one ``.arl`` file from disk, in memory only.
[[nodiscard]] NavigationGrid read_navigation(const std::filesystem::path& path,
                                             bool load_grid = true,
                                             std::uint32_t max_cells = 4'000'000);

}  // namespace dao::world
