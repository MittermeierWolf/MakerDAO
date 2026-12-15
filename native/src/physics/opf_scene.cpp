#include "dao/physics/opf_scene.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace dao::physics {
namespace {

constexpr std::size_t kOpfHeaderSize = 8;
constexpr std::string_view kOpfMarker = "<NXUSTREAM2>";
constexpr std::string_view kOpfClosing = "</NXUSTREAM2>";

struct ShapeTag {
  std::string_view name;
  OpfShapeKind kind;
};

constexpr ShapeTag kShapeTags[] = {
    {"NxTriangleMeshShapeDesc", OpfShapeKind::triangle_mesh},
    {"NxCapsuleShapeDesc", OpfShapeKind::capsule},
    {"NxBoxShapeDesc", OpfShapeKind::box},
    {"NxSphereShapeDesc", OpfShapeKind::sphere},
    {"NxConvexMeshShapeDesc", OpfShapeKind::convex_mesh},
    {"NxHeightFieldShapeDesc", OpfShapeKind::height_field},
    {"NxPlaneShapeDesc", OpfShapeKind::plane},
};

[[nodiscard]] std::optional<OpfShapeKind> shape_kind(std::string_view name) noexcept {
  for (const auto& tag : kShapeTags) {
    if (tag.name == name) {
      return tag.kind;
    }
  }
  return std::nullopt;
}

template <typename Function>
void visit_shapes(const xml::Node& node, Function&& function) {
  if (const auto kind = shape_kind(node.name)) {
    function(node, *kind);
  }
  for (const auto& child : node.children) {
    visit_shapes(child, function);
  }
}

[[nodiscard]] bool is_space(char character) noexcept {
  return character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
         character == '\f' || character == '\v';
}

[[nodiscard]] std::string_view trim(std::string_view text) {
  while (!text.empty() && is_space(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && is_space(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

[[nodiscard]] bool ascii_equals_ignore_case(std::string_view left, std::string_view right) noexcept {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t index = 0; index < left.size(); ++index) {
    const auto a = static_cast<unsigned char>(left[index]);
    const auto b = static_cast<unsigned char>(right[index]);
    const auto lower_a = a >= 'A' && a <= 'Z' ? static_cast<unsigned char>(a + 32) : a;
    const auto lower_b = b >= 'A' && b <= 'Z' ? static_cast<unsigned char>(b + 32) : b;
    if (lower_a != lower_b) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] std::optional<double> parse_double(std::string_view token) {
  if (token.empty()) {
    return std::nullopt;
  }
  bool negative = false;
  if (token.front() == '+' || token.front() == '-') {
    negative = token.front() == '-';
    token.remove_prefix(1);
  }
  if (token.empty()) {
    return std::nullopt;
  }

  std::string lowered;
  lowered.reserve(token.size());
  for (const char character : token) {
    lowered.push_back(static_cast<char>(
        character >= 'A' && character <= 'Z' ? character + 32 : character));
  }
  if (lowered == "inf" || lowered == "infinity") {
    return negative ? -std::numeric_limits<double>::infinity()
                    : std::numeric_limits<double>::infinity();
  }
  if (lowered == "nan") {
    return std::numeric_limits<double>::quiet_NaN();
  }

  double value = 0.0;
  const auto result = std::from_chars(token.data(), token.data() + token.size(), value,
                                      std::chars_format::general);
  if (result.ec == std::errc::result_out_of_range) {
    return negative ? -std::numeric_limits<double>::infinity()
                    : std::numeric_limits<double>::infinity();
  }
  if (result.ec != std::errc() || result.ptr != token.data() + token.size()) {
    return std::nullopt;
  }
  return negative ? -value : value;
}

[[nodiscard]] std::optional<std::int64_t> parse_integer(std::string_view token) {
  token = trim(token);
  if (token.empty()) {
    return std::nullopt;
  }
  bool negative = false;
  if (token.front() == '+' || token.front() == '-') {
    negative = token.front() == '-';
    token.remove_prefix(1);
  }
  if (token.empty()) {
    return std::nullopt;
  }
  std::uint64_t value = 0;
  const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
  if (result.ec != std::errc() || result.ptr != token.data() + token.size()) {
    return std::nullopt;
  }
  if (negative) {
    if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1) {
      return std::nullopt;
    }
    if (value == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1) {
      return std::numeric_limits<std::int64_t>::min();
    }
    return -static_cast<std::int64_t>(value);
  }
  if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    return std::nullopt;
  }
  return static_cast<std::int64_t>(value);
}

template <typename Function>
void for_each_token(std::string_view text, Function&& function) {
  std::size_t index = 0;
  while (index < text.size()) {
    while (index < text.size() && is_space(text[index])) {
      ++index;
    }
    const std::size_t start = index;
    while (index < text.size() && !is_space(text[index])) {
      ++index;
    }
    if (index > start) {
      function(text.substr(start, index - start));
    }
  }
}

[[nodiscard]] std::optional<std::vector<double>> floats_lenient(std::string_view text) {
  std::vector<double> values;
  bool valid = true;
  for_each_token(text, [&values, &valid](std::string_view token) {
    const auto value = parse_double(token);
    if (!value) {
      valid = false;
      return;
    }
    values.push_back(*value);
  });
  if (!valid) {
    return std::nullopt;
  }
  return values;
}

[[nodiscard]] std::vector<double> floats_strict(std::string_view text) {
  std::vector<double> values;
  bool valid = true;
  for_each_token(text, [&values, &valid](std::string_view token) {
    const auto value = parse_double(token);
    if (!value) {
      valid = false;
      return;
    }
    values.push_back(*value);
  });
  if (!valid) {
    throw OpfSceneError("invalid float list: " + std::string(text.substr(0, 40)));
  }
  return values;
}

[[nodiscard]] std::vector<std::int32_t> indices_strict(std::string_view text) {
  std::vector<std::int32_t> values;
  bool valid = true;
  for_each_token(text, [&values, &valid](std::string_view token) {
    const auto value = parse_integer(token);
    if (!value || *value < std::numeric_limits<std::int32_t>::min() ||
        *value > std::numeric_limits<std::int32_t>::max()) {
      valid = false;
      return;
    }
    values.push_back(static_cast<std::int32_t>(*value));
  });
  if (!valid) {
    throw OpfSceneError("invalid index list: " + std::string(text.substr(0, 40)));
  }
  return values;
}

[[nodiscard]] std::size_t token_count(std::string_view text) noexcept {
  std::size_t count = 0;
  for_each_token(text, [&count](std::string_view) { ++count; });
  return count;
}

[[nodiscard]] std::string attribute_or(const xml::Node& node, std::string_view name,
                                       std::string_view fallback = {}) {
  const auto* value = node.attribute(name);
  return value == nullptr ? std::string(fallback) : *value;
}

[[nodiscard]] std::optional<std::string_view> attribute_view(const xml::Node& node,
                                                             std::string_view name) {
  const auto* value = node.attribute(name);
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string_view(*value);
}

[[nodiscard]] std::optional<std::string_view> child_text(const xml::Node* node,
                                                         std::string_view name) {
  return node == nullptr ? std::nullopt : node->child_text(name);
}

[[nodiscard]] std::optional<double> first_float(std::optional<std::string_view> text) {
  if (!text || text->empty()) {
    return std::nullopt;
  }
  std::optional<double> result;
  for_each_token(*text, [&result](std::string_view token) {
    if (!result) {
      result = parse_double(token);
    }
  });
  return result;
}

[[nodiscard]] std::optional<std::int64_t> integer_text(std::optional<std::string_view> text) {
  if (!text) {
    return std::nullopt;
  }
  return parse_integer(*text);
}

struct Bounds {
  std::optional<std::array<double, 3>> minimum;
  std::optional<std::array<double, 3>> maximum;
  std::size_t count = 0;
};

/// Lenient xyz bounds used by ``physics_scene._points_bounds``.
[[nodiscard]] Bounds points_bounds(std::optional<std::string_view> text) {
  if (!text || text->empty()) {
    return {};
  }
  const auto values = floats_lenient(*text);
  if (!values || values->empty() || values->size() % 3 != 0) {
    return {};
  }
  Bounds bounds;
  const std::size_t count = values->size() / 3;
  std::array<double, 3> minimum{(*values)[0], (*values)[1], (*values)[2]};
  std::array<double, 3> maximum = minimum;
  for (std::size_t index = 1; index < count; ++index) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const double value = (*values)[index * 3 + axis];
      minimum[axis] = std::min(minimum[axis], value);
      maximum[axis] = std::max(maximum[axis], value);
    }
  }
  bounds.minimum = minimum;
  bounds.maximum = maximum;
  bounds.count = count;
  return bounds;
}

[[nodiscard]] PhysicsMesh read_physics_mesh(const xml::Node& element) {
  const auto* simple = element.child("NxSimpleTriangleMesh");
  const auto bounds = points_bounds(child_text(simple, "points"));
  PhysicsMesh mesh;
  mesh.mesh_id = attribute_or(element, "id");
  mesh.vertices = bounds.count;
  mesh.triangles = token_count(child_text(simple, "triangles").value_or(std::string_view{})) / 3;
  mesh.bounds_min = bounds.minimum;
  mesh.bounds_max = bounds.maximum;
  return mesh;
}

[[nodiscard]] PhysicsShape read_physics_shape(const xml::Node& element, OpfShapeKind kind) {
  const auto* base = element.child("NxShapeDesc");
  PhysicsShape shape;
  shape.kind = kind;
  shape.mesh_data = attribute_or(element, "meshData");
  if (base != nullptr) {
    if (const auto text = base->child_text("localPose"); text && !text->empty()) {
      if (const auto values = floats_lenient(*text)) {
        shape.local_pose = *values;
      }
    }
    shape.group = integer_text(base->child_text("group"));
    shape.name = attribute_or(*base, "name");
    shape.skin_width = first_float(child_text(base, "skinWidth"));
  }
  if (const auto dimensions = attribute_view(element, "dimensions");
      dimensions && !dimensions->empty()) {
    if (const auto values = floats_lenient(*dimensions)) {
      shape.dimensions = *values;
    }
  }
  shape.radius = first_float(attribute_view(element, "radius"));
  shape.height = first_float(attribute_view(element, "height"));
  return shape;
}

[[nodiscard]] bool parse_bool(std::string_view text) {
  return ascii_equals_ignore_case(text, "true");
}

[[nodiscard]] PhysicsActor read_physics_actor(const xml::Node& element) {
  PhysicsActor actor;
  actor.actor_id = attribute_or(element, "id");
  actor.name = attribute_or(element, "name");
  actor.has_body = parse_bool(attribute_or(element, "hasBody"));
  if (const auto text = element.child_text("globalPose"); text && !text->empty()) {
    if (const auto values = floats_lenient(*text)) {
      actor.global_pose = *values;
    }
  }
  visit_shapes(element, [&actor](const xml::Node& node, OpfShapeKind kind) {
    actor.shapes.push_back(read_physics_shape(node, kind));
  });
  return actor;
}

[[nodiscard]] Pose parse_pose(std::optional<std::string_view> text) {
  if (!text || text->empty()) {
    return kIdentityPose;
  }
  const auto values = floats_strict(*text);
  if (values.size() < 12) {
    throw OpfSceneError("pose has " + std::to_string(values.size()) + " values instead of 12");
  }
  Pose pose{};
  std::copy_n(values.begin(), 12, pose.begin());
  return pose;
}

[[nodiscard]] std::vector<float> parse_points(std::string_view text) {
  const auto values = floats_strict(text);
  if (values.size() % 3 != 0) {
    throw OpfSceneError("float list has " + std::to_string(values.size()) +
                        " values, not a multiple of 3");
  }
  std::vector<float> points;
  points.reserve(values.size());
  for (const double value : values) {
    points.push_back(static_cast<float>(value));
  }
  return points;
}

[[nodiscard]] MeshGeometry read_mesh_geometry(const xml::Node& element) {
  const auto* simple = element.child("NxSimpleTriangleMesh");
  MeshGeometry mesh;
  mesh.mesh_id = attribute_or(element, "id");
  mesh.points = parse_points(child_text(simple, "points").value_or(std::string_view{}));
  mesh.triangles = indices_strict(child_text(simple, "triangles").value_or(std::string_view{}));
  if (mesh.triangles.size() % 3 != 0) {
    throw OpfSceneError("mesh '" + mesh.mesh_id + "' has partial triangles");
  }
  return mesh;
}

[[nodiscard]] ActorCollision read_actor_collision(const xml::Node& element) {
  ActorCollision actor;
  actor.actor_id = attribute_or(element, "id");
  actor.name = attribute_or(element, "name");
  actor.pose = parse_pose(element.child_text("globalPose"));

  visit_shapes(element, [&actor](const xml::Node& node, OpfShapeKind kind) {
    const auto* base = node.child("NxShapeDesc");
    const Pose local = parse_pose(child_text(base, "localPose"));
    const Pose world = compose(actor.pose, local);
    const auto group = integer_text(child_text(base, "group"));
    if (kind == OpfShapeKind::triangle_mesh) {
      MeshInstance instance;
      instance.mesh_id = attribute_or(node, "meshData");
      instance.pose = world;
      instance.group = group;
      actor.meshes.push_back(std::move(instance));
    } else if (kind == OpfShapeKind::box || kind == OpfShapeKind::capsule ||
               kind == OpfShapeKind::sphere) {
      CollisionPrimitive primitive;
      primitive.kind = kind;
      primitive.actor = actor.name;
      primitive.group = group;
      primitive.pose = world;
      if (const auto* dimensions = node.attribute("dimensions")) {
        const auto values = floats_strict(*dimensions);
        if (values.size() % 3 != 0) {
          throw OpfSceneError("float list has " + std::to_string(values.size()) +
                              " values, not a multiple of 3");
        }
        if (values.size() >= 3) {
          // collision_scene._floats stores these in array('f'), so round to
          // float before exposing them.
          primitive.dimensions = std::array<double, 3>{
              static_cast<double>(static_cast<float>(values[0])),
              static_cast<double>(static_cast<float>(values[1])),
              static_cast<double>(static_cast<float>(values[2]))};
        }
      }
      primitive.radius = first_float(attribute_view(node, "radius"));
      primitive.height = first_float(attribute_view(node, "height"));
      primitive.skin_width = first_float(child_text(base, "skinWidth"));
      actor.primitives.push_back(std::move(primitive));
    }
  });
  return actor;
}

[[nodiscard]] const xml::Node& collection_of(const xml::Node& root) {
  const auto* collection = root.child("NxuPhysicsCollection");
  if (collection == nullptr) {
    throw OpfSceneError("missing NxuPhysicsCollection");
  }
  return *collection;
}

[[nodiscard]] std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    throw OpfSceneError("cannot open " + path.string());
  }
  stream.seekg(0, std::ios::end);
  const auto end = stream.tellg();
  if (end < 0) {
    throw OpfSceneError("cannot determine the size of " + path.string());
  }
  std::vector<std::byte> data(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!data.empty()) {
    stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!stream) {
      throw OpfSceneError("short read for " + path.string());
    }
  }
  return data;
}

}  // namespace

std::string_view to_string(OpfShapeKind kind) noexcept {
  switch (kind) {
    case OpfShapeKind::triangle_mesh:
      return "triangle_mesh";
    case OpfShapeKind::capsule:
      return "capsule";
    case OpfShapeKind::box:
      return "box";
    case OpfShapeKind::sphere:
      return "sphere";
    case OpfShapeKind::convex_mesh:
      return "convex_mesh";
    case OpfShapeKind::height_field:
      return "height_field";
    case OpfShapeKind::plane:
      return "plane";
  }
  return "unknown";
}

xml::Node parse_opf_document(std::span<const std::byte> data) {
  if (data.size() < kOpfHeaderSize) {
    throw OpfSceneError("file is shorter than the .opf header");
  }
  const auto read_u32 = [&data](std::size_t offset) {
    return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(data[offset]) |
                                      (std::to_integer<std::uint32_t>(data[offset + 1]) << 8) |
                                      (std::to_integer<std::uint32_t>(data[offset + 2]) << 16) |
                                      (std::to_integer<std::uint32_t>(data[offset + 3]) << 24));
  };
  const auto declared_size = read_u32(0);
  if (declared_size != data.size()) {
    throw OpfSceneError("declared size " + std::to_string(declared_size) +
                        " does not match file size " + std::to_string(data.size()));
  }
  const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
  const auto marker = text.find(kOpfMarker);
  if (marker == std::string_view::npos) {
    throw OpfSceneError("missing <NXUSTREAM2> document");
  }
  auto end = text.find(kOpfClosing, marker);
  if (end == std::string_view::npos) {
    throw OpfSceneError("unterminated <NXUSTREAM2> document");
  }
  end += kOpfClosing.size();
  try {
    return xml::parse(text.substr(marker, end - marker));
  } catch (const xml::XmlError& error) {
    throw OpfSceneError(std::string("invalid NxuStream2 XML: ") + error.what());
  }
}

std::size_t CollisionScene::mesh_instances() const noexcept {
  std::size_t total = 0;
  for (const auto& actor : actors) {
    total += actor.meshes.size();
  }
  return total;
}

std::size_t CollisionScene::instance_triangles() const noexcept {
  std::size_t total = 0;
  for (const auto& actor : actors) {
    for (const auto& instance : actor.meshes) {
      const auto found = meshes.find(instance.mesh_id);
      if (found != meshes.end()) {
        total += found->second.triangle_count();
      }
    }
  }
  return total;
}

PhysicsScene parse_physics_scene(std::span<const std::byte> data, std::string source) {
  const auto root = parse_opf_document(data);
  const auto& collection = collection_of(root);

  PhysicsScene scene;
  scene.path = std::move(source);
  scene.collection_id = attribute_or(collection, "id");
  scene.sdk_version = attribute_or(collection, "sdkVersion");
  scene.nxu_version = attribute_or(collection, "nxuVersion");

  std::vector<const xml::Node*> meshes;
  collection.collect("NxTriangleMeshDesc", meshes);
  scene.meshes.reserve(meshes.size());
  for (const auto* mesh : meshes) {
    scene.meshes.push_back(read_physics_mesh(*mesh));
  }

  std::vector<const xml::Node*> actors;
  collection.collect("NxActorDesc", actors);
  scene.actors.reserve(actors.size());
  for (const auto* actor : actors) {
    scene.actors.push_back(read_physics_actor(*actor));
  }
  return scene;
}

PhysicsScene read_physics_scene(const std::filesystem::path& path) {
  return parse_physics_scene(read_file_bytes(path), path.string());
}

CollisionScene parse_collision_scene(std::span<const std::byte> data, std::string source,
                                     std::size_t max_triangles) {
  const auto root = parse_opf_document(data);
  const auto& collection = collection_of(root);

  CollisionScene scene;
  scene.path = std::move(source);

  std::vector<const xml::Node*> meshes;
  collection.collect("NxTriangleMeshDesc", meshes);
  for (const auto* mesh : meshes) {
    auto geometry = read_mesh_geometry(*mesh);
    scene.meshes.insert_or_assign(geometry.mesh_id, std::move(geometry));
  }

  std::vector<const xml::Node*> actors;
  collection.collect("NxActorDesc", actors);
  scene.actors.reserve(actors.size());
  for (const auto* actor : actors) {
    scene.actors.push_back(read_actor_collision(*actor));
  }

  if (scene.instance_triangles() > max_triangles) {
    throw OpfSceneError(std::to_string(scene.instance_triangles()) +
                        " instanced triangles exceed the caller limit");
  }
  return scene;
}

CollisionScene read_collision_scene(const std::filesystem::path& path,
                                    std::size_t max_triangles) {
  return parse_collision_scene(read_file_bytes(path), path.string(), max_triangles);
}

TriangleSoup build_triangle_soup(const CollisionScene& scene, std::size_t max_triangles) {
  if (scene.instance_triangles() > max_triangles) {
    throw OpfSceneError(std::to_string(scene.instance_triangles()) +
                        " instanced triangles exceed the caller limit");
  }

  TriangleSoup soup;
  std::optional<std::array<double, 3>> minimum;
  std::optional<std::array<double, 3>> maximum;

  for (const auto& actor : scene.actors) {
    for (const auto& instance : actor.meshes) {
      const auto found = scene.meshes.find(instance.mesh_id);
      if (found == scene.meshes.end()) {
        continue;
      }
      const auto& mesh = found->second;
      const auto base = static_cast<std::int32_t>(soup.vertices.size() / 3);
      const auto world = transform_points(mesh.points, instance.pose);
      soup.vertices.insert(soup.vertices.end(), world.begin(), world.end());
      soup.triangles.reserve(soup.triangles.size() + mesh.triangles.size());
      for (const auto index : mesh.triangles) {
        soup.triangles.push_back(static_cast<std::int32_t>(index + base));
      }
      const auto group = instance.group.value_or(-1);
      soup.groups.insert(soup.groups.end(), mesh.triangle_count(),
                         static_cast<std::int32_t>(group));

      for (std::size_t index = 0; index + 2 < world.size(); index += 3) {
        const std::array<double, 3> point{world[index], world[index + 1], world[index + 2]};
        if (!minimum) {
          minimum = point;
          maximum = point;
        } else {
          for (std::size_t axis = 0; axis < 3; ++axis) {
            (*minimum)[axis] = std::min((*minimum)[axis], point[axis]);
            (*maximum)[axis] = std::max((*maximum)[axis], point[axis]);
          }
        }
      }
    }
  }

  soup.bounds_min = minimum;
  soup.bounds_max = maximum;
  return soup;
}

}  // namespace dao::physics
