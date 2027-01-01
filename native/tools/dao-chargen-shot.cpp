#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "dao/content/chargen.hpp"
#include "dao/content/resource_manager.hpp"
#include "dao/content/talk_table.hpp"
#include "dao/ui/chargen_menu.hpp"
#include <chrono>
#ifdef DAO_CHARGEN_SHOT_VIEWER
#include "dao/world/appearance.hpp"
#include "dao/world/body_parts.hpp"
#include "viewer/chargen_backdrop.hpp"
#include "viewer/equipment.hpp"
#include "viewer/audio.hpp"
#include "viewer/player.hpp"
#include "viewer/portraits.hpp"
#include "chargen_overrides.hpp"
#endif

namespace {

bool write_bmp(const std::string& path, int width, int height, const std::vector<std::uint8_t>& rgba) {
  if (width <= 0 || height <= 0 || rgba.size() < static_cast<std::size_t>(width) * height * 4) {
    return false;
  }
  const int row_bytes = width * 3;
  const int padding = (4 - (row_bytes % 4)) % 4;
  const int data_size = (row_bytes + padding) * height;
  const int file_size = 54 + data_size;
  std::ofstream out(path, std::ios::binary);
  if (!out) {
    return false;
  }
  std::uint8_t header[54] = {};
  header[0] = 'B';
  header[1] = 'M';
  header[2] = static_cast<std::uint8_t>(file_size & 0xff);
  header[3] = static_cast<std::uint8_t>((file_size >> 8) & 0xff);
  header[4] = static_cast<std::uint8_t>((file_size >> 16) & 0xff);
  header[5] = static_cast<std::uint8_t>((file_size >> 24) & 0xff);
  header[10] = 54;
  header[14] = 40;
  header[18] = static_cast<std::uint8_t>(width & 0xff);
  header[19] = static_cast<std::uint8_t>((width >> 8) & 0xff);
  header[20] = static_cast<std::uint8_t>((width >> 16) & 0xff);
  header[21] = static_cast<std::uint8_t>((width >> 24) & 0xff);
  header[22] = static_cast<std::uint8_t>(height & 0xff);
  header[23] = static_cast<std::uint8_t>((height >> 8) & 0xff);
  header[24] = static_cast<std::uint8_t>((height >> 16) & 0xff);
  header[25] = static_cast<std::uint8_t>((height >> 24) & 0xff);
  header[26] = 1;
  header[28] = 24;
  header[34] = static_cast<std::uint8_t>(data_size & 0xff);
  header[35] = static_cast<std::uint8_t>((data_size >> 8) & 0xff);
  header[36] = static_cast<std::uint8_t>((data_size >> 16) & 0xff);
  header[37] = static_cast<std::uint8_t>((data_size >> 24) & 0xff);
  out.write(reinterpret_cast<const char*>(header), 54);
  std::vector<std::uint8_t> row(row_bytes + padding, 0);
  for (int y = height - 1; y >= 0; --y) {
    for (int x = 0; x < width; ++x) {
      const auto* p = &rgba[static_cast<std::size_t>((y * width + x) * 4)];
      row[static_cast<std::size_t>(x) * 3] = p[2];
      row[static_cast<std::size_t>(x) * 3 + 1] = p[1];
      row[static_cast<std::size_t>(x) * 3 + 2] = p[0];
    }
    out.write(reinterpret_cast<const char*>(row.data()), row_bytes + padding);
  }
  return static_cast<bool>(out);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: dao-chargen-shot <root> <out_dir> [art_dir]\n");
    return 2;
  }
  const std::filesystem::path root = argv[1];
  const std::filesystem::path out_dir = argv[2];
  int shot_width = 1024;
  int shot_height = 768;
  if (const char* window_env = std::getenv("DAO_CHARGEN_WINDOW"); window_env != nullptr) {
    int parsed_w = 0;
    int parsed_h = 0;
    if (std::sscanf(window_env, "%dx%d", &parsed_w, &parsed_h) == 2 && parsed_w > 0 &&
        parsed_h > 0) {
      shot_width = parsed_w;
      shot_height = parsed_h;
    }
  }
  const std::filesystem::path art_dir =
      argc >= 4 ? std::filesystem::path(argv[3]) : (root / ".." / "menu");
  std::filesystem::create_directories(out_dir);

  std::vector<dao::content::TalkTable> tables;
  for (const auto& candidate :
       {root / "packages" / "core" / "data" / "talktables" / "core_en-us.tlk",
        root / "modules" / "single player" / "data" / "talktables" /
            "singleplayer_en-us.tlk"}) {
    if (std::filesystem::is_regular_file(candidate)) {
      tables.push_back(dao::content::read_talk_table(candidate));
    }
  }
  const auto lookup = [&](std::uint32_t strref, std::string_view fallback) {
    for (const auto& table : tables) {
      if (const auto text = table.lookup(strref)) {
        std::string cleaned = *text;
        while (!cleaned.empty() &&
               (cleaned.back() == '\0' || cleaned.back() == '\r' || cleaned.back() == '\n')) {
          cleaned.pop_back();
        }
        if (!cleaned.empty()) {
          return cleaned;
        }
      }
    }
    return std::string(fallback);
  };

  dao::content::ResourceManager manager(root);
  auto data = dao::content::load_chargen_data(manager, lookup);
  std::printf("data: %zu genders, %zu races, %zu classes, %zu backgrounds, %zu abilities\n",
              data.genders.size(), data.races.size(), data.classes.size(),
              data.backgrounds.size(), data.abilities.size());
  for (const auto& c : data.classes) {
    std::printf("class %d: %s (%s) str %.0f dex %.0f will %.0f mag %.0f int %.0f con %.0f\n", c.id,
                c.display_name.c_str(), c.chargen_label.c_str(), c.adjust.strength,
                c.adjust.dexterity, c.adjust.willpower, c.adjust.magic, c.adjust.cunning,
                c.adjust.constitution);
  }
  for (const auto& r : data.races) {
    std::printf("race %d: %s icons %s/%s\n", r.id, r.name.c_str(), r.icon_male.c_str(),
                r.icon_female.c_str());
  }
  for (int race_id : {1, 2, 3}) {
    for (int gender_id : {1, 2}) {
      const auto* presets = data.head_presets_for(race_id, gender_id);
      std::printf("head presets race %d gender %d: %zu%s%s\n", race_id, gender_id,
                  presets != nullptr ? presets->presets.size() : 0,
                  presets != nullptr && !presets->presets.empty() ? " (" : "",
                  presets != nullptr && !presets->presets.empty()
                      ? (presets->presets.front() + ")").c_str()
                      : "");
    }
  }
  for (int race_id : {1, 2, 3}) {
    for (int gender_id : {1, 2}) {
      const auto sets = data.sound_sets_for(race_id, gender_id);
      std::printf("sound sets race %d gender %d: %zu%s\n", race_id, gender_id, sets.size(),
                  sets.empty() ? "" : (" first=" + sets.front()->name + "/" + sets.front()->sound_set).c_str());
    }
  }
  for (const auto& a : data.attributes) {
    std::printf("attr %d: %s (%s)\n", a.id, a.name.c_str(), a.label.c_str());
  }

  dao::ui::ChargenMenu menu;
  menu.set_data(std::move(data));
  if (!menu.load_art(art_dir)) {
    std::fprintf(stderr, "failed to load chargen art from %s\n", art_dir.string().c_str());
    return 1;
  }

#ifdef DAO_CHARGEN_SHOT_VIEWER
  std::unique_ptr<dao::content::ResourceManager> portrait_manager;
  std::optional<dao::world::AppearanceTable> portrait_appearances;
  std::unique_ptr<dao::world::VariationTables> portrait_tables;
  try {
    auto manager = std::make_unique<dao::content::ResourceManager>(root);
    const auto appearance_resolution = manager->resolve("apr_base.gda");
    if (!appearance_resolution.missing()) {
      portrait_appearances = dao::world::AppearanceTable::parse(
          manager->read_resolution(appearance_resolution), "apr_base.gda");
      portrait_tables = std::make_unique<dao::world::VariationTables>(*manager);
      portrait_manager = std::move(manager);
    }
  } catch (const std::exception&) {
  }
  std::string portrait_key;
  dao::viewer::ChargenStage chargen_stage;
  std::unique_ptr<dao::render::Backend> shot_gpu_backend;
  if (portrait_manager) {
    std::string stage_error;
    if (!chargen_stage.build(*portrait_manager, &stage_error)) {
      std::fprintf(stderr, "chargen stage unavailable: %s\n", stage_error.c_str());
    }
  }
  const auto refresh_portrait = [&]() {
    if (!portrait_manager || !portrait_appearances || !portrait_tables) {
      return;
    }
    const int race = menu.selected_race();
    const int gender = menu.selected_gender();
    const int class_id = menu.selected_class();
    const int background_id = menu.selected_background();
    const std::string preset = menu.appearance_preset_name();
    const auto& portrait_settings = menu.portrait_settings();
    const auto hair_sliders = menu.appearance_hair_sliders();
    const auto skin_settings = menu.appearance_skin_settings();
    const auto eyes_settings = menu.appearance_eyes_settings();
    const auto nose_settings = menu.appearance_nose_settings();
    const auto mouth_settings = menu.appearance_mouth_settings();
    const auto jaw_settings = menu.appearance_jaw_settings();
    const auto neck_settings = menu.appearance_neck_settings();
    const auto& chargen_data = menu.data();
    const auto morph_overrides = dao::tools::chargen_morph_overrides(
        chargen_data, race, gender, background_id, hair_sliders, skin_settings,
        eyes_settings, nose_settings, mouth_settings, jaw_settings, neck_settings);
    char portrait_key_buffer[256];
    std::snprintf(portrait_key_buffer, sizeof(portrait_key_buffer),
                  "%d:%d:%d:%d:%s:%.4f:%.4f:%.4f:%.4f:%.4f:%d:%.4f:%d", race, gender, class_id,
                  background_id, preset.c_str(),
                  portrait_settings.pitch, portrait_settings.yaw,
                  portrait_settings.distance, portrait_settings.horizontal,
                  portrait_settings.vertical, portrait_settings.background,
                  portrait_settings.expression, static_cast<int>(menu.screen()));
    const std::string key = std::string(portrait_key_buffer) + "|" +
                            dao::tools::head_morph_overrides_spec(morph_overrides);
    if (key == portrait_key) {
      return;
    }
    portrait_key = key;
    const char* race_token = race == 1 ? "dwarf" : (race == 2 ? "elf" : "human");
    const char* gender_token = gender == 2 ? "f" : "m";
    dao::viewer::PlayerBody body;
    std::string error;
    const bool has_morph_overrides = dao::tools::has_any_overrides(morph_overrides);
    const std::string outfit_template = dao::content::chargen_outfit_template(
        *portrait_manager, race, class_id, background_id);
    if (std::getenv("DAO_CHARGEN_OUTFIT_DEBUG") != nullptr) {
      std::printf("preview outfit: race=%d class=%d bg=%d template=%s\n", race, class_id,
                  background_id, outfit_template.c_str());
    }
    if (dao::viewer::build_player_body(
            body, *portrait_manager, *portrait_appearances, *portrait_tables,
            std::string("player_placeholder_") + race_token + "_" + gender_token, error, preset,
            has_morph_overrides ? &morph_overrides : nullptr, nullptr, outfit_template)) {
      dao::viewer::load_player_idle_clip(*portrait_manager, body);
      if (body.has_skeleton && body.idle_clip.has_value()) {
        body.advance_animation(0.0, false, false);
        const char* preview_time_env = std::getenv("DAO_CHARGEN_PREVIEW_TIME");
        const double preview_time =
            preview_time_env != nullptr ? std::strtod(preview_time_env, nullptr) : 0.35;
        if (preview_time > 0.0) {
          body.advance_animation(preview_time, false, false);
        }
      }
      dao::viewer::HeadPortraitOptions portrait_options;
      portrait_options.pitch = portrait_settings.pitch;
      portrait_options.yaw = portrait_settings.yaw;
      portrait_options.distance = portrait_settings.distance;
      portrait_options.horizontal = portrait_settings.horizontal;
      portrait_options.vertical = portrait_settings.vertical;
      portrait_options.background_enabled = true;
      portrait_options.bust = true;
      const auto background = dao::viewer::portrait_background_color(portrait_settings.background);
      portrait_options.background_rgb[0] = background[0];
      portrait_options.background_rgb[1] = background[1];
      portrait_options.background_rgb[2] = background[2];
      std::vector<std::uint8_t> portrait;
      std::vector<dao::render::Mat4> expression_palette;
      dao::world::Animation expression_clip;
      if (body.has_skeleton &&
          dao::viewer::load_portrait_expression_clip(*portrait_manager, gender == 2,
                                                     expression_clip)) {
        expression_palette = dao::viewer::clip_skin_palette(body.skeleton, expression_clip,
                                                            portrait_settings.expression);
      }
      if (dao::viewer::render_head_portrait(
              body.live, body.items, 128, portrait, portrait_options,
              expression_palette.empty() ? nullptr : &expression_palette)) {
        menu.set_portrait(std::move(portrait), 128, 128);
      } else {
        menu.set_portrait({}, 0, 0);
      }
      std::vector<dao::viewer::PaperdollPart> parts;
      dao::viewer::PaperdollPart body_part;
      body_part.meshes = &body.live;
      body_part.items = &body.items;
      if (!body.palette.empty()) {
        body_part.palette = &body.palette;
      }
      parts.push_back(body_part);
      dao::viewer::MaterialCache preview_materials(*portrait_manager);
      const auto weapons = dao::viewer::build_chargen_preview_weapons(
          *portrait_manager, *portrait_tables, preview_materials, outfit_template);
      for (const auto& weapon : weapons) {
        if (!weapon.body || !weapon.body->active || weapon.body->live.empty() ||
            weapon.body->live.size() != weapon.body->items.size()) {
          continue;
        }
        const dao::render::Mat4* node = body.node_world(weapon.socket);
        if (node == nullptr) {
          continue;
        }
        dao::viewer::PaperdollPart weapon_part;
        weapon_part.meshes = &weapon.body->live;
        weapon_part.items = &weapon.body->items;
        if (!weapon.body->palette.empty()) {
          weapon_part.palette = &weapon.body->palette;
        }
        weapon_part.model = *node;
        parts.push_back(weapon_part);
      }
      if (std::getenv("DAO_CHARGEN_OUTFIT_DEBUG") != nullptr) {
        std::printf("preview weapons: %zu socket0=%s\n", weapons.size(),
                    weapons.empty() ? "" : weapons.front().socket.c_str());
      }
      std::vector<std::uint8_t> preview;
      const auto preview_start = std::chrono::steady_clock::now();
      double preview_orbit = 0.0;
      if (const char* yaw_env = std::getenv("DAO_CHARGEN_PREVIEW_YAW"); yaw_env != nullptr) {
        preview_orbit = std::strtod(yaw_env, nullptr);
      }
      const bool chargen_bust = menu.screen() == dao::ui::ChargenScreen::Appearance;
      const double shot_scale =
          static_cast<double>(shot_height) / dao::ui::kChargenStageHeight;
      const int display_width = std::max(
          1, static_cast<int>(std::lround(
                 static_cast<double>(shot_width) -
                 (dao::ui::kChargenStageWidth - dao::ui::kChargenPanelLeft) * shot_scale)));
      const int display_height = shot_height;
      auto [preview_width, preview_height] =
          dao::viewer::chargen_preview_internal_size(display_width, display_height);
      bool preview_ok = false;
      const bool use_gpu =
          std::getenv("DAO_CHARGEN_RENDERER") != nullptr &&
          std::string(std::getenv("DAO_CHARGEN_RENDERER")) == "gpu";
      if (use_gpu && chargen_stage.ready()) {
        if (!shot_gpu_backend) {
          shot_gpu_backend = dao::render::create_vulkan_backend(nullptr);
        }
        if (shot_gpu_backend) {
          dao::render::RenderSettings settings;
          settings.post_process = true;
          settings.framebuffer_effects = true;
          settings.gamma = 0.5F;
          shot_gpu_backend->set_render_settings(settings);
          shot_gpu_backend->begin_frame(display_width, display_height,
                                        dao::render::Color{0, 0, 0, 255});
          if (chargen_stage.draw_to_backend(*shot_gpu_backend, parts, display_width,
                                            display_height, display_width, display_height,
                                            chargen_bust, preview_orbit, 0.0, true)) {
            auto surface = shot_gpu_backend->resolve();
            if (surface.width == display_width && surface.height == display_height &&
                !surface.rgba.empty()) {
              preview = std::move(surface.rgba);
              preview_width = display_width;
              preview_height = display_height;
              preview_ok = true;
            }
          }
        }
      }
      if (!preview_ok) {
        preview_ok =
            chargen_stage.ready() &&
            chargen_stage.render(parts, preview_width, preview_height, chargen_bust,
                                 preview_orbit, 0.0, preview);
      }
      if (!preview_ok) {
        if (!dao::viewer::render_paperdoll(parts, preview_width, preview_height, preview, -0.25,
                                           chargen_bust, chargen_bust ? 0.0 : 0.15)) {
          preview.clear();
        }
      }
      const double preview_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                    preview_start)
              .count();
      if (std::getenv("DAO_CHARGEN_TIMING") != nullptr) {
        std::fprintf(stderr, "chargen preview: %.2f ms (%zu bytes)\n", preview_ms,
                     preview.size());
      }
      if (!preview.empty()) {
        menu.set_preview(std::move(preview), preview_width, preview_height);
      } else {
        menu.set_preview({}, 0, 0);
      }
      return;
    }
    menu.set_portrait({}, 0, 0);
    menu.set_preview({}, 0, 0);
  };
#endif

  int shot_index = 0;
  auto shot = [&](const char* name) {
#ifdef DAO_CHARGEN_SHOT_VIEWER
    refresh_portrait();
#endif
    std::vector<std::uint8_t> frame;
    menu.compose_frame(frame, shot_width, shot_height,
                       static_cast<double>(shot_height) / dao::ui::kChargenStageHeight);
    char filename[256];
    std::snprintf(filename, sizeof(filename), "%s/%02d_%s.bmp", out_dir.string().c_str(),
                  shot_index++, name);
    write_bmp(filename, shot_width, shot_height, frame);
    std::printf("wrote %s\n", filename);
  };

  shot("race_initial");
  if (std::getenv("DAO_CHARGEN_FEMALE_PROBE") != nullptr) {
    menu.click(632.0, 141.0);  // gender row 0, col 1 (Female)
    std::printf("female probe gender=%d race=%d\n", menu.selected_gender(),
                menu.selected_race());
    shot("race_female_probe");
    menu.click(525.0 + 79.0 + 28.0, 216.0 + 28.0);  // Elf
    shot("race_female_elf_probe");
    menu.click(525.0 + 2 * 79.0 + 28.0, 216.0 + 28.0);  // Dwarf
    shot("race_female_dwarf_probe");
    menu.click(525.0 + 28.0, 216.0 + 28.0);  // Human
    menu.click(553.0, 141.0);  // restore Male
  }
  if (std::getenv("DAO_CHARGEN_OUTFIT_PROBE") != nullptr) {
    menu.click(525 + 79 + 28, 319 + 28);  // Mage class
    menu.click(525 + 28, 422 + 28);       // first background (Magi for human)
    std::printf("outfit probe mage: class=%d bg=%d\n", menu.selected_class(),
                menu.selected_background());
    shot("outfit_probe_mage");
    menu.click(525 + 2 * 79 + 28, 319 + 28);  // Rogue class
    menu.click(525 + 79 + 28, 422 + 28);      // Noble background
    std::printf("outfit probe rogue: class=%d bg=%d\n", menu.selected_class(),
                menu.selected_background());
    shot("outfit_probe_rogue");
    menu.click(632.0, 141.0);                 // Female
    shot("outfit_probe_rogue_female");
    menu.click(553.0, 141.0);                 // restore Male
  }
  // Choose Warrior (row 2, col 0) then Human Noble (row 3, index of Noble).
  menu.click(525 + 28, 319 + 28);
  std::printf("after warrior: class=%d background=%d next=%d\n", menu.selected_class(),
              menu.selected_background(), menu.next_enabled());
  menu.click(525 + 79 * 1 + 28, 422 + 28);
  std::printf("after bg: class=%d background=%d next=%d\n", menu.selected_class(),
              menu.selected_background(), menu.next_enabled());
  shot("race_selected");
  if (std::getenv("DAO_CHARGEN_DWARF_PROBE") != nullptr) {
    menu.click(525.0 + 2 * 79.0 + 28.0, 216.0 + 28.0);  // Dwarf
    menu.click(525.0 + 28.0, 319.0 + 28.0);             // Warrior
    menu.click(525.0 + 28.0, 422.0 + 28.0);             // Dwarf Noble
    std::printf("dwarf probe race=%d class=%d bg=%d\n", menu.selected_race(),
                menu.selected_class(), menu.selected_background());
    shot("race_dwarf_probe");
    menu.click(525.0 + 28.0, 216.0 + 28.0);  // restore Human
    menu.click(525.0 + 28.0, 319.0 + 28.0);  // Warrior
    menu.click(525.0 + 79.0 + 28.0, 422.0 + 28.0);  // Human Noble
  }

  menu.click(779, 735);
  std::printf("screen=%d name=%s\n", static_cast<int>(menu.screen()), menu.character_name().c_str());
  shot("appearance");
  std::printf("preset %d/%d: %s\n", menu.appearance_preset_index() + 1,
              menu.appearance_preset_count(), menu.appearance_preset_name().c_str());
  menu.click(860, 103);  // selector right arrow
  std::printf("preset after right: %d/%d %s\n", menu.appearance_preset_index() + 1,
              menu.appearance_preset_count(), menu.appearance_preset_name().c_str());
  shot("appearance_preset2");
  menu.click(471, 86 + 9 * 34 + 16);  // Voice group row
  std::printf("voice group=%d count=%d index=%d name=%s sound_set=%s\n",
              menu.selected_appearance_group(), menu.appearance_voice_count(),
              menu.appearance_voice_index(), menu.appearance_voice_name().c_str(),
              menu.appearance_sound_set().c_str());
  shot("appearance_voice");
  if (menu.appearance_voice_count() > 1) {
    menu.click(700, 86 + 30 + 12);  // second voice row
  }
  std::printf("voice after click: index=%d name=%s sound_set=%s\n",
              menu.appearance_voice_index(), menu.appearance_voice_name().c_str(),
              menu.appearance_sound_set().c_str());
  shot("appearance_voice2");
  menu.click(650, 286 + 17);  // Test Voice button
  std::printf("voice test requested=%d sound_set=%s\n", menu.consume_voice_preview() ? 1 : 0,
              menu.appearance_sound_set().c_str());
#ifdef DAO_CHARGEN_SHOT_VIEWER
  if (const auto pcm = dao::viewer::decode_soundset_preview(root, menu.appearance_sound_set(), 48000);
      !pcm.empty()) {
    int peak = 0;
    for (const auto sample : pcm) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
    std::printf("voice preview pcm frames=%zu peak=%d\n", pcm.size() / 2, peak);
  } else {
    std::printf("voice preview pcm empty\n");
  }
#endif
  // Hair group: show hair/beard/color sliders and change hair + beard + color.
  menu.click(471, 86 + 2 * 34 + 16);  // Hair group
  shot("appearance_hair_group");
  menu.click(746, 86 + 0 * 34 + 15);  // Hair -> last entry
  menu.click(746, 86 + 1 * 34 + 15);  // Beard -> last entry
  menu.click(608, 86 + 2 * 34 + 15);  // Hair color -> 0
  shot("appearance_hair_changed");
  {
    const auto hair = menu.appearance_hair_sliders();
    std::printf("hair sliders: hair=%d beard=%d color=%d eyebrows=%d stubble=%d brow_color=%d\n",
                hair[0], hair[1], hair[2], hair[3], hair[4], hair[5]);
  }
  // Skin group: show the male skin/tattoo rows and change complexion, tone,
  // tattoo mask/color/intensity.
  menu.click(471, 86 + 1 * 34 + 16);  // Skin group
  shot("appearance_skin_group");
  menu.click(746, 86 + 1 * 34 + 15);  // Skin tone -> last only
  shot("appearance_skin_tone");
  menu.click(746, 86 + 0 * 34 + 15);  // Skin complexion -> last
  menu.click(746, 86 + 2 * 34 + 15);  // Tattoo -> last entry
  menu.click(746, 86 + 3 * 34 + 15);  // Tattoo color -> last (pink)
  menu.click(746, 86 + 4 * 34 + 15);  // Tattoo intensity -> 1.00
  shot("appearance_skin_changed");
  {
    const auto sk = menu.appearance_skin_settings();
    std::printf("skin sliders: complexion=%d tone=%d tattoo=%d tattoo_color=%d tattoo_intensity=%.2f\n",
                sk.complexion, sk.tone, sk.tattoo, sk.tattoo_color,
                static_cast<double>(sk.tattoo_intensity));
  }
  // Eyes group: show the five rows and exercise shape/position/size/colour.
  menu.click(471, 86 + 3 * 34 + 16);  // Eyes group
  shot("appearance_eyes_group");
  menu.click(746, 86 + 0 * 34 + 15);  // Eye Shape -> last shape (4)
  menu.click(608, 86 + 1 * 34 + 15);        // Eye Spacing -> minimum (-1.0)
  menu.click(746, 86 + 2 * 34 + 15);  // Eye Height -> maximum (+1.0)
  menu.click(746, 86 + 3 * 34 + 15);  // Eye Size -> maximum (+1.0)
  menu.click(746, 86 + 4 * 34 + 15);  // Eye Color -> last palette entry
  shot("appearance_eyes_changed");
  {
    const auto ey = menu.appearance_eyes_settings();
    std::printf("eye sliders: shape=%d spacing=%.2f height=%.2f size=%.2f color=%d\n",
                ey.shape, static_cast<double>(ey.spacing), static_cast<double>(ey.height),
                static_cast<double>(ey.size), ey.color);
  }
  // Nose group: show the nine rows and exercise shape/position/size sliders.
  menu.click(471, 86 + 4 * 34 + 16);  // Nose group
  shot("appearance_nose_group");
  menu.click(746, 86 + 0 * 34 + 15);  // Nose Shape -> 6
  menu.click(608, 86 + 1 * 34 + 15);        // Bridge Depth -> -1
  menu.click(746, 86 + 2 * 34 + 15);  // Bridge Width -> +1
  menu.click(677, 86 + 3 * 34 + 15);   // Nose Height -> ~0
  menu.click(746, 86 + 4 * 34 + 15);  // Nose Depth -> +1
  menu.click(608, 86 + 5 * 34 + 15);        // Tip Width -> -1
  menu.click(746, 86 + 6 * 34 + 15);  // Nose Size -> +1
  menu.click(608, 86 + 7 * 34 + 15);        // Tip Depth -> -1
  menu.click(746, 86 + 8 * 34 + 15);  // Nostril Width -> +1
  shot("appearance_nose_changed");
  {
    const auto ns = menu.appearance_nose_settings();
    std::printf("nose sliders: shape=%d bridge_depth=%.2f bridge_width=%.2f height=%.2f "
                "depth=%.2f tip_width=%.2f size=%.2f tip_depth=%.2f nostril=%.2f\n",
                ns.shape, static_cast<double>(ns.bridge_depth),
                static_cast<double>(ns.bridge_width), static_cast<double>(ns.nose_height),
                static_cast<double>(ns.nose_depth), static_cast<double>(ns.tip_width),
                static_cast<double>(ns.nose_size), static_cast<double>(ns.tip_depth),
                static_cast<double>(ns.nostril_width));
  }
  // Mouth group: show the four rows and exercise each slider.
  menu.click(471, 86 + 5 * 34 + 16);  // Mouth group
  shot("appearance_mouth_group");
  menu.click(746, 86 + 0 * 34 + 15);  // Mouth Height -> +1
  menu.click(608, 86 + 1 * 34 + 15);        // Lip Size -> -1
  menu.click(746, 86 + 2 * 34 + 15);  // Mouth Width -> +1
  menu.click(608, 86 + 3 * 34 + 15);        // Overbite / Underbite -> -1
  shot("appearance_mouth_changed");
  {
    const auto mo = menu.appearance_mouth_settings();
    std::printf("mouth sliders: height=%.2f lip_size=%.2f width=%.2f overbite=%.2f\n",
                static_cast<double>(mo.height), static_cast<double>(mo.lip_size),
                static_cast<double>(mo.width), static_cast<double>(mo.overbite_underbite));
  }
  // Jaw / Cheeks group: show the eleven rows and exercise each slider.
  menu.click(471, 86 + 6 * 34 + 16);  // Jaw / Cheeks group
  shot("appearance_jaw_group");
  menu.click(746, 86 + 0 * 34 + 15);   // Cheekbone Depth -> +1
  menu.click(608, 86 + 1 * 34 + 15);         // Cheekbone Width -> -1
  menu.click(608, 86 + 2 * 34 + 15);         // Cheek Shallow / Full -> 0
  menu.click(746, 86 + 3 * 34 + 15);   // Cheekbone Height -> +1
  menu.click(746, 86 + 4 * 34 + 15);   // Cheek Width -> 1
  menu.click(608, 86 + 5 * 34 + 15);         // Brow Depth -> -1
  menu.click(746, 86 + 6 * 34 + 15);   // Brow Height -> +1
  menu.click(608, 86 + 7 * 34 + 15);         // Chin Height -> -1
  menu.click(746, 86 + 8 * 34 + 15);   // Chin Depth -> +1
  menu.click(608, 86 + 9 * 34 + 15);         // Chin Width -> -1
  menu.click(746, 86 + 10 * 34 + 15);  // Jaw Width -> +1
  shot("appearance_jaw_changed");
  {
    const auto jw = menu.appearance_jaw_settings();
    std::printf("jaw sliders: cheekbone_depth=%.2f cheekbone_width=%.2f shallow_full=%.2f "
                "cheekbone_height=%.2f cheek_width=%.2f brow_depth=%.2f brow_height=%.2f "
                "chin_height=%.2f chin_depth=%.2f chin_width=%.2f jaw_width=%.2f\n",
                static_cast<double>(jw.cheekbone_depth), static_cast<double>(jw.cheekbone_width),
                static_cast<double>(jw.cheek_shallow_full),
                static_cast<double>(jw.cheekbone_height), static_cast<double>(jw.cheek_width),
                static_cast<double>(jw.brow_depth), static_cast<double>(jw.brow_height),
                static_cast<double>(jw.chin_height), static_cast<double>(jw.chin_depth),
                static_cast<double>(jw.chin_width), static_cast<double>(jw.jaw_width));
  }
  // Neck / Ears group: show the three rows and exercise each slider.
  menu.click(471, 86 + 7 * 34 + 16);  // Neck / Ears group
  shot("appearance_neck_group");
  menu.click(746, 86 + 0 * 34 + 15);  // Ear Height -> +1
  menu.click(608, 86 + 1 * 34 + 15);        // Ear Size -> -1
  menu.click(746, 86 + 2 * 34 + 15);  // Neck Thickness -> +1
  shot("appearance_neck_changed");
  {
    const auto nk = menu.appearance_neck_settings();
    std::printf("neck/ears sliders: ear_height=%.2f ear_size=%.2f neck_thickness=%.2f\n",
                static_cast<double>(nk.ear_height), static_cast<double>(nk.ear_size),
                static_cast<double>(nk.neck_thickness));
  }
  // Portrait group: show slider rows and exercise a camera/backdrop change.
  menu.click(471, 86 + 8 * 34 + 16);  // Portrait group
  shot("appearance_portrait_group");
  menu.click(698, 86 + 1 * 34 + 15);  // Turn Left / Right -> far right (+~26 deg)
  menu.click(735, 86 + 5 * 34 + 15);  // Background -> near-high index
  shot("appearance_portrait_turned");
  menu.click(746, 86 + 6 * 34 + 15);  // Expression -> maximum (0.1333 s)
  shot("appearance_portrait_expression");
  std::printf("portrait settings: pitch=%.2f yaw=%.2f distance=%.3f h=%.3f v=%.3f bg=%d expr=%.3f\n",
              menu.portrait_settings().pitch, menu.portrait_settings().yaw,
              menu.portrait_settings().distance, menu.portrait_settings().horizontal,
              menu.portrait_settings().vertical, menu.portrait_settings().background,
              menu.portrait_settings().expression);
  menu.click(471, 103);  // back to Preset group row before Next

  menu.click(779, 735);
  shot("attributes_initial");
  // Spend five points on Strength.
  for (int i = 0; i < 5; ++i) {
    menu.click(605 + 188, 154 + 6 + 14);
  }
  std::printf("attrs: str=%d dex=%d remaining=%d next=%d\n", menu.attribute_total(1),
              menu.attribute_total(2), menu.attribute_points_remaining(), menu.next_enabled());
  shot("attributes_spent");

  menu.click(779, 735);
  shot("skills_initial");
  const auto skill_groups = menu.ability_groups();
  std::printf("skills accepted=%d, first cells=%zu\n", menu.skill_points_remaining(),
              skill_groups[0].cells.size());
  // Buy the first available skill.
  for (const auto& cell : skill_groups[0].cells) {
    if (cell.available) {
      const double cx = 419 + 11 + cell.column * 66 + 21;
      const double cy = 162 + 37 + cell.chain_row * 62 + 8 + 21;
      menu.click(cx, cy);
      std::printf("bought skill %d at %.0f,%.0f (remaining %d)\n", cell.ability_id, cx, cy,
                  menu.skill_points_remaining());
      break;
    }
  }
  shot("skills_spent");

  menu.click(779, 735);
  shot("talents_initial");
  const auto talent_groups = menu.ability_groups();
  std::printf("talents points=%d groups=%zu first cells=%zu\n", menu.talent_points_remaining(),
              talent_groups[1].cells.size(), 0);
  for (int round = 0; round < 2; ++round) {
    bool bought = false;
    for (const auto& cell : menu.ability_groups()[1].cells) {
      if (cell.available) {
        // Determine group y offset from the order of groups reported by the
        // public view; use the first group so this works for the default
        // warrior (Warrior group first).
        const double cx = 419 + 11 + cell.column * 66 + 21;
        const double cy = 162 + 37 + cell.chain_row * 62 + 8 + 21;
        menu.click(cx, cy);
        std::printf("bought talent %d round %d remaining=%d\n", cell.ability_id, round,
                    menu.talent_points_remaining());
        bought = true;
        break;
      }
    }
    if (!bought) {
      break;
    }
  }
  shot("talents_spent");

  menu.click(779, 735);  // Play
  std::printf("difficulty open=%d picker=%d\n", menu.difficulty_open(), menu.difficulty_picker_open());
  shot("difficulty");
  menu.click(512, 365);  // open picker
  shot("difficulty_picker");
  menu.click(512, 365 + 31 + 26);  // second entry (Normal)
  shot("difficulty_chosen");
  menu.click(397, 443);  // OK
  std::printf("start_pending=%d name=%s\n", menu.start_pending(), menu.character_name().c_str());
  dao::ui::ChargenSelection selection;
  menu.take_selection(selection);
  std::printf("selection: race=%d class=%d bg=%d gender=%d diff=%d learned=%zu soundset=%s\n",
              selection.race_id, selection.class_id, selection.background_id, selection.gender_id,
              selection.difficulty_id, selection.learned_abilities.size(),
              selection.sound_set.c_str());
  return 0;
}
