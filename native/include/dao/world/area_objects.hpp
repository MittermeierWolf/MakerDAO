#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/gff3/gff3.hpp"

namespace dao::world {

/// Gameplay object lists of an ``ARE`` file, in oracle order.
inline constexpr std::array<std::string_view, 6> kAreaObjectLists = {
    "CreatureList", "PlaceableList", "TriggerList", "WaypointList", "SoundList", "StageList"};

inline constexpr std::array<std::string_view, 6> kAreaObjectKinds = {
    "creature", "placeable", "trigger", "waypoint", "sound", "stage"};

struct AreaObjectCounts {
  std::size_t creatures = 0;
  std::size_t placeables = 0;
  std::size_t triggers = 0;
  std::size_t waypoints = 0;
  std::size_t sounds = 0;
  std::size_t stages = 0;

  [[nodiscard]] std::size_t total() const noexcept {
    return creatures + placeables + triggers + waypoints + sounds + stages;
  }
};

/// One entry of a ``VarTable``; the value keeps the raw GFF3 value.
struct AreaVariable {
  std::string name;
  std::int64_t type = 0;
  gff3::Value value;
};

/// One placed object with the fields the runtime needs to spawn it.
struct AreaObject {
  std::string kind;
  std::optional<std::string> template_resref;
  std::optional<std::string> tag;
  std::array<double, 3> position{0.0, 0.0, 0.0};
  std::array<double, 4> orientation{0.0, 0.0, 0.0, 0.0};
  std::optional<bool> active;
  std::optional<std::int64_t> initial_state;
  std::optional<std::int64_t> room_id;
  std::optional<std::string> sound;
  /// ARE SoundList presentation fields (also used by the ambient audio mixer).
  double sound_volume_db = 0.0;
  double sound_pitch = 0.0;
  std::optional<double> sound_fade_in_ms;
  std::optional<double> sound_fade_out_ms;
  std::optional<double> sound_max_distance_mult;
  double sound_cone_inside = 360.0;
  double sound_cone_outside = 360.0;
  double sound_cone_volume_db = 0.0;
  std::optional<std::int64_t> sound_priority;
  std::optional<bool> sound_occludable;
  std::optional<std::int64_t> group;
  /// Runtime creature health applied from a loaded save; nullopt when unknown.
  std::optional<std::int32_t> health;
  std::optional<std::int32_t> max_health;
  /// Runtime script state from the object template / save (not ARE fields).
  std::optional<std::string> conversation;
  std::optional<std::int32_t> team_id;
  /// Trigger polygon vertices from the ARE ``Geometry`` list: offsets relative
  /// to ``position`` in local XY, Z being the terrain height of the vertex.
  /// Only trigger rows with geometry carry it.
  std::vector<std::array<double, 3>> geometry;
  /// The object's own ``VarTable``; on a trigger these override the template defaults.
  std::vector<AreaVariable> variables;
};

/// Area-wide metadata and placed objects read from one ``ARE`` payload.
struct AreaObjects {
  std::optional<std::filesystem::path> path;
  std::optional<std::string> tag;
  std::optional<std::string> layout;
  std::optional<std::string> music_preset;
  std::optional<std::string> reverb_preset;
  std::optional<bool> no_teleport;
  std::optional<std::int64_t> north;
  std::vector<AreaObject> objects;
  std::vector<AreaVariable> variables;
  AreaObjectCounts counts;
};

class AreaObjectsError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one already parsed ``ARE`` GFF3 tree.
[[nodiscard]] AreaObjects parse_area_objects(const gff3::GFF3File& file,
                                             std::optional<std::filesystem::path> path = {});

/// Parse an in-memory ``ARE`` payload.
[[nodiscard]] AreaObjects parse_area_objects(std::span<const std::byte> data,
                                             std::optional<std::filesystem::path> path = {});

/// Read one loose ``.are`` file from disk, in memory only.
[[nodiscard]] AreaObjects read_area_objects(const std::filesystem::path& path);

/// Read one ``.are`` entry from a RIM/ERF container without extracting it.
[[nodiscard]] AreaObjects read_area_objects_from_rim(const std::filesystem::path& container,
                                                     std::string_view entry);

}  // namespace dao::world
