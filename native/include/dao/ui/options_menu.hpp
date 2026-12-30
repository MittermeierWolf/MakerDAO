#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dao/render/render.hpp"

namespace dao::ui {

/// The five tab scenes of optionsmenu.gfx (Game, Controls, Audio, Video, Online).
enum class OptionsTab {
  Game = 0,
  Controls = 1,
  Audio = 2,
  Video = 3,
  Online = 4,
};

inline constexpr std::size_t kOptionsTabCount = 5;

/// Current option values, matching the CClientOptions groups/keys in
/// DragonAge.ini (GameOptions, ControlOptions, AudioOptions, VideoOptions,
/// OnlineOptions).  Defaults follow the values shown in the retail options
/// screen and the CClientOptions constructor registration.
struct OptionsSettings {
  // GameOptions
  int difficulty_level = 1;
  int plot_assist = 1;
  bool show_gore = true;
  bool show_tutorials = true;
  bool auto_pause_combat = false;
  bool auto_save = true;
  bool loot_shimmer = true;
  int subtitles_level = 2;
  bool show_party_damage_numbers = true;
  bool show_hostile_damage_numbers = true;
  bool show_special_move_floaties = true;
  // ControlOptions
  float mouse_sensitivity = 1.0F;
  float mouse_zoom_sensitivity = 2.0F;
  bool invert_x_axis = false;
  bool invert_y_axis = false;
  bool swap_mouse_buttons = false;
  // AudioOptions
  bool sfx_disabled = false;
  bool music_disabled = false;
  bool dialog_disabled = false;
  bool use_stereo_sound = false;
  float sfx_volume = 10.0F;
  float dialog_volume = 10.0F;
  float music_volume = 10.0F;
  // VideoOptions
  bool fullscreen = true;
  int resolution_index = 5;
  bool use_vsync = false;
  float gamma = 0.5F;
  int texture_quality = 1;
  int graphics_detail = 3;
  bool enable_framebuffer_effects = true;
  int antialiasing_index = 0;
  // OnlineOptions
  bool enable_online_telemetry = true;
  bool auto_download_old_entitlements = false;
  bool auto_screenshots = true;
  bool auto_screenshots_notification = true;
  bool auto_upload_screenshot = false;
  bool auto_upload_profile = true;
};

/// Keys remapped from the Controls tab (primary and optional secondary).
struct OptionsKeyBinding {
  std::string primary;
  std::string secondary;
};

[[nodiscard]] std::vector<OptionsKeyBinding> default_options_key_bindings();
[[nodiscard]] std::vector<std::string> options_resolution_choices();
struct OptionsVideoMode {
  int width = 0;
  int height = 0;
};
[[nodiscard]] OptionsVideoMode options_resolution_mode(int index);
[[nodiscard]] int options_resolution_index_for_size(int width, int height);

/// Load/save the portable `<documents>/Settings/DragonAge.ini`.  Missing files
/// leave the defaults untouched; save creates the Settings directory.
[[nodiscard]] bool load_options_settings(const std::filesystem::path& documents_root,
                                         OptionsSettings& settings);
[[nodiscard]] bool save_options_settings(const std::filesystem::path& documents_root,
                                         const OptionsSettings& settings);

/// Geometry produced by the Options menu helper hits.
struct OptionsControlHit {
  int control = -1;  ///< index in the active tab's control list
  int part = 0;      ///< 0 body, 1 decrement/arrow, 2 increment/arrow
};

struct OptionsKeyHit {
  int action = -1;   ///< action index (header rows are -1)
  int column = -1;   ///< 0 primary, 1 secondary
};

/// Interactive state for the Options screen.  Opened from the pause menu and
/// the main menu; mutated by the shared input handlers in both hosts.
struct OptionsMenuState {
  OptionsTab tab = OptionsTab::Game;
  /// Working values shown/edited until OK commits them.
  OptionsSettings settings;
  /// Snapshot at open so Cancel reverts.
  OptionsSettings initial;
  std::vector<OptionsKeyBinding> key_bindings = default_options_key_bindings();
  std::vector<OptionsKeyBinding> initial_key_bindings = default_options_key_bindings();

  int hover_tab = -1;
  int hover_button = -1;  ///< 0 OK, 1 Cancel, 2 Restore Defaults
  int hover_control = -1;
  int active_slider = -1;
  int dragged_slider = -1;
  int open_picker = -1;
  int picker_hover = -1;
  int remap_action = -1;
  int remap_column = 0;
  int hover_key_action = -1;
  int hover_key_column = -1;
  int key_scroll = 0;
  double time_seconds = 0.0;
  /// True after keyboard navigation so focus/hover outlines are drawn; mouse
  /// motion deliberately does not repaint the full-resolution overlay.
  bool keyboard_nav = false;

  [[nodiscard]] bool active_picker() const { return open_picker >= 0; }
  void open(const OptionsSettings& current);
  void reset_hover();
  void select_tab(int index);
  void close_picker();
  void toggle_control(int control);
  /// Click dispatch for a control hit (body/arrows); sliders with part 0 arm
  /// ``dragged_slider`` so the caller can feed the pointer x to
  /// ``set_slider_percent``.
  void click_control(int control, int part);
  void pick_picker(int control, int entry);
  [[nodiscard]] bool control_enabled(int control) const;
  [[nodiscard]] int picker_value(int control) const;
  void step_slider(int control, int direction);
  void set_slider_percent(int control, double percent);
  void restore_tab_defaults();
  void commit_tab_defaults();
  void cancel();
  void set_key_binding(int action, int column, std::string text);
  void reset_key_bindings();
  void scroll_keybindings(int delta);
};

/// Art loaded from ``bake_options_menu.py``: per-tab 2048x1536 straight-alpha
/// chrome bases (2x GFX render for native 4K labels) plus the dynamic widgets
/// (tick, slider thumb, picker row and key-binding list art).
struct OptionsMenuRenderer {
  explicit OptionsMenuRenderer(const std::filesystem::path& art_directory);
  ~OptionsMenuRenderer();
  OptionsMenuRenderer(OptionsMenuRenderer&&) noexcept;
  OptionsMenuRenderer& operator=(OptionsMenuRenderer&&) noexcept;
  OptionsMenuRenderer(const OptionsMenuRenderer&) = delete;
  OptionsMenuRenderer& operator=(const OptionsMenuRenderer&) = delete;

  [[nodiscard]] bool ready() const;

  /// Draws the selected tab into ``canvas`` at the same centred 1024x768
  /// 1080p-safe-area transform as the pause/save/journal screens.  When
  /// ``backdrop`` is supplied (main menu), it is stretched behind a 20% black
  /// scrim; otherwise the output is a transparent overlay for the paused scene.
  void render(
      std::vector<std::uint8_t>& canvas, int width, int height,
      const OptionsMenuState& state,
      const std::function<std::string(std::uint32_t, std::string_view)>& localize,
      const std::vector<std::uint8_t>* backdrop = nullptr, int backdrop_width = 0,
      int backdrop_height = 0, bool overlay_only = false,
      double forced_scale = 0.0) const;

  /// Draws only the dynamic Options widgets (labels, ticks, sliders, picker
  /// list, key-binding list) into a transparent straight-alpha layer of
  /// ``width`` x ``height`` pixels at output scale ``scale``. The GPU menu
  /// presenter composites this layer over cached backdrop and base-art quads,
  /// so tab switches never recomposite or upload a full 4K frame.
  void render_overlay(
      std::vector<std::uint8_t>& canvas, int width, int height,
      const OptionsMenuState& state,
      const std::function<std::string(std::uint32_t, std::string_view)>& localize,
      double scale) const;

  /// GPU storage for a tab's base artwork (2048x1536 straight-alpha chrome).
  [[nodiscard]] const render::Texture* base_texture(OptionsTab tab) const;

  /// Ensures base artwork has GPU Texture storage for one-time pre-upload.
  [[nodiscard]] std::vector<const render::Texture*> preload_textures() const;

  /// Builds the FreeType atlases for the given output size ahead of time.
  void prewarm(int width, int height) const;

  [[nodiscard]] int tab_at(double sx, double sy) const;
  /// 0 OK, 1 Cancel, 2 Restore Defaults, -1 none.
  [[nodiscard]] int action_button_at(double sx, double sy) const;
  [[nodiscard]] OptionsControlHit control_at(OptionsTab tab, double sx, double sy) const;
  /// Percent (0..1) along a slider's track for pointer stage-x ``sx``.
  [[nodiscard]] double slider_percent_at(OptionsTab tab, int control, double sx) const;
  [[nodiscard]] int picker_entry_at(const OptionsMenuState& state, double sx, double sy) const;
  [[nodiscard]] OptionsKeyHit keybind_at(const OptionsMenuState& state, double sx,
                                        double sy) const;
  [[nodiscard]] int keybind_visible_rows(const OptionsMenuState& state) const;
  [[nodiscard]] int keybind_max_scroll() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
