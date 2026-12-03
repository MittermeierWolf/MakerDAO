#include "dao/world/area_scene.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/world/area_collision.hpp"
#include "dao/world/area_layout.hpp"
#include "dao/world/navigation.hpp"

namespace dao::world {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] fs::path expand_home(const fs::path& path) {
  const auto text = path.string();
  if (text.empty() || text.front() != '~') {
    return path;
  }
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') {
    return path;
  }
  if (text.size() == 1) {
    return fs::path(home);
  }
  if (text[1] == '/' || text[1] == '\\') {
    return fs::path(home) / text.substr(2);
  }
  return path;
}

[[nodiscard]] fs::path without_trailing_separator(fs::path path) {
  auto text = path.string();
  while (text.size() > 1 && (text.back() == '/' || text.back() == '\\')) {
    text.pop_back();
  }
  return fs::path(text);
}

}  // namespace

std::size_t AreaScene::model_instances() const noexcept {
  std::size_t total = 0;
  for (const auto& room : rooms) {
    total += room.models.size();
  }
  return total;
}

std::optional<std::int64_t> AreaScene::navigation_cells() const noexcept {
  if (!navigation) {
    return std::nullopt;
  }
  return navigation->cells();
}

EnvironmentPaths resolve_environment(std::string_view target,
                                     const std::optional<fs::path>& root) {
  const std::string raw(target);
  std::error_code error;
  const auto path = fs::path(raw);

  const bool has_separator =
      raw.find('/') != std::string::npos || raw.find('\\') != std::string::npos;
  if (!has_separator && path.extension().empty() && !fs::is_directory(path, error)) {
    if (!root) {
      throw AreaSceneError("root is required to resolve an environment name");
    }
    const auto directory = expand_home(*root) / "packages" / "core" / "env" / raw;
    return EnvironmentPaths{directory, directory.parent_path() / (raw + ".arl")};
  }

  if (fs::is_directory(path, error)) {
    const auto directory = without_trailing_separator(path);
    return EnvironmentPaths{directory,
                            directory.parent_path() / (directory.filename().string() + ".arl")};
  }

  const auto suffix = lower_ascii(path.extension().string());
  if (suffix == ".arl") {
    return EnvironmentPaths{path.parent_path() / path.stem(), path};
  }
  if (suffix == ".opf") {
    auto directory = path.parent_path() / path.stem();
    auto arl = directory;
    arl.replace_extension(".arl");
    return EnvironmentPaths{std::move(directory), std::move(arl)};
  }
  throw AreaSceneError(
      "expected an environment name, directory, .arl or .opf, got " + path.string());
}

AreaScene load_area_scene(std::string_view target, const AreaSceneOptions& options) {
  const auto paths = resolve_environment(target, options.root);
  std::error_code error;
  if (!fs::is_regular_file(paths.arl_path, error)) {
    throw AreaSceneError("area layout not found: " + paths.arl_path.string());
  }
  const auto main_rim =
      paths.directory / (paths.directory.filename().string() + ".rim");
  if (!fs::is_regular_file(main_rim, error)) {
    throw AreaSceneError("environment RIM not found in " + paths.directory.string());
  }

  AreaScene scene;
  scene.environment = paths.directory.filename().string();
  scene.directory = paths.directory;
  scene.arl_path = paths.arl_path;

  try {
    scene.layout = read_area_layout(paths.arl_path);
  } catch (const std::exception& exception) {
    throw AreaSceneError(exception.what());
  }

  if (options.include_navigation) {
    try {
      scene.navigation = read_navigation(paths.arl_path);
    } catch (const NavigationError& exception) {
      scene.warnings.push_back(std::string("no navigation grid: ") + exception.what());
    }
  }

  scene.rooms = read_room_layouts(main_rim);

  if (options.include_collision) {
    AreaCollisionOptions collision_options;
    collision_options.max_triangles = options.max_triangles;
    collision_options.root = options.root;
    collision_options.index = options.index;
    try {
      scene.collision = read_area_collision(paths.directory, collision_options);
    } catch (const AreaCollisionError& exception) {
      throw AreaSceneError(exception.what());
    }
  }
  return scene;
}

}  // namespace dao::world
