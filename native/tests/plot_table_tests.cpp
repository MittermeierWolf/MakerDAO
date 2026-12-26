// Hermetic plot table/state and VM plot routine tests (no install required).

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/ncs.hpp"
#include "dao/content/plot_table.hpp"
#include "dao/content/script_vm.hpp"
#include "test_support.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using dao::content::GameState;
using dao::content::Machine;
using dao::content::PlotAssist;
using dao::content::PlotDefinition;
using dao::content::PlotFlagDefinition;
using dao::content::PlotState;
using dao::content::PlotTable;
using dao::content::PlotTypeDefinition;
using dao::content::ValueKind;

Bytes from_hex(std::string_view text) {
  auto digit = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::runtime_error("bad hex");
  };
  Bytes bytes;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    bytes.push_back(static_cast<std::byte>((digit(text[i]) << 4) | digit(text[i + 1])));
  }
  return bytes;
}

std::shared_ptr<const PlotTable> make_table() {
  auto table = std::make_shared<PlotTable>();
  PlotDefinition plot;
  plot.guid = "TESTGUID0001";
  plot.resref = "test_plot";
  plot.name_strref = 4242;
  plot.priority = 1;
  plot.entry_type = 9;
  PlotFlagDefinition first;
  first.flag_id = 0;
  first.name = "FIRST_FLAG";
  first.reward_id = 17;
  PlotFlagDefinition high;
  high.flag_id = 129;
  high.name = "HIGH_FLAG";
  plot.flags = {first, high};
  table->entries["testguid0001"] = plot;
  table->by_resref["test_plot"] = "testguid0001";
  table->parsed_resources = 1;
  return table;
}

// GetPartyPlotFlag(object 0, "TESTGUID0001", 0)
constexpr std::string_view kGetPlotFlag =
    "4e43532056312e3042000000300403000000000405000c544553544755494430303031040600000000"
    "05000294032000";

// SetPartyPlotFlag(object 0, "TESTGUID0001", 0, 1)
constexpr std::string_view kSetPlotFlag =
    "4e43532056312e3042000000360403000000010403000000000405000c544553544755494430303031"
    "04060000000005000295042000";

// GetPlotResRef("TESTGUID0001")
constexpr std::string_view kPlotResRef =
    "4e43532056312e3042000000240405000c544553544755494430303031050002e6012000";

// GetPlotEntryName("TESTGUID0001")
constexpr std::string_view kPlotEntryName =
    "4e43532056312e3042000000240405000c54455354475549443030303105000299012000";

// GetPlotFlagName("TESTGUID0001", 0)
constexpr std::string_view kPlotFlagName =
    "4e43532056312e30420000002a0403000000000405000c544553544755494430303031050002e70220"
    "00";

// GetPlotRewardId("TESTGUID0001", 0)
constexpr std::string_view kPlotRewardId =
    "4e43532056312e30420000002a0403000000000405000c544553544755494430303031050000b50220"
    "00";

// GetPlotGUID("test_plot")
constexpr std::string_view kPlotGuid =
    "4e43532056312e30420000002104050009746573745f706c6f7405000355012000";

std::int64_t run_int(std::string_view hex, GameState state) {
  const Bytes bytes = from_hex(hex);
  const auto script = dao::content::read_ncs_bytes(bytes, "plot.ncs");
  Machine machine(script, {});
  machine.set_state(std::move(state));
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  const auto top = machine.top();
  CHECK(top.kind == ValueKind::integer);
  return top.integer;
}

std::string run_text(std::string_view hex, GameState state) {
  const Bytes bytes = from_hex(hex);
  const auto script = dao::content::read_ncs_bytes(bytes, "plot.ncs");
  Machine machine(script, {});
  machine.set_state(std::move(state));
  const auto result = machine.run(bytes);
  CHECK(result.halted == "retn");
  const auto top = machine.top();
  CHECK(top.kind == ValueKind::text);
  return top.text;
}

void test_plot_state_words_and_declarations() {
  auto state = std::make_shared<PlotState>(make_table());
  CHECK(!state->get_flag("testguid0001", 0));
  CHECK(state->set_flag("testguid0001", 0, true));
  CHECK(state->get_flag("TESTGUID0001", 0));
  CHECK(state->words["testguid0001"] == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
  CHECK(!state->set_flag("testguid0001", 5, true));
  CHECK(!state->set_flag("missing", 0, true));

  CHECK(!state->get_flag("testguid0001", 129));
  CHECK(!state->set_flag("testguid0001", 129, true));
  state->set_computed("TESTGUID0001", 129, true);
  CHECK(state->get_flag("testguid0001", 129));
  CHECK(state->words["testguid0001"] == (std::array<std::uint32_t, 4>{1, 0, 0, 0}));
}

// SetStoryPlot("STORYGUID")
constexpr std::string_view kSetStoryPlot =
    "4e43532056312e3042000000210405000953544f525947554944050002ee012000";

std::shared_ptr<const PlotTable> make_journal_table() {
  auto table = std::make_shared<PlotTable>();
  table->plot_types[3] = PlotTypeDefinition{3, "Codex - Creatures", true, false};
  table->plot_types[13] = PlotTypeDefinition{13, "Tutorial - Controls", true, true};
  auto add_plot = [&table](const std::string& guid, const std::string& resref,
                           std::int32_t entry_type, const std::string& name,
                           std::vector<PlotFlagDefinition> flags) {
    PlotDefinition plot;
    plot.guid = guid;
    plot.resref = resref;
    plot.name_strref = 7000;
    plot.name_text = name;
    plot.priority = 1;
    plot.entry_type = entry_type;
    plot.flags = std::move(flags);
    table->entries[guid] = plot;
    table->by_resref[resref] = guid;
  };
  PlotFlagDefinition story;
  story.flag_id = 0;
  story.name = "SHOW_STORY";
  story.journal_strref = 9001;
  story.journal_text = "Chapter One";
  add_plot("storyguid", "story_plot", 2, "Story", {story});
  PlotFlagDefinition start;
  start.flag_id = 0;
  start.name = "START_QUEST";
  start.journal_strref = 9002;
  start.journal_text = "Find the thing";
  start.area_location_tag = "area1";
  start.offer_id = "offer1";
  start.assists = {PlotAssist{"marker", true}};
  PlotFlagDefinition end;
  end.flag_id = 1;
  end.name = "END_QUEST";
  end.journal_strref = 9003;
  end.journal_text = "Done";
  end.ends_plot = true;
  add_plot("questguid", "quest_one", 1, "Test Quest", {start, end});
  PlotFlagDefinition codex;
  codex.flag_id = 0;
  codex.name = "SHOW_CODEX";
  codex.journal_strref = 9004;
  codex.journal_text = "Wolf codex";
  add_plot("codexguid", "codex_wolf", 3, "Wolf", {codex});
  PlotFlagDefinition tutorial;
  tutorial.flag_id = 0;
  tutorial.name = "SHOW_TUTORIAL";
  tutorial.journal_strref = 9005;
  tutorial.journal_text = "Press W";
  add_plot("tutorialguid", "tut_controls", 13, "Controls", {tutorial});
  return table;
}

void test_journal_and_codex_side_effects_of_plot_flags() {
  auto state = std::make_shared<PlotState>(make_journal_table());
  GameState game;
  game.plots = state;
  const Bytes story_bytes = from_hex(kSetStoryPlot);
  const auto story_script = dao::content::read_ncs_bytes(story_bytes, "story.ncs");
  Machine story_machine(story_script, {});
  story_machine.set_state(game);
  const auto story_result = story_machine.run(story_bytes);
  CHECK(story_result.halted == "retn");
  CHECK(state->journal.story_plot == "story_plot");

  CHECK(state->set_flag("STORYGUID", 0, true));
  CHECK(state->journal.story_text == "Chapter One");
  CHECK(state->journal.story_text_strref == 9001);

  CHECK(state->set_flag("QUESTGUID", 0, true));
  CHECK(state->journal.active.size() == 1);
  const auto& entry = state->journal.active.front();
  CHECK(entry.resref == "quest_one");
  CHECK(entry.title == "Test Quest");
  CHECK(entry.text == "Find the thing");
  CHECK(entry.area_tag == "area1");
  CHECK(entry.offer_id == "offer1");
  CHECK(state->journal.destinations.at("marker").count("questguid") == 1);
  CHECK(state->set_flag("QUESTGUID", 1, true));
  CHECK(state->journal.active.empty());
  CHECK(state->journal.completed.size() == 1);
  CHECK(state->journal.completed.front().text == "Done");
  CHECK(state->journal.completed.front().completed);

  CHECK(state->set_flag("CODEXGUID", 0, true));
  CHECK(state->set_flag("TUTORIALGUID", 0, true));
  CHECK(state->journal.codex.size() == 2);
  CHECK(state->journal.codex[0].resref == "codex_wolf");
  CHECK(state->journal.codex[0].text == "Wolf codex");
  CHECK(state->journal.codex[0].unread);
  CHECK(state->journal.codex[1].resref == "tut_controls");
  CHECK(!state->journal.codex[1].unread);
  CHECK(state->journal.unread_codex() == std::vector<std::string>{"codex_wolf"});
}

void test_journal_active_quest_and_read_actions() {
  auto state = std::make_shared<PlotState>(make_journal_table());
  state->journal.set_active_plot("quest_one");
  CHECK(state->journal.active_plot == "quest_one");
  CHECK(state->set_flag("QUESTGUID", 0, true));
  CHECK(state->journal.active.size() == 1);
  CHECK(state->journal.active[0].updated);
  state->journal.mark_all_quests_read();
  CHECK(!state->journal.active[0].updated);

  CHECK(state->set_flag("CODEXGUID", 0, true));
  CHECK(state->set_flag("TUTORIALGUID", 0, true));
  CHECK(state->journal.codex.size() == 2);
  CHECK(state->journal.codex[0].unread);
  state->journal.mark_codex_read("CODEX_WOLF");
  CHECK(!state->journal.codex[0].unread);
  CHECK(!state->journal.codex[0].updated);
  // Re-mark the entry unread so mark_all_codex_read has work to do.
  state->journal.codex[0].unread = true;
  state->journal.codex[0].updated = true;
  state->journal.mark_all_codex_read();
  CHECK(!state->journal.codex[0].unread);
  CHECK(!state->journal.codex[0].updated);
  CHECK(!state->journal.codex[1].unread);
}

void test_vm_party_plot_flag_routines() {
  GameState game;
  game.plots = std::make_shared<PlotState>(make_table());
  CHECK(run_int(kGetPlotFlag, game) == 0);
  const Bytes set_bytes = from_hex(kSetPlotFlag);
  const auto set_script = dao::content::read_ncs_bytes(set_bytes, "set_plot.ncs");
  Machine set_machine(set_script, {});
  set_machine.set_state(game);
  const auto set_result = set_machine.run(set_bytes);
  CHECK(set_result.halted == "retn");
  CHECK(set_machine.stack_depth() == 0);  // declared void
  CHECK(game.plot_flag("TESTGUID0001", 0));
  CHECK(run_int(kGetPlotFlag, game) == 1);
}

void test_vm_plot_metadata() {
  GameState game;
  game.plots = std::make_shared<PlotState>(make_table());
  CHECK(run_int(kPlotEntryName, game) == 4242);
  CHECK(run_text(kPlotResRef, game) == "test_plot");
  CHECK(run_text(kPlotGuid, game) == "TESTGUID0001");
  CHECK(run_text(kPlotFlagName, game) == "FIRST_FLAG");
  CHECK(run_int(kPlotRewardId, game) == 17);
}

void test_journal_text_lookup_and_conversation_records() {
  auto table = std::make_shared<PlotTable>();
  table->plot_types[1] = PlotTypeDefinition{1, "Quests", false, false};
  PlotDefinition quest;
  quest.guid = "QUESTLOOKUP";
  quest.resref = "lookup_quest";
  quest.entry_type = 1;
  quest.name_text = "Lookup Quest";
  PlotFlagDefinition flag0;
  flag0.flag_id = 0;
  flag0.name = "START";
  flag0.journal_strref = 7001;
  PlotFlagDefinition flag1;
  flag1.flag_id = 1;
  flag1.name = "UPDATE";
  flag1.journal_strref = 7002;
  quest.flags = {flag0, flag1};
  table->entries["questlookup"] = quest;
  table->by_resref[quest.resref] = "questlookup";
  PlotState state(table);
  // A strref that resolves empty in the talk table is not journal text
  // (PlotManager::SetPlotFlag gates entries on text.HasText()).
  state.journal.flag_text_lookup = [](std::uint32_t) { return false; };
  CHECK(state.set_flag("QUESTLOOKUP", 0, true));
  CHECK(state.journal.active.empty());
  state.journal.flag_text_lookup = [](std::uint32_t strref) { return strref == 7002; };
  CHECK(state.set_flag("QUESTLOOKUP", 1, true));
  CHECK(state.journal.active.size() == 1);
  CHECK(state.journal.active.front().text.empty());
  CHECK(state.journal.active.front().text_strref == 7002);

  // Conversation recording keeps at most 25 records, newest first.
  for (int index = 0; index < 27; ++index) {
    state.journal.begin_conversation_record();
  }
  CHECK(state.journal.conversations.size() == 25);
  state.journal.add_conversation_line(300, 301);
  state.journal.add_player_conversation_line(302);
  CHECK(state.journal.conversations.size() == 25);
  CHECK(state.journal.conversations.front().lines.size() == 2);
  CHECK(state.journal.conversations.front().lines[0].speaker == 300);
  CHECK(state.journal.conversations.front().lines[0].line == 301);
  CHECK(!state.journal.conversations.front().lines[0].is_player);
  CHECK(state.journal.conversations.front().lines[1].is_player);
  CHECK(state.journal.conversations.front().lines[1].speaker == 0);
}

}  // namespace

int main() {
  return dao::test::run("plot_table", [] {
    test_plot_state_words_and_declarations();
    test_journal_and_codex_side_effects_of_plot_flags();
    test_journal_active_quest_and_read_actions();
    test_journal_text_lookup_and_conversation_records();
    test_vm_party_plot_flag_routines();
    test_vm_plot_metadata();
  });
}
