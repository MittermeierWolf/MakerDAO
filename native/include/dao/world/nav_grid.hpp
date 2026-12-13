#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

#include "dao/gff4/gff4.hpp"

namespace dao::world {

class NavGridError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Field labels of the ARL navigation grid (``3020`` -> ``3110``).
inline constexpr std::uint32_t kAreaGrid = 3110;
inline constexpr std::uint32_t kNavColumns = 3086;
inline constexpr std::uint32_t kNavRows = 3087;
inline constexpr std::uint32_t kNavCellSize = 3088;
inline constexpr std::uint32_t kNavClearance = 3089;
inline constexpr std::uint32_t kNavBasePosition = 3090;
inline constexpr std::uint32_t kNavNormal = 3091;
inline constexpr std::uint32_t kNavCellFlags = 3092;
inline constexpr std::uint32_t kNavCellHeight = 3093;
inline constexpr std::uint32_t kNavCellRegion = 3114;
inline constexpr std::uint32_t kNavCellLink = 3117;

/// ``flag == 1`` marks a walkable cell; measured on ``lak401d`` every such cell
/// also carries a region id, while 23k region cells use flag ``10`` instead.
inline constexpr int kNavWalkableFlag = 1;

struct NavCell {
  int column = 0;
  int row = 0;
  int flag = 0;
  int height = 0;
  int region = -1;
  int link = 0;

  [[nodiscard]] bool walkable() const noexcept {
    return flag == kNavWalkableFlag && region >= 0;
  }
};

/// The area navigation grid of one ARL.
class NavGrid {
 public:
  NavGrid() = default;

  /// Decode the grid struct that lives at ``3020`` -> ``3110``.
  [[nodiscard]] static NavGrid parse(const gff4::Struct4& grid, std::string source = {});
  [[nodiscard]] static NavGrid parse_from_arl(std::span<const std::byte> data,
                                              std::string source = {});

  /// Build a grid from explicit cell arrays. Used by synthetic tests, where a real
  /// ARL would be far more data than the case needs.
  [[nodiscard]] static NavGrid make(std::int32_t columns, std::int32_t rows,
                                    double cell_size, std::array<double, 3> base_position,
                                    std::vector<std::int32_t> flags,
                                    std::vector<std::int32_t> regions);

  [[nodiscard]] int columns() const noexcept { return columns_; }
  [[nodiscard]] int rows() const noexcept { return rows_; }
  [[nodiscard]] double cell_size() const noexcept { return cell_size_; }
  [[nodiscard]] double clearance() const noexcept { return clearance_; }
  [[nodiscard]] const std::array<double, 3>& base_position() const noexcept {
    return base_position_;
  }
  [[nodiscard]] const std::array<double, 3>& normal() const noexcept { return normal_; }

  [[nodiscard]] std::int64_t index(double x, double y) const noexcept;
  [[nodiscard]] NavCell cell_at(double x, double y) const;
  [[nodiscard]] std::array<double, 2> cell_center(int column, int row) const;
  [[nodiscard]] bool is_walkable(double x, double y) const;
  [[nodiscard]] std::size_t walkable_count() const noexcept;

  /// FNV-1a 64 over the dimensions and the per-cell arrays; the Python oracle
  /// computes the same value for cross-validation.
  [[nodiscard]] std::uint64_t digest() const noexcept;

  [[nodiscard]] const std::vector<int>& flags() const noexcept { return flags_; }
  [[nodiscard]] const std::vector<int>& regions() const noexcept { return regions_; }

 private:
  int columns_ = 0;
  int rows_ = 0;
  double cell_size_ = 0.5;
  double clearance_ = 0.0;
  std::array<double, 3> base_position_{0.0, 0.0, 0.0};
  std::array<double, 3> normal_{0.0, 0.0, 1.0};
  std::vector<int> flags_;
  std::vector<int> heights_;
  std::vector<int> regions_;
  std::vector<int> links_;
};

}  // namespace dao::world
