#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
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

#include "dao/hash/fnv1a.hpp"
#include "dao/world/area_layout.hpp"
#include "dao/world/navigation.hpp"

namespace fs = std::filesystem;
using dao::world::AreaLayout;
using dao::world::NavigationGrid;
using dao::world::TypedArray;
using dao::world::Vector3;

namespace {

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] std::string optional_integer(const std::optional<std::int64_t>& value) {
  return value ? std::to_string(*value) : "-";
}

[[nodiscard]] std::string optional_boolean(const std::optional<bool>& value) {
  if (!value) {
    return "-";
  }
  return *value ? "1" : "0";
}

[[nodiscard]] std::string required_boolean(bool value) { return value ? "1" : "0"; }

[[nodiscard]] std::string format_number(double value) {
  if (std::isnan(value)) {
    return "nan";
  }
  std::ostringstream text;
  text << std::fixed << std::setprecision(6) << value;
  return text.str();
}

[[nodiscard]] std::string optional_number(const std::optional<double>& value) {
  if (!value) {
    return "-";
  }
  return format_number(*value);
}

[[nodiscard]] std::string optional_vector(const std::optional<Vector3>& value) {
  if (!value) {
    return "-";
  }
  std::string text;
  for (std::size_t index = 0; index < value->size(); ++index) {
    if (index != 0) {
      text.push_back(' ');
    }
    text += format_number((*value)[index]);
  }
  return text;
}

[[nodiscard]] std::string array_range(const std::optional<TypedArray>& array) {
  if (!array) {
    return "-";
  }
  return array->range_text().value_or("-");
}

[[nodiscard]] std::string array_count(std::uint32_t count) {
  return std::to_string(count);
}

void hash_optional_integer(dao::hash::Fnv1a64& hasher,
                           const std::optional<std::int64_t>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.i64(*value);
  }
}

void hash_optional_number(dao::hash::Fnv1a64& hasher, const std::optional<double>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.f64(*value);
  }
}

void hash_optional_bool(dao::hash::Fnv1a64& hasher, const std::optional<bool>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    hasher.u8(*value ? 1 : 0);
  }
}

void hash_optional_vector(dao::hash::Fnv1a64& hasher,
                          const std::optional<Vector3>& value) {
  hasher.u8(value ? 1 : 0);
  if (value) {
    for (const auto component : *value) {
      hasher.f64(component);
    }
  }
}

void hash_array(dao::hash::Fnv1a64& hasher, const std::optional<TypedArray>& array) {
  hasher.u8(array ? 1 : 0);
  if (!array) {
    return;
  }
  hasher.u32(array->element_type);
  hasher.u32(static_cast<std::uint32_t>(array->element_size));
  hasher.u32(array->count);
  hasher.add(array->bytes);
}

[[nodiscard]] std::uint64_t digest(const AreaLayout& layout,
                                   const std::optional<NavigationGrid>& navigation) {
  dao::hash::Fnv1a64 hasher;
  hash_optional_integer(hasher, layout.area_id);
  hasher.str(layout.area_name);
  hasher.str(layout.layout_name);
  hasher.str(layout.start_point_name);
  hasher.str(layout.skydome_model);
  hasher.str(layout.global_wind);
  hash_optional_vector(hasher, layout.center);
  hash_optional_vector(hasher, layout.minimap_lower_left);
  hash_optional_vector(hasher, layout.minimap_upper_right);
  hash_optional_integer(hasher, layout.cutoff_height);
  hash_optional_bool(hasher, layout.cutoff_enabled);
  hash_optional_integer(hasher, layout.light_subset_entries);
  hasher.u32(static_cast<std::uint32_t>(layout.rooms.size()));
  for (const auto& room : layout.rooms) {
    hash_optional_integer(hasher, room.room_id);
    hasher.str(room.file);
    hash_optional_vector(hasher, room.lower_left);
    hash_optional_vector(hasher, room.upper_right);
  }
  hasher.u8(layout.navigation ? 1 : 0);
  if (layout.navigation) {
    const auto& info = *layout.navigation;
    hash_optional_integer(hasher, info.columns);
    hash_optional_integer(hasher, info.rows);
    hash_optional_number(hasher, info.cell_size);
    hash_optional_number(hasher, info.clearance);
    hash_optional_vector(hasher, info.base_position);
    hash_optional_vector(hasher, info.normal);
    hash_optional_integer(hasher, info.abstract_sector_size);
    hash_optional_number(hasher, info.link_room_id);
    hasher.u8(info.has_static_physics ? 1 : 0);
    hasher.u8(info.bulk_lists_skipped ? 1 : 0);
  }
  hasher.u8(layout.chunk ? 1 : 0);
  if (layout.chunk) {
    hasher.u8(layout.chunk->is_chunk ? 1 : 0);
    hash_optional_integer(hasher, layout.chunk->rows);
    hash_optional_integer(hasher, layout.chunk->columns);
    hash_optional_number(hasher, layout.chunk->width);
    hash_optional_number(hasher, layout.chunk->height);
  }
  if (navigation) {
    hash_array(hasher, navigation->data);
    hash_array(hasher, navigation->heights);
    hash_array(hasher, navigation->room_ids);
    hash_array(hasher, navigation->links);
    hash_array(hasher, navigation->link_ids);
  } else {
    hash_array(hasher, std::nullopt);
    hash_array(hasher, std::nullopt);
    hash_array(hasher, std::nullopt);
    hash_array(hasher, std::nullopt);
    hash_array(hasher, std::nullopt);
  }
  return hasher.value();
}

[[nodiscard]] std::string line_for(const std::string& relative, const AreaLayout& layout,
                                   const std::optional<NavigationGrid>& navigation) {
  const NavigationGrid* grid = navigation ? &*navigation : nullptr;
  std::vector<std::string> columns;
  columns.push_back(relative);
  columns.push_back(optional_integer(layout.area_id));
  columns.push_back(layout.area_name);
  columns.push_back(layout.layout_name);
  columns.push_back(layout.start_point_name);
  columns.push_back(layout.skydome_model);
  columns.push_back(layout.global_wind);
  columns.push_back(optional_vector(layout.center));
  columns.push_back(optional_vector(layout.minimap_lower_left));
  columns.push_back(optional_vector(layout.minimap_upper_right));
  columns.push_back(optional_integer(layout.cutoff_height));
  columns.push_back(optional_boolean(layout.cutoff_enabled));
  columns.push_back(optional_integer(layout.light_subset_entries));
  columns.push_back(std::to_string(layout.rooms.size()));
  columns.push_back(required_boolean(navigation.has_value()));
  columns.push_back(grid ? optional_integer(grid->columns) : "-");
  columns.push_back(grid ? optional_integer(grid->rows) : "-");
  columns.push_back(grid ? optional_number(grid->cell_size) : "-");
  columns.push_back(grid ? optional_number(grid->clearance) : "-");
  columns.push_back(grid ? optional_vector(grid->base_position) : "-");
  columns.push_back(grid ? optional_vector(grid->normal) : "-");
  columns.push_back(grid ? optional_integer(grid->abstract_sector_size) : "-");
  columns.push_back(grid ? optional_number(grid->link_room_id) : "-");
  columns.push_back(layout.navigation
                        ? required_boolean(layout.navigation->has_static_physics)
                        : "-");
  columns.push_back(required_boolean(layout.chunk.has_value()));
  columns.push_back(layout.chunk ? required_boolean(layout.chunk->is_chunk) : "-");
  columns.push_back(layout.chunk ? optional_integer(layout.chunk->rows) : "-");
  columns.push_back(layout.chunk ? optional_integer(layout.chunk->columns) : "-");
  columns.push_back(layout.chunk ? optional_number(layout.chunk->width) : "-");
  columns.push_back(layout.chunk ? optional_number(layout.chunk->height) : "-");
  if (grid) {
    columns.push_back(array_count(grid->data_count));
    columns.push_back(array_range(grid->data));
    columns.push_back(array_count(grid->height_count));
    columns.push_back(array_range(grid->heights));
    columns.push_back(array_count(grid->room_id_count));
    columns.push_back(array_range(grid->room_ids));
    columns.push_back(array_count(grid->link_count));
    columns.push_back(array_range(grid->links));
    columns.push_back(array_count(grid->link_id_count));
    columns.push_back(array_range(grid->link_ids));
  } else {
    for (int index = 0; index < 10; ++index) {
      columns.push_back(index % 2 == 0 ? "0" : "-");
    }
  }
  std::ostringstream hex;
  hex << std::hex << std::setw(16) << std::setfill('0') << digest(layout, navigation);
  columns.push_back(hex.str());

  std::string line;
  for (const auto& column : columns) {
    if (!line.empty()) {
      line.push_back('\t');
    }
    line += column;
  }
  return line;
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
        std::cout << "usage: dao-area-layout-scan <root> [-v]\n";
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
    std::vector<fs::path> files;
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
      if (lower(iterator->path().extension().string()) == ".arl") {
        files.push_back(iterator->path());
      }
    }
    std::sort(files.begin(), files.end());

    std::vector<std::string> lines;
    std::uint64_t errors = 0;
    std::uint64_t rooms = 0;
    std::uint64_t cells = 0;
    for (const auto& path : files) {
      const auto relative = path.lexically_relative(root).generic_string();
      std::vector<std::byte> data;
      try {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
          throw std::runtime_error("cannot open");
        }
        stream.seekg(0, std::ios::end);
        const auto size = stream.tellg();
        if (size < 0) {
          throw std::runtime_error("cannot size");
        }
        stream.seekg(0, std::ios::beg);
        data.resize(static_cast<std::size_t>(size));
        if (!data.empty()) {
          stream.read(reinterpret_cast<char*>(data.data()),
                      static_cast<std::streamsize>(data.size()));
        }
        if (!stream) {
          throw std::runtime_error("cannot read");
        }
      } catch (const std::exception& exception) {
        ++errors;
        if (verbose) {
          std::cerr << relative << ": " << exception.what() << '\n';
        }
        continue;
      }

      try {
        const auto layout = dao::world::parse_area_layout(data, relative);
        std::optional<NavigationGrid> navigation;
        try {
          navigation = dao::world::parse_navigation(data, relative, true);
        } catch (const dao::world::NavigationError& exception) {
          if (verbose) {
            std::cerr << relative << ": navigation absent: " << exception.what() << '\n';
          }
        }
        rooms += layout.rooms.size();
        if (navigation && navigation->cells()) {
          cells += static_cast<std::uint64_t>(*navigation->cells());
        }
        lines.push_back(line_for(relative, layout, navigation));
      } catch (const std::exception& exception) {
        ++errors;
        if (verbose) {
          std::cerr << relative << ": " << exception.what() << '\n';
        }
      }
    }

    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) {
      std::cout << line << '\n';
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    std::cerr << "files\t" << files.size() << '\n';
    std::cerr << "read\t" << lines.size() << '\n';
    std::cerr << "rooms\t" << rooms << '\n';
    std::cerr << "cells\t" << cells << '\n';
    std::cerr << "errors\t" << errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-area-layout-scan: " << exception.what() << '\n';
    return 2;
  }
}
