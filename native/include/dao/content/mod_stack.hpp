#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dao::content {

/// Lower-case ASCII letters only; resource keys in the port use this folding.
[[nodiscard]] std::string ascii_lower(std::string value);

/// One regular row of an MO2 ``modlist.txt``.
struct ModEntry {
  std::string name;
  bool enabled = true;
  bool foreign = false;
  /// MO2 priority: 0 is the lowest, the largest number wins conflicts.
  int priority = 0;
};

/// Parsed MO2-style mod profile: mods folder, priority list and overwrite.
struct ModProfile {
  std::filesystem::path mods_directory;
  std::vector<ModEntry> entries;
  std::optional<std::filesystem::path> overwrite_directory;
  std::optional<std::filesystem::path> instance_directory;
  std::optional<std::filesystem::path> profiles_directory;
  std::optional<std::filesystem::path> profile_directory;
  std::optional<std::string> profile_name;
  std::vector<std::string> warnings;

  /// Enabled mods from the lowest to the highest priority (overlay order).
  [[nodiscard]] std::vector<ModEntry> enabled_entries() const;
};

/// Parse ``modlist.txt`` text.
///
/// The first regular row has the highest priority; ``+`` enables, ``-``
/// disables, ``*`` marks foreign content, ``_separator`` rows are ignored and
/// duplicate names keep their first row.
[[nodiscard]] std::vector<ModEntry> parse_modlist(std::string_view text);

/// Locate ``<mods_directory>/<name>``: exact match first, else a unique
/// case-insensitive directory match.
[[nodiscard]] std::optional<std::filesystem::path> resolve_mod_directory(
    const std::filesystem::path& mods_directory, std::string_view name);

/// Build a profile from explicit mods/modlist/overwrite paths.
[[nodiscard]] ModProfile load_modlist_profile(
    const std::filesystem::path& mods_directory, const std::filesystem::path& modlist_path,
    const std::optional<std::filesystem::path>& overwrite_directory = std::nullopt);

/// Load a portable MO2 instance directory and one of its profiles.
///
/// Understands ``[Settings]`` ``base_directory``/``mod_directory``/
/// ``profiles_directory``/``overwrite_directory`` and ``[General]``
/// ``selected_profile`` with ``%BASE_DIR%`` expansion.
[[nodiscard]] ModProfile load_mo2_instance(
    const std::filesystem::path& instance_directory,
    const std::optional<std::string>& profile = std::nullopt);

}  // namespace dao::content
