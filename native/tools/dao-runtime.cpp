#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/json/writer.hpp"
#include "dao/runtime/runtime.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::vector<std::string> areas;
    bool campaign = false;
    std::optional<fs::path> cif;
    std::optional<std::string> language;
    std::vector<std::string> addins;
    bool include_navigation = true;
    bool include_collision = true;
    bool use_cache = true;
    std::optional<fs::path> cache_dir;
    bool include_rooms = false;
    bool include_objects = false;
    bool include_templates = false;
    bool include_template_references = false;
    bool resolve_locstrings = false;
    std::vector<std::string> offers;
    bool pretty = false;
    bool verbose = false;

    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      const auto next_value = [&](const char* name) -> std::string {
        if (index + 1 >= argc) {
          throw std::runtime_error(std::string(name) + " requires a value");
        }
        return argv[++index];
      };
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-runtime <root> [--area <name>]... [--campaign] "
                     "[--cif <path>] [--language <tag>] [--addin <name>]... "
                     "[--no-navigation] [--no-collision] [--no-cache] "
                     "[--cache-dir <path>] [--rooms] [--objects] [--templates] "
                     "[--template-references] [--resolve-locstrings] "
                     "[--offer <name>]... [--pretty] [-v]\n";
        return 0;
      }
      if (argument == "--area") {
        areas.push_back(next_value("--area"));
      } else if (argument == "--campaign") {
        campaign = true;
      } else if (argument == "--cif") {
        cif = fs::path(next_value("--cif"));
      } else if (argument == "--language") {
        language = next_value("--language");
      } else if (argument == "--addin") {
        addins.push_back(next_value("--addin"));
      } else if (argument == "--no-navigation") {
        include_navigation = false;
      } else if (argument == "--no-collision") {
        include_collision = false;
      } else if (argument == "--no-cache") {
        use_cache = false;
      } else if (argument == "--cache-dir") {
        cache_dir = fs::path(next_value("--cache-dir"));
      } else if (argument == "--rooms") {
        include_rooms = true;
      } else if (argument == "--objects") {
        include_objects = true;
      } else if (argument == "--templates") {
        include_templates = true;
      } else if (argument == "--template-references") {
        include_template_references = true;
      } else if (argument == "--resolve-locstrings") {
        resolve_locstrings = true;
      } else if (argument == "--offer") {
        offers.push_back(next_value("--offer"));
      } else if (argument == "--pretty") {
        pretty = true;
      } else if (argument == "-v" || argument == "--verbose") {
        verbose = true;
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
    if ((include_objects || include_templates) && !campaign && !cif) {
      throw std::runtime_error("--objects/--templates requires --campaign or --cif");
    }
    if (include_template_references && !include_templates) {
      throw std::runtime_error("--template-references requires --templates");
    }
    if (resolve_locstrings && !include_templates) {
      throw std::runtime_error("--resolve-locstrings requires --templates");
    }
    if (resolve_locstrings && !language) {
      throw std::runtime_error("--resolve-locstrings requires --language");
    }
    if (!offers.empty() && !resolve_locstrings) {
      throw std::runtime_error("--offer requires --resolve-locstrings");
    }

    dao::runtime::RuntimeConfig config;
    config.root = root;
    config.language = language;
    config.addins = addins;
    config.use_cache = use_cache;
    config.cache_dir = cache_dir;
    config.verbose = verbose;

    dao::runtime::Runtime runtime(std::move(config));
    if (campaign || cif) {
      runtime.load_campaign(cif);
    }
    std::optional<dao::content::TalkTableSet> talk_tables;
    if (resolve_locstrings) {
      talk_tables = runtime.load_talk_tables(offers);
    }

    // Load every area before serializing the runtime block: the Python oracle
    // calls ``describe()`` after all area loads, so ``index_names`` reflects
    // the index built for collision.
    std::vector<std::string> entries;
    entries.reserve(areas.size());
    for (const auto& target : areas) {
      if (runtime.campaign()) {
        auto scene = runtime.load_area_by_name(target, include_navigation, include_collision);
        if (include_objects || include_templates) {
          const auto objects = runtime.load_area_objects(target);
          if (include_templates) {
            const auto templates = runtime.load_area_object_templates(objects);
            entries.push_back(dao::runtime::area_entry_json(
                scene, &objects, include_rooms, pretty, &templates,
                talk_tables ? &*talk_tables : nullptr, include_template_references));
          } else {
            entries.push_back(dao::runtime::area_entry_json(
                scene, &objects, include_rooms, pretty));
          }
        } else {
          entries.push_back(
              dao::runtime::area_entry_json(scene, nullptr, include_rooms, pretty));
        }
      } else {
        auto scene = runtime.load_area(target, include_navigation, include_collision);
        entries.push_back(
            dao::runtime::area_entry_json(scene, nullptr, include_rooms, pretty));
      }
    }

    dao::json::Writer writer(pretty);
    writer.begin_object();
    writer.key("runtime");
    writer.raw(runtime.describe_json(pretty));
    writer.key("areas");
    writer.begin_array();
    for (const auto& entry : entries) {
      writer.raw(entry);
    }
    writer.end_array();
    writer.end_object();
    std::cout << writer.take() << '\n';
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-runtime: " << exception.what() << '\n';
    return 2;
  }
}
