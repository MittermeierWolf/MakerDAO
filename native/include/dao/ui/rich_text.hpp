#pragma once

// Rich-text parsing/wrapping for journal, codex and content descriptions.
// Dragon Age talk-table strings use custom markup: <emp>/<b>/<title>/
// <bodytitle> are bold, <desc>/<i>/<attrib>/<excerpt> are italic, <u> is
// underlined and <center> centers a paragraph. <summary> blocks are list
// summaries and are skipped in reading panes. The runtime renderer draws the
// styled spans with synthetic bold/italic/underline (the shipped GFX fonts have
// no separate bold/italic faces).

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/ui/font_face.hpp"

namespace dao::ui {

struct RichTextStyle {
  bool bold = false;
  bool italic = false;
  bool underline = false;
  bool center = false;
};

struct RichText {
  std::string plain;
  std::vector<RichTextStyle> styles;  // one style per byte of plain
};

struct RichTextSpan {
  std::string text;
  RichTextStyle style;
};

struct RichTextLine {
  std::vector<RichTextSpan> spans;
  bool center = false;
};

inline char rich_lower_ascii(char character) {
  return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                              : character;
}

inline std::string rich_lower_ascii(std::string_view value) {
  std::string result;
  result.reserve(value.size());
  for (const char character : value) {
    result.push_back(rich_lower_ascii(character));
  }
  return result;
}

inline RichText parse_rich_text(std::string_view source) {
  RichText result;
  result.plain.reserve(source.size());
  result.styles.reserve(source.size());
  int bold_depth = 0;
  int italic_depth = 0;
  int underline_depth = 0;
  int center_depth = 0;
  const auto current_style = [&]() {
    RichTextStyle style;
    style.bold = bold_depth > 0;
    style.italic = italic_depth > 0;
    style.underline = underline_depth > 0;
    style.center = center_depth > 0;
    return style;
  };
  const auto push_character = [&](char character) {
    result.plain.push_back(character);
    result.styles.push_back(current_style());
  };
  for (std::size_t index = 0; index < source.size(); ++index) {
    const char character = source[index];
    if (character == '<') {
      const std::size_t close = source.find('>', index + 1);
      if (close == std::string_view::npos) {
        break;
      }
      std::string_view tag = source.substr(index + 1, close - index - 1);
      std::string_view name = tag;
      bool closing = false;
      if (!name.empty() && name.front() == '/') {
        closing = true;
        name.remove_prefix(1);
      }
      while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) {
        name.remove_prefix(1);
      }
      std::size_t name_end = 0;
      while (name_end < name.size() && name[name_end] != ' ' && name[name_end] != '\t' &&
             name[name_end] != '/' && name[name_end] != '\r' && name[name_end] != '\n') {
        ++name_end;
      }
      const std::string tag_name = rich_lower_ascii(name.substr(0, name_end));
      if (!closing && tag_name == "summary") {
        const std::string remainder = rich_lower_ascii(source.substr(close + 1));
        const std::size_t summary_close = remainder.find("</summary>");
        if (summary_close != std::string::npos) {
          index = close + 1 + summary_close + 9;
          continue;
        }
      }
      const bool self_closing = !name.empty() && name.back() == '/';
      const auto adjust = [&](int& depth) {
        if (closing) {
          if (depth > 0) {
            --depth;
          }
        } else if (!self_closing) {
          ++depth;
        }
      };
      if (tag_name == "emp" || tag_name == "b" || tag_name == "title" || tag_name == "bodytitle" ||
          tag_name == "strong") {
        adjust(bold_depth);
      } else if (tag_name == "desc" || tag_name == "i" || tag_name == "attrib" ||
                 tag_name == "excerpt" || tag_name == "em") {
        adjust(italic_depth);
      } else if (tag_name == "u" || tag_name == "underline") {
        adjust(underline_depth);
      } else if (tag_name == "center") {
        adjust(center_depth);
      }
      index = close;
      continue;
    }
    if (character == '\r') {
      continue;
    }
    if (character == '\t') {
      push_character(' ');
      continue;
    }
    if (character == '&') {
      const std::string_view rest = source.substr(index);
      if (rest.starts_with("&lt;")) {
        push_character('<');
        index += 3;
        continue;
      }
      if (rest.starts_with("&gt;")) {
        push_character('>');
        index += 3;
        continue;
      }
      if (rest.starts_with("&amp;")) {
        push_character('&');
        index += 4;
        continue;
      }
      if (rest.starts_with("&quot;")) {
        push_character('"');
        index += 5;
        continue;
      }
      if (rest.starts_with("&apos;")) {
        push_character('\'');
        index += 5;
        continue;
      }
    }
    push_character(character);
  }
  return result;
}

inline std::string strip_rich_markup(std::string_view source) {
  return parse_rich_text(source).plain;
}

inline void rich_append_run(std::vector<RichTextSpan>& spans, std::string_view text,
                            const RichTextStyle& style) {
  if (text.empty()) {
    return;
  }
  if (!spans.empty()) {
    RichTextStyle previous = spans.back().style;
    if (previous.bold == style.bold && previous.italic == style.italic &&
        previous.underline == style.underline && previous.center == style.center) {
      spans.back().text.append(text);
      return;
    }
  }
  RichTextSpan span;
  span.text = std::string(text);
  span.style = style;
  spans.push_back(std::move(span));
}

inline std::vector<RichTextLine> wrap_rich_text(const FontFace& face, const RichText& rich,
                                                int max_width) {
  std::vector<RichTextLine> lines;
  const std::string_view plain(rich.plain);
  const auto style_at = [&](std::size_t index) {
    RichTextStyle style;
    if (index < rich.styles.size()) {
      style = rich.styles[index];
    }
    return style;
  };
  const auto emit_line = [&](const std::vector<std::pair<std::size_t, std::size_t>>& words) {
    RichTextLine line;
    bool center = false;
    for (std::size_t word_index = 0; word_index < words.size(); ++word_index) {
      if (word_index > 0) {
        rich_append_run(line.spans, " ", RichTextStyle{});
      }
      const auto [begin, end] = words[word_index];
      std::size_t run_start = begin;
      while (run_start < end) {
        const RichTextStyle style = style_at(run_start);
        if (style.center) {
          center = true;
        }
        std::size_t run_end = run_start + 1;
        while (run_end < end) {
          const RichTextStyle next = style_at(run_end);
          if (next.bold != style.bold || next.italic != style.italic ||
              next.underline != style.underline || next.center != style.center) {
            break;
          }
          ++run_end;
        }
        rich_append_run(line.spans, plain.substr(run_start, run_end - run_start), style);
        run_start = run_end;
      }
    }
    line.center = center;
    lines.push_back(std::move(line));
  };

  std::size_t line_start = 0;
  while (line_start <= plain.size()) {
    const std::size_t newline = plain.find('\n', line_start);
    const std::size_t paragraph_end = newline == std::string_view::npos ? plain.size() : newline;
    std::vector<std::pair<std::size_t, std::size_t>> words;
    std::size_t position = line_start;
    while (position < paragraph_end) {
      while (position < paragraph_end && plain[position] == ' ') {
        ++position;
      }
      std::size_t end = position;
      while (end < paragraph_end && plain[end] != ' ') {
        ++end;
      }
      if (end > position) {
        words.emplace_back(position, end);
      }
      position = end;
    }
    if (words.empty()) {
      lines.push_back(RichTextLine{});
    } else {
      std::vector<std::pair<std::size_t, std::size_t>> current;
      std::string current_text;
      for (const auto& word : words) {
        const std::string word_text(plain.substr(word.first, word.second - word.first));
        const std::string candidate =
            current_text.empty() ? word_text : current_text + " " + word_text;
        if (!current.empty() && face.text_width(candidate) > max_width) {
          emit_line(current);
          current.clear();
          current_text.clear();
        }
        current.push_back(word);
        current_text = current.size() == 1 ? word_text : current_text + " " + word_text;
      }
      if (!current.empty()) {
        emit_line(current);
      }
    }
    if (newline == std::string_view::npos) {
      break;
    }
    line_start = newline + 1;
  }
  return lines;
}

inline int rich_line_width(const FontFace& face, const RichTextLine& line) {
  int width = 0;
  for (const auto& span : line.spans) {
    width += face.text_width(span.text);
  }
  return width;
}

}  // namespace dao::ui
