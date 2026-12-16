#pragma once

#include <SDL2/SDL.h>

namespace dao::input {

// Physical key -> logical key, independent of the compositor's keymap.
//
// SDL on Wayland can deliver ``keysym`` 0 for character keys while arrows, Tab and
// modifiers still resolve — the compositor's keymap is not usable, so both the raw
// keysym and SDL's keymap lookup come back empty. The keys this runtime uses are
// physical positions anyway (WASD is a shape on the keyboard, not a letter), so map
// the scancodes directly and only fall back to SDL when the key is not in the table.
inline SDL_Keycode effective_key(const SDL_KeyboardEvent& key) {
  switch (key.keysym.scancode) {
    case SDL_SCANCODE_ESCAPE: return SDLK_ESCAPE;
    case SDL_SCANCODE_RETURN: return SDLK_RETURN;
    case SDL_SCANCODE_KP_ENTER: return SDLK_KP_ENTER;
    case SDL_SCANCODE_KP_DIVIDE: return SDLK_KP_DIVIDE;
    case SDL_SCANCODE_SLASH: return SDLK_SLASH;
    case SDL_SCANCODE_SPACE: return SDLK_SPACE;
    case SDL_SCANCODE_TAB: return SDLK_TAB;
    case SDL_SCANCODE_BACKSPACE: return SDLK_BACKSPACE;
    case SDL_SCANCODE_UP: return SDLK_UP;
    case SDL_SCANCODE_DOWN: return SDLK_DOWN;
    case SDL_SCANCODE_LEFT: return SDLK_LEFT;
    case SDL_SCANCODE_RIGHT: return SDLK_RIGHT;
    case SDL_SCANCODE_LSHIFT: return SDLK_LSHIFT;
    case SDL_SCANCODE_RSHIFT: return SDLK_RSHIFT;
    case SDL_SCANCODE_A: return SDLK_a;
    case SDL_SCANCODE_B: return SDLK_b;
    case SDL_SCANCODE_C: return SDLK_c;
    case SDL_SCANCODE_D: return SDLK_d;
    case SDL_SCANCODE_E: return SDLK_e;
    case SDL_SCANCODE_F: return SDLK_f;
    case SDL_SCANCODE_G: return SDLK_g;
    case SDL_SCANCODE_H: return SDLK_h;
    case SDL_SCANCODE_I: return SDLK_i;
    case SDL_SCANCODE_J: return SDLK_j;
    case SDL_SCANCODE_K: return SDLK_k;
    case SDL_SCANCODE_L: return SDLK_l;
    case SDL_SCANCODE_M: return SDLK_m;
    case SDL_SCANCODE_N: return SDLK_n;
    case SDL_SCANCODE_O: return SDLK_o;
    case SDL_SCANCODE_P: return SDLK_p;
    case SDL_SCANCODE_Q: return SDLK_q;
    case SDL_SCANCODE_R: return SDLK_r;
    case SDL_SCANCODE_S: return SDLK_s;
    case SDL_SCANCODE_T: return SDLK_t;
    case SDL_SCANCODE_U: return SDLK_u;
    case SDL_SCANCODE_V: return SDLK_v;
    case SDL_SCANCODE_W: return SDLK_w;
    case SDL_SCANCODE_X: return SDLK_x;
    case SDL_SCANCODE_Y: return SDLK_y;
    case SDL_SCANCODE_Z: return SDLK_z;
    case SDL_SCANCODE_1: return SDLK_1;
    case SDL_SCANCODE_2: return SDLK_2;
    case SDL_SCANCODE_3: return SDLK_3;
    case SDL_SCANCODE_4: return SDLK_4;
    case SDL_SCANCODE_5: return SDLK_5;
    case SDL_SCANCODE_6: return SDLK_6;
    case SDL_SCANCODE_7: return SDLK_7;
    case SDL_SCANCODE_8: return SDLK_8;
    case SDL_SCANCODE_9: return SDLK_9;
    case SDL_SCANCODE_0: return SDLK_0;
    default: break;
  }
  if (key.keysym.sym != SDLK_UNKNOWN) {
    return key.keysym.sym;
  }
  return SDL_GetKeyFromScancode(key.keysym.scancode);
}

}  // namespace dao::input
