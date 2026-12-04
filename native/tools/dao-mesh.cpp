#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/container.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/json/writer.hpp"
#include "dao/world/mesh.hpp"

namespace fs = std::filesystem;
using dao::content::ResourceManager;
using dao::content::ResourceManagerOptions;
using dao::world::Mesh;
using dao::world::MeshChunk;

namespace {

[[nodiscard]] std::string hex_digest(std::uint64_t value) {
  std::ostringstream text;
  text << std::hex << std::setw(16) << std::setfill('0') << value;
  return text.str();
}

void write_bounds(dao::json::Writer& writer, const std::optional<dao::world::MeshBounds>& bounds) {
  if (!bounds) {
    writer.null();
    return;
  }
  writer.begin_object();
  writer.key("minimum");
  writer.begin_array();
  for (const auto value : bounds->minimum) {
    writer.value(static_cast<double>(value));
  }
  writer.end_array();
  writer.key("maximum");
  writer.begin_array();
  for (const auto value : bounds->maximum) {
    writer.value(static_cast<double>(value));
  }
  writer.end_array();
  writer.key("sphere_center");
  writer.begin_array();
  for (const auto value : bounds->sphere_center) {
    writer.value(static_cast<double>(value));
  }
  writer.end_array();
  writer.key("sphere_radius");
  writer.value(static_cast<double>(bounds->sphere_radius));
  writer.end_object();
}

void write_chunk(dao::json::Writer& writer, const MeshChunk& chunk) {
  writer.begin_object();
  writer.key("name");
  writer.value(chunk.name);
  writer.key("vertex_stride");
  writer.value(static_cast<std::int64_t>(chunk.vertex_stride));
  writer.key("vertex_count");
  writer.value(static_cast<std::int64_t>(chunk.vertex_count));
  writer.key("index_count");
  writer.value(static_cast<std::int64_t>(chunk.index_count));
  writer.key("vertex_offset");
  writer.value(static_cast<std::int64_t>(chunk.vertex_offset));
  writer.key("index_start");
  writer.value(static_cast<std::int64_t>(chunk.index_start));
  writer.key("vertex_count_alt");
  writer.value(static_cast<std::int64_t>(chunk.vertex_count_alt));
  writer.key("index_width");
  writer.value(static_cast<std::int64_t>(chunk.index_width));
  writer.key("declaration");
  writer.begin_array();
  for (const auto& element : chunk.declaration) {
    writer.begin_object();
    writer.key("usage");
    writer.value(static_cast<std::int64_t>(element.usage));
    writer.key("usage_name");
    writer.value(element.usage_name);
    writer.key("type");
    writer.value(static_cast<std::int64_t>(element.type));
    writer.key("type_name");
    writer.value(element.type_name);
    writer.key("offset");
    writer.value(static_cast<std::int64_t>(element.offset));
    writer.key("stream");
    writer.value(static_cast<std::int64_t>(element.stream));
    writer.key("method");
    writer.value(static_cast<std::int64_t>(element.method));
    writer.key("usage_index");
    writer.value(static_cast<std::int64_t>(element.usage_index));
    writer.key("components");
    writer.value(static_cast<std::int64_t>(element.components));
    writer.key("storage");
    writer.value(static_cast<std::int64_t>(element.storage));
    writer.key("normalized");
    writer.value(element.normalized);
    writer.end_object();
  }
  writer.end_array();
  writer.key("bounds");
  write_bounds(writer, chunk.bounds);
  writer.end_object();
}

void write_mesh(dao::json::Writer& writer, const Mesh& mesh) {
  writer.begin_object();
  writer.key("name");
  writer.value(mesh.name);
  writer.key("flags");
  writer.value(static_cast<std::int64_t>(mesh.flags));
  writer.key("flag_byte");
  writer.value(static_cast<std::int64_t>(mesh.flag_byte));
  writer.key("vertex_data_size");
  writer.value(mesh.vertex_data_size);
  writer.key("index_data_size");
  writer.value(mesh.index_data_size);
  writer.key("chunks");
  writer.begin_array();
  for (const auto& chunk : mesh.chunks) {
    write_chunk(writer, chunk);
  }
  writer.end_array();
  writer.key("digest");
  writer.value(hex_digest(mesh.digest));
  writer.end_object();
}

[[nodiscard]] int scan(const ResourceManager& manager, bool verbose) {
  const auto started = std::chrono::steady_clock::now();
  std::uint64_t resources = 0;
  std::uint64_t readable = 0;
  std::uint64_t protected_v22 = 0;
  std::uint64_t errors = 0;
  std::uint64_t chunks = 0;
  std::uint64_t multi_chunk = 0;
  for (const auto& name : manager.list_extension(".msh")) {
    ++resources;
    const auto resolution = manager.resolve(name);
    if (!resolution.winner) {
      continue;
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      ++protected_v22;
      continue;
    }
    try {
      const auto bytes =
          dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
      const auto mesh = dao::world::parse_msh(bytes, candidate.name);
      ++readable;
      chunks += mesh.chunks.size();
      if (mesh.chunks.size() > 1) {
        ++multi_chunk;
      }
      if (verbose) {
        std::cout << candidate.container << '\t' << candidate.name << '\t' << mesh.name << '\t'
                  << mesh.chunks.size() << '\t' << hex_digest(mesh.digest) << '\n';
      }
    } catch (const std::exception& error) {
      ++errors;
      std::cerr << "error\t" << candidate.container << '\t' << candidate.name << '\t'
                << error.what() << '\n';
    }
  }
  const auto seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::cerr << "resources\t" << resources << '\n'
            << "readable\t" << readable << '\n'
            << "protected_v22\t" << protected_v22 << '\n'
            << "chunks\t" << chunks << '\n'
            << "multi_chunk\t" << multi_chunk << '\n'
            << "errors\t" << errors << '\n'
            << "seconds\t" << std::fixed << std::setprecision(2) << seconds << '\n';
  return errors == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    fs::path target;
    std::optional<std::string> resource;
    ResourceManagerOptions options;
    bool scan_mode = false;
    bool pretty = false;
    bool verbose = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-mesh <file.msh>\n"
                     "       dao-mesh <root> --scan [--language <tag>] [--addin <name>] "
                     "[--include-disabled] [-v]\n"
                     "       dao-mesh <root> --resource <name.msh> [--pretty]\n";
        return 0;
      }
      if (argument == "--scan") {
        scan_mode = true;
      } else if (argument == "--resource") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--resource requires a resource name");
        }
        resource = argv[++index];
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
      } else if (target.empty()) {
        target = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (target.empty()) {
      throw std::runtime_error("missing mesh file or installation root");
    }

    if (!scan_mode && !resource) {
      const auto mesh = dao::world::read_msh(target);
      dao::json::Writer writer(pretty);
      write_mesh(writer, mesh);
      std::cout << writer.take() << '\n';
      return 0;
    }

    ResourceManager manager(target, std::move(options));
    if (scan_mode) {
      return scan(manager, verbose);
    }

    const auto resolution = manager.resolve(*resource);
    if (!resolution.winner) {
      throw dao::world::MeshError("mesh resource was not found: " + *resource);
    }
    const auto& candidate = *resolution.winner;
    if (candidate.version && *candidate.version == "V2.2") {
      throw dao::world::MeshError(
          "mesh resource is in protected V2.2 content; payload remains opaque");
    }
    const auto bytes =
        dao::content::read_entry_payload(manager.root() / candidate.container, candidate.name);
    const auto mesh = dao::world::parse_msh(bytes, candidate.name);
    dao::json::Writer writer(pretty);
    write_mesh(writer, mesh);
    std::cout << writer.take() << '\n';
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "dao-mesh: " << error.what() << '\n';
    return 2;
  }
}
