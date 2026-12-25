#pragma once
// material viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
/// Resolve a ``.dds`` resource by name (including assets inside ``*.gpu.rim``)
/// and decode its top mip level into RGBA8.
[[nodiscard]] bool load_dds_resource(const ResourceManager& manager, std::string_view name,
                                     dao::render::Texture& texture);

/// Additive sprite materials (``Addv``, ``ContactSheetAddv``) and the
/// alpha-blended volumetric fog cards (``VolTexBlend``) are the two effect
/// shader families this sprite renderer implements. Other semantics
/// (``Particle`` distortion grids etc.) are skipped rather than mis-blended.
[[nodiscard]] std::optional<dao::render::Blend> fx_material_blend(
    const ResourceManager& manager, std::string_view material_name);

/// Resolve ``.mao`` by name and decode its diffuse ``.dds`` once.
[[nodiscard]] bool load_diffuse(const ResourceManager& manager, std::string_view material_name,
                                dao::render::Texture& texture, bool& alpha_test,
                                int& alpha_class, dao::render::Texture& mask);

/// Resolve one ``<Texture Name=... ResName=...>`` binding of a ``.mao``.
[[nodiscard]] std::string material_texture_name(const ResourceManager& manager,
                                                std::string_view material_name,
                                                std::string_view binding_name);

}  // namespace dao::viewer
