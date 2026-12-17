#include <algorithm>
#include <cctype>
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
#include <vector>

#include "dao/content/container.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/render/placement.hpp"
#include "dao/world/area_objects.hpp"

namespace fs = std::filesystem;
using dao::gff3::Struct3;
using dao::gff3::Value;
using dao::hash::Fnv1a64;
using dao::world::AreaObject;
using dao::world::AreaObjects;
using dao::world::AreaVariable;

namespace {

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

[[nodiscard]] bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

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

void hash_struct(Fnv1a64& hasher, const Struct3& value, std::set<std::uint32_t>& active);

void hash_value(Fnv1a64& hasher, const Value& value, std::set<std::uint32_t>& active) {
  if (std::holds_alternative<std::monostate>(value.storage)) {
    hasher.add("n");
    return;
  }
  if (const auto* integer = std::get_if<std::int64_t>(&value.storage)) {
    hasher.add("i");
    hasher.i64(*integer);
    return;
  }
  if (const auto* real = std::get_if<double>(&value.storage)) {
    hasher.add("d");
    hasher.f64(*real);
    return;
  }
  if (const auto* text = std::get_if<std::string>(&value.storage)) {
    hasher.add("s");
    hasher.str(*text);
    return;
  }
  if (const auto* loc = std::get_if<dao::gff3::LocString>(&value.storage)) {
    hasher.add("l");
    hasher.u32(loc->total_size);
    hasher.u32(loc->string_ref);
    hasher.u32(static_cast<std::uint32_t>(loc->strings.size()));
    for (const auto& [language, content] : loc->strings) {
      hasher.u32(language);
      hasher.str(content);
    }
    return;
  }
  if (const auto* raw = std::get_if<dao::gff3::VoidValue>(&value.storage)) {
    hasher.add("v");
    hasher.u32(raw->offset);
    return;
  }
  if (const auto* child = std::get_if<dao::gff3::StructPtr>(&value.storage)) {
    if (*child) {
      hash_struct(hasher, **child, active);
    }
    return;
  }
  if (const auto* list = std::get_if<std::vector<dao::gff3::StructPtr>>(&value.storage)) {
    hasher.add("L");
    hasher.u32(static_cast<std::uint32_t>(list->size()));
    for (const auto& entry : *list) {
      if (entry) {
        hash_struct(hasher, *entry, active);
      }
    }
  }
}

void hash_struct(Fnv1a64& hasher, const Struct3& value, std::set<std::uint32_t>& active) {
  if (active.contains(value.index)) {
    hasher.add("r");
    hasher.u32(value.index);
    return;
  }
  active.insert(value.index);
  hasher.add("t");
  hasher.u32(value.type_id);
  hasher.u32(value.index);
  hasher.u32(static_cast<std::uint32_t>(value.fields.size()));
  for (const auto& field : value.fields) {
    hasher.str(field.label);
    hasher.u32(static_cast<std::uint32_t>(field.type));
    hash_value(hasher, field.value, active);
  }
  active.erase(value.index);
}

void hash_optional_text(Fnv1a64& hasher, const std::optional<std::string>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.str(*value);
  }
}

void hash_optional_boolean(Fnv1a64& hasher, const std::optional<bool>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.u8(*value ? 1 : 0);
  }
}

void hash_optional_integer(Fnv1a64& hasher, const std::optional<std::int64_t>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.i64(*value);
  }
}

void hash_object(Fnv1a64& hasher, const AreaObject& object) {
  hasher.str(object.kind);
  hash_optional_text(hasher, object.template_resref);
  hash_optional_text(hasher, object.tag);
  for (const auto component : object.position) {
    hasher.f64(component);
  }
  for (const auto component : object.orientation) {
    hasher.f64(component);
  }
  // Placement transform: what the runtime actually builds from the quaternion.
  const auto placement = dao::render::placement_matrix(object.position, object.orientation);
  for (const auto component : placement.m) {
    hasher.f32(component);
  }
  hash_optional_boolean(hasher, object.active);
  hash_optional_integer(hasher, object.initial_state);
  hash_optional_integer(hasher, object.room_id);
  hash_optional_text(hasher, object.sound);
  hash_optional_integer(hasher, object.group);
  hasher.u32(static_cast<std::uint32_t>(object.geometry.size()));
  for (const auto& point : object.geometry) {
    for (const auto component : point) {
      hasher.f64(component);
    }
  }
}

[[nodiscard]] std::string digest(const AreaObjects& area) {
  Fnv1a64 hasher;
  hash_optional_text(hasher, area.tag);
  hash_optional_text(hasher, area.layout);
  hash_optional_text(hasher, area.music_preset);
  hash_optional_text(hasher, area.reverb_preset);
  hash_optional_boolean(hasher, area.no_teleport);
  hash_optional_integer(hasher, area.north);

  hasher.u32(static_cast<std::uint32_t>(area.objects.size()));
  for (const auto& object : area.objects) {
    hash_object(hasher, object);
  }

  hasher.u32(static_cast<std::uint32_t>(area.variables.size()));
  std::set<std::uint32_t> active;
  for (const auto& variable : area.variables) {
    hasher.str(variable.name);
    hasher.i64(variable.type);
    hash_value(hasher, variable.value, active);
  }
  return [&hasher] {
    std::ostringstream text;
    text << std::hex << std::setw(16) << std::setfill('0') << hasher.value();
    return text.str();
  }();
}

[[nodiscard]] std::string line_for(std::string_view container, std::string_view entry,
                                   const AreaObjects& area) {
  std::ostringstream text;
  text << container << '\t' << entry << '\t' << optional_text(area.tag) << '\t'
       << optional_text(area.layout) << '\t' << optional_text(area.music_preset) << '\t'
       << optional_text(area.reverb_preset) << '\t' << optional_boolean(area.no_teleport)
       << '\t' << optional_integer(area.north) << '\t' << area.counts.creatures << '\t'
       << area.counts.placeables << '\t' << area.counts.triggers << '\t'
       << area.counts.waypoints << '\t' << area.counts.sounds << '\t' << area.counts.stages
       << '\t' << area.objects.size() << '\t' << area.variables.size() << '\t'
       << digest(area);
  return text.str();
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path root;
    bool verbose = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-v" || argument == "--verbose") {
        verbose = true;
      } else if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-area-objects <root> [-v]\n";
        return 0;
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
    std::vector<fs::path> containers;
    std::error_code error;
    for (auto iterator = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied, error);
         iterator != fs::recursive_directory_iterator(); iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      const auto extension = lower(iterator->path().extension().string());
      if (iterator->is_regular_file(error) && (extension == ".rim" || extension == ".erf")) {
        containers.push_back(iterator->path());
      }
    }
    std::sort(containers.begin(), containers.end());

    std::vector<std::string> lines;
    std::uint64_t files = 0;
    std::uint64_t objects = 0;
    std::uint64_t variables = 0;
    std::uint64_t errors = 0;
    for (const auto& container_path : containers) {
      dao::content::Container container;
      try {
        container = dao::content::read_container(container_path);
      } catch (const std::exception& exception) {
        ++errors;
        if (verbose) {
          std::cerr << container_path.string() << ": " << exception.what() << '\n';
        }
        continue;
      }
      if (!container.supported) {
        continue;
      }
      const auto relative = container_path.lexically_relative(root).generic_string();
      for (const auto& entry : container.entries) {
        if (!ends_with(lower(entry.name), ".are")) {
          continue;
        }
        try {
          const auto area = dao::world::read_area_objects_from_rim(container_path, entry.name);
          ++files;
          objects += area.objects.size();
          variables += area.variables.size();
          lines.push_back(line_for(relative, entry.name, area));
        } catch (const std::exception& exception) {
          ++errors;
          if (verbose) {
            std::cerr << container_path.string() << ":" << entry.name << ": "
                      << exception.what() << '\n';
          }
        }
      }
    }

    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) {
      std::cout << line << '\n';
    }

    const auto elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "containers\t" << containers.size() << '\n';
    std::cerr << "files\t" << files << '\n';
    std::cerr << "objects\t" << objects << '\n';
    std::cerr << "variables\t" << variables << '\n';
    std::cerr << "errors\t" << errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-area-objects: " << exception.what() << '\n';
    return 2;
  }
}
