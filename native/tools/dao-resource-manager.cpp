#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/mod_stack.hpp"
#include "dao/content/resource_manager.hpp"

namespace fs = std::filesystem;
using dao::content::Resolution;
using dao::content::ResourceCandidate;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;

namespace {

[[nodiscard]] std::string optional_text(const std::optional<std::string>& value) {
  return value ? *value : "-";
}

[[nodiscard]] std::string optional_boolean(const std::optional<bool>& value) {
  if (!value) {
    return "-";
  }
  return *value ? "1" : "0";
}

[[nodiscard]] std::string optional_integer(const std::optional<std::int64_t>& value) {
  return value ? std::to_string(*value) : "-";
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    bool read = false;
    bool verbose = false;
    std::optional<std::string> language;
    std::optional<std::set<std::string>> addins;
    std::optional<std::string> list_ext;
    std::optional<fs::path> mo2_instance;
    std::optional<std::string> profile_name;
    std::optional<fs::path> mods_dir;
    std::optional<fs::path> modlist_path;
    std::optional<fs::path> overwrite_dir;
    std::vector<std::string> names;
    ResourceManagerOptions options;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-resource-manager <root> [--resolve <name>]... [--read]"
                     " [--list-ext <ext>] [--language <tag>] [--addin <name>]..."
                     " [--include-disabled] [--max-entries <n>]"
                     " [--mo2-instance <dir> [--profile <name>]]"
                     " [--mods <dir> --modlist <file> [--overwrite <dir>]] [-v]\n";
        return 0;
      } else if (argument == "--read") {
        read = true;
      } else if (argument == "--include-disabled") {
        options.include_disabled = true;
      } else if (argument == "--resolve") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--resolve needs a resource name");
        }
        names.emplace_back(argv[++index]);
      } else if (argument == "--language") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--language needs a tag");
        }
        language = argv[++index];
      } else if (argument == "--addin") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--addin needs a directory name");
        }
        if (!addins) {
          addins.emplace();
        }
        addins->insert(argv[++index]);
      } else if (argument == "--list-ext") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--list-ext needs an extension");
        }
        list_ext = argv[++index];
      } else if (argument == "--max-entries") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--max-entries needs a number");
        }
        options.max_entries = static_cast<std::uint32_t>(std::stoull(argv[++index]));
      } else if (argument == "--mo2-instance") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--mo2-instance needs a directory");
        }
        mo2_instance = fs::path(argv[++index]);
      } else if (argument == "--profile") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--profile needs a name");
        }
        profile_name = argv[++index];
      } else if (argument == "--mods") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--mods needs a directory");
        }
        mods_dir = fs::path(argv[++index]);
      } else if (argument == "--modlist") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--modlist needs a file");
        }
        modlist_path = fs::path(argv[++index]);
      } else if (argument == "--overwrite") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--overwrite needs a directory");
        }
        overwrite_dir = fs::path(argv[++index]);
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

    options.language = language;
    options.active_addins = addins;
    std::optional<dao::content::ModProfile> mod_profile;
    if (mo2_instance) {
      if (mods_dir || modlist_path) {
        throw std::runtime_error("--mo2-instance cannot be combined with --mods/--modlist");
      }
      mod_profile = dao::content::load_mo2_instance(*mo2_instance, profile_name);
    } else if (mods_dir || modlist_path) {
      if (!mods_dir || !modlist_path) {
        throw std::runtime_error("--mods and --modlist must be used together");
      }
      mod_profile = dao::content::load_modlist_profile(*mods_dir, *modlist_path, overwrite_dir);
    } else if (profile_name || overwrite_dir) {
      throw std::runtime_error("--profile/--overwrite require --mo2-instance or --mods/--modlist");
    }
    std::unique_ptr<ResourceManager> manager;
    if (mod_profile) {
      manager = std::make_unique<ResourceManager>(root, *mod_profile, options);
    } else {
      manager = std::make_unique<ResourceManager>(root, options);
    }
    if (verbose) {
      std::cerr << "names\t" << manager->name_count() << '\n';
    }

    if (list_ext) {
      const auto listed = manager->list_extension(*list_ext);
      std::cout << "L\t" << *list_ext << '\t' << listed.size() << '\n';
      for (const auto& name : listed) {
        std::cout << "N\t" << name << '\n';
      }
    }

    for (const auto& name : names) {
      const auto resolution = manager->resolve(name);
      if (resolution.winner) {
        const auto& winner = *resolution.winner;
        std::cout << "R\t" << resolution.name << '\t' << winner.container << '\t' << winner.name
                  << '\t' << winner.layer << '\t' << winner.precedence << '\t'
                  << optional_text(winner.language) << '\t'
                  << optional_boolean(winner.content_enabled) << '\t'
                  << optional_integer(winner.manifest_priority) << '\t'
                  << resolution.candidates.size() << '\t' << (resolution.ambiguous ? 1 : 0) << '\t'
                  << (resolution.tied ? 1 : 0) << '\n';
      } else {
        std::cout << "R\t" << resolution.name << "\t-\t-\t-\t-\t-\t-\t-\t0\t0\t0\n";
      }
      for (const auto& candidate : resolution.candidates) {
        std::cout << "C\t" << resolution.name << '\t' << candidate.container << '\t'
                  << candidate.name << '\t' << candidate.layer << '\t' << candidate.precedence
                  << '\t' << optional_text(candidate.language) << '\t'
                  << optional_boolean(candidate.content_enabled) << '\n';
      }
      if (read) {
        try {
          const auto payload = manager->read_resolution(resolution);
          std::cout << "B\t" << name << '\t' << payload.size() << '\n';
        } catch (const std::exception&) {
          std::cout << "E\t" << name << '\n';
        }
      }
    }
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-resource-manager: " << exception.what() << '\n';
    return 2;
  }
}
