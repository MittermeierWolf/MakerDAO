#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/json/writer.hpp"
#include "dao/world/area_templates.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;
using dao::world::AreaTemplate;

namespace {

struct ScanRow {
  std::string container;
  std::string entry;
  std::string file_type;
  std::uint32_t struct_count = 0;
  std::uint64_t digest = 0;
};

struct Totals {
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t errors = 0;
};

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

[[nodiscard]] std::string latin1_to_utf8(std::string_view value) {
  std::string result;
  result.reserve(value.size() * 2);
  for (const auto raw : value) {
    const auto character = static_cast<unsigned char>(raw);
    if (character < 0x80) {
      result.push_back(static_cast<char>(character));
    } else {
      result.push_back(static_cast<char>(0xC0U | (character >> 6)));
      result.push_back(static_cast<char>(0x80U | (character & 0x3FU)));
    }
  }
  return result;
}

void write_optional_text(dao::json::Writer& writer,
                         std::string_view key,
                         const std::optional<std::string>& value) {
  writer.key(key);
  if (value) {
    writer.value(latin1_to_utf8(*value));
  } else {
    writer.null();
  }
}

void write_locstring_summary(dao::json::Writer& writer,
                             std::string_view key,
                             const std::optional<dao::gff3::LocString>& value) {
  writer.key(key);
  if (!value) {
    writer.null();
    return;
  }
  writer.begin_object();
  writer.key("total_size");
  writer.value(static_cast<std::int64_t>(value->total_size));
  writer.key("string_ref");
  writer.value(static_cast<std::int64_t>(value->string_ref));
  writer.key("inline_string_count");
  writer.value(static_cast<std::int64_t>(value->strings.size()));
  writer.end_object();
}

void write_template(dao::json::Writer& writer,
                    const AreaTemplate& value,
                    std::string_view container) {
  writer.begin_object();
  writer.key("container");
  writer.value(container);
  writer.key("resource_name");
  writer.value(value.resource_name);
  writer.key("file_type");
  writer.value(value.file_type);
  writer.key("version");
  writer.value(value.version);
  writer.key("struct_count");
  writer.value(static_cast<std::int64_t>(value.struct_count));
  write_optional_text(writer, "template_resref", value.template_resref);
  write_optional_text(writer, "tag", value.tag);
  write_locstring_summary(writer, "loc_name", value.loc_name);
  write_locstring_summary(writer, "description", value.description);
  write_optional_text(writer, "conversation", value.conversation);
  write_optional_text(writer, "dialog_resref", value.dialog_resref);
  write_optional_text(writer, "event_script", value.event_script);
  writer.key("top_level_fields");
  writer.begin_array();
  for (const auto& field : value.root->fields) {
    writer.value(field.label);
  }
  writer.end_array();
  writer.key("digest");
  writer.value(hex_digest(dao::world::template_digest(value)));
  writer.end_object();
}

[[nodiscard]] std::vector<std::string> extensions() {
  return {".utc", ".utp", ".utt", ".utm"};
}

[[nodiscard]] int scan(ResourceManager& manager, bool verbose) {
  const auto started = std::chrono::steady_clock::now();
  std::vector<ScanRow> rows;
  Totals totals;
  for (const auto& extension : extensions()) {
    for (const auto& name : manager.list_extension(extension)) {
      ++totals.resources;
      const auto resolution = manager.resolve(name);
      if (!resolution.winner) {
        ++totals.errors;
        if (verbose) {
          std::cerr << name << ": no winning resource candidate\n";
        }
        continue;
      }
      const auto& candidate = *resolution.winner;
      if (candidate.version && *candidate.version == "V2.2") {
        ++totals.protected_v22;
        continue;
      }
      try {
        const auto bytes = dao::content::read_entry_payload(
            manager.root() / candidate.container, candidate.name);
        const auto value = dao::world::read_area_template_bytes(bytes, {}, candidate.name);
        rows.push_back(ScanRow{candidate.container,
                               candidate.name,
                               value.file_type,
                               value.struct_count,
                               dao::world::template_digest(value)});
        ++totals.readable;
      } catch (const std::exception& error) {
        ++totals.errors;
        if (verbose) {
          std::cerr << candidate.container << ':' << candidate.name << ": " << error.what()
                    << '\n';
        }
      }
    }
  }
  std::sort(rows.begin(), rows.end(), [](const ScanRow& left, const ScanRow& right) {
    if (left.container != right.container) {
      return left.container < right.container;
    }
    return left.entry < right.entry;
  });
  for (const auto& row : rows) {
    std::cout << row.container << '\t' << row.entry << '\t' << row.file_type << '\t'
              << row.struct_count << '\t' << hex_digest(row.digest) << '\n';
  }
  const auto seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::cerr << "resources\t" << totals.resources << '\n'
            << "readable\t" << totals.readable << '\n'
            << "protected_v22\t" << totals.protected_v22 << '\n'
            << "errors\t" << totals.errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return totals.errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    std::optional<std::string> template_name;
    ResourceManagerOptions options;
    bool pretty = false;
    bool verbose = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-area-templates <root> [--template <resref.ext>] "
                     "[--language <tag>] [--addin <name>] [--include-disabled] "
                     "[--pretty] [-v]\n";
        return 0;
      }
      if (argument == "--template") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--template requires a resource name");
        }
        template_name = argv[++index];
      } else if (argument == "--language") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--language requires a value");
        }
        options.language = argv[++index];
      } else if (argument == "--addin") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--addin requires a value");
        }
        if (!options.active_addins) {
          options.active_addins.emplace();
        }
        options.active_addins->insert(argv[++index]);
      } else if (argument == "--include-disabled") {
        options.include_disabled = true;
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

    ResourceManager manager(root, std::move(options));
    if (!template_name) {
      return scan(manager, verbose);
    }

    const auto resolution = manager.resolve(*template_name);
    if (!resolution.winner) {
      throw dao::world::AreaTemplateError("template resource was not found: " + *template_name);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw dao::world::AreaTemplateError(
          "template resource is in protected V2.2 content; payload remains opaque");
    }
    const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                        candidate.name);
    const auto value =
        dao::world::read_area_template_bytes(bytes, {}, candidate.name);
    dao::json::Writer writer(pretty);
    write_template(writer, value, candidate.container);
    std::cout << writer.take() << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-area-templates: " << error.what() << '\n';
    return 2;
  }
}
