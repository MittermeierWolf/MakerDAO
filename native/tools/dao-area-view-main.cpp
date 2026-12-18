#include "dao/runtime/area_view.hpp"

#include <SDL2/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct WindowRequest {
  bool window = false;
  bool vulkan = false;
  int width = 1024;
  int height = 768;
};

WindowRequest inspect_arguments(int argc, char** argv) {
  WindowRequest request;
  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--width" && index + 1 < argc) {
      request.width = std::stoi(argv[++index]);
    } else if (argument == "--height" && index + 1 < argc) {
      request.height = std::stoi(argv[++index]);
    } else if (argument == "--present") {
      request.window = true;
      request.vulkan = true;
    } else if (argument == "--interactive" || argument == "--walk" || argument == "--fly") {
      request.window = true;
    }
  }
  return request;
}

void close_window(SDL_Window*& window, bool& sdl_started) {
  if (window != nullptr) {
    SDL_DestroyWindow(window);
    window = nullptr;
  }
  if (sdl_started) {
    SDL_Quit();
    sdl_started = false;
  }
}

}  // namespace

int main(int argc, char** argv) {
  SDL_Window* window = nullptr;
  bool sdl_started = false;
  try {
    const WindowRequest window_request = inspect_arguments(argc, argv);
    if (window_request.window) {
      if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "dao-area-view: SDL_Init failed: " << SDL_GetError() << '\n';
        return 1;
      }
      sdl_started = true;
      Uint32 flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
      const char* driver = SDL_GetCurrentVideoDriver();
      if (window_request.vulkan && (driver == nullptr || std::strcmp(driver, "dummy") != 0)) {
        flags |= SDL_WINDOW_VULKAN;
      }
      window = SDL_CreateWindow("Dragon Age area walk", SDL_WINDOWPOS_CENTERED,
                                SDL_WINDOWPOS_CENTERED, window_request.width,
                                window_request.height, flags);
      if (window == nullptr) {
        std::cerr << "dao-area-view: SDL window failed: " << SDL_GetError() << '\n';
        close_window(window, sdl_started);
        return 1;
      }
    }

    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index) {
      args.emplace_back(argv[index]);
    }
    try {
      for (;;) {
        std::vector<char*> pointers;
        pointers.reserve(args.size());
        for (auto& argument : args) {
          pointers.push_back(argument.data());
        }
        dao::runtime::AreaTransitionOutcome transition;
        auto task = dao::runtime::run_area_view(static_cast<int>(pointers.size()),
                                                pointers.data(), window, nullptr, &transition);
        while (!task.done()) {
          task.resume();
        }
        const int status = task.result();
        if (status != 0 || !transition.requested || transition.area.empty()) {
          close_window(window, sdl_started);
          return status;
        }
        std::printf("loading destination area %s", transition.area.c_str());
        if (!transition.waypoint.empty()) {
          std::printf(" at waypoint %s", transition.waypoint.c_str());
        }
        std::printf("\n");
        std::fflush(stdout);
        std::vector<std::string> next;
        if (args.size() >= 2) {
          next.push_back(args[0]);
          next.push_back(args[1]);
        }
        for (std::size_t index = 2; index < args.size(); ++index) {
          if ((args[index] == "--area" || args[index] == "--waypoint" ||
               args[index] == "--use") &&
              index + 1 < args.size()) {
            ++index;
            continue;
          }
          next.push_back(args[index]);
        }
        next.push_back("--area");
        next.push_back(transition.area);
        if (!transition.waypoint.empty()) {
          next.push_back("--waypoint");
          next.push_back(transition.waypoint);
        }
        args = std::move(next);
      }
    } catch (...) {
      close_window(window, sdl_started);
      throw;
    }
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: " << error.what() << '\n';
    return 1;
  }
}
