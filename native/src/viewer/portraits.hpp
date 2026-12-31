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

/// One model-space mesh group rendered into the inventory paper-doll: the
/// character body itself, plus optional rigid pieces attached to a skeleton
/// socket (the sheathed weapon riding ``Prop01``/``Prop02``).
struct PaperdollPart {
  const std::vector<dao::render::MeshData>* meshes = nullptr;
  const std::vector<dao::render::DrawItem>* items = nullptr;
  /// Skinning palette of this part; empty/null draws the part rigid.
  const std::vector<dao::render::Mat4>* palette = nullptr;
  /// Model-space placement applied before the camera view (identity for the
  /// body; the owning skeleton's socket node matrix for attached weapons).
  dao::render::Mat4 model{};
};

/// Renders the whole live character (and attached parts) into a straight-alpha
/// RGBA picture for the inventory paper-doll panel (front three-quarter view,
/// current animation pose via each part's palette when non-empty).  Model
/// space is Z-up.  The camera frames the combined posed bounds so the sheathed
/// weapon hilt stays in frame above the shoulder.
[[nodiscard]] bool render_paperdoll(const std::vector<PaperdollPart>& parts, int width,
                                    int height, std::vector<std::uint8_t>& out_rgba);

}  // namespace dao::viewer
