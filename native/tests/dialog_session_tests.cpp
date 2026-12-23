// The conversation cursor: nodes, replies, and the silent cue nodes between them.
//
// Built on synthetic DialogFile values so no game data is needed.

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

}  // namespace

int main() {
  test_walks_past_silent_nodes();
  test_choice_is_required();
  test_choose_takes_a_reply();
  test_end_reply_finishes();
  test_talk_table_overrides_inline_text();
  test_empty_conversation_is_inactive();
  if (failures == 0) {
    std::printf("dialog session tests passed\n");
    return 0;
  }
  std::fprintf(stderr, "%d dialog session test(s) failed\n", failures);
  return 1;
}
