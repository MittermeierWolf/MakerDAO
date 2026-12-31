#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "dao/ui/inventory_menu.hpp"
#include "dao/ui/journal_menu.hpp"
#include "dao/ui/options_menu.hpp"
#include "dao/ui/save_menu.hpp"

namespace dao::ui {

/// Screens of the in-game pause flow.  ``None`` is normal gameplay.
enum class GameMenuScreen {
  None,
  Pause,
  SaveSelect,
  SaveName,
  Saving,
  ExitConfirm,
  LoadSelect,
  Journal,
  Inventory,
  Options,
  ScriptPopup,
};

struct GameMenuState {
  GameMenuScreen screen = GameMenuScreen::None;
  /// -1 = no FocusManager focus (PC MainMenu sets no default focus; the first
  /// arrow picks the topmost item regardless of direction, GeometricContainer).
  /// 0 Resume, 1 Save, 2 Load, 3 Options, 4 Online Features/Profile, 5 Exit.
  int pause_focus = -1;
  /// Mouse RollOver_mc index (0..5) or -1 when the pointer is off the buttons.
  /// Separate from FocusManager's keyboard focus, matching MainMenu.as:
  /// mouse rollover plays the button's RollOver animation without changing
  /// the focused item, and leaves the button when the pointer moves off.
  int pause_hover = -1;
  /// Per-button RollOver_mc playhead (0 = frame0/rest, 1 = frame9/bright).
  /// 10 frames at mainmenu.gfx's 60 fps -> ~0.15 s forward/backward.
  std::array<double, 6> pause_rollover{0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
  /// Button currently held down (Down_mc frame1 gold outline), -1 = none.
  int pause_pressed = -1;
  int modal_focus = 0;   ///< SaveName: 0 Save / 1 Cancel; ExitConfirm: 0 Exit / 1 Cancel
  /// Mouse hover for modal popup buttons (-1 none) plus its 0..1 highlight fade.
  int modal_hover = -1;
  std::array<double, 2> modal_rollover{0.0, 0.0};
  bool overwrite_prompt = false;  ///< SaveName opened on an existing row (LOC_OVERWRITE_SAVE)
  std::string name_input;
  /// Script-driven PopupLayer dialog (ShowPopup 323). ``popup_row_id`` is the
  /// popups.gda row; ``popup_button_count`` is 1..4, the first two labels are
  /// rendered. ``popup_owner_tag`` lets the host apply the result to the object.
  std::int32_t popup_row_id = 0;
  std::string popup_owner_tag;
  std::string popup_message;
  std::string popup_left_label;
  std::string popup_right_label;
  int popup_button_count = 0;
  bool popup_with_input = false;
  std::string popup_input;
  double time_seconds = 0.0;  ///< for the blinking caret
  OptionsMenuState options;

  [[nodiscard]] bool active() const { return screen != GameMenuScreen::None; }
  void clear_modal_hover() {
    modal_hover = -1;
    modal_rollover.fill(0.0);
  }
  void open_pause() {
    screen = GameMenuScreen::Pause;
    pause_focus = -1;
    pause_hover = -1;
    pause_pressed = -1;
    pause_rollover.fill(0.0);
    clear_modal_hover();
  }
  void open_journal() {
    screen = GameMenuScreen::Journal;
    pause_focus = -1;
    pause_hover = -1;
    pause_pressed = -1;
    pause_rollover.fill(0.0);
    clear_modal_hover();
  }
  void open_inventory() {
    screen = GameMenuScreen::Inventory;
    pause_focus = -1;
    pause_hover = -1;
    pause_pressed = -1;
    pause_rollover.fill(0.0);
    clear_modal_hover();
  }
  void open_options(const OptionsSettings& current) {
    options.open(current);
    screen = GameMenuScreen::Options;
    pause_focus = -1;
    pause_hover = -1;
    pause_pressed = -1;
    pause_rollover.fill(0.0);
    clear_modal_hover();
  }
  void resume() {
    screen = GameMenuScreen::None;
    pause_focus = -1;
    pause_hover = -1;
    pause_pressed = -1;
    pause_rollover.fill(0.0);
    clear_modal_hover();
    modal_focus = 0;
    popup_row_id = 0;
    popup_owner_tag.clear();
    popup_message.clear();
    popup_left_label.clear();
    popup_right_label.clear();
    popup_button_count = 0;
    popup_with_input = false;
    popup_input.clear();
  }
};

/// One baked in-game interface layer (mainmenu.gfx pause chrome).
struct GameMenuImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  [[nodiscard]] bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

struct GameMenuArt {
  GameMenuImage pause_chrome;
  GameMenuImage pause_button_normal;  // mainmenu.gfx char30 shape29 MainMenu_I1C (294x57)
  GameMenuImage pause_button_focus;   // mainmenu.gfx char34 Down_mc frame1 MainMenu_I20 (294x57)
  GameMenuImage popup_background;  // popuplayer.gfx DiagPop_2_m background (518x112)
  GameMenuImage popup_divider;     // popuplayer.gfx FootDivider shape 110 (344x25)
  GameMenuImage popup_button;      // popuplayer.gfx popup button shape 84 (253x46)
  void load(const std::filesystem::path& directory);
};

/// Draws the pause menu, save-name prompt, saving banner and exit confirmation
/// as a straight-alpha 1920x1080 overlay (transparent outside the interface)
/// that the viewer composites over the paused live scene through the backend.
class GameMenuRenderer {
 public:
  explicit GameMenuRenderer(const std::filesystem::path& art_directory);
  ~GameMenuRenderer();
  GameMenuRenderer(GameMenuRenderer&&) noexcept;
  GameMenuRenderer& operator=(GameMenuRenderer&&) noexcept;
  GameMenuRenderer(const GameMenuRenderer&) = delete;
  GameMenuRenderer& operator=(const GameMenuRenderer&) = delete;

  [[nodiscard]] bool ready() const;

  /// Draws ``state.screen`` into ``canvas`` (straight RGBA, 1920x1080-sized
  /// coordinate system scaled to ``width``/``height``).  ``save_state`` and
  /// ``save_renderer`` draw the embedded Save/Load select screens.
  void render(std::vector<std::uint8_t>& canvas, int width, int height,
              const GameMenuState& state, const SaveMenuState& save_state,
              const SaveMenuRenderer& save_renderer, const JournalMenuState& journal_state,
              const JournalMenuRenderer& journal_renderer,
              const InventoryMenuState& inventory_state,
              const InventoryMenuRenderer& inventory_renderer,
              const std::function<std::string(std::uint32_t, std::string_view)>& localize,
              bool include_save_hover = true) const;

  /// Pause-button art for GPU layered presentation (normal/focus plaque and
  /// the transparent label layer).  ``render_pause_labels`` renders only the
  /// six gold labels into a stage-sized straight-alpha buffer using the same
  /// scale/layout as the CPU pause renderer; the host draws the plaques and
  /// labels as GPU quads so hover RollOver never recomposites the full UI.
  [[nodiscard]] const GameMenuImage* pause_button_normal_image() const;
  [[nodiscard]] const GameMenuImage* pause_button_focus_image() const;
  void render_pause_labels(
      std::vector<std::uint8_t>& rgba, int stage_width, int stage_height,
      const GameMenuState& state,
      const std::function<std::string(std::uint32_t, std::string_view)>& localize) const;

  /// Stage-coordinate rectangle of a popup button (0 left, 1 right) for the
  /// GPU hover-outline layer; zero width when unavailable.
  struct StageRect {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
  };
  /// Pause button plaque rectangle (stage coordinates) and RollOver_mc frame
  /// alpha pair (base plaque alpha, brightened duplicate alpha).
  [[nodiscard]] StageRect pause_button_rect(int button) const;
  [[nodiscard]] std::array<double, 2> pause_roll_alphas(int frame) const;
  [[nodiscard]] StageRect popup_button_rect(
      const GameMenuState& state,
      const std::function<std::string(std::uint32_t, std::string_view)>& localize,
      int button) const;

  /// PopupLayer.DiagPop_2_m button hit-test in stage coordinates: 0 = left
  /// button, 1 = right button (depth 13, wins the 16 px overlap), -1 = none.
  [[nodiscard]] int popup_button_at(
      const GameMenuState& state,
      const std::function<std::string(std::uint32_t, std::string_view)>& localize,
      double sx, double sy) const;
  /// Shared Options renderer owned with this menu renderer.
  [[nodiscard]] const OptionsMenuRenderer& options_renderer() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
