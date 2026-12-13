#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "dao/world/nav_grid.hpp"
#include "dao/world/nav_path.hpp"

namespace {

#define CHECK(condition)                                                              \
  do {                                                                                \
    if (!(condition)) {                                                               \
      std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,           \
                   #condition);                                                       \
      return 1;                                                                       \
    }                                                                                 \
  } while (false)

/// A grid whose cells are all walkable except those in ``blocked``.
dao::world::NavGrid make_grid(int columns, int rows,
                              const std::vector<std::pair<int, int>>& blocked) {
  std::vector<std::int32_t> flags;
  std::vector<std::int32_t> regions;
  flags.reserve(static_cast<std::size_t>(columns) * rows);
  regions.reserve(static_cast<std::size_t>(columns) * rows);
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < columns; ++column) {
      bool is_blocked = false;
      for (const auto& cell : blocked) {
        if (cell.first == column && cell.second == row) {
          is_blocked = true;
          break;
        }
      }
      flags.push_back(is_blocked ? 0 : 1);
      regions.push_back(is_blocked ? -1 : 1);
    }
  }
  return dao::world::NavGrid::make(columns, rows, 1.0, {0.0, 0.0, 0.0}, std::move(flags),
                                   std::move(regions));
}

std::string digest_hex(const dao::world::NavPath& path) {
  char buffer[17];
  std::snprintf(buffer, sizeof(buffer), "%016llx",
                static_cast<unsigned long long>(dao::world::path_digest(path)));
  return buffer;
}

}  // namespace

int main() {
  using dao::world::find_path;

  // The four cases below mirror tests/test_nav_path.py exactly: same grids, same
  // queries, same golden cost and digest. If the two implementations drift, one of
  // the two suites fails.
  {
    const auto grid = make_grid(5, 5, {});
    const auto path = find_path(grid, 0.5, 0.5, 4.5, 4.5);
    CHECK(path.has_value());
    CHECK(path->steps() == 4);
    CHECK(path->cost == 4 * dao::world::kNavDiagonalCost);
    CHECK((path->cells.front() == std::pair<int, int>{0, 0}));
    CHECK((path->cells.back() == std::pair<int, int>{4, 4}));
    CHECK(digest_hex(*path) == "3ec7b5cbec5a687e");
  }

  {
    std::vector<std::pair<int, int>> blocked;
    for (int row = 0; row < 3; ++row) {
      blocked.emplace_back(1, row);
    }
    const auto grid = make_grid(4, 4, blocked);
    const auto path = find_path(grid, 0.5, 0.5, 2.5, 0.5);
    CHECK(path.has_value());
    CHECK(path->cost == 8 * dao::world::kNavStraightCost);
    for (const auto& cell : path->cells) {
      for (const auto& wall : blocked) {
        CHECK(cell != wall);
      }
    }
    CHECK(digest_hex(*path) == "ef02bba37673068b");
  }

  {
    std::vector<std::pair<int, int>> blocked;
    for (int column = 0; column < 5; ++column) {
      blocked.emplace_back(column, 1);
    }
    const auto grid = make_grid(5, 3, blocked);
    CHECK(!find_path(grid, 0.5, 0.5, 2.5, 2.5).has_value());
  }

  {
    const auto grid = make_grid(3, 3, {{1, 1}});
    bool threw = false;
    try {
      (void)find_path(grid, -5.0, 0.5, 1.5, 1.5);
    } catch (const dao::world::NavGridError&) {
      threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
      (void)find_path(grid, 0.5, 0.5, 1.5, 1.5);
    } catch (const dao::world::NavGridError&) {
      threw = true;
    }
    CHECK(threw);
  }

  {
    // No corner cutting: the diagonal around (2,1) is refused, so the route goes
    // through (1,2).
    const auto grid = make_grid(3, 3, {{2, 1}});
    const auto path = find_path(grid, 1.5, 1.5, 2.5, 2.5);
    CHECK(path.has_value());
    CHECK(path->cost == 2 * dao::world::kNavStraightCost);
    CHECK(path->cells.size() == 3);
    CHECK((path->cells[1] == std::pair<int, int>{1, 2}));
    CHECK(digest_hex(*path) == "fb6f1fc6bd05f058");
  }

  std::puts("nav path ok");
  return 0;
}
