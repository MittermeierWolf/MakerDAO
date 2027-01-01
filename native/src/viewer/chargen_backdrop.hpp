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

  [[nodiscard]] bool ready() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::viewer
