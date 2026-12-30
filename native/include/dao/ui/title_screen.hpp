#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dao/render/render.hpp"
#include "dao/ui/display_quad.hpp"

namespace dao::ui {

/// Kept as the title screen's historical name for a display-layer quad.
using TitleQuad = DisplayQuad;

struct TitleRow {
  std::string clip;
  std::string text;
  float x = 0.0F;
  float y = 0.0F;
  float width = 0.0F;
  float height = 0.0F;
};

/// Animated reproduction of the original ``startmenu2.gfx`` title screen.
/// The native runtime has no Scaleform interpreter; `bake_title.py` renders
/// the movie's own layer textures and timelines while this class rebuilds the
/// per-frame layer list (cloud drift, parallax, fog, embers, blood drop, logo
/// sweep, hover roll-over, button cascade and intro fades).
class TitleScreen {
 public:
  TitleScreen();
  ~TitleScreen();
  TitleScreen(const TitleScreen&) = delete;
  TitleScreen& operator=(const TitleScreen&) = delete;

  /// Loads `title.meta`, raw textures and timeline curves from the baked pack.
  bool load(const std::filesystem::path& asset_dir);
  [[nodiscard]] bool loaded() const;

  /// Resume/Continue availability (saves present in the documents folder).
  void set_saved_games(bool has_saves);
  [[nodiscard]] bool has_saved_games() const;

  /// Restart the menu-intro animation (button cascade, logo slide, black fade).
  void reset_intro();
  /// Jump to the settled title screen (headless/static shots and tests).
  void settle_intro();

  /// Highlighted row (-1 = none). Mouse or keyboard navigation both use this.
  void set_active_row(int row);
  [[nodiscard]] int active_row() const;
  [[nodiscard]] float row_hover_seconds(int row) const;

  /// Logical output size in pixels. Maps a point to a row index, or -1.
  [[nodiscard]] int row_at(float logical_x, float logical_y, int width, int height) const;
  [[nodiscard]] const std::vector<TitleRow>& rows() const;
  [[nodiscard]] int row_index(std::string_view clip) const;
  [[nodiscard]] bool row_enabled(int row) const;
  [[nodiscard]] bool row_visible(int row) const;

  /// Advance animations by `dt` seconds and rebuild the layer list for the
  /// logical output size `width x height`. The returned reference stays valid
  /// until the next call.
  const std::vector<TitleQuad>& build_frame(double dt, int width, int height);

  /// Compose the current layer list on the CPU (software fallback and shots).
  void compose_cpu(std::vector<std::uint8_t>& rgba, int width, int height) const;

  /// Total seconds since the title screen started (used by input handling for
  /// the hover roll-over/sparkle timing).
  [[nodiscard]] double elapsed_seconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

/// CPU-composites any display-quad layer list (title or Options) into opaque RGBA.
void compose_display_quads(const std::vector<DisplayQuad>& quads,
                           std::vector<std::uint8_t>& rgba, int width, int height);

}  // namespace dao::ui
