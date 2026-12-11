// Dump the navigation grid of an ARL so the C++ reader can be compared with the
// Python oracle (``native/tools/compare_nav.py``).
//
// usage: dao-nav-dump <root> <arl path relative to the install root>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <span>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dao/world/nav_grid.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: dao-nav-dump <root> <arl>\n";
    return 2;
  }
  const fs::path path = fs::path(argv[1]) / argv[2];
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    std::cerr << "dao-nav-dump: cannot open " << path << '\n';
    return 1;
  }
  std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
  const auto data = std::as_bytes(std::span(bytes.data(), bytes.size()));

  dao::world::NavGrid grid;
  try {
    grid = dao::world::NavGrid::parse_from_arl(data, argv[2]);
  } catch (const std::exception& error) {
    std::cerr << "dao-nav-dump: " << error.what() << '\n';
    return 1;
  }

  std::printf("nav columns %d rows %d cell %.4f clearance %.4f\n", grid.columns(),
              grid.rows(), grid.cell_size(), grid.clearance());
  std::printf("base %.4f %.4f %.4f normal %.2f %.2f %.2f\n", grid.base_position()[0],
              grid.base_position()[1], grid.base_position()[2], grid.normal()[0],
              grid.normal()[1], grid.normal()[2]);
  std::printf("flags %zu regions %zu first %d %d %d %d\n", grid.flags().size(),
              grid.regions().size(),
              grid.flags().empty() ? 0 : grid.flags()[0],
              grid.flags().size() > 1 ? grid.flags()[1] : 0,
              grid.flags().size() > 2 ? grid.flags()[2] : 0,
              grid.flags().size() > 3 ? grid.flags()[3] : 0);
  std::printf("walkable %zu digest %016llx\n", grid.walkable_count(),
              static_cast<unsigned long long>(grid.digest()));
  return 0;
}
