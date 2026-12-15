#include "dao/physics/phy_scene.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/bytes.hpp"
#include "dao/content/container.hpp"
#include "dao/gff4/gff4.hpp"

namespace dao::physics {
namespace {

constexpr std::uint32_t kPhyName = 6000;
constexpr std::uint32_t kShapeKind = 6058;
constexpr std::uint32_t kShapeName = 6059;
constexpr std::uint32_t kShapeQuaternion = 6060;
constexpr std::uint32_t kShapePosition = 6061;
constexpr std::uint32_t kShapeParameter = 6240;
constexpr std::uint32_t kShapeAltName = 6241;
constexpr std::uint32_t kPhyVolume = 6237;
constexpr std::uint32_t kShapeAllowEmitter = 6244;
constexpr std::uint32_t kShapeGroup = 6245;
constexpr std::uint32_t kShapeFadeable = 6252;

constexpr std::uint32_t kMeshData = 6077;
constexpr std::uint32_t kCapsuleRadius = 6072;
constexpr std::uint32_t kCapsuleHeight = 6073;
constexpr std::uint32_t kBoxDimensions = 6071;
constexpr std::uint32_t kMaxMeshElements = 10'000'000;

[[nodiscard]] const gff4::Value4* last_value(const gff4::Struct4& structure,
                                             std::uint32_t label) noexcept {
  const gff4::Value4* result = nullptr;
  for (const auto& field : structure.fields) {
    if (field.label == label) {
      result = &field.value;
    }
  }
  return result;
}

[[nodiscard]] std::string text_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return {};
  }
  std::string result;
  if (value->kind == gff4::ValueKind::text || value->kind == gff4::ValueKind::tlk) {
    result = value->text;
  }
  while (!result.empty() && result.back() == '\0') {
    result.pop_back();
  }
  return result;
}

[[nodiscard]] std::optional<double> number_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind == gff4::ValueKind::number) {
    return value->number;
  }
  if (value->kind == gff4::ValueKind::integer) {
    return static_cast<double>(value->integer);
  }
  return std::nullopt;
}

/// Mask byte fields and the bit each contributes, in the engine's order.
constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 10> kMaskBits = {{
    {6063, 0xFFFFFFFFU}, {6065, 0x1U}, {6066, 0x2U}, {6067, 0x4U}, {6068, 0x8U},
    {6069, 0x20U}, {6070, 0x1000000U}, {6305, 0x2000000U}, {6277, 0x100U},
    {6295, 0x10000U},
}};

[[nodiscard]] std::uint32_t collision_mask(const gff4::Struct4& structure) {
  std::uint32_t mask = 0;
  for (const auto& [field, bit] : kMaskBits) {
    const auto value = number_of(last_value(structure, field));
    if (value && static_cast<std::int64_t>(*value) != 0) {
      mask |= bit;
    }
  }
  if (mask != 0) {
    mask |= 0x80000000U;
  }
  const auto fadeable = number_of(last_value(structure, kShapeFadeable));
  if ((!fadeable || static_cast<std::int64_t>(*fadeable) == 0) && (mask & 0x20U) != 0) {
    mask |= 0x2000U;
  }
  return mask;
}

[[nodiscard]] std::optional<double> number_at(const gff4::Value4& value, std::size_t index) {
  if (value.kind == gff4::ValueKind::numbers) {
    if (index >= value.numbers.size()) {
      return std::nullopt;
    }
    return value.numbers[index];
  }
  if (value.kind == gff4::ValueKind::list) {
    if (index >= value.list.size()) {
      return std::nullopt;
    }
    return number_of(&value.list[index]);
  }
  return std::nullopt;
}

template <std::size_t Count>
[[nodiscard]] std::optional<std::array<double, Count>> vector_of(const gff4::Value4* value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value->kind != gff4::ValueKind::numbers && value->kind != gff4::ValueKind::list) {
    return std::nullopt;
  }
  std::array<double, Count> result{};
  for (std::size_t index = 0; index < Count; ++index) {
    const auto number = number_at(*value, index);
    if (!number) {
      return std::nullopt;
    }
    result[index] = *number;
  }
  return result;
}

/// One struct of the tree plus the name of the skeleton node that encloses it.
struct BoneScopedStruct {
  const gff4::Struct4* structure = nullptr;
  std::string bone;
};

/// Push descendants onto a stack in the same order as ``phy_scene._descendants``
/// in the Python oracle, so shape order stays reproducible. While walking, each
/// entry carries the enclosing ``node`` name: a ``.phy`` mirrors the model's
/// skeleton (``node`` structs) and its shapes hang from bone nodes.
[[nodiscard]] std::vector<BoneScopedStruct> descendants(const gff4::Struct4& structure) {
  std::vector<BoneScopedStruct> result;
  std::vector<BoneScopedStruct> stack{{&structure, {}}};
  while (!stack.empty()) {
    BoneScopedStruct current = std::move(stack.back());
    stack.pop_back();
    std::string child_bone = current.bone;
    if (current.structure->label_tag && *current.structure->label_tag == "node") {
      child_bone = text_of(last_value(*current.structure, kPhyName));
    }
    result.push_back(BoneScopedStruct{current.structure, current.bone});
    for (const auto& field : current.structure->fields) {
      if (field.value.kind == gff4::ValueKind::struct_value) {
        stack.push_back({field.value.structure.get(), child_bone});
      } else if (field.value.kind == gff4::ValueKind::list) {
        for (const auto& item : field.value.list) {
          if (item.kind == gff4::ValueKind::struct_value) {
            stack.push_back({item.structure.get(), child_bone});
          }
        }
      }
    }
  }
  return result;
}

[[nodiscard]] std::optional<ShapeKind> kind_from(std::int64_t value) noexcept {
  switch (value) {
    case 1:
      return ShapeKind::sphere;
    case 2:
      return ShapeKind::box;
    case 3:
      return ShapeKind::capsule;
    case 5:
      return ShapeKind::mesh;
    default:
      return std::nullopt;
  }
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw PhySceneError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw PhySceneError("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw PhySceneError("short read for " + path.string());
    }
  }
  return data;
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

}  // namespace

std::string_view to_string(ShapeKind kind) noexcept {
  switch (kind) {
    case ShapeKind::sphere:
      return "sphere";
    case ShapeKind::box:
      return "box";
    case ShapeKind::capsule:
      return "capsule";
    case ShapeKind::mesh:
      return "mesh";
    case ShapeKind::unknown:
      return "unknown";
  }
  return "unknown";
}

std::size_t PhyScene::mesh_count() const noexcept {
  return static_cast<std::size_t>(
      std::count_if(shapes.begin(), shapes.end(),
                    [](const PhyShape& shape) { return shape.mesh.has_value(); }));
}

std::size_t PhyScene::vertex_count() const noexcept {
  std::size_t total = 0;
  for (const auto& shape : shapes) {
    if (shape.mesh) {
      total += shape.mesh->vertex_count();
    }
  }
  return total;
}

std::size_t PhyScene::triangle_count() const noexcept {
  std::size_t total = 0;
  for (const auto& shape : shapes) {
    if (shape.mesh) {
      total += shape.mesh->triangle_count();
    }
  }
  return total;
}

PhyMesh parse_mesh_blob(std::span<const std::byte> blob) {
  if (blob.size() < 36) {
    throw PhySceneError("mesh blob is shorter than the NXS header");
  }
  const auto tag = [&blob](std::size_t offset) {
    return std::string_view(reinterpret_cast<const char*>(blob.data() + offset), 4);
  };
  if (tag(0) != std::string_view("NXS\x01", 4)) {
    throw PhySceneError("unsupported NXS signature");
  }
  if (tag(4) != "MESH") {
    throw PhySceneError("unsupported NXS chunk");
  }
  const ByteReader reader(blob);
  PhyMesh mesh;
  mesh.flags = reader.u32le(12);
  mesh.scale = std::bit_cast<float>(reader.u32le(16));
  const auto vertex_count = reader.u32le(28);
  const auto triangle_count = reader.u32le(32);
  if (vertex_count > kMaxMeshElements || triangle_count > kMaxMeshElements) {
    throw PhySceneError("mesh exceeds the element limit");
  }

  const std::size_t width = vertex_count <= 0x100 ? 1 : (vertex_count <= 0x10000 ? 2 : 4);
  const std::size_t vertex_end = 36 + static_cast<std::size_t>(vertex_count) * 12;
  const std::size_t index_end =
      vertex_end + static_cast<std::size_t>(triangle_count) * 3 * width;
  if (index_end > blob.size()) {
    throw PhySceneError("mesh needs " + std::to_string(index_end) + " bytes but the blob has " +
                        std::to_string(blob.size()));
  }

  mesh.vertices.resize(static_cast<std::size_t>(vertex_count) * 3);
  for (std::size_t index = 0; index < mesh.vertices.size(); ++index) {
    const auto raw = reader.u32le(36 + index * 4);
    mesh.vertices[index] = std::bit_cast<float>(raw);
  }

  mesh.triangles.resize(static_cast<std::size_t>(triangle_count) * 3);
  std::uint32_t maximum = 0;
  for (std::size_t index = 0; index < mesh.triangles.size(); ++index) {
    std::uint32_t value = 0;
    if (width == 1) {
      value = reader.u8(vertex_end + index);
    } else if (width == 2) {
      value = reader.u16le(vertex_end + index * 2);
    } else {
      value = reader.u32le(vertex_end + index * 4);
    }
    mesh.triangles[index] = value;
    maximum = std::max(maximum, value);
  }
  if (!mesh.triangles.empty() && maximum >= vertex_count) {
    throw PhySceneError("index " + std::to_string(maximum) + " is outside the " +
                        std::to_string(vertex_count) + " vertices");
  }
  return mesh;
}

PhyScene parse_phy(std::span<const std::byte> data, std::string entry) {
  gff4::GFF4File document;
  try {
    document = gff4::parse_gff4_selected(data, nullptr, {kMeshData}, entry);
  } catch (const gff4::GFF4Error& error) {
    throw PhySceneError(std::string("not a readable PHY payload: ") + error.what());
  }
  if (document.header.file_type != "PHY ") {
    throw PhySceneError("not a PHY payload");
  }

  PhyScene scene;
  if (const auto* name = document.top_level->get(kPhyName)) {
    scene.name = text_of(&name->value);
  }
  scene.volume = number_of(last_value(*document.top_level, kPhyVolume));
  scene.entry = std::move(entry);

  for (const auto& entry : descendants(*document.top_level)) {
    const auto* structure = entry.structure;
    if (!structure->label_tag || *structure->label_tag != "shap") {
      continue;
    }
    const auto kind_value = number_of(last_value(*structure, kShapeKind));
    if (!kind_value) {
      throw PhySceneError("unknown shape kind");
    }
    const auto kind = kind_from(static_cast<std::int64_t>(*kind_value));
    if (!kind) {
      throw PhySceneError("unknown shape kind " +
                          std::to_string(static_cast<std::int64_t>(*kind_value)));
    }

    PhyShape shape;
    shape.kind = *kind;
    shape.bone = entry.bone;
    // 6241 carries the shape name ("CollisionBox03"); 6059 is the physics
    // material and is empty on most shapes.
    shape.name = text_of(last_value(*structure, kShapeAltName));
    if (shape.name.empty()) {
      shape.name = text_of(last_value(*structure, kShapeName));
    }
    shape.material = text_of(last_value(*structure, kShapeName));
    shape.group = number_of(last_value(*structure, kShapeGroup));
    shape.collision_mask = collision_mask(*structure);
    if (const auto emitter = number_of(last_value(*structure, kShapeAllowEmitter))) {
      shape.allow_emitter_spawn = static_cast<std::int64_t>(*emitter) != 0;
    }
    if (const auto fade = number_of(last_value(*structure, kShapeFadeable))) {
      shape.fadeable = static_cast<std::int64_t>(*fade) != 0;
    }
    shape.rotation = vector_of<4>(last_value(*structure, kShapeQuaternion));
    shape.position = vector_of<3>(last_value(*structure, kShapePosition));
    shape.parameter = number_of(last_value(*structure, kShapeParameter));

    const auto nested = descendants(*structure);
    for (std::size_t index = 1; index < nested.size(); ++index) {
      const auto* item = nested[index].structure;
      if (!item->label_tag) {
        continue;
      }
      const auto& tag = *item->label_tag;
      if (tag == "mshs") {
        const auto raw = gff4::locate_list(data, document, *item, kMeshData);
        if (raw && raw->count != 0) {
          const auto blob = data.subspan(raw->offset, raw->count);
          shape.mesh = parse_mesh_blob(blob);
        }
      } else if (tag == "caps") {
        shape.radius = number_of(last_value(*item, kCapsuleRadius));
        shape.height = number_of(last_value(*item, kCapsuleHeight));
      } else if (tag == "boxs") {
        shape.dimensions = vector_of<3>(last_value(*item, kBoxDimensions));
      } else if (tag == "sphs") {
        shape.radius = number_of(last_value(*item, kCapsuleRadius));
      }
    }
    scene.shapes.push_back(std::move(shape));
  }
  return scene;
}

PhyScene read_phy(const std::filesystem::path& path) {
  return parse_phy(read_file_bytes(path), path.filename().string());
}

PhyScene read_phy_entry(const std::filesystem::path& container, std::string_view entry) {
  std::vector<std::byte> data;
  try {
    data = content::read_entry_payload(container, entry);
  } catch (const std::exception& error) {
    throw PhySceneError(std::string("cannot read .phy entry: ") + error.what());
  }
  return parse_phy(data, std::string(entry));
}

std::vector<std::string> list_phy_entries(const std::filesystem::path& container) {
  const auto parsed = content::read_container(container);
  if (!parsed.supported) {
    throw PhySceneError("unsupported container table");
  }
  std::vector<std::string> names;
  for (const auto& entry : parsed.entries) {
    if (has_extension(entry.name, ".phy")) {
      names.push_back(entry.name);
    }
  }
  return names;
}

}  // namespace dao::physics
