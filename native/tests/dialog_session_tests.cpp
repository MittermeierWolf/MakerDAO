// The conversation cursor: nodes, replies, and the silent cue nodes between them.
//
// Built on synthetic DialogFile values so no game data is needed.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "dao/content/dialog_session.hpp"

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::fprintf(stderr, "FAIL %s\n", what.c_str());
    ++failures;
  }
}

void check_text(const std::string& actual, const std::string& expected,
                const std::string& what) {
  if (actual != expected) {
    std::fprintf(stderr, "FAIL %s (got \"%s\", wanted \"%s\")\n", what.c_str(), actual.c_str(),
                 expected.c_str());
    ++failures;
  }
}

dao::content::DialogLine line(std::string speaker, std::string text,
                              std::vector<std::uint32_t> links) {
  dao::content::DialogLine value;
  value.speaker = std::move(speaker);
  value.text = std::move(text);
  value.links = std::move(links);
  value.kind = value.speaker == "PLAYER" ? "RPLY" : "NTRY";
  return value;
}

/// A small graph: owner speaks, a silent cue node follows, then the player gets two
/// replies and each ends in a different owner line.
dao::content::DialogFile sample() {
  dao::content::DialogFile dialog;
  dialog.source = "sample";
  dialog.roots = {0};
  dialog.lines.push_back(line("OWNER", "You there!", {1}));        // 0
  dialog.lines.push_back(line("OWNER", "", {2}));                  // 1: cue, no text
  dialog.lines.push_back(line("OWNER", "Speak quickly.", {3, 4}));  // 2: two replies
  dialog.lines.push_back(line("PLAYER", "I need to see the lord.", {5}));  // 3
  dialog.lines.push_back(line("PLAYER", "Sorry to bother you.", {}));     // 4
  dialog.lines.push_back(line("OWNER", "This way.", {}));                  // 5
  return dialog;
}

void test_walks_past_silent_nodes() {
  const auto dialog = sample();
  const std::map<std::uint32_t, std::string> texts;
  dao::content::DialogSession session(dialog, texts, 0, "guard");
  check(session.active(), "session starts");
  check_text(session.speaker(), "guard", "OWNER is replaced by the creature's tag");
  check_text(session.text(), "You there!", "first line");

  // Node 1 has no text and one link, so it is stepped over rather than shown.
  check(session.advance(), "advance follows the cue");
  check_text(session.text(), "Speak quickly.", "silent node skipped");
  check(session.choices().size() == 2, "the node offers two replies");
}

void test_choice_is_required() {
  const auto dialog = sample();
  const std::map<std::uint32_t, std::string> texts;
  dao::content::DialogSession session(dialog, texts, 0, "guard");
  session.advance();
  check(!session.advance(), "advance refuses while a choice is pending");
  check_text(session.text(), "Speak quickly.", "the line stays on screen");
}

void test_choose_takes_a_reply() {
  const auto dialog = sample();
  const std::map<std::uint32_t, std::string> texts;
  dao::content::DialogSession session(dialog, texts, 0, "guard");
  session.advance();
  const auto choices = session.choice_texts();
  check(choices.size() == 2, "two reply texts");
  check_text(choices[0], "I need to see the lord.", "first reply text");

  check(session.choose(0), "choosing continues the conversation");
  check_text(session.speaker(), "guard", "the child line is the owner's");
  check_text(session.text(), "This way.", "the chosen reply leads straight to its child line");
  check(!session.advance(), "a node with no links ends the conversation");
  check(!session.active(), "session is finished");
}

void test_end_reply_finishes() {
  const auto dialog = sample();
  const std::map<std::uint32_t, std::string> texts;
  dao::content::DialogSession session(dialog, texts, 0, "guard");
  session.advance();
  check(!session.choose(1), "a reply without children ends the conversation");
  check(!session.active(), "session is finished after the exit reply");
}

void test_skipped_line_runs_action_and_auto_advances() {
  dao::content::DialogFile dialog;
  dialog.roots = {0};
  dialog.lines.push_back(line("OWNER", "Before", {1}));                 // 0
  dao::content::DialogLine skipped = line("OWNER", "Duplicate", {2});   // 1
  skipped.skip = true;
  skipped.cut_resref = "duplicate_cut";
  dialog.lines.push_back(skipped);
  dialog.lines.push_back(line("PLAYER", "", {3}));                      // 2 empty reply
  dialog.lines.push_back(line("OWNER", "After", {}));                   // 3
  const std::map<std::uint32_t, std::string> texts;
  std::vector<std::uint32_t> played;
  dao::content::DialogSession session(
      dialog, texts, 0, "guard", {},
      [&played](std::uint32_t node) { played.push_back(node); });
  check(session.active(), "session starts before the skipped node");
  check_text(session.text(), "Before", "first line is shown");
  check(session.advance(), "advance skips the ConversationLineSkip node");
  check_text(session.text(), "After", "the skipped line is never displayed");
  check(played.size() >= 2 && played[1] == 1,
        "skipped line action still ran through the played-node callback");
}

void test_talk_table_overrides_inline_text() {
  auto dialog = sample();
  dialog.lines[0].strref = 42;
  dialog.lines[0].text = "inline";
  std::map<std::uint32_t, std::string> texts;
  texts[42] = "from the talk table";
  dao::content::DialogSession session(dialog, texts, 0, {});
  check_text(session.text(), "from the talk table", "module talk table wins");
}

void test_empty_conversation_is_inactive() {
  dao::content::DialogFile dialog;
  const std::map<std::uint32_t, std::string> texts;
  dao::content::DialogSession session(dialog, texts, 0, {});
  check(!session.active(), "an empty conversation never becomes active");
}

/// Two gender replies (GEN_GENDER_FEMALE / GEN_GENDER_MALE plot flags) to the
/// same owner line: only the flag matching the hero is offered.
dao::content::DialogFile gender_dialog() {
  dao::content::DialogFile dialog;
  dialog.roots = {0};
  dialog.lines.push_back(line("OWNER", "Yes?", {1, 2}));
  dao::content::DialogLine son = line("PLAYER", "Your son is interested in me?", {3});
  son.condition_plot_guid = "64F06DB1ED4B49F18DF326A0B1C2D06C";
  son.condition_plot_flag = 259;
  dialog.lines.push_back(son);
  dao::content::DialogLine daughter = line("PLAYER", "Your daughter is interested in me?", {3});
  daughter.condition_plot_guid = "64F06DB1ED4B49F18DF326A0B1C2D06C";
  daughter.condition_plot_flag = 260;
  dialog.lines.push_back(daughter);
  dialog.lines.push_back(line("OWNER", "The topic has come up.", {}));
  return dialog;
}

void test_gender_plot_condition_filters_replies() {
  const auto dialog = gender_dialog();
  const std::map<std::uint32_t, std::string> texts;
  const auto male = [](const std::string&, int flag) { return flag == 260; };
  dao::content::DialogSession session(dialog, texts, 0, "howe", male);
  check(session.choices().size() == 1, "only the male reply is offered");
  check_text(session.choice_texts().front(), "Your daughter is interested in me?",
             "male hero sees the daughter option");
  check(session.choose(0), "the surviving reply continues");
  check_text(session.text(), "The topic has come up.", "child line after choosing");
}

void test_reply_node_routes_to_conditional_entry() {
  dao::content::DialogFile dialog;
  dialog.roots = {0};
  dialog.lines.push_back(line("OWNER", "Somebody is looking for recruits.", {1}));
  dialog.lines.push_back(line("PLAYER", "", {2, 3}));  // empty auto reply
  dao::content::DialogLine son = line("OWNER", "Your son is a candidate.", {});
  son.condition_plot_guid = "64F06DB1ED4B49F18DF326A0B1C2D06C";
  son.condition_plot_flag = 260;
  dialog.lines.push_back(son);
  dialog.lines.push_back(line("OWNER", "Your daughter is a candidate.", {}));
  const std::map<std::uint32_t, std::string> texts;
  const auto male = [](const std::string&, int flag) { return flag == 260; };
  dao::content::DialogSession m(dialog, texts, 0, "father", male);
  check(m.choices().size() == 1, "the empty reply is the only offered reply");
  check(m.advance(), "taking the empty reply selects a child entry");
  check(m.speaker() == "father", "the selected entry is the owner's line");
  check_text(m.text(), "Your son is a candidate.", "male hero selects the son entry");
  check(m.choices().empty(), "the selected entry is not a choice list");

  dao::content::DialogSession f(dialog, texts, 0, "father", {});
  check(f.advance(), "female hero advances through the same empty reply");
  check_text(f.text(), "Your daughter is a candidate.",
             "unconditional daughter entry is the fallback");
}

void test_condition_plot_test_false_and_scripts() {
  dao::content::DialogLine line_a;
  line_a.condition_plot_guid = "G";
  line_a.condition_plot_flag = 7;
  line_a.condition_plot_test = false;
  check(dao::content::dialog_line_available(line_a, {}), "unset flag satisfies expected=false");
  check(!dao::content::dialog_line_available(
            line_a, [](const std::string&, int) { return true; }),
        "set flag fails expected=false");
  line_a.condition_plot_test = true;
  line_a.condition_script = "zz_return_false";
  check(!dao::content::dialog_line_available(
            line_a, [](const std::string&, int) { return true; }),
        "zz_return_false condition script hides its line");
}

void test_line_played_callback_covers_replies() {
  const auto dialog = sample();
  const std::map<std::uint32_t, std::string> texts;
  std::vector<std::uint32_t> played;
  dao::content::DialogSession session(
      dialog, texts, 0, "guard", {},
      [&played](std::uint32_t node) { played.push_back(node); });
  check(!played.empty() && played.front() == 0, "entry line action runs when played");
  session.advance();
  check(session.choose(0), "choose takes reply node 3");
  check(std::find(played.begin(), played.end(), 3) != played.end(),
        "chosen RPLY action runs (Conversation::TakeReply)");
  check(played.back() == 5, "the child entry line action runs after the reply");
}

}  // namespace

int main() {
  test_walks_past_silent_nodes();
  test_choice_is_required();
  test_choose_takes_a_reply();
  test_end_reply_finishes();
  test_skipped_line_runs_action_and_auto_advances();
  test_talk_table_overrides_inline_text();
  test_empty_conversation_is_inactive();
  test_gender_plot_condition_filters_replies();
  test_reply_node_routes_to_conditional_entry();
  test_condition_plot_test_false_and_scripts();
  test_line_played_callback_covers_replies();
  if (failures == 0) {
    std::printf("dialog session tests passed\n");
    return 0;
  }
  std::fprintf(stderr, "%d dialog session test(s) failed\n", failures);
  return 1;
}
