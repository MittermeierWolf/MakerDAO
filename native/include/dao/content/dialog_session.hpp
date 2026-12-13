#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/dialog.hpp"

namespace dao::content {

/// A conversation as the player walks it.
///
/// ``walk_dialog`` flattens a conversation into a linear report; playing it needs the
/// opposite: one node at a time, with the replies that node offers. A node with several
/// links is a point where the player picks, and nodes that carry no text (direction or
/// animation cues) are followed automatically so the player never sees an empty box.
class DialogSession {
 public:
  DialogSession(const DialogFile& dialog, const std::map<std::uint32_t, std::string>& texts,
                std::uint32_t start = 0, std::string_view owner_tag = {});

  [[nodiscard]] bool active() const { return active_; }
  [[nodiscard]] std::uint32_t node() const { return node_; }
  [[nodiscard]] const std::string& speaker() const { return speaker_; }
  [[nodiscard]] const std::string& text() const { return text_; }
  /// Node indices the current node links to; more than one means the player chooses.
  [[nodiscard]] const std::vector<std::uint32_t>& choices() const { return choices_; }
  /// Text of each choice, resolved; empty strings become "(continue)".
  [[nodiscard]] std::vector<std::string> choice_texts() const;

  /// Follows the single link. Returns false when the conversation ended or a choice is
  /// pending (a choice must be made with ``choose``).
  bool advance();
  /// Takes choice ``index`` (0-based) and continues from there.
  bool choose(std::size_t index);

 private:
  /// Resolves the current node, following silent single-link nodes.
  void settle();

  const DialogFile& dialog_;
  const std::map<std::uint32_t, std::string>& texts_;
  std::string owner_tag_;
  std::uint32_t node_ = 0;
  bool active_ = false;
  std::string speaker_;
  std::string text_;
  std::vector<std::uint32_t> choices_;
};

}  // namespace dao::content
