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
                             PlotFlagQuery plot_flags)
    : dialog_(dialog), texts_(texts), owner_tag_(owner_tag),
      plot_flags_(std::move(plot_flags)), node_(start) {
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
  while (node_ < dialog_.lines.size() && seen.insert(node_).second) {
    const DialogLine& line = dialog_.lines[node_];
    choices_.clear();
    for (const std::uint32_t link : line.links) {
      if (link < dialog_.lines.size() &&
          dialog_line_available(dialog_.lines[link], plot_flags_)) {
        choices_.push_back(link);
      }
    }

    const std::string role = clean(line.speaker);
    speaker_ = role == "OWNER" && !owner_tag_.empty()
                   ? owner_tag_
                   : (role == "PLAYER" ? "player" : role);
    text_ = resolve_text(line, texts_);

    // A silent node with one link is a cue, not a line: step through it. A
    // node that carries a cut scene is staged even when it has no text, so
    // keep it as the current line for cut playback.
    if (text_.empty() && line.cut_kind.empty()) {
      if (choices_.size() == 1) {
        node_ = choices_.front();
        continue;
      }
      if (choices_.empty()) {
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
    const std::string resolved = resolve_text(dialog_.lines[index], texts_);
    texts.push_back(resolved.empty() ? "(continue)" : resolved);
  }
  return texts;
}

bool DialogSession::advance() {
  if (!active_ || choices_.size() > 1) {
    // More than one link is a player decision; it cannot be skipped.
    return false;
  }
  if (choices_.empty()) {
    active_ = false;
    return false;
  }
  node_ = choices_.front();
  settle();
  return active_;
}

bool DialogSession::choose(std::size_t index) {
  if (!active_ || index >= choices_.size()) {
    return false;
  }
  // Conversation::Advance(reply): the chosen node is a reply (speaker PLAYER);
  // it runs its action and is not shown as a line, then the first child line is
  // played. A reply with no children ends the conversation.
  const std::uint32_t reply = choices_[index];
  if (reply >= dialog_.lines.size()) {
    active_ = false;
    choices_.clear();
    return false;
  }
  const auto& links = dialog_.lines[reply].links;
  if (links.empty()) {
    active_ = false;
    choices_.clear();
    return false;
  }
  // Conversation::Advance(reply): FirstAvailable over the reply's children.
  for (const std::uint32_t child : links) {
    if (child < dialog_.lines.size() &&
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
