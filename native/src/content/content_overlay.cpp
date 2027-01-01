#include "dao/content/content_overlay.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "dao/platform/platform.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] fs::path normalize_absolute(const fs::path& path) {
  std::error_code error;
  const auto expanded = dao::platform::expand_user_path(path);
  const auto absolute = fs::absolute(expanded, error);
  if (error) {
    return expanded;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

}  // namespace

bool has_container_suffix(std::string_view relative) {
  const auto lowered = ascii_lower(std::string(relative));
  const auto ends = [&lowered](std::string_view suffix) {
    return lowered.size() >= suffix.size() &&
           lowered.compare(lowered.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  return ends(".erf") || ends(".rim");
}

bool is_loose_override_path(std::string_view relative) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (;;) {
    const auto slash = relative.find('/', start);
    const auto end = slash == std::string_view::npos ? relative.size() : slash;
    parts.push_back(ascii_lower(std::string(relative.substr(start, end - start))));
    if (slash == std::string_view::npos) {
      break;
    }
    start = slash + 1;
  }
  if (parts.size() <= 1) {
    return false;
  }
  for (std::size_t index = 0; index + 1 < parts.size(); ++index) {
    if (parts[index] == "override") {
      return true;
    }
  }
  return false;
}

ContentOverlay::ContentOverlay(std::vector<OverlayLayer> layers) : layers_(std::move(layers)) {
  std::stable_sort(layers_.begin(), layers_.end(),
                   [](const OverlayLayer& left, const OverlayLayer& right) {
                     return left.priority < right.priority;
                   });
  for (const auto& layer : layers_) {
    scan_layer(layer);
  }
}

ContentOverlay ContentOverlay::base(const fs::path& root) {
  const auto base_path = normalize_absolute(root);
  std::error_code error;
  if (!fs::is_directory(base_path, error)) {
    throw std::runtime_error("installation root not found: " + base_path.string());
  }
  return ContentOverlay({OverlayLayer{"base", "base", base_path, 0}});
}

ContentOverlay ContentOverlay::from_profile(const fs::path& base_root, const ModProfile& profile) {
  const auto base_path = normalize_absolute(base_root);
  std::vector<OverlayLayer> layers;
  layers.push_back(OverlayLayer{"base", "base", base_path, 0});
  std::vector<std::string> warnings;
  for (const auto& entry : profile.enabled_entries()) {
    const auto directory = resolve_mod_directory(profile.mods_directory, entry.name);
    if (!directory) {
      warnings.push_back("mod directory missing: " + entry.name);
      continue;
    }
    layers.push_back(OverlayLayer{"mod", entry.name, *directory, static_cast<int>(layers.size())});
  }
  if (profile.overwrite_directory) {
    std::error_code error;
    if (fs::is_directory(*profile.overwrite_directory, error)) {
      layers.push_back(OverlayLayer{"overwrite", "overwrite", *profile.overwrite_directory,
                                    static_cast<int>(layers.size())});
    }
  }
  ContentOverlay overlay(std::move(layers));
  overlay.warnings_ = std::move(warnings);
  return overlay;
}

void ContentOverlay::scan_layer(const OverlayLayer& layer) {
  std::error_code error;
  if (!fs::is_directory(layer.root, error)) {
    if (layer.kind == "base") {
      throw std::runtime_error("installation root not found: " + layer.root.string());
    }
    return;
  }
  std::vector<std::pair<std::string, fs::path>> discovered;
  for (fs::recursive_directory_iterator
           iterator(layer.root, fs::directory_options::skip_permission_denied, error),
       end;
       iterator != end; iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (!iterator->is_regular_file(error)) {
      continue;
    }
    const auto relative = iterator->path().lexically_relative(layer.root).generic_string();
    discovered.emplace_back(relative, iterator->path());
  }
  std::sort(discovered.begin(), discovered.end(),
            [](const auto& left, const auto& right) { return left.first < right.first; });
  for (const auto& [relative, physical] : discovered) {
    const auto key = ascii_lower(relative);
    const auto existing = files_.find(key);
    if (existing != files_.end() && existing->second.priority >= layer.priority) {
      continue;
    }
    files_[key] = OverlayFile{relative, physical, layer.kind, layer.name, layer.priority};
  }
}

std::optional<OverlayFile> ContentOverlay::find(std::string_view relative) const {
  std::string text(relative);
  std::replace(text.begin(), text.end(), '\\', '/');
  const auto found = files_.find(ascii_lower(text));
  if (found == files_.end()) {
    return std::nullopt;
  }
  return found->second;
}

}  // namespace dao::content
