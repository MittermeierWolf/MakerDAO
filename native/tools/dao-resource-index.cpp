#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_index.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] std::string optional_text(const std::optional<std::string>& value) {
  return value ? *value : "<null>";
}

[[nodiscard]] std::string optional_integer(const std::optional<std::int64_t>& value) {
  return value ? std::to_string(*value) : "<null>";
}

[[nodiscard]] std::string optional_boolean(const std::optional<bool>& value) {
  if (!value) {
    return "<null>";
  }
  return *value ? "1" : "0";
}

[[nodiscard]] std::string candidate_line(const dao::content::ResourceCandidate& candidate) {
  std::ostringstream line;
  line << candidate.name << '\t' << candidate.container << '\t'
       << optional_text(candidate.version) << '\t' << candidate.offset << '\t'
       << candidate.stored_bytes << '\t'
       << (candidate.unpacked_bytes ? std::to_string(*candidate.unpacked_bytes) : "<null>")
       << '\t' << candidate.layer << '\t' << candidate.precedence << '\t'
       << optional_text(candidate.content_uid) << '\t'
       << optional_integer(candidate.manifest_priority) << '\t'
       << optional_boolean(candidate.content_enabled) << '\t'
       << optional_text(candidate.language) << '\t'
       << optional_text(candidate.content_module) << '\t'
       << optional_text(candidate.extends_module);
  return line.str();
}

void emit_summary(const std::map<std::string, std::vector<dao::content::ResourceCandidate>>& index,
                  std::string_view language, bool include_disabled) {
  std::uint64_t candidates = 0;
  std::uint64_t collisions = 0;
  std::uint64_t language_only_collisions = 0;
  std::map<std::string, std::uint64_t> layer_counts;
  std::map<std::string, std::uint64_t> language_counts;
  std::map<std::string, std::uint64_t> module_counts;
  std::map<std::string, std::uint64_t> combinations;
  std::map<std::string, std::uint64_t> winners;
  std::map<std::size_t, std::uint64_t> loadable_sizes;
  std::uint64_t changed = 0;

  const std::optional<std::string> wanted =
      language.empty() ? std::nullopt : std::optional<std::string>(std::string(language));

  for (const auto& [name, items] : index) {
    static_cast<void>(name);
    candidates += items.size();
    if (items.size() > 1) {
      ++collisions;
      std::set<std::string> layers;
      bool all_languages = true;
      std::set<std::string> languages;
      for (const auto& candidate : items) {
        layers.insert(candidate.layer);
        ++layer_counts[candidate.layer];
        if (candidate.language) {
          ++language_counts[*candidate.language];
        } else {
          all_languages = false;
        }
        if (candidate.language) {
          languages.insert(*candidate.language);
        }
        if (candidate.extends_module) {
          ++module_counts[*candidate.extends_module];
        }
      }
      std::string joined;
      for (const auto& layer : layers) {
        if (!joined.empty()) {
          joined.push_back('+');
        }
        joined += layer;
      }
      ++combinations[joined];
      if (all_languages && languages.size() > 1) {
        ++language_only_collisions;
      }
    } else {
      for (const auto& candidate : items) {
        ++layer_counts[candidate.layer];
        if (candidate.language) {
          ++language_counts[*candidate.language];
        }
        if (candidate.extends_module) {
          ++module_counts[*candidate.extends_module];
        }
      }
    }

    const auto resolved = dao::content::resolve_candidates(items, wanted, include_disabled);
    ++loadable_sizes[std::min<std::size_t>(resolved.size(), 2)];
    if (resolved.empty()) {
      ++winners["none"];
      continue;
    }
    ++winners[resolved.front().layer];
    if (resolved.front().container != items.front().container ||
        resolved.front().offset != items.front().offset) {
      ++changed;
    }
  }

  std::cout << "resources\t" << index.size() << '\n';
  std::cout << "collisions\t" << collisions << '\n';
  std::cout << "candidates\t" << candidates << '\n';
  std::cout << "language\t" << (language.empty() ? "<null>" : std::string(language)) << '\n';
  std::cout << "include_disabled\t" << (include_disabled ? 1 : 0) << '\n';
  for (const auto& [layer, count] : layer_counts) {
    std::cout << "layer:" << layer << '\t' << count << '\n';
  }
  for (const auto& [tag, count] : language_counts) {
    std::cout << "language:" << tag << '\t' << count << '\n';
  }
  for (const auto& [module, count] : module_counts) {
    std::cout << "module:" << module << '\t' << count << '\n';
  }
  std::cout << "language_only_collisions\t" << language_only_collisions << '\n';
  for (const auto& [combination, count] : combinations) {
    std::cout << "combination:" << combination << '\t' << count << '\n';
  }
  for (const auto& [layer, count] : winners) {
    std::cout << "winner:" << layer << '\t' << count << '\n';
  }
  std::cout << "loadable_0\t" << loadable_sizes[0] << '\n';
  std::cout << "loadable_1\t" << loadable_sizes[1] << '\n';
  std::cout << "loadable_2plus\t" << loadable_sizes[2] << '\n';
  std::cout << "winner_changed_by_filter\t" << changed << '\n';
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::string name;
    std::string language;
    bool include_disabled = false;
    bool summary = false;
    bool have_name = false;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-resource-index <root> [--summary] [--name NAME]\n"
                     "       [--language LANG] [--include-disabled]\n";
        return 0;
      }
      if (argument == "--summary") {
        summary = true;
      } else if (argument == "--include-disabled") {
        include_disabled = true;
      } else if (argument == "--name") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--name requires a value");
        }
        name = argv[++index];
        have_name = true;
      } else if (argument == "--language") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--language requires a value");
        }
        language = argv[++index];
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (root.empty()) {
        root = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (root.empty()) {
      throw std::runtime_error("missing installation root");
    }
    if (!fs::is_directory(root)) {
      throw std::runtime_error("not a directory: " + root.string());
    }

    const auto started = std::chrono::steady_clock::now();
    const auto index = dao::content::build_index(root);

    if (summary) {
      emit_summary(index, language, include_disabled);
    } else if (have_name) {
      const auto found = index.find(name);
      static const std::vector<dao::content::ResourceCandidate> empty;
      const auto& candidates = found == index.end() ? empty : found->second;
      const std::optional<std::string> wanted =
          language.empty() ? std::nullopt : std::optional<std::string>(language);
      for (const auto& candidate :
           dao::content::resolve_candidates(candidates, wanted, include_disabled)) {
        std::cout << candidate_line(candidate) << '\n';
      }
    } else {
      for (const auto& [resource, candidates] : index) {
        static_cast<void>(resource);
        for (const auto& candidate : candidates) {
          std::cout << candidate_line(candidate) << '\n';
        }
      }
    }

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "resources\t" << index.size() << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-resource-index: " << exception.what() << '\n';
    return 2;
  }
}
