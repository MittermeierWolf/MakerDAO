// Keys must resolve even when the compositor hands SDL an unusable keymap.
//
// On Wayland, SDL can deliver a key event with keysym 0 for character keys while
// arrows and modifiers still resolve, which killed WASD while leaving the rest of the
// controls working. ``dao::input::effective_key`` maps the scancodes the runtime uses,
// so these tests pin the behaviour without needing a compositor: a synthetic event with
// sym 0 and a physical scancode must still come back as the expected key.

#include <SDL2/SDL.h>

#include "dao/input/keyboard.hpp"

#include <cstdio>

namespace {

int failures = 0;

void expect_key(SDL_Keycode expected, SDL_Scancode scancode, SDL_Keycode sym,
                const char* what) {
  SDL_KeyboardEvent event{};
  event.type = SDL_KEYDOWN;
  event.keysym.scancode = scancode;
  event.keysym.sym = sym;
  const SDL_Keycode got = dao::input::effective_key(event);
  if (got != expected) {
    std::printf("FAIL %s: expected 0x%x, got 0x%x\n", what, static_cast<unsigned>(expected),
                static_cast<unsigned>(got));
    ++failures;
  }
}

}  // namespace

int main() {
  // The Wayland case: keysym lost, scancode intact.
  expect_key(SDLK_w, SDL_SCANCODE_W, SDLK_UNKNOWN, "W with keysym 0");
  expect_key(SDLK_a, SDL_SCANCODE_A, SDLK_UNKNOWN, "A with keysym 0");
  expect_key(SDLK_s, SDL_SCANCODE_S, SDLK_UNKNOWN, "S with keysym 0");
  expect_key(SDLK_d, SDL_SCANCODE_D, SDLK_UNKNOWN, "D with keysym 0");
  expect_key(SDLK_e, SDL_SCANCODE_E, SDLK_UNKNOWN, "E with keysym 0");
  expect_key(SDLK_q, SDL_SCANCODE_Q, SDLK_UNKNOWN, "Q with keysym 0");
  expect_key(SDLK_f, SDL_SCANCODE_F, SDLK_UNKNOWN, "F with keysym 0");

  // Keys that the menu uses, same situation.
  expect_key(SDLK_RETURN, SDL_SCANCODE_RETURN, SDLK_UNKNOWN, "Enter with keysym 0");
  expect_key(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE, SDLK_UNKNOWN, "Escape with keysym 0");
  expect_key(SDLK_UP, SDL_SCANCODE_UP, SDLK_UNKNOWN, "Up with keysym 0");
  expect_key(SDLK_DOWN, SDL_SCANCODE_DOWN, SDLK_UNKNOWN, "Down with keysym 0");
  expect_key(SDLK_3, SDL_SCANCODE_3, SDLK_UNKNOWN, "3 with keysym 0");
  expect_key(SDLK_KP_DIVIDE, SDL_SCANCODE_KP_DIVIDE, SDLK_UNKNOWN,
             "Keypad / with keysym 0");

  // A working keysym still wins for keys outside the table, so nothing regresses on a
  // healthy keyboard map.
  expect_key(SDLK_F1, SDL_SCANCODE_F1, SDLK_F1, "F1 passthrough");

  // And a shifted layout still reports the physical key: DAO's movement is a shape on
  // the keyboard, not a letter, so a capital W arrives as the movement key.
  expect_key(SDLK_w, SDL_SCANCODE_W, SDLK_w, "capital W maps to W");

  if (failures == 0) {
    std::printf("input: all key mappings ok\n");
  }
  return failures == 0 ? 0 : 1;
}
