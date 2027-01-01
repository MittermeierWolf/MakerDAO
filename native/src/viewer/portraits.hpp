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
struct HeadPortraitOptions {
  float pitch = -7.5F;        // degrees -30..30 (look up/down)
  float yaw = 23.5F;          // degrees -45..45 (turn left/right)
  float distance = 0.675F;    // 0.5..0.72
  float horizontal = 0.007F;  // -0.036..0.036
  float vertical = 0.038F;    // -0.02..0.1
  bool background_enabled = false;
  std::uint8_t background_rgb[3] = {126, 126, 126};
  /// Chargen medallion framing: render the head plus shoulders/upper torso
  /// armor instead of an isolated floating head (retail portrait is a bust).
  bool bust = false;
};

[[nodiscard]] bool render_head_portrait(
    const std::vector<dao::render::MeshData>& meshes,
    const std::vector<dao::render::DrawItem>& items, int size,
    std::vector<std::uint8_t>& out_rgba, const HeadPortraitOptions& options = {},
    const std::vector<dao::render::Mat4>* palette = nullptr);

/// Provisional 20-entry muted palette for the retail Portrait "Background"
/// slider (1..20); index 1 is the neutral grey of the baked portrait disk.
[[nodiscard]] std::array<std::uint8_t, 3> portrait_background_color(int index);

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
                                    int height, std::vector<std::uint8_t>& out_rgba,
                                    double camera_yaw = -0.6, bool bust = false,
                                    double screen_offset_x = 0.0);

}  // namespace dao::viewer
