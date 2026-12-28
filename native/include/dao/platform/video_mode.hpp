#pragma once

#include <SDL2/SDL.h>

#include <cstdio>

#include "dao/ui/options_menu.hpp"

namespace dao::platform {

/// Applies the Video-tab fullscreen/resolution selection to an SDL window.
/// Windowed mode resizes the window to the chosen back-buffer resolution;
/// full-screen mode asks SDL for an exclusive mode of that size and falls back
/// to borderless desktop full-screen when the compositor/driver rejects the
/// mode switch.
inline bool apply_video_mode(SDL_Window* window,
                             const dao::ui::OptionsSettings& settings) {
  if (window == nullptr) {
    return false;
  }
  const auto mode = dao::ui::options_resolution_mode(settings.resolution_index);
  if (mode.width <= 0 || mode.height <= 0) {
    return false;
  }
  if (settings.fullscreen) {
    const Uint32 flags = SDL_GetWindowFlags(window);
    const bool already_fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0U;
    const bool desktop_fullscreen =
        (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
    // The compositor owns the output mode in desktop full-screen (and is the
    // fallback when exclusive mode is rejected).  Toggling the window out and
    // back in just to change our internal render size recreates the surface
    // and swapchain unnecessarily, so leave the window untouched there.
    if (already_fullscreen && desktop_fullscreen) {
      std::printf("video: desktop fullscreen stays at %dx%d render\n", mode.width, mode.height);
      return true;
    }
    if (already_fullscreen) {
      SDL_SetWindowFullscreen(window, 0);
    }
    SDL_DisplayMode display_mode{};
    if (SDL_GetWindowDisplayMode(window, &display_mode) == 0) {
      display_mode.w = mode.width;
      display_mode.h = mode.height;
      if (SDL_SetWindowDisplayMode(window, &display_mode) != 0) {
        std::printf("video: display mode %dx%d unavailable: %s\n", mode.width,
                    mode.height, SDL_GetError());
      }
    }
    if (SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN) != 0) {
      std::printf("video: exclusive fullscreen failed (%s); using desktop fullscreen\n",
                  SDL_GetError());
      SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
  } else {
    const Uint32 flags = SDL_GetWindowFlags(window);
    if ((flags & SDL_WINDOW_FULLSCREEN) != 0U) {
      SDL_SetWindowFullscreen(window, 0);
    }
    SDL_SetWindowSize(window, mode.width, mode.height);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  }
  std::printf("video: mode %dx%d fullscreen=%d\n", mode.width, mode.height,
              settings.fullscreen ? 1 : 0);
  return true;
}

/// Keeps the Options Video tab in sync with the actual window state when the
/// screen is opened (so an untouched OK does not apply stale defaults).
inline void sync_video_settings(dao::ui::OptionsSettings& settings, SDL_Window* window,
                                int width, int height) {
  if (window != nullptr) {
    settings.fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0U;
  }
  const int index = dao::ui::options_resolution_index_for_size(width, height);
  if (index >= 0) {
    settings.resolution_index = index;
  }
}

}  // namespace dao::platform
