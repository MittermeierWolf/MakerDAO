#include "dao/content/dialog_session.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>

namespace dao::content {
namespace {

/// Strips the NUL padding the payload carries and trailing whitespace.
std::string clean(std::string text) {
  std::string cleaned;
  cleaned.reserve(text.size());
  for (const char character : text) {
    if (character != '\0') {
      cleaned.push_back(character);
    }
  }
  while (!cleaned.empty() &&
         (cleaned.back() == ' ' || cleaned.back() == '\n' || cleaned.back() == '\r')) {
    cleaned.pop_back();
  }
  return cleaned;
}

}  // namespace

bool dialog_line_available(const DialogLine& line, const PlotFlagQuery& plot_flags) {
  if (!line.condition_script.empty()) {
    std::string script = line.condition_script;
    for (char& character : script) {
      character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (script == "zz_return_false") {
      return false;
    }
  }
  if (!line.condition_plot_guid.empty()) {
    const bool active = plot_flags ? plot_flags(line.condition_plot_guid,
                                                line.condition_plot_flag)
                                   : false;
    if (active != line.condition_plot_test) {
      return false;
    }
  }
  return true;
}

DialogSession::DialogSession(const DialogFile& dialog,
                             const std::map<std::uint32_t, std::string>& texts,
                             std::uint32_t start, std::string_view owner_tag,
                             PlotFlagQuery plot_flags, LinePlayedCallback line_played,
                             TokenResolver token_resolver)
    : dialog_(dialog), texts_(texts), owner_tag_(owner_tag),
      plot_flags_(std::move(plot_flags)), line_played_(std::move(line_played)),
      token_resolver_(std::move(token_resolver)), node_(start) {
  settle();
}

namespace {

/// Resolves one node's text: the module talk table first, the node's own inline text
/// second (a few conversations carry it directly).
std::string resolve_text(const DialogLine& line,
                         const std::map<std::uint32_t, std::string>& texts) {
  if (line.strref != 0) {
    const auto found = texts.find(line.strref);
    if (found != texts.end()) {
      const std::string cleaned = clean(found->second);
      if (!cleaned.empty()) {
        return cleaned;
      }
    }
  }
  return clean(line.text);
}

}  // namespace

void DialogSession::settle() {
  std::set<std::uint32_t> seen;
  constexpr std::uint32_t kNoChild = 0xFFFFFFFFu;
  while (node_ < dialog_.lines.size() && seen.insert(node_).second) {
    const DialogLine& line = dialog_.lines[node_];

    // A reply node (RPLY) is never shown: Conversation::Advance(reply) takes
    // its first available entry child (FirstAvailable) and plays that line.
    if (line.kind == "RPLY") {
      std::uint32_t next = kNoChild;
      for (const std::uint32_t link : line.links) {
        if (link < dialog_.lines.size() && dialog_.lines[link].kind != "RPLY" &&
            dialog_line_available(dialog_.lines[link], plot_flags_)) {
          next = link;
          break;
        }
      }
      if (next == kNoChild) {
        break;
      }
      node_ = next;
      continue;
    }
    // Conversation::PlayLine runs the line action once as the entry line is
    // played; reply actions run in advance/choose below (TakeReply).
    notify_line_played(node_);

    // ConversationLineSkip (12214): a skipped line's action still runs, but
    // the line is never shown and its cut is not played. OfferReplies
    // auto-advances through the first empty reply (Advance(firstEmpty)), which
    // is how the bhn100cr_father line 63 duplicate of Howe's 26081 inside
    // 26080.cut stays silent.
    if (line.skip) {
      std::uint32_t first_empty = kNoChild;
      bool has_visible_reply = false;
      for (const std::uint32_t link : line.links) {
        if (link >= dialog_.lines.size() || dialog_.lines[link].kind != "RPLY") {
          continue;
        }
        if (!dialog_line_available(dialog_.lines[link], plot_flags_)) {
          continue;
        }
        if (resolve_text(dialog_.lines[link], texts_).empty()) {
          if (first_empty == kNoChild) {
            first_empty = link;
          }
        } else {
          has_visible_reply = true;
        }
      }
      if (!has_visible_reply && first_empty != kNoChild) {
        notify_line_played(first_empty);
        node_ = first_empty;
        continue;
      }
      if (!has_visible_reply) {
        std::uint32_t next = kNoChild;
        for (const std::uint32_t link : line.links) {
          if (link < dialog_.lines.size() && dialog_.lines[link].kind != "RPLY" &&
              dialog_line_available(dialog_.lines[link], plot_flags_)) {
            next = link;
            break;
          }
        }
        if (next != kNoChild) {
          node_ = next;
          continue;
        }
        break;
      }
    }

    // Conversation::OfferReplies on a spoken entry line (NTRY): available
    // reply children with non-empty text are offered; an empty reply is kept
    // as firstEmpty and only offered when no non-empty reply exists.
    choices_.clear();
    std::uint32_t first_empty = kNoChild;
    for (const std::uint32_t link : line.links) {
      if (link >= dialog_.lines.size()) {
        continue;
      }
      const DialogLine& child = dialog_.lines[link];
      if (!dialog_line_available(child, plot_flags_)) {
        continue;
      }
      if (child.kind == "RPLY") {
        if (resolve_text(child, texts_).empty()) {
          if (first_empty == kNoChild) {
            first_empty = link;
          }
        } else {
          choices_.push_back(link);
        }
      }
    }
    if (choices_.empty() && first_empty != kNoChild) {
      choices_.push_back(first_empty);
    }

    const std::string role = clean(line.speaker);
    speaker_ = role == "OWNER" && !owner_tag_.empty()
                   ? owner_tag_
                   : (role == "PLAYER" ? "player" : role);
    text_ = resolve_text(line, texts_);
    if (token_resolver_ && !text_.empty()) {
      text_ = token_resolver_(text_);
    }

    // A silent node with no cut is a cue: PlayLine passes it and Advance(-1)
    // follows its first available direct entry child. If it only routes
    // through an empty reply, settle that reply first (which selects its child).
    if (text_.empty() && line.cut_kind.empty()) {
      if (choices_.size() == 1) {
        const DialogLine& choice = dialog_.lines[choices_.front()];
        if (choice.kind == "RPLY" && resolve_text(choice, texts_).empty()) {
          node_ = choices_.front();
          continue;
        }
      }
      if (choices_.empty()) {
        std::uint32_t next = kNoChild;
        for (const std::uint32_t link : line.links) {
          if (link < dialog_.lines.size() && dialog_.lines[link].kind != "RPLY" &&
              dialog_line_available(dialog_.lines[link], plot_flags_)) {
            next = link;
            break;
          }
        }
        if (next != kNoChild) {
          node_ = next;
          continue;
        }
        // Silent exit node (a reply with no children / final empty node).
        break;
      }
    }
    active_ = true;
    return;
  }
  node_ = dialog_.lines.size();
  active_ = false;
  choices_.clear();
}

std::vector<std::string> DialogSession::choice_texts() const {
  std::vector<std::string> texts;
  texts.reserve(choices_.size());
  for (const std::uint32_t index : choices_) {
    std::string resolved = resolve_text(dialog_.lines[index], texts_);
    if (token_resolver_ && !resolved.empty()) {
      resolved = token_resolver_(resolved);
    }
    texts.push_back(resolved.empty() ? "(continue)" : resolved);
  }
  return texts;
}

bool DialogSession::advance() {
  if (!active_ || choices_.size() > 1) {
    // More than one link is a player decision; it cannot be skipped.
    return false;
  }
  constexpr std::uint32_t kNoChild = 0xFFFFFFFFu;
  if (choices_.size() == 1) {
    // TakeReply(0): the single offered reply (possibly empty) is taken and
    // its action runs before its first available child line is played.
    notify_line_played(choices_.front());
    node_ = choices_.front();
    settle();
    return active_;
  }
  // No reply nodes: Conversation::Advance(-1) follows the first available
  // direct entry child of the current line.
  if (node_ < dialog_.lines.size()) {
    const DialogLine& line = dialog_.lines[node_];
    std::uint32_t next = kNoChild;
    for (const std::uint32_t link : line.links) {
      if (link < dialog_.lines.size() && dialog_.lines[link].kind != "RPLY" &&
          dialog_line_available(dialog_.lines[link], plot_flags_)) {
        next = link;
        break;
      }
    }
    if (next != kNoChild) {
      node_ = next;
      settle();
      return active_;
    }
  }
  active_ = false;
  choices_.clear();
  return false;
}

bool DialogSession::choose(std::size_t index) {
  if (!active_ || index >= choices_.size()) {
    return false;
  }
  // Conversation::Advance(reply): the chosen RPLY node is not shown as a line;
  // it runs its action and first available child entry is played. A reply with
  // no available child ends the conversation.
  const std::uint32_t reply = choices_[index];
  if (reply >= dialog_.lines.size()) {
    active_ = false;
    choices_.clear();
    return false;
  }
  notify_line_played(reply);
  const auto& links = dialog_.lines[reply].links;
  for (const std::uint32_t child : links) {
    if (child < dialog_.lines.size() && dialog_.lines[child].kind != "RPLY" &&
        dialog_line_available(dialog_.lines[child], plot_flags_)) {
      node_ = child;
      settle();
      return active_;
    }
  }
  active_ = false;
  choices_.clear();
  return false;
}

}  // namespace dao::content
