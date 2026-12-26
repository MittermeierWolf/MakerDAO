#include "viewer/material_loading.hpp"

namespace dao::viewer {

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
  std::vector<std::pair<const std::string*, Batch*>> material_entries;
  material_entries.reserve(accumulator.batches.size());
  for (auto& [name, batch] : accumulator.batches) {
    material_entries.emplace_back(&name, &batch);
  }
  meshes.resize(material_entries.size());
  std::vector<char> texture_ok(material_entries.size(), 0);
  std::vector<char> tint_applied(material_entries.size(), 0);
  const bool load_debug = std::getenv("DAO_AREA_DEBUG") != nullptr;
  const auto load_material_entry = [&](std::size_t index) {
    const std::string& name = *material_entries[index].first;
    Batch& batch = *material_entries[index].second;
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
        std::cerr << "normals " << name << " first " << first.nx << ' ' << first.ny << ' '
                  << first.nz << '\n';
      }
      if (bad_values > 0 || high[0] - low[0] > 500.0F || high[1] - low[1] > 500.0F ||
          high[2] - low[2] > 500.0F) {
        std::cerr << "suspect mesh " << name << " verts " << mesh.vertices.size() << " nonfinite "
                  << bad_values << " extent " << (high[0] - low[0]) << ' ' << (high[1] - low[1])
                  << ' ' << (high[2] - low[2]) << std::endl;
      }
    }
    meshes[index] = std::move(mesh);
    if (load_diffuse(manager, name, batch.texture, batch.alpha_test, batch.tint_class,
                     batch.tint_mask)) {
      texture_ok[index] = 1;
    }
    const float* source = nullptr;
    if (batch.tint_class == 1 && hair_ok) {
      source = hair_colour;
      batch.tint_luminance = true;
    } else if (batch.tint_class == 2 && skin_ok) {
      // Only bare skin (nude parts and the face), never the robe: tinting
      // ``Character.mat`` wholesale would recolour clothing too.
      auto material_name = name;
      std::transform(material_name.begin(), material_name.end(), material_name.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      // With a tint mask the atlas itself decides which texels are skin, so
      // the whole ``Character.mat`` family can take the tint safely.
      if (batch.tint_mask.width > 0 || material_name.find("_nud") != std::string::npos ||
          material_name.find("_hed") != std::string::npos ||
          material_name.find("_hnd") != std::string::npos) {
        source = skin_colour;
      }
    } else if (batch.tint_class == 3 && eye_ok) {
      source = eye_colour;
    }
    if (load_debug) {
      std::cerr << "  batch " << name << (batch.alpha_test ? " ALPHA" : "") << " tex "
                << batch.texture.width << 'x' << batch.texture.height << " tint_class "
                << batch.tint_class << '\n';
    }
    if (source != nullptr) {
      std::copy(source, source + 4, batch.tint);
      tint_applied[index] = 1;
    }
  };
  unsigned material_threads = 1;
  if (!load_debug && material_entries.size() > 3) {
    material_threads = std::thread::hardware_concurrency();
    if (material_threads == 0) {
      material_threads = 4;
    }
    material_threads = std::clamp(material_threads, 1U, 8U);
  }
  if (material_threads <= 1) {
    for (std::size_t index = 0; index < material_entries.size(); ++index) {
      load_material_entry(index);
    }
  } else {
    std::vector<std::thread> workers;
    workers.reserve(material_threads);
    for (unsigned worker = 0; worker < material_threads; ++worker) {
      workers.emplace_back([&, worker]() {
        for (std::size_t index = worker; index < material_entries.size();
             index += material_threads) {
          load_material_entry(index);
        }
      });
    }
    for (auto& worker : workers) {
      worker.join();
    }
  }
  for (std::size_t index = 0; index < material_entries.size(); ++index) {
    textured += texture_ok[index] != 0 ? 1 : 0;
    tinted += tint_applied[index] != 0 ? 1 : 0;
  }
}

}  // namespace dao::viewer
