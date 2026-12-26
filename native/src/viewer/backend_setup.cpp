#include "viewer/backend_setup.hpp"

#include "dao/render/vulkan.hpp"

namespace dao::viewer {

BackendSetupResult setup_render_backend(BackendSetupState& state) {
  const bool use_vulkan = state.use_vulkan;
  const bool present_to_window = state.present_to_window;
  auto& gpu_backend = state.gpu_backend;
#ifdef DAO_HAVE_SDL
  SDL_Window* const shared_window = state.shared_window;
  auto& present_window = state.present_window;
  auto& window_target = state.window_target;
  const int width = state.width;
  const int height = state.height;
  if (use_vulkan && present_to_window) {
    // A Vulkan window must exist before the backend creates its instance, so
    // the caller supplies the surface (and the instance extensions SDL needs).
    if (shared_window != nullptr) {
      present_window = shared_window;
    } else {
      if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "dao-area-view: SDL_Init failed: " << SDL_GetError() << '\n';
        return {false, 1};
      }
      present_window =
          SDL_CreateWindow("Dragon Age area walk", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_SHOWN);
      if (present_window == nullptr) {
        std::cerr << "dao-area-view: Vulkan window failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return {false, 1};
      }
    }
    unsigned int extension_count = 0;
    SDL_Vulkan_GetInstanceExtensions(present_window, &extension_count, nullptr);
    std::vector<const char*> extensions(extension_count);
    SDL_Vulkan_GetInstanceExtensions(present_window, &extension_count, extensions.data());
    window_target.instance_extensions = extensions;
    window_target.create_surface = [present_window](VkInstance instance) {
      VkSurfaceKHR surface = VK_NULL_HANDLE;
      if (!SDL_Vulkan_CreateSurface(present_window, instance, &surface)) {
        return static_cast<VkSurfaceKHR>(VK_NULL_HANDLE);
      }
      return surface;
    };
  }
#else
  (void)use_vulkan;
  (void)present_to_window;
#endif
  if (use_vulkan) {
    gpu_backend = dao::render::create_vulkan_backend(
#ifdef DAO_HAVE_SDL
        present_window != nullptr ? &window_target : nullptr
#else
        nullptr
#endif
    );
    if (!gpu_backend) {
      if (use_vulkan && present_to_window) {
        std::cerr << "dao-area-view: Vulkan backend unavailable for presentation\n";
        return {false, 1};
      }
      std::cerr << "dao-area-view: Vulkan backend unavailable, using software\n";
    } else if (!state.has_batches) {
      std::cout << "backend " << gpu_backend->name() << '\n';
    }
  }
  return {true, 0};
}

}  // namespace dao::viewer
