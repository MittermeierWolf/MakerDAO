#include "dao/content/script_ldf.hpp"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/hash/fnv1a.hpp"

namespace dao::content {
namespace {

constexpr bool is_space(char character) {
  return character == ' ' || character == '\t';
}

[[nodiscard]] bool is_ident_start(char character) {
  const auto value = static_cast<unsigned char>(character);
  return std::isalpha(value) != 0 || character == '_';
}

[[nodiscard]] bool is_ident_body(char character) {
  const auto value = static_cast<unsigned char>(character);
  return std::isalnum(value) != 0 || character == '_';
}

void skip_spaces(std::string_view line, std::size_t& position) {
  while (position < line.size() && is_space(line[position])) {
    ++position;
  }
}

[[nodiscard]] std::string read_ident(std::string_view line, std::size_t& position) {
  if (position >= line.size() || !is_ident_start(line[position])) {
    return {};
  }
  const std::size_t start = position;
  while (position < line.size() && is_ident_body(line[position])) {
    ++position;
  }
  return std::string(line.substr(start, position - start));
}

[[nodiscard]] std::vector<std::string> split_parameters(std::string_view text) {
  std::vector<std::string> parameters;
  std::size_t start = 0;
  while (start <= text.size()) {
    std::size_t comma = text.find(',', start);
    if (comma == std::string_view::npos) {
      comma = text.size();
    }
    std::string_view part = text.substr(start, comma - start);
    std::size_t begin = 0;
    std::size_t end = part.size();
    while (begin < end && is_space(part[begin])) {
      ++begin;
    }
    while (end > begin && is_space(part[end - 1])) {
      --end;
    }
    if (end > begin) {
      parameters.emplace_back(part.substr(begin, end - begin));
    }
    if (comma == text.size()) {
      break;
    }
    start = comma + 1;
  }
  return parameters;
}

/// Reads ``= <digits> ;`` (with optional spaces) and returns the number, or a
/// negative sentinel when the line does not carry that shape.
[[nodiscard]] bool read_assignment(std::string_view line, std::size_t& position,
                                   std::uint32_t& value) {
  skip_spaces(line, position);
  if (position >= line.size() || line[position] != '=') {
    return false;
  }
  ++position;
  skip_spaces(line, position);
  const std::size_t start = position;
  std::uint64_t number = 0;
  while (position < line.size() && line[position] >= '0' && line[position] <= '9') {
    number = number * 10 + static_cast<std::uint64_t>(line[position] - '0');
    if (number > 0xFFFFFFFFULL) {
      return false;
    }
    ++position;
  }
  if (position == start) {
    return false;
  }
  skip_spaces(line, position);
  if (position >= line.size() || line[position] != ';') {
    return false;
  }
  value = static_cast<std::uint32_t>(number);
  return true;
}

}  // namespace

std::string ScriptAction::signature() const {
  std::string joined;
  for (const auto& parameter : parameters) {
    if (!joined.empty()) {
      joined += ", ";
    }
    joined += parameter;
  }
  return return_type + " " + name + "(" + joined + ")";
}

ActionTable parse_script_ldf(std::string_view text) {
  ActionTable actions;
  std::size_t line_start = 0;
  while (line_start <= text.size()) {
    std::size_t line_end = text.find('\n', line_start);
    if (line_end == std::string_view::npos) {
      line_end = text.size();
    }
    const std::string_view line = text.substr(line_start, line_end - line_start);
    line_start = line_end + 1;

    std::size_t position = 0;
    skip_spaces(line, position);
    const std::string type = read_ident(line, position);
    if (type.empty()) {
      continue;
    }
    if (position >= line.size() || !is_space(line[position])) {
      continue;
    }
    skip_spaces(line, position);
    const std::string name = read_ident(line, position);
    if (name.empty()) {
      continue;
    }
    // The declaration may put whitespace between the name and the parameter list.
    skip_spaces(line, position);
    if (position < line.size() && line[position] == '(') {
      const std::size_t close = line.find(')', position + 1);
      if (close == std::string_view::npos) {
        continue;
      }
      const auto parameters =
          split_parameters(line.substr(position + 1, close - position - 1));
      position = close + 1;
      std::uint32_t action_id = 0;
      if (!read_assignment(line, position, action_id)) {
        continue;
      }
      // Later declarations win, as in the oracle.
      ScriptAction action;
      action.action_id = action_id;
      action.name = name;
      action.return_type = type;
      action.parameters = parameters;
      actions[action_id] = std::move(action);
    }
  }
  if (actions.empty()) {
    throw ScriptLdfError("no action declarations found");
  }
  return actions;
}

ActionTable merge_definitions(const ActionTable& primary, const ActionTable& secondary) {
  ActionTable merged = primary;
  for (const auto& [action_id, action] : secondary) {
    merged.insert_or_assign(action_id, action);
  }
  // ``primary`` wins: re-apply it over anything the secondary supplied.
  for (const auto& [action_id, action] : primary) {
    merged[action_id] = action;
  }
  return merged;
}

std::uint64_t ldf_digest(const ActionTable& actions) {
  hash::Fnv1a64 hasher;
  auto mix = [&hasher](std::uint64_t number) { hasher.u64(number); };
  auto mix_text = [&mix](std::string_view text) {
    mix(text.size());
    for (const char character : text) {
      mix(static_cast<std::uint8_t>(character));
    }
  };

  mix(actions.size());
  for (const auto& [action_id, action] : actions) {
    mix(action_id);
    mix_text(action.name);
    mix_text(action.return_type);
    mix(action.parameters.size());
    for (const auto& parameter : action.parameters) {
      mix_text(parameter);
    }
  }
  return hasher.value();
}

}  // namespace dao::content
