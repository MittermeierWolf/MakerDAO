#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// One metadata-only resource candidate from an ERF/RIM entry table.
struct ResourceCandidate {
  std::string name;
  std::string container;
  std::optional<std::string> version;
  std::uint32_t offset = 0;
  std::uint32_t stored_bytes = 0;
  std::optional<std::uint32_t> unpacked_bytes;
  std::string layer;
  int precedence = 0;
  std::optional<std::string> content_uid;
  std::optional<std::int64_t> manifest_priority;
  std::optional<bool> content_enabled;
  std::optional<std::string> language;
  std::optional<std::string> content_module;
  std::optional<std::string> extends_module;
  /// MO2 profile priority: 0 for the base installation; larger wins ties.
  int mod_priority = 0;
  /// True when the candidate is a loose override file, not a container entry.
  bool loose = false;
};

class ContentOverlay;

/// Normalized language tag found in a container path, if any.
[[nodiscard]] std::optional<std::string> detect_language(std::string_view relative_path);

/// Layer name and precedence for a container path.
[[nodiscard]] std::pair<std::string, int> layer_for(std::string_view relative_path);

/// Keep neutral candidates and candidates in ``language``.
[[nodiscard]] std::vector<ResourceCandidate> select_for_language(
    const std::vector<ResourceCandidate>& candidates, std::string_view language);

/// Layer precedence, manifest priority, newest patch, mod priority, then path.
[[nodiscard]] bool candidate_order_less(const ResourceCandidate& left,
                                        const ResourceCandidate& right);

/// Whether a candidate survives the current selection heuristics.
[[nodiscard]] bool candidate_is_loadable(const ResourceCandidate& candidate,
                                         const std::optional<std::string>& language = std::nullopt,
                                         bool include_disabled = false);

/// Loadable candidates in precedence order; the first is the provisional winner.
[[nodiscard]] std::vector<ResourceCandidate> resolve_candidates(
    const std::vector<ResourceCandidate>& candidates,
    const std::optional<std::string>& language = std::nullopt, bool include_disabled = false);

/// Build the name -> candidates index over every recognized ERF/RIM container.
[[nodiscard]] std::map<std::string, std::vector<ResourceCandidate>> build_index(
    const std::filesystem::path& root, std::uint32_t max_entries = 100'000);

/// Build the index over a merged MO2-style content overlay.
[[nodiscard]] std::map<std::string, std::vector<ResourceCandidate>> build_index(
    const ContentOverlay& overlay, std::uint32_t max_entries = 100'000);

}  // namespace dao::content
