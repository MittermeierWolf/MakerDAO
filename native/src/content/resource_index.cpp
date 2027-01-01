#include "dao/content/resource_index.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "dao/content/catalog.hpp"
#include "dao/content/container.hpp"
#include "dao/content/content_overlay.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] std::vector<std::string> path_segments(std::string_view path) {
  std::vector<std::string> segments;
  std::size_t start = 0;
  for (;;) {
    const auto slash = path.find('/', start);
    const auto end = slash == std::string_view::npos ? path.size() : slash;
    segments.emplace_back(path.substr(start, end - start));
    if (slash == std::string_view::npos) {
      break;
    }
    start = slash + 1;
  }
  return segments;
}

[[nodiscard]] bool is_language_segment(std::string_view segment) {
  if (segment.size() != 5 || segment[2] != '-') {
    return false;
  }
  for (std::size_t index = 0; index < 5; ++index) {
    if (index == 2) {
      continue;
    }
    const auto character = static_cast<unsigned char>(segment[index]);
    if (!std::isalpha(character)) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool contains(const std::vector<std::string>& segments, std::string_view value) {
  return std::find(segments.begin(), segments.end(), value) != segments.end();
}

[[nodiscard]] fs::path resolve_root(const fs::path& root) {
  std::error_code error;
  const auto absolute = fs::absolute(root, error);
  if (error) {
    return root;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

[[nodiscard]] std::vector<fs::path> container_paths(const fs::path& root) {
  std::vector<fs::path> paths;
  std::error_code error;
  for (fs::recursive_directory_iterator
           iterator(root, fs::directory_options::skip_permission_denied, error),
       end;
       iterator != end; iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    if (!iterator->is_regular_file(error)) {
      continue;
    }
    if (has_container_suffix(iterator->path().filename().string())) {
      paths.push_back(iterator->path());
    }
  }
  std::sort(paths.begin(), paths.end(), [](const fs::path& left, const fs::path& right) {
    return left.string() < right.string();
  });
  return paths;
}

}  // namespace

std::optional<std::string> detect_language(std::string_view relative_path) {
  const auto raw = path_segments(relative_path);
  std::vector<std::string> segments;
  segments.reserve(raw.size());
  for (const auto& segment : raw) {
    segments.push_back(lower_ascii(segment));
  }

  // (?:^|/)(?:audio/vo|vo|loc|localization)/([a-z]{2}-[a-z]{2})(?:/|$)
  for (std::size_t index = 0; index < segments.size(); ++index) {
    if (segments[index] == "audio" && index + 2 < segments.size() && segments[index + 1] == "vo" &&
        is_language_segment(segments[index + 2])) {
      return segments[index + 2];
    }
    if ((segments[index] == "vo" || segments[index] == "loc" ||
         segments[index] == "localization") &&
        index + 1 < segments.size() && is_language_segment(segments[index + 1])) {
      return segments[index + 1];
    }
  }

  // (?:^|/)([a-z]{2}-[a-z]{2})(?:/|$)
  for (const auto& segment : segments) {
    if (is_language_segment(segment)) {
      return segment;
    }
  }
  return std::nullopt;
}

std::pair<std::string, int> layer_for(std::string_view relative_path) {
  auto segments = path_segments(relative_path);
  for (auto& segment : segments) {
    segment = lower_ascii(std::move(segment));
  }
  if (contains(segments, "override")) {
    return {"override", 400};
  }
  if (contains(segments, "addins")) {
    return {"addins", 300};
  }
  if (contains(segments, "modules") && contains(segments, "patch")) {
    return {"modules_patch", 250};
  }
  if (contains(segments, "modules")) {
    return {"modules", 200};
  }
  if (contains(segments, "packages") && contains(segments, "patch")) {
    return {"packages_patch", 150};
  }
  if (contains(segments, "packages")) {
    return {"packages", 100};
  }
  return {"other", 0};
}

std::vector<ResourceCandidate> select_for_language(const std::vector<ResourceCandidate>& candidates,
                                                   std::string_view language) {
  const auto wanted = lower_ascii(std::string(language));
  std::vector<ResourceCandidate> result;
  for (const auto& candidate : candidates) {
    if (!candidate.language || *candidate.language == wanted) {
      result.push_back(candidate);
    }
  }
  return result;
}

namespace {

/// Patch index of a container path, or -1 when it is not a patch ``.erf``.
/// Patches are cumulative, so the newest one must win the tie.
int patch_number(const std::string& container) {
  const auto lower = lower_ascii(container);
  const auto slash = lower.find_last_of('/');
  const auto name = slash == std::string::npos ? lower : lower.substr(slash + 1);
  const auto marker = name.find("patch");
  if (marker == std::string::npos) {
    return -1;
  }
  std::size_t index = marker + 5;
  int value = 0;
  bool digits = false;
  while (index < name.size() && name[index] >= '0' && name[index] <= '9') {
    value = value * 10 + (name[index] - '0');
    digits = true;
    ++index;
  }
  return digits ? value : -1;
}

}  // namespace

bool candidate_order_less(const ResourceCandidate& left, const ResourceCandidate& right) {
  const bool left_protected = left.version.has_value() && *left.version == "V2.2";
  const bool right_protected = right.version.has_value() && *right.version == "V2.2";
  if (left_protected != right_protected) {
    return !left_protected;
  }
  if (left.precedence != right.precedence) {
    return left.precedence > right.precedence;
  }
  const auto left_priority = -(left.manifest_priority.value_or(-1));
  const auto right_priority = -(right.manifest_priority.value_or(-1));
  if (left_priority != right_priority) {
    return left_priority < right_priority;
  }
  const auto left_patch = patch_number(left.container);
  const auto right_patch = patch_number(right.container);
  if (left_patch != right_patch) {
    return left_patch > right_patch;
  }
  if (left.mod_priority != right.mod_priority) {
    return left.mod_priority > right.mod_priority;
  }
  return lower_ascii(left.container) < lower_ascii(right.container);
}

bool candidate_is_loadable(const ResourceCandidate& candidate,
                           const std::optional<std::string>& language, bool include_disabled) {
  if (!include_disabled && candidate.content_enabled.has_value() && !*candidate.content_enabled) {
    return false;
  }
  if (language && candidate.language && *candidate.language != lower_ascii(*language)) {
    return false;
  }
  return true;
}

std::vector<ResourceCandidate> resolve_candidates(const std::vector<ResourceCandidate>& candidates,
                                                  const std::optional<std::string>& language,
                                                  bool include_disabled) {
  std::vector<ResourceCandidate> kept;
  for (const auto& candidate : candidates) {
    if (candidate_is_loadable(candidate, language, include_disabled)) {
      kept.push_back(candidate);
    }
  }
  std::stable_sort(kept.begin(), kept.end(), candidate_order_less);
  return kept;
}

namespace {

void append_table_candidates(std::map<std::string, std::vector<ResourceCandidate>>& index,
                             const std::string& container_text, const std::string& relative_text,
                             const std::string& version, const Container& container,
                             const ContentItem* content, int mod_priority) {
  const auto [layer, precedence] = layer_for(relative_text);
  const auto language = detect_language(relative_text);
  std::optional<bool> content_enabled;
  if (content != nullptr) {
    // A mod row in modlist.txt is the user's enable state; only base-install
    // addin manifests keep their shipped Enabled attribute.
    content_enabled = content->enabled;
    if (mod_priority > 0) {
      content_enabled.reset();
    }
  }
  for (const auto& entry : container.entries) {
    if (entry.name.empty()) {
      continue;
    }
    ResourceCandidate candidate;
    candidate.name = entry.name;
    candidate.container = container_text;
    candidate.version = version;
    candidate.offset = entry.offset;
    candidate.stored_bytes = entry.stored_bytes;
    candidate.unpacked_bytes = entry.unpacked_bytes;
    candidate.layer = layer;
    candidate.precedence = precedence;
    if (content != nullptr) {
      candidate.content_uid = content->uid;
      candidate.manifest_priority = content->priority;
      candidate.content_enabled = content_enabled;
      candidate.content_module = content->uid;
      candidate.extends_module = content->extended_module_uid;
    }
    candidate.language = language;
    candidate.mod_priority = mod_priority;
    candidate.loose = false;
    index[entry.name].push_back(std::move(candidate));
  }
}

[[nodiscard]] ResourceCandidate make_loose_override_candidate(const std::string& relative,
                                                              std::uintmax_t size,
                                                              int mod_priority) {
  const auto slash = relative.rfind('/');
  ResourceCandidate candidate;
  candidate.name = slash == std::string::npos ? relative : relative.substr(slash + 1);
  candidate.container = relative;
  candidate.stored_bytes = static_cast<std::uint32_t>(size);
  candidate.layer = "override";
  candidate.precedence = 400;
  candidate.language = detect_language(relative);
  candidate.mod_priority = mod_priority;
  candidate.loose = true;
  return candidate;
}

void append_loose_override_files(std::map<std::string, std::vector<ResourceCandidate>>& index,
                                 const fs::path& root_path) {
  std::error_code error;
  for (fs::recursive_directory_iterator
           iterator(root_path, fs::directory_options::skip_permission_denied, error),
       end;
       iterator != end; iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    const auto& path = iterator->path();
    if (!fs::is_regular_file(path, error)) {
      continue;
    }
    const auto relative = path.lexically_relative(root_path).generic_string();
    if (has_container_suffix(relative) || !is_loose_override_path(relative)) {
      continue;
    }
    const auto size = fs::file_size(path, error);
    if (error) {
      error.clear();
      continue;
    }
    auto candidate = make_loose_override_candidate(relative, size, 0);
    index[candidate.name].push_back(std::move(candidate));
  }
}

[[nodiscard]] std::unordered_map<std::string, ContentItem> overlay_addin_metadata(
    const ContentOverlay& overlay) {
  std::unordered_map<std::string, ContentItem> metadata;
  for (const auto& [key, file] : overlay.files()) {
    const auto parts = path_segments(key);
    if (parts.size() != 3 || (parts[0] != "addins" && parts[0] != "offers") ||
        parts[2] != "manifest.xml") {
      continue;
    }
    ContentCatalog catalog;
    parse_manifest(file.physical, catalog);
    for (const auto& item : catalog.items) {
      if (item.kind == "addin") {
        metadata[parts[1]] = item;
      }
    }
  }
  return metadata;
}

}  // namespace

std::map<std::string, std::vector<ResourceCandidate>> build_index(const fs::path& root,
                                                                  std::uint32_t max_entries) {
  const auto root_path = resolve_root(root);
  const auto catalog = load_catalog(root_path);

  std::unordered_map<std::string, const ContentItem*> addin_metadata;
  for (const auto& item : catalog.items) {
    if (item.kind != "addin") {
      continue;
    }
    const auto directory = fs::path(item.manifest).parent_path().filename().string();
    addin_metadata[lower_ascii(directory)] = &item;
  }

  std::map<std::string, std::vector<ResourceCandidate>> index;
  ContainerOptions options;
  options.max_entries = max_entries;

  for (const auto& container_path : container_paths(root_path)) {
    Container container;
    try {
      container = read_container(container_path, options);
    } catch (const std::exception&) {
      continue;
    }
    if (!container.supported) {
      continue;
    }

    const auto relative_path = container_path.lexically_relative(root_path);
    const auto relative = relative_path.generic_string();
    const auto [layer, precedence] = layer_for(relative);
    const auto version = std::string(to_string(container.version));

    const ContentItem* content = nullptr;
    if (layer == "addins") {
      const auto parts = path_segments(relative);
      if (parts.size() > 1) {
        const auto found = addin_metadata.find(lower_ascii(parts[1]));
        if (found != addin_metadata.end()) {
          content = found->second;
        }
      }
    }

    append_table_candidates(index, relative, relative, version, container, content, 0);
    (void)precedence;
  }

  append_loose_override_files(index, root_path);

  for (auto& [name, candidates] : index) {
    static_cast<void>(name);
    std::stable_sort(candidates.begin(), candidates.end(), candidate_order_less);
  }
  return index;
}

std::map<std::string, std::vector<ResourceCandidate>> build_index(const ContentOverlay& overlay,
                                                                  std::uint32_t max_entries) {
  std::map<std::string, std::vector<ResourceCandidate>> index;
  ContainerOptions options;
  options.max_entries = max_entries;
  const auto addin_metadata = overlay_addin_metadata(overlay);

  for (const auto& [key, file] : overlay.files()) {
    static_cast<void>(key);
    const auto& relative = file.relative;
    if (has_container_suffix(relative)) {
      Container container;
      try {
        container = read_container(file.physical, options);
      } catch (const std::exception&) {
        continue;
      }
      if (!container.supported) {
        continue;
      }
      const auto [layer, precedence] = layer_for(relative);
      static_cast<void>(precedence);
      const ContentItem* content = nullptr;
      if (layer == "addins") {
        const auto parts = path_segments(relative);
        if (parts.size() > 1) {
          const auto found = addin_metadata.find(lower_ascii(parts[1]));
          if (found != addin_metadata.end()) {
            content = &found->second;
          }
        }
      }
      const auto version = std::string(to_string(container.version));
      append_table_candidates(index, relative, relative, version, container, content,
                              file.priority);
    } else if (is_loose_override_path(relative)) {
      std::error_code error;
      const auto size = fs::file_size(file.physical, error);
      if (error) {
        continue;
      }
      auto candidate = make_loose_override_candidate(relative, size, file.priority);
      index[candidate.name].push_back(std::move(candidate));
    }
  }

  for (auto& [name, candidates] : index) {
    static_cast<void>(name);
    std::stable_sort(candidates.begin(), candidates.end(), candidate_order_less);
  }
  return index;
}

}  // namespace dao::content
