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
  auto& inventory_menu_state = state.inventory_menu_state;
  auto& inventory_menu_renderer = state.inventory_menu_renderer;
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
  inventory_menu_state.time_seconds = ui_time_seconds;
  game_menu_renderer.render(ui_texture.rgba, width, height, game_menu, save_menu_state,
                            save_menu_renderer, journal_menu_state, journal_menu_renderer,
                            inventory_menu_state, inventory_menu_renderer, localize_menu,
                            false);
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

  // Cheap animated hover feedback (SaveLoad buttons/rows and popup button
  // outlines) rendered as tiny GPU quads over the cached overlay texture, so
  // mouse motion never repaints or re-uploads the full-resolution UI canvas.
  const int width = state.width;
  const int height = state.height;
  if (width <= 0 || height <= 0) {
    return;
  }
  const double stage_scale = std::min(width / 1920.0, height / 1080.0);
  const double origin_x = (width - 1024.0 * stage_scale) / 2.0;
  const double origin_y = (height - 768.0 * stage_scale) / 2.0;
  auto& meshes = state.ui_quad_meshes;
  meshes.clear();
  meshes.reserve(16);
  const auto push_quad = [&](const dao::render::Texture* texture, double sx, double sy,
                             double sw, double sh, std::uint8_t red, std::uint8_t green,
                             std::uint8_t blue, std::uint8_t alpha) {
    if (texture == nullptr || sw <= 0.0 || sh <= 0.0 || alpha == 0) {
      return;
    }
    const double x0 = origin_x + sx * stage_scale;
    const double y0 = origin_y + sy * stage_scale;
    const double x1 = x0 + sw * stage_scale;
    const double y1 = y0 + sh * stage_scale;
    const float nx0 = static_cast<float>(x0 / width * 2.0 - 1.0);
    const float nx1 = static_cast<float>(x1 / width * 2.0 - 1.0);
    const float ny0 = static_cast<float>(1.0 - y0 / height * 2.0);
    const float ny1 = static_cast<float>(1.0 - y1 / height * 2.0);
    dao::render::MeshData mesh;
    mesh.vertices.resize(4);
    const float xs[4] = {nx0, nx1, nx0, nx1};
    const float ys[4] = {ny0, ny0, ny1, ny1};
    const float us[4] = {0.0F, 1.0F, 0.0F, 1.0F};
    const float vs[4] = {0.0F, 0.0F, 1.0F, 1.0F};
    for (int corner = 0; corner < 4; ++corner) {
      dao::render::Vertex vertex;
      vertex.px = xs[corner];
      vertex.py = ys[corner];
      vertex.pz = 0.0F;
      vertex.nz = 1.0F;
      vertex.u = us[corner];
      vertex.v = vs[corner];
      mesh.vertices[static_cast<std::size_t>(corner)] = vertex;
    }
    mesh.indices = {0, 1, 2, 2, 1, 3};
    meshes.push_back(std::move(mesh));
    dao::render::DrawItem hover;
    hover.mesh = &meshes.back();
    hover.texture = texture;
    hover.lit = false;
    hover.blend = dao::render::Blend::Alpha;
    hover.depth_test = false;
    // Textured draws replace colour.rgb with texel.rgb * tint (both backends);
    // carry the per-quad RGB in tint so white-texture outlines are gold rather
    // than pure white, while colour.a remains the opacity.
    hover.tint[0] = static_cast<float>(red) / 255.0F;
    hover.tint[1] = static_cast<float>(green) / 255.0F;
    hover.tint[2] = static_cast<float>(blue) / 255.0F;
    hover.tint[3] = 1.0F;
    hover.colour = {255, 255, 255, alpha};
    backend.mark_dynamic(*hover.mesh);
    backend.draw(hover);
  };

  if (game_menu.screen == dao::ui::GameMenuScreen::Pause) {
    const auto& renderer = state.game_menu_renderer;
    const auto* normal = &state.ui_pause_normal_texture;
    const auto* focus = &state.ui_pause_focus_texture;
    if (!normal->rgba.empty()) {
      for (int button = 0; button < 6; ++button) {
        const double progress =
            std::clamp(game_menu.pause_rollover[static_cast<std::size_t>(button)], 0.0, 1.0);
        const int frame = std::clamp(static_cast<int>(std::lround(progress * 9.0)), 0, 9);
        const auto alphas = renderer.pause_roll_alphas(frame);
        const auto rect = renderer.pause_button_rect(button);
        if (rect.w <= 0.0 || rect.h <= 0.0) {
          continue;
        }
        push_quad(normal, rect.x, rect.y, rect.w, rect.h, 255, 255, 255,
                  static_cast<std::uint8_t>(std::lround(alphas[0] * 255.0)));
        if (alphas[1] > 0.0005) {
          push_quad(normal, rect.x, rect.y, rect.w, rect.h, 255, 255, 255,
                    static_cast<std::uint8_t>(std::lround(alphas[1] * 255.0)));
        }
        if ((game_menu.pause_hover == button || game_menu.pause_focus == button ||
             game_menu.pause_pressed == button) &&
            !focus->rgba.empty()) {
          push_quad(focus, rect.x, rect.y, rect.w, rect.h, 255, 255, 255, 255);
        }
      }
    }
    if (!state.ui_pause_labels_texture.rgba.empty()) {
      push_quad(&state.ui_pause_labels_texture, 0.0, 0.0, 1024.0, 768.0, 255, 255, 255, 255);
    }
  }

  if (game_menu.screen == dao::ui::GameMenuScreen::SaveSelect ||
      game_menu.screen == dao::ui::GameMenuScreen::LoadSelect) {
    const auto& save_state = state.save_menu_state;
    const auto& save_renderer = state.save_menu_renderer;
    const bool save_mode =
        game_menu.screen == dao::ui::GameMenuScreen::SaveSelect;
    for (int button = 0; button < 4; ++button) {
      const double progress =
          std::clamp(save_state.button_rollover[static_cast<std::size_t>(button)], 0.0, 1.0);
      if (progress <= 0.001) {
        continue;
      }
      const auto rect = dao::ui::save_layout::save_button_draw_rect(save_mode, button);
      const auto* texture = save_renderer.hover_button_texture(button);
      push_quad(texture, rect.x, rect.y, rect.w, rect.h, 255, 255, 255,
                static_cast<std::uint8_t>(std::lround(progress * 255.0)));
    }
    const auto* highlight = save_renderer.highlight_texture();
    std::size_t first_row = 0;
    if (save_state.selected >= static_cast<std::size_t>(dao::ui::save_layout::kVisibleRows)) {
      first_row = save_state.selected - dao::ui::save_layout::kVisibleRows + 1;
    }
    const auto* group = save_state.group();
    const std::size_t count = group != nullptr ? group->slots.size() : 0;
    for (int row = 0; row < dao::ui::save_layout::kVisibleRows; ++row) {
      if (save_state.hover_row != row) {
        continue;
      }
      if (first_row + static_cast<std::size_t>(row) >= count ||
          first_row + static_cast<std::size_t>(row) == save_state.selected) {
        continue;
      }
      const double progress =
          std::clamp(save_state.row_rollover[static_cast<std::size_t>(row)], 0.0, 1.0);
      if (progress <= 0.001) {
        continue;
      }
      const auto rect = dao::ui::save_layout::save_row_hover_rect(row);
      push_quad(highlight, rect.x, rect.y, rect.w, rect.h, 255, 255, 255,
                static_cast<std::uint8_t>(std::lround(progress * 0.55 * 255.0)));
    }
  }

  if (game_menu.screen == dao::ui::GameMenuScreen::SaveName ||
      game_menu.screen == dao::ui::GameMenuScreen::ScriptPopup ||
      game_menu.screen == dao::ui::GameMenuScreen::ExitConfirm) {
    const int hover = game_menu.modal_hover;
    if (hover >= 0 && hover <= 1 && game_menu.modal_rollover[static_cast<std::size_t>(hover)] >
                                     0.001) {
      const double progress =
          std::clamp(game_menu.modal_rollover[static_cast<std::size_t>(hover)], 0.0, 1.0);
      const auto rect = state.game_menu_renderer.popup_button_rect(
          game_menu,
          [&state](std::uint32_t strref, std::string_view fallback) {
            return ui_localize_menu(state, strref, fallback);
          },
          hover);
      if (rect.w > 0.0 && rect.h > 0.0) {
        const auto alpha = static_cast<std::uint8_t>(std::lround(progress * 255.0));
        constexpr double thickness = 1.5;
        const auto* white = &state.ui_white_texture;
        push_quad(white, rect.x, rect.y, rect.w, thickness, 206, 184, 116, alpha);
        push_quad(white, rect.x, rect.y + rect.h - thickness, rect.w, thickness, 206, 184, 116,
                  alpha);
        push_quad(white, rect.x, rect.y, thickness, rect.h, 206, 184, 116, alpha);
        push_quad(white, rect.x + rect.w - thickness, rect.y, thickness, rect.h, 206, 184, 116,
                  alpha);
      }
    }
  }
}

}  // namespace dao::viewer
