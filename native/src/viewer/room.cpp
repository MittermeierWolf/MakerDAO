// room viewer module implementation.
#include "viewer/room.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
/// Containers holding the room layouts of one environment (``<env>_*.rml``).
[[nodiscard]] std::map<std::string, std::vector<std::string>> room_layouts_of(
    const ResourceManager& manager, std::string prefix) {
  std::transform(prefix.begin(), prefix.end(), prefix.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::map<std::string, std::vector<std::string>> layouts;
  for (const auto& [name0, candidates] : manager.index()) {
    std::string name = name0;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.size() < 5 || name.compare(name.size() - 4, 4, ".rml") != 0) {
      continue;
    }
    if (name.rfind(prefix, 0) != 0) {
      continue;
    }
    for (const auto& candidate : candidates) {
      auto& entries = layouts[candidate.container];
      if (std::find(entries.begin(), entries.end(), candidate.name) == entries.end()) {
        entries.push_back(candidate.name);
      }
    }
  }
  return layouts;
}

/// Models stacked at the same spot with touching faces (a floor slab above another
/// slab) share an exactly coplanar plane, which flickers. Each repeat at the same
/// footprint is nudged down a millimetre: invisible, and enough to separate them.
[[nodiscard]] double stacked_offset(const dao::world::RoomModel& model) {
  static std::map<std::string, int> seen;
  if (!model.position) {
    return 0.0;
  }
  char key[160];
  std::snprintf(key, sizeof(key), "%.1f,%.1f", (*model.position)[0], (*model.position)[1]);
  const int count = seen[key]++;
  return count == 0 ? 0.0 : -0.001 * static_cast<double>(count);
}

/// Floor tiles are modelled 8.23 wide but placed on an 8.00 grid, so neighbours
/// overlap at the same height and z-fight. ``--tile-shrink`` scales them back to
/// the grid cell; every other model is left alone.
[[nodiscard]] double tile_shrink_for(const std::string& file, double shrink) {
  if (shrink == 1.0) {
    return 1.0;
  }
  std::string lower = file;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return lower.find("floor") != std::string::npos ? shrink : 1.0;
}

/// Area (Z-up) <- room <- model, with the model's own scale.
///
/// Correct TRS order: ``T(room) * R(room) * T(model) * R(model) * S(model)``.
/// The model's position must NOT be rotated by the model's own orientation
/// (the earlier composition did ``R(model) * T(model)``, which rotated every
/// rotated wall/pillar/prop around the room origin and scrambled the map).
[[nodiscard]] Mat4 room_model_matrix(const dao::world::RoomLayout& room,
                                    const dao::world::RoomModel& model,
                                    double extra_scale,
                                    double z_offset) {
  const float scale = static_cast<float>(model.scale.value_or(1.0) * extra_scale);
  Mat4 transform;
  transform.m[0] = scale;
  transform.m[5] = scale;
  transform.m[10] = scale;
  transform.m[15] = 1.0F;
  if (model.orientation) {
    transform = Mat4::multiply(
        dao::render::placement_matrix({0.0, 0.0, 0.0}, *model.orientation), transform);
  }
  if (model.position) {
    Mat4 translation;
    translation.m[12] = static_cast<float>((*model.position)[0]);
    translation.m[13] = static_cast<float>((*model.position)[1]);
    translation.m[14] = static_cast<float>((*model.position)[2] + z_offset);
    transform = Mat4::multiply(translation, transform);
  } else if (z_offset != 0.0) {
    Mat4 translation;
    translation.m[14] = static_cast<float>(z_offset);
    transform = Mat4::multiply(translation, transform);
  }
  if (room.position) {
    const std::array<double, 4> identity{0.0, 0.0, 0.0, 1.0};
    transform = Mat4::multiply(
        dao::render::placement_matrix(*room.position, room.orientation.value_or(identity)),
        transform);
  }
  return transform;
}

/// The navigation grid lives in a loose ``.arl`` next to the env directory, not
/// in a container, so it is looked up on disk (base game and Addins).
[[nodiscard]] std::optional<std::string> find_area_layout(const fs::path& root,
                                                          const std::string& env) {
  if (env.empty()) {
    return std::nullopt;
  }
  const auto direct = root / "packages" / "core" / "env" / (env + ".arl");
  if (fs::exists(direct)) {
    return direct.string();
  }
  const auto addins = root / "Addins";
  if (fs::exists(addins)) {
    for (const auto& entry : fs::directory_iterator(addins)) {
      if (!entry.is_directory()) {
        continue;
      }
      const auto candidate = entry.path() / "core" / "env" / (env + ".arl");
      if (fs::exists(candidate)) {
        return candidate.string();
      }
    }
  }
  return std::nullopt;
}

}  // namespace dao::viewer
