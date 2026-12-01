#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/hash/fnv1a.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kGff4Extensions[] = {".arl", ".cif", ".rml", ".gff", ".phy"};

// Top-level fields read by area_layout.py.
dao::gff4::LabelSet area_metadata_labels() {
  return {3011, 3012, 3016, 3020, 3024, 3025, 3027, 3122, 3123, 3124, 3125, 3126,
          3127, 3128, 3129, 3134, 3138, 3139, 3148, 3149, 3150, 3152, 3377, 3802};
}

// Navigation grid lists skipped by area_layout.py at any depth.
dao::gff4::LabelSet navi_bulk_labels() {
  return {3092, 3093, 3095, 3096, 3114, 3117, 3118, 3745};
}

// Top-level fields read by room_layout.py.
dao::gff4::LabelSet room_metadata_labels() {
  return {4, 5, 3050, 3165, 3166, 3167, 3168, 3169, 3373, 3374};
}

// Mesh data skipped by phy_scene.py.
dao::gff4::LabelSet mesh_bulk_labels() { return {6077}; }

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] bool has_gff4_extension(const std::string& name) {
  const auto extension = lower(fs::path(name).extension().string());
  return std::find(std::begin(kGff4Extensions), std::end(kGff4Extensions), extension) !=
         std::end(kGff4Extensions);
}

[[nodiscard]] bool looks_like_gff4(std::span<const std::byte> data) {
  return data.size() >= 16 && data[0] == std::byte{'G'} && data[1] == std::byte{'F'} &&
         data[2] == std::byte{'F'} && data[3] == std::byte{' '};
}

[[nodiscard]] std::string ascii_at(std::span<const std::byte> data, std::size_t offset,
                                   std::size_t count) {
  std::string out;
  out.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    out.push_back(std::to_integer<char>(data[offset + index]));
  }
  return out;
}

void hash_value(dao::hash::Fnv1a64& hasher, const dao::gff4::Value4& value);
void hash_struct(dao::hash::Fnv1a64& hasher, const dao::gff4::Struct4& structure);

void hash_value(dao::hash::Fnv1a64& hasher, const dao::gff4::Value4& value) {
  using dao::gff4::ValueKind;
  switch (value.kind) {
    case ValueKind::none:
      hasher.u8('n');
      break;
    case ValueKind::integer:
      hasher.u8('i');
      hasher.i64(value.integer);
      break;
    case ValueKind::number:
      hasher.u8('d');
      hasher.f64(value.number);
      break;
    case ValueKind::text:
      hasher.u8('s');
      hasher.str(value.text);
      break;
    case ValueKind::tlk:
      hasher.u8('k');
      hasher.u32(value.strref);
      hasher.str(value.text);
      break;
    case ValueKind::numbers:
      hasher.u8('v');
      hasher.u32(static_cast<std::uint32_t>(value.numbers.size()));
      for (const auto number : value.numbers) {
        hasher.f64(number);
      }
      break;
    case ValueKind::struct_value:
      hash_struct(hasher, *value.structure);
      break;
    case ValueKind::list:
      hasher.u8('L');
      hasher.u32(static_cast<std::uint32_t>(value.list.size()));
      for (const auto& item : value.list) {
        hash_value(hasher, item);
      }
      break;
  }
}

void hash_struct(dao::hash::Fnv1a64& hasher, const dao::gff4::Struct4& structure) {
  hasher.u8('S');
  hasher.u32(static_cast<std::uint32_t>(structure.template_index));
  hasher.u32(structure.label);
  hasher.u32(structure.position);
  hasher.u32(static_cast<std::uint32_t>(structure.fields.size()));
  for (const auto& field : structure.fields) {
    hasher.u32(field.label);
    hasher.u32(field.type);
    hasher.u8(field.is_list ? 1 : 0);
    hasher.str(field.type_name);
    hash_value(hasher, field.value);
  }
}

void count_value(const dao::gff4::Value4& value, std::uint64_t& structs, std::uint64_t& fields);

void count_struct(const dao::gff4::Struct4& structure, std::uint64_t& structs,
                  std::uint64_t& fields) {
  ++structs;
  fields += structure.fields.size();
  for (const auto& field : structure.fields) {
    count_value(field.value, structs, fields);
  }
}

void count_value(const dao::gff4::Value4& value, std::uint64_t& structs, std::uint64_t& fields) {
  using dao::gff4::ValueKind;
  if (value.kind == ValueKind::struct_value) {
    count_struct(*value.structure, structs, fields);
  } else if (value.kind == ValueKind::list) {
    for (const auto& item : value.list) {
      count_value(item, structs, fields);
    }
  }
}

enum class Mode { full, area, room, physics };

[[nodiscard]] Mode mode_for(std::string_view file_type) {
  if (file_type == "ARL ") {
    return Mode::area;
  }
  if (file_type == "RML ") {
    return Mode::room;
  }
  if (file_type == "PHY ") {
    return Mode::physics;
  }
  return Mode::full;
}

struct Totals {
  std::uint64_t files = 0;
  std::uint64_t structs = 0;
  std::uint64_t fields = 0;
  std::uint64_t errors = 0;
  std::uint64_t skipped = 0;
};

void process(std::vector<std::string>& lines, Totals& totals, std::span<const std::byte> data,
             const std::string& label, bool verbose) {
  if (!looks_like_gff4(data)) {
    ++totals.skipped;
    return;
  }
  const auto file_type = ascii_at(data, 12, 4);
  const auto mode = mode_for(file_type);

  const dao::gff4::LabelSet* include = nullptr;
  dao::gff4::LabelSet skip;
  switch (mode) {
    case Mode::area: {
      static const auto labels = area_metadata_labels();
      static const auto bulk = navi_bulk_labels();
      include = &labels;
      skip = bulk;
      break;
    }
    case Mode::room: {
      static const auto labels = room_metadata_labels();
      include = &labels;
      break;
    }
    case Mode::physics: {
      static const auto bulk = mesh_bulk_labels();
      skip = bulk;
      break;
    }
    case Mode::full:
      break;
  }

  try {
    const auto file = dao::gff4::parse_gff4_selected(data, include, skip, label);
    std::uint64_t structs = 0;
    std::uint64_t fields = 0;
    count_struct(*file.top_level, structs, fields);
    dao::hash::Fnv1a64 hasher;
    hash_struct(hasher, *file.top_level);
    ++totals.files;
    totals.structs += structs;
    totals.fields += fields;
    std::ostringstream line;
    line << label << '\t' << file.header.file_type << '\t' << structs << '\t' << fields << '\t'
         << std::hex << std::setw(16) << std::setfill('0') << hasher.value();
    lines.push_back(line.str());
  } catch (const std::exception& exception) {
    ++totals.errors;
    if (verbose) {
      std::cerr << label << ": " << exception.what() << '\n';
    }
  }
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw std::runtime_error("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw std::runtime_error("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw std::runtime_error("short read for " + path.string());
    }
  }
  return data;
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
        std::cout << "usage: dao-gff4-values <root> [-v]\n";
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
    std::vector<fs::path> files;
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
      } else if (has_gff4_extension(iterator->path().filename().string())) {
        files.push_back(iterator->path());
      }
    }
    std::sort(files.begin(), files.end());
    std::sort(containers.begin(), containers.end());

    for (const auto& path : files) {
      try {
        const auto data = read_file_bytes(path);
        process(lines, totals, data, path.lexically_relative(root).string(), verbose);
      } catch (const std::exception& exception) {
        ++totals.errors;
        if (verbose) {
          std::cerr << path.string() << ": " << exception.what() << '\n';
        }
      }
    }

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
      for (const auto& entry : container.entries) {
        if (!has_gff4_extension(entry.name)) {
          continue;
        }
        try {
          const auto payload = dao::content::read_entry_payload(container_path, entry.name);
          process(lines, totals, payload, relative + ":" + entry.name, verbose);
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
    std::cerr << "files\t" << totals.files << '\n';
    std::cerr << "structs\t" << totals.structs << '\n';
    std::cerr << "fields\t" << totals.fields << '\n';
    std::cerr << "skipped\t" << totals.skipped << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-gff4-values: " << exception.what() << '\n';
    return 2;
  }
}
