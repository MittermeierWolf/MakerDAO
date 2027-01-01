#include "dao/content/mod_stack.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "dao/platform/platform.hpp"

namespace dao::content {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] bool is_space(unsigned char character) {
  return character == ' ' || character == '\t' || character == '\r' || character == '\n' ||
         character == '\f' || character == '\v';
}

[[nodiscard]] std::string trim(std::string_view text) {
  std::size_t start = 0;
  while (start < text.size() && is_space(static_cast<unsigned char>(text[start]))) {
    ++start;
  }
  std::size_t end = text.size();
  while (end > start && is_space(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return std::string(text.substr(start, end - start));
}

[[nodiscard]] fs::path normalize_absolute(const fs::path& path) {
  std::error_code error;
  const auto expanded = dao::platform::expand_user_path(path);
  const auto absolute = fs::absolute(expanded, error);
  if (error) {
    return expanded;
  }
  const auto canonical = fs::weakly_canonical(absolute, error);
  return error ? absolute : canonical;
}

[[nodiscard]] std::string read_text(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("could not read " + path.string());
  }
  std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  return text;
}

[[nodiscard]] bool starts_with_drive(const std::string& text) {
  return text.size() >= 3 && std::isalpha(static_cast<unsigned char>(text[0])) != 0 &&
         text[1] == ':' && (text[2] == '/' || text[2] == '\\');
}

[[nodiscard]] std::string replace_base_token(const std::string& text, const fs::path& base) {
  static constexpr std::string_view kToken = "%base_dir%";
  const auto replacement = base.generic_string();
  std::string output;
  output.reserve(text.size());
  std::size_t index = 0;
  while (index < text.size()) {
    bool matched = index + kToken.size() <= text.size();
    for (std::size_t offset = 0; matched && offset < kToken.size(); ++offset) {
      const auto character = static_cast<unsigned char>(text[index + offset]);
      if (static_cast<char>(std::tolower(character)) != kToken[offset]) {
        matched = false;
      }
    }
    if (matched) {
      output += replacement;
      index += kToken.size();
    } else {
      output.push_back(text[index]);
      ++index;
    }
  }
  return output;
}

[[nodiscard]] fs::path resolve_path_setting(const std::string& raw, const fs::path& base_directory,
                                            const fs::path& fallback, std::string_view key,
                                            std::vector<std::string>& warnings) {
  const auto text = trim(raw);
  if (text.empty()) {
    return fallback;
  }
  auto expanded = replace_base_token(text, base_directory);
  std::replace(expanded.begin(), expanded.end(), '\\', '/');
  const fs::path candidate(expanded);
  if (starts_with_drive(expanded) && !candidate.is_absolute()) {
    warnings.push_back("ignoring foreign path setting " + std::string(key) + ": " + text);
    return fallback;
  }
  if (candidate.is_absolute()) {
    return candidate;
  }
  return base_directory / candidate;
}

[[nodiscard]] std::map<std::pair<std::string, std::string>, std::string> parse_ini(
    const std::string& text) {
  std::map<std::pair<std::string, std::string>, std::string> settings;
  std::string section;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto newline = text.find('\n', start);
    const auto end = newline == std::string::npos ? text.size() : newline;
    const auto line = trim(std::string_view(text).substr(start, end - start));
    start = newline == std::string::npos ? text.size() + 1 : newline + 1;
    if (line.empty() || line.front() == ';' || line.front() == '#') {
      continue;
    }
    if (line.front() == '[' && line.back() == ']') {
      section = ascii_lower(trim(std::string_view(line).substr(1, line.size() - 2)));
      continue;
    }
    const auto equals = line.find('=');
    if (equals == std::string::npos) {
      continue;
    }
    const auto key = ascii_lower(trim(std::string_view(line).substr(0, equals)));
    const auto value = trim(std::string_view(line).substr(equals + 1));
    settings[{section, key}] = value;
  }
  return settings;
}

[[nodiscard]] std::string setting_or_empty(
    const std::map<std::pair<std::string, std::string>, std::string>& settings,
    std::string_view section, std::string_view key) {
  const auto found = settings.find({std::string(section), std::string(key)});
  return found == settings.end() ? std::string() : found->second;
}

[[nodiscard]] bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

std::string ascii_lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

std::vector<ModEntry> ModProfile::enabled_entries() const {
  std::vector<ModEntry> result;
  for (const auto& entry : entries) {
    if (entry.enabled) {
      result.push_back(entry);
    }
  }
  std::stable_sort(result.begin(), result.end(), [](const ModEntry& left, const ModEntry& right) {
    return left.priority < right.priority;
  });
  return result;
}

std::vector<ModEntry> parse_modlist(std::string_view text) {
  struct Row {
    std::string name;
    bool enabled = true;
    bool foreign = false;
  };
  std::vector<Row> collected;
  std::set<std::string> seen;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto newline = text.find('\n', start);
    const auto end = newline == std::string_view::npos ? text.size() : newline;
    const auto line = trim(text.substr(start, end - start));
    start = newline == std::string_view::npos ? text.size() + 1 : newline + 1;
    if (line.empty() || line.front() == '#') {
      continue;
    }
    bool enabled = true;
    bool foreign = false;
    std::string name;
    const char prefix = line.front();
    if (prefix == '-') {
      enabled = false;
      name = trim(std::string_view(line).substr(1));
    } else if (prefix == '+') {
      name = trim(std::string_view(line).substr(1));
    } else if (prefix == '*') {
      foreign = true;
      name = trim(std::string_view(line).substr(1));
    } else {
      name = line;
    }
    if (name.empty()) {
      continue;
    }
    const auto lowered = ascii_lower(name);
    if (ends_with(lowered, "_separator") || lowered == "overwrite") {
      continue;
    }
    if (!seen.insert(name).second) {
      continue;
    }
    collected.push_back({std::move(name), enabled, foreign});
  }
  const auto count = static_cast<int>(collected.size());
  std::vector<ModEntry> entries;
  entries.reserve(collected.size());
  for (std::size_t index = 0; index < collected.size(); ++index) {
    entries.push_back(ModEntry{collected[index].name, collected[index].enabled,
                               collected[index].foreign, count - 1 - static_cast<int>(index)});
  }
  return entries;
}

std::optional<fs::path> resolve_mod_directory(const fs::path& mods_directory,
                                              std::string_view name) {
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string_view::npos ||
      name.find('\\') != std::string_view::npos) {
    return std::nullopt;
  }
  std::error_code error;
  const auto exact = mods_directory / std::string(name);
  if (fs::is_directory(exact, error)) {
    return exact;
  }
  if (!fs::is_directory(mods_directory, error)) {
    return std::nullopt;
  }
  const auto wanted = ascii_lower(std::string(name));
  std::vector<fs::path> matches;
  for (fs::directory_iterator iterator(mods_directory, error), end; iterator != end;
       iterator.increment(error)) {
    if (error) {
      error.clear();
      continue;
    }
    const auto& child = iterator->path();
    if (fs::is_directory(child, error) && ascii_lower(child.filename().string()) == wanted) {
      matches.push_back(child);
    }
  }
  std::sort(matches.begin(), matches.end(), [](const fs::path& left, const fs::path& right) {
    return left.filename().string() < right.filename().string();
  });
  if (matches.size() == 1) {
    return matches.front();
  }
  return std::nullopt;
}

ModProfile load_modlist_profile(const fs::path& mods_directory, const fs::path& modlist_path,
                                const std::optional<fs::path>& overwrite_directory) {
  const auto mods = normalize_absolute(mods_directory);
  const auto modlist = normalize_absolute(modlist_path);
  std::error_code error;
  if (!fs::is_regular_file(modlist, error)) {
    throw std::runtime_error("modlist not found: " + modlist.string());
  }
  ModProfile profile;
  profile.mods_directory = mods;
  profile.entries = parse_modlist(read_text(modlist));
  if (overwrite_directory) {
    profile.overwrite_directory = normalize_absolute(*overwrite_directory);
  }
  profile.profile_directory = modlist.parent_path();
  profile.profiles_directory = modlist.parent_path().parent_path();
  profile.profile_name = modlist.parent_path().filename().string();
  return profile;
}

ModProfile load_mo2_instance(const fs::path& instance_directory,
                             const std::optional<std::string>& profile) {
  const auto instance = normalize_absolute(instance_directory);
  std::error_code error;
  if (!fs::is_directory(instance, error)) {
    throw std::runtime_error("MO2 instance directory not found: " + instance.string());
  }
  ModProfile result;
  result.instance_directory = instance;
  const auto ini_path = instance / "ModOrganizer.ini";
  std::map<std::pair<std::string, std::string>, std::string> settings;
  if (fs::is_regular_file(ini_path, error)) {
    settings = parse_ini(read_text(ini_path));
  }

  const auto base_directory =
      resolve_path_setting(setting_or_empty(settings, "settings", "base_directory"), instance,
                           instance, "base_directory", result.warnings);
  const auto mods_directory =
      resolve_path_setting(setting_or_empty(settings, "settings", "mod_directory"), base_directory,
                           base_directory / "mods", "mod_directory", result.warnings);
  const auto profiles_directory = resolve_path_setting(
      setting_or_empty(settings, "settings", "profiles_directory"), base_directory,
      base_directory / "profiles", "profiles_directory", result.warnings);
  const auto overwrite_directory = resolve_path_setting(
      setting_or_empty(settings, "settings", "overwrite_directory"), base_directory,
      base_directory / "overwrite", "overwrite_directory", result.warnings);

  std::string profile_name;
  if (profile && !profile->empty()) {
    profile_name = *profile;
  } else {
    profile_name = trim(setting_or_empty(settings, "general", "selected_profile"));
  }
  if (profile_name.empty()) {
    std::vector<std::string> candidates;
    if (fs::is_directory(profiles_directory, error)) {
      for (fs::directory_iterator iterator(profiles_directory, error), end; iterator != end;
           iterator.increment(error)) {
        if (error) {
          error.clear();
          continue;
        }
        const auto& child = iterator->path();
        if (fs::is_directory(child, error) && fs::is_regular_file(child / "modlist.txt", error)) {
          candidates.push_back(child.filename().string());
        }
      }
      std::sort(candidates.begin(), candidates.end());
    }
    if (candidates.size() == 1) {
      profile_name = candidates.front();
    } else {
      throw std::runtime_error(
          "no MO2 profile selected; pass --profile or set selected_profile in ModOrganizer.ini");
    }
  }

  const auto profile_directory = profiles_directory / profile_name;
  const auto modlist_path = profile_directory / "modlist.txt";
  if (!fs::is_regular_file(modlist_path, error)) {
    throw std::runtime_error("MO2 modlist not found: " + modlist_path.string());
  }
  result.profile_name = profile_name;
  result.mods_directory = mods_directory;
  result.overwrite_directory = overwrite_directory;
  result.profiles_directory = profiles_directory;
  result.profile_directory = profile_directory;
  result.entries = parse_modlist(read_text(modlist_path));
  return result;
}

}  // namespace dao::content
