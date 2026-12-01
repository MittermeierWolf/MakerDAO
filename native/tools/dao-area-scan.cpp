#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/gff3/gff3.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

class Hasher {
 public:
  void add(std::span<const std::byte> bytes) {
    for (const auto value : bytes) {
      hash_ ^= std::to_integer<unsigned char>(value);
      hash_ *= kFnvPrime;
    }
  }

  void add(std::string_view text) {
    add(std::span<const std::byte>(reinterpret_cast<const std::byte*>(text.data()), text.size()));
  }

  void u32(std::uint32_t value) {
    std::byte bytes[4];
    for (std::size_t index = 0; index < 4; ++index) {
      bytes[index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
    }
    add(bytes);
  }

  void u64(std::uint64_t value) {
    std::byte bytes[8];
    for (std::size_t index = 0; index < 8; ++index) {
      bytes[index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
    }
    add(bytes);
  }

  void i64(std::int64_t value) { u64(std::bit_cast<std::uint64_t>(value)); }
  void f64(double value) { u64(std::bit_cast<std::uint64_t>(value)); }

  void str(std::string_view text) {
    u32(static_cast<std::uint32_t>(text.size()));
    add(text);
  }

  [[nodiscard]] std::uint64_t value() const { return hash_; }

 private:
  std::uint64_t hash_ = kFnvOffset;
};

void hash_struct(Hasher& hasher, const dao::gff3::Struct3& value, std::set<std::uint32_t>& active);

void hash_value(Hasher& hasher, const dao::gff3::Value& value, std::set<std::uint32_t>& active) {
  using namespace dao::gff3;
  if (const auto* number = std::get_if<std::int64_t>(&value.storage)) {
    hasher.add("i");
    hasher.i64(*number);
  } else if (const auto* real = std::get_if<double>(&value.storage)) {
    hasher.add("d");
    hasher.f64(*real);
  } else if (const auto* text = std::get_if<std::string>(&value.storage)) {
    hasher.add("s");
    hasher.str(*text);
  } else if (const auto* loc = std::get_if<LocString>(&value.storage)) {
    hasher.add("l");
    hasher.u32(loc->total_size);
    hasher.u32(loc->string_ref);
    hasher.u32(static_cast<std::uint32_t>(loc->strings.size()));
    for (const auto& [language, content] : loc->strings) {
      hasher.u32(language);
      hasher.str(content);
    }
  } else if (const auto* raw = std::get_if<VoidValue>(&value.storage)) {
    hasher.add("v");
    hasher.u32(raw->offset);
  } else if (const auto* child = std::get_if<StructPtr>(&value.storage)) {
    if (*child) {
      hash_struct(hasher, **child, active);
    }
  } else if (const auto* list = std::get_if<std::vector<StructPtr>>(&value.storage)) {
    hasher.add("L");
    hasher.u32(static_cast<std::uint32_t>(list->size()));
    for (const auto& entry : *list) {
      if (entry) {
        hash_struct(hasher, *entry, active);
      }
    }
  }
}

void hash_struct(Hasher& hasher, const dao::gff3::Struct3& value, std::set<std::uint32_t>& active) {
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

[[nodiscard]] std::uint64_t hash_file(const dao::gff3::GFF3File& file) {
  Hasher hasher;
  hasher.str(file.header.file_type);
  hasher.str(file.header.version);
  hasher.u32(file.struct_count);
  std::set<std::uint32_t> active;
  if (file.root) {
    hash_struct(hasher, *file.root, active);
  }
  return hasher.value();
}

[[nodiscard]] std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

[[nodiscard]] bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

[[nodiscard]] std::size_t list_size(const dao::gff3::Struct3& root, std::string_view label) {
  const auto* field = root.find(label);
  if (field == nullptr) {
    return 0;
  }
  const auto* list = std::get_if<std::vector<dao::gff3::StructPtr>>(&field->value.storage);
  return list == nullptr ? 0 : list->size();
}

struct Totals {
  std::uint64_t containers = 0;
  std::uint64_t files = 0;
  std::uint64_t structs = 0;
  std::uint64_t creatures = 0;
  std::uint64_t placeables = 0;
  std::uint64_t triggers = 0;
  std::uint64_t waypoints = 0;
  std::uint64_t sounds = 0;
  std::uint64_t stages = 0;
  std::uint64_t errors = 0;
};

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
        std::cout << "usage: dao-area-scan <root> [-v]\n";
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

    Totals totals;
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
      ++totals.containers;
      if (!container.supported) {
        continue;
      }
      for (const auto& entry : container.entries) {
        if (!ends_with(lower(entry.name), ".are")) {
          continue;
        }
        try {
          const auto payload = dao::content::read_entry_payload(container_path, entry.name);
          const auto file = dao::gff3::parse_gff3(payload, container_path.string() + ":" + entry.name);
          const auto creatures = list_size(*file.root, "CreatureList");
          const auto placeables = list_size(*file.root, "PlaceableList");
          const auto triggers = list_size(*file.root, "TriggerList");
          const auto waypoints = list_size(*file.root, "WaypointList");
          const auto sounds = list_size(*file.root, "SoundList");
          const auto stages = list_size(*file.root, "StageList");

          ++totals.files;
          totals.structs += file.struct_count;
          totals.creatures += creatures;
          totals.placeables += placeables;
          totals.triggers += triggers;
          totals.waypoints += waypoints;
          totals.sounds += sounds;
          totals.stages += stages;

          std::cout << fs::relative(container_path, root).string() << '\t' << entry.name << '\t'
                    << file.struct_count << '\t' << creatures << '\t' << placeables << '\t'
                    << triggers << '\t' << waypoints << '\t' << sounds << '\t' << stages << '\t'
                    << std::hex << std::setw(16) << std::setfill('0') << hash_file(file) << std::dec
                    << '\n';
        } catch (const std::exception& exception) {
          ++totals.errors;
          if (verbose) {
            std::cerr << container_path.string() << ":" << entry.name << ": " << exception.what()
                      << '\n';
          }
        }
      }
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
    const auto objects = totals.creatures + totals.placeables + totals.triggers +
                         totals.waypoints + totals.sounds + totals.stages;
    std::cerr << "containers\t" << totals.containers << '\n';
    std::cerr << "files\t" << totals.files << '\n';
    std::cerr << "structs\t" << totals.structs << '\n';
    std::cerr << "creatures\t" << totals.creatures << '\n';
    std::cerr << "placeables\t" << totals.placeables << '\n';
    std::cerr << "triggers\t" << totals.triggers << '\n';
    std::cerr << "waypoints\t" << totals.waypoints << '\n';
    std::cerr << "sounds\t" << totals.sounds << '\n';
    std::cerr << "stages\t" << totals.stages << '\n';
    std::cerr << "objects\t" << objects << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-area-scan: " << exception.what() << '\n';
    return 2;
  }
}
