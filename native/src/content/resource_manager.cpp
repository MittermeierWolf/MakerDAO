#include "dao/content/resource_manager.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>
#include <utility>

#include "dao/content/container.hpp"
#include "dao/platform/platform.hpp"
#include "dao/content/resource_index.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] fs::path resolve_root(const fs::path& root) {
  std::error_code error;
  const auto expanded = dao::platform::expand_user_path(root);
  const auto absolute = fs::absolute(expanded, error);
  if (error) {
    return expanded;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

[[nodiscard]] std::int64_t priority_of(const ResourceCandidate& candidate) {
  return candidate.manifest_priority.value_or(-1);
}

[[nodiscard]] bool same_scope(const ResourceCandidate& left, const ResourceCandidate& right) {
  return left.precedence == right.precedence && priority_of(left) == priority_of(right) &&
         left.mod_priority == right.mod_priority;
}

[[nodiscard]] std::vector<std::string> split_path(std::string_view container) {
  std::vector<std::string> parts;
  std::string current;
  for (const char character : container) {
    if (character == '/' || character == '\\') {
      parts.push_back(std::move(current));
      current.clear();
    } else {
      current.push_back(character);
    }
  }
  parts.push_back(std::move(current));
  return parts;
}

}  // namespace

std::optional<std::string> addin_of(std::string_view container) {
  const auto parts = split_path(container);
  if (parts.size() > 1 && lower_ascii(parts[0]) == "addins") {
    return lower_ascii(parts[1]);
  }
  return std::nullopt;
}

ResourceManager::ResourceManager(fs::path root, ResourceManagerOptions options)
    : root_(resolve_root(root)), options_(std::move(options)) {
  if (options_.language) {
    options_.language = lower_ascii(*options_.language);
  }
  if (options_.active_addins) {
    std::set<std::string> lowered;
    for (const auto& name : *options_.active_addins) {
      lowered.insert(lower_ascii(name));
    }
    options_.active_addins = std::move(lowered);
  }
  normalize(build_index(root_, options_.max_entries));
}

ResourceManager::ResourceManager(fs::path root,
                                 const std::map<std::string, std::vector<ResourceCandidate>>& index,
                                 ResourceManagerOptions options)
    : root_(resolve_root(root)), options_(std::move(options)) {
  if (options_.language) {
    options_.language = lower_ascii(*options_.language);
  }
  if (options_.active_addins) {
    std::set<std::string> lowered;
    for (const auto& name : *options_.active_addins) {
      lowered.insert(lower_ascii(name));
    }
    options_.active_addins = std::move(lowered);
  }
  normalize(index);
}

ResourceManager::ResourceManager(fs::path root, const ModProfile& profile,
                                 ResourceManagerOptions options)
    : root_(resolve_root(root)), options_(std::move(options)) {
  if (options_.language) {
    options_.language = lower_ascii(*options_.language);
  }
  if (options_.active_addins) {
    std::set<std::string> lowered;
    for (const auto& name : *options_.active_addins) {
      lowered.insert(lower_ascii(name));
    }
    options_.active_addins = std::move(lowered);
  }
  overlay_ = std::make_shared<ContentOverlay>(ContentOverlay::from_profile(root_, profile));
  normalize(build_index(*overlay_, options_.max_entries));
}

void ResourceManager::normalize(
    const std::map<std::string, std::vector<ResourceCandidate>>& index) {
  index_.clear();
  for (const auto& [name, candidates] : index) {
    auto& target = index_[lower_ascii(name)];
    target.insert(target.end(), candidates.begin(), candidates.end());
  }
  for (auto& [name, candidates] : index_) {
    static_cast<void>(name);
    std::stable_sort(candidates.begin(), candidates.end(), candidate_order_less);
  }
}

bool ResourceManager::in_scope(const ResourceCandidate& candidate) const {
  if (!options_.active_addins) {
    return true;
  }
  const auto addin = addin_of(candidate.container);
  return !addin || options_.active_addins->count(*addin) != 0;
}

Resolution ResourceManager::resolve(std::string_view name) const {
  Resolution resolution;
  resolution.name = std::string(name);

  std::vector<ResourceCandidate> scoped;
  const auto found = index_.find(lower_ascii(std::string(name)));
  if (found != index_.end()) {
    scoped.reserve(found->second.size());
    for (const auto& candidate : found->second) {
      if (in_scope(candidate)) {
        scoped.push_back(candidate);
      }
    }
  }

  resolution.candidates = resolve_candidates(scoped, options_.language, options_.include_disabled);
  if (!resolution.candidates.empty()) {
    resolution.winner = resolution.candidates.front();
  }

  std::set<std::string> containers;
  for (const auto& candidate : resolution.candidates) {
    containers.insert(candidate.container);
  }
  resolution.ambiguous = containers.size() > 1;
  if (resolution.winner) {
    const auto& winner = *resolution.winner;
    resolution.tied = std::any_of(
        resolution.candidates.begin() + 1, resolution.candidates.end(),
        [&winner](const ResourceCandidate& candidate) { return same_scope(candidate, winner); });
  }
  return resolution;
}

fs::path ResourceManager::physical_path(const ResourceCandidate& candidate) const {
  if (overlay_) {
    const auto found = overlay_->find(candidate.container);
    if (!found) {
      throw ResourceManagerError("resource source missing from overlay: \"" + candidate.container +
                                 "\"");
    }
    return found->physical;
  }
  return root_ / candidate.container;
}

fs::path ResourceManager::path(std::string_view name) const {
  const auto resolution = resolve(name);
  if (!resolution.winner) {
    throw ResourceManagerError("resource \"" + std::string(name) + "\" was not found");
  }
  return physical_path(*resolution.winner);
}

std::vector<std::byte> ResourceManager::read(std::string_view name) const {
  return read_resolution(resolve(name));
}

std::vector<std::byte> ResourceManager::read_resolution(const Resolution& resolution) const {
  if (!resolution.winner) {
    throw ResourceManagerError("resource \"" + resolution.name + "\" was not found");
  }
  const auto source = physical_path(*resolution.winner);
  try {
    if (resolution.winner->loose) {
      std::ifstream stream(source, std::ios::binary);
      if (!stream) {
        throw ResourceManagerError("could not read loose resource \"" + resolution.name + "\"");
      }
      const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)),
                                    std::istreambuf_iterator<char>());
      std::vector<std::byte> result;
      result.reserve(bytes.size());
      for (const char character : bytes) {
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
      }
      return result;
    }
    return read_entry_payload(source, resolution.winner->name);
  } catch (const ResourceManagerError&) {
    throw;
  } catch (const std::exception& exception) {
    throw ResourceManagerError(exception.what());
  }
}

std::vector<std::string> ResourceManager::list_extension(std::string_view extension) const {
  std::string suffix = lower_ascii(std::string(extension));
  if (suffix.empty() || suffix.front() != '.') {
    suffix.insert(suffix.begin(), '.');
  }

  std::set<std::string> names;
  for (const auto& [key, candidates] : index_) {
    static_cast<void>(key);
    for (const auto& candidate : candidates) {
      const auto lowered = lower_ascii(candidate.name);
      if (lowered.size() >= suffix.size() &&
          lowered.compare(lowered.size() - suffix.size(), suffix.size(), suffix) == 0 &&
          in_scope(candidate)) {
        names.insert(candidate.name);
      }
    }
  }
  return {names.begin(), names.end()};
}

std::vector<std::string> variant_candidates(std::string_view name,
                                            std::optional<std::string_view> gender,
                                            std::optional<std::string_view> lod) {
  std::string lowered = lower_ascii(std::string(name));
  const auto dot = lowered.rfind('.');
  if (dot == std::string::npos) {
    return {lowered};
  }
  const std::string stem = lowered.substr(0, dot);
  const std::string extension = lowered.substr(dot);

  std::string gender_suffix;
  if (gender && !gender->empty()) {
    gender_suffix = "_";
    gender_suffix += static_cast<char>(std::tolower((*gender)[0]));
  }
  const bool low_lod = lod && !lod->empty() && lower_ascii(std::string(*lod)).rfind("low", 0) == 0;

  std::vector<std::string> ordered;
  if (low_lod) {
    for (const auto* suffix : {"_ll", "_lowlod"}) {
      if (!gender_suffix.empty()) {
        ordered.push_back(stem + suffix + gender_suffix + extension);
      }
      ordered.push_back(stem + suffix + extension);
    }
  }
  if (!gender_suffix.empty()) {
    ordered.push_back(stem + gender_suffix + extension);
  }
  ordered.push_back(lowered);

  std::vector<std::string> unique;
  for (const auto& candidate : ordered) {
    if (std::find(unique.begin(), unique.end(), candidate) == unique.end()) {
      unique.push_back(candidate);
    }
  }
  return unique;
}

Resolution ResourceManager::resolve_variant(std::string_view name,
                                            std::optional<std::string_view> gender,
                                            std::optional<std::string_view> lod) const {
  for (const auto& candidate : variant_candidates(name, gender, lod)) {
    auto resolution = resolve(candidate);
    if (resolution.winner) {
      return resolution;
    }
  }
  return resolve(name);
}

}  // namespace dao::content
