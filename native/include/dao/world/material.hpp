#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dao::world {

/// One ``<Texture Name=... ResName=...>`` binding in a material object.
struct MaterialTexture {
  std::string name;
  std::string resname;
};

/// One scalar/vector parameter (``Float``, ``Vector4f``, ...).
struct MaterialParam {
  std::string tag;
  std::string name;
  std::string value;
};

/// A decoded ``.mao`` material object (XML).
struct Material {
  std::string name;
  std::vector<std::string> materials;   // <Material Name=...>
  std::vector<std::string> semantics;   // <DefaultSemantic Name=...>
  std::vector<MaterialTexture> textures;  // <Texture Name=... ResName=...>
  std::vector<MaterialParam> params;
  std::uint64_t digest = 0;

  /// ResName of the first texture binding with ``name``, or nullptr.
  [[nodiscard]] const std::string* texture(std::string_view name) const noexcept;

  /// ResName of the ``mml_tDiffuse`` binding, or nullptr.
  [[nodiscard]] const std::string* diffuse_resname() const noexcept;
};

class MaterialError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// Decode one in-memory ``.mao`` payload.
[[nodiscard]] Material parse_mao(std::span<const std::byte> data, std::string source = {});

/// Read one ``.mao`` file from disk.
[[nodiscard]] Material read_mao(const std::filesystem::path& path);

}  // namespace dao::world
