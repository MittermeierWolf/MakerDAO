#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/gff4/gff4.hpp"

namespace dao::content {

/// Raised when a CIF does not have the documented campaign shape.
class CampaignError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// CIF labels of the campaign's RIM tree and script variables. The values are
/// taken from the shipped file and the public xoreos definitions.
inline constexpr std::uint32_t kRimTreeRoot = 3290;
inline constexpr std::uint32_t kRimTreeRimList = 3291;
inline constexpr std::uint32_t kRimTreeChildList = 3292;
inline constexpr std::uint32_t kRimTreeNodeTag = 3293;
inline constexpr std::uint32_t kRimTreeNodeResRef = 3294;

inline constexpr std::uint32_t kScriptVarTable = 17000;
inline constexpr std::uint32_t kScriptVarName = 17001;
inline constexpr std::uint32_t kScriptVarType = 17002;
inline constexpr std::uint32_t kScriptVarValue = 17003;

inline constexpr std::uint32_t kEntryAreaList = 17100;
inline constexpr std::uint32_t kEntryArea = 17101;
inline constexpr std::uint32_t kEntryPosition = 17102;
inline constexpr std::uint32_t kEntryOrientation = 17103;
inline constexpr std::uint32_t kEntryScript = 17104;
inline constexpr std::uint32_t kEntryClientScript = 17105;
inline constexpr std::uint32_t kPackagesList = 17124;

/// Script variable types used by ``Object::readVarTable``.
inline constexpr std::int64_t kVarTypeInt = 1;
inline constexpr std::int64_t kVarTypeFloat = 2;
inline constexpr std::int64_t kVarTypeString = 3;
inline constexpr std::int64_t kVarTypeVoid = 4;
inline constexpr std::int64_t kVarTypeResource = 12;

/// Language labels of the localized display name and description fields.
struct LocalizedLabels {
  std::string_view language;
  std::uint32_t display_name;
  std::uint32_t description;
};

inline constexpr std::array<LocalizedLabels, 9> kLocalizedLabels = {{
    {"en-us", 17106, 17115},
    {"fr-fr", 17107, 17116},
    {"de-de", 17108, 17117},
    {"pl-pl", 17109, 17118},
    {"ru-ru", 17110, 17119},
    {"it-it", 17111, 17120},
    {"es-es", 17112, 17121},
    {"hu-hu", 17113, 17122},
    {"cs-cz", 17114, 17123},
}};

/// One campaign script variable; the value keeps the raw GFF4 value.
struct CampaignVariable {
  std::string name;
  std::int64_t type = 0;
  gff4::Value4 value;

  [[nodiscard]] std::string kind() const;
};

/// One node of the campaign's area tree. ``environment`` names a directory
/// under ``packages/core/env`` and ``rim`` names a layout RIM under
/// ``modules/<module>/data``. Leaf nodes with an ``area`` are playable areas;
/// intermediate nodes only group children.
struct RimNode {
  std::string tag;
  std::string area;
  std::optional<std::string> environment;
  std::optional<std::string> rim;
  std::vector<RimNode> children;

  [[nodiscard]] bool is_area() const noexcept { return !area.empty(); }

  /// Pre-order walk over this node and its descendants, mirroring
  /// ``RimNode.walk`` in the Python oracle.
  void walk(const std::function<void(const RimNode&)>& visit) const;
};

/// A CIF campaign configuration read from disk.
struct CampaignConfig {
  std::filesystem::path path;
  std::string entry_area;
  std::string entry_area_list;
  std::string entry_script;
  std::string entry_client_script;
  std::optional<std::array<double, 3>> entry_position;
  std::optional<std::array<double, 3>> entry_orientation;
  std::map<std::string, std::string> display_names;
  std::map<std::string, std::string> descriptions;
  std::vector<std::string> packages;
  std::vector<CampaignVariable> variables;
  std::optional<RimNode> rim_root;
  gff4::GFF4File document;

  [[nodiscard]] std::filesystem::path module_directory() const {
    return path.parent_path();
  }

  /// All playable area nodes in tree order.
  [[nodiscard]] std::vector<const RimNode*> area_nodes() const;

  /// Area name to node; a later duplicate replaces the earlier one.
  [[nodiscard]] std::map<std::string, const RimNode*> area_map() const;

  /// Variable name to variable; a later duplicate replaces the earlier one.
  [[nodiscard]] std::map<std::string, const CampaignVariable*> variable_map() const;
};

/// Read one ``CIF`` campaign configuration without modifying it.
[[nodiscard]] CampaignConfig read_campaign(const std::filesystem::path& path);

/// Resolve the on-disk RIM files referenced by one area, without reading them.
struct AreaPath {
  std::string area;
  std::optional<std::string> environment;
  std::optional<std::string> layout_rim;
  std::optional<std::filesystem::path> environment_rim;
  std::optional<std::filesystem::path> layout_rim_path;
};

/// Resolve path components, matching each component case-insensitively. The
/// returned path keeps the real casing so the port can open it on Linux.
[[nodiscard]] std::optional<std::filesystem::path> resolve_path_ci(
    const std::filesystem::path& base, std::span<const std::string> parts);

[[nodiscard]] AreaPath locate_area_files(const std::filesystem::path& root,
                                         const CampaignConfig& config,
                                         std::string_view area);

/// Check every area RIM reference against the installation, read-only.
struct CaseMatch {
  std::string kind;
  std::string reference;
  std::string path;
};

struct AreaValidation {
  std::size_t areas = 0;
  std::vector<std::string> missing_environment;
  std::vector<std::string> missing_layout;
  std::vector<CaseMatch> case_matches;
};

[[nodiscard]] AreaValidation validate_areas(const std::filesystem::path& root,
                                            const CampaignConfig& config);

/// Aggregate counts used by the command line ``--summary`` mode.
struct CampaignSummary {
  std::string entry_area;
  std::string entry_script;
  std::string display_name_en_us;
  std::size_t variables = 0;
  std::size_t rim_nodes = 0;
  std::size_t areas = 0;
  std::size_t environments = 0;
  std::size_t layout_rims = 0;
  std::vector<std::string> packages;
};

[[nodiscard]] CampaignSummary summarize(const CampaignConfig& config);

/// JSON documents used by ``dao-campaign`` and the Python comparer.
[[nodiscard]] std::string campaign_json(const CampaignConfig& config, bool pretty);
[[nodiscard]] std::string summary_json(const CampaignSummary& summary, bool pretty);
[[nodiscard]] std::string validation_json(const AreaValidation& validation, bool pretty);

}  // namespace dao::content
