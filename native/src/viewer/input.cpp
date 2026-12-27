#include "viewer/input.hpp"

#include <algorithm>
#include <string>

namespace dao::viewer {

std::vector<SimInputEvent> parse_sim_input(std::string_view script) {
  std::vector<SimInputEvent> simulated;
  const std::string text(script);
  std::size_t position = 0;
  while (position < text.size()) {
    const auto comma = text.find(',', position);
    const std::string token =
        text.substr(position, comma == std::string::npos ? std::string::npos : comma - position);
    const auto first = token.find(':');
    const auto second = token.find(':', first + 1);
    if (first != std::string::npos && second != std::string::npos) {
      SimInputEvent entry;
      entry.frame = std::stoi(token.substr(0, first));
      std::string name = token.substr(first + 1, second - first - 1);
      entry.down = token.substr(second + 1) == "1";
      // Optional "@x/y" window coordinates, e.g. 12:lmb@960/400:1 or
      // 10:move@960/400:0 ('/' so the comma token separators stay intact).
      if (const auto at = name.find('@'); at != std::string::npos) {
        const auto slash = name.find('/', at + 1);
        if (slash != std::string::npos) {
          entry.x = std::stoi(name.substr(at + 1, slash - at - 1));
          entry.y = std::stoi(name.substr(slash + 1));
          entry.has_position = true;
          name = name.substr(0, at);
        }
      }
      if (name == "move") {
        entry.motion = true;
      } else if (name == "rmb" || name == "lmb" || name == "mmb") {
        entry.mouse = true;
        entry.button = name == "rmb" ? SDL_BUTTON_RIGHT
                                     : (name == "lmb" ? SDL_BUTTON_LEFT : SDL_BUTTON_MIDDLE);
      } else if (name.size() == 1) {
        entry.key = static_cast<SDL_Keycode>(static_cast<unsigned char>(name[0]));
      } else {
        const std::string lowered = lower_text(name);
        if (lowered == "esc" || lowered == "escape") {
          entry.key = SDLK_ESCAPE;
        } else if (lowered == "up") {
          entry.key = SDLK_UP;
        } else if (lowered == "down") {
          entry.key = SDLK_DOWN;
        } else if (lowered == "left") {
          entry.key = SDLK_LEFT;
        } else if (lowered == "right") {
          entry.key = SDLK_RIGHT;
        } else if (lowered == "enter" || lowered == "return") {
          entry.key = SDLK_RETURN;
        } else if (lowered == "space") {
          entry.key = SDLK_SPACE;
        } else if (lowered == "backspace") {
          entry.key = SDLK_BACKSPACE;
        } else if (lowered == "tab") {
          entry.key = SDLK_TAB;
        } else if (lowered == "f1") {
          entry.key = SDLK_F1;
        } else if (lowered == "f2") {
          entry.key = SDLK_F2;
        } else if (lowered == "f3") {
          entry.key = SDLK_F3;
        } else if (lowered == "f4") {
          entry.key = SDLK_F4;
        } else if (lowered == "pageup" || lowered == "pgup") {
          entry.key = SDLK_PAGEUP;
        } else if (lowered == "pagedown" || lowered == "pgdn") {
          entry.key = SDLK_PAGEDOWN;
        } else if (lowered == "delete") {
          entry.key = SDLK_DELETE;
        } else {
          entry.key = 0;
        }
      }
      simulated.push_back(entry);
    }
    if (comma == std::string::npos) {
      break;
    }
    position = comma + 1;
  }
  return simulated;
}

int pause_button_at(double sx, double sy) {
  // MainMenu Menu_mc frame 12: six 294x57 plaques at (365,216) with
  // offsets 0/50/100/150/200/300. They intentionally overlap by 7 px;
  // Scaleform HitTest_ShapesNoInvisible returns the topmost depth, and
  // Resume is depth 63, Save 59, Load 55, Options 51, Profile 47, Exit 37.
  constexpr double kRectY[6] = {216.0, 266.0, 316.0, 366.0, 416.0, 516.0};
  for (int index = 0; index < 6; ++index) {
    if (sx >= 365.0 && sx <= 659.0 && sy >= kRectY[index] && sy <= kRectY[index] + 57.0) {
      return index;
    }
  }
  return -1;
}

bool stage_from_window(int wx, int wy, int width, int height, SDL_Window* window, double& sx,
                       double& sy) {
  int window_width = width;
  int window_height = height;
  if (window != nullptr) {
    SDL_GetWindowSize(window, &window_width, &window_height);
  }
  if (window_width <= 0 || window_height <= 0) {
    return false;
  }
  const double rx = static_cast<double>(wx) * width / window_width;
  const double ry = static_cast<double>(wy) * height / window_height;
  const double scale = std::min(width / 1920.0, height / 1080.0);
  const double ox = (width - 1024.0 * scale) / 2.0;
  const double oy = (height - 768.0 * scale) / 2.0;
  sx = (rx - ox) / scale;
  sy = (ry - oy) / scale;
  return true;
}

}  // namespace dao::viewer
