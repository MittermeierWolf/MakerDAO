#pragma once

struct SDL_Window;

namespace dao::runtime {

/// Entry point of the interactive area viewer. When ``shared_window`` is non-null,
/// the viewer renders into that existing window and leaves it alive on return, so
/// the game shell can show the menu and the world in the same OS window.
int run_area_view(int argc, char** argv, SDL_Window* shared_window = nullptr);

}  // namespace dao::runtime
