#pragma once

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace dao::json {

/// Minimal streaming JSON writer shared by the native tools. It emits compact
/// JSON by default and indents by two spaces when ``pretty`` is set. Doubles
/// use the shortest round-trip representation; ``NaN`` and ``Infinity`` are
/// written the same way Python's ``json.dumps`` writes them.
class Writer {
 public:
  explicit Writer(bool pretty = false) : pretty_(pretty) {}

  [[nodiscard]] std::string take() { return std::move(out_); }

  void begin_object() { open('{'); }
  void end_object() { close('}'); }
  void begin_array() { open('['); }
  void end_array() { close(']'); }

  void key(std::string_view name) {
    before_item();
    write_quoted(name);
    out_ += pretty_ ? ": " : ":";
    after_key_ = true;
  }

  void value(std::string_view text) {
    before_item();
    write_quoted(text);
  }

  void value(std::int64_t number) {
    before_item();
    out_ += std::to_string(number);
  }

  void value(std::size_t number) {
    before_item();
    out_ += std::to_string(number);
  }

  void value(bool flag) {
    before_item();
    out_ += flag ? "true" : "false";
  }

  void value(double number) {
    before_item();
    out_ += format_double(number);
  }

  void null() {
    before_item();
    out_ += "null";
  }

  /// Insert already serialized JSON produced by another writer.
  void raw(std::string_view serialized) {
    before_item();
    out_ += serialized;
  }

  [[nodiscard]] static std::string format_double(double number) {
    if (std::isnan(number)) {
      return "NaN";
    }
    if (std::isinf(number)) {
      return number < 0 ? "-Infinity" : "Infinity";
    }
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
    if (result.ec != std::errc{}) {
      return "null";
    }
    std::string text(buffer.data(), result.ptr);
    if (text.find('.') == std::string::npos && text.find('e') == std::string::npos &&
        text.find('E') == std::string::npos) {
      text += ".0";
    }
    return text;
  }

 private:
  void open(char bracket) {
    before_item();
    out_ += bracket;
    stack_.push_back(0);
  }

  void close(char bracket) {
    const bool had_items = !stack_.empty() && stack_.back() > 0;
    if (!stack_.empty()) {
      stack_.pop_back();
    }
    if (pretty_ && had_items) {
      out_ += '\n';
      indent(stack_.size());
    }
    out_ += bracket;
  }

  void before_item() {
    if (after_key_) {
      after_key_ = false;
      return;
    }
    if (stack_.empty()) {
      return;
    }
    if (stack_.back() > 0) {
      out_ += ',';
    }
    ++stack_.back();
    if (pretty_) {
      out_ += '\n';
      indent(stack_.size());
    }
  }

  void indent(std::size_t depth) { out_.append(depth * 2, ' '); }

  void write_quoted(std::string_view text) {
    out_ += '"';
    for (const char character : text) {
      switch (character) {
        case '"':
          out_ += "\\\"";
          break;
        case '\\':
          out_ += "\\\\";
          break;
        case '\b':
          out_ += "\\b";
          break;
        case '\f':
          out_ += "\\f";
          break;
        case '\n':
          out_ += "\\n";
          break;
        case '\r':
          out_ += "\\r";
          break;
        case '\t':
          out_ += "\\t";
          break;
        default:
          if (static_cast<unsigned char>(character) < 0x20) {
            constexpr char digits[] = "0123456789abcdef";
            const auto value = static_cast<unsigned char>(character);
            out_ += "\\u00";
            out_ += digits[(value >> 4) & 0x0F];
            out_ += digits[value & 0x0F];
          } else {
            out_ += character;
          }
          break;
      }
    }
    out_ += '"';
  }

  std::string out_;
  std::vector<std::size_t> stack_;
  bool pretty_ = false;
  bool after_key_ = false;
};

}  // namespace dao::json
