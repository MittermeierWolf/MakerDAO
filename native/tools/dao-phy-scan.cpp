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
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/hash/fnv1a.hpp"
#include "dao/physics/phy_scene.hpp"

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

[[nodiscard]] bool looks_like_gff4(std::span<const std::byte> data) {
  return data.size() >= 16 && data[0] == std::byte{'G'} && data[1] == std::byte{'F'} &&
         data[2] == std::byte{'F'} && data[3] == std::byte{' '};
}

void hash_optional_doubles(dao::hash::Fnv1a64& hasher,
                           const std::optional<std::array<double, 3>>& values) {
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

[[nodiscard]] std::uint64_t digest(const dao::physics::PhyScene& scene) {
  dao::hash::Fnv1a64 hasher;
  hasher.str(scene.name);
  hasher.u32(static_cast<std::uint32_t>(scene.shapes.size()));
  for (const auto& shape : scene.shapes) {
    hasher.str(std::string(dao::physics::to_string(shape.kind)));
    hasher.str(shape.name);
    hasher.u8(shape.rotation ? 1 : 0);
    if (shape.rotation) {
      for (const auto value : *shape.rotation) {
        hasher.f64(value);
      }
    }
    hash_optional_doubles(hasher, shape.position);
    hash_optional_number(hasher, shape.parameter);
    hash_optional_number(hasher, shape.radius);
    hash_optional_number(hasher, shape.height);
    hash_optional_doubles(hasher, shape.dimensions);
    hasher.u8(shape.mesh ? 1 : 0);
    if (shape.mesh) {
      hasher.u32(shape.mesh->flags);
      hasher.f64(static_cast<double>(shape.mesh->scale));
      hasher.u32(static_cast<std::uint32_t>(shape.mesh->vertex_count()));
      hasher.u32(static_cast<std::uint32_t>(shape.mesh->triangle_count()));
      for (const auto value : shape.mesh->vertices) {
        hasher.f64(static_cast<double>(value));
      }
      for (const auto value : shape.mesh->triangles) {
        hasher.u32(value);
      }
    }
  }
  return hasher.value();
}

struct Totals {
  std::uint64_t files = 0;
  std::uint64_t skipped = 0;
  std::uint64_t errors = 0;
  std::uint64_t shapes = 0;
  std::uint64_t meshes = 0;
  std::uint64_t vertices = 0;
  std::uint64_t triangles = 0;
};

[[nodiscard]] std::string counts_for(const dao::physics::PhyScene& scene) {
  std::array<std::uint64_t, 4> counts{};
  for (const auto& shape : scene.shapes) {
    switch (shape.kind) {
      case dao::physics::ShapeKind::sphere:
        ++counts[0];
        break;
      case dao::physics::ShapeKind::box:
        ++counts[1];
        break;
      case dao::physics::ShapeKind::capsule:
        ++counts[2];
        break;
      case dao::physics::ShapeKind::mesh:
        ++counts[3];
        break;
      case dao::physics::ShapeKind::unknown:
        break;
    }
  }
  std::ostringstream stream;
  stream << counts[0] << '\t' << counts[1] << '\t' << counts[2] << '\t' << counts[3];
  return stream.str();
}

/// Digest of the semantic fields the geometry digest does not cover.
[[nodiscard]] std::uint64_t attrs_digest(const dao::physics::PhyScene& scene) {
  dao::hash::Fnv1a64 hasher;
  if (!scene.volume) {
    hasher.u8(0);
  } else {
    hasher.u8(1);
    hasher.f64(*scene.volume);
  }
  hasher.u32(static_cast<std::uint32_t>(scene.shapes.size()));
  for (const auto& shape : scene.shapes) {
    if (!shape.group) {
      hasher.u8(0);
    } else {
      hasher.u8(1);
      // Two 32-bit halves: the hasher has no 64-bit write, and the oracle spends
      // the same two words.
      const auto group = static_cast<std::uint64_t>(*shape.group);
      hasher.u32(static_cast<std::uint32_t>(group & 0xFFFFFFFFU));
      hasher.u32(static_cast<std::uint32_t>((group >> 32) & 0xFFFFFFFFU));
    }
    hasher.u32(shape.collision_mask);
    hasher.u8(shape.allow_emitter_spawn.value_or(false) ? 1 : 0);
    hasher.u8(shape.fadeable.value_or(false) ? 1 : 0);
    hasher.str(shape.material);
  }
  return hasher.value();
}

void emit(std::vector<std::string>& lines, Totals& totals, std::span<const std::byte> data,
          const std::string& label, bool verbose) {
  if (!looks_like_gff4(data)) {
    ++totals.skipped;
    return;
  }
  try {
    const auto scene = dao::physics::parse_phy(data, label);
    ++totals.files;
    totals.shapes += scene.shapes.size();
    totals.meshes += scene.mesh_count();
    totals.vertices += scene.vertex_count();
    totals.triangles += scene.triangle_count();
    std::ostringstream line;
    line << label << '\t' << scene.name << '\t' << scene.shapes.size() << '\t'
         << scene.mesh_count() << '\t' << scene.vertex_count() << '\t' << scene.triangle_count()
         << '\t' << counts_for(scene) << '\t' << std::hex << std::setw(16) << std::setfill('0')
         << digest(scene) << '\t' << std::setw(16) << attrs_digest(scene);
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
        std::cout << "usage: dao-phy-scan <root> [-v]\n";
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
      } else if (extension == ".phy") {
        files.push_back(iterator->path());
      }
    }
    std::sort(files.begin(), files.end());
    std::sort(containers.begin(), containers.end());

    for (const auto& path : files) {
      try {
        const auto data = read_file_bytes(path);
        emit(lines, totals, data, path.lexically_relative(root).string(), verbose);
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
        if (!has_extension(entry.name, ".phy")) {
          continue;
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
    std::cerr << "files\t" << totals.files << '\n';
    std::cerr << "skipped\t" << totals.skipped << '\n';
    std::cerr << "errors\t" << totals.errors << '\n';
    std::cerr << "shapes\t" << totals.shapes << '\n';
    std::cerr << "meshes\t" << totals.meshes << '\n';
    std::cerr << "vertices\t" << totals.vertices << '\n';
    std::cerr << "triangles\t" << totals.triangles << '\n';
    std::cerr << "elapsed\t" << std::fixed << std::setprecision(2) << elapsed.count() << " s\n";
    return totals.errors == 0 ? 0 : 1;
  } catch (const std::exception& exception) {
    std::cerr << "dao-phy-scan: " << exception.what() << '\n';
    return 2;
  }
}
