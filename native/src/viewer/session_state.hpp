#pragma once
// New-game session-state carry between viewer passes (phase 59 follow-up):
// the intro-cut pass and the gameplay pass are separate viewer runs, so plot
// flag words and module-object locals written in one pass have to be handed to
// the next one without requiring a base save.
#include "dao/content/plot_table.hpp"
#include "dao/content/script_vm.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace dao::viewer {

struct SessionState {
  bool found = false;
  std::map<std::string, std::array<std::uint32_t, 4>> plot_words;
  std::map<std::string, dao::content::VariableValue> module_variables;
  /// Journal state that cannot be re-derived from the persisted plot words:
  /// conversation transcripts and read/unread marks.
  std::vector<dao::content::JournalConversation> conversations;
  std::vector<std::string> read_codex;
  std::vector<std::string> read_quests;
  std::string active_plot;
};

/// Reads a session-state file. A missing file yields an empty state; a corrupt
/// file is reported on stderr and treated as empty rather than aborting startup.
[[nodiscard]] SessionState read_session_state(const std::filesystem::path& path);

/// Writes the nonzero plot words and all module locals to a session-state file.
/// Returns false (with a message on stderr) if the file cannot be written.
[[nodiscard]] bool write_session_state(
    const std::filesystem::path& path, const dao::content::PlotState& plots,
    const std::map<std::string, dao::content::VariableValue>& module_variables);

}  // namespace dao::viewer
