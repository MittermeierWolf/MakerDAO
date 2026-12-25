#pragma once
// Synthetic input replay and menu coordinate helpers for the area viewer.
#include "viewer/support.hpp"
#include "viewer/common.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace dao::viewer {

struct SimInputEvent {
  int frame = 0;
  SDL_Keycode key = 0;
  bool down = false;
  bool mouse = false;
  bool motion = false;
  int x = 0;
  int y = 0;
  bool has_position = false;
  std::uint8_t button = 0;
};

/// Parses ``DAO_SIM_INPUT`` (``5:f:1,6:f:0`` or ``12:lmb@960/400:1``).
std::vector<SimInputEvent> parse_sim_input(std::string_view script);

/// Authored MainMenu plaque hit test on the 1024x768 movie stage.
int pause_button_at(double sx, double sy);

/// Maps window-client coordinates into the 1024x768 menu stage.
bool stage_from_window(int wx, int wy, int width, int height, SDL_Window* window,
                       double& sx, double& sy);

}  // namespace dao::viewer
