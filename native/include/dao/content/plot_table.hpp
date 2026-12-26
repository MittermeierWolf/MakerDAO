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

/// One ``plottypes.gda`` row (journal entry type classification).
struct PlotTypeDefinition {
  std::int32_t type_id = 0;
  std::string name;
  bool is_codex = false;
  bool is_tutorial = false;

  [[nodiscard]] bool operator==(const PlotTypeDefinition&) const = default;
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
  std::map<std::int32_t, PlotTypeDefinition> plot_types;
  std::size_t parsed_resources = 0;
  std::size_t skipped_resources = 0;
  std::size_t skipped_protected = 0;
  std::size_t failed_resources = 0;

  [[nodiscard]] const PlotDefinition* find_guid(std::string_view guid) const;
  [[nodiscard]] const PlotDefinition* find_resref(std::string_view resref) const;

  /// Deterministic projection shared with ``compare_plot_table.py`` (and Python).
  [[nodiscard]] std::vector<std::string> canonical_lines() const;
};

struct JournalEntry {
  std::string resref;
  std::string title;
  std::uint32_t title_strref = 0;
  std::string text;
  std::uint32_t text_strref = 0;
  std::string parent_plot;
  std::string area_tag;
  std::string offer_id;
  std::string group_name;
  bool completed = false;
  bool updated = false;
};

struct CodexEntry {
  std::string resref;
  std::int32_t entry_type = 0;
  std::int32_t flag = 0;
  std::string text;
  std::uint32_t text_strref = 0;
  bool updated = false;
  bool unread = false;
};

/// Journal/codex side effects of PlotManager::SetPlotFlag / SetStoryPlot.
struct JournalState {
  std::vector<JournalEntry> active;
  std::vector<JournalEntry> completed;
  std::vector<CodexEntry> codex;
  std::map<std::string, std::set<std::string>> destinations;
  std::set<std::string> plot_groups;
  std::string story_plot;
  std::string story_text;
  std::uint32_t story_text_strref = 0;
  std::string active_plot;

  void set_active_plot(std::string resref);
  void mark_all_quests_read();
  void mark_all_codex_read();
  void mark_codex_read(std::string_view resref);
  void set_story_plot(std::string resref);
  void apply_flag(const PlotDefinition& definition, const PlotFlagDefinition& flag, bool old,
                  bool value, const std::map<std::int32_t, PlotTypeDefinition>& plot_types);
  [[nodiscard]] std::vector<std::string> unread_codex() const;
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
  /// ``SetStoryPlot`` records the plot resref whose story flag text is shown.
  [[nodiscard]] bool set_story_plot(std::string_view guid);
  void set_computed(std::string_view guid, std::int32_t flag, bool value);

  [[nodiscard]] static bool stored_bit(const std::array<std::uint32_t, 4>& words, int flag);
  static void set_stored_bit(std::array<std::uint32_t, 4>& words, int flag, bool value);

  std::map<std::string, std::array<std::uint32_t, 4>> words;
  std::map<std::string, std::set<std::int32_t>> computed;
  JournalState journal;

 private:
  std::shared_ptr<const PlotTable> table_;
};

}  // namespace dao::content
