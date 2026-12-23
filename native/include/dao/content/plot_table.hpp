#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"

namespace dao::content {

/// One assist link of a plot flag (GFF4 ``PlotAssistList`` element).
struct PlotAssist {
  std::string tag;
  bool advances_plot = false;
};

/// One declared plot flag (GFF4 ``PlotFlags`` element).
struct PlotFlagDefinition {
  std::int32_t flag_id = -1;
  std::string name;
  std::int32_t reward_id = 0;
  std::uint32_t journal_strref = 0;
  std::string journal_text;
  bool ends_plot = false;
  bool multi_reward = false;
  std::string area_location_tag;
  std::string offer_id;
  std::vector<PlotAssist> assists;

  [[nodiscard]] bool operator==(const PlotFlagDefinition&) const = default;
};

/// One plot definition from a PLTS ``.plo`` resource.
struct PlotDefinition {
  std::string guid;
  std::string resref;
  std::uint32_t name_strref = 0;
  std::string name_text;
  std::string script;
  std::int32_t priority = 0;
  std::int32_t entry_type = 0;
  bool allow_pausing = false;
  std::array<std::uint32_t, 4> flags_words = {0, 0, 0, 0};
  std::vector<PlotFlagDefinition> flags;
  std::string journal_image;
  std::string parent_plot;
  std::string parent_plot_guid;

  [[nodiscard]] const PlotFlagDefinition* flag(std::int32_t flag_id) const;
};

/// Decode one PLTS ``.plo`` payload (one resource may carry several plots).
[[nodiscard]] std::vector<PlotDefinition> parse_plot_bytes(std::span<const std::byte> data,
                                                           std::string source = {});

/// Installation plot definitions, indexed by lowercase GUID and resref.
/// Mirrors the Python oracle's ``plot_table.PlotTable``.
class PlotTable {
 public:
  [[nodiscard]] static PlotTable load(const ResourceManager& manager);

  std::map<std::string, PlotDefinition> entries;
  std::map<std::string, std::string> by_resref;
  std::size_t parsed_resources = 0;
  std::size_t skipped_resources = 0;
  std::size_t skipped_protected = 0;
  std::size_t failed_resources = 0;

  [[nodiscard]] const PlotDefinition* find_guid(std::string_view guid) const;
  [[nodiscard]] const PlotDefinition* find_resref(std::string_view resref) const;

  /// Deterministic projection shared with ``compare_plot_table.py`` (and Python).
  [[nodiscard]] std::vector<std::string> canonical_lines() const;
};

/// Mutable plot flag state for one running game/save.  Plots keep four 32-bit
/// words per GUID exactly like ``PlotManager::PlotEntry::flags``; flags above
/// 127 are script-driven in the engine and answered here only when the host
/// supplies a computed value (never stored in save words).
class PlotState {
 public:
  explicit PlotState(std::shared_ptr<const PlotTable> table);

  [[nodiscard]] const PlotTable& table() const { return *table_; }
  [[nodiscard]] bool get_flag(std::string_view guid, std::int32_t flag) const;
  /// Set one declared persisted flag; returns false when unknown/not declared.
  [[nodiscard]] bool set_flag(std::string_view guid, std::int32_t flag, bool value);
  void set_computed(std::string_view guid, std::int32_t flag, bool value);

  [[nodiscard]] static bool stored_bit(const std::array<std::uint32_t, 4>& words, int flag);
  static void set_stored_bit(std::array<std::uint32_t, 4>& words, int flag, bool value);

  std::map<std::string, std::array<std::uint32_t, 4>> words;
  std::map<std::string, std::set<std::int32_t>> computed;

 private:
  std::shared_ptr<const PlotTable> table_;
};

}  // namespace dao::content
