// Headless movement probe: walk a point across the ARL navigation grid.
//
// This is the movement half of a player character, without a window: it steps a
// position along a direction, accepts a step only when the target cell is
// walkable, and reports the terrain height the grid gives for that cell. The
// point is to validate locomotion against game data before any input or camera
// work exists.
//
// usage: dao-walk <root> --arl <env>.arl --from X Y [--yaw RAD] [--steps N]
//                     [--speed M] [--samples K]

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/nav_grid.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: dao-walk <root> --arl <env>.arl --from X Y [--yaw RAD]"
                 " [--steps N] [--speed M]\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::string arl;
  double x = 0.0;
  double y = 0.0;
  bool has_from = false;
  double yaw = 0.0;
  int steps = 60;
  double speed = 1.6;  // metres per second, a walking pace
  double dt = 0.1;

  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--arl" && index + 1 < argc) {
      arl = argv[++index];
    } else if (argument == "--from" && index + 2 < argc) {
      x = std::stod(argv[++index]);
      y = std::stod(argv[++index]);
      has_from = true;
    } else if (argument == "--yaw" && index + 1 < argc) {
      yaw = std::stod(argv[++index]);
    } else if (argument == "--steps" && index + 1 < argc) {
      steps = std::stoi(argv[++index]);
    } else if (argument == "--speed" && index + 1 < argc) {
      speed = std::stod(argv[++index]);
    } else if (argument == "--dt" && index + 1 < argc) {
      dt = std::stod(argv[++index]);
    } else {
      std::cerr << "dao-walk: unknown argument " << argument << '\n';
      return 2;
    }
  }
  if (arl.empty() || !has_from) {
    std::cerr << "dao-walk: --arl and --from are required\n";
    return 2;
  }

  std::ifstream input(root / arl, std::ios::binary);
  if (!input) {
    std::cerr << "dao-walk: cannot open " << (root / arl) << '\n';
    return 1;
  }
  std::vector<char> bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
  dao::world::NavGrid grid;
  try {
    grid = dao::world::NavGrid::parse_from_arl(
        std::as_bytes(std::span(bytes.data(), bytes.size())), arl);
  } catch (const std::exception& error) {
    std::cerr << "dao-walk: " << error.what() << '\n';
    return 1;
  }

  std::printf("grid %dx%d cell %.2f clearance %.2f walkable %zu\n", grid.columns(), grid.rows(),
              grid.cell_size(), grid.clearance(), grid.walkable_count());

  const double step_x = std::sin(yaw) * speed * dt;
  const double step_y = std::cos(yaw) * speed * dt;
  double blocked = 0.0;
  double travelled = 0.0;
  std::size_t accepted = 0;
  std::size_t refused = 0;

  const auto start = grid.cell_at(x, y);
  if (start.column == 0 && start.row == 0 && !start.walkable()) {
    std::printf("start (%.2f, %.2f) not walkable\n", x, y);
    return 1;
  }

  for (int step = 0; step < steps; ++step) {
    const double next_x = x + step_x;
    const double next_y = y + step_y;
    const auto cell = grid.cell_at(next_x, next_y);
    if (cell.walkable()) {
      travelled += std::hypot(next_x - x, next_y - y);
      x = next_x;
      y = next_y;
      ++accepted;
      if (step % 10 == 0 || step == steps - 1) {
        std::printf("step %3d pos (%.2f, %.2f) cell (%d,%d) flag %d region %d height %d\n",
                    step, x, y, cell.column, cell.row, cell.flag, cell.region, cell.height);
      }
    } else {
      // Slide along one axis when only the diagonal is blocked: a player does not
      // stop dead against a corner.
      const auto along_x = grid.cell_at(x + step_x, y);
      const auto along_y = grid.cell_at(x, y + step_y);
      // A slide only counts when it moves a real fraction of a step: cos(pi/2)
      // leaves ~4e-6, and walking into the *same* cell would read as progress.
      const double min_delta = 1e-3 * speed * dt;
      if (std::abs(step_x) > min_delta && along_x.walkable()) {
        travelled += std::abs(step_x);
        x += step_x;
        ++accepted;
      } else if (std::abs(step_y) > min_delta && along_y.walkable()) {
        travelled += std::abs(step_y);
        y += step_y;
        ++accepted;
      } else {
        ++refused;
        blocked += 1.0;
      }
    }
  }

  std::printf("accepted %zu refused %zu distance %.2f m in %.1f s (speed %.2f m/s)\n", accepted,
              refused, travelled, steps * dt, travelled / (steps * dt));
  std::printf("blocked steps %zu of %d\n", refused, steps);
  return 0;
}
