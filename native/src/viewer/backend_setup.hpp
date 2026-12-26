#pragma once
// Render backend setup for the area viewer (extracted from run_area_view):
// SDL Vulkan window/surface target creation and the optional Vulkan backend
// (with software fallback) selection.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/scene.hpp"
#include "viewer/camera.hpp"

namespace dao::render {
class Backend;
class SoftwareBackend;
}  // namespace dao::render

namespace dao::viewer {

struct BackendSetupState {
  bool use_vulkan = false;
  bool present_to_window = false;
  int width = 0;
  int height = 0;
  bool has_batches = false;
  std::unique_ptr<dao::render::Backend>& gpu_backend;
  dao::render::WindowTarget& window_target;
#ifdef DAO_HAVE_SDL
  SDL_Window* shared_window = nullptr;
  SDL_Window*& present_window;
  bool owns_sdl_window = false;
#endif
};

struct BackendSetupResult {
  bool ok = true;
  int exit_code = 0;
};

BackendSetupResult setup_render_backend(BackendSetupState& state);

}  // namespace dao::viewer
