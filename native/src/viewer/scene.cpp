// scene viewer module implementation.
#include "viewer/scene.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
[[nodiscard]] Mat4 y_up_to_z_up() {
  Mat4 matrix;
  matrix.m[0] = 1.0F;
  matrix.m[1] = 0.0F;
  matrix.m[2] = 0.0F;
  matrix.m[4] = 0.0F;
  matrix.m[5] = 0.0F;
  matrix.m[6] = -1.0F;
  matrix.m[8] = 0.0F;
  matrix.m[9] = 1.0F;
  matrix.m[10] = 0.0F;
  return matrix;
}

/// Apply each `mshh` sub-mesh's bind translation/rotation (`.mmh` `trsl`/`rota`)
/// to the vertices produced by `build_render_model`. Mesh chunks are authored in
/// their node's local space: double-door halves live at 0..2 m and ~4..6 m after
/// their node translation, and door clips rotate each node around that origin.
void apply_submesh_node_transforms(dao::world::RenderModel& model,
                                   const dao::world::ModelHierarchy& hierarchy) {
  for (auto& submesh : model.submeshes) {
    const dao::world::ModelSubmesh* node = nullptr;
    for (const auto& candidate : hierarchy.submeshes) {
      if (candidate.name.size() == submesh.name.size() &&
          std::equal(candidate.name.begin(), candidate.name.end(), submesh.name.begin(),
                     [](unsigned char a, unsigned char b) {
                       return std::tolower(a) == std::tolower(b);
                     })) {
        node = &candidate;
        break;
      }
    }
    if (node == nullptr) {
      continue;
    }
    double x = node->rotation[0];
    double y = node->rotation[1];
    double z = node->rotation[2];
    double w = node->rotation[3];
    const double norm = std::sqrt(x * x + y * y + z * z + w * w);
    const bool identity_rotation =
        norm < 1e-12 || (std::abs(x) < 1e-7 && std::abs(y) < 1e-7 && std::abs(z) < 1e-7);
    const bool identity_translation = std::abs(node->translation[0]) < 1e-7 &&
                                      std::abs(node->translation[1]) < 1e-7 &&
                                      std::abs(node->translation[2]) < 1e-7;
    if (identity_rotation && identity_translation) {
      continue;
    }
    if (norm > 1e-12) {
      x /= norm;
      y /= norm;
      z /= norm;
      w /= norm;
    }
    const auto rotate = [x, y, z, w](float& px, float& py, float& pz) {
      if (std::abs(x) < 1e-7 && std::abs(y) < 1e-7 && std::abs(z) < 1e-7) {
        return;
      }
      const double vx = px;
      const double vy = py;
      const double vz = pz;
      // t = 2 * cross(q.xyz, v); v' = v + w*t + cross(q.xyz, t)
      const double tx = 2.0 * (y * vz - z * vy);
      const double ty = 2.0 * (z * vx - x * vz);
      const double tz = 2.0 * (x * vy - y * vx);
      px = static_cast<float>(vx + w * tx + (y * tz - z * ty));
      py = static_cast<float>(vy + w * ty + (z * tx - x * tz));
      pz = static_cast<float>(vz + w * tz + (x * ty - y * tx));
    };
    for (auto& vertex : submesh.vertices) {
      rotate(vertex.px, vertex.py, vertex.pz);
      vertex.px += node->translation[0];
      vertex.py += node->translation[1];
      vertex.pz += node->translation[2];
      rotate(vertex.nx, vertex.ny, vertex.nz);
    }
  }
}

[[nodiscard]] ModelBounds transformed_model_bounds(const dao::world::RenderModel& model,
                                                   const Mat4& placement) {
  ModelBounds bounds;
  for (const auto& submesh : model.submeshes) {
    for (const auto& vertex : submesh.vertices) {
      const float x = placement.m[0] * vertex.px + placement.m[4] * vertex.py +
                      placement.m[8] * vertex.pz + placement.m[12];
      const float y = placement.m[1] * vertex.px + placement.m[5] * vertex.py +
                      placement.m[9] * vertex.pz + placement.m[13];
      const float z = placement.m[2] * vertex.px + placement.m[6] * vertex.py +
                      placement.m[10] * vertex.pz + placement.m[14];
      bounds.minimum[0] = std::min(bounds.minimum[0], x);
      bounds.minimum[1] = std::min(bounds.minimum[1], y);
      bounds.minimum[2] = std::min(bounds.minimum[2], z);
      bounds.maximum[0] = std::max(bounds.maximum[0], x);
      bounds.maximum[1] = std::max(bounds.maximum[1], y);
      bounds.maximum[2] = std::max(bounds.maximum[2], z);
    }
  }
  if (bounds.minimum[0] > bounds.maximum[0]) {
    bounds.minimum = {0.0F, 0.0F, 0.0F};
    bounds.maximum = {0.0F, 0.0F, 0.0F};
  }
  return bounds;
}

/// Convert a DAO PC normal map (DXT5nm: X in alpha, Y in the grayscale RGB
/// channel, Z reconstructed) into an ordinary RGB tangent-space normal map so
/// blending and sampling can use the standard decode.
void unpack_dxt5nm_normal(dao::render::Texture& texture) {
  for (std::size_t pixel = 0; pixel + 3 < texture.rgba.size(); pixel += 4) {
    const float x = static_cast<float>(texture.rgba[pixel + 3]) / 127.5F - 1.0F;
    const float y = static_cast<float>(texture.rgba[pixel + 1]) / 127.5F - 1.0F;
    const float z = std::sqrt(std::max(0.0F, 1.0F - x * x - y * y));
    texture.rgba[pixel + 0] =
        static_cast<std::uint8_t>(std::clamp((x * 0.5F + 0.5F) * 255.0F + 0.5F, 0.0F, 255.0F));
    texture.rgba[pixel + 1] =
        static_cast<std::uint8_t>(std::clamp((y * 0.5F + 0.5F) * 255.0F + 0.5F, 0.0F, 255.0F));
    texture.rgba[pixel + 2] =
        static_cast<std::uint8_t>(std::clamp((z * 0.5F + 0.5F) * 255.0F + 0.5F, 0.0F, 255.0F));
    texture.rgba[pixel + 3] = 255;
  }
}

/// Perturb a batch's vertex normals with a tangent-space normal map. The
/// software and Vulkan backends evaluate lighting per vertex from the view-space
/// normal, so sampling the map at each vertex's UV gives the face/brow/age
/// normal detail a real shading response without changing the vertex format.
void apply_vertex_normal_map(Batch& batch, const dao::render::Texture& normal_map) {
  if (batch.vertices.size() < 3 || batch.indices.size() < 3 || normal_map.width <= 0 ||
      normal_map.height <= 0) {
    return;
  }
  using Vec3 = std::array<float, 3>;
  const auto subtract = [](const Vec3& a, const Vec3& b) { return Vec3{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
  const auto add = [](Vec3& a, const Vec3& b) { a[0] += b[0]; a[1] += b[1]; a[2] += b[2]; };
  const auto scale = [](const Vec3& a, float s) { return Vec3{a[0] * s, a[1] * s, a[2] * s}; };
  const auto dot = [](const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto cross = [](const Vec3& a, const Vec3& b) {
    return Vec3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                a[0] * b[1] - a[1] * b[0]};
  };
  const auto normalize = [&](Vec3 v) {
    const float length = std::sqrt(dot(v, v));
    if (length > 1e-8F) {
      v[0] /= length;
      v[1] /= length;
      v[2] /= length;
    }
    return v;
  };
  std::vector<Vec3> tangent(batch.vertices.size(), Vec3{0.0F, 0.0F, 0.0F});
  std::vector<Vec3> bitangent(batch.vertices.size(), Vec3{0.0F, 0.0F, 0.0F});
  for (std::size_t triangle = 0; triangle + 2 < batch.indices.size(); triangle += 3) {
    const auto ia = batch.indices[triangle + 0];
    const auto ib = batch.indices[triangle + 1];
    const auto ic = batch.indices[triangle + 2];
    if (ia >= batch.vertices.size() || ib >= batch.vertices.size() ||
        ic >= batch.vertices.size()) {
      continue;
    }
    const auto& a = batch.vertices[ia];
    const auto& b = batch.vertices[ib];
    const auto& c = batch.vertices[ic];
    const Vec3 p0{a.px, a.py, a.pz};
    const Vec3 p1{b.px, b.py, b.pz};
    const Vec3 p2{c.px, c.py, c.pz};
    const Vec3 e1 = subtract(p1, p0);
    const Vec3 e2 = subtract(p2, p0);
    const float du1 = b.u - a.u;
    const float dv1 = b.v - a.v;
    const float du2 = c.u - a.u;
    const float dv2 = c.v - a.v;
    const float determinant = du1 * dv2 - du2 * dv1;
    if (std::fabs(determinant) < 1e-10F) {
      continue;
    }
    const float inverse = 1.0F / determinant;
    const Vec3 tri_tangent =
        scale(subtract(scale(e1, dv2), scale(e2, dv1)), inverse);
    const Vec3 tri_bitangent =
        scale(subtract(scale(e2, du1), scale(e1, du2)), inverse);
    add(tangent[ia], tri_tangent);
    add(tangent[ib], tri_tangent);
    add(tangent[ic], tri_tangent);
    add(bitangent[ia], tri_bitangent);
    add(bitangent[ib], tri_bitangent);
    add(bitangent[ic], tri_bitangent);
  }
  for (std::size_t index = 0; index < batch.vertices.size(); ++index) {
    auto& vertex = batch.vertices[index];
    Vec3 normal = normalize(Vec3{vertex.nx, vertex.ny, vertex.nz});
    if (normal[0] == 0.0F && normal[1] == 0.0F && normal[2] == 0.0F) {
      continue;
    }
    Vec3 t = tangent[index];
    t = subtract(t, scale(normal, dot(normal, t)));
    if (dot(t, t) < 1e-12F) {
      continue;
    }
    t = normalize(t);
    Vec3 b = cross(normal, t);
    if (dot(b, bitangent[index]) < 0.0F) {
      b = scale(b, -1.0F);
    }
    float u = vertex.u - std::floor(vertex.u);
    float v = vertex.v - std::floor(vertex.v);
    const int sx = std::clamp(static_cast<int>(u * static_cast<float>(normal_map.width)), 0,
                              normal_map.width - 1);
    const int sy = std::clamp(static_cast<int>(v * static_cast<float>(normal_map.height)), 0,
                              normal_map.height - 1);
    const auto* texel = normal_map.rgba.data() +
                        (static_cast<std::size_t>(sy) * normal_map.width + sx) * 4;
    const Vec3 tangent_normal{
        static_cast<float>(texel[0]) / 127.5F - 1.0F,
        static_cast<float>(texel[1]) / 127.5F - 1.0F,
        static_cast<float>(texel[2]) / 127.5F - 1.0F};
    const Vec3 perturbed = normalize(
        Vec3{tangent_normal[0] * t[0] + tangent_normal[1] * b[0] + tangent_normal[2] * normal[0],
             tangent_normal[0] * t[1] + tangent_normal[1] * b[1] + tangent_normal[2] * normal[1],
             tangent_normal[0] * t[2] + tangent_normal[1] * b[2] + tangent_normal[2] * normal[2]});
    vertex.nx = perturbed[0];
    vertex.ny = perturbed[1];
    vertex.nz = perturbed[2];
  }
}


std::map<std::string, MaterialResources>& material_resource_cache() {
  static std::map<std::string, MaterialResources> cache;
  return cache;
}

std::map<std::string, dao::render::Texture>& lightmap_atlas_cache() {
  static std::map<std::string, dao::render::Texture> cache;
  return cache;
}

}  // namespace dao::viewer
