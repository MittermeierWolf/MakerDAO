// Headless render of an environment's room geometry (``RML``), no actors.
//
// The level of an area lives in ``<env>.rim`` containers (``core/env/<env>/``
// for the base game, ``Addins/<addin>/core/env/<env>/`` for DLC) as one
// ``.rml`` per room. Each ``RML`` lists placed models (``file``, ``position``,
// ``orientation``, ``scale``); the mesh is ``<file>.mmh``.
//
// This tool joins room layouts and the software backend so level geometry can
// be validated without the game: does a room resolve to meshes, and does it
// stand in the right place?

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/gff4/gff4.hpp"
#include "dao/platform/platform.hpp"
#include "dao/render/placement.hpp"
#include "dao/render/render.hpp"
#include "dao/world/model.hpp"
#include "dao/world/room_layout.hpp"

namespace fs = std::filesystem;
using dao::render::Mat4;

namespace {

std::string lower_ascii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
    return static_cast<char>(std::tolower(character));
  });
  return value;
}

/// ``y_up_to_z_up``: the model space of ``.mmh`` is Y-up, the area is Z-up.
Mat4 y_up_to_z_up() {
  Mat4 matrix;
  matrix.m[0] = 1.0F;
  matrix.m[5] = 0.0F;
  matrix.m[6] = 1.0F;
  matrix.m[9] = -1.0F;
  matrix.m[10] = 0.0F;
  matrix.m[15] = 1.0F;
  return matrix;
}

struct RoomMesh {
  std::vector<dao::render::Vertex> vertices;
  std::vector<std::uint32_t> indices;
};

struct Scene {
  RoomMesh mesh;
  std::array<float, 3> minimum{std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max()};
  std::array<float, 3> maximum{std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest(),
                               std::numeric_limits<float>::lowest()};

  void append(const dao::world::RenderModel& model, const Mat4& world) {
    for (const auto& submesh : model.submeshes) {
      const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
      for (const auto& source : submesh.vertices) {
        dao::render::Vertex vertex;
        vertex.px = world.m[0] * source.px + world.m[4] * source.py + world.m[8] * source.pz +
                    world.m[12];
        vertex.py = world.m[1] * source.px + world.m[5] * source.py + world.m[9] * source.pz +
                    world.m[13];
        vertex.pz = world.m[2] * source.px + world.m[6] * source.py + world.m[10] * source.pz +
                    world.m[14];
        float nx = world.m[0] * source.nx + world.m[4] * source.ny + world.m[8] * source.nz;
        float ny = world.m[1] * source.nx + world.m[5] * source.ny + world.m[9] * source.nz;
        float nz = world.m[2] * source.nx + world.m[6] * source.ny + world.m[10] * source.nz;
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length > 0.0F) {
          nx /= length;
          ny /= length;
          nz /= length;
        }
        vertex.nx = nx;
        vertex.ny = ny;
        vertex.nz = nz;
        vertex.u = source.u;
        vertex.v = source.v;
        for (int slot = 0; slot < 4; ++slot) {
          vertex.bones[slot] = 0;
          vertex.weights[slot] = slot == 0 ? 1.0F : 0.0F;
        }
        mesh.vertices.push_back(vertex);
        minimum[0] = std::min(minimum[0], vertex.px);
        minimum[1] = std::min(minimum[1], vertex.py);
        minimum[2] = std::min(minimum[2], vertex.pz);
        maximum[0] = std::max(maximum[0], vertex.px);
        maximum[1] = std::max(maximum[1], vertex.py);
        maximum[2] = std::max(maximum[2], vertex.pz);
      }
      for (const auto index : submesh.indices) {
        mesh.indices.push_back(base + index);
      }
    }
  }
};

bool write_bmp(const dao::render::Surface& surface, const std::string& path) {
  const int width = surface.width;
  const int height = surface.height;
  const int row = ((width * 3 + 3) / 4) * 4;
  const int size = row * height;
  std::vector<std::uint8_t> data(static_cast<std::size_t>(54 + size), 0);
  data[0] = 'B';
  data[1] = 'M';
  const std::int32_t file_size = size + 54;
  const std::int32_t payload_offset = 54;
  const std::int32_t header_size = 40;
  std::memcpy(&data[2], &file_size, 4);
  std::memcpy(&data[10], &payload_offset, 4);
  std::memcpy(&data[14], &header_size, 4);
  std::memcpy(&data[18], &width, 4);
  std::memcpy(&data[22], &height, 4);
  std::uint16_t planes = 1;
  std::uint16_t bits = 24;
  std::memcpy(&data[26], &planes, 2);
  std::memcpy(&data[28], &bits, 2);
  std::memcpy(&data[34], &size, 4);
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* source = surface.pixel(0, height - 1 - y);
    std::uint8_t* target = &data[54 + static_cast<std::size_t>(y) * row];
    for (int x = 0; x < width; ++x) {
      target[x * 3 + 0] = source[x * 4 + 2];
      target[x * 3 + 1] = source[x * 4 + 1];
      target[x * 3 + 2] = source[x * 4 + 0];
    }
  }
  std::FILE* file = dao::platform::open_file(path, "wb");
  if (file == nullptr) {
    return false;
  }
  std::fwrite(data.data(), 1, data.size(), file);
  std::fclose(file);
  return true;
}

/// Full transform for one room model: area (Z-up) <- room <- model.
Mat4 model_matrix(const dao::world::RoomLayout& room, const dao::world::RoomModel& model) {
  Mat4 transform;
  const auto scale = static_cast<float>(model.scale.value_or(1.0));
  transform.m[0] = scale;
  transform.m[5] = scale;
  transform.m[10] = scale;
  transform.m[15] = 1.0F;
  if (model.position) {
    transform.m[12] = static_cast<float>((*model.position)[0]);
    transform.m[13] = static_cast<float>((*model.position)[1]);
    transform.m[14] = static_cast<float>((*model.position)[2]);
  }
  if (model.orientation) {
    transform = Mat4::multiply(
        dao::render::placement_matrix({0.0, 0.0, 0.0}, *model.orientation), transform);
  }
  if (room.position) {
    transform = Mat4::multiply(
        dao::render::placement_matrix(*room.position, room.orientation.value_or(
                                                          std::array<double, 4>{0.0, 0.0, 0.0, 1.0})),
        transform);
  }
  return transform;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: dao-room-view <root> --env <resref> [--offscreen out.bmp]"
                 " [--width W] [--height H] [--limit N]\n";
    return 2;
  }
  const fs::path root = argv[1];
  std::string env;
  std::string output;
  int width = 1024;
  int height = 768;
  int limit = 0;

  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--env" && index + 1 < argc) {
      env = argv[++index];
    } else if (argument == "--offscreen" && index + 1 < argc) {
      output = argv[++index];
    } else if (argument == "--width" && index + 1 < argc) {
      width = std::stoi(argv[++index]);
    } else if (argument == "--height" && index + 1 < argc) {
      height = std::stoi(argv[++index]);
    } else if (argument == "--limit" && index + 1 < argc) {
      limit = std::stoi(argv[++index]);
    } else {
      std::cerr << "dao-room-view: unknown argument " << argument << '\n';
      return 2;
    }
  }
  if (env.empty() || output.empty()) {
    std::cerr << "dao-room-view: --env and --offscreen are required\n";
    return 2;
  }

  dao::content::ResourceManager manager(root);
  const auto prefix = lower_ascii(env);

  // Containers that hold this environment's room layouts (one ``.rml`` per
  // room, all sharing the ``<env>`` prefix).
  std::map<std::string, std::vector<std::string>> layouts;
  for (const auto& [name, candidates] : manager.index()) {
    const auto lowered = lower_ascii(name);
    if (lowered.size() < 5 || lowered.substr(lowered.size() - 4) != ".rml") {
      continue;
    }
    if (lowered.rfind(prefix, 0) != 0) {
      continue;
    }
    for (const auto& candidate : candidates) {
      auto& entries = layouts[candidate.container];
      if (std::find(entries.begin(), entries.end(), candidate.name) == entries.end()) {
        entries.push_back(candidate.name);
      }
    }
  }
  if (layouts.empty()) {
    std::cerr << "dao-room-view: no .rml found for env " << env << '\n';
    return 1;
  }

  Scene scene;
  std::size_t rooms = 0;
  std::size_t placed = 0;
  std::size_t missing = 0;
  for (const auto& [container, entries] : layouts) {
    for (const auto& entry : entries) {
      if (limit > 0 && static_cast<int>(placed) >= limit) {
        break;
      }
      dao::world::RoomLayout layout;
      try {
        layout = dao::world::read_room_layout(root / container, entry);
      } catch (const std::exception& error) {
        std::cerr << "  room " << entry << " unreadable: " << error.what() << '\n';
        continue;
      }
      ++rooms;
      for (const auto& model : layout.models) {
        if (model.file.empty()) {
          continue;
        }
        auto mesh_name = lower_ascii(model.file);
        if (mesh_name.size() < 4 || mesh_name.substr(mesh_name.size() - 4) != ".mmh") {
          mesh_name += ".mmh";
        }
        const auto resolution = manager.resolve(mesh_name);
        if (resolution.missing()) {
          ++missing;
          continue;
        }
        dao::world::ModelHierarchy hierarchy;
        dao::world::Mesh mesh;
        try {
          hierarchy = dao::world::parse_mmh(manager.read_resolution(resolution), mesh_name);
          const auto mesh_resolution = manager.resolve(hierarchy.mesh_name);
          if (mesh_resolution.missing()) {
            ++missing;
            continue;
          }
          mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution),
                                       hierarchy.mesh_name);
        } catch (const std::exception&) {
          ++missing;
          continue;
        }
        std::size_t model_vertices = 0;
        for (const auto& submesh : mesh.chunks) {
          static_cast<void>(submesh);
        }
        const auto model_data = dao::world::build_render_model(mesh, hierarchy);
        for (const auto& submesh : model_data.submeshes) {
          model_vertices += submesh.vertices.size();
        }
        // A corrupt chunk header must not become a multi-billion-vertex mesh.
        if (model_vertices > 200000) {
          std::cerr << "  skip oversized " << mesh_name << " (" << model_vertices
                    << " vertices)\n";
          ++missing;
          continue;
        }
        const auto world = Mat4::multiply(y_up_to_z_up(), model_matrix(layout, model));
        scene.append(model_data, world);
        ++placed;
      }
    }
  }

  std::cout << "env " << env << ": rooms " << rooms << ", models " << placed << ", missing "
            << missing << ", vertices " << scene.mesh.vertices.size() << std::endl;
  if (scene.mesh.vertices.empty()) {
    std::cerr << "dao-room-view: nothing to render" << std::endl;
    return 1;
  }

  dao::render::SoftwareBackend backend;
  backend.begin_frame(width, height, dao::render::Color{24, 26, 30, 255});

  const float center_x = 0.5F * (scene.minimum[0] + scene.maximum[0]);
  const float center_y = 0.5F * (scene.minimum[1] + scene.maximum[1]);
  const float center_z = 0.5F * (scene.minimum[2] + scene.maximum[2]);
  const float extent = std::max({scene.maximum[0] - scene.minimum[0],
                                 scene.maximum[2] - scene.minimum[2],
                                 scene.maximum[1] - scene.minimum[1]});
  const float distance = std::max(4.0F, 1.1F * extent);
  const float focal = static_cast<float>(height) * 1.4F;

  dao::render::Mat4 yaw;
  const float yaw_angle = 0.6F;
  yaw.m[0] = std::cos(yaw_angle);
  yaw.m[2] = -std::sin(yaw_angle);
  yaw.m[8] = std::sin(yaw_angle);
  yaw.m[10] = std::cos(yaw_angle);
  dao::render::Mat4 pitch;
  const float pitch_angle = -0.5F;
  pitch.m[5] = std::cos(pitch_angle);
  pitch.m[6] = std::sin(pitch_angle);
  pitch.m[9] = -std::sin(pitch_angle);
  pitch.m[10] = std::cos(pitch_angle);
  const auto rotation = Mat4::multiply(yaw, pitch);
  const auto shift = Mat4::translation(-center_x, -center_y, -center_z);
  const auto model_view = Mat4::multiply(rotation, shift);

  const float scale_x = 2.0F * focal / static_cast<float>(width);
  const float scale_y = 2.0F * focal / static_cast<float>(height);
  dao::render::Mat4 projection;
  for (int column = 0; column < 4; ++column) {
    projection.m[column * 4 + 0] = scale_x * model_view.m[column * 4 + 0];
    projection.m[column * 4 + 1] = scale_y * model_view.m[column * 4 + 1];
    projection.m[column * 4 + 3] = -model_view.m[column * 4 + 2];
  }
  projection.m[3] = -model_view.m[2];
  projection.m[7] = -model_view.m[6];
  projection.m[11] = -model_view.m[10];
  projection.m[15] = -model_view.m[14] + distance;
  const float near_plane = 0.05F * distance + 1e-4F;
  projection.m[2] = projection.m[3];
  projection.m[6] = projection.m[7];
  projection.m[10] = projection.m[11];
  projection.m[14] = projection.m[15] - near_plane;

  dao::render::MeshData mesh_data;
  mesh_data.vertices = scene.mesh.vertices;
  mesh_data.indices = scene.mesh.indices;
  dao::render::DrawItem item;
  item.mesh = &mesh_data;
  item.transform = projection;
  item.normals = Mat4{};
  item.lit = true;
  item.colour = dao::render::Color{170, 168, 160, 255};
  backend.draw(item);

  const auto surface = backend.resolve();
  if (!write_bmp(surface, output)) {
    std::cerr << "dao-room-view: cannot write " << output << '\n';
    return 1;
  }
  std::cout << "wrote \"" << output << "\" (" << width << 'x' << height << ")\n";
  return 0;
}
