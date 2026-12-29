#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/dialog.hpp"

namespace dao::content {

/// Whether one plot flag is currently set, keyed by the conversation's plot GUID
/// (``.dlg`` line condition 12208: 12300 GUID and 12301 flag).
using PlotFlagQuery = std::function<bool(const std::string& guid, int flag)>;

/// ``Conversation::IsLineAvailable`` subset: plot condition (if any) and the
/// condition script (the only shipped one is ``zz_return_false``). Seen/used
/// tracking is not modelled here.
[[nodiscard]] bool dialog_line_available(const DialogLine& line,
                                         const PlotFlagQuery& plot_flags = {});

/// A conversation as the player walks it.
///
/// ``walk_dialog`` flattens a conversation into a linear report; playing it needs the
/// opposite: one node at a time, with the replies that node offers. A node with several
/// links is a point where the player picks, and nodes that carry no text (direction or
/// animation cues) are followed automatically so the player never sees an empty box.
class DialogSession {
 public:
  using LinePlayedCallback = std::function<void(std::uint32_t line_index)>;
  /// Optional text transform applied to every resolved line and reply, used by
  /// the viewer for talk-table name tokens such as ``<DogName/>``.
  using TokenResolver = std::function<std::string(std::string_view)>;
  DialogSession(const DialogFile& dialog, const std::map<std::uint32_t, std::string>& texts,
                std::uint32_t start = 0, std::string_view owner_tag = {},
                PlotFlagQuery plot_flags = {}, LinePlayedCallback line_played = {},
                TokenResolver token_resolver = {});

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
  void notify_line_played(std::uint32_t node) {
    if (line_played_ && node < dialog_.lines.size()) {
      line_played_(node);
    }
  }

  const DialogFile& dialog_;
  const std::map<std::uint32_t, std::string>& texts_;
  std::string owner_tag_;
  PlotFlagQuery plot_flags_;
  LinePlayedCallback line_played_;
  TokenResolver token_resolver_;
  std::uint32_t node_ = 0;
  bool active_ = false;
  std::string speaker_;
  std::string text_;
  std::vector<std::uint32_t> choices_;
};

}  // namespace dao::content
