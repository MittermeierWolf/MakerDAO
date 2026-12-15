#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/gff4/gff4.hpp"
#include "dao/physics/opf_scene.hpp"
#include "dao/physics/phy_scene.hpp"
#include "dao/physics/pose.hpp"
#include "dao/xml/xml.hpp"

namespace {

using Bytes = std::vector<std::byte>;

#define CHECK(condition)                                                                        \
  do {                                                                                          \
    if (!(condition)) {                                                                         \
      throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +         \
                               ": check failed: " #condition);                                   \
    }                                                                                           \
  } while (false)

void check_close(double actual, double expected, double tolerance = 1e-9) {
  if (std::abs(actual - expected) > tolerance) {
    throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) +
                             ": expected " + std::to_string(expected) + " but got " +
                             std::to_string(actual));
  }
}

void set_u8(Bytes& data, std::size_t offset, std::uint8_t value) {
  data[offset] = static_cast<std::byte>(value);
}

void set_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  for (std::size_t index = 0; index < 2; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * index)) & 0xFF);
  }
}

void set_u32be(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t index = 0; index < 4; ++index) {
    data[offset + index] = static_cast<std::byte>((value >> (8 * (3 - index))) & 0xFF);
  }
}

void set_ascii(Bytes& data, std::size_t offset, std::string_view text) {
  for (std::size_t index = 0; index < text.size(); ++index) {
    data[offset + index] = static_cast<std::byte>(static_cast<unsigned char>(text[index]));
  }
}

void set_f32(Bytes& data, std::size_t offset, float value) {
  set_u32(data, offset, std::bit_cast<std::uint32_t>(value));
}

[[nodiscard]] Bytes make_mesh_blob(std::uint32_t vertex_count, std::uint32_t triangle_count,
                                   std::size_t index_width) {
  const std::size_t vertex_end = 36 + static_cast<std::size_t>(vertex_count) * 12;
  const std::size_t index_end = vertex_end + static_cast<std::size_t>(triangle_count) * 3 * index_width;
  Bytes blob(index_end, std::byte{0});
  set_ascii(blob, 0, std::string_view("NXS\x01", 4));
  set_ascii(blob, 4, "MESH");
  set_u32(blob, 12, 7);
  set_f32(blob, 16, 0.5F);
  set_u32(blob, 28, vertex_count);
  set_u32(blob, 32, triangle_count);
  for (std::size_t index = 0; index + 2 < static_cast<std::size_t>(vertex_count) * 3; index += 3) {
    set_f32(blob, 36 + index * 4, static_cast<float>(index));
    set_f32(blob, 36 + (index + 1) * 4, static_cast<float>(index + 1));
    set_f32(blob, 36 + (index + 2) * 4, static_cast<float>(index + 2));
  }
  for (std::size_t index = 0; index < static_cast<std::size_t>(triangle_count) * 3; ++index) {
    const auto value = static_cast<std::uint32_t>(index % vertex_count);
    if (index_width == 1) {
      set_u8(blob, vertex_end + index, static_cast<std::uint8_t>(value));
    } else if (index_width == 2) {
      set_u16(blob, vertex_end + index * 2, static_cast<std::uint16_t>(value));
    } else {
      set_u32(blob, vertex_end + index * 4, value);
    }
  }
  return blob;
}

void test_pose() {
  const std::array<double, 3> position{1.0, 2.0, 3.0};
  const std::array<double, 4> identity{0.0, 0.0, 0.0, 1.0};
  const auto pose = dao::physics::pose_from(&position, &identity);
  check_close(pose[0], 1.0);
  check_close(pose[9], 1.0);
  check_close(pose[10], 2.0);
  check_close(pose[11], 3.0);

  const std::array<double, 3> inner_position{1.0, 0.0, 0.0};
  const auto inner = dao::physics::pose_from(&inner_position, nullptr);
  const auto world = dao::physics::compose(pose, inner);
  check_close(world[9], 2.0);
  check_close(world[10], 2.0);
  check_close(world[11], 3.0);

  const std::array<double, 3> quarter{0.0, 0.0, std::sqrt(0.5)};
  const std::array<double, 4> rotate_z{0.0, 0.0, quarter[2], quarter[2]};
  const auto rotation = dao::physics::quaternion_matrix(&rotate_z);
  check_close(rotation[0], 0.0, 1e-12);
  check_close(rotation[1], -1.0, 1e-12);
  check_close(rotation[3], 1.0, 1e-12);
  check_close(rotation[4], 0.0, 1e-12);

  const std::vector<float> points{1.0F, 0.0F, 0.0F};
  const auto transformed = dao::physics::transform_points(points, world);
  check_close(transformed[0], 3.0);
  check_close(transformed[1], 2.0);
  check_close(transformed[2], 3.0);
}

void test_mesh_blob() {
  const auto blob = make_mesh_blob(3, 1, 1);
  const auto mesh = dao::physics::parse_mesh_blob(blob);
  CHECK(mesh.vertex_count() == 3);
  CHECK(mesh.triangle_count() == 1);
  CHECK(mesh.flags == 7);
  check_close(mesh.scale, 0.5F);
  CHECK(mesh.triangles == std::vector<std::uint32_t>({0, 1, 2}));

  const auto wide = make_mesh_blob(0x101, 1, 2);
  CHECK(dao::physics::parse_mesh_blob(wide).triangle_count() == 1);

  const auto widest = make_mesh_blob(0x10001, 1, 4);
  CHECK(dao::physics::parse_mesh_blob(widest).vertex_count() == 0x10001);

  bool rejected = false;
  try {
    static_cast<void>(dao::physics::parse_mesh_blob(Bytes(8, std::byte{0})));
  } catch (const dao::physics::PhySceneError&) {
    rejected = true;
  }
  CHECK(rejected);

  auto bad_index = make_mesh_blob(3, 1, 1);
  set_u8(bad_index, 36 + 36, 3);
  rejected = false;
  try {
    static_cast<void>(dao::physics::parse_mesh_blob(bad_index));
  } catch (const dao::physics::PhySceneError&) {
    rejected = true;
  }
  CHECK(rejected);

  auto truncated = make_mesh_blob(3, 1, 1);
  truncated.resize(48);
  rejected = false;
  try {
    static_cast<void>(dao::physics::parse_mesh_blob(truncated));
  } catch (const dao::physics::PhySceneError&) {
    rejected = true;
  }
  CHECK(rejected);
}

void test_xml() {
  const auto document = dao::xml::parse(
      "<?xml version=\"1.0\"?><!-- leading -->"
      "<root a=\"1&amp;2\" b='single'><child>hello &lt;x&gt;</child><empty/>"
      "<![CDATA[raw <text>]]></root>");
  CHECK(document.name == "root");
  CHECK(document.attribute("a") != nullptr);
  CHECK(*document.attribute("a") == "1&2");
  CHECK(*document.attribute("b") == "single");
  const auto* child = document.child("child");
  CHECK(child != nullptr);
  CHECK(child->text == "hello <x>");
  CHECK(document.child("empty") != nullptr);
  CHECK(document.text.find("raw <text>") != std::string::npos);

  bool rejected = false;
  try {
    static_cast<void>(dao::xml::parse("<a><b></a>"));
  } catch (const dao::xml::XmlError&) {
    rejected = true;
  }
  CHECK(rejected);
}

class Builder {
 public:
  std::size_t add_template(std::uint32_t label, std::uint32_t size) {
    templates_.push_back({label, size, {}});
    return templates_.size() - 1;
  }

  void add_field(std::size_t template_index, std::uint32_t label, std::uint16_t type,
                 std::uint16_t flags, std::uint32_t offset) {
    templates_[template_index].fields.push_back({label, type, flags, offset});
  }

  void put_u8(std::size_t offset, std::uint8_t value) {
    ensure(offset + 1);
    set_u8(data_, offset, value);
  }

  void put_u16(std::size_t offset, std::uint16_t value) {
    ensure(offset + 2);
    set_u16(data_, offset, value);
  }

  void put_u32(std::size_t offset, std::uint32_t value) {
    ensure(offset + 4);
    set_u32(data_, offset, value);
  }

  void put_f32(std::size_t offset, float value) {
    put_u32(offset, std::bit_cast<std::uint32_t>(value));
  }

  void put_utf16(std::size_t offset, std::u16string_view text) {
    put_u32(offset, static_cast<std::uint32_t>(text.size()));
    for (std::size_t index = 0; index < text.size(); ++index) {
      put_u16(offset + 4 + index * 2, text[index]);
    }
  }

  [[nodiscard]] Bytes build(std::string_view file_type) {
    constexpr std::size_t kHeaderSize = 0x1C;
    constexpr std::size_t kTemplateSize = 16;
    constexpr std::size_t kFieldSize = 12;

    std::size_t field_total = 0;
    for (const auto& structure : templates_) {
      field_total += structure.fields.size();
    }
    const std::size_t fields_base = kHeaderSize + templates_.size() * kTemplateSize;
    const std::size_t data_offset = fields_base + field_total * kFieldSize;

    Bytes out(data_offset + data_.size(), std::byte{0});
    set_ascii(out, 0, "GFF ");
    set_ascii(out, 4, "V4.0");
    set_ascii(out, 8, "PC  ");
    set_ascii(out, 12, file_type.substr(0, 4));
    set_ascii(out, 16, "V4.0");
    set_u32(out, 0x14, static_cast<std::uint32_t>(templates_.size()));
    set_u32(out, 0x18, static_cast<std::uint32_t>(data_offset));

    std::size_t cursor = 0;
    for (std::size_t index = 0; index < templates_.size(); ++index) {
      const auto base = kHeaderSize + index * kTemplateSize;
      const auto& structure = templates_[index];
      set_u32be(out, base, structure.label);
      set_u32(out, base + 4, static_cast<std::uint32_t>(structure.fields.size()));
      const auto field_offset =
          structure.fields.empty()
              ? 0xFFFFFFFFU
              : static_cast<std::uint32_t>(fields_base + cursor * kFieldSize);
      set_u32(out, base + 8, field_offset);
      set_u32(out, base + 12, structure.size);
      for (const auto& field : structure.fields) {
        const auto field_base = fields_base + cursor * kFieldSize;
        set_u32(out, field_base, field.label);
        const auto type_and_flags =
            static_cast<std::uint32_t>(field.type) | (static_cast<std::uint32_t>(field.flags) << 16);
        set_u32(out, field_base + 4, type_and_flags);
        set_u32(out, field_base + 8, field.offset);
        ++cursor;
      }
    }
    for (std::size_t index = 0; index < data_.size(); ++index) {
      out[data_offset + index] = data_[index];
    }
    return out;
  }

 private:
  struct FieldSpec {
    std::uint32_t label;
    std::uint16_t type;
    std::uint16_t flags;
    std::uint32_t offset;
  };
  struct TemplateSpec {
    std::uint32_t label;
    std::uint32_t size;
    std::vector<FieldSpec> fields;
  };

  void ensure(std::size_t size) {
    if (data_.size() < size) {
      data_.resize(size, std::byte{0});
    }
  }

  std::vector<TemplateSpec> templates_;
  Bytes data_;
};

Bytes make_phy_payload() {
  constexpr std::uint32_t kRoot = 0;
  constexpr std::uint32_t kShap = 16;
  constexpr std::uint32_t kMshs = 96;
  constexpr std::uint32_t kRootName = 128;
  constexpr std::uint32_t kShapeName = 160;
  constexpr std::uint32_t kRootList = 192;
  constexpr std::uint32_t kShapList = 208;
  constexpr std::uint32_t kMeshBlock = 224;

  Builder builder;
  const auto root = builder.add_template(0x6D646C68U, 8);
  builder.add_field(root, 6000, 14, 0x0000, 0);
  builder.add_field(root, 6999, 65535, 0xA000, 4);

  const auto shap = builder.add_template(0x73686170U, 64);
  builder.add_field(shap, 6058, 4, 0x0000, 0);
  builder.add_field(shap, 6059, 14, 0x0000, 4);
  builder.add_field(shap, 6060, 13, 0x0000, 16);
  builder.add_field(shap, 6061, 12, 0x0000, 32);
  builder.add_field(shap, 6240, 8, 0x0000, 48);
  builder.add_field(shap, 6999, 65535, 0xA000, 52);

  const auto mshs = builder.add_template(0x6D736873U, 16);
  builder.add_field(mshs, 6074, 4, 0x0000, 0);
  builder.add_field(mshs, 6075, 4, 0x0000, 4);
  builder.add_field(mshs, 6076, 8, 0x0000, 8);
  builder.add_field(mshs, 6077, 0, 0x8000, 12);

  builder.put_utf16(kRootName, u"model_test");
  builder.put_u32(kRoot + 0, kRootName);

  builder.put_utf16(kShapeName, u"mesh_shape");
  builder.put_u32(kShap + 0, 5);
  builder.put_u32(kShap + 4, kShapeName);
  builder.put_f32(kShap + 16, 0.0F);
  builder.put_f32(kShap + 20, 0.0F);
  builder.put_f32(kShap + 24, 0.0F);
  builder.put_f32(kShap + 28, 1.0F);
  builder.put_f32(kShap + 32, 10.0F);
  builder.put_f32(kShap + 36, 20.0F);
  builder.put_f32(kShap + 40, 30.0F);
  builder.put_f32(kShap + 44, 0.0F);
  builder.put_f32(kShap + 48, 0.0F);
  builder.put_u32(kShap + 52, kShapList);

  builder.put_u32(kRoot + 4, kRootList);
  builder.put_u32(kRootList, 1);
  builder.put_u32(kRootList + 4, static_cast<std::uint32_t>(shap) | (0x4000U << 16));
  builder.put_u32(kRootList + 8, kShap);

  builder.put_u32(kShapList, 1);
  builder.put_u32(kShapList + 4, static_cast<std::uint32_t>(mshs) | (0x4000U << 16));
  builder.put_u32(kShapList + 8, kMshs);

  const auto blob = make_mesh_blob(3, 1, 1);
  builder.put_u32(kMshs + 0, 0);
  builder.put_u32(kMshs + 4, 0);
  builder.put_f32(kMshs + 8, 1.0F);
  builder.put_u32(kMshs + 12, kMeshBlock);
  builder.put_u32(kMeshBlock, static_cast<std::uint32_t>(blob.size()));
  for (std::size_t index = 0; index < blob.size(); ++index) {
    builder.put_u8(kMeshBlock + 4 + index, std::to_integer<std::uint8_t>(blob[index]));
  }
  return builder.build("PHY ");
}

void test_phy() {
  const auto payload = make_phy_payload();
  const auto scene = dao::physics::parse_phy(payload, "synthetic.phy");
  CHECK(scene.name == "model_test");
  CHECK(scene.shapes.size() == 1);
  const auto& shape = scene.shapes.front();
  CHECK(shape.kind == dao::physics::ShapeKind::mesh);
  CHECK(shape.name == "mesh_shape");
  CHECK(shape.rotation.has_value());
  check_close((*shape.rotation)[3], 1.0);
  CHECK(shape.position.has_value());
  check_close((*shape.position)[0], 10.0);
  check_close((*shape.position)[1], 20.0);
  check_close((*shape.position)[2], 30.0);
  CHECK(shape.mesh.has_value());
  CHECK(shape.mesh->vertex_count() == 3);
  CHECK(shape.mesh->triangle_count() == 1);
  check_close(shape.mesh->vertices[3], 3.0);
  CHECK(shape.mesh->triangles == std::vector<std::uint32_t>({0, 1, 2}));
  CHECK(scene.mesh_count() == 1);
  CHECK(scene.vertex_count() == 3);
  CHECK(scene.triangle_count() == 1);
}

Bytes make_opf_payload(std::string_view xml) {
  Bytes data(8 + xml.size() + 16, std::byte{0});
  set_u32(data, 0, static_cast<std::uint32_t>(data.size()));
  set_u32(data, 4, static_cast<std::uint32_t>(xml.size()));
  set_ascii(data, 8, xml);
  return data;
}

void test_opf() {
  const std::string xml =
      "<NXUSTREAM2><NxuPhysicsCollection id=\"Static Physics\" sdkVersion=\"272\" "
      "nxuVersion=\"103\">"
      "<NxTriangleMeshDesc id=\"mesh\"><NxSimpleTriangleMesh>"
      "<points>0 0 0 1 0 0 0 1 0</points><triangles>0 1 2</triangles>"
      "</NxSimpleTriangleMesh></NxTriangleMeshDesc>"
      "<NxActorDesc id=\"actor\" name=\"actor_name\" hasBody=\"true\">"
      "<globalPose>1 0 0 0 1 0 0 0 1 10 20 30</globalPose>"
      "<NxBoxShapeDesc dimensions=\"2 4 6\" radius=\"1\">"
      "<NxShapeDesc name=\"box\"><group>3</group>"
      "<skinWidth>0.050000001</skinWidth>"
      "<localPose>1 0 0 0 1 0 0 0 1 1 2 3</localPose></NxShapeDesc>"
      "</NxBoxShapeDesc>"
      "<NxTriangleMeshShapeDesc meshData=\"mesh\"><NxShapeDesc><group>4</group></NxShapeDesc>"
      "</NxTriangleMeshShapeDesc>"
      "</NxActorDesc>"
      "</NxuPhysicsCollection></NXUSTREAM2>";
  const auto payload = make_opf_payload(xml);

  const auto scene = dao::physics::parse_physics_scene(payload, "synthetic.opf");
  CHECK(scene.collection_id == "Static Physics");
  CHECK(scene.sdk_version == "272");
  CHECK(scene.nxu_version == "103");
  CHECK(scene.meshes.size() == 1);
  CHECK(scene.meshes[0].vertices == 3);
  CHECK(scene.meshes[0].triangles == 1);
  CHECK(scene.actors.size() == 1);
  CHECK(scene.actors[0].has_body);
  CHECK(scene.actors[0].shapes.size() == 2);
  CHECK(scene.actors[0].shapes[0].kind == dao::physics::OpfShapeKind::box);
  CHECK(scene.actors[0].shapes[0].skin_width.has_value());
  check_close(*scene.actors[0].shapes[0].skin_width, 0.050000001);
  CHECK(scene.actors[0].shapes[1].kind == dao::physics::OpfShapeKind::triangle_mesh);

  const auto collision = dao::physics::parse_collision_scene(payload, "synthetic.opf");
  CHECK(collision.meshes.size() == 1);
  CHECK(collision.actors.size() == 1);
  CHECK(collision.actors[0].primitives.size() == 1);
  CHECK(collision.actors[0].meshes.size() == 1);
  const auto& primitive = collision.actors[0].primitives[0];
  CHECK(primitive.kind == dao::physics::OpfShapeKind::box);
  CHECK(primitive.group.has_value());
  CHECK(*primitive.group == 3);
  check_close(primitive.pose[9], 11.0);
  check_close(primitive.pose[10], 22.0);
  check_close(primitive.pose[11], 33.0);
  CHECK(primitive.dimensions.has_value());
  check_close((*primitive.dimensions)[0], 2.0);
  check_close((*primitive.dimensions)[1], 4.0);
  check_close((*primitive.dimensions)[2], 6.0);
  CHECK(primitive.skin_width.has_value());
  check_close(*primitive.skin_width, 0.050000001);
  CHECK(collision.actors[0].meshes[0].group.has_value());
  CHECK(*collision.actors[0].meshes[0].group == 4);
  CHECK(collision.instance_triangles() == 1);

  const auto soup = dao::physics::build_triangle_soup(collision);
  CHECK(soup.triangle_count() == 1);
  CHECK(soup.vertices.size() == 9);
  check_close(soup.vertices[0], 10.0);
  check_close(soup.vertices[1], 20.0);
  check_close(soup.vertices[2], 30.0);
  check_close(soup.vertices[3], 11.0);
  CHECK(soup.groups == std::vector<std::int32_t>({4}));
  CHECK(soup.bounds_min.has_value());
  CHECK(soup.bounds_max.has_value());
  check_close((*soup.bounds_min)[0], 10.0);
  check_close((*soup.bounds_max)[0], 11.0);
  check_close((*soup.bounds_max)[1], 21.0);
}

}  // namespace

int main() {
  try {
    test_pose();
    test_mesh_blob();
    test_xml();
    test_phy();
    test_opf();
    std::cout << "physics tests passed\n";
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "physics tests failed: " << exception.what() << '\n';
    return 1;
  }
}
