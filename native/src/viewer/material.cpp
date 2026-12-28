// material viewer module implementation.
#include "viewer/material.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"

#include <sstream>

namespace dao::viewer {
/// Resolve a ``.dds`` resource by name (including assets inside ``*.gpu.rim``)
/// and decode its top mip level into RGBA8.
[[nodiscard]] bool load_dds_resource(const ResourceManager& manager, std::string_view name,
                                     dao::render::Texture& texture) {
  const auto resolution = manager.resolve(std::string(name));
  if (resolution.missing()) {
    return false;
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    return false;
  }
  const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                      candidate.name);
  const auto dds = dao::render::parse_dds(bytes, candidate.name);
  if (dds.header.width == 0 || dds.header.height == 0 || dds.header.width > 8192 ||
      dds.header.height > 8192) {
    return false;
  }
  texture.width = static_cast<std::int32_t>(dds.header.width);
  texture.height = static_cast<std::int32_t>(dds.header.height);
  texture.rgba = dao::render::decode_rgba8(dds);
  return texture.width > 0 && texture.height > 0;
}

/// Additive sprite materials (``Addv``, ``ContactSheetAddv``) and the
/// alpha-blended volumetric fog cards (``VolTexBlend``) are the two effect
/// shader families this sprite renderer implements. Other semantics
/// (``Particle`` distortion grids etc.) are skipped rather than mis-blended.
[[nodiscard]] std::optional<dao::render::Blend> fx_material_blend(
    const ResourceManager& manager, std::string_view material_name) {
  const auto resolution = manager.resolve(std::string(material_name) + ".mao");
  if (resolution.missing()) {
    return std::nullopt;
  }
  try {
    const auto& candidate = *resolution.winner;
    const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                        candidate.name);
    const auto parsed = dao::world::parse_mao(bytes, candidate.name);
    for (const auto& semantic : parsed.semantics) {
      if (semantic == "Addv" || semantic == "ContactSheetAddv") {
        return dao::render::Blend::Additive;
      }
      if (semantic == "VolTexBlend") {
        return dao::render::Blend::Alpha;
      }
    }
  } catch (const std::exception&) {
    return std::nullopt;
  }
  return std::nullopt;
}

/// Resolve ``.mao`` by name and decode its diffuse ``.dds`` once.
[[nodiscard]] bool load_diffuse(const ResourceManager& manager, std::string_view material_name,
                                dao::render::Texture& texture, bool& alpha_test,
                                int& alpha_class, dao::render::Texture& mask) {
  const auto material_resolution = manager.resolve(std::string(material_name) + ".mao");
  if (material_resolution.missing()) {
    return false;
  }
  const auto& material_candidate = *material_resolution.winner;
  if (material_candidate.version && *material_candidate.version == "V2.2") {
    return false;
  }
  const auto material_bytes = dao::content::read_entry_payload(
      manager.root() / material_candidate.container, material_candidate.name);
  const auto material = dao::world::parse_mao(material_bytes, material_candidate.name);
  const auto lower = [](std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
  };
  // Hair is named by the material resource (``pn_har_*``/``PN_HAR_ALL``), not by
  // its declaration: both hair layers declare ``Face.mat``.
  const auto material_lower = lower(std::string(material_name));
  if (material_lower.find("_har") != std::string::npos ||
      material_lower.rfind("har", 0) == 0) {
    alpha_class = 1;
  }
  for (const auto& declaration : material.materials) {
    const auto lowered = lower(declaration);
    if (alpha_class == 1) {
      continue;
    }
    if (lowered.find("alpha") != std::string::npos) {
      alpha_test = true;
    }
    if (lowered.find("hair") != std::string::npos) {
      alpha_class = 1;
    } else if ((lowered.find("face") != std::string::npos ||
                lowered.find("character") != std::string::npos) &&
               alpha_class == 0) {
      alpha_class = 2;
    } else if (lowered.find("eye") != std::string::npos && alpha_class == 0) {
      alpha_class = 3;
    }
  }
  for (const auto& semantic : material.semantics) {
    if (lower(semantic) == "eyelash") {
      alpha_test = true;
    }
  }
  // Skin regions on clothing atlases are selected by ``mml_tTintMask``.
  std::string mask_name;
  for (const auto& binding : material.textures) {
    if (binding.name == "mml_tTintMask") {
      mask_name = binding.resname;
    }
  }
  std::string diffuse_name;
  if (const auto* diffuse = material.diffuse_resname()) {
    diffuse_name = *diffuse;
  } else {
    // Hair strands and skin overlays bind their colour through the packed map.
    for (const auto& binding : material.textures) {
      if (binding.name == "mml_tPackedTexture") {
        diffuse_name = binding.resname;
        break;
      }
    }
  }
  if (diffuse_name.empty()) {
    return false;
  }
  const auto texture_resolution = manager.resolve(diffuse_name);
  if (texture_resolution.missing()) {
    return false;
  }
  const auto& texture_candidate = *texture_resolution.winner;
  if (texture_candidate.version && *texture_candidate.version == "V2.2") {
    return false;
  }
  const auto texture_bytes = dao::content::read_entry_payload(
      manager.root() / texture_candidate.container, texture_candidate.name);
  const auto dds = dao::render::parse_dds(texture_bytes, texture_candidate.name);
  // A malformed or unsupported header must not turn into a huge allocation.
  if (dds.header.width == 0 || dds.header.height == 0 || dds.header.width > 8192 ||
      dds.header.height > 8192) {
    if (std::getenv("DAO_AREA_DEBUG") != nullptr) {
      std::cerr << "  texture " << diffuse_name << " rejected " << dds.header.width << 'x'
                << dds.header.height << '\n';
    }
    return false;
  }
  texture.width = static_cast<std::int32_t>(dds.header.width);
  texture.height = static_cast<std::int32_t>(dds.header.height);
  texture.rgba = dao::render::decode_rgba8(dds);
  if (!mask_name.empty()) {
    const auto mask_resolution = manager.resolve(mask_name);
    if (!mask_resolution.missing()) {
      const auto mask_bytes = dao::content::read_entry_payload(
          manager.root() / mask_resolution.winner->container, mask_resolution.winner->name);
      const auto mask_dds = dao::render::parse_dds(mask_bytes, mask_name);
      mask.width = static_cast<std::int32_t>(mask_dds.header.width);
      mask.height = static_cast<std::int32_t>(mask_dds.header.height);
      mask.rgba = dao::render::decode_rgba8(mask_dds);
    }
  }
  return texture.width > 0 && texture.height > 0;
}

/// Resolve one ``<Texture Name=... ResName=...>`` binding of a ``.mao``.
[[nodiscard]] std::string material_texture_name(const ResourceManager& manager,
                                                std::string_view material_name,
                                                std::string_view binding_name) {
  const auto resolution = manager.resolve(std::string(material_name) + ".mao");
  if (resolution.missing() || !resolution.winner) {
    return {};
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    return {};
  }
  try {
    const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                        candidate.name);
    const auto material = dao::world::parse_mao(bytes, candidate.name);
    for (const auto& binding : material.textures) {
      if (binding.name == binding_name) {
        return binding.resname;
      }
    }
  } catch (const std::exception&) {
    return {};
  }
  return {};
}

[[nodiscard]] bool load_material_shading(const ResourceManager& manager,
                                         std::string_view material_name,
                                         dao::render::Texture& normal_map,
                                         dao::render::Texture& specular_mask, float falloff[4],
                                         float& specular_mult) {
  const auto resolution = manager.resolve(std::string(material_name) + ".mao");
  if (resolution.missing() || !resolution.winner) {
    return false;
  }
  const auto& candidate = *resolution.winner;
  if (candidate.version && *candidate.version == "V2.2") {
    return false;
  }
  try {
    const auto bytes = dao::content::read_entry_payload(manager.root() / candidate.container,
                                                        candidate.name);
    const auto material = dao::world::parse_mao(bytes, candidate.name);
    const auto load_map = [&](const char* binding, dao::render::Texture& texture) {
      const auto* resname = material.texture(binding);
      if (resname == nullptr || resname->empty()) {
        return;
      }
      dao::render::Texture loaded;
      if (load_dds_resource(manager, *resname, loaded)) {
        texture = std::move(loaded);
      }
    };
    load_map("mml_tNormalMap", normal_map);
    if (normal_map.width > 0 && normal_map.height > 0) {
      unpack_dxt5nm_normal(normal_map);
    }
    load_map("mml_tSpecularMask", specular_mask);
    for (const auto& param : material.params) {
      if (param.tag == "Vector4f" && param.name == "mml_vFalloffParams") {
        std::istringstream stream(param.value);
        float values[4] = {falloff[0], falloff[1], falloff[2], falloff[3]};
        if (stream >> values[0] >> values[1] >> values[2] >> values[3]) {
          std::copy(values, values + 4, falloff);
        }
      } else if (param.tag == "Float" && param.name == "mml_fSpecularReflectionMult") {
        try {
          specular_mult = std::stof(param.value);
        } catch (const std::exception&) {
        }
      }
    }
  } catch (const std::exception&) {
    return false;
  }
  return true;
}

}  // namespace dao::viewer
