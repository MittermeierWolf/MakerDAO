#pragma once
// Material / texture batch loading for the area viewer (extracted from
// run_area_view): moves accumulator batches into render meshes, loads diffuse
// textures, applies hair/skin/eye tints, and loads materials in parallel.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/material.hpp"
#include "viewer/appearance.hpp"
#include "viewer/scene.hpp"

namespace dao::viewer {

struct MaterialLoadingState {
  const ResourceManager& manager;
  Accumulator& accumulator;
  const std::string& hair_tint;
  const std::string& skin_tint;
  const std::string& eye_tint;
  std::vector<dao::render::MeshData>& meshes;
  std::size_t& tinted;
  std::size_t& textured;
};

void load_area_materials(MaterialLoadingState& state);

}  // namespace dao::viewer
