#include "viewer/ui_wiring.hpp"

namespace dao::viewer {

void ui_reset_menu_input(UiWiringState& state) {
  auto& menu_input_epoch = state.menu_input_epoch;
  auto& last_menu_mouse_x = state.last_menu_mouse_x;
  auto& last_menu_mouse_y = state.last_menu_mouse_y;
  auto& last_save_click_ticks = state.last_save_click_ticks;
  auto& last_save_click_index = state.last_save_click_index;
  // Drop any input buffered before a menu transition (keeps held/repeated
  // keys and old clicks from replaying into the new screen), and remember
  // the current pointer so hover only reacts after real movement.
  SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEBUTTONUP);
  menu_input_epoch = SDL_GetTicks();
  last_menu_mouse_x = -100000;
  last_menu_mouse_y = -100000;
  last_save_click_ticks = 0;
  last_save_click_index = static_cast<std::size_t>(-1);
}

std::string ui_current_area_display_name(UiWiringState& state) {
  const auto& loaded_save = state.loaded_save;
  const auto& area_name = state.area_name;
  auto& manager = state.manager;
  auto load_texts = [&state]() -> const TalkTexts& { return state.load_texts(); };
  if (loaded_save && loaded_save->metadata && !loaded_save->metadata->area_name.empty()) {
    return loaded_save->metadata->area_name;
  }
  // A New Game has no loaded save metadata; the save-name default is
  // ExternalCommands.GetValue("Area.Name"), i.e. the ARE root Name
  // locstring resolved from the merged talk table (CCArea.cpp:2843).
  if (!area_name.empty()) {
    try {
      const auto resolution = manager.resolve(area_name + ".are");
      if (!resolution.missing() && resolution.winner.has_value()) {
        const auto payload = manager.read_resolution(resolution);
        const auto document =
            dao::gff3::parse_gff3(std::as_bytes(std::span(payload)), resolution.winner->name);
        if (document.root != nullptr) {
          if (const auto* field = document.root->find("Name");
              field != nullptr &&
              std::holds_alternative<dao::gff3::LocString>(field->value.storage)) {
            const auto name = resolve_locstring_display(
                std::get<dao::gff3::LocString>(field->value.storage), load_texts());
            if (!name.empty()) {
              return name;
            }
          }
        }
      }
    } catch (const std::exception&) {
      // Missing/unreadable area template: keep the raw area resource.
    }
  }
  return area_name;
}

std::uint32_t ui_current_time_played(UiWiringState& state) {
  const auto& loaded_save = state.loaded_save;
  const auto& elapsed_play_seconds = state.elapsed_play_seconds;
  const auto base = loaded_save && loaded_save->metadata
                        ? static_cast<double>(loaded_save->metadata->time_played)
                        : 0.0;
  return static_cast<std::uint32_t>(std::max(0.0, base + elapsed_play_seconds));
}

std::string ui_localize_menu(UiWiringState& state, std::uint32_t strref,
                             std::string_view fallback) {
  auto load_texts = [&state]() -> const TalkTexts& { return state.load_texts(); };
  const TalkTexts& texts = load_texts();
  const auto found = texts.find(strref);
  if (found != texts.end()) {
    std::string cleaned = found->second;
    while (!cleaned.empty() &&
           (cleaned.back() == '\0' || cleaned.back() == '\r' || cleaned.back() == '\n')) {
      cleaned.pop_back();
    }
    if (!cleaned.empty()) {
      return cleaned;
    }
  }
  return std::string(fallback);
}

void ui_redraw_overlay(UiWiringState& state) {
  auto& game_menu = state.game_menu;
  const auto& ui_time_seconds = state.ui_time_seconds;
  auto& game_menu_renderer = state.game_menu_renderer;
  auto& save_menu_state = state.save_menu_state;
  auto& save_menu_renderer = state.save_menu_renderer;
  auto& journal_menu_state = state.journal_menu_state;
  auto& journal_menu_renderer = state.journal_menu_renderer;
  auto& ui_texture = state.ui_texture;
  auto& ui_texture_ready = state.ui_texture_ready;
  auto& ui_dirty = state.ui_dirty;
  auto& last_caret_phase = state.last_caret_phase;
  const bool menu_debug = state.menu_debug;
  SDL_Window* window = state.window;
  const int width = state.width;
  const int height = state.height;
  auto localize_menu = [&state](std::uint32_t strref, std::string_view fallback) {
    return ui_localize_menu(state, strref, fallback);
  };
  const auto redraw_started = std::chrono::steady_clock::now();
  game_menu.time_seconds = ui_time_seconds;
  game_menu.options.time_seconds = ui_time_seconds;
  journal_menu_state.time_seconds = ui_time_seconds;
  game_menu_renderer.render(ui_texture.rgba, width, height, game_menu, save_menu_state,
                            save_menu_renderer, journal_menu_state, journal_menu_renderer,
                            localize_menu);
  ++ui_texture.revision;
  ui_texture_ready = true;
  ui_dirty = false;
  last_caret_phase = static_cast<int>(ui_time_seconds * 2.0);
  if (menu_debug) {
    int window_width = width;
    int window_height = height;
    if (window != nullptr) {
      SDL_GetWindowSize(window, &window_width, &window_height);
    }
    const double redraw_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - redraw_started)
            .count();
    std::printf("menu-debug: redraw screen=%d focus=%d window=%dx%d render=%dx%d %.1f ms\n",
                static_cast<int>(game_menu.screen), game_menu.pause_focus, window_width,
                window_height, width, height, redraw_ms);
    std::fflush(stdout);
  }
}

void ui_draw_overlay(UiWiringState& state) {
  auto& game_menu = state.game_menu;
  auto& ui_texture = state.ui_texture;
  auto& ui_texture_ready = state.ui_texture_ready;
  auto& ui_mesh = state.ui_mesh;
  auto& backend = state.backend;
  if (!game_menu.active() || !ui_texture_ready) {
    return;
  }
  dao::render::DrawItem item;
  item.mesh = &ui_mesh;
  item.texture = &ui_texture;
  item.lit = false;
  item.blend = dao::render::Blend::Alpha;
  item.depth_test = false;
  item.tint[0] = 1.0F;
  item.tint[1] = 1.0F;
  item.tint[2] = 1.0F;
  item.tint[3] = 1.0F;
  backend.draw(item);
}

}  // namespace dao::viewer
