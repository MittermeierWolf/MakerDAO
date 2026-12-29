#pragma once

#include <functional>
#include <optional>
#include <string>

#include "dao/content/catalog.hpp"
#include "dao/content/plot_table.hpp"
#include "dao/content/savegame.hpp"
#include "dao/ui/journal_menu.hpp"
#include "viewer/dialogue.hpp"

namespace dao::viewer {

struct JournalMenuModelInput {
  const dao::content::PlotState* plot_state = nullptr;
  const dao::content::PlotTable* plot_table = nullptr;
  const std::optional<dao::content::SaveGame>* loaded_save = nullptr;
  const TalkTexts* texts = nullptr;
  const dao::content::ContentCatalog* content_catalog = nullptr;
  std::string player_name;
  /// ``CCParty::dogName`` for ``<DogName/>`` substitutions; empty falls back to "Dog".
  std::string dog_name;
};

/// Populate the journal list model from the running plot/journal state, the
/// plot table (codex index totals), the loaded save (conversation history) and
/// the local talk table.
void build_journal_menu_state(dao::ui::JournalMenuState& state, const JournalMenuModelInput& input);

struct JournalMenuOpsState {
  dao::ui::JournalMenuState& state;
  dao::content::PlotState& plot_state;
  const dao::content::PlotTable& plot_table;
  const std::optional<dao::content::SaveGame>& loaded_save;
  std::function<const TalkTexts&()> load_texts;
  std::string player_name;
  const dao::content::ContentCatalog* content_catalog = nullptr;
  std::string dog_name;
};

/// Build the journal state from the current runtime model (called when J opens
/// the journal).
void journal_open(JournalMenuOpsState& ops);

/// "Make Active" on Current Quests.
void journal_make_active(JournalMenuOpsState& ops);

/// "Mark All as Read" on Current Quests.
void journal_mark_all_quests_read(JournalMenuOpsState& ops);

/// "Mark All as Read" on Codex Index.
void journal_mark_all_codex_read(JournalMenuOpsState& ops);

/// Selecting a codex entry marks it read.
void journal_mark_selected_codex_read(JournalMenuOpsState& ops);

}  // namespace dao::viewer
