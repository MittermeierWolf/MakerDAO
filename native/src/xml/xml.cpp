#include "dao/xml/xml.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace dao::xml {
namespace {

[[nodiscard]] bool is_space(char character) noexcept {
  return character == ' ' || character == '\t' || character == '\n' || character == '\r';
}

void append_utf8(std::string& out, std::uint32_t code_point) {
  if (code_point <= 0x7F) {
    out.push_back(static_cast<char>(code_point));
  } else if (code_point <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point <= 0x10FFFF) {
    out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out.append("\xEF\xBF\xBD");
  }
}

[[nodiscard]] std::string decode_entities(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (std::size_t index = 0; index < raw.size(); ++index) {
    const char character = raw[index];
    if (character == '\r') {
      out.push_back('\n');
      if (index + 1 < raw.size() && raw[index + 1] == '\n') {
        ++index;
      }
      continue;
    }
    if (character != '&') {
      out.push_back(character);
      continue;
    }
    const auto semicolon = raw.find(';', index + 1);
    if (semicolon == std::string_view::npos) {
      out.push_back(character);
      continue;
    }
    const auto entity = raw.substr(index + 1, semicolon - index - 1);
    bool handled = true;
    if (entity == "amp") {
      out.push_back('&');
    } else if (entity == "lt") {
      out.push_back('<');
    } else if (entity == "gt") {
      out.push_back('>');
    } else if (entity == "quot") {
      out.push_back('"');
    } else if (entity == "apos") {
      out.push_back('\'');
    } else if (entity.size() > 1 && entity[0] == '#') {
      std::uint32_t value = 0;
      bool valid = true;
      std::size_t cursor = 1;
      unsigned base = 10;
      if (entity[1] == 'x' || entity[1] == 'X') {
        base = 16;
        cursor = 2;
      }
      if (cursor >= entity.size()) {
        valid = false;
      }
      for (; valid && cursor < entity.size(); ++cursor) {
        const char digit = entity[cursor];
        unsigned number = 0;
        if (digit >= '0' && digit <= '9') {
          number = static_cast<unsigned>(digit - '0');
        } else if (base == 16 && digit >= 'a' && digit <= 'f') {
          number = static_cast<unsigned>(digit - 'a' + 10);
        } else if (base == 16 && digit >= 'A' && digit <= 'F') {
          number = static_cast<unsigned>(digit - 'A' + 10);
        } else {
          valid = false;
          break;
        }
        if (value > (0x10FFFFU - number) / base) {
          valid = false;
          break;
        }
        value = value * base + number;
      }
      append_utf8(out, valid ? value : 0xFFFDU);
    } else {
      handled = false;
    }
    if (handled) {
      index = semicolon;
    } else {
      out.push_back(character);
    }
  }
  return out;
}

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  [[nodiscard]] Node document() {
    skip_prolog();
    if (at_end()) {
      throw XmlError("empty XML document");
    }
    if (peek() != '<') {
      throw XmlError("expected the root element");
    }
    Node root = element();
    skip_space();
    if (!at_end()) {
      throw XmlError("trailing content after the root element");
    }
    return root;
  }

 private:
  [[nodiscard]] bool at_end() const noexcept { return position_ >= text_.size(); }

  [[nodiscard]] char peek() const noexcept { return at_end() ? '\0' : text_[position_]; }

  [[nodiscard]] bool starts_with(std::string_view value) const noexcept {
    return text_.substr(position_, value.size()) == value;
  }

  void skip_space() noexcept {
    while (!at_end() && is_space(text_[position_])) {
      ++position_;
    }
  }

  void skip_until(std::string_view terminator) {
    const auto found = text_.find(terminator, position_);
    if (found == std::string_view::npos) {
      throw XmlError("unterminated XML construct");
    }
    position_ = found + terminator.size();
  }

  void skip_declaration() {
    // `<!...>`; skip quoted strings and an internal subset in brackets.
    ++position_;
    int brackets = 0;
    char quote = '\0';
    while (!at_end()) {
      const char character = text_[position_++];
      if (quote != '\0') {
        if (character == quote) {
          quote = '\0';
        }
      } else if (character == '"' || character == '\'') {
        quote = character;
      } else if (character == '[') {
        ++brackets;
      } else if (character == ']') {
        if (brackets > 0) {
          --brackets;
        }
      } else if (character == '>' && brackets == 0) {
        return;
      }
    }
    throw XmlError("unterminated XML declaration");
  }

  void skip_prolog() {
    for (;;) {
      skip_space();
      if (starts_with("<?")) {
        position_ += 2;
        skip_until("?>");
      } else if (starts_with("<!--")) {
        position_ += 4;
        skip_until("-->");
      } else if (starts_with("<!")) {
        skip_declaration();
      } else {
        return;
      }
    }
  }

  [[nodiscard]] std::string read_name() {
    const std::size_t start = position_;
    while (!at_end()) {
      const char character = text_[position_];
      if (is_space(character) || character == '/' || character == '>' || character == '=' ||
          character == '<') {
        break;
      }
      ++position_;
    }
    if (position_ == start) {
      throw XmlError("expected an element or attribute name");
    }
    return std::string(text_.substr(start, position_ - start));
  }

  [[nodiscard]] Node element() {
    if (peek() != '<') {
      throw XmlError("expected '<'");
    }
    ++position_;
    Node node;
    node.name = read_name();
    for (;;) {
      skip_space();
      if (at_end()) {
        throw XmlError("unterminated element <" + node.name + ">");
      }
      if (starts_with("/>")) {
        position_ += 2;
        return node;
      }
      if (peek() == '>') {
        ++position_;
        break;
      }
      std::string name = read_name();
      skip_space();
      if (peek() != '=') {
        throw XmlError("missing '=' after attribute " + name);
      }
      ++position_;
      skip_space();
      const char quote = peek();
      if (quote != '"' && quote != '\'') {
        throw XmlError("attribute " + name + " is not quoted");
      }
      ++position_;
      const auto end = text_.find(quote, position_);
      if (end == std::string_view::npos) {
        throw XmlError("unterminated attribute " + name);
      }
      node.attributes.emplace_back(std::move(name),
                                   decode_entities(text_.substr(position_, end - position_)));
      position_ = end + 1;
    }

    for (;;) {
      if (at_end()) {
        throw XmlError("unterminated element <" + node.name + ">");
      }
      if (starts_with("</")) {
        position_ += 2;
        const auto name = read_name();
        skip_space();
        if (peek() != '>') {
          throw XmlError("expected '>' after </" + name);
        }
        ++position_;
        if (name != node.name) {
          throw XmlError("mismatched </" + name + "> for <" + node.name + ">");
        }
        return node;
      }
      if (starts_with("<!--")) {
        position_ += 4;
        skip_until("-->");
        continue;
      }
      if (starts_with("<![CDATA[")) {
        position_ += 9;
        const auto end = text_.find("]]>", position_);
        if (end == std::string_view::npos) {
          throw XmlError("unterminated CDATA section");
        }
        node.text.append(text_.substr(position_, end - position_));
        position_ = end + 3;
        continue;
      }
      if (starts_with("<?")) {
        position_ += 2;
        skip_until("?>");
        continue;
      }
      if (starts_with("<!")) {
        skip_declaration();
        continue;
      }
      if (peek() == '<') {
        node.children.push_back(element());
        continue;
      }
      const auto next = text_.find('<', position_);
      const auto end = next == std::string_view::npos ? text_.size() : next;
      node.text.append(decode_entities(text_.substr(position_, end - position_)));
      position_ = end;
    }
  }

  std::string_view text_;
  std::size_t position_ = 0;
};

}  // namespace

const std::string* Node::attribute(std::string_view wanted) const noexcept {
  for (const auto& [key, value] : attributes) {
    if (key == wanted) {
      return &value;
    }
  }
  return nullptr;
}

const Node* Node::child(std::string_view wanted) const noexcept {
  for (const auto& item : children) {
    if (item.name == wanted) {
      return &item;
    }
  }
  return nullptr;
}

std::optional<std::string_view> Node::child_text(std::string_view wanted) const noexcept {
  const auto* item = child(wanted);
  if (item == nullptr) {
    return std::nullopt;
  }
  return std::string_view(item->text);
}

const Node* Node::find(std::string_view wanted) const noexcept {
  if (this->name == wanted) {
    return this;
  }
  for (const auto& item : children) {
    if (const auto* found = item.find(wanted); found != nullptr) {
      return found;
    }
  }
  return nullptr;
}

void Node::collect(std::string_view wanted, std::vector<const Node*>& out) const {
  if (this->name == wanted) {
    out.push_back(this);
  }
  for (const auto& item : children) {
    item.collect(wanted, out);
  }
}

Node parse(std::string_view text) {
  // Shop-shipped XML resources (e.g. chargenmorphcfg.xml) carry a UTF-8 BOM.
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB &&
      static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  return Parser(text).document();
}

Node parse(std::span<const std::byte> data) {
  return parse(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
}

}  // namespace dao::xml
