#pragma once
// Live character-creation stage: the shipped ``char_stage.are`` room rendered
// together with the preview character under the retail chargen camera and
// lighting rules (fixed 1.9 m subject height at the ``char_chargen`` waypoint,
// 45 deg FOV / 10 deg down pitch, room lightmap + ``_ll`` stage lights,
// ``_lc`` figure lights, ARL fog and ``fxe_*`` haze cards). The room is
// assembled once; each render call draws one coherent software frame.
#include "viewer/portraits.hpp"
#include "viewer/support.hpp"

namespace dao::viewer {

/// Internal software rasterisation height cap for the live chargen preview.
/// The preview is upscaled by the GPU/CPU compositor to the window's viewport;
/// capping keeps per-change software cost bounded (~8 ms) at 1080p and 4K while
/// holding still costs nothing (dirty-driven). 768 matches the logical stage.
inline constexpr int kChargenPreviewMaxHeight = 1080;
/// Lower cap used while the user drags to orbit the stage so each update stays
/// interactive; a full-resolution frame is rendered when the drag ends.
inline constexpr int kChargenPreviewDragMaxHeight = 640;

/// Internal preview raster size for a display viewport (aspect preserving).
/// ``max_height`` defaults to the settled cap; pass a smaller one for transient
/// interaction frames.
[[nodiscard]] std::array<int, 2> chargen_preview_internal_size(
    int display_width, int display_height,
    int max_height = kChargenPreviewMaxHeight);

class ChargenStage {
 public:
  ChargenStage();
  ~ChargenStage();
  ChargenStage(const ChargenStage&) = delete;
  ChargenStage& operator=(const ChargenStage&) = delete;

  /// Assemble the ``char_stage`` room, materials, lights and haze emitters
  /// once. Returns false when the area/room resources are unavailable.
  [[nodiscard]] bool build(const ResourceManager& manager, std::string* error = nullptr);

  /// Render the stage at ``width`` x ``height``. ``parts`` is the live
  /// character (plus attached sheathed weapons); ``head_preset`` selects the
  /// close-up camera used by the Appearance screen; ``orbit_yaw`` rotates the
  /// camera around the character (radians); ``fx_seconds`` advances the haze
  /// cards. Output is opaque RGBA in the menu's left preview rect framing.
  [[nodiscard]] bool render(const std::vector<PaperdollPart>& parts, int width, int height,
                            bool head_preset, double orbit_yaw, double fx_seconds,
                            std::vector<std::uint8_t>& out_rgba) const;

  /// GPU path: rasterise the same stage with the headless Vulkan backend
  /// (full-resolution, native to the display size). Returns false when no
  /// Vulkan device is available (caller falls back to `render`). When
  /// ``character_changed`` is true, cached GPU copies of the character meshes
  /// are invalidated first (the live body vectors may be rewritten/reused).


  /// Draw the stage directly into an already-open Vulkan/other Backend frame
  /// (no readback, no CPU rasterisation). The camera is framed for a preview
  /// viewport of ``preview_width`` x ``preview_height`` occupying the left of a
  /// ``window_width`` x ``window_height`` framebuffer; the caller then draws
  /// the 2D UI quads on top before resolving/presenting. Returns false when the
  /// stage is not ready / dimensions are invalid.
  [[nodiscard]] bool draw_to_backend(dao::render::Backend& backend,
                                     const std::vector<PaperdollPart>& parts, int window_width,
                                     int window_height, int preview_width, int preview_height,
                                     bool head_preset, double orbit_yaw, double fx_seconds,
                                     bool character_changed) const;

  [[nodiscard]] bool ready() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::viewer
