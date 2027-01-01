// player viewer module implementation.
#include "viewer/player.hpp"
#include <unordered_map>
#include "viewer/common.hpp"

namespace dao::viewer {
/// Assemble one creature template (``.utc``) into the player's model-space
/// batches. Returns false and fills ``error`` when the template, appearance or
/// meshes cannot be read.
bool build_player_body(PlayerBody& body, const ResourceManager& manager,
                       const AppearanceTable& appearances, VariationTables& tables,
                       std::string_view template_name, std::string& error,
                       std::string_view head_morph_override,
                       const HeadMorphOverrides* morph_overrides,
                       const HeadMorph* saved_morph,
                       std::string_view equipment_template) {
  std::string entry(template_name);
  if (entry.find('.') == std::string::npos) {
    entry += ".utc";
  }
  const auto resolution = manager.resolve(entry);
  if (resolution.missing()) {
    error = "player template " + entry + " not found";
    return false;
  }
  dao::gff3::GFF3File document;
  try {
    document =
        dao::gff3::parse_gff3(manager.read_resolution(resolution), resolution.winner->name);
  } catch (const std::exception& problem) {
    error = "player template " + entry + " unreadable: " + problem.what();
    return false;
  }
  if (!document.root) {
    error = "player template " + entry + " has no root";
    return false;
  }
  const auto type_id = appearance_type(*document.root);
  const auto* appearance = type_id ? appearances.lookup(*type_id) : nullptr;
  if (appearance == nullptr) {
    error = "player appearance not in apr_base.gda";
    return false;
  }
  if (appearance->game_walk_speed > 0.0) {
    body.walk_speed = appearance->game_walk_speed;
  }
  if (appearance->game_run_speed > 0.0) {
    body.jog_speed = appearance->game_run_speed;
  }
  if (appearance->radius > 0.0) {
    body.personal_space = appearance->radius;
  }
  if (appearance->anim_walk_speed > 0.0) {
    body.walk_animation_rate = appearance->game_walk_speed / appearance->anim_walk_speed;
  }
  if (appearance->anim_run_speed > 0.0) {
    body.jog_animation_rate = appearance->game_run_speed / appearance->anim_run_speed;
  }
  HeadMorph morph;
  if (const auto* appearance_data = document.root->find("Appearance Data");
      appearance_data != nullptr) {
    if (const auto* structure =
            std::get_if<dao::gff3::StructPtr>(&appearance_data->value.storage);
        structure != nullptr && *structure) {
      if (const auto* head_morph = (*structure)->find("HeadMorph"); head_morph != nullptr) {
        morph = read_head_morph(manager,
                                trim_nul(std::get<std::string>(head_morph->value.storage)));
      }
    }
  }
  if (morph.meshes.empty() && appearance->model.empty()) {
    morph = default_head_morph(manager, *appearance,
                               dao::world::gender_code(*document.root));
  }
  if (!head_morph_override.empty()) {
    morph = read_head_morph(manager, head_morph_override);
    if (morph.meshes.empty() && appearance->model.empty()) {
      morph = default_head_morph(manager, *appearance,
                                 dao::world::gender_code(*document.root));
    }
  }
  if (morph_overrides != nullptr) {
    apply_head_morph_overrides(manager, *morph_overrides, morph);
  }
  if (saved_morph != nullptr && !saved_morph->meshes.empty()) {
    morph = *saved_morph;
  }
  // Optional outfit source (chargen ``default_*.utc`` preload templates): use its
  // Equip_ItemList armor/clothing pieces while keeping the selected race/gender
  // body, head and skin from the main template.
  dao::gff3::GFF3File equipment_document;
  const dao::gff3::GFF3File* equipment_source = &document;
  if (!equipment_template.empty()) {
    std::string equipment_entry(equipment_template);
    if (equipment_entry.find('.') == std::string::npos) {
      equipment_entry += ".utc";
    }
    const auto equipment_resolution = manager.resolve(equipment_entry);
    if (!equipment_resolution.missing()) {
      try {
        equipment_document = dao::gff3::parse_gff3(manager.read_resolution(equipment_resolution),
                                                   equipment_resolution.winner->name);
        if (equipment_document.root) {
          equipment_source = &equipment_document;
        }
      } catch (const std::exception&) {
        // Fall back to the main template's own equipment.
      }
    }
  }
  std::vector<std::string> meshes = appearance->mesh_names();
  bool wears_helmet = false;
  if (appearance->model.empty()) {
    const auto parts = dao::world::assemble_body(*equipment_source, *appearance,
                                                dao::world::gender_code(*document.root),
                                                manager, tables);
    meshes.clear();
    for (const auto& part : parts) {
      if (!morph.meshes.empty() && part.item.rfind("head:", 0) == 0) {
        continue;
      }
      meshes.insert(meshes.end(), part.meshes.begin(), part.meshes.end());
    }
    for (const auto& part : parts) {
      if ((part.variation.slot == "hlm" || part.variation.slot == "hlh") && !part.meshes.empty()) {
        wears_helmet = true;
        break;
      }
    }
  }
  if (!morph.meshes.empty()) {
    std::vector<std::string> morph_entries;
    for (const auto& mesh : morph.meshes) {
      if (wears_helmet && mesh.find("_har_") != std::string::npos) {
        continue;
      }
      morph_entries.push_back(mesh + ".mmh");
    }
    const auto is_generic_head = [](const std::string& mesh) {
      return mesh.find("_uhm_") != std::string::npos || mesh.find("_uem_") != std::string::npos ||
             mesh.find("_ulm_") != std::string::npos;
    };
    meshes.erase(std::remove_if(meshes.begin(), meshes.end(), is_generic_head), meshes.end());
    for (const auto& morph_entry : morph_entries) {
      if (std::find(meshes.begin(), meshes.end(), morph_entry) == meshes.end()) {
        meshes.push_back(morph_entry);
      }
    }
  }
  {
    // Same variant de-duplication as the placed actors: keep the first ``_0`` of
    // each base mesh so LOD variants are not drawn on top of each other.
    std::vector<std::string> unique;
    std::set<std::string> seen;
    for (const auto& mesh : meshes) {
      std::string base = mesh;
      const auto dot = base.rfind(".mmh");
      if (dot != std::string::npos) {
        base.resize(dot);
      }
      const auto underscore = base.rfind('_');
      if (underscore != std::string::npos) {
        const auto suffix = base.substr(underscore + 1);
        if (!suffix.empty() &&
            std::all_of(suffix.begin(), suffix.end(),
                        [](unsigned char character) { return std::isdigit(character) != 0; })) {
          base.resize(underscore);
        }
      }
      if (!seen.insert(base).second) {
        continue;
      }
      unique.push_back(mesh);
    }
    meshes = std::move(unique);
  }
  body.geometry.begin_actor();
  bool any = false;
  std::unordered_map<std::string, dao::world::RenderModel> morph_target_cache;
  for (const auto& mesh_name : meshes) {
    const auto hierarchy_resolution = manager.resolve(mesh_name);
    if (hierarchy_resolution.missing()) {
      continue;
    }
    const auto hierarchy_bytes = manager.read_resolution(hierarchy_resolution);
    dao::world::ModelHierarchy hierarchy;
    try {
      hierarchy = dao::world::parse_mmh(hierarchy_bytes, mesh_name);
    } catch (const std::exception&) {
      continue;
    }
    const std::string mesh_entry = hierarchy.mesh_name.find('.') == std::string::npos
                                       ? hierarchy.mesh_name + ".msh"
                                       : hierarchy.mesh_name;
    const auto mesh_resolution = manager.resolve(mesh_entry);
    if (mesh_resolution.missing()) {
      continue;
    }
    dao::world::Mesh mesh;
    try {
      mesh = dao::world::parse_msh(manager.read_resolution(mesh_resolution), hierarchy.mesh_name);
    } catch (const std::exception&) {
      continue;
    }
    auto model = dao::world::build_render_model(mesh, hierarchy);
    apply_head_morph_targets(manager, morph, model, morph_target_cache);
    const auto skin = dao::world::read_skin_data(mesh);
    // All humanoid body parts share one 104-bone skeleton; keep it for the
    // animation palette and fall back to bind pose if a part disagrees.
    if (body.has_skeleton || !any) {
      try {
        const auto part_skeleton = dao::world::parse_skeleton(hierarchy_bytes, mesh_name);
        if (!body.has_skeleton) {
          body.skeleton = part_skeleton;
          body.has_skeleton = !part_skeleton.nodes.empty();
        } else if (part_skeleton.nodes.size() != body.skeleton.nodes.size()) {
          body.has_skeleton = false;
        } else {
          for (std::size_t node = 0; node < part_skeleton.nodes.size(); ++node) {
            if (part_skeleton.nodes[node].name != body.skeleton.nodes[node].name) {
              body.has_skeleton = false;
              break;
            }
          }
        }
      } catch (const std::exception&) {
        body.has_skeleton = false;
      }
    }
    body.geometry.append(model, Mat4{}, &skin, &hierarchy);
    any = true;
  }
  if (!any || body.geometry.batches.empty()) {
    error = "player template " + entry + " has no renderable meshes";
    return false;
  }
  float hair_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  float skin_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  float eye_colour[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  const bool hair_ok = read_tint(manager, morph.hair_tint, 14000, hair_colour);
  const bool skin_ok = read_tint(manager, morph.skin_tint, 14006, skin_colour);
  const bool eye_ok = read_tint(manager, morph.eye_tint, 14000, eye_colour);
  const FaceShadeInputs shade = face_shade_from_morph(morph);
  body.live.reserve(body.geometry.batches.size());
  body.items.reserve(body.geometry.batches.size());
  body.material_names.reserve(body.geometry.batches.size());
  for (auto& entry_batch : body.geometry.batches) {
    const std::string& name = entry_batch.first;
    auto& batch = entry_batch.second;
    const std::string material_name = batch.material.empty() ? name : batch.material;
    static_cast<void>(
        load_diffuse(manager, material_name, batch.texture, batch.alpha_test, batch.tint_class,
                     batch.tint_mask));
    const bool face_material = is_face_material_name(batch.tint_class, material_name);
    const bool bake_face_palette =
        face_material && shade.has_tint_mask_colours && batch.tint_mask.width > 0;
    const bool facial_hair = face_material && face_hair_active(shade);
    const float* source = nullptr;
    if (batch.tint_class == 1 && hair_ok) {
      source = hair_colour;
      batch.tint_luminance = true;
    } else if (batch.tint_class == 2 && skin_ok && !bake_face_palette) {
      auto lowered_name = material_name;
      std::transform(lowered_name.begin(), lowered_name.end(), lowered_name.begin(),
                     [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
      if (batch.tint_mask.width > 0 || lowered_name.find("_nud") != std::string::npos ||
          lowered_name.find("_hed") != std::string::npos ||
          lowered_name.find("_hnd") != std::string::npos) {
        source = skin_colour;
      }
    } else if (batch.tint_class == 3 && eye_ok) {
      source = eye_colour;
    }
    if (source != nullptr) {
      std::copy(source, source + 4, batch.tint);
    } else if (bake_face_palette) {
      for (float& component : batch.tint) {
        component = 1.0F;
      }
    }
    dao::render::Texture face_override;
    bool has_face_override = false;
    bool palette_applied = false;
    if (face_material && (!shade.diffuse.empty() || bake_face_palette || facial_hair)) {
      has_face_override = bake_morph_face_texture(
          manager, batch.texture, batch.tint_mask.width > 0 ? &batch.tint_mask : nullptr, shade,
          face_override, palette_applied);
    }
    if (face_material) {
      if (std::getenv("DAO_MORPH_DEBUG") != nullptr) {
        std::fprintf(stderr,
                     "player face %s palette=%d hair=%d diffuse=%s age=%s w=%g\n",
                     material_name.c_str(), bake_face_palette ? 1 : 0, facial_hair ? 1 : 0,
                     shade.diffuse.c_str(), shade.age_diffuse.c_str(), shade.age_weight);
      }
      apply_morph_face_normal_map(manager, material_name, shade, batch);
    }
    dao::render::DrawItem item;
    if (has_face_override) {
      auto owned = std::make_unique<dao::render::Texture>(std::move(face_override));
      item.texture = owned.get();
      body.morph_textures.push_back(std::move(owned));
    } else {
      item.texture = batch.texture.width > 0 ? &batch.texture : nullptr;
    }
    item.tint_mask =
        (!bake_face_palette && batch.tint_mask.width > 0) ? &batch.tint_mask : nullptr;
    item.lit = std::getenv("DAO_UNLIT") == nullptr && !batch.unlit;
    item.alpha_test = batch.alpha_test;
    body.material_names.push_back(material_name);
    item.debug_name = body.material_names.back().c_str();
    std::copy(std::begin(batch.tint), std::end(batch.tint), item.tint);
    item.tint_luminance = batch.tint_luminance;
    item.colour = batch.colour;
    body.items.push_back(item);
    dao::render::MeshData live_mesh;
    live_mesh.indices = batch.indices;
    live_mesh.vertices = batch.vertices;
    body.live.push_back(std::move(live_mesh));
  }
  body.active = true;
  body.template_resref = std::move(entry);
  return true;
}

bool load_player_idle_clip(const ResourceManager& manager, PlayerBody& body) {
  if (body.idle_clip.has_value()) {
    return true;
  }
  const auto resolution = manager.resolve("mh_m.p.ani");
  if (resolution.missing()) {
    return false;
  }
  try {
    body.idle_clip = dao::world::parse_ani(
        dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                         resolution.winner->name),
        "mh_m.p.ani");
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

bool load_portrait_expression_clip(const ResourceManager& manager, bool female,
                                   dao::world::Animation& out) {
  const char* name = female ? "default.hf_exp.ani" : "default.hm_exp.ani";
  const auto resolution = manager.resolve(name);
  if (resolution.missing()) {
    return false;
  }
  try {
    out = dao::world::parse_ani(
        dao::content::read_entry_payload(manager.root() / resolution.winner->container,
                                         resolution.winner->name),
        name);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

std::vector<dao::render::Mat4> clip_skin_palette(const dao::world::Skeleton& skeleton,
                                                 const dao::world::Animation& animation,
                                                 double time) {
  std::vector<dao::render::Mat4> palette;
  if (skeleton.nodes.empty()) {
    return palette;
  }
  const auto nodes = dao::world::bind_channel_nodes(animation, skeleton);
  std::vector<dao::physics::Pose> local;
  std::vector<dao::physics::Pose> world;
  std::vector<dao::physics::Pose> skin;
  dao::world::sample_poses_into(animation, skeleton, time, nodes, local);
  dao::world::node_world_poses_into(skeleton, local, world);
  dao::world::skin_matrices_into(skeleton, world, skin);
  palette.resize(skin.size());
  for (std::size_t index = 0; index < skin.size(); ++index) {
    const auto& pose = skin[index];
    auto& matrix = palette[index];
    matrix = dao::render::Mat4{};
    matrix.m[0] = static_cast<float>(pose[0]);
    matrix.m[4] = static_cast<float>(pose[1]);
    matrix.m[8] = static_cast<float>(pose[2]);
    matrix.m[12] = static_cast<float>(pose[9]);
    matrix.m[1] = static_cast<float>(pose[3]);
    matrix.m[5] = static_cast<float>(pose[4]);
    matrix.m[9] = static_cast<float>(pose[5]);
    matrix.m[13] = static_cast<float>(pose[10]);
    matrix.m[2] = static_cast<float>(pose[6]);
    matrix.m[6] = static_cast<float>(pose[7]);
    matrix.m[10] = static_cast<float>(pose[8]);
    matrix.m[14] = static_cast<float>(pose[11]);
    matrix.m[3] = 0.0F;
    matrix.m[7] = 0.0F;
    matrix.m[11] = 0.0F;
    matrix.m[15] = 1.0F;
  }
  return palette;
}

}  // namespace dao::viewer
