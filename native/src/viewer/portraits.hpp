#pragma once
// Head-shot portrait snapshots for the main HUD (party portraits).
#include "viewer/support.hpp"
#include "viewer/scene.hpp"

namespace dao::viewer {

/// Renders the head parts (face, hair, eyes, lashes) of a bound actor body or
/// player body into a square straight-alpha RGBA portrait with a circular
/// alpha mask.  ``meshes`` and ``items`` are the parallel vectors owned by
/// ActorBody::live/items or PlayerBody::live/items (model space, Y up, bind
/// pose).  Returns false when no head material is present.
[[nodiscard]] bool render_head_portrait(const std::vector<dao::render::MeshData>& meshes,
                                        const std::vector<dao::render::DrawItem>& items, int size,
                                        std::vector<std::uint8_t>& out_rgba);

/// Renders the whole live character body into a straight-alpha RGBA picture
/// for the inventory paper-doll panel (front three-quarter view, current
/// animation pose via ``palette`` when non-empty).  Model space is Z-up.
[[nodiscard]] bool render_paperdoll(const std::vector<dao::render::MeshData>& meshes,
                                    const std::vector<dao::render::DrawItem>& items,
                                    const std::vector<dao::render::Mat4>* palette, int width,
                                    int height, std::vector<std::uint8_t>& out_rgba);

}  // namespace dao::viewer
