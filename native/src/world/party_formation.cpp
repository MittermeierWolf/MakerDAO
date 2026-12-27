#include "dao/world/party_formation.hpp"

#include <algorithm>
#include <cmath>

namespace dao::world {
namespace {

// PartyFollow::s_walkFormation (DAODecomp 0x007605B0 / 0x00A38A40): x is lateral
// (positive right), y is forward (negative behind the leader).
using RowTable = std::array<std::array<double, 2>, kMaxPartyFormationSlots>;
constexpr RowTable kWalkFormationRows = {{
    {-1.5, -1.0},
    {1.5, -1.0},
    {0.0, -2.5},
    {-1.5, -4.0},
    {1.5, -4.0},
    {-3.0, -2.0},
    {3.0, -2.0},
    {-1.0, -3.0},
    {1.0, -3.0},
    {-3.5, -1.0},
    {3.5, -1.0},
}};

// PartyFollow::s_arrivalFormation.
constexpr RowTable kArrivalFormationRows = {{
    {-1.0, -0.5},
    {1.0, -0.5},
    {0.0, -1.0},
    {-2.0, -1.0},
    {2.0, -1.0},
    {-3.0, -1.0},
    {3.0, -1.0},
    {-1.0, -2.0},
    {1.0, -2.0},
    {-3.0, -2.0},
    {3.0, -2.0},
}};

// PartyFollow::s_formationTight1.
constexpr RowTable kTight1FormationRows = {{
    {-1.38, -0.88},
    {1.38, -0.88},
    {0.0, -2.13},
    {-1.63, -3.25},
    {1.63, -3.25},
    {-3.0, -1.75},
    {3.0, -1.75},
    {-1.0, -2.75},
    {1.0, -2.75},
    {-3.38, -1.25},
    {3.38, -1.25},
}};

// PartyFollow::s_formationTight2.
constexpr RowTable kTight2FormationRows = {{
    {-1.25, -0.75},
    {1.25, -0.75},
    {0.0, -1.75},
    {-1.75, -2.5},
    {1.75, -2.5},
    {-3.0, -1.5},
    {3.0, -1.5},
    {-1.0, -2.5},
    {1.0, -2.5},
    {-3.25, -1.5},
    {3.25, -1.5},
}};

// PartyFollow::s_formationTight3.
constexpr RowTable kTight3FormationRows = {{
    {-1.13, -0.63},
    {1.13, -0.63},
    {0.0, -1.38},
    {-1.88, -1.75},
    {1.88, -1.75},
    {-3.0, -1.25},
    {3.0, -1.25},
    {-1.0, -2.25},
    {1.0, -2.25},
    {-3.13, -1.75},
    {3.13, -1.75},
}};

constexpr const RowTable& formation_rows(PartyFormationTable table) {
  switch (table) {
    case PartyFormationTable::arrival:
      return kArrivalFormationRows;
    case PartyFormationTable::tight1:
      return kTight1FormationRows;
    case PartyFormationTable::tight2:
      return kTight2FormationRows;
    case PartyFormationTable::tight3:
      return kTight3FormationRows;
    case PartyFormationTable::walk:
      break;
  }
  return kWalkFormationRows;
}

double squared_distance_to_segment(const std::array<double, 2>& point,
                                   const std::array<double, 2>& from,
                                   const std::array<double, 2>& to) {
  const double dx = to[0] - from[0];
  const double dy = to[1] - from[1];
  const double length2 = dx * dx + dy * dy;
  if (length2 <= 1e-12) {
    const double px = point[0] - from[0];
    const double py = point[1] - from[1];
    return px * px + py * py;
  }
  const double t =
      std::clamp(((point[0] - from[0]) * dx + (point[1] - from[1]) * dy) / length2, 0.0, 1.0);
  const double cx = from[0] + t * dx;
  const double cy = from[1] + t * dy;
  const double px = point[0] - cx;
  const double py = point[1] - cy;
  return px * px + py * py;
}

}  // namespace

std::optional<std::array<double, 2>> formation_offset(PartyFormationTable table, int slot) {
  if (slot < 0 || slot >= kMaxPartyFormationSlots) {
    return std::nullopt;
  }
  return formation_rows(table)[static_cast<std::size_t>(slot)];
}

std::optional<std::array<double, 2>> walk_formation_offset(int slot) {
  return formation_offset(PartyFormationTable::walk, slot);
}

double walk_formation_length(int slot) {
  if (slot < 0 || slot >= kMaxPartyFormationSlots) {
    return 5.0;  // PartyFollow::GetSlotLength default for an out-of-range slot.
  }
  const auto& row = kWalkFormationRows[static_cast<std::size_t>(slot)];
  return std::hypot(row[0], row[1]);
}

int formation_side_slot(int formation_side, int slot) {
  if (formation_side != 0) {
    return slot;
  }
  if (slot == 0) {
    return 1;
  }
  if (slot == 1) {
    return 0;
  }
  if (slot > 2) {
    return (slot & 1) != 0 ? slot + 1 : slot - 1;
  }
  return slot;
}

std::optional<std::array<double, 2>> formation_slot_position(const std::array<double, 2>& leader,
                                                             double leader_yaw, int slot,
                                                             PartyFormationTable table,
                                                             int formation_side) {
  const int row_slot = formation_side_slot(formation_side, slot);
  if (row_slot < 0 || row_slot >= kMaxPartyFormationSlots) {
    return std::nullopt;
  }
  const auto offset = formation_offset(table, row_slot);
  if (!offset) {
    return std::nullopt;
  }
  const double cosine = std::cos(leader_yaw);
  const double sine = std::sin(leader_yaw);
  return std::array<double, 2>{
      leader[0] + (*offset)[0] * cosine - (*offset)[1] * sine,
      leader[1] + (*offset)[0] * sine + (*offset)[1] * cosine,
  };
}

int follower_formation_slot(int follower_index, int leader_index, int active_count,
                            int non_party_index) {
  if (follower_index < 0) {
    if (non_party_index < 0) {
      return -1;
    }
    return active_count + non_party_index - 1;
  }
  if (follower_index == 0) {
    return leader_index - 1;
  }
  return follower_index - 1;
}

bool obstacle_point_clear(const std::array<double, 2>& point,
                          std::span<const FollowerObstacle> obstacles, double self_radius,
                          double margin) {
  for (const auto& obstacle : obstacles) {
    const double clearance = self_radius + obstacle.radius + margin;
    const double dx = point[0] - obstacle.x;
    const double dy = point[1] - obstacle.y;
    if (dx * dx + dy * dy < clearance * clearance) {
      return false;
    }
  }
  return true;
}

bool obstacle_path_clear(const std::array<double, 2>& from, const std::array<double, 2>& to,
                         std::span<const FollowerObstacle> obstacles, double self_radius,
                         double margin) {
  for (const auto& obstacle : obstacles) {
    const double clearance = self_radius + obstacle.radius + margin;
    const double clearance2 = clearance * clearance;
    const double from_dx = from[0] - obstacle.x;
    const double from_dy = from[1] - obstacle.y;
    const double to_dx = to[0] - obstacle.x;
    const double to_dy = to[1] - obstacle.y;
    const double from_distance2 = from_dx * from_dx + from_dy * from_dy;
    const double to_distance2 = to_dx * to_dx + to_dy * to_dy;
    if (from_distance2 < clearance2) {
      if (to_distance2 > from_distance2) {
        continue;  // Already overlapping: allow only the step that moves away.
      }
      return false;
    }
    const std::array<double, 2> center{obstacle.x, obstacle.y};
    if (squared_distance_to_segment(center, from, to) < clearance2) {
      return false;
    }
  }
  return true;
}

std::optional<std::array<double, 2>> obstacle_avoid_direction(
    const std::array<double, 2>& point, std::span<const FollowerObstacle> obstacles,
    double self_radius, double margin) {
  double sum_x = 0.0;
  double sum_y = 0.0;
  for (const auto& obstacle : obstacles) {
    const double clearance = self_radius + obstacle.radius + margin;
    double dx = point[0] - obstacle.x;
    double dy = point[1] - obstacle.y;
    const double distance = std::hypot(dx, dy);
    if (distance >= clearance) {
      continue;
    }
    double weight = clearance - distance;
    if (distance > 1e-9) {
      dx /= distance;
      dy /= distance;
    } else {
      dx = 1.0;
      dy = 0.0;
      weight = clearance;
    }
    sum_x += dx * weight;
    sum_y += dy * weight;
  }
  const double length = std::hypot(sum_x, sum_y);
  if (length <= 1e-9) {
    return std::nullopt;
  }
  return std::array<double, 2>{sum_x / length, sum_y / length};
}

}  // namespace dao::world
