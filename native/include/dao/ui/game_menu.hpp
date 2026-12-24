#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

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
};

struct GameMenuState {
  GameMenuScreen screen = GameMenuScreen::None;
  int pause_focus = 0;   ///< 0 Resume, 1 Save, 2 Load, 3 Options, 4 Profile, 5 Exit
  int modal_focus = 0;   ///< SaveName: 0 Save / 1 Cancel; ExitConfirm: 0 Exit / 1 Cancel
  std::string name_input;
  double time_seconds = 0.0;  ///< for the blinking caret

  [[nodiscard]] bool active() const { return screen != GameMenuScreen::None; }
  void open_pause() {
    screen = GameMenuScreen::Pause;
    pause_focus = 0;
  }
  void resume() {
    screen = GameMenuScreen::None;
    pause_focus = 0;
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
  GameMenuImage pause_button_focus;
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
              const SaveMenuRenderer& save_renderer,
              const std::function<std::string(std::uint32_t, std::string_view)>& localize)
      const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dao::ui
