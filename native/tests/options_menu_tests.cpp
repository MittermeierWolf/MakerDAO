#include <filesystem>
#include <string>
#include <vector>

#include "dao/platform/platform.hpp"
#include "dao/ui/options_menu.hpp"
#include "test_support.hpp"

int main() {
  return dao::test::run("options_menu", [] {
    dao::ui::OptionsSettings defaults;
    CHECK_MSG(defaults.difficulty_level == 1, "default difficulty is Normal");
    CHECK_MSG(defaults.plot_assist == 1, "default plot assist shows explored helpers");
    CHECK_MSG(defaults.show_gore && defaults.auto_save && defaults.loot_shimmer,
              "default game toggles match DragonAge.ini registration");
    CHECK_MSG(defaults.subtitles_level == 2,
              "default subtitles include ambient dialogue");
    CHECK_MSG(defaults.fullscreen && defaults.texture_quality == 1 &&
                  defaults.graphics_detail == 3 && defaults.antialiasing_index == 0,
              "default video selections match Very High / Medium / Off");
    CHECK_MSG(defaults.enable_online_telemetry && defaults.auto_screenshots &&
                  defaults.auto_screenshots_notification && defaults.auto_upload_profile &&
                  !defaults.auto_upload_screenshot,
              "default online selections match CClientOptions");
    CHECK_MSG(dao::ui::options_resolution_mode(5).width == 1920 &&
                  dao::ui::options_resolution_mode(5).height == 1080,
              "resolution index 5 is 1920x1080");
    CHECK_MSG(dao::ui::options_resolution_mode(7).width == 3840 &&
                  dao::ui::options_resolution_mode(7).height == 2160,
              "resolution index 7 is 3840x2160");
    CHECK_MSG(dao::ui::options_resolution_index_for_size(2560, 1440) == 6 &&
                  dao::ui::options_resolution_index_for_size(800, 600) == -1,
              "resolution sizes map back to list index");

    const auto bindings = dao::ui::default_options_key_bindings();
    CHECK_MSG(bindings.size() == 50, "50 key-binding actions registered");
    CHECK_MSG(bindings[0].primary == "=" && bindings[0].secondary == "Ctrl + A",
              "ToggleFullPartySelect defaults");
    CHECK_MSG(bindings[1].primary == "F1" && bindings[4].primary == "F4",
              "party member defaults");
    CHECK_MSG(bindings[5].primary == "Shift + F1", "inclusive party member default");
    CHECK_MSG(bindings[46].primary == "F5" && bindings[47].primary == "F9",
              "quick save / load defaults");
    CHECK_MSG(bindings[49].primary == "V", "hide interface default");

    dao::ui::OptionsMenuState state;
    state.open(defaults);
    CHECK_MSG(state.tab == dao::ui::OptionsTab::Game, "opens on Game tab");
    state.toggle_control(2);  // Enable persistent gore
    CHECK_MSG(!state.settings.show_gore, "gore toggle flips");
    state.restore_tab_defaults();
    CHECK_MSG(state.settings.show_gore, "Restore Defaults resets current tab");
    state.pick_picker(0, 2);  // Difficulty -> Hard
    CHECK_MSG(state.settings.difficulty_level == 2, "difficulty picker sets Hard");
    state.cancel();
    CHECK_MSG(state.settings.difficulty_level == 1 && state.settings.show_gore,
              "Cancel reverts working values");

    state.select_tab(static_cast<int>(dao::ui::OptionsTab::Controls));
    state.set_slider_percent(0, 0.5);  // mouse sensitivity 0..2.5
    CHECK_MSG(state.settings.mouse_sensitivity > 1.24F &&
                  state.settings.mouse_sensitivity < 1.26F,
              "slider percent maps to mouse sensitivity range");
    state.step_slider(1, 1);  // zoom sensitivity 1..3
    CHECK_MSG(state.settings.mouse_zoom_sensitivity > 2.19F,
              "slider arrow steps by 10% of the range");
    state.set_key_binding(0, 1, "Shift + Q");
    CHECK_MSG(state.key_bindings[0].secondary == "Shift + Q", "key binding remap updates");
    state.restore_tab_defaults();
    CHECK_MSG(state.key_bindings[0].secondary == "Ctrl + A" &&
                  state.settings.mouse_sensitivity == 1.0F,
              "Controls Restore Defaults resets sliders and key bindings");

    state.select_tab(static_cast<int>(dao::ui::OptionsTab::Audio));
    state.toggle_control(0);  // Disable sound effects
    CHECK_MSG(state.settings.sfx_disabled && !state.control_enabled(4),
              "disabling SFX disables its volume slider");
    state.step_slider(4, 1);
    CHECK_MSG(state.settings.sfx_volume == 10.0F,
              "disabled SFX slider ignores adjustments");
    state.toggle_control(0);
    state.set_slider_percent(4, 0.5);
    CHECK_MSG(state.settings.sfx_volume > 4.9F && state.settings.sfx_volume < 5.1F,
              "SFX slider maps 0..10");

    state.select_tab(static_cast<int>(dao::ui::OptionsTab::Online));
    state.toggle_control(2);  // AutoScreenshots off
    CHECK_MSG(!state.settings.auto_screenshots &&
                  !state.settings.auto_screenshots_notification &&
                  !state.control_enabled(3),
              "disabling screenshots clears and disables notification");
    state.restore_tab_defaults();
    CHECK_MSG(state.settings.auto_screenshots &&
                  state.settings.auto_screenshots_notification,
              "Online Restore Defaults re-enables notifications");

    const auto root = std::filesystem::temp_directory_path() /
                      ("dao_options_menu_tests_" + std::to_string(dao::platform::process_id()));
    std::filesystem::remove_all(root);
    dao::ui::OptionsSettings saved = defaults;
    saved.difficulty_level = 3;
    saved.show_gore = false;
    saved.sfx_volume = 4.5F;
    saved.resolution_index = 6;
    saved.auto_screenshots = false;
    saved.auto_screenshots_notification = false;
    CHECK_MSG(dao::ui::save_options_settings(root, saved), "save writes DragonAge.ini");
    CHECK_MSG(std::filesystem::exists(root / "Settings" / "DragonAge.ini"),
              "settings path is Settings/DragonAge.ini");
    dao::ui::OptionsSettings loaded;
    CHECK_MSG(dao::ui::load_options_settings(root, loaded), "load reads DragonAge.ini");
    CHECK_MSG(loaded.difficulty_level == 3 && !loaded.show_gore &&
                  loaded.sfx_volume == 4.5F && loaded.resolution_index == 6 &&
                  !loaded.auto_screenshots && !loaded.auto_screenshots_notification,
              "saved settings round-trip");
    std::filesystem::remove_all(root);

    // Hit geometry works without baked art (art is optional in CI checkouts).
    dao::ui::OptionsMenuRenderer renderer(std::filesystem::path{});
    CHECK_MSG(renderer.tab_at(100.0, 80.0) == 0 && renderer.tab_at(250.0, 80.0) == 1 &&
                  renderer.tab_at(450.0, 80.0) == 2 && renderer.tab_at(650.0, 80.0) == 3 &&
                  renderer.tab_at(850.0, 80.0) == 4,
              "tab hit boxes map left to right");
    CHECK_MSG(renderer.action_button_at(600.0, 725.0) == 0 &&
                  renderer.action_button_at(850.0, 725.0) == 1 &&
                  renderer.action_button_at(700.0, 650.0) == 2,
              "OK/Cancel/Restore Defaults hit boxes");
    const auto game_hit = renderer.control_at(dao::ui::OptionsTab::Game, 100.0, 210.0);
    CHECK_MSG(game_hit.control == 0 && game_hit.part == 0, "Difficulty dropdown hit");
    const auto slider_arrow =
        renderer.control_at(dao::ui::OptionsTab::Controls, 410.0, 235.0);
    CHECK_MSG(slider_arrow.control == 0 && slider_arrow.part == 2,
              "slider right arrow hit");
    CHECK_MSG(renderer.slider_percent_at(dao::ui::OptionsTab::Controls, 0, 267.5) > 0.49 &&
                  renderer.slider_percent_at(dao::ui::OptionsTab::Controls, 0, 267.5) < 0.51,
              "slider pointer percent");
    state.select_tab(static_cast<int>(dao::ui::OptionsTab::Game));
    state.click_control(0, 0);
    CHECK_MSG(state.open_picker == 0 && renderer.picker_entry_at(state, 120.0, 250.0) == 1,
              "open Difficulty picker hit rows");
    state.pick_picker(0, 3);
    CHECK_MSG(state.settings.difficulty_level == 3 && state.open_picker < 0,
              "picker click selects entry and closes");
    state.select_tab(static_cast<int>(dao::ui::OptionsTab::Controls));
    const auto key_hit = renderer.keybind_at(state, 725.0, 230.0);
    CHECK_MSG(key_hit.action == 0 && key_hit.column == 0,
              "first key-binding primary button hit");
  });
}
