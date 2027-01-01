#include "viewer/material_loading.hpp"

#include <sstream>

namespace dao::viewer {
namespace {

/// Load all per-material maps/params used by the Static1/Ch1 shading model:
/// diffuse + tint mask (via ``load_diffuse``) plus the DXT5nm normal map, the
/// specular mask and the falloff/specular parameters declared in the ``.mao``.
[[nodiscard]] MaterialResources load_material_resources_pack(const ResourceManager& manager,
                                                             const std::string& material_name) {
  MaterialResources result;
  static_cast<void>(load_diffuse(manager, material_name, result.texture, result.alpha_test,
                                 result.tint_class, result.tint_mask));
  static_cast<void>(load_material_shading(manager, material_name, result.normal_map,
                                          result.specular_mask, result.falloff,
                                          result.specular_mult));
  return result;
}

}  // namespace

void load_area_materials(MaterialLoadingState& state) {
  const auto& manager = state.manager;
  auto& accumulator = state.accumulator;
  const auto& hair_tint = state.hair_tint;
  const auto& skin_tint = state.skin_tint;
  const auto& eye_tint = state.eye_tint;
  auto& meshes = state.meshes;
  auto& tinted = state.tinted;
  auto& textured = state.textured;
  meshes.reserve(accumulator.batches.size());
  float hair_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  float skin_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  float eye_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  const bool hair_ok = read_tint(manager, hair_tint, 14000, hair_colour);
  const bool skin_ok = read_tint(manager, skin_tint, 14006, skin_colour);
  const bool eye_ok = read_tint(manager, eye_tint, 14000, eye_colour);
  const bool load_debug = std::getenv("DAO_AREA_DEBUG") != nullptr;

  // The room accumulator now holds one bucket per (material, room lights,
  // lightmap atlas). Decode each material's maps once and share them through the
  // persistent cache; decoding per bucket would duplicate every diffuse/normal
  // texture dozens of times.
  std::vector<std::pair<const std::string*, Batch*>> material_entries;
  material_entries.reserve(accumulator.batches.size());
  std::vector<std::string> unique_materials;
  std::map<std::string, std::size_t> material_index;
  for (auto& [name, batch] : accumulator.batches) {
    const std::string material = batch.material.empty() ? name : batch.material;
    if (material_index.find(material) == material_index.end()) {
      material_index.emplace(material, unique_materials.size());
      unique_materials.push_back(material);
    }
    material_entries.emplace_back(&name, &batch);
  }
  std::vector<MaterialResources> loaded(unique_materials.size());
  auto load_one = [&](std::size_t index) {
    loaded[index] = load_material_resources_pack(manager, unique_materials[index]);
  };
  unsigned material_threads = 1;
  if (!load_debug && unique_materials.size() > 3) {
    material_threads = std::thread::hardware_concurrency();
    if (material_threads == 0) {
      material_threads = 4;
    }
    material_threads = std::clamp(material_threads, 1U, 8U);
  }
  if (material_threads <= 1) {
    for (std::size_t index = 0; index < unique_materials.size(); ++index) {
      load_one(index);
    }
  } else {
    std::vector<std::thread> workers;
    workers.reserve(material_threads);
    for (unsigned worker = 0; worker < material_threads; ++worker) {
      workers.emplace_back([&, worker]() {
        for (std::size_t index = worker; index < unique_materials.size();
             index += material_threads) {
          load_one(index);
        }
      });
    }
    for (auto& worker : workers) {
      worker.join();
    }
  }
  auto& cache = material_resource_cache();
  std::vector<const MaterialResources*> resource_ptrs(unique_materials.size(), nullptr);
  for (std::size_t index = 0; index < unique_materials.size(); ++index) {
    // Replace any partially populated entry (e.g. the chargen body cache only
    // decodes diffuse/tint): this caller needs normals/specular masks too.
    auto inserted = cache.try_emplace(unique_materials[index]);
    inserted.first->second = std::move(loaded[index]);
    resource_ptrs[index] = &inserted.first->second;
  }

  meshes.resize(material_entries.size());
  std::size_t texture_count = 0;
  std::size_t tint_count = 0;
  for (std::size_t index = 0; index < material_entries.size(); ++index) {
    const std::string& key_name = *material_entries[index].first;
    Batch& batch = *material_entries[index].second;
    const std::string material = batch.material.empty() ? key_name : batch.material;
    const auto found_index = material_index.find(material);
    batch.material_res =
        found_index != material_index.end() ? resource_ptrs[found_index->second] : nullptr;
    if (batch.material_res == nullptr) {
      continue;
    }
    const MaterialResources& resources = *batch.material_res;
    batch.alpha_test = resources.alpha_test;
    batch.tint_class = resources.tint_class;
    dao::render::MeshData mesh;
    mesh.vertices = std::move(batch.vertices);
    mesh.indices = std::move(batch.indices);
    if (load_debug) {
      std::size_t bad_values = 0;
      float low[3] = {1e30F, 1e30F, 1e30F};
      float high[3] = {-1e30F, -1e30F, -1e30F};
      for (const auto& vertex : mesh.vertices) {
        const float position[3] = {vertex.px, vertex.py, vertex.pz};
        for (int axis = 0; axis < 3; ++axis) {
          if (!std::isfinite(position[axis])) {
            ++bad_values;
          } else {
            low[axis] = std::min(low[axis], position[axis]);
            high[axis] = std::max(high[axis], position[axis]);
          }
        }
      }
      if (std::getenv("DAO_NORMAL_DEBUG") != nullptr && !mesh.vertices.empty()) {
        const auto& first = mesh.vertices.front();
        std::cerr << "normals " << key_name << " first " << first.nx << ' ' << first.ny << ' '
                  << first.nz << '\n';
      }
      if (bad_values > 0 || high[0] - low[0] > 500.0F || high[1] - low[1] > 500.0F ||
          high[2] - low[2] > 500.0F) {
        std::cerr << "suspect mesh " << key_name << " verts " << mesh.vertices.size()
                  << " nonfinite " << bad_values << " extent " << (high[0] - low[0]) << ' '
                  << (high[1] - low[1]) << ' ' << (high[2] - low[2]) << std::endl;
      }
    }
    meshes[index] = std::move(mesh);
    if (resources.texture.width > 0) {
      ++texture_count;
    }
    const float* source = nullptr;
    if (resources.tint_class == 1 && hair_ok) {
      source = hair_colour;
      batch.tint_luminance = true;
    } else if (resources.tint_class == 2 && skin_ok) {
      // Only bare skin (nude parts and the face), never the robe: tinting
      // ``Character.mat`` wholesale would recolour clothing too.
      auto material_name = material;
      std::transform(material_name.begin(), material_name.end(), material_name.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      // With a tint mask the atlas itself decides which texels are skin, so
      // the whole ``Character.mat`` family can take the tint safely.
      if (resources.tint_mask.width > 0 || material_name.find("_nud") != std::string::npos ||
          material_name.find("_hed") != std::string::npos ||
          material_name.find("_hnd") != std::string::npos) {
        source = skin_colour;
      }
    } else if (resources.tint_class == 3 && eye_ok) {
      source = eye_colour;
    }
    if (load_debug) {
      std::cerr << "  batch " << key_name << (batch.alpha_test ? " ALPHA" : "") << " tex "
                << resources.texture.width << 'x' << resources.texture.height << " nm "
                << resources.normal_map.width << 'x' << resources.normal_map.height << " spec "
                << resources.specular_mask.width << 'x' << resources.specular_mask.height
                << " tint_class " << resources.tint_class << '\n';
    }
    if (source != nullptr) {
      std::copy(source, source + 4, batch.tint);
      ++tint_count;
    }
  }
  textured += texture_count;
  tinted += tint_count;
}

}  // namespace dao::viewer
