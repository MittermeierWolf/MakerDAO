#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::physics {

/// Collision shape kinds stored in ``.phy`` (GFF4 ``PHY V0.1``).
enum class ShapeKind : std::uint8_t { sphere, box, capsule, mesh, unknown };

[[nodiscard]] std::string_view to_string(ShapeKind kind) noexcept;

/// One PhysX ``NXS``/``MESH`` chunk decoded from a ``.phy`` mesh shape.
struct PhyMesh {
  std::vector<float> vertices;
  std::vector<std::uint32_t> triangles;
  std::uint32_t flags = 0;
  float scale = 1.0F;

  [[nodiscard]] std::size_t vertex_count() const noexcept { return vertices.size() / 3; }
  [[nodiscard]] std::size_t triangle_count() const noexcept { return triangles.size() / 3; }
};

struct PhyShape {
  ShapeKind kind = ShapeKind::unknown;
  std::string name;
  std::optional<std::array<double, 4>> rotation;
  std::optional<std::array<double, 3>> position;
  std::optional<double> parameter;
  std::optional<double> radius;
  std::optional<double> height;
  std::optional<std::array<double, 3>> dimensions;
  std::optional<PhyMesh> mesh;
  /// 6059: the physics material the shape collides as.
  std::string material;
  /// 6245: collision group (the engine defaults to 0x1f).
  std::optional<std::int64_t> group;
  /// Bits from the mask byte fields, with the engine's two derived bits.
  std::uint32_t collision_mask = 0;
  std::optional<bool> allow_emitter_spawn;
  std::optional<bool> fadeable;
  /// Name of the enclosing skeleton ``node`` (a creature's shape is attached to
  /// a bone; its local pose is relative to that bone's bind pose).
  std::string bone;
};

struct PhyScene {
  std::string name;
  std::string entry;
  std::vector<PhyShape> shapes;
  /// 6237: object volume stored on the root struct.
  std::optional<double> volume;

  [[nodiscard]] std::size_t mesh_count() const noexcept;
  [[nodiscard]] std::size_t vertex_count() const noexcept;
  [[nodiscard]] std::size_t triangle_count() const noexcept;
};

class PhySceneError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one PhysX ``NXS``/``MESH`` blob.
[[nodiscard]] PhyMesh parse_mesh_blob(std::span<const std::byte> blob);

/// Read a ``.phy`` GFF4 payload from memory.
[[nodiscard]] PhyScene parse_phy(std::span<const std::byte> data, std::string entry = {});

/// Read a loose ``.phy`` file.
[[nodiscard]] PhyScene read_phy(const std::filesystem::path& path);

/// Read one ``.phy`` entry from a RIM/ERF container in memory.
[[nodiscard]] PhyScene read_phy_entry(const std::filesystem::path& container,
                                      std::string_view entry);

/// List the ``.phy`` entry names of a container in table order.
[[nodiscard]] std::vector<std::string> list_phy_entries(const std::filesystem::path& container);

}  // namespace dao::physics
