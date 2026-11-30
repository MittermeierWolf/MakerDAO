#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"

namespace fs = std::filesystem;

namespace {

struct Arguments {
  fs::path root;
  std::optional<fs::path> list;
  bool json = false;
  bool verbose = false;
  std::uint32_t max_entries = 100'000;
};

struct VersionStats {
  std::uint64_t files = 0;
  std::uint64_t entries = 0;
};

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] bool is_container_file(const fs::path& path) {
  const auto extension = lower(path.extension().string());
  return extension == ".erf" || extension == ".rim";
}

[[nodiscard]] std::string json_escape(std::string_view value) {
  std::string out;
  for (const auto character : value) {
    switch (character) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out.push_back(character);
        break;
    }
  }
  return out;
}

void print_usage(std::ostream& out) {
  out << "usage: dao-container-scan <root> [--json] [--max-entries N] [-v]\n"
         "       dao-container-scan --list <container>\n";
}

[[nodiscard]] Arguments parse_arguments(int argc, char** argv) {
  Arguments arguments;
  for (int index = 1; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--json") {
      arguments.json = true;
    } else if (argument == "-v" || argument == "--verbose") {
      arguments.verbose = true;
    } else if (argument == "--list") {
      if (index + 1 >= argc) {
        throw std::runtime_error("--list requires a path");
      }
      arguments.list = argv[++index];
    } else if (argument == "--max-entries") {
      if (index + 1 >= argc) {
        throw std::runtime_error("--max-entries requires a value");
      }
      arguments.max_entries = static_cast<std::uint32_t>(std::stoul(argv[++index]));
    } else if (argument == "-h" || argument == "--help") {
      print_usage(std::cout);
      std::exit(0);
    } else if (argument.starts_with('-')) {
      throw std::runtime_error("unknown option: " + std::string(argument));
    } else if (arguments.root.empty()) {
      arguments.root = argument;
    } else {
      throw std::runtime_error("unexpected argument: " + std::string(argument));
    }
  }
  if (arguments.root.empty() && !arguments.list.has_value()) {
    throw std::runtime_error("missing installation root");
  }
  return arguments;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const auto arguments = parse_arguments(argc, argv);
    if (arguments.list.has_value()) {
      const auto container =
          dao::content::read_container(*arguments.list, {.max_entries = arguments.max_entries});
      std::cout << "signature\t" << container.signature << '\n';
      std::cout << "version\t" << dao::content::to_string(container.version) << '\n';
      std::cout << "entries\t" << container.entry_count << '\n';
      for (const auto& entry : container.entries) {
        std::cout << entry.name << '\t' << entry.offset << '\t' << entry.stored_bytes << '\t';
        if (entry.unpacked_bytes.has_value()) {
          std::cout << *entry.unpacked_bytes;
        } else {
          std::cout << '-';
        }
        std::cout << '\n';
      }
      return 0;
    }
    if (!fs::is_directory(arguments.root)) {
      throw std::runtime_error("not a directory: " + arguments.root.string());
    }

    const auto started = std::chrono::steady_clock::now();
    std::vector<fs::path> files;
    std::error_code error;
    for (auto iterator = fs::recursive_directory_iterator(
             arguments.root, fs::directory_options::skip_permission_denied, error);
         iterator != fs::recursive_directory_iterator(); iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      if (iterator->is_regular_file(error) && is_container_file(iterator->path())) {
        files.push_back(iterator->path());
      }
    }
    std::sort(files.begin(), files.end());

    std::uint64_t recognized = 0;
    std::uint64_t supported = 0;
    std::uint64_t unrecognized = 0;
    std::uint64_t unsupported = 0;
    std::uint64_t errors = 0;
    std::uint64_t entries_total = 0;
    std::map<std::string, VersionStats> versions;

    for (const auto& path : files) {
      try {
        const auto container =
            dao::content::read_container(path, {.max_entries = arguments.max_entries});
        if (!container.recognized) {
          ++unrecognized;
          continue;
        }
        ++recognized;
        if (!container.supported) {
          ++unsupported;
          continue;
        }
        ++supported;
        entries_total += container.entry_count;
        auto& stats = versions[std::string(dao::content::to_string(container.version))];
        ++stats.files;
        stats.entries += container.entry_count;
      } catch (const std::exception& exception) {
        ++errors;
        if (arguments.verbose) {
          std::cerr << path.string() << ": " << exception.what() << '\n';
        }
      }
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);

    if (arguments.json) {
      std::cout << "{\n";
      std::cout << "  \"root\": \"" << json_escape(arguments.root.string()) << "\",\n";
      std::cout << "  \"files\": " << files.size() << ",\n";
      std::cout << "  \"recognized\": " << recognized << ",\n";
      std::cout << "  \"supported\": " << supported << ",\n";
      std::cout << "  \"unrecognized\": " << unrecognized << ",\n";
      std::cout << "  \"unsupported\": " << unsupported << ",\n";
      std::cout << "  \"errors\": " << errors << ",\n";
      std::cout << "  \"entries\": " << entries_total << ",\n";
      std::cout << "  \"versions\": {\n";
      const std::string_view names[] = {"V2.0", "V2.1", "V2.2"};
      for (std::size_t index = 0; index < std::size(names); ++index) {
        const auto found = versions.find(std::string(names[index]));
        const auto stats = found == versions.end() ? VersionStats{} : found->second;
        std::cout << "    \"" << names[index] << "\": {\"files\": " << stats.files
                  << ", \"entries\": " << stats.entries << "}";
        std::cout << (index + 1 == std::size(names) ? "\n" : ",\n");
      }
      std::cout << "  },\n";
      std::cout << "  \"elapsed_seconds\": " << std::fixed << std::setprecision(3) << elapsed.count()
                << "\n";
      std::cout << "}\n";
    } else {
      std::cout << "root: " << arguments.root.string() << '\n';
      std::cout << "files: " << files.size() << '\n';
      std::cout << "recognized: " << recognized << '\n';
      std::cout << "supported: " << supported << '\n';
      std::cout << "unrecognized: " << unrecognized << '\n';
      std::cout << "unsupported: " << unsupported << '\n';
      std::cout << "errors: " << errors << '\n';
      for (const auto& [name, stats] : versions) {
        std::cout << name << ": " << stats.files << " files, " << stats.entries << " entries\n";
      }
      std::cout << "entries: " << entries_total << '\n';
      std::cout << "elapsed: " << std::fixed << std::setprecision(3) << elapsed.count() << " s\n";
    }
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-container-scan: " << exception.what() << '\n';
    print_usage(std::cerr);
    return 2;
  }
}
