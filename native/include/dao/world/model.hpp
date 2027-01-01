#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "dao/world/mesh.hpp"

namespace dao::world {

/// One ``mshh`` sub-mesh binding in a model hierarchy.
struct ModelSubmesh {
  std::string name;     // 6006 sub-mesh name, matches a .msh chunk name
  std::string group;    // 6000 mesh group name (e.g. "Mesh1")
  std::string material;  // 6001 material object, without ``.mao``
  std::string suffix;    // 6004 texture variant suffix
  std::vector<std::uint32_t> bone_palette;  // 6255: blend index -> skeleton bone
  /// Bind transform of the sub-mesh node (``trsl``/``rota`` child structs).
  /// The mesh chunk vertices are local to this node; e.g. the second half of a
  /// double door is translated ~4 m from the first, and door clips rotate each
  /// node around its own origin.
  std::array<float, 3> translation{};
  std::array<float, 4> rotation{0.0F, 0.0F, 0.0F, 1.0F};
  /// Runtime/baked shadow participation from the ``mshh`` mesh flags
  /// (``6176`` cast runtime, ``6177`` cast baked, ``6301`` receive baked,
  /// ``6304`` receive runtime).
  bool cast_runtime_shadow = false;
  bool cast_baked_shadow = false;
  bool receive_runtime_shadow = false;
  bool receive_baked_shadow = false;
};

/// A decoded ``.mmh`` model mesh hierarchy (``MMH V0.1``).
struct ModelHierarchy {
  std::string name;
  std::string mesh_name;
  std::uint32_t bone_count = 0;
  std::vector<ModelSubmesh> submeshes;
  std::uint64_t digest = 0;
  /// ``6248``: FaceFX actor blueprint name (e.g. ``humanfemale.fxa``) on a
  /// morph head mesh; empty for ordinary body/prop hierarchies.
  std::string facial_blueprint;

  /// Sub-mesh whose ``name`` matches ``chunk_name`` (case-insensitive).
  [[nodiscard]] const ModelSubmesh* submesh_for(std::string_view chunk_name) const noexcept;

  /// Material bound to ``chunk_name``, or nullptr.
  [[nodiscard]] const std::string* material_for(std::string_view chunk_name) const noexcept;

  /// Bone palette bound to ``chunk_name``, or nullptr.
  [[nodiscard]] const std::vector<std::uint32_t>* palette_for(
      std::string_view chunk_name) const noexcept;
};

/// One skeleton node (a ``node`` struct in the hierarchy's generic tree).
struct SkeletonNode {
  std::string name;
  std::int32_t bone_index = -1;
  std::int32_t parent_index = -1;
  std::array<float, 3> translation{};
  std::array<float, 4> rotation{};  // quaternion (x, y, z, w)
};

/// Cached bind-pose skinning data derived from a skeleton (bone->node map,
/// inverse bind poses). Built lazily by ``skin_matrices`` and owned by the
/// skeleton; declared in ``skinning.hpp``.
struct SkeletonBindCache;

/// The skeleton extracted from a model hierarchy.
struct Skeleton {
  std::uint32_t bone_count = 0;
  std::vector<SkeletonNode> nodes;  // depth-first order
  std::uint64_t digest = 0;
  /// Lazily-filled bind-pose cache. Recomputing the inverse bind poses on
  /// every skinned actor every frame was a large share of host frame time.
  mutable std::shared_ptr<const SkeletonBindCache> bind_cache;
};

class ModelError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one in-memory ``.mmh`` payload.
[[nodiscard]] ModelHierarchy parse_mmh(std::span<const std::byte> data, std::string source = {});

/// Read one ``.mmh`` file from disk.
[[nodiscard]] ModelHierarchy read_mmh(const std::filesystem::path& path);

/// Decode the skeleton (node tree) of one in-memory ``.mmh`` payload.
[[nodiscard]] Skeleton parse_skeleton(std::span<const std::byte> data, std::string source = {});

/// Read the skeleton of one ``.mmh`` file from disk.
[[nodiscard]] Skeleton read_skeleton(const std::filesystem::path& path);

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
  /// Lightmap atlas coordinates (second UV channel).
  float u2 = 0.0F;
  float v2 = 0.0F;
};

/// One renderable sub-mesh with decoded vertices and triangle indices.
struct RenderSubmesh {
  std::string name;
  std::string material;
  bool cast_runtime_shadow = false;
  bool cast_baked_shadow = false;
  bool receive_runtime_shadow = false;
  bool receive_baked_shadow = false;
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

/// One vertex's skinning influences (up to four bones).
struct SkinVertex {
  std::array<float, 4> weights{};
  std::array<std::int32_t, 4> indices{};  // raw blend indices into the submesh palette
};

/// One chunk's skinning data.
struct SkinChunk {
  std::string name;
  std::vector<SkinVertex> vertices;
};

/// Per-vertex blend weights and blend indices for every mesh chunk.
struct SkinData {
  std::vector<SkinChunk> chunks;
  std::uint64_t digest = 0;

  [[nodiscard]] std::size_t vertex_count() const noexcept;
};

/// Extract per-vertex blend weights and blend indices for every chunk.
[[nodiscard]] SkinData read_skin_data(const Mesh& mesh);

}  // namespace dao::world
