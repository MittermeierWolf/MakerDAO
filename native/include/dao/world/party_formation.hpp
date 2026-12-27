#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace dao::world {

/// Number of rows in the engine's party-follow formation tables.
inline constexpr int kMaxPartyFormationSlots = 11;
inline constexpr double kFollowerCapsuleRadius = 0.3;

/// PartyFollow's selectable formation tables (`s_walkFormation`,
/// `s_arrivalFormation`, `s_formationTight{1,2,3}`).
enum class PartyFormationTable : std::uint8_t {
  walk = 0,
  arrival = 1,
  tight1 = 2,
  tight2 = 3,
  tight3 = 4,
};

/// Another actor capsule that a follower must keep clear of (hero or companion).
struct FollowerObstacle {
  double x = 0.0;
  double y = 0.0;
  double radius = kFollowerCapsuleRadius;
};

/// Local offset (x = right/lateral, y = forward) of one formation row.
[[nodiscard]] std::optional<std::array<double, 2>> formation_offset(PartyFormationTable table,
                                                                    int slot);

/// Local offset of one walk-formation row (kept as the default table accessor).
[[nodiscard]] std::optional<std::array<double, 2>> walk_formation_offset(int slot);

/// Euclidean offset length used by the engine's follow-slot threshold.
[[nodiscard]] double walk_formation_length(int slot);

/// PartyFollow::SlotLocation's `formationSide` row remap: side 0 swaps rows
/// 0/1 and swaps adjacent odd/even rows above 2; side 1 keeps the row.
[[nodiscard]] int formation_side_slot(int formation_side, int slot);

/// World position of a formation slot around a leader facing `leader_yaw`.
[[nodiscard]] std::optional<std::array<double, 2>> formation_slot_position(
    const std::array<double, 2>& leader, double leader_yaw, int slot,
    PartyFormationTable table = PartyFormationTable::walk, int formation_side = 1);

/// `CCParty::GetFollowerSlot`: map active-party/non-party positions to a
/// formation row. `follower_index` and `leader_index` are active-party indices;
/// `non_party_index` is used only when `follower_index < 0`.
[[nodiscard]] int follower_formation_slot(int follower_index, int leader_index, int active_count,
                                          int non_party_index = -1);

/// True when `point` is at least `self_radius + obstacle.radius + margin` from
/// every obstacle centre.
[[nodiscard]] bool obstacle_point_clear(const std::array<double, 2>& point,
                                        std::span<const FollowerObstacle> obstacles,
                                        double self_radius, double margin);

/// True when the horizontal segment `from -> to` stays clear of every obstacle
/// capsule by the same clearance rule. A segment that starts overlapping an
/// obstacle is allowed only while moving away from it.
[[nodiscard]] bool obstacle_path_clear(const std::array<double, 2>& from,
                                       const std::array<double, 2>& to,
                                       std::span<const FollowerObstacle> obstacles,
                                       double self_radius, double margin);

/// Unit direction that moves `point` away from overlapping obstacles, or no
/// value when all obstacle capsules already have the requested clearance.
[[nodiscard]] std::optional<std::array<double, 2>> obstacle_avoid_direction(
    const std::array<double, 2>& point, std::span<const FollowerObstacle> obstacles,
    double self_radius, double margin);

}  // namespace dao::world
