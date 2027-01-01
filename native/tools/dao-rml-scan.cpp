#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/world/room_layout.hpp"

namespace fs = std::filesystem;

namespace {

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] bool has_extension(std::string_view name, std::string_view extension) {
  if (name.size() < extension.size()) {
    return false;
  }
  const auto suffix = name.substr(name.size() - extension.size());
  return std::equal(suffix.begin(), suffix.end(), extension.begin(), extension.end(),
                    [](char left, char right) {
                      return std::tolower(static_cast<unsigned char>(left)) ==
                             std::tolower(static_cast<unsigned char>(right));
                    });
}

template <std::size_t Count>
void hash_optional_fixed(dao::hash::Fnv1a64& hasher,
                         const std::optional<std::array<double, Count>>& values) {
  hasher.u8(values ? 1 : 0);
  if (values) {
    for (const auto value : *values) {
      hasher.f64(value);
    }
  }
}

void hash_optional_number(dao::hash::Fnv1a64& hasher, const std::optional<double>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.f64(*value);
  }
}

void hash_optional_integer(dao::hash::Fnv1a64& hasher,
                           const std::optional<std::int64_t>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.i64(*value);
  }
}

void hash_optional_bool(dao::hash::Fnv1a64& hasher, const std::optional<bool>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.u8(*value ? 1 : 0);
  }
}

[[nodiscard]] std::uint64_t digest(const dao::world::RoomLayout& layout) {
  dao::hash::Fnv1a64 hasher;
  hash_optional_fixed(hasher, layout.position);
  hash_optional_fixed(hasher, layout.orientation);
  hash_optional_bool(hasher, layout.dyn_shadow_enabled);
  hash_optional_fixed(hasher, layout.dyn_shadow_direction);
  hash_optional_fixed(hasher, layout.dyn_shadow_dynamic_vector);
  hash_optional_bool(hasher, layout.fog.enabled);
  hash_optional_fixed(hasher, layout.fog.color);
  hash_optional_number(hasher, layout.fog.min_distance);
  hash_optional_number(hasher, layout.fog.max_distance);
  hash_optional_number(hasher, layout.fog.max_intensity);
  hasher.str(layout.scatter_prototype);
  hasher.str(layout.scatter_msi_data);
  hasher.u32(static_cast<std::uint32_t>(layout.models.size()));
  for (const auto& model : layout.models) {
    hash_optional_integer(hasher, model.model_id);
    hasher.str(model.name);
    hasher.str(model.file);
    hash_optional_number(hasher, model.scale);
    hash_optional_fixed(hasher, model.position);
    hash_optional_fixed(hasher, model.orientation);
    hash_optional_fixed(hasher, model.bounds_center);
    hash_optional_number(hasher, model.bounds_radius);
    hasher.str(model.instance_id);
    hasher.str(model.default_animation);
    hasher.str(model.blend_tree);
  }
  return hasher.value();
}

template <std::size_t Count>
[[nodiscard]] std::string fixed_text(const std::optional<std::array<double, Count>>& values) {
  if (!values) {
    return "-";
  }
  std::ostringstream stream;
  stream << std::fixed << std::setprecision(6);
  for (std::size_t index = 0; index < Count; ++index) {
    if (index != 0) {
      stream << ' ';
    }
    stream << (*values)[index];
  }
  return stream.str();
}

struct Totals {
  std::uint64_t containers = 0;
  std::uint64_t files = 0;
  std::uint64_t models = 0;
  std::uint64_t errors = 0;
};

void emit(std::vector<std::string>& lines, Totals& totals, std::span<const std::byte> data,
          const std::string& label, bool verbose) {
  try {
    const auto layout = dao::world::parse_room_layout(data, label);
    ++totals.files;
    totals.models += layout.models.size();

    std::ostringstream line;
    line << label << '\t' << layout.models.size() << '\t';
    if (layout.fog.enabled) {
      line << (*layout.fog.enabled ? 1 : 0);
    } else {
      line << '-';
    }
    line << '\t' << fixed_text(layout.position) << '\t' << fixed_text(layout.orientation) << '\t'
         << std::hex << std::setw(16) << std::setfill('0') << digest(layout);
    lines.push_back(line.str());
  } catch (const std::exception& exception) {
    ++totals.errors;
    if (verbose) {
      std::cerr << label << ": " << exception.what() << '\n';
    }
  }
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
        std::cout << "usage: dao-rml-scan <root> [-v]\n";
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
    std::vector<std::string> lines;
    Totals totals;
    std::vector<fs::path> containers;
    std::error_code error;
    for (auto iterator = fs::recursive_directory_iterator(
             root, fs::directory_options::skip_permission_denied, error);
         iterator != fs::recursive_directory_iterator(); iterator.increment(error)) {
      if (error) {
        error.clear();
        continue;
      }
      if (!iterator->is_regular_file(error)) {
        continue;
      }
      const auto extension = lower(iterator->path().extension().string());
      if (extension == ".rim" || extension == ".erf") {
        containers.push_back(iterator->path());
      }
    }
    std::sort(containers.begin(), containers.end());

    for (const auto& container_path : containers) {
      dao::content::Container container;
      try {
        container = dao::content::read_container(container_path);
      } catch (const std::exception& exception) {
        ++totals.errors;
        if (verbose) {
          std::cerr << container_path.string() << ": " << exception.what() << '\n';
        }
        continue;
      }
      if (!container.supported) {
        continue;
      }
      const auto relative = container_path.lexically_relative(root).string();
      bool counted = false;
      for (const auto& entry : container.entries) {
        if (!has_extension(entry.name, ".rml")) {
          continue;
        }
        if (!counted) {
          ++totals.containers;
          counted = true;
        }
        try {
          const auto payload = dao::content::read_entry_payload(container_path, entry.name);
          emit(lines, totals, payload, relative + ":" + entry.name, verbose);
        } catch (const std::exception& exception) {
          ++totals.errors;
          if (verbose) {
            std::cerr << relative << ":" << entry.name << ": " << exception.what() << '\n';
          }
        }
      }
    }

    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) {
      std::cout << line << '\n';
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "containers\t" << totals.containers << '\n';
    std::cerr << "files\t" << totals.files << '\n';
    std::cerr << "models\t" << totals.models << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-rml-scan: " << exception.what() << '\n';
    return 2;
  }
}
