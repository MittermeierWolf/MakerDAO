#include "viewer/session_state.hpp"
#include "viewer/common.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>

namespace dao::viewer {

namespace {

constexpr const char* kHeader = "DAO_NEW_GAME_STATE 2";

std::string hex_encode(std::string_view text) {
  if (text.empty()) {
    return "-";
  }
  static constexpr char kHex[] = "0123456789abcdef";
  std::string encoded;
  encoded.reserve(text.size() * 2);
  for (const unsigned char c : text) {
    encoded.push_back(kHex[c >> 4]);
    encoded.push_back(kHex[c & 0x0F]);
  }
  return encoded;
}

bool hex_decode(std::string_view encoded, std::string& decoded) {
  if (encoded == "-") {
    decoded.clear();
    return true;
  }
  if (encoded.empty() || encoded.size() % 2 != 0) {
    return false;
  }
  auto nibble = [](unsigned char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  decoded.clear();
  decoded.reserve(encoded.size() / 2);
  for (std::size_t i = 0; i < encoded.size(); i += 2) {
    const int high = nibble(static_cast<unsigned char>(encoded[i]));
    const int low = nibble(static_cast<unsigned char>(encoded[i + 1]));
    if (high < 0 || low < 0) {
      return false;
    }
    decoded.push_back(static_cast<char>((high << 4) | low));
  }
  return true;
}

bool parse_u32(std::string_view token, std::uint32_t& value) {
  if (token.empty()) {
    return false;
  }
  std::uint64_t parsed = 0;
  for (const unsigned char c : token) {
    if (!std::isdigit(c)) {
      return false;
    }
    parsed = parsed * 10 + static_cast<std::uint64_t>(c - '0');
    if (parsed > 0xFFFFFFFFULL) {
      return false;
    }
  }
  value = static_cast<std::uint32_t>(parsed);
  return true;
}

}  // namespace

SessionState read_session_state(const std::filesystem::path& path) {
  SessionState state;
  if (path.empty()) {
    return state;
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return state;
  }
  state.found = true;
  std::string line;
  bool header_seen = false;
  while (std::getline(input, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
      line.pop_back();
    }
    if (line.empty()) {
      continue;
    }
    std::istringstream fields(line);
    std::string kind;
    fields >> kind;
    if (kind == "DAO_NEW_GAME_STATE") {
      header_seen = true;
      continue;
    }
    if (!header_seen) {
      std::cerr << "session state: " << path.string() << ": missing header\n";
      return SessionState{};
    }
    if (kind == "P") {
      std::string guid;
      std::array<std::uint32_t, 4> words{};
      if (!(fields >> guid) || !(fields >> words[0]) || !(fields >> words[1]) ||
          !(fields >> words[2]) || !(fields >> words[3])) {
        std::cerr << "session state: " << path.string() << ": malformed plot line\n";
        return SessionState{};
      }
      state.plot_words[lower_text(guid)] = words;
    } else if (kind == "I" || kind == "T") {
      std::string encoded_name;
      if (!(fields >> encoded_name)) {
        std::cerr << "session state: " << path.string() << ": malformed local line\n";
        return SessionState{};
      }
      std::string name;
      if (!hex_decode(encoded_name, name)) {
        std::cerr << "session state: " << path.string() << ": bad local name\n";
        return SessionState{};
      }
      if (kind == "I") {
        std::int64_t value = 0;
        if (!(fields >> value)) {
          std::cerr << "session state: " << path.string() << ": malformed integer local\n";
          return SessionState{};
        }
        state.module_variables[name] = dao::content::VariableValue::from_int(value);
      } else {
        std::string encoded_value;
        if (!(fields >> encoded_value)) {
          std::cerr << "session state: " << path.string() << ": malformed text local\n";
          return SessionState{};
        }
        std::string value;
        if (!hex_decode(encoded_value, value)) {
          std::cerr << "session state: " << path.string() << ": bad text local\n";
          return SessionState{};
        }
        state.module_variables[name] = dao::content::VariableValue::from_text(value);
      }
    } else if (kind == "C") {
      state.conversations.emplace_back();
    } else if (kind == "L") {
      std::int32_t speaker = 0;
      std::int32_t line = 0;
      std::int32_t flag = 0;
      if (!(fields >> speaker) || !(fields >> line) || !(fields >> flag)) {
        std::cerr << "session state: " << path.string() << ": malformed conversation line\n";
        return SessionState{};
      }
      if (state.conversations.empty()) {
        std::cerr << "session state: " << path.string()
                  << ": conversation line before conversation record\n";
        return SessionState{};
      }
      state.conversations.back().lines.push_back(dao::content::JournalConversationLine{
          static_cast<std::uint32_t>(speaker), static_cast<std::uint32_t>(line), flag != 0});
    } else if (kind == "A" || kind == "Q" || kind == "R") {
      std::string encoded_name;
      if (!(fields >> encoded_name)) {
        std::cerr << "session state: " << path.string() << ": malformed journal line\n";
        return SessionState{};
      }
      std::string name;
      if (!hex_decode(encoded_name, name)) {
        std::cerr << "session state: " << path.string() << ": bad journal name\n";
        return SessionState{};
      }
      if (kind == "A") {
        state.active_plot = name;
      } else if (kind == "Q") {
        state.read_quests.push_back(name);
      } else {
        state.read_codex.push_back(name);
      }
    } else {
      std::cerr << "session state: " << path.string() << ": unknown record '" << kind << "'\n";
      return SessionState{};
    }
  }
  if (!header_seen) {
    std::cerr << "session state: " << path.string() << ": missing header\n";
    return SessionState{};
  }
  return state;
}

bool write_session_state(
    const std::filesystem::path& path, const dao::content::PlotState& plots,
    const std::map<std::string, dao::content::VariableValue>& module_variables) {
  if (path.empty()) {
    return true;
  }
  std::error_code error;
  if (!path.parent_path().empty()) {
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      std::cerr << "session state: cannot create " << path.parent_path().string() << ": "
                << error.message() << '\n';
      return false;
    }
  }
  // Persistent temp path then rename so a reader never sees a half-written state.
  const std::filesystem::path temporary = path.string() + ".tmp";
  std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
  if (!output) {
    std::cerr << "session state: cannot write " << temporary.string() << '\n';
    return false;
  }
  output << kHeader << '\n';
  std::vector<std::string> plot_keys;
  plot_keys.reserve(plots.words.size());
  for (const auto& [guid, words] : plots.words) {
    if (words[0] != 0 || words[1] != 0 || words[2] != 0 || words[3] != 0) {
      plot_keys.push_back(guid);
    }
  }
  std::sort(plot_keys.begin(), plot_keys.end());
  for (const auto& guid : plot_keys) {
    const auto& words = plots.words.at(guid);
    output << "P " << guid << ' ' << words[0] << ' ' << words[1] << ' ' << words[2] << ' '
           << words[3] << '\n';
  }
  for (const auto& [name, value] : module_variables) {
    output << (value.is_text ? "T " : "I ") << hex_encode(name);
    if (value.is_text) {
      output << ' ' << hex_encode(value.text);
    } else {
      output << ' ' << value.integer;
    }
    output << '\n';
  }
  if (!plots.journal.active_plot.empty()) {
    output << "A " << hex_encode(plots.journal.active_plot) << '\n';
  }
  std::vector<std::string> read_quests;
  for (const auto& entry : plots.journal.active) {
    if (!entry.updated) {
      read_quests.push_back(entry.resref);
    }
  }
  std::sort(read_quests.begin(), read_quests.end());
  read_quests.erase(std::unique(read_quests.begin(), read_quests.end()), read_quests.end());
  for (const auto& name : read_quests) {
    output << "Q " << hex_encode(name) << '\n';
  }
  std::vector<std::string> read_codex;
  for (const auto& entry : plots.journal.codex) {
    if (!entry.updated && !entry.unread) {
      read_codex.push_back(entry.resref);
    }
  }
  std::sort(read_codex.begin(), read_codex.end());
  read_codex.erase(std::unique(read_codex.begin(), read_codex.end()), read_codex.end());
  for (const auto& name : read_codex) {
    output << "R " << hex_encode(name) << '\n';
  }
  for (const auto& conversation : plots.journal.conversations) {
    output << "C\n";
    for (const auto& line : conversation.lines) {
      output << "L " << line.speaker << ' ' << line.line << ' ' << (line.is_player ? 1 : 0) << '\n';
    }
  }
  output.close();
  if (!output) {
    std::cerr << "session state: failed writing " << temporary.string() << '\n';
    return false;
  }
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::cerr << "session state: cannot replace " << path.string() << ": " << error.message()
              << '\n';
    std::filesystem::remove(temporary, error);
    return false;
  }
  return true;
}

}  // namespace dao::viewer
