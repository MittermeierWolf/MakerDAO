#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace dao::world {

/// One entry of a Direct3D 9 vertex declaration (``decl``).
struct MeshVertexElement {
  std::uint32_t usage = 0;
  std::string usage_name;
  std::uint16_t type = 0;
  std::string type_name;
  std::uint32_t offset = 0;
  std::uint32_t stream = 0;
  std::uint32_t method = 0;
  std::uint32_t usage_index = 0;
  std::uint8_t components = 0;
  std::uint8_t storage = 0;
  bool normalized = false;
};

/// Bounding box and sphere stored in a chunk's ``bnds`` struct.
struct MeshBounds {
  std::array<float, 3> minimum{};
  std::array<float, 3> maximum{};
  std::array<float, 3> sphere_center{};
  float sphere_radius = 0.0F;
};

/// One draw chunk inside a mesh. The vertex and index buffers are shared by
/// every chunk; each chunk stores its own byte/index slices.
struct MeshChunk {
  std::string name;
  std::uint32_t vertex_stride = 0;
  std::uint32_t vertex_count = 0;
  std::uint32_t index_count = 0;
  std::uint32_t vertex_offset = 0;
  std::uint32_t index_start = 0;
  std::uint32_t vertex_count_alt = 0;
  std::uint32_t index_width = 0;
  std::vector<MeshVertexElement> declaration;
  std::optional<MeshBounds> bounds;
  std::vector<std::byte> vertices;
  std::vector<std::byte> indices;

  [[nodiscard]] std::vector<std::uint32_t> decode_indices() const;
};

/// A decoded ``MESH V0.1`` payload.
struct Mesh {
  std::string name;
  std::uint32_t flags = 0;
  std::uint8_t flag_byte = 0;
  std::size_t vertex_data_size = 0;
  std::size_t index_data_size = 0;
  std::vector<MeshChunk> chunks;
  std::uint64_t digest = 0;
};

class MeshError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one in-memory ``MESH V0.1`` payload.
[[nodiscard]] Mesh parse_msh(std::span<const std::byte> data, std::string source = {});

/// Read one ``.msh`` file from disk.
[[nodiscard]] Mesh read_msh(const std::filesystem::path& path);

}  // namespace dao::world
