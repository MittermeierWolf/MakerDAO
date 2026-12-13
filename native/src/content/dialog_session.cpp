#include "dao/content/dialog_session.hpp"

#include <algorithm>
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

DialogSession::DialogSession(const DialogFile& dialog,
                             const std::map<std::uint32_t, std::string>& texts,
                             std::uint32_t start, std::string_view owner_tag)
    : dialog_(dialog), texts_(texts), owner_tag_(owner_tag), node_(start) {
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
      if (link < dialog_.lines.size()) {
        choices_.push_back(link);
      }
    }

    const std::string role = clean(line.speaker);
    speaker_ = role == "OWNER" && !owner_tag_.empty()
                   ? owner_tag_
                   : (role == "PLAYER" ? "player" : role);
    text_ = resolve_text(line, texts_);

    // A silent node with one link is a cue, not a line: step through it.
    if (text_.empty() && choices_.size() == 1) {
      node_ = choices_.front();
      continue;
    }
    active_ = true;
    return;
  }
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
  node_ = choices_[index];
  settle();
  return active_;
}

}  // namespace dao::content
