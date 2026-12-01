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
  return data.size() >= 8 && data[0] == std::byte{'G'} && data[1] == std::byte{'F'} &&
         data[2] == std::byte{'F'} && data[3] == std::byte{' '};
}

void hash_tag(dao::hash::Fnv1a64& hasher, const std::optional<std::string>& tag) {
  if (tag.has_value()) {
    hasher.u8(1);
    hasher.str(*tag);
  } else {
    hasher.u8(0);
  }
}

[[nodiscard]] std::uint64_t digest(const dao::gff4::GFF4Structure& file) {
  dao::hash::Fnv1a64 hasher;
  hasher.str(file.header.signature);
  hasher.str(file.header.platform);
  hasher.str(file.header.file_type);
  hasher.str(file.header.type_version);
  hasher.u32(file.header.struct_count);
  hasher.u32(file.header.data_offset);
  hasher.u32(static_cast<std::uint32_t>(file.templates.size()));
  for (const auto& structure : file.templates) {
    hasher.u32(structure.index);
    hasher.u32(structure.label);
    hash_tag(hasher, structure.tag());
    hasher.u32(structure.size);
    hasher.u32(static_cast<std::uint32_t>(structure.fields.size()));
    for (const auto& field : structure.fields) {
      hasher.u32(field.label);
      hasher.u32(field.type);
      hasher.u32(field.flags);
      hasher.u32(field.offset);
      hash_tag(hasher, field.tag());
    }
  }
  return hasher.value();
}

[[nodiscard]] std::uint64_t total_fields(const dao::gff4::GFF4Structure& file) {
  std::uint64_t total = 0;
  for (const auto& structure : file.templates) {
    total += structure.fields.size();
  }
  return total;
}

struct Totals {
  std::uint64_t files = 0;
  std::uint64_t templates = 0;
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
  try {
    const auto file = dao::gff4::parse_gff4_structure(data, label);
    ++totals.files;
    totals.templates += file.templates.size();
    totals.fields += total_fields(file);
    std::ostringstream line;
    line << label << '\t' << file.header.file_type << '\t' << file.header.signature << '\t'
         << file.header.struct_count << '\t' << total_fields(file) << '\t' << std::hex
         << std::setw(16) << std::setfill('0') << digest(file);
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
        std::cout << "usage: dao-gff4-scan <root> [-v]\n";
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
        process(lines, totals, data, fs::relative(path, root).string(), verbose);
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
      const auto relative = fs::relative(container_path, root).string();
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
    std::cerr << "templates\t" << totals.templates << '\n';
    std::cerr << "fields\t" << totals.fields << '\n';
    std::cerr << "skipped\t" << totals.skipped << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-gff4-scan: " << exception.what() << '\n';
    return 2;
  }
}
