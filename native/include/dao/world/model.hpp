#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/mesh.hpp"

namespace dao::world {

/// One ``mshh`` sub-mesh binding in a model hierarchy.
struct ModelSubmesh {
  std::string name;
  std::string material;  // without the ``.mao`` extension
  std::vector<std::uint32_t> bone_palette;
};

/// A decoded ``.mmh`` model mesh hierarchy (``MMH V0.1``).
struct ModelHierarchy {
  std::string name;
  std::string mesh_name;
  std::uint32_t bone_count = 0;
  std::vector<ModelSubmesh> submeshes;
  std::uint64_t digest = 0;

  /// Material name bound to ``chunk_name`` (case-insensitive), or nullptr.
  [[nodiscard]] const std::string* material_for(std::string_view chunk_name) const noexcept;
};

class ModelError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one in-memory ``.mmh`` payload.
[[nodiscard]] ModelHierarchy parse_mmh(std::span<const std::byte> data, std::string source = {});

/// Read one ``.mmh`` file from disk.
[[nodiscard]] ModelHierarchy read_mmh(const std::filesystem::path& path);

/// One assembled interleaved vertex (position/normal/texcoord, float32).
struct RenderVertex {
  float px = 0.0F;
  float py = 0.0F;
  float pz = 0.0F;
  float nx = 0.0F;
  float ny = 0.0F;
  float nz = 0.0F;
  float u = 0.0F;
  float v = 0.0F;
};

/// One renderable sub-mesh with decoded vertices and triangle indices.
struct RenderSubmesh {
  std::string name;
  std::string material;
  std::vector<RenderVertex> vertices;
  std::vector<std::uint32_t> indices;
};

/// A renderable model assembled from a mesh and its hierarchy.
struct RenderModel {
  std::string name;
  std::string mesh_name;
  std::vector<RenderSubmesh> submeshes;
  std::uint64_t digest = 0;

  [[nodiscard]] std::size_t vertex_count() const noexcept;
  [[nodiscard]] std::size_t triangle_count() const noexcept;
};

/// Decode the mesh chunks into interleaved vertices and triangle indices,
/// binding each chunk to its material by chunk name.
[[nodiscard]] RenderModel build_render_model(const Mesh& mesh, const ModelHierarchy& hierarchy);

/// Load a hierarchy and mesh and assemble the renderable geometry.
[[nodiscard]] RenderModel read_render_model(std::span<const std::byte> mmh_data,
                                            std::span<const std::byte> msh_data);

}  // namespace dao::world
