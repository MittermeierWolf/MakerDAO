#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "dao/content/plot_table.hpp"
#include "viewer/area_events.hpp"
#include "viewer/session_state.hpp"
#include "test_support.hpp"

using dao::content::PlotState;
using dao::content::PlotTable;
using dao::content::VariableValue;
using dao::viewer::read_session_state;
using dao::viewer::write_session_state;

namespace {

void test_save_load_skips_area_load_events() {
  using dao::viewer::should_run_area_load_events;
  CHECK(should_run_area_load_events(false, false, true));
  CHECK(!should_run_area_load_events(true, false, true));
  CHECK(!should_run_area_load_events(false, true, true));
  CHECK(!should_run_area_load_events(false, false, false));
}

void test_session_state_round_trip() {
  const auto path = std::filesystem::path("session_state_test.dat");
  std::filesystem::remove(path);
  auto table = std::make_shared<PlotTable>();
  PlotState plots(table);
  plots.words["d5301cc1dcc14d9d9e555ad56c05c7a3"] = {8192, 0, 0, 0};
  plots.words["0123456789abcdef0123456789abcdef"] = {1, 2, 3, 4};
  plots.words["empty0000000000000000000000000000"] = {0, 0, 0, 0};
  std::map<std::string, VariableValue> locals;
  locals["CUTSCENE_SET_PLOT"] = VariableValue::from_text("");
  locals["PROBE"] = VariableValue::from_text("hello");
  locals["COUNT"] = VariableValue::from_int(-7);

  CHECK(write_session_state(path, plots, locals));
  const auto loaded = read_session_state(path);
  CHECK(loaded.found);
  CHECK(loaded.plot_words.size() == 2);
  CHECK(loaded.plot_words.at("d5301cc1dcc14d9d9e555ad56c05c7a3") ==
        (std::array<std::uint32_t, 4>{8192, 0, 0, 0}));
  CHECK(loaded.plot_words.at("0123456789abcdef0123456789abcdef") ==
        (std::array<std::uint32_t, 4>{1, 2, 3, 4}));
  CHECK(loaded.module_variables.size() == 3);
  CHECK(loaded.module_variables.at("CUTSCENE_SET_PLOT").is_text);
  CHECK(loaded.module_variables.at("CUTSCENE_SET_PLOT").text.empty());
  CHECK(loaded.module_variables.at("PROBE").is_text);
  CHECK(loaded.module_variables.at("PROBE").text == "hello");
  CHECK(!loaded.module_variables.at("COUNT").is_text);
  CHECK(loaded.module_variables.at("COUNT").integer == -7);

  // Journal read state, active plot, and conversation history persist too.
  plots.journal.active_plot = "bhn100pt_father";
  dao::content::JournalEntry read_quest;
  read_quest.resref = "bhn100pt_father";
  read_quest.updated = false;
  plots.journal.active.push_back(read_quest);
  dao::content::CodexEntry read_codex;
  read_codex.resref = "cod_cha_duncan";
  read_codex.unread = false;
  read_codex.updated = false;
  plots.journal.codex.push_back(read_codex);
  dao::content::JournalConversation conversation;
  conversation.lines.push_back(dao::content::JournalConversationLine{34243, 26080, false});
  conversation.lines.push_back(dao::content::JournalConversationLine{0, 26176, true});
  plots.journal.conversations.push_back(conversation);
  CHECK(write_session_state(path, plots, locals));
  const auto restored = read_session_state(path);
  CHECK(restored.found);
  CHECK(restored.active_plot == "bhn100pt_father");
  CHECK(restored.read_quests == std::vector<std::string>{"bhn100pt_father"});
  CHECK(restored.read_codex == std::vector<std::string>{"cod_cha_duncan"});
  CHECK(restored.conversations.size() == 1);
  CHECK(restored.conversations[0].lines.size() == 2);
  CHECK(restored.conversations[0].lines[0].speaker == 34243);
  CHECK(restored.conversations[0].lines[0].line == 26080);
  CHECK(!restored.conversations[0].lines[0].is_player);
  CHECK(restored.conversations[0].lines[1].is_player);

  std::filesystem::remove(path);
  const auto missing = read_session_state(path);
  CHECK(!missing.found);
  CHECK(missing.plot_words.empty());
}

}  // namespace

int main() {
  return dao::test::run("session_state", [] {
    test_save_load_skips_area_load_events();
    test_session_state_round_trip();
  });
}
