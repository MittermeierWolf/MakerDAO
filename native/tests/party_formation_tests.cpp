#include <array>
#include <cmath>

#include "dao/world/party_formation.hpp"
#include "test_support.hpp"

namespace {

using dao::world::follower_formation_slot;
using dao::world::FollowerObstacle;
using dao::world::formation_slot_position;
using dao::world::obstacle_avoid_direction;
using dao::world::obstacle_path_clear;
using dao::world::obstacle_point_clear;
using dao::world::walk_formation_length;
using dao::world::walk_formation_offset;

void test_walk_formation_rows_match_the_engine_table() {
  const auto slot0 = walk_formation_offset(0);
  CHECK(slot0.has_value());
  CHECK((*slot0)[0] == -1.5);
  CHECK((*slot0)[1] == -1.0);
  const auto slot2 = walk_formation_offset(2);
  CHECK(slot2.has_value());
  CHECK((*slot2)[0] == 0.0);
  CHECK((*slot2)[1] == -2.5);
  const auto slot10 = walk_formation_offset(10);
  CHECK(slot10.has_value());
  CHECK((*slot10)[0] == 3.5);
  CHECK((*slot10)[1] == -1.0);
  CHECK(!walk_formation_offset(-1).has_value());
  CHECK(!walk_formation_offset(11).has_value());
  CHECK_NEAR(walk_formation_length(0), std::hypot(1.5, 1.0), 1e-12);
  CHECK_NEAR(walk_formation_length(2), 2.5, 1e-12);
  CHECK_NEAR(walk_formation_length(10), std::hypot(3.5, 1.0), 1e-12);
  CHECK(walk_formation_length(11) == 5.0);
}

void test_formation_slot_rotates_with_leader_yaw() {
  const std::array<double, 2> leader{10.0, 20.0};
  const auto north = formation_slot_position(leader, 0.0, 0);
  CHECK(north.has_value());
  CHECK_NEAR((*north)[0], 8.5, 1e-12);
  CHECK_NEAR((*north)[1], 19.0, 1e-12);
  // Facing east (yaw -pi/2): local x becomes north, local -y becomes west.
  const auto east = formation_slot_position(leader, -3.14159265358979323846 / 2.0, 0);
  CHECK(east.has_value());
  CHECK_NEAR((*east)[0], 9.0, 1e-12);
  CHECK_NEAR((*east)[1], 21.5, 1e-12);
  CHECK(!formation_slot_position(leader, 0.0, 11).has_value());
}

void test_follower_slot_index_mapping() {
  CHECK(follower_formation_slot(1, 0, 4) == 0);
  CHECK(follower_formation_slot(2, 0, 4) == 1);
  CHECK(follower_formation_slot(3, 0, 4) == 2);
  // Follower at active index 0 while another member leads: leaderIndex - 1.
  CHECK(follower_formation_slot(0, 2, 4) == 1);
  // Non-party follower slot after active members.
  CHECK(follower_formation_slot(-1, 0, 3, 0) == 2);
  CHECK(follower_formation_slot(-1, 0, 3, 1) == 3);
  CHECK(follower_formation_slot(-1, 0, 3) == -1);
}

void test_obstacle_clearance_paths_and_separation() {
  const std::array<FollowerObstacle, 2> obstacles{{{0.0, 0.0, 0.3}, {2.0, 0.0, 0.3}}};
  const double radius = 0.3;
  const double margin = 0.05;
  CHECK(obstacle_point_clear({0.0, 0.7}, obstacles, radius, margin));
  CHECK(!obstacle_point_clear({0.0, 0.6}, obstacles, radius, margin));
  CHECK(!obstacle_path_clear({-1.0, 0.0}, {1.0, 0.0}, obstacles, radius, margin));
  CHECK(obstacle_path_clear({-1.0, 1.0}, {1.0, 1.0}, obstacles, radius, margin));
  // Segment ending near the second obstacle is blocked.
  CHECK(!obstacle_path_clear({-1.0, 0.8}, {2.0, 0.6}, obstacles, radius, margin));
  // A path starting overlapped may escape directly away.
  CHECK(obstacle_path_clear({0.0, 0.2}, {0.0, 0.7}, obstacles, radius, margin));
  CHECK(!obstacle_path_clear({0.0, 0.2}, {0.0, 0.1}, obstacles, radius, margin));

  const auto away = obstacle_avoid_direction({0.0, 0.2}, obstacles, radius, margin);
  CHECK(away.has_value());
  CHECK_NEAR((*away)[0], 0.0, 1e-12);
  CHECK_NEAR((*away)[1], 1.0, 1e-12);
  CHECK(!obstacle_avoid_direction({0.0, 1.0}, obstacles, radius, margin).has_value());
  // Between two overlapping capsules the repulsion vectors cancel; no direction.
  const std::array<FollowerObstacle, 2> facing{{{0.2, 0.0, 0.3}, {-0.2, 0.0, 0.3}}};
  CHECK(!obstacle_avoid_direction({0.0, 0.0}, facing, 0.3, 0.05).has_value());
}

}  // namespace

int main() {
  return dao::test::run("party_formation", [] {
    test_walk_formation_rows_match_the_engine_table();
    test_formation_slot_rotates_with_leader_yaw();
    test_follower_slot_index_mapping();
    test_obstacle_clearance_paths_and_separation();
  });
}
