#pragma once
// Baked studio backdrop for the character creator: renders the shipped
// ``char_stage`` environment (Layout ``oth999d``: the three stone arches and
// flagstone floor) once with the retail paperdoll light rig, producing an
// opaque RGBA plate sized to the live preview panel.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {

/// Render the ``char_stage`` room lighting/backdrop into an opaque RGBA image.
/// Reads the shipped room layout and ``el_lr_new_day2`` light rig from the
/// install; returns false when the area/room resources are unavailable.
[[nodiscard]] bool build_chargen_backdrop(const ResourceManager& manager, int width, int height,
                                          std::vector<std::uint8_t>& out_rgba);

/// Composite the straight-alpha character render (``render_paperdoll``) over
/// the opaque backdrop and paint a soft contact/cast shadow on the floor under
/// the character's feet derived from the rendered silhouette. Output becomes
/// opaque RGBA; safe to call per frame (pure pixel pass, no allocations).
void composite_chargen_preview(std::vector<std::uint8_t>& preview_rgba,
                               const std::vector<std::uint8_t>& backdrop_rgba, int width,
                               int height);

}  // namespace dao::viewer
