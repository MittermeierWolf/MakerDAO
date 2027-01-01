// The game shell: a window, the real menu, and a way into the world.
//
// The menu artwork and its button rows are baked from the shipped movie by
// ``native/tools/bake_menu.py`` — the runtime has no Scaleform interpreter yet, so the
// frame is a texture and the rows come from the movie's own button clips. Everything
// else here is real: the window is SDL, focus moves with the keyboard, and the entries
// that are wired start the existing viewers in this same display.
//
//   dao-game <root> --menu <prefix> [--area <name>] [--shot out.bmp] [--frames N]

#include <SDL2/SDL.h>
#include <SDL2/SDL_vulkan.h>

#include "dao/input/keyboard.hpp"
#include "dao/render/render.hpp"
#include "dao/render/vulkan.hpp"
#include "dao/runtime/area_view.hpp"
#include "dao/content/chargen.hpp"
#include "dao/content/origins.hpp"
#include "dao/content/savegame.hpp"
#include "dao/content/talk_table.hpp"
#include "dao/platform/platform.hpp"
#include "dao/platform/video_mode.hpp"
#include "dao/ui/chargen_menu.hpp"
#include "dao/ui/font5x7.hpp"
#include "dao/ui/font_face.hpp"
#include "dao/ui/options_menu.hpp"
#include "dao/ui/save_menu.hpp"
#include "dao/ui/title_screen.hpp"
#include "viewer/chargen_backdrop.hpp"
#include "viewer/equipment.hpp"
#include "viewer/appearance.hpp"
#include "viewer/audio.hpp"
#include "viewer/player.hpp"
#include "viewer/portraits.hpp"
#include "chargen_overrides.hpp"

#include <algorithm>
#include <functional>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

struct Row {
  std::string clip;
  std::string text;
  float x = 0.0F;
  float y = 0.0F;
  float w = 0.0F;
  float h = 0.0F;
};

struct Menu {
  int stage_width = 1024;
  int stage_height = 768;
  std::vector<Row> rows;
  std::vector<std::uint8_t> pixels;  // RGBA8, stage sized
  std::vector<std::uint8_t> pixels_enabled;  // Load Game ungreyed variant
};

// The six origins, in the order the menu offers them. Their display names,
// starting areas, placeholder templates and default head presets are loaded
// from the shipped tables (background_names.gda, background_defaults.gda,
// singleplayer.cif and chargenmorphcfg.xml) by dao::content::load_origin_choices;
// only the origin identity and the story wiring that has no data table live
// here.
struct Origin {
  std::string name;
  std::string area;
  /// ``player_placeholder_<race>_<gender>`` creature template spawned as the
  /// player's visible walking body in that origin's opening area.
  std::string player;
  /// Character-creator head preset for that origin's default player.
  std::string player_morph;
  /// Origin intro cut (area-scoped cinematic played after the universal
  /// game_intro.cut; extracted from the cut resources by area/resref).
  std::string intro_cut;
  /// Creature tag whose conversation is automatically opened when gameplay
  /// starts after that origin's intro cut. The Human Noble opening is the
  /// Teyrn Bryce conversation (area AREALOAD_SPECIAL calls UT_Talk on
  /// bhn100cr_father): its line 61 cut is bhn100cs_intro and its line 62 cut is
  /// 26080, so both halves of the origin cinematic play back-to-back inside
  /// one conversation in the loaded area, with the player character appearing
  /// in the second half.
  std::string opening_talk;
  /// Optional follow-up conversation auto-started after the opening talk ends
  /// (Human Noble: Duncan's first-meeting root whose line 78 carries
  /// 25781_m.cut).
  std::string opening_talk_next;
  /// True when `intro_cut` is already played by a line of the opening
  /// conversation (do not run it as a separate --cut pass before gameplay).
  bool intro_cut_in_opening_conversation = false;
};

// ``race`` (1 dwarf, 2 elf, 3 human) and ``background`` (1 Dalish, 2
// Commoner, 3 City, 4 Magi, 5 Noble) select the row in background_defaults.gda.
struct OriginSeed {
  int race;
  int background;
  const char* fallback_name;
  const char* intro_cut;
  const char* opening_talk;
  const char* opening_talk_next;
  bool intro_cut_in_opening_conversation;
};

constexpr OriginSeed kOriginSeeds[] = {
    {3, 5, "Human Noble", "bhn100cs_intro.cut", "bhn100cr_father", "bhn100cr_duncan",
     true},
    {2, 1, "Dalish Elf", "bed100cs_intro.cut", "bed100cr_tamlen", "", true},
    {2, 3, "City Elf", "beccs_intro.cut", "bec110cr_shianni", "", false},
    {3, 4, "Mage", "bhmcs_intro.cut", "", "", false},
    {1, 5, "Dwarf Noble", "bdncs_intro.cut", "", "", false},
    {1, 2, "Dwarf Commoner", "bdccs_intro.cut", "", "", false},
};
[[nodiscard]] std::string origin_intro_cut_for_area(std::span<const Origin> origins,
                                                    std::string_view area) {
  for (const auto& origin : origins) {
    if (std::string_view(origin.area) == area && !origin.intro_cut.empty()) {
      return origin.intro_cut;
    }
  }
  return {};
}

[[nodiscard]] bool origin_intro_cut_in_opening_conversation_for_area(
    std::span<const Origin> origins, std::string_view area) {
  for (const auto& origin : origins) {
    if (std::string_view(origin.area) == area) {
      return origin.intro_cut_in_opening_conversation;
    }
  }
  return false;
}

[[nodiscard]] std::string origin_opening_talk_for_area(std::span<const Origin> origins,
                                                       std::string_view area) {
  for (const auto& origin : origins) {
    if (std::string_view(origin.area) == area && !origin.opening_talk.empty()) {
      return origin.opening_talk;
    }
  }
  return {};
}

[[nodiscard]] std::string origin_opening_talk_next_for_area(
    std::span<const Origin> origins, std::string_view area) {
  for (const auto& origin : origins) {
    if (std::string_view(origin.area) == area && !origin.opening_talk_next.empty()) {
      return origin.opening_talk_next;
    }
  }
  return {};
}

enum class Screen { Menu, Origins, Chargen, SaveSelect, Options };

/// Localized labels for the save/load screen, read from the shipped talk
/// tables (never invented).  Core labels live in core_en-us.tlk; module
/// strings fall back to singleplayer_en-us.tlk.
struct MenuStrings {
  std::vector<dao::content::TalkTable> tables;

  void load(const std::filesystem::path& root) {
    const std::filesystem::path candidates[] = {
        root / "packages" / "core" / "data" / "talktables" / "core_en-us.tlk",
        root / "modules" / "single player" / "data" / "talktables" /
            "singleplayer_en-us.tlk",
        root / "packages" / "core_ep1" / "data" / "talktables" / "core_ep1_en-us.tlk",
    };
    for (const auto& candidate : candidates) {
      if (!std::filesystem::is_regular_file(candidate)) {
        continue;
      }
      try {
        tables.push_back(dao::content::read_talk_table(candidate));
      } catch (const std::exception&) {
        // A missing/corrupt locale table leaves the English fallback strings.
      }
    }
  }

  std::string lookup(std::uint32_t strref, std::string_view fallback) const {
    for (const auto& table : tables) {
      if (const auto text = table.lookup(strref)) {
        std::string cleaned = *text;
        while (!cleaned.empty() && (cleaned.back() == '\0' || cleaned.back() == '\r' ||
                                    cleaned.back() == '\n')) {
          cleaned.pop_back();
        }
        if (!cleaned.empty()) {
          return cleaned;
        }
      }
    }
    return std::string(fallback);
  }
};

bool read_rows(const std::filesystem::path& path, Menu& menu) {
  std::ifstream handle(path);
  if (!handle) {
    std::fprintf(stderr, "dao-game: cannot read %s\n", path.string().c_str());
    return false;
  }
  std::string line;
  while (std::getline(handle, line)) {
    if (line.empty()) {
      continue;
    }
    std::istringstream fields(line);
    std::string kind;
    std::getline(fields, kind, '|');
    if (kind == "stage") {
      std::string width;
      std::string height;
      std::getline(fields, width, '|');
      std::getline(fields, height, '|');
      menu.stage_width = std::stoi(width);
      menu.stage_height = std::stoi(height);
      continue;
    }
    Row row;
    row.clip = kind;
    std::string value;
    std::getline(fields, row.text, '|');
    std::getline(fields, value, '|');
    row.x = std::stof(value);
    std::getline(fields, value, '|');
    row.y = std::stof(value);
    std::getline(fields, value, '|');
    row.w = std::stof(value);
    std::getline(fields, value, '|');
    row.h = std::stof(value);
    menu.rows.push_back(row);
  }
  return !menu.rows.empty();
}

bool read_pixels(const std::filesystem::path& path, Menu& menu) {
  std::ifstream handle(path, std::ios::binary);
  if (!handle) {
    std::fprintf(stderr, "dao-game: cannot read %s\n", path.string().c_str());
    return false;
  }
  std::streamsize expected =
      static_cast<std::streamsize>(menu.stage_width) * menu.stage_height * 4;
  menu.pixels.resize(static_cast<std::size_t>(expected));
  handle.read(reinterpret_cast<char*>(menu.pixels.data()), expected);
  if (handle.gcount() != expected) {
    std::fprintf(stderr, "dao-game: %s is %lld bytes, expected %lld\n",
                 path.string().c_str(), static_cast<long long>(handle.gcount()),
                 static_cast<long long>(expected));
    return false;
  }
  return true;
}

void read_optional_pixels(const std::filesystem::path& path, Menu& menu,
                          std::vector<std::uint8_t>& destination) {
  std::ifstream handle(path, std::ios::binary);
  if (!handle) {
    return;
  }
  const std::size_t expected =
      static_cast<std::size_t>(menu.stage_width) * menu.stage_height * 4;
  std::vector<std::uint8_t> bytes(expected);
  handle.read(reinterpret_cast<char*>(bytes.data()),
              static_cast<std::streamsize>(expected));
  if (handle.gcount() == static_cast<std::streamsize>(expected)) {
    destination = std::move(bytes);
  }
}

bool write_bmp(const std::uint8_t* rgba, int width, int height, const std::string& path) {
  const int row_bytes = width * 3;
  const int padded = (row_bytes + 3) & ~3;
  const int image_size = padded * height;
  std::ofstream handle(path, std::ios::binary);
  if (!handle) {
    return false;
  }
  std::uint8_t header[54] = {'B', 'M'};
  const std::uint32_t file_size = 54 + static_cast<std::uint32_t>(image_size);
  std::memcpy(header + 2, &file_size, 4);
  const std::uint32_t offset = 54;
  std::memcpy(header + 10, &offset, 4);
  const std::uint32_t dib = 40;
  std::memcpy(header + 14, &dib, 4);
  std::memcpy(header + 18, &width, 4);
  std::memcpy(header + 22, &height, 4);
  const std::uint16_t planes = 1;
  const std::uint16_t bits = 24;
  std::memcpy(header + 26, &planes, 2);
  std::memcpy(header + 28, &bits, 2);
  std::memcpy(header + 34, &image_size, 4);
  handle.write(reinterpret_cast<const char*>(header), 54);
  std::vector<std::uint8_t> line(static_cast<std::size_t>(padded), 0);
  for (int y = height - 1; y >= 0; --y) {
    for (int x = 0; x < width; ++x) {
      const std::size_t source = (static_cast<std::size_t>(y) * width + x) * 4;
      line[x * 3 + 0] = rgba[source + 2];
      line[x * 3 + 1] = rgba[source + 1];
      line[x * 3 + 2] = rgba[source + 0];
    }
    handle.write(reinterpret_cast<const char*>(line.data()), padded);
  }
  return true;
}

void fill_rect(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y, int w,
               int h, const std::uint8_t colour[4]) {
  for (int row = y; row < y + h; ++row) {
    if (row < 0 || row >= height) {
      continue;
    }
    for (int column = x; column < x + w; ++column) {
      if (column < 0 || column >= width) {
        continue;
      }
      const std::size_t index = (static_cast<std::size_t>(row) * width + column) * 4;
      for (int channel = 0; channel < 4; ++channel) {
        canvas[index + channel] = colour[channel];
      }
    }
  }
}

// The focus marks are composited on the CPU rather than with SDL draw calls: the frame
// is already a CPU image, and doing it here means ``--shot`` records exactly what the
// window shows even on the dummy video driver.
void compose(std::vector<std::uint8_t>& canvas, const Menu& menu, std::size_t focus,
             Screen screen, int origin, std::span<const Origin> origins,
             bool load_enabled = false) {
  canvas = load_enabled && !menu.pixels_enabled.empty() ? menu.pixels_enabled : menu.pixels;
  const std::uint8_t white[4] = {235, 235, 235, 255};
  const std::uint8_t gold[4] = {214, 190, 120, 255};
  const std::uint8_t dim[4] = {150, 150, 150, 255};
  const double stage_sx = menu.stage_width / 1024.0;
  const double stage_sy = menu.stage_height / 768.0;
  const auto sx = [&](double value) { return static_cast<int>(std::lround(value * stage_sx)); };
  const auto sy = [&](double value) { return static_cast<int>(std::lround(value * stage_sy)); };
  if (screen == Screen::Origins) {
    // The origin list is drawn with the runtime's own 5x7 font; the frame behind it is
    // the game's title screen, dimmed by the panel.
    const int left = sx(90.0);
    int y = sy(150.0);
    dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                               y, "CHOOSE YOUR ORIGIN", std::max(1, sx(3.0)), gold);
    y += sy(60.0);
    for (int index = 0; index < static_cast<int>(origins.size()); ++index) {
      char line[96];
      const auto& entry = origins[static_cast<std::size_t>(index)];
      std::snprintf(line, sizeof(line), "%d  %-16s %s", index + 1, entry.name.c_str(),
                    entry.area.c_str());
      dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                                 y, line, std::max(1, sx(2.0)), index == origin ? gold : dim);
      y += sy(34.0);
    }
    dao::ui::draw_text_blended(canvas.data(), menu.stage_width, menu.stage_height, left,
                               y + sy(20.0), "1-6 OR UP-DOWN SELECT   ENTER START   ESC BACK",
                               std::max(1, sx(1.0)), white);
    return;
  }
  if (focus >= menu.rows.size()) {
    return;
  }
  const Row& row = menu.rows[focus];
  const std::uint8_t bar[4] = {214, 190, 120, 255};
  const std::uint8_t underline[4] = {150, 130, 84, 255};
  fill_rect(canvas, menu.stage_width, menu.stage_height, static_cast<int>(row.x) - sx(18.0),
            static_cast<int>(row.y) + sy(2.0), sx(10.0),
            std::max(1, static_cast<int>(row.h) - sy(4.0)), bar);
  fill_rect(canvas, menu.stage_width, menu.stage_height, static_cast<int>(row.x),
            static_cast<int>(row.y + row.h), static_cast<int>(row.w), std::max(1, sy(1.0)),
            underline);
}

int menu_row_at(const Menu& menu, double sx, double sy) {
  const double margin_x = 4.0 * menu.stage_width / 1024.0;
  const double margin_y = 4.0 * menu.stage_height / 768.0;
  for (std::size_t index = 0; index < menu.rows.size(); ++index) {
    const Row& row = menu.rows[index];
    if (sx >= row.x - margin_x && sx <= row.x + row.w + margin_x &&
        sy >= row.y - margin_y && sy <= row.y + row.h + margin_y) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

struct LoadingScreen {
  int width = 1280;
  int height = 768;
  std::vector<std::uint8_t> pixels;  // RGBA8 base (hint baked), top-down
  std::vector<std::uint8_t> emblem;  // optional 319x319 straight-alpha emblem
  int emblem_x = 479;
  int emblem_y = 358;
  int emblem_width = 319;
  int emblem_height = 319;
  std::string hint;
  std::unique_ptr<dao::ui::FontFace> status_face;
};

bool read_loading_bytes(const std::filesystem::path& path, std::size_t expected,
                        std::vector<std::uint8_t>& out) {
  std::ifstream handle(path, std::ios::binary);
  if (!handle) {
    return false;
  }
  std::vector<std::uint8_t> data(expected);
  handle.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(expected));
  if (handle.gcount() != static_cast<std::streamsize>(expected)) {
    return false;
  }
  out = std::move(data);
  return true;
}

bool read_loading_image(const std::filesystem::path& prefix, LoadingScreen& loading) {
  int width = 1280;
  int height = 768;
  {
    std::ifstream stage(prefix.string() + ".stage");
    if (stage && !(stage >> width >> height)) {
      width = 1280;
      height = 768;
    }
  }
  if (width <= 0 || height <= 0) {
    return false;
  }
  const std::size_t expected =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
  std::vector<std::uint8_t> pixels;
  if (!read_loading_bytes(prefix.string() + ".rgba", expected, pixels)) {
    return false;
  }
  std::vector<std::uint8_t> base;
  if (read_loading_bytes(prefix.string() + ".base", expected, base)) {
    pixels = std::move(base);
  }
  std::vector<std::uint8_t> emblem;
  if (read_loading_bytes(prefix.string() + ".emblem",
                         static_cast<std::size_t>(loading.emblem_width) *
                             static_cast<std::size_t>(loading.emblem_height) * 4,
                         emblem)) {
    loading.emblem = std::move(emblem);
  }
  loading.width = width;
  loading.height = height;
  loading.pixels = std::move(pixels);
  return true;
}

std::vector<std::string> read_loading_hints(const std::filesystem::path& prefix) {
  std::vector<std::string> hints;
  std::ifstream handle(prefix.string() + ".hints");
  std::string line;
  while (std::getline(handle, line)) {
    if (!line.empty()) {
      hints.push_back(line);
    }
  }
  return hints;
}

std::string choose_loading_hint(const std::vector<std::string>& hints,
                                const std::string& area) {
  if (hints.empty()) {
    return {};
  }
  if (const char* override_index = std::getenv("DAO_LOADING_HINT")) {
    try {
      const long index = std::stol(override_index);
      if (index >= 0 && index < static_cast<long>(hints.size())) {
        return hints[static_cast<std::size_t>(index)];
      }
    } catch (const std::exception&) {
      // ignore malformed environment override
    }
  }
  const std::size_t index = std::hash<std::string>{}(area) % hints.size();
  return hints[index];
}

void make_fallback_loading(LoadingScreen& loading) {
  loading.width = 1280;
  loading.height = 768;
  loading.pixels.resize(static_cast<std::size_t>(loading.width) * loading.height * 4);
  for (int y = 0; y < loading.height; ++y) {
    for (int x = 0; x < loading.width; ++x) {
      const double dx = (static_cast<double>(x) - loading.width * 0.5) / (loading.width * 0.62);
      const double dy = (static_cast<double>(y) - loading.height * 0.34) / (loading.height * 0.62);
      const double distance = std::sqrt(dx * dx + dy * dy);
      const double glow = std::max(0.0, 1.0 - distance);
      const double lit = glow * glow;
      const std::uint32_t noise =
          (static_cast<std::uint32_t>(x) * 374761393U + static_cast<std::uint32_t>(y) * 668265263U) >>
          24;
      const std::size_t index = (static_cast<std::size_t>(y) * loading.width + x) * 4;
      loading.pixels[index] = static_cast<std::uint8_t>(
          std::clamp(12 + lit * 184 + noise / 8, 0.0, 255.0));
      loading.pixels[index + 1] = static_cast<std::uint8_t>(
          std::clamp(9 + lit * 146 + noise / 10, 0.0, 255.0));
      loading.pixels[index + 2] = static_cast<std::uint8_t>(
          std::clamp(7 + lit * 82 + noise / 12, 0.0, 255.0));
      loading.pixels[index + 3] = 255;
    }
  }
}

void blend_loading_pixel(std::vector<std::uint8_t>& pixels, int width, int height, int x, int y,
                         std::uint8_t red, std::uint8_t green, std::uint8_t blue,
                         double alpha) {
  if (alpha <= 0.0 || x < 0 || y < 0 || x >= width || y >= height) {
    return;
  }
  alpha = std::min(1.0, alpha);
  const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
  auto* pixel = pixels.data() + index;
  pixel[0] = static_cast<std::uint8_t>(pixel[0] * (1.0 - alpha) + red * alpha);
  pixel[1] = static_cast<std::uint8_t>(pixel[1] * (1.0 - alpha) + green * alpha);
  pixel[2] = static_cast<std::uint8_t>(pixel[2] * (1.0 - alpha) + blue * alpha);
  pixel[3] = 255;
}

void draw_loading_text(std::vector<std::uint8_t>& pixels, int width, int height,
                       const dao::ui::FontFace& face, std::string_view text, int pen_x,
                       int baseline, const std::uint8_t colour[3]) {
  const auto& atlas = face.atlas();
  int pen = pen_x;
  std::size_t cursor = 0;
  while (cursor < text.size()) {
    const auto& metric = face.glyph(dao::ui::next_utf8_codepoint(text, cursor));
    for (int row = 0; row < metric.height; ++row) {
      for (int column = 0; column < metric.width; ++column) {
        const std::size_t atlas_index =
            (static_cast<std::size_t>(metric.y + row) * atlas.width + metric.x + column) * 4;
        if (atlas_index + 3 >= atlas.rgba.size()) {
          continue;
        }
        const std::uint8_t coverage = atlas.rgba[atlas_index + 3];
        if (coverage == 0) {
          continue;
        }
        blend_loading_pixel(pixels, width, height, pen + metric.bearing_x + column,
                            baseline - metric.bearing_y + row, colour[0], colour[1], colour[2],
                            coverage / 255.0);
      }
    }
    pen += metric.advance;
  }
}

std::vector<std::string> wrap_loading_text(const dao::ui::FontFace& face,
                                           std::string_view text, int max_width) {
  std::vector<std::string> lines;
  std::string line;
  std::size_t position = 0;
  while (position < text.size()) {
    while (position < text.size() && text[position] == ' ') {
      ++position;
    }
    if (position >= text.size()) {
      break;
    }
    std::size_t end = position;
    while (end < text.size() && text[end] != ' ') {
      ++end;
    }
    const std::string word(text.substr(position, end - position));
    position = end;
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && face.text_width(candidate) > max_width) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
  }
  if (!line.empty()) {
    lines.push_back(line);
  }
  return lines;
}

std::unique_ptr<dao::ui::FontFace> load_loading_face(int pixel_height) {
  for (const char* candidate :
       {"/usr/share/fonts/noto/NotoSerif-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf"}) {
    if (std::filesystem::exists(candidate)) {
      if (auto face = dao::ui::FontFace::load(candidate, pixel_height)) {
        return face;
      }
    }
  }
  return dao::ui::FontFace::load_default(pixel_height);
}

void draw_loading_hint(LoadingScreen& loading) {
  const std::uint8_t hint_colour[3] = {24, 15, 7};
  if (auto hint_face = load_loading_face(std::clamp(loading.height / 48, 12, 28))) {
    if (!loading.hint.empty()) {
      const int max_width = static_cast<int>(loading.width * 0.56);
      const auto lines = wrap_loading_text(*hint_face, loading.hint, max_width);
      const int step = hint_face->line_height() + 4;
      int baseline = std::max(24, loading.height / 14) + hint_face->ascent();
      for (const auto& line : lines) {
        const int x = (loading.width - hint_face->text_width(line)) / 2;
        draw_loading_text(loading.pixels, loading.width, loading.height, *hint_face, line, x,
                          baseline, hint_colour);
        baseline += step;
      }
    }
  } else if (!loading.hint.empty()) {
    // No FreeType: keep the screen usable with the project's bitmap fallback font.
    const int scale = std::max(1, loading.height / 480);
    std::size_t position = 0;
    int y = std::max(12, loading.height / 16);
    const int max_chars = std::max(20, loading.width / (dao::ui::kGlyphAdvance * scale));
    std::uint8_t colour[4] = {hint_colour[0], hint_colour[1], hint_colour[2], 255};
    while (position < loading.hint.size()) {
      const std::size_t length =
          std::min(static_cast<std::size_t>(max_chars), loading.hint.size() - position);
      const int x = (loading.width -
                     static_cast<int>(length) * dao::ui::kGlyphAdvance * scale) /
                    2;
      dao::ui::draw_text_blended(loading.pixels.data(), loading.width, loading.height, x, y,
                                 std::string_view(loading.hint).substr(position, length), scale,
                                 colour);
      position += length;
      y += (dao::ui::kGlyphHeight + 2) * scale;
    }
  }
}

void draw_rotated_emblem(std::vector<std::uint8_t>& pixels, int width, int height,
                         const LoadingScreen& loading, double angle) {
  const int source_width = loading.emblem_width;
  const int source_height = loading.emblem_height;
  if (loading.emblem.size() != static_cast<std::size_t>(source_width) *
                                    static_cast<std::size_t>(source_height) * 4) {
    return;
  }
  const double centre_x = loading.emblem_x + source_width * 0.5;
  const double centre_y = loading.emblem_y + source_height * 0.5;
  const double cosine = std::cos(angle);
  const double sine = std::sin(angle);
  const double radius = 0.5 * std::sqrt(static_cast<double>(source_width) * source_width +
                                        static_cast<double>(source_height) * source_height) +
                        2.0;
  const int left = std::max(0, static_cast<int>(std::floor(centre_x - radius)));
  const int right = std::min(width - 1, static_cast<int>(std::ceil(centre_x + radius)));
  const int top = std::max(0, static_cast<int>(std::floor(centre_y - radius)));
  const int bottom = std::min(height - 1, static_cast<int>(std::ceil(centre_y + radius)));
  const auto sample = [&](int x, int y, double& red, double& green, double& blue,
                          double& alpha) {
    if (x < 0 || y < 0 || x >= source_width || y >= source_height) {
      red = green = blue = alpha = 0.0;
      return;
    }
    const std::size_t index =
        (static_cast<std::size_t>(y) * source_width + x) * 4;
    alpha = loading.emblem[index + 3] / 255.0;
    red = loading.emblem[index] * alpha;
    green = loading.emblem[index + 1] * alpha;
    blue = loading.emblem[index + 2] * alpha;
  };
  for (int y = top; y <= bottom; ++y) {
    for (int x = left; x <= right; ++x) {
      const double dx = static_cast<double>(x) + 0.5 - centre_x;
      const double dy = static_cast<double>(y) + 0.5 - centre_y;
      const double sx = dx * cosine + dy * sine + source_width * 0.5;
      const double sy = -dx * sine + dy * cosine + source_height * 0.5;
      if (sx < 0.0 || sy < 0.0 || sx >= source_width - 1.0 || sy >= source_height - 1.0) {
        continue;
      }
      const int ix = static_cast<int>(sx);
      const int iy = static_cast<int>(sy);
      const double fx = sx - ix;
      const double fy = sy - iy;
      double r00, g00, b00, a00, r10, g10, b10, a10;
      double r01, g01, b01, a01, r11, g11, b11, a11;
      sample(ix, iy, r00, g00, b00, a00);
      sample(ix + 1, iy, r10, g10, b10, a10);
      sample(ix, iy + 1, r01, g01, b01, a01);
      sample(ix + 1, iy + 1, r11, g11, b11, a11);
      const double w00 = (1.0 - fx) * (1.0 - fy);
      const double w10 = fx * (1.0 - fy);
      const double w01 = (1.0 - fx) * fy;
      const double w11 = fx * fy;
      const double alpha = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
      if (alpha <= 0.002) {
        continue;
      }
      const double red = (r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11) / alpha;
      const double green = (g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11) / alpha;
      const double blue = (b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11) / alpha;
      const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
      auto* pixel = pixels.data() + index;
      pixel[0] = static_cast<std::uint8_t>(pixel[0] * (1.0 - alpha) + red * alpha);
      pixel[1] = static_cast<std::uint8_t>(pixel[1] * (1.0 - alpha) + green * alpha);
      pixel[2] = static_cast<std::uint8_t>(pixel[2] * (1.0 - alpha) + blue * alpha);
      pixel[3] = 255;
    }
  }
}

void draw_loading_status(std::vector<std::uint8_t>& pixels, int width, int height,
                         const LoadingScreen& loading, std::string_view status) {
  const std::uint8_t status_colour[3] = {198, 176, 112};
  if (loading.status_face) {
    const int x = (width - loading.status_face->text_width(status)) / 2;
    const int baseline = height - height / 11 + loading.status_face->ascent();
    draw_loading_text(pixels, width, height, *loading.status_face, status, x, baseline,
                      status_colour);
    return;
  }
  const int scale = std::max(1, height / 480);
  std::uint8_t colour[4] = {status_colour[0], status_colour[1], status_colour[2], 255};
  const int x = (width - static_cast<int>(status.size()) * dao::ui::kGlyphAdvance * scale) / 2;
  dao::ui::draw_text_blended(pixels.data(), width, height, x, height - height / 9, status,
                             scale, colour);
}

std::vector<std::uint8_t> compose_loading_frame(const LoadingScreen& loading, double seconds,
                                                bool full_status) {
  std::vector<std::uint8_t> pixels = loading.pixels;
  if (!loading.emblem.empty()) {
    draw_rotated_emblem(pixels, loading.width, loading.height, loading, seconds * 0.22);
  }
  const int dots = full_status ? 3 : 1 + static_cast<int>(seconds * 2.5) % 3;
  const std::string status = "Loading" + std::string(static_cast<std::size_t>(dots), '.');
  draw_loading_status(pixels, loading.width, loading.height, loading, status);
  return pixels;
}

LoadingScreen build_loading_screen(const std::filesystem::path& prefix,
                                   const std::string& area) {
  LoadingScreen loading;
  if (!read_loading_image(prefix, loading)) {
    std::fprintf(stderr,
                 "dao-game: loading screen %s.rgba not found; using a plain placeholder "
                 "(bake it with native/tools/bake_loading.py)\n",
                 prefix.string().c_str());
    make_fallback_loading(loading);
  }
  loading.hint = choose_loading_hint(read_loading_hints(prefix), area);
  draw_loading_hint(loading);
  loading.status_face = load_loading_face(std::clamp(loading.height / 42, 10, 26));
  return loading;
}

// Presents a straight-alpha RGBA overlay (title menu, save screen, loading
// screen) through the Vulkan bridge on the shared SDL window.  Used after the
// first SDL renderer has been released: SDL's own renderer cannot be created
// or used safely after a Vulkan viewer ran (MangoHud's OpenGL hook crashes, and
// sdl2-compat corrupts renderer state when Vulkan shares the SDL window).
class VulkanOverlay {
 public:
  VulkanOverlay() = default;
  ~VulkanOverlay() { close(); }
  VulkanOverlay(const VulkanOverlay&) = delete;
  VulkanOverlay& operator=(const VulkanOverlay&) = delete;

  bool open(SDL_Window* window) {
    close();
#if defined(DAO_HAS_VULKAN)
    if (window == nullptr) {
      return false;
    }
    unsigned int extension_count = 0;
    SDL_Vulkan_GetInstanceExtensions(window, &extension_count, nullptr);
    if (extension_count == 0) {
      return false;
    }
    std::vector<const char*> extensions(extension_count);
    SDL_Vulkan_GetInstanceExtensions(window, &extension_count, extensions.data());
    target_.instance_extensions = extensions;
    target_.create_surface = [window](VkInstance instance) {
      VkSurfaceKHR surface = VK_NULL_HANDLE;
      if (!SDL_Vulkan_CreateSurface(window, instance, &surface)) {
        return static_cast<VkSurfaceKHR>(VK_NULL_HANDLE);
      }
      return surface;
    };
    backend_ = dao::render::create_vulkan_backend(&target_);
    if (!backend_) {
      target_ = {};
      return false;
    }
    texture_.mipmaps = false;
    quad_meshes_.reserve(64);
    rebuild_mesh(1.0F, 1.0F);
    return true;
#else
    static_cast<void>(window);
    return false;
#endif
  }

  void close() {
    backend_.reset();
    mesh_ = {};
    quad_meshes_.clear();
    texture_ = {};
    window_ = nullptr;
    letterbox_aspect = 0.0F;
  }

  [[nodiscard]] bool ready() const { return backend_ != nullptr; }

  void set_image(const std::vector<std::uint8_t>& pixels, int width, int height) {
    if (width <= 0 || height <= 0 ||
        pixels.size() < static_cast<std::size_t>(width) * height * 4) {
      return;
    }
    texture_.width = width;
    texture_.height = height;
    texture_.rgba = pixels;
    ++texture_.revision;
  }

  void set_image(std::vector<std::uint8_t>&& pixels, int width, int height) {
    if (width <= 0 || height <= 0 ||
        pixels.size() < static_cast<std::size_t>(width) * height * 4) {
      return;
    }
    texture_.width = width;
    texture_.height = height;
    texture_.rgba = std::move(pixels);
    ++texture_.revision;
  }

  bool present(SDL_Window* window, int content_width, int content_height, bool letterbox) {
#if defined(DAO_HAS_VULKAN)
    if (backend_ == nullptr || window == nullptr || texture_.rgba.empty()) {
      return false;
    }
    int drawable_width = 0;
    int drawable_height = 0;
    SDL_Vulkan_GetDrawableSize(window, &drawable_width, &drawable_height);
    if (drawable_width <= 0 || drawable_height <= 0) {
      SDL_GetWindowSize(window, &drawable_width, &drawable_height);
    }
    if (drawable_width <= 0 || drawable_height <= 0) {
      return false;
    }
    if (!logged_present_ && std::getenv("DAO_TRACE_VIEWER") != nullptr) {
      logged_present_ = true;
      int ww = 0;
      int wh = 0;
      int wx = 0;
      int wy = 0;
      SDL_GetWindowSize(window, &ww, &wh);
      SDL_GetWindowPosition(window, &wx, &wy);
      std::printf("dao-game: overlay present drawable=%dx%d window=%dx%d at=%d,%d\n",
                  drawable_width, drawable_height, ww, wh, wx, wy);
      std::fflush(stdout);
    }
    float scale_x = 1.0F;
    float scale_y = 1.0F;
    if (letterbox && content_width > 0 && content_height > 0) {
      const float content_aspect = static_cast<float>(content_width) / content_height;
      const float window_aspect = static_cast<float>(drawable_width) / drawable_height;
      const float ratio = letterbox_aspect > 0.0F ? letterbox_aspect : content_aspect;
      if (window_aspect > ratio) {
        scale_x = ratio / window_aspect;
      } else {
        scale_y = window_aspect / ratio;
      }
    }
    if (scale_x != mesh_scale_x_ || scale_y != mesh_scale_y_) {
      rebuild_mesh(scale_x, scale_y);
      mesh_scale_x_ = scale_x;
      mesh_scale_y_ = scale_y;
    }
    backend_->mark_dynamic(mesh_);
    backend_->begin_frame(drawable_width, drawable_height, dao::render::Color{0, 0, 0, 255});
    dao::render::DrawItem item;
    item.mesh = &mesh_;
    item.texture = &texture_;
    item.lit = false;
    item.blend = dao::render::Blend::Alpha;
    item.depth_test = false;
    item.tint[0] = 1.0F;
    item.tint[1] = 1.0F;
    item.tint[2] = 1.0F;
    item.tint[3] = 1.0F;
    backend_->draw(item);
    backend_->resolve();
    return true;
#else
    static_cast<void>(window);
    static_cast<void>(content_width);
    static_cast<void>(content_height);
    static_cast<void>(letterbox);
    return false;
#endif
  }

  void preload_textures(const std::vector<const dao::render::Texture*>& textures) {
#if defined(DAO_HAS_VULKAN)
    if (backend_ == nullptr) return;
    for (const auto* texture : textures) {
      if (texture != nullptr) {
        backend_->preload_texture(*texture);
      }
    }
#else
    static_cast<void>(textures);
#endif
  }

  bool present_quads(SDL_Window* window, const std::vector<dao::ui::TitleQuad>& quads,
                     int content_width, int content_height, bool letterbox) {
    return present_quads_with_scene(window, quads, content_width, content_height, letterbox, {});
  }

  /// Like present_quads, but runs ``scene_draw`` on the framebuffer after
  /// begin_frame and before the 2D quads: lets a Vulkan scene (chargen stage)
  /// share the swapchain frame with the UI overlay without CPU readback.
  bool present_quads_with_scene(
      SDL_Window* window, const std::vector<dao::ui::TitleQuad>& quads, int content_width,
      int content_height, bool letterbox,
      const std::function<void(dao::render::Backend&, int, int)>& scene_draw) {
#if defined(DAO_HAS_VULKAN)
    if (backend_ == nullptr || window == nullptr || quads.empty() || content_width <= 0 ||
        content_height <= 0) {
      return false;
    }
    int drawable_width = 0;
    int drawable_height = 0;
    SDL_Vulkan_GetDrawableSize(window, &drawable_width, &drawable_height);
    if (drawable_width <= 0 || drawable_height <= 0) {
      SDL_GetWindowSize(window, &drawable_width, &drawable_height);
    }
    if (drawable_width <= 0 || drawable_height <= 0) {
      return false;
    }
    float scale_x = 1.0F;
    float scale_y = 1.0F;
    if (letterbox) {
      const float content_aspect = static_cast<float>(content_width) / content_height;
      const float window_aspect = static_cast<float>(drawable_width) / drawable_height;
      const float ratio = letterbox_aspect > 0.0F ? letterbox_aspect : content_aspect;
      if (window_aspect > ratio) {
        scale_x = ratio / window_aspect;
      } else {
        scale_y = window_aspect / ratio;
      }
    }
    if (quad_meshes_.size() < quads.size()) {
      quad_meshes_.resize(quads.size());
    }
    const auto to_ndc = [&](float px, float py, float& nx, float& ny) {
      nx = (px / static_cast<float>(content_width) * 2.0F - 1.0F) * scale_x;
      ny = (1.0F - py / static_cast<float>(content_height) * 2.0F) * scale_y;
    };
    for (std::size_t index = 0; index < quads.size(); ++index) {
      const dao::ui::TitleQuad& quad = quads[index];
      dao::render::MeshData& mesh = quad_meshes_[index];
      mesh = {};
      mesh.vertices.resize(4);
      mesh.indices = {0, 1, 2, 2, 1, 3};
      for (int corner = 0; corner < 4; ++corner) {
        dao::render::Vertex vertex;
        to_ndc(quad.corners[corner][0], quad.corners[corner][1], vertex.px, vertex.py);
        vertex.pz = 0.0F;
        vertex.nz = 1.0F;
        vertex.u = quad.uv[corner][0];
        vertex.v = quad.uv[corner][1];
        mesh.vertices[static_cast<std::size_t>(corner)] = vertex;
      }
      backend_->mark_dynamic(mesh);
    }
    // The 3D chargen stage shares this frame with the 2D UI quads: turn on the
    // engine post chain (HDR scene + bloom + calibrated display curve) only
    // when a scene callback is present; menus stay on the legacy 2D path.
    dao::render::RenderSettings settings;
    if (scene_draw) {
      settings.post_process = true;
      settings.framebuffer_effects = true;
      settings.gamma = 0.5F;
    }
    backend_->set_render_settings(settings);
    backend_->begin_frame(drawable_width, drawable_height, dao::render::Color{0, 0, 0, 255});
    if (scene_draw) {
      scene_draw(*backend_, drawable_width, drawable_height);
    }
    for (std::size_t index = 0; index < quads.size(); ++index) {
      const dao::ui::TitleQuad& quad = quads[index];
      if (quad.texture == nullptr) {
        continue;
      }
      dao::render::DrawItem item;
      item.mesh = &quad_meshes_[index];
      item.texture = quad.texture;
      item.lit = false;
      item.blend = quad.multiply ? dao::render::Blend::Multiply : dao::render::Blend::Alpha;
      item.depth_test = false;
      item.tint[0] = quad.tint[0];
      item.tint[1] = quad.tint[1];
      item.tint[2] = quad.tint[2];
      item.tint[3] = 1.0F;
      item.colour = {255, 255, 255,
                     static_cast<std::uint8_t>(std::clamp(std::lround(quad.alpha * 255.0F),
                                                          0L, 255L))};
      backend_->draw(item);
    }
    backend_->resolve();
    return true;
#else
    static_cast<void>(window);
    static_cast<void>(quads);
    static_cast<void>(content_width);
    static_cast<void>(content_height);
    static_cast<void>(letterbox);
    static_cast<void>(scene_draw);
    return false;
#endif
  }

  void set_aspect_override(float aspect) { letterbox_aspect = aspect; }

 private:
  void rebuild_mesh(float scale_x, float scale_y) {
    mesh_ = {};
    const float positions[4][2] = {{-scale_x, scale_y},
                                   {scale_x, scale_y},
                                   {-scale_x, -scale_y},
                                   {scale_x, -scale_y}};
    const float uvs[4][2] = {{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}};
    for (int index = 0; index < 4; ++index) {
      dao::render::Vertex vertex;
      vertex.px = positions[index][0];
      vertex.py = positions[index][1];
      vertex.pz = 0.0F;
      vertex.nz = 1.0F;
      vertex.u = uvs[index][0];
      vertex.v = uvs[index][1];
      mesh_.vertices.push_back(vertex);
    }
    mesh_.indices = {0, 1, 2, 2, 1, 3};
  }

  dao::render::WindowTarget target_;
  std::unique_ptr<dao::render::Backend> backend_;
  dao::render::MeshData mesh_;
  std::vector<dao::render::MeshData> quad_meshes_;
  dao::render::Texture texture_;
  SDL_Window* window_ = nullptr;
  float mesh_scale_x_ = 0.0F;
  float mesh_scale_y_ = 0.0F;
  float letterbox_aspect = 0.0F;
  bool logged_present_ = false;
};

int run_area_with_loading(SDL_Window* window, bool prefer_vulkan,
                          const LoadingScreen& loading, std::vector<std::string> arguments,
                          dao::runtime::AreaTransitionOutcome* transition) {
  std::vector<char*> argv;
  argv.reserve(arguments.size());
  for (auto& argument : arguments) {
    argv.push_back(argument.data());
  }
  dao::runtime::LoadingHandoff handoff;
  auto task = dao::runtime::run_area_view(static_cast<int>(argv.size()), argv.data(), window,
                                          &handoff, transition);
  const bool trace = std::getenv("DAO_TRACE_VIEWER") != nullptr;
  std::atomic<bool> worker_finished{false};
  std::thread worker([&task, &worker_finished, trace]() {
    if (trace) {
      std::printf("dao-game: worker resume start\n");
      std::fflush(stdout);
    }
    task.resume();
    if (trace) {
      std::printf("dao-game: worker resume returned\n");
      std::fflush(stdout);
    }
    worker_finished.store(true, std::memory_order_release);
  });

  if (window != nullptr) {
    SDL_SetWindowTitle(window, "Dragon Age: Origins");
  }
  // GPU viewers present through Vulkan, and SDL renderers/windows cannot be
  // reused after that; render the loading screen through the same Vulkan
  // bridge.  The software path still uses an owned SDL software renderer.
  VulkanOverlay overlay;
  if (prefer_vulkan && window != nullptr && overlay.open(window)) {
    if (trace) {
      std::printf("dao-game: loading renderer=overlay driver=vulkan overlay\n");
      std::fflush(stdout);
    }
  }
  bool owns_renderer = false;
  SDL_Renderer* renderer = nullptr;
  if (!overlay.ready() && window != nullptr) {
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    owns_renderer = renderer != nullptr;
    if (trace) {
      SDL_RendererInfo renderer_info{};
      const char* renderer_name = "none";
      if (renderer != nullptr && SDL_GetRendererInfo(renderer, &renderer_info) == 0 &&
          renderer_info.name != nullptr) {
        renderer_name = renderer_info.name;
      }
      std::printf("dao-game: loading renderer=%p driver=%s err='%s'\n",
                  static_cast<void*>(renderer), renderer_name,
                  renderer != nullptr ? "" : SDL_GetError());
      std::fflush(stdout);
    }
  }
  if (renderer != nullptr) {
    SDL_RenderSetLogicalSize(renderer, 0, 0);
  }
  int output_width = loading.width;
  int output_height = loading.height;
  if (renderer != nullptr &&
      (SDL_GetRendererOutputSize(renderer, &output_width, &output_height) != 0 ||
       output_width <= 0 || output_height <= 0)) {
    output_width = loading.width;
    output_height = loading.height;
  }
  SDL_Texture* texture =
      renderer != nullptr
          ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                              SDL_TEXTUREACCESS_STREAMING, loading.width, loading.height)
          : nullptr;
  bool quit_requested = false;
  int loading_frames = 0;
  const auto started = std::chrono::steady_clock::now();
  while (!handoff.scene_ready.load(std::memory_order_acquire) &&
         !worker_finished.load(std::memory_order_acquire)) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) {
        quit_requested = true;
      }
    }
    if (overlay.ready()) {
      const double seconds =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
      auto frame = compose_loading_frame(loading, seconds, false);
      overlay.set_image(std::move(frame), loading.width, loading.height);
      overlay.present(window, loading.width, loading.height, false);
      ++loading_frames;
    } else if (renderer != nullptr && texture != nullptr) {
      const double seconds =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
      const auto frame = compose_loading_frame(loading, seconds, false);
      SDL_UpdateTexture(texture, nullptr, frame.data(), loading.width * 4);
      SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
      SDL_RenderClear(renderer);
      SDL_Rect destination{0, 0, output_width, output_height};
      SDL_RenderCopy(renderer, texture, nullptr, &destination);
      SDL_RenderPresent(renderer);
      ++loading_frames;
    }
    SDL_Delay(16);
  }
  const double loading_seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::printf("dao-game: loading screen animated %d frame(s) over %.0f ms while the area loaded\n",
              loading_frames, loading_seconds * 1000.0);
  std::fflush(stdout);
  overlay.close();
  if (texture != nullptr) {
    SDL_DestroyTexture(texture);
  }
  if (owns_renderer && renderer != nullptr) {
    SDL_DestroyRenderer(renderer);
  }
  worker.join();
  if (task.done()) {
    return task.result();
  }
  if (quit_requested) {
    return 0;
  }
  task.resume();
  return task.result();
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr,
                 "usage: dao-game <root> --menu <prefix> [--width W] [--height H] "
                 "[--fullscreen] [--area <name>] [--software] [--shot out.bmp] "
                 "[--loading <prefix>] [--loading-shot out.bmp] [--frames N]\n");
    return 2;
  }
  const std::filesystem::path root = argv[1];
  std::filesystem::path menu_prefix;
  std::string area;
  std::string player;
  std::string player_morph;
  bool area_override = false;
  std::string shot;
  std::filesystem::path loading_prefix;
  std::string loading_shot;
  std::filesystem::path viewer;
  std::filesystem::path direct_save;
  std::filesystem::path documents_dir;
  int frames = 0;
  bool dry_run = false;
  bool activate = false;
  int pick = 0;
  bool load_menu = false;
  std::string focus_clip;
  // Window size for the menu and for the area viewer it launches. 1024x768 is the movie's
  // own size, not a sensible window on a modern display.
  int width = 1920;
  int height = 1080;
  bool fullscreen = false;
  // GPU by default: the software path rasterises on the CPU, which is the difference
  // between a quiet machine and a hot one. ``--software`` forces the CPU renderer.
  bool gpu = true;
  for (int index = 2; index < argc; ++index) {
    const std::string_view argument = argv[index];
    if (argument == "--menu" && index + 1 < argc) {
      menu_prefix = argv[++index];
    } else if (argument == "--area" && index + 1 < argc) {
      area = argv[++index];
      area_override = true;
    } else if (argument == "--shot" && index + 1 < argc) {
      shot = argv[++index];
    } else if (argument == "--loading" && index + 1 < argc) {
      loading_prefix = argv[++index];
    } else if (argument == "--loading-shot" && index + 1 < argc) {
      loading_shot = argv[++index];
    } else if (argument == "--frames" && index + 1 < argc) {
      frames = std::stoi(argv[++index]);
    } else if (argument == "--gpu") {
      gpu = true;
    } else if (argument == "--software") {
      gpu = false;
    } else if (argument == "--viewer" && index + 1 < argc) {
      viewer = argv[++index];  // explicit path to dao-area-view
    } else if (argument == "--load-save" && index + 1 < argc) {
      direct_save = argv[++index];
    } else if (argument == "--documents" && index + 1 < argc) {
      documents_dir = argv[++index];
    } else if (argument == "--dry-run") {
      dry_run = true;  // print what New Game would launch, do not start it
    } else if (argument == "--activate") {
      activate = true;  // press Enter once, so the menu path can be tested
    } else if (argument == "--pick" && index + 1 < argc) {
      pick = std::stoi(argv[++index]);  // Enter, digit, Enter: exercise the picker
    } else if (argument == "--load-menu") {
      load_menu = true;  // start on the save-select screen (headless testing)
    } else if (argument == "--focus" && index + 1 < argc) {
      focus_clip = argv[++index];  // choose a menu row by clip name for headless tests
    } else if (argument == "--width" && index + 1 < argc) {
      width = std::stoi(argv[++index]);
    } else if (argument == "--height" && index + 1 < argc) {
      height = std::stoi(argv[++index]);
    } else if (argument == "--fullscreen") {
      fullscreen = true;
    } else {
      std::fprintf(stderr, "dao-game: unknown argument %s\n", argv[index]);
      return 2;
    }
  }
  if (menu_prefix.empty()) {
    std::fprintf(stderr, "dao-game: --menu <prefix> is required\n");
    return 2;
  }
  // An unset shell variable expands to an empty argument, and then the menu loads from its
  // baked frames while the area fails later with "no install root given". Say it here.
  if (root.empty() || !std::filesystem::is_directory(root)) {
    std::fprintf(stderr,
                 "dao-game: no install root given; pass the Dragon Age install directory as "
                 "the first argument (fish: `set ROOT '/path/to/Dragon Age Ultimate "
                 "Edition'`, then `dao-game \"$ROOT\" ...`)\n");
    return 2;
  }
  MenuStrings menu_strings;
  menu_strings.load(root);
  std::vector<Origin> origins;
  dao::ui::ChargenMenu chargen_menu;
  bool chargen_ready = false;
  std::unique_ptr<dao::content::ResourceManager> chargen_portrait_manager;
  std::optional<AppearanceTable> chargen_portrait_appearances;
  std::unique_ptr<dao::world::VariationTables> chargen_portrait_tables;
  try {
    const dao::content::ResourceManager manager(root);
    std::vector<dao::content::OriginLoadRequest> requests;
    requests.reserve(sizeof(kOriginSeeds) / sizeof(kOriginSeeds[0]));
    for (const auto& seed : kOriginSeeds) {
      requests.push_back({seed.race, seed.background, seed.fallback_name});
    }
    const auto choices = dao::content::load_origin_choices(
        root, manager, requests,
        [&menu_strings](std::uint32_t strref, std::string_view fallback) {
          return menu_strings.lookup(strref, fallback);
        });
    origins.reserve(choices.size());
    for (std::size_t index = 0; index < choices.size(); ++index) {
      const auto& choice = choices[index];
      const auto& seed = kOriginSeeds[index];
      Origin origin;
      origin.name = choice.name;
      origin.area = choice.area;
      origin.player = choice.player;
      origin.player_morph = choice.player_morph;
      origin.intro_cut = seed.intro_cut;
      origin.opening_talk = seed.opening_talk;
      origin.opening_talk_next = seed.opening_talk_next;
      origin.intro_cut_in_opening_conversation = seed.intro_cut_in_opening_conversation;
      std::printf("dao-game: origin %s -> area %s (template %s, morph %s)\n",
                  origin.name.c_str(), origin.area.c_str(), origin.player.c_str(),
                  origin.player_morph.c_str());
      origins.push_back(std::move(origin));
    }
    try {
      auto chargen_data = dao::content::load_chargen_data(
          manager, [&menu_strings](std::uint32_t strref, std::string_view fallback) {
            return menu_strings.lookup(strref, fallback);
          });
      chargen_menu.set_data(std::move(chargen_data));
      chargen_ready = chargen_menu.load_art(menu_prefix.parent_path());
      try {
        auto portrait_manager = std::make_unique<dao::content::ResourceManager>(root);
        const auto appearance_resolution = portrait_manager->resolve("apr_base.gda");
        if (!appearance_resolution.missing()) {
          chargen_portrait_appearances = AppearanceTable::parse(
              portrait_manager->read_resolution(appearance_resolution), "apr_base.gda");
          chargen_portrait_tables =
              std::make_unique<dao::world::VariationTables>(*portrait_manager);
          chargen_portrait_manager = std::move(portrait_manager);
        }
      } catch (const std::exception& error) {
        std::fprintf(stderr, "dao-game: chargen portrait tables unavailable: %s\n",
                     error.what());
      }
      if (!chargen_ready) {
        std::fprintf(stderr,
                     "dao-game: character generation art missing in %s (run "
                     "bake_chargen_menu.py); falling back to the origin picker\n",
                     menu_prefix.parent_path().string().c_str());
      }
    } catch (const std::exception& error) {
      std::fprintf(stderr, "dao-game: cannot load character generation data: %s\n",
                   error.what());
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "dao-game: cannot load origins from game data: %s\n", error.what());
    return 1;
  }
  std::fflush(stdout);
  if (origins.empty()) {
    std::fprintf(stderr, "dao-game: origin table is empty\n");
    return 1;
  }
  if (!area_override) {
    area = origins[0].area;
  }
  player = origins[0].player;
  player_morph = origins[0].player_morph;
  const int origin_count = static_cast<int>(origins.size());
  if (viewer.empty()) {
    const std::string_view argv0 = argv[0] != nullptr ? std::string_view(argv[0])
                                                      : std::string_view();
    viewer = dao::platform::sibling_executable(argv0, "dao-area-view");
  }
  std::printf("dao-game: viewer %s (in-process)\n", viewer.string().c_str());
  if (loading_prefix.empty()) {
    loading_prefix = menu_prefix.parent_path() / "loading";
  }
  if (!loading_shot.empty()) {
    LoadingScreen loading = build_loading_screen(loading_prefix, area);
    const auto pixels = compose_loading_frame(loading, 0.8, true);
    if (!write_bmp(pixels.data(), loading.width, loading.height, loading_shot)) {
      std::fprintf(stderr, "dao-game: cannot write %s\n", loading_shot.c_str());
      return 1;
    }
    std::printf("dao-game: wrote loading screen %s (%dx%d)\n", loading_shot.c_str(),
                loading.width, loading.height);
    return 0;
  }

  // The viewer takes the root and an area; quoting every part keeps paths with spaces
  // (the install path has two) intact through the shell. The origin's placeholder
  // creature template becomes the player's visible walking body.
  // Saves live under Characters/<character>/Saves/<slot>.  A new game is a
  // new character, so never attach its saves to a character folder that
  // already exists (Hero, Hero2, Hero3, ...).
  const auto allocate_character_folder = [&]() -> std::string {
    const auto documents = documents_dir.empty() ? dao::content::portable_documents_root()
                                                 : std::filesystem::path(documents_dir);
    for (int index = 1; index < 100000; ++index) {
      const std::string candidate =
          index == 1 ? std::string("Hero") : "Hero" + std::to_string(index);
      std::error_code error;
      if (!std::filesystem::exists(documents / "Characters" / candidate, error)) {
        return candidate;
      }
    }
    return "Hero";
  };
  const auto character_folder_from_path = [](const std::string& path) -> std::string {
    const auto parts = std::filesystem::path(path).lexically_normal();
    bool next = false;
    for (const auto& part : parts) {
      if (next) {
        return part.string();
      }
      if (part == "Characters") {
        next = true;
      }
    }
    return std::string();
  };
  const auto launch_command = [&](const std::string& target, const std::string& player_template,
                                  const std::string& morph, const std::string& save_path,
                                  const std::string& character, const std::string& session_state,
                                  const std::string& hero_gender, const std::string& hero_race,
                                  const std::string& hero_class, const std::string& hero_name,
                                  const std::string& hero_background,
                                  const std::vector<std::string>& hero_properties,
                                  const std::vector<std::string>& hero_abilities,
                                  const std::string& hero_sound_set,
                                  const std::string& hero_portrait,
                                  const std::string& hero_difficulty,
                                  const std::string& hero_morph,
                                  const std::string& hero_morph_blob, bool new_game) {
    std::vector<std::string> parts = {viewer.string(), root.string()};
    if (!save_path.empty()) {
      parts.push_back("--load-save");
      parts.push_back(save_path);
    } else {
      parts.push_back("--area");
      parts.push_back(target);
      parts.push_back("--player");
      parts.push_back(player_template);
    }
    if (new_game && save_path.empty()) {
      parts.push_back("--play-cut-requests");
      const std::string origin_cut = origin_intro_cut_for_area(origins, target);
      const bool cut_in_conversation = origin_intro_cut_in_opening_conversation_for_area(
          origins, target);
      if (!origin_cut.empty() && !cut_in_conversation) {
        parts.push_back("--queue-cut");
        parts.push_back(origin_cut);
      }
      const std::string opening_talk = origin_opening_talk_for_area(origins, target);
      if (!opening_talk.empty()) {
        parts.push_back("--opening-talk");
        parts.push_back(opening_talk);
        const std::string opening_talk_next = origin_opening_talk_next_for_area(origins, target);
        if (!opening_talk_next.empty()) {
          parts.push_back("--opening-talk-next");
          parts.push_back(opening_talk_next);
        }
      }
    }
    if (!documents_dir.empty()) {
      parts.push_back("--documents");
      parts.push_back(documents_dir.string());
    }
    if (!session_state.empty()) {
      parts.push_back("--session-state");
      parts.push_back(session_state);
    }
    if (!character.empty()) {
      parts.push_back("--character");
      parts.push_back(character);
    }
    parts.insert(parts.end(), {"--rooms", "--props", "--interactive", "--walk", "--width",
                               std::to_string(width), "--height", std::to_string(height)});
    if (!morph.empty()) {
      parts.push_back("--player-morph");
      parts.push_back(morph);
    }
    if (!hero_gender.empty()) {
      parts.push_back("--hero-gender");
      parts.push_back(hero_gender);
    }
    if (!hero_race.empty()) {
      parts.push_back("--hero-race");
      parts.push_back(hero_race);
    }
    if (!hero_class.empty()) {
      parts.push_back("--hero-class");
      parts.push_back(hero_class);
    }
    if (!hero_name.empty()) {
      parts.push_back("--hero-name");
      parts.push_back(hero_name);
    }
    if (!hero_background.empty()) {
      parts.push_back("--hero-background");
      parts.push_back(hero_background);
    }
    for (const auto& property : hero_properties) {
      parts.push_back("--hero-property");
      parts.push_back(property);
    }
    for (const auto& ability : hero_abilities) {
      parts.push_back("--hero-ability");
      parts.push_back(ability);
    }
    if (!hero_sound_set.empty()) {
      parts.push_back("--hero-sound-set");
      parts.push_back(hero_sound_set);
    }
    if (!hero_portrait.empty()) {
      parts.push_back("--hero-portrait");
      parts.push_back(hero_portrait);
    }
    if (!hero_difficulty.empty()) {
      parts.push_back("--hero-difficulty");
      parts.push_back(hero_difficulty);
    }
    if (!hero_morph.empty()) {
      parts.push_back("--hero-morph");
      parts.push_back(hero_morph);
    }
    if (!hero_morph_blob.empty()) {
      parts.push_back("--hero-morph-blob");
      parts.push_back(hero_morph_blob);
    }
    if (gpu) {
      // Vulkan presents straight to the swapchain and vsync paces the loop; the
      // software path has to be paced by hand (see --fps in dao-area-view).
      parts.push_back("--present");
    }
    std::string line;
    for (const std::string& part : parts) {
      line += '"';
      line += part;
      line += "\" ";
    }
    return line;
  };

  SDL_Window* window = nullptr;
  // Runs the viewer in-process and, when the GPU window cannot be created (driver,
  // compositor, no Vulkan), retries once on the software renderer instead of leaving the
  // player with nothing. ``dry_run`` only prints the equivalent standalone command.
  const auto run_viewer = [&](SDL_Window*& target_window,
                              const std::string& target,
                              const std::string& player_template, const std::string& morph,
                              const std::string& save_path, const std::string& character,
                              const std::string& hero_gender, const std::string& hero_race,
                              const std::string& hero_class, const std::string& hero_name,
                              const std::string& hero_background,
                              const std::vector<std::string>& hero_properties,
                              const std::vector<std::string>& hero_abilities,
                              const std::string& hero_sound_set,
                              const std::string& hero_portrait,
                              const std::string& hero_difficulty,
                              const std::string& hero_morph,
                              const std::string& hero_morph_blob, bool new_game) -> bool {
    std::string session_state_path;
    if (new_game && save_path.empty() && !character.empty()) {
      const auto documents = documents_dir.empty() ? dao::content::portable_documents_root()
                                                   : std::filesystem::path(documents_dir);
      session_state_path =
          (documents / "Characters" / character / "new_game_state.dat").string();
    }
    if (dry_run) {
      const std::string line =
          launch_command(target, player_template, morph, save_path, character,
                         session_state_path, hero_gender, hero_race, hero_class, hero_name,
                         hero_background, hero_properties, hero_abilities, hero_sound_set,
                         hero_portrait, hero_difficulty, hero_morph, hero_morph_blob,
                         new_game);
      std::printf("dao-game: would run %s\n", line.c_str());
      std::fflush(stdout);
      return false;
    }
    std::string next_area = target;
    std::string next_waypoint;
    std::string next_save = save_path;
    std::string next_character = character;
    const bool trace = std::getenv("DAO_TRACE_VIEWER") != nullptr;
    bool first_gameplay_pass = true;
    for (;;) {
      if (trace) {
        std::printf("dao-game: run_viewer loop area='%s' save='%s'\n", next_area.c_str(),
                    next_save.c_str());
        std::fflush(stdout);
      }
      LoadingScreen loading = build_loading_screen(loading_prefix, next_area);
      if (trace) {
        std::printf("dao-game: loading screen built (%dx%d)\n", loading.width, loading.height);
        std::fflush(stdout);
      }
      const auto invoke = [&](bool use_gpu, int& status,
                              dao::runtime::AreaTransitionOutcome& transition,
                              const std::string& cut_name = std::string()) {
        std::vector<std::string> arguments;
        arguments.push_back(viewer.string());
        arguments.push_back(root.string());
        if (!cut_name.empty()) {
          // Standalone cutscene pass (new-game intro).  --cut-once exits when
          // the cut reaches its RunTime instead of looping it.
          arguments.push_back("--area");
          arguments.push_back(next_area);
          arguments.push_back("--cut");
          arguments.push_back(cut_name);
          if (cut_name == "game_intro.cut") {
            // The universal intro is a movie/camera-only cut with no mapped
            // area actors: do not spend the loading-screen time on the whole
            // area's creatures, props and rooms behind it.
            arguments.push_back("--creatures-only");
            arguments.push_back("--limit");
            arguments.push_back("0");
          }
          arguments.push_back("--interactive");
          arguments.push_back("--cut-once");
          if (!player_template.empty()) {
            arguments.push_back("--player");
            arguments.push_back(player_template);
          }
          if (!morph.empty()) {
            arguments.push_back("--player-morph");
            arguments.push_back(morph);
          }
        } else if (!next_save.empty()) {
          arguments.push_back("--load-save");
          arguments.push_back(next_save);
        } else {
          arguments.push_back("--area");
          arguments.push_back(next_area);
          if (!next_waypoint.empty()) {
            arguments.push_back("--waypoint");
            arguments.push_back(next_waypoint);
          }
          arguments.push_back("--player");
          arguments.push_back(player_template);
        }
        if (!hero_gender.empty()) {
          arguments.push_back("--hero-gender");
          arguments.push_back(hero_gender);
        }
        if (!hero_race.empty()) {
          arguments.push_back("--hero-race");
          arguments.push_back(hero_race);
        }
        if (!hero_class.empty()) {
          arguments.push_back("--hero-class");
          arguments.push_back(hero_class);
        }
        if (!hero_name.empty()) {
          arguments.push_back("--hero-name");
          arguments.push_back(hero_name);
        }
        if (!hero_background.empty()) {
          arguments.push_back("--hero-background");
          arguments.push_back(hero_background);
        }
        for (const auto& property : hero_properties) {
          arguments.push_back("--hero-property");
          arguments.push_back(property);
        }
        for (const auto& ability : hero_abilities) {
          arguments.push_back("--hero-ability");
          arguments.push_back(ability);
        }
        if (!hero_sound_set.empty()) {
          arguments.push_back("--hero-sound-set");
          arguments.push_back(hero_sound_set);
        }
        if (!hero_portrait.empty()) {
          arguments.push_back("--hero-portrait");
          arguments.push_back(hero_portrait);
        }
        if (!hero_difficulty.empty()) {
          arguments.push_back("--hero-difficulty");
          arguments.push_back(hero_difficulty);
        }
        if (!hero_morph.empty()) {
          arguments.push_back("--hero-morph");
          arguments.push_back(hero_morph);
        }
        if (!hero_morph_blob.empty()) {
          arguments.push_back("--hero-morph-blob");
          arguments.push_back(hero_morph_blob);
        }
        if (cut_name.empty()) {
          if (!morph.empty()) {
            arguments.push_back("--player-morph");
            arguments.push_back(morph);
          }
          if (!next_character.empty()) {
            arguments.push_back("--character");
            arguments.push_back(next_character);
          }
          const bool opening_pass = first_gameplay_pass && new_game;
          if (opening_pass) {
            // Module-start (universal game_intro.cut) and area-load
            // (origin LoadCutscene) requests play inside this same loaded-area
            // pass instead of each reloading the area in a separate run.
            arguments.push_back("--play-cut-requests");
            const std::string origin_cut = origin_intro_cut_for_area(origins, next_area);
            if (!origin_cut.empty() &&
                !origin_intro_cut_in_opening_conversation_for_area(origins, next_area)) {
              // Hint for origins whose area script does not itself issue
              // LoadCutscene (e.g. Magi); deduped against script requests.
              arguments.push_back("--queue-cut");
              arguments.push_back(origin_cut);
            }
          }
          const std::string opening_talk =
              origin_opening_talk_for_area(origins, next_area);
          if (opening_pass && !opening_talk.empty()) {
            // Human Noble: the area's AREALOAD_SPECIAL opens Teyrn Bryce's
            // conversation; its line 61 cut is bhn100cs_intro and line 62 cut
            // is 26080, so both halves play in one loaded area before Duncan.
            arguments.push_back("--opening-talk");
            arguments.push_back(opening_talk);
            const std::string opening_talk_next =
                origin_opening_talk_next_for_area(origins, next_area);
            if (!opening_talk_next.empty()) {
              arguments.push_back("--opening-talk-next");
              arguments.push_back(opening_talk_next);
            }
            if (next_area == "bhn100ar_castle_cousland") {
              // bhn100cs_intro.cut (line 61 of the opening conversation) has
              // two cut-only soldier actors, CamFollowSoldier and GatesSoldier,
              // whose CutsceneActorCreatureResRef is bhn100cr_guard. Preload
              // their synthetic bodies so the line cut binds and animates them
              // (hidden until the cut actor binds them).
              arguments.push_back("--cut-role");
              arguments.push_back("CamFollowSoldier=bhn100cr_guard");
              arguments.push_back("--cut-role");
              arguments.push_back("GatesSoldier=bhn100cr_guard");
            }
          }
          arguments.push_back("--rooms");
          arguments.push_back("--props");
          arguments.push_back("--interactive");
          // The game starts on foot with the playable character, not detached
          // fly camera; F still toggles free-fly inside the viewer.
          arguments.push_back("--walk");
        }
        if (!documents_dir.empty()) {
          arguments.push_back("--documents");
          arguments.push_back(documents_dir.string());
        }
        if (!session_state_path.empty() && next_save.empty()) {
          arguments.push_back("--session-state");
          arguments.push_back(session_state_path);
        }
        arguments.push_back("--width");
        arguments.push_back(std::to_string(width));
        arguments.push_back("--height");
        arguments.push_back(std::to_string(height));
        if (use_gpu) {
          // Vulkan presents straight to the swapchain and vsync paces the loop; the
          // software path has to be paced by hand (see --fps in dao-area-view).
          arguments.push_back("--present");
        }
        try {
          status = run_area_with_loading(target_window, use_gpu, loading,
                                         std::move(arguments), &transition);
        } catch (const std::exception& error) {
          std::fprintf(stderr, "dao-game: area view failed: %s\n", error.what());
          status = 1;
        }
      };
      int status = 0;
      dao::runtime::AreaTransitionOutcome transition;
      invoke(gpu, status, transition);
      if (gpu && status != 0 && status != 2) {
        std::printf(
            "dao-game: GPU window failed (status %d); retrying with the software renderer\n",
            status);
        std::fflush(stdout);
        gpu = false;
        transition = {};
        invoke(false, status, transition);
      }
      if (transition.width > 0 && transition.height > 0) {
        width = transition.width;
        height = transition.height;
      }
      first_gameplay_pass = false;
      if (trace) {
        std::printf("dao-game: viewer returned status=%d load_save='%s' return=%d area='%s'\n",
                    status, transition.load_save.c_str(), transition.return_to_menu ? 1 : 0,
                    transition.area.c_str());
        std::fflush(stdout);
      }
      // Exit code 2 is the viewer rejecting its arguments (no root, unknown flag); retrying
      // without --present would fail the same way and hide the real reason.
      if (status != 0) {
        return false;
      }
      if (transition.return_to_menu) {
        std::printf("dao-game: returning to the main menu\n");
        std::fflush(stdout);
        return true;
      }
      if (!transition.load_save.empty()) {
        std::printf("dao-game: loading save %s\n", transition.load_save.c_str());
        std::fflush(stdout);
        next_save = transition.load_save;
        session_state_path.clear();
        next_area.clear();
        if (const auto folder = character_folder_from_path(next_save); !folder.empty()) {
          next_character = folder;
        }
        try {
          next_area = dao::content::read_save(next_save).area().resref;
        } catch (const std::exception&) {
          // The viewer reports the real failure when it reopens the slot.
        }
        next_waypoint.clear();
        continue;
      }
      if (!transition.requested || transition.area.empty()) {
        return false;
      }
      std::printf("dao-game: loading destination area %s", transition.area.c_str());
      if (!transition.waypoint.empty()) {
        std::printf(" at waypoint %s", transition.waypoint.c_str());
      }
      std::printf("\n");
      std::fflush(stdout);
      next_area = transition.area;
      next_waypoint = transition.waypoint;
      next_save.clear();
    }
  };

  Menu menu;
  dao::ui::TitleScreen title;
  const auto title_anim_dir = menu_prefix.parent_path() / "title_anim";
  if (!title.load(title_anim_dir)) {
    std::fprintf(stderr, "dao-game: run bake_title.py to build %s\n",
                 title_anim_dir.string().c_str());
    return 1;
  }
  menu.stage_width = 1024;
  menu.stage_height = 768;
  for (const auto& title_row : title.rows()) {
    Row row;
    row.clip = title_row.clip;
    row.text = title_row.text;
    row.x = title_row.x;
    row.y = title_row.y;
    row.w = title_row.width;
    row.h = title_row.height;
    menu.rows.push_back(std::move(row));
  }
  VulkanOverlay menu_overlay;
  bool use_vulkan_menu = false;
  std::vector<std::uint8_t> menu_backdrop;
  std::vector<dao::ui::DisplayQuad> options_quads;
  std::vector<dao::ui::DisplayQuad> options_frame_quads;
  std::vector<dao::ui::DisplayQuad> chargen_quads;
  std::vector<dao::ui::DisplayQuad> save_frame_quads;
  dao::render::Texture save_stage_texture;
  dao::render::Texture veil_texture;
  struct ChargenOverlayCache {
    bool valid = false;
    int width = 0;
    int height = 0;
    double scale = 0.0;
    std::uint64_t revision = 0;
    dao::render::Texture texture;
  };
  ChargenOverlayCache chargen_overlay_cache;
  struct OptionsOverlayCache {
    bool valid = false;
    int width = 0;
    int height = 0;
    std::string signature;
    dao::render::Texture texture;
  };
  std::array<OptionsOverlayCache, dao::ui::kOptionsTabCount> options_overlay_cache;
  const auto options_overlay_signature = [](const dao::ui::OptionsMenuState& state) {
    std::string sig;
    const auto put = [&](const auto& value) {
      sig.append(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    put(state.tab);
    const auto& s = state.settings;
    switch (state.tab) {
      case dao::ui::OptionsTab::Game:
        put(s.difficulty_level);
        put(s.plot_assist);
        put(s.show_gore);
        put(s.show_tutorials);
        put(s.auto_pause_combat);
        put(s.auto_save);
        put(s.loot_shimmer);
        put(s.subtitles_level);
        put(s.show_party_damage_numbers);
        put(s.show_hostile_damage_numbers);
        put(s.show_special_move_floaties);
        break;
      case dao::ui::OptionsTab::Controls:
        put(s.mouse_sensitivity);
        put(s.mouse_zoom_sensitivity);
        put(s.invert_x_axis);
        put(s.invert_y_axis);
        put(s.swap_mouse_buttons);
        break;
      case dao::ui::OptionsTab::Audio:
        put(s.sfx_disabled);
        put(s.music_disabled);
        put(s.dialog_disabled);
        put(s.use_stereo_sound);
        put(s.sfx_volume);
        put(s.dialog_volume);
        put(s.music_volume);
        break;
      case dao::ui::OptionsTab::Video:
        put(s.fullscreen);
        put(s.resolution_index);
        put(s.use_vsync);
        put(s.gamma);
        put(s.texture_quality);
        put(s.graphics_detail);
        put(s.enable_framebuffer_effects);
        put(s.antialiasing_index);
        break;
      case dao::ui::OptionsTab::Online:
        put(s.enable_online_telemetry);
        put(s.auto_download_old_entitlements);
        put(s.auto_screenshots);
        put(s.auto_screenshots_notification);
        put(s.auto_upload_screenshot);
        put(s.auto_upload_profile);
        break;
    }
    if (state.tab == dao::ui::OptionsTab::Controls) {
      put(state.key_bindings.size());
      for (const auto& binding : state.key_bindings) {
        put(binding.primary.size());
        sig.append(binding.primary);
        put(binding.secondary.size());
        sig.append(binding.secondary);
      }
    }
    put(state.keyboard_nav);
    if (state.keyboard_nav) {
      put(state.hover_tab);
      put(state.hover_button);
      put(state.hover_control);
    }
    put(state.open_picker);
    put(state.picker_hover);
    put(state.remap_action);
    put(state.remap_column);
    put(state.hover_key_action);
    put(state.hover_key_column);
    put(state.key_scroll);
    return sig;
  };
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    std::fprintf(stderr, "dao-game: SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  // The title/loading/pause backdrops are CPU-composited RGBA blits.  Force
  // SDL's built-in software renderer: on a real desktop SDL otherwise creates
  // an OpenGL/EGL context after a Vulkan viewer ran, which crashes MangoHud's
  // OpenGL hook (eglGetProcAddress SIGSEGV) when loading a save in-game.
  SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
  Uint32 window_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE |
                        (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
  // The dummy video driver used by the headless menu tests has no Vulkan
  // surface; leave the flag off so SDL does not reject the test window.
  const bool headless_driver = std::strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0;
  if (gpu && !headless_driver) {
    window_flags |= SDL_WINDOW_VULKAN;
  }
  window = SDL_CreateWindow("Dragon Age: Origins — native runtime", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, width, height, window_flags);
  if (window == nullptr && gpu && !headless_driver) {
    const std::string error = SDL_GetError();
    std::printf("dao-game: Vulkan window failed (%s); using the software renderer\n",
                error.c_str());
    std::fflush(stdout);
    gpu = false;
    window_flags &= ~SDL_WINDOW_VULKAN;
    window = SDL_CreateWindow("Dragon Age: Origins — native runtime", SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED, width, height, window_flags);
  }
  bool initial_vulkan_menu = false;
  if (gpu && !headless_driver) {
    initial_vulkan_menu = menu_overlay.open(window);
  }
  SDL_Renderer* renderer = nullptr;
  if (!initial_vulkan_menu) {
    renderer = window != nullptr
                   ? SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE)
                   : nullptr;
  }
  if (window == nullptr || (!initial_vulkan_menu && renderer == nullptr)) {
    std::fprintf(stderr, "dao-game: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }
  if (initial_vulkan_menu) {
    use_vulkan_menu = true;
    renderer = nullptr;
  } else if (renderer != nullptr) {
    // Present the whole menu at the configured resolution across the window.
    SDL_RenderSetLogicalSize(renderer, width, height);
  }
  SDL_SetWindowMinimumSize(window, 640, 360);
  std::printf("dao-game: window %dx%d, menu stage %dx%d\n", width, height, menu.stage_width,
              menu.stage_height);
  // Same as the area viewer: under Wayland the compositor can route character keys to
  // the input method while arrows and modifiers still arrive, which leaves WASD dead.
  // The shell types no text, so text input is switched off and the keys come back.
  if (std::getenv("DAO_TEXT_INPUT") == nullptr) {
    SDL_StopTextInput();
  }

  SDL_Texture* texture = nullptr;
  if (renderer != nullptr) {
    texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                SDL_TEXTUREACCESS_STATIC, menu.stage_width,
                                menu.stage_height);
    if (texture == nullptr) {
      std::fprintf(stderr, "dao-game: texture: %s\n", SDL_GetError());
      SDL_DestroyRenderer(renderer);
      SDL_DestroyWindow(window);
      SDL_Quit();
      return 1;
    }
  }

  bool running = true;
  bool menu_load_enabled = false;
  std::size_t focus = 0;
  for (std::size_t index = 0; index < menu.rows.size(); ++index) {
    if (menu.rows[index].clip == "NewGameButton") {
      focus = index;  // DAO starts the menu on New Game
      break;
    }
  }
  if (!focus_clip.empty()) {
    for (std::size_t index = 0; index < menu.rows.size(); ++index) {
      if (menu.rows[index].clip == focus_clip) {
        focus = index;
        break;
      }
    }
  }
  std::printf("dao-game: menu has %zu rows, focus starts on %s\n", menu.rows.size(),
              menu.rows[focus].text.c_str());
  bool skip_title_intro = headless_driver || dry_run || frames > 0 || activate || pick > 0 ||
                          load_menu || !focus_clip.empty();
  if (const char* title_intro_env = std::getenv("DAO_TITLE_INTRO");
      title_intro_env != nullptr && std::strcmp(title_intro_env, "0") == 0) {
    skip_title_intro = true;
  }
  if (skip_title_intro) {
    title.settle_intro();
  } else {
    title.reset_intro();
  }
  int last_hover_row = -1;
  Uint32 save_last_click_ticks = 0;
  std::size_t save_last_click_index = static_cast<std::size_t>(-1);
  Screen screen = load_menu ? Screen::SaveSelect : Screen::Menu;
  bool dirty = false;
  int origin = 0;

  std::string status;
  bool launch_requested = false;
  std::string launch_area;
  std::string launch_player;
  std::string launch_morph;
  std::string launch_save;
  std::string launch_character;
  std::string launch_hero_gender;
  std::string launch_hero_race;
  std::string launch_hero_class;
  std::string launch_hero_name;
  std::string launch_hero_background;
  std::vector<std::string> launch_hero_properties;
  std::vector<std::string> launch_hero_abilities;
  std::string launch_hero_sound_set;
  std::string launch_hero_portrait;
  std::string launch_hero_difficulty;
  std::string launch_hero_morph;
  std::string launch_hero_morph_blob;
  const auto launch_from_chargen = [&]() -> bool {
    dao::ui::ChargenSelection selection;
    if (!chargen_menu.take_selection(selection)) {
      return false;
    }
    int origin_index = -1;
    const int seed_count = static_cast<int>(sizeof(kOriginSeeds) / sizeof(kOriginSeeds[0]));
    for (int i = 0; i < seed_count && i < static_cast<int>(origins.size()); ++i) {
      if (kOriginSeeds[i].race == selection.race_id &&
          kOriginSeeds[i].background == selection.background_id) {
        origin_index = i;
        break;
      }
    }
    if (origin_index < 0 && selection.race_id == 2 && selection.background_id == 4) {
      // Elf mage shares the mage seed's tower opening (no separate seed row).
      for (int i = 0; i < seed_count && i < static_cast<int>(origins.size()); ++i) {
        if (kOriginSeeds[i].race == 3 && kOriginSeeds[i].background == 4) {
          origin_index = i;
          break;
        }
      }
    }
    if (origin_index < 0 || origin_index >= static_cast<int>(origins.size())) {
      origin_index = 0;
    }
    const auto& origin = origins[static_cast<std::size_t>(origin_index)];
    const std::string race_token = dao::content::origin_race_token(selection.race_id);
    const std::string gender_suffix = selection.gender_id == 2 ? "f" : "m";
    const std::string player_template =
        race_token.empty() ? origin.player
                           : ("player_placeholder_" + race_token + "_" + gender_suffix);
    const std::string morph = selection.morph.empty() ? origin.player_morph : selection.morph;
    const std::string hero_gender = selection.gender_id == 2 ? "female" : "male";
    const std::string hero_race =
        selection.race_id == 1 ? "dwarf" : (selection.race_id == 2 ? "elf" : "human");
    const std::string hero_class =
        selection.class_id == 2 ? "mage" : (selection.class_id == 3 ? "rogue" : "warrior");
    area = origin.area;
    player = player_template;
    player_morph = morph;
    launch_area = origin.area;
    launch_player = player;
    launch_morph = morph;
    launch_hero_gender = hero_gender;
    launch_hero_race = hero_race;
    launch_hero_class = hero_class;
    launch_hero_name = selection.name;
    launch_hero_background = std::to_string(selection.background_id);
    launch_hero_properties.clear();
    for (int id = 1; id <= 6; ++id) {
      const int total = selection.attribute_total[static_cast<std::size_t>(id)];
      if (total > 0) {
        launch_hero_properties.push_back(std::to_string(id) + "=" + std::to_string(total));
      }
    }
    launch_hero_abilities.clear();
    launch_hero_sound_set.clear();
    launch_hero_portrait.clear();
    launch_hero_difficulty.clear();
    launch_hero_morph.clear();
      launch_hero_morph_blob.clear();
    for (std::size_t index = 0; index < selection.abilities.size(); ++index) {
      const int id = selection.abilities[index];
      const int type = index < selection.ability_types.size() ? selection.ability_types[index] : 0;
      launch_hero_abilities.push_back(type > 0 ? std::to_string(id) + ":" + std::to_string(type)
                                               : std::to_string(id));
    }
    launch_hero_sound_set = selection.sound_set;
    {
      char portrait_spec[160];
      std::snprintf(portrait_spec, sizeof(portrait_spec), "%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f",
                    selection.portrait.pitch, selection.portrait.yaw,
                    selection.portrait.distance, selection.portrait.horizontal,
                    selection.portrait.vertical,
                    static_cast<double>(selection.portrait.background),
                    selection.portrait.expression);
      launch_hero_portrait = portrait_spec;
    }
    launch_hero_difficulty = std::to_string(selection.difficulty_id);
    {
      const auto overrides = dao::tools::chargen_morph_overrides(
          chargen_menu.data(), selection.race_id, selection.gender_id,
          selection.background_id, selection.hair_sliders, selection.skin,
          selection.eyes, selection.nose, selection.mouth, selection.jaw, selection.neck);
      launch_hero_morph = dao::tools::head_morph_overrides_spec(overrides);
      launch_hero_morph_blob = std::string("DMORPH1|") + morph + "|" + launch_hero_morph;
    }
    launch_character = allocate_character_folder();
    launch_save.clear();
    launch_requested = true;
    running = false;
    chargen_menu.consume_start();
    SDL_StopTextInput();
    std::printf("dao-game: Chargen -> %s (race %s class %s gender %s origin %d, template %s, "
                "morph %s, name %s)\n",
                origin.area.c_str(), hero_race.c_str(), hero_class.c_str(), hero_gender.c_str(),
                static_cast<int>(selection.background_id), player_template.c_str(), morph.c_str(),
                selection.name.c_str());
    std::fflush(stdout);
    return true;
  };
  const auto finish_chargen_action = [&]() {
    if (chargen_menu.start_pending()) {
      launch_from_chargen();
    } else if (chargen_menu.back_pending()) {
      chargen_menu.consume_back();
      screen = Screen::Menu;
      SDL_StopTextInput();
      dirty = true;
      std::printf("dao-game: Character Generation cancelled\n");
      std::fflush(stdout);
    }
  };
  dao::ui::SaveMenuState save_state;
  if (documents_dir.empty()) {
    const char* env_documents = std::getenv("DAO_DOCUMENTS");
    if (env_documents != nullptr && *env_documents != '\0') {
      documents_dir = env_documents;
    } else {
      // Portable default: saves live next to the reimplementation unless a
      // launcher / --documents / DAO_DOCUMENTS / DAO_SAVES chooses otherwise.
      documents_dir = dao::content::portable_documents_root();
    }
  }
  if (!documents_dir.empty()) {
    try {
      const auto slots = dao::content::discover_save_slots(documents_dir);
      menu_load_enabled = !slots.empty();
      title.set_saved_games(menu_load_enabled);
      save_state.populate(slots);
      if (const auto* selected = save_state.selected_slot();
          selected != nullptr && save_state.group() != nullptr) {
        std::printf("dao-game: discovered %zu save(s); Load Game target %s/%s\n", slots.size(),
                    save_state.group()->folder.c_str(),
                    selected->save_path.parent_path().filename().string().c_str());
      }
      std::fflush(stdout);
    } catch (const std::exception& error) {
      std::fprintf(stderr, "dao-game: cannot discover saves under %s: %s\n",
                   documents_dir.string().c_str(), error.what());
    }
  }
  auto save_menu = std::make_unique<dao::ui::SaveMenuRenderer>(menu_prefix.parent_path());
  auto options_menu = std::make_unique<dao::ui::OptionsMenuRenderer>(menu_prefix.parent_path());
  dao::ui::OptionsMenuState options_state;
  // Apply the saved Video selections once at boot: the window/render frame
  // then matches the selected back-buffer resolution (and full-screen mode).
  dao::ui::OptionsSettings startup_settings;
  if (!documents_dir.empty() &&
      dao::ui::load_options_settings(documents_dir, startup_settings)) {
    const auto startup_mode =
        dao::ui::options_resolution_mode(startup_settings.resolution_index);
    if (startup_mode.width > 0 && startup_mode.height > 0) {
      dao::platform::apply_video_mode(window, startup_settings);
      width = startup_mode.width;
      height = startup_mode.height;
    }
  }
  // Menu audio: the shipped main theme (music.fev /main_theme) loops while the title
  // screen is up; roll-over/click events come from glo_gui.fev.
  dao::viewer::VoiceAudioOutput menu_audio;
  bool menu_audio_ready = false;
  const bool menu_audio_enabled = [] {
    const char* value = std::getenv("DAO_MENU_AUDIO");
    return value == nullptr || std::strcmp(value, "0") != 0;
  }();
  const auto start_menu_theme = [&]() {
    if (!menu_audio_enabled) return;
    if (!menu_audio_ready) {
      menu_audio_ready = menu_audio.open(48000);
      if (menu_audio_ready) {
        menu_audio.apply_audio_options(startup_settings);
      }
    }
    if (menu_audio_ready) {
      menu_audio.play_menu_theme(root);
    }
  };
  const auto play_menu_ui_sound = [&](const char* event_path, double gain_db) {
    if (menu_audio_ready) {
      menu_audio.play_ui_event(root, event_path, gain_db);
    }
  };
  if (menu_audio_enabled) {
    menu_audio_ready = menu_audio.open(48000);
    if (menu_audio_ready) {
      menu_audio.apply_audio_options(startup_settings);
    }
  }
  std::vector<std::uint8_t> save_canvas(static_cast<std::size_t>(width) * height * 4, 0);
  int save_surface_width = width;
  int save_surface_height = height;
  SDL_Texture* save_texture = nullptr;
  if (renderer != nullptr) {
    save_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                     SDL_TEXTUREACCESS_STATIC, width, height);
    if (save_texture == nullptr) {
      std::fprintf(stderr, "dao-game: save menu texture: %s\n", SDL_GetError());
      if (texture != nullptr) SDL_DestroyTexture(texture);
      SDL_DestroyRenderer(renderer);
      SDL_DestroyWindow(window);
      SDL_Quit();
      return 1;
    }
  }
  // Render the static Options backdrop once on a worker thread at 1920x1080.
  // Options re-renders on every tab click and used to recomposite the whole
  // animated title at the output resolution inline (~2.5 s at 4K); caching the
  // single settled backdrop keeps opening Options and switching tabs instant.
  std::atomic<bool> menu_backdrop_ready{false};
  bool menu_backdrop_ok = false;
  constexpr int kBackdropWidth = 1920;
  constexpr int kBackdropHeight = 1080;
  const bool backdrop_saves = menu_load_enabled;
  std::thread menu_backdrop_thread([&, backdrop_saves]() {
    std::vector<std::uint8_t> shadow;
    bool ok = false;
    try {
      dao::ui::TitleScreen backdrop_title;
      if (backdrop_title.load(title_anim_dir)) {
        backdrop_title.set_saved_games(backdrop_saves);
        backdrop_title.settle_intro();
        backdrop_title.build_frame(0.0, kBackdropWidth, kBackdropHeight);
        backdrop_title.compose_cpu(shadow, kBackdropWidth, kBackdropHeight);
        ok = shadow.size() ==
             static_cast<std::size_t>(kBackdropWidth) * kBackdropHeight * 4;
      }
    } catch (const std::exception&) {
      ok = false;
    }
    if (ok) {
      menu_backdrop = std::move(shadow);
    }
    menu_backdrop_ok = ok;
    menu_backdrop_ready.store(true, std::memory_order_release);
  });
  if (use_vulkan_menu && menu_overlay.ready()) {
    options_menu->prewarm(width, height);
  }
  save_menu->prewarm(width, height);
  if (use_vulkan_menu && menu_overlay.ready()) {
    auto preload = options_menu->preload_textures();
    for (const auto* texture : save_menu->preload_textures()) {
      preload.push_back(texture);
    }
    veil_texture.width = 1;
    veil_texture.height = 1;
    veil_texture.mipmaps = false;
    veil_texture.rgba = {0, 0, 0, 255};
    preload.push_back(&veil_texture);
    // Pre-render every tab's dynamic widget layer once while loading into a
    // persistent GPU texture, so the first Options open and every tab click
    // only point the quad list at another already-uploaded layer.
    const double prewarm_scale = std::min(width / 1920.0, height / 1080.0);
    const int prewarm_w =
        std::max(1, static_cast<int>(std::lround(1024.0 * prewarm_scale)));
    const int prewarm_h =
        std::max(1, static_cast<int>(std::lround(768.0 * prewarm_scale)));
    dao::ui::OptionsSettings prewarm_settings = startup_settings;
    dao::platform::sync_video_settings(prewarm_settings, window, width, height);
    dao::ui::OptionsMenuState prewarm_state;
    prewarm_state.open(prewarm_settings);
    for (std::size_t tab = 0; tab < dao::ui::kOptionsTabCount; ++tab) {
      prewarm_state.select_tab(static_cast<int>(tab));
      auto& entry = options_overlay_cache[tab];
      entry.width = prewarm_w;
      entry.height = prewarm_h;
      entry.signature = options_overlay_signature(prewarm_state);
      entry.texture.width = prewarm_w;
      entry.texture.height = prewarm_h;
      entry.texture.mipmaps = false;
      entry.texture.rgba.resize(static_cast<std::size_t>(prewarm_w) * prewarm_h * 4);
      options_menu->render_overlay(
          entry.texture.rgba, prewarm_w, prewarm_h, prewarm_state,
          [&](std::uint32_t strref, std::string_view fallback) {
            return menu_strings.lookup(strref, fallback);
          },
          prewarm_scale);
      ++entry.texture.revision;
      preload.push_back(&entry.texture);
      entry.valid = true;
    }
    menu_overlay.preload_textures(preload);
  }
  const auto ensure_save_surface = [&]() {
    const std::size_t expected = static_cast<std::size_t>(width) * height * 4;
    if (save_canvas.size() != expected) {
      save_canvas.assign(expected, 0);
    }
    if (renderer != nullptr &&
        (save_texture == nullptr || save_surface_width != width ||
         save_surface_height != height)) {
      if (save_texture != nullptr) {
        SDL_DestroyTexture(save_texture);
      }
      save_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STATIC, width, height);
      save_surface_width = width;
      save_surface_height = height;
    }
  };
  const auto render_save_screen = [&]() {
    ensure_save_surface();
    save_menu->render(
        save_canvas, width, height, save_state,
        [&](std::uint32_t strref, std::string_view fallback) {
          return menu_strings.lookup(strref, fallback);
        });
    if (renderer != nullptr) {
      SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
      SDL_RenderSetLogicalSize(renderer, width, height);
    }
  };
  const auto render_options_screen = [&]() {
    ensure_save_surface();
    while (!menu_backdrop_ready.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const std::vector<std::uint8_t>* backdrop =
        menu_backdrop_ok && !menu_backdrop.empty() ? &menu_backdrop : nullptr;
    options_menu->render(
        save_canvas, width, height, options_state,
        [&](std::uint32_t strref, std::string_view fallback) {
          return menu_strings.lookup(strref, fallback);
        },
        backdrop, backdrop != nullptr ? kBackdropWidth : 0,
        backdrop != nullptr ? kBackdropHeight : 0);
    if (renderer != nullptr) {
      SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
      SDL_RenderSetLogicalSize(renderer, width, height);
    }
  };
  const auto build_options_gpu_quads = [&]() {
    options_quads.clear();
    const double stage_scale = std::min(width / 1920.0, height / 1080.0);
    const int stage_x =
        static_cast<int>(std::lround((width - 1024.0 * stage_scale) / 2.0));
    const int stage_y =
        static_cast<int>(std::lround((height - 768.0 * stage_scale) / 2.0));
    const int stage_w = std::max(1, static_cast<int>(std::lround(1024.0 * stage_scale)));
    const int stage_h = std::max(1, static_cast<int>(std::lround(768.0 * stage_scale)));
    const auto add_stage_quad = [&](const dao::render::Texture* texture, float tint_r,
                                    float tint_g, float tint_b, float alpha) {
      if (texture == nullptr) return;
      dao::ui::DisplayQuad quad;
      quad.texture = texture;
      quad.corners[0][0] = static_cast<float>(stage_x);
      quad.corners[0][1] = static_cast<float>(stage_y);
      quad.corners[1][0] = static_cast<float>(stage_x + stage_w);
      quad.corners[1][1] = static_cast<float>(stage_y);
      quad.corners[2][0] = static_cast<float>(stage_x);
      quad.corners[2][1] = static_cast<float>(stage_y + stage_h);
      quad.corners[3][0] = static_cast<float>(stage_x + stage_w);
      quad.corners[3][1] = static_cast<float>(stage_y + stage_h);
      quad.tint[0] = tint_r;
      quad.tint[1] = tint_g;
      quad.tint[2] = tint_b;
      quad.alpha = alpha;
      options_quads.push_back(quad);
    };
    if (const auto* base = options_menu->base_texture(options_state.tab)) {
      add_stage_quad(base, 1.0F, 1.0F, 1.0F, 1.0F);
    }
    const std::size_t layer_bytes =
        static_cast<std::size_t>(stage_w) * stage_h * 4;
    const std::size_t tab_index = static_cast<std::size_t>(options_state.tab);
    auto& cache_entry = options_overlay_cache[tab_index];
    const std::string signature = options_overlay_signature(options_state);
    if (!cache_entry.valid || cache_entry.width != stage_w ||
        cache_entry.height != stage_h || cache_entry.signature != signature) {
      cache_entry.width = stage_w;
      cache_entry.height = stage_h;
      if (cache_entry.texture.width != stage_w ||
          cache_entry.texture.height != stage_h ||
          cache_entry.texture.rgba.size() != layer_bytes) {
        cache_entry.texture.width = stage_w;
        cache_entry.texture.height = stage_h;
        cache_entry.texture.mipmaps = false;
        cache_entry.texture.rgba.resize(layer_bytes);
      }
      options_menu->render_overlay(
          cache_entry.texture.rgba, stage_w, stage_h, options_state,
          [&](std::uint32_t strref, std::string_view fallback) {
            return menu_strings.lookup(strref, fallback);
          },
          stage_scale);
      ++cache_entry.texture.revision;
      cache_entry.signature = signature;
      cache_entry.valid = true;
    }
    add_stage_quad(&cache_entry.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  };
  const auto build_options_frame = [&](double animation_dt) {
    const auto& title_quads = title.build_frame(animation_dt, width, height);
    options_frame_quads.clear();
    options_frame_quads.reserve(title_quads.size() + 3);
    options_frame_quads.insert(options_frame_quads.end(), title_quads.begin(),
                               title_quads.end());
    dao::ui::DisplayQuad veil;
    veil.texture = &veil_texture;
    veil.corners[0][0] = 0.0F;
    veil.corners[0][1] = 0.0F;
    veil.corners[1][0] = static_cast<float>(width);
    veil.corners[1][1] = 0.0F;
    veil.corners[2][0] = 0.0F;
    veil.corners[2][1] = static_cast<float>(height);
    veil.corners[3][0] = static_cast<float>(width);
    veil.corners[3][1] = static_cast<float>(height);
    veil.alpha = 51.0F / 255.0F;
    options_frame_quads.push_back(veil);
    options_frame_quads.insert(options_frame_quads.end(), options_quads.begin(),
                               options_quads.end());
  };
  std::string chargen_portrait_key;
  std::string chargen_body_key;
  std::optional<dao::viewer::PlayerBody> chargen_body;
  std::vector<dao::viewer::ChargenPreviewWeapon> chargen_weapons;
  std::unique_ptr<dao::viewer::MaterialCache> chargen_materials;
  std::unique_ptr<dao::viewer::ChargenStage> chargen_stage;
  bool chargen_stage_tried = false;
  double chargen_preview_yaw = 0.0;
  double chargen_fx_time = 0.0;
  bool chargen_preview_dragging = false;
  double chargen_drag_last_x = 0.0;
  bool chargen_preview_preloaded = false;
  std::string chargen_preview_last_key;
  double chargen_preview_last_yaw = 0.0;
  int chargen_preview_last_width = 0;
  int chargen_preview_last_height = 0;
  int chargen_preview_last_screen = -1;
  std::string chargen_preview_last_body_key;
  std::string chargen_gpu_last_body_key;
  dao::render::Texture chargen_preview_texture;
  chargen_preview_texture.width = 1;
  chargen_preview_texture.height = 1;
  chargen_preview_texture.mipmaps = false;
  // The chargen UI stage is height-scaled and right-anchored; the live 3D
  // preview covers the full left field up to the baked panel edge.
  const auto chargen_preview_size = [&]() -> std::pair<int, int> {
    const double s = height > 0 ? static_cast<double>(height) / dao::ui::kChargenStageHeight : 1.0;
    const double panel_edge =
        static_cast<double>(width) -
        (dao::ui::kChargenStageWidth - dao::ui::kChargenPanelLeft) * s;
    const int pw = std::max(1, static_cast<int>(std::lround(panel_edge)));
    return {pw, std::max(1, height)};
  };
  const auto update_chargen_preview = [&](double dt) {
    if (!chargen_body.has_value() || !chargen_body->active) {
      return false;
    }
    if (!chargen_stage && !chargen_stage_tried && chargen_portrait_manager) {
      chargen_stage_tried = true;
      auto stage = std::make_unique<dao::viewer::ChargenStage>();
      std::string stage_error;
      if (stage->build(*chargen_portrait_manager, &stage_error)) {
        chargen_stage = std::move(stage);
      } else {
        std::fprintf(stderr, "chargen stage unavailable: %s\n", stage_error.c_str());
      }
    }
    if (use_vulkan_menu && menu_overlay.ready()) {
      // GPU path: the live stage is drawn directly into the swapchain frame
      // (see build_chargen_gpu_quads / now_preview), so no CPU rasterisation or
      // readback happens here. Keep the idle pose and haze animated on the GPU.
      if (chargen_body->idle_clip.has_value()) {
        chargen_body->advance_animation(dt, false, false);
      }
      chargen_fx_time += dt;
      return true;
    }
    chargen_fx_time = 0.0;
    const int preview_screen = chargen_menu.screen() == dao::ui::ChargenScreen::Appearance ? 1 : 0;
    const auto [render_width_hint, render_height_hint] = chargen_preview_size();
    // Dirty-driven live preview: only re-rasterise the software stage when the
    // character, screen/camera or window size actually changes. The idle pose
    // is frozen at its authored frame so holding still costs zero CPU and the
    // Vulkan overlay keeps presenting the cached preview texture at full
    // refresh rate (120 Hz / vsync), regardless of resolution.
    if (render_width_hint == chargen_preview_last_width &&
        render_height_hint == chargen_preview_last_height &&
        preview_screen == chargen_preview_last_screen &&
        chargen_body_key == chargen_preview_last_body_key &&
        chargen_preview_yaw == chargen_preview_last_yaw && !chargen_preview_last_body_key.empty()) {
      return true;
    }
    std::vector<dao::viewer::PaperdollPart> parts;
    dao::viewer::PaperdollPart body_part;
    body_part.meshes = &chargen_body->live;
    body_part.items = &chargen_body->items;
    if (!chargen_body->palette.empty()) {
      body_part.palette = &chargen_body->palette;
    }
    parts.push_back(body_part);
    for (const auto& weapon : chargen_weapons) {
      if (!weapon.body || !weapon.body->active || weapon.body->live.empty() ||
          weapon.body->live.size() != weapon.body->items.size()) {
        continue;
      }
      const dao::render::Mat4* node = chargen_body->node_world(weapon.socket);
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
    std::vector<std::uint8_t> preview;
    const bool chargen_bust = chargen_menu.screen() == dao::ui::ChargenScreen::Appearance;
    const auto [preview_width, preview_height] = chargen_preview_size();
    const auto [render_width, render_height] = dao::viewer::chargen_preview_internal_size(
        preview_width, preview_height,
        chargen_preview_dragging ? dao::viewer::kChargenPreviewDragMaxHeight
                                 : dao::viewer::kChargenPreviewMaxHeight);
    bool preview_ok = false;
    if (chargen_stage && chargen_stage->ready()) {
      preview_ok = chargen_stage->render(parts, render_width, render_height, chargen_bust,
                                         chargen_preview_yaw, chargen_fx_time, preview);
    } else {
      preview_ok = dao::viewer::render_paperdoll(parts, render_width, render_height, preview,
                                                 -0.25, chargen_bust, chargen_bust ? 0.0 : 0.15);
    }
    if (!preview_ok) {
      return false;
    }
    if (use_vulkan_menu && menu_overlay.ready()) {
      if (chargen_preview_texture.width != render_width ||
          chargen_preview_texture.height != render_height) {
        chargen_preview_preloaded = false;
      }
      chargen_preview_texture.width = render_width;
      chargen_preview_texture.height = render_height;
      chargen_preview_texture.mipmaps = false;
      chargen_preview_texture.rgba = std::move(preview);
      ++chargen_preview_texture.revision;
      if (!chargen_preview_preloaded) {
        menu_overlay.preload_textures({&chargen_preview_texture});
        chargen_preview_preloaded = true;
      }
    } else {
      chargen_menu.set_preview(std::move(preview), render_width, render_height);
    }
    chargen_preview_last_width = preview_width;
    chargen_preview_last_height = preview_height;
    chargen_preview_last_screen = preview_screen;
    chargen_preview_last_body_key = chargen_body_key;
    chargen_preview_last_yaw = chargen_preview_yaw;
    (void)dt;
    return true;
  };
  const auto update_chargen_portrait = [&]() {
    if (!chargen_ready || !chargen_portrait_appearances || !chargen_portrait_tables) {
      return;
    }
    const int race = chargen_menu.selected_race();
    const int gender = chargen_menu.selected_gender();
    const int class_id = chargen_menu.selected_class();
    const int background_id = chargen_menu.selected_background();
    const std::string preset = chargen_menu.appearance_preset_name();
    const auto& portrait_settings = chargen_menu.portrait_settings();
    const auto hair_sliders = chargen_menu.appearance_hair_sliders();
    const auto skin_settings = chargen_menu.appearance_skin_settings();
    const auto eyes_settings = chargen_menu.appearance_eyes_settings();
    const auto nose_settings = chargen_menu.appearance_nose_settings();
    const auto mouth_settings = chargen_menu.appearance_mouth_settings();
    const auto jaw_settings = chargen_menu.appearance_jaw_settings();
    const auto neck_settings = chargen_menu.appearance_neck_settings();
    const auto& chargen_data = chargen_menu.data();
    const auto morph_overrides = dao::tools::chargen_morph_overrides(
        chargen_data, race, gender, background_id, hair_sliders, skin_settings,
        eyes_settings, nose_settings, mouth_settings, jaw_settings, neck_settings);
    char body_key_buffer[256];
    std::snprintf(body_key_buffer, sizeof(body_key_buffer), "%d:%d:%d:%d:%s", race, gender,
                  class_id, background_id, preset.c_str());
    const std::string body_key = std::string(body_key_buffer) + "|" +
                                 dao::tools::head_morph_overrides_spec(morph_overrides);
    char portrait_key_buffer[256];
    std::snprintf(portrait_key_buffer, sizeof(portrait_key_buffer),
                  "%.4f:%.4f:%.4f:%.4f:%.4f:%d:%.4f", portrait_settings.pitch,
                  portrait_settings.yaw, portrait_settings.distance,
                  portrait_settings.horizontal, portrait_settings.vertical,
                  portrait_settings.background, portrait_settings.expression);
    const std::string key = body_key + "|" + portrait_key_buffer;
    if (key == chargen_portrait_key) {
      return;
    }
    chargen_portrait_key = key;
    const bool body_changed = body_key != chargen_body_key;
    const char* race_token = race == 1 ? "dwarf" : (race == 2 ? "elf" : "human");
    const char* gender_token = gender == 2 ? "f" : "m";
    const std::string player_template =
        std::string("player_placeholder_") + race_token + "_" + gender_token;
    std::string error;
    const bool has_morph_overrides = dao::tools::has_any_overrides(morph_overrides);
    const bool chargen_timing = std::getenv("DAO_CHARGEN_TIMING") != nullptr;
    const auto timing_start = std::chrono::steady_clock::now();
    auto timing_marks = timing_start;
    auto timing_ms = [&](const char* stage) {
      if (!chargen_timing) {
        return;
      }
      const auto now = std::chrono::steady_clock::now();
      std::fprintf(stderr, "chargen rebuild %s: %.2f ms\n", stage,
                   std::chrono::duration<double, std::milli>(now - timing_marks).count());
      timing_marks = now;
    };
    bool built = chargen_body.has_value();
    if (body_changed) {
      const std::string outfit_template = dao::content::chargen_outfit_template(
          *chargen_portrait_manager, race, class_id, background_id);
      dao::viewer::PlayerBody body;
      built = dao::viewer::build_player_body(
          body, *chargen_portrait_manager, *chargen_portrait_appearances,
          *chargen_portrait_tables, player_template, error, preset,
          has_morph_overrides ? &morph_overrides : nullptr, nullptr, outfit_template);
      timing_ms("build_player_body");
      if (built) {
        dao::viewer::load_player_idle_clip(*chargen_portrait_manager, body);
        if (body.has_skeleton && body.idle_clip.has_value()) {
          body.advance_animation(0.0, false, false);
        }
        if (!chargen_materials) {
          chargen_materials =
              std::make_unique<dao::viewer::MaterialCache>(*chargen_portrait_manager);
        }
        timing_ms("idle clip");
        chargen_weapons = dao::viewer::build_chargen_preview_weapons(
            *chargen_portrait_manager, *chargen_portrait_tables, *chargen_materials,
            outfit_template);
        timing_ms("weapons");
        chargen_body = std::move(body);
        chargen_body_key = body_key;
        timing_ms("move body");
      } else {
        chargen_body.reset();
        chargen_body_key.clear();
        chargen_weapons.clear();
      }
    }
    if (built && chargen_body.has_value()) {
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
      if (chargen_body->has_skeleton &&
          dao::viewer::load_portrait_expression_clip(*chargen_portrait_manager, gender == 2,
                                                     expression_clip)) {
        expression_palette = dao::viewer::clip_skin_palette(
            chargen_body->skeleton, expression_clip, portrait_settings.expression);
      }
      timing_ms("expression palette");
      if (dao::viewer::render_head_portrait(
              chargen_body->live, chargen_body->items, 128, portrait, portrait_options,
              expression_palette.empty() ? nullptr : &expression_palette)) {
        chargen_menu.set_portrait(std::move(portrait), 128, 128);
      } else {
        chargen_menu.set_portrait({}, 0, 0);
      }
      timing_ms("portrait render");
      if (body_changed) {
        update_chargen_preview(0.0);
      }
      timing_ms("preview prepare");
      return;
    }
    chargen_body.reset();
    chargen_body_key.clear();
    chargen_preview_last_body_key.clear();
    chargen_gpu_last_body_key.clear();
    chargen_weapons.clear();
    chargen_menu.set_portrait({}, 0, 0);
    if (use_vulkan_menu && menu_overlay.ready()) {
      chargen_preview_texture.rgba.clear();
      ++chargen_preview_texture.revision;
    } else {
      chargen_menu.set_preview({}, 0, 0);
    }
  };
  const auto build_chargen_gpu_quads = [&]() {
    update_chargen_portrait();
    chargen_quads.clear();
    const double stage_scale = static_cast<double>(height) / dao::ui::kChargenStageHeight;
    const double stage_w_d = dao::ui::kChargenStageWidth * stage_scale;
    const double stage_h_d = dao::ui::kChargenStageHeight * stage_scale;
    const double stage_x_d = static_cast<double>(width) - stage_w_d;
    const double stage_y_d = static_cast<double>(height) - stage_h_d;
    const int stage_x = static_cast<int>(std::lround(stage_x_d));
    const int stage_y = static_cast<int>(std::lround(stage_y_d));
    const int stage_w = std::max(1, static_cast<int>(std::lround(stage_w_d)));
    const int stage_h = std::max(1, static_cast<int>(std::lround(stage_h_d)));
    const auto add_stage_quad = [&](const dao::render::Texture* texture) {
      if (texture == nullptr) return;
      dao::ui::DisplayQuad quad;
      quad.texture = texture;
      quad.corners[0][0] = static_cast<float>(stage_x);
      quad.corners[0][1] = static_cast<float>(stage_y);
      quad.corners[1][0] = static_cast<float>(stage_x + stage_w);
      quad.corners[1][1] = static_cast<float>(stage_y);
      quad.corners[2][0] = static_cast<float>(stage_x);
      quad.corners[2][1] = static_cast<float>(stage_y + stage_h);
      quad.corners[3][0] = static_cast<float>(stage_x + stage_w);
      quad.corners[3][1] = static_cast<float>(stage_y + stage_h);
      quad.tint[0] = 1.0F;
      quad.tint[1] = 1.0F;
      quad.tint[2] = 1.0F;
      quad.alpha = 1.0F;
      chargen_quads.push_back(quad);
    };
    // The 3D stage is drawn straight into the swapchain frame by the scene
    // callback; the baked UI chrome layer (opaque right panel, ornament/borders
    // over the scene, transparent left-field background) is composited on top
    // as a quad, followed by the dynamic text/icon overlay cache.
    if (const auto* chrome = chargen_menu.chrome_texture(chargen_menu.screen());
        chrome != nullptr) {
      add_stage_quad(chrome);
    }
    const std::size_t layer_bytes = static_cast<std::size_t>(stage_w) * stage_h * 4;
    if (!chargen_overlay_cache.valid || chargen_overlay_cache.width != stage_w ||
        chargen_overlay_cache.height != stage_h ||
        chargen_overlay_cache.revision != chargen_menu.revision() ||
        std::abs(chargen_overlay_cache.scale - stage_scale) > 1e-6) {
      chargen_overlay_cache.width = stage_w;
      chargen_overlay_cache.height = stage_h;
      chargen_overlay_cache.scale = stage_scale;
      chargen_overlay_cache.revision = chargen_menu.revision();
      if (chargen_overlay_cache.texture.width != stage_w ||
          chargen_overlay_cache.texture.height != stage_h ||
          chargen_overlay_cache.texture.rgba.size() != layer_bytes) {
        chargen_overlay_cache.texture.width = stage_w;
        chargen_overlay_cache.texture.height = stage_h;
        chargen_overlay_cache.texture.mipmaps = false;
        chargen_overlay_cache.texture.rgba.resize(layer_bytes);
      }
      chargen_menu.render_overlay(chargen_overlay_cache.texture.rgba, stage_w, stage_h,
                                  stage_scale, false);
      ++chargen_overlay_cache.texture.revision;
      chargen_overlay_cache.valid = true;
    }
    add_stage_quad(&chargen_overlay_cache.texture);
  };
  const auto render_chargen_screen = [&]() {
    update_chargen_portrait();
    ensure_save_surface();
    const double stage_scale = static_cast<double>(height) / dao::ui::kChargenStageHeight;
    chargen_menu.compose_frame(save_canvas, width, height, std::max(0.01, stage_scale));
    if (renderer != nullptr) {
      SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
      SDL_RenderSetLogicalSize(renderer, width, height);
    }
  };
  const auto update_save_stage_texture = [&]() {
    const double stage_scale = std::min(width / 1920.0, height / 1080.0);
    const int stage_w = std::max(1, static_cast<int>(std::lround(1024.0 * stage_scale)));
    const int stage_h = std::max(1, static_cast<int>(std::lround(768.0 * stage_scale)));
    const std::size_t bytes = static_cast<std::size_t>(stage_w) * stage_h * 4;
    if (save_stage_texture.width != stage_w || save_stage_texture.height != stage_h ||
        save_stage_texture.rgba.size() != bytes) {
      save_stage_texture.width = stage_w;
      save_stage_texture.height = stage_h;
      save_stage_texture.mipmaps = false;
      save_stage_texture.rgba.resize(bytes);
    }
    save_menu->render_overlay(
        save_stage_texture.rgba, stage_w, stage_h, save_state,
        [&](std::uint32_t strref, std::string_view fallback) {
          return menu_strings.lookup(strref, fallback);
        },
        stage_scale, false);
    ++save_stage_texture.revision;
  };
  const auto build_save_frame_quads = [&]() {
    save_frame_quads.clear();
    const double stage_scale = std::min(width / 1920.0, height / 1080.0);
    const double stage_x = (width - 1024.0 * stage_scale) / 2.0;
    const double stage_y = (height - 768.0 * stage_scale) / 2.0;
    const auto add_pixel_quad = [&](const dao::render::Texture* texture, double x0, double y0,
                                    double x1, double y1, const float tint[3], float alpha) {
      if (texture == nullptr || x1 <= x0 || y1 <= y0 || alpha <= 0.0F) {
        return;
      }
      dao::ui::DisplayQuad quad;
      quad.texture = texture;
      quad.corners[0][0] = static_cast<float>(x0);
      quad.corners[0][1] = static_cast<float>(y0);
      quad.corners[1][0] = static_cast<float>(x1);
      quad.corners[1][1] = static_cast<float>(y0);
      quad.corners[2][0] = static_cast<float>(x0);
      quad.corners[2][1] = static_cast<float>(y1);
      quad.corners[3][0] = static_cast<float>(x1);
      quad.corners[3][1] = static_cast<float>(y1);
      quad.tint[0] = tint[0];
      quad.tint[1] = tint[1];
      quad.tint[2] = tint[2];
      quad.alpha = alpha;
      save_frame_quads.push_back(quad);
    };
    // The baked save-screen backdrop is darkened 30% like TempBackground2_mc.
    const float backdrop_tint[3] = {0.30F, 0.30F, 0.30F};
    add_pixel_quad(save_menu->background_texture(), 0.0, 0.0, static_cast<double>(width),
                   static_cast<double>(height), backdrop_tint, 1.0F);
    const double stage_w = 1024.0 * stage_scale;
    const double stage_h = 768.0 * stage_scale;
    const float white_tint[3] = {1.0F, 1.0F, 1.0F};
    add_pixel_quad(&save_stage_texture, stage_x, stage_y, stage_x + stage_w,
                   stage_y + stage_h, white_tint, 1.0F);
    const auto stage_rect_quad = [&](const dao::render::Texture* texture,
                                     const dao::ui::save_layout::Rect& rect, float alpha) {
      add_pixel_quad(texture, stage_x + rect.x * stage_scale, stage_y + rect.y * stage_scale,
                     stage_x + (rect.x + rect.w) * stage_scale,
                     stage_y + (rect.y + rect.h) * stage_scale, white_tint, alpha);
    };
    const bool save_mode = save_state.mode == dao::ui::SaveMenuMode::Save;
    for (int button = 0; button < 4; ++button) {
      const float progress = static_cast<float>(std::clamp(
          save_state.button_rollover[static_cast<std::size_t>(button)], 0.0, 1.0));
      if (progress <= 0.001F) {
        continue;
      }
      const auto rect = dao::ui::save_layout::save_button_draw_rect(save_mode, button);
      stage_rect_quad(save_menu->hover_button_texture(button), rect, progress);
    }
    std::size_t first_row = 0;
    if (save_state.selected >=
        static_cast<std::size_t>(dao::ui::save_layout::kVisibleRows)) {
      first_row = save_state.selected - dao::ui::save_layout::kVisibleRows + 1;
    }
    const auto* group = save_state.group();
    const std::size_t count = group != nullptr ? group->slots.size() : 0;
    for (int row = 0; row < dao::ui::save_layout::kVisibleRows; ++row) {
      if (save_state.hover_row != row ||
          first_row + static_cast<std::size_t>(row) >= count ||
          first_row + static_cast<std::size_t>(row) == save_state.selected) {
        continue;
      }
      const float progress = static_cast<float>(std::clamp(
          save_state.row_rollover[static_cast<std::size_t>(row)], 0.0, 1.0));
      if (progress <= 0.001F) {
        continue;
      }
      const auto rect = dao::ui::save_layout::save_row_hover_rect(row);
      stage_rect_quad(save_menu->highlight_texture(), rect, progress * 0.55F);
    }
  };
  const auto update_save_rollovers = [&](double animation_dt) {
    if (screen != Screen::SaveSelect) {
      return;
    }
    const double step = animation_dt / (9.0 / 60.0);
    bool changed = false;
    for (std::size_t index = 0; index < save_state.button_rollover.size(); ++index) {
      const double target = static_cast<int>(index) == save_state.hover_button ? 1.0 : 0.0;
      double& progress = save_state.button_rollover[index];
      const double before = progress;
      if (progress < target) {
        progress = std::min(target, progress + step);
      } else if (progress > target) {
        progress = std::max(target, progress - step);
      }
      if (progress != before) {
        changed = true;
      }
    }
    for (std::size_t index = 0; index < save_state.row_rollover.size(); ++index) {
      const double target = static_cast<int>(index) == save_state.hover_row ? 1.0 : 0.0;
      double& progress = save_state.row_rollover[index];
      const double before = progress;
      if (progress < target) {
        progress = std::min(target, progress + step);
      } else if (progress > target) {
        progress = std::max(target, progress - step);
      }
      if (progress != before) {
        changed = true;
      }
    }
    if (changed && renderer != nullptr) {
      dirty = true;
    }
  };
  if (use_vulkan_menu && menu_overlay.ready()) {
    update_save_stage_texture();
    menu_overlay.preload_textures({&save_stage_texture});
  }
  const auto apply_video_settings = [&](const dao::ui::OptionsSettings& settings) {
    const bool applied = dao::platform::apply_video_mode(window, settings);
    const auto mode = dao::ui::options_resolution_mode(settings.resolution_index);
    if (mode.width > 0 && mode.height > 0) {
      width = mode.width;
      height = mode.height;
    }
    ensure_save_surface();
    return applied;
  };
  // Convert a window mouse position into the current logical frame used by the
  // main menu and Options/save overlays.  SDL_RenderSetLogicalSize converts
  // incoming event coordinates to logical pixels already; the Vulkan overlay
  // path mirrors its aspect-preserving letterbox transform manually.
  const auto logical_from_window = [&](int wx, int wy, double& lx, double& ly) -> bool {
    if (renderer != nullptr) {
      lx = wx;
      ly = wy;
      return true;
    }
    int window_width = width;
    int window_height = height;
    if (window != nullptr) {
      SDL_GetWindowSize(window, &window_width, &window_height);
    }
    if (window_width <= 0 || window_height <= 0 || width <= 0 || height <= 0) {
      return false;
    }
    const double scale =
        std::min(window_width / static_cast<double>(width),
                 window_height / static_cast<double>(height));
    if (scale <= 0.0) {
      return false;
    }
    const double ox = (window_width - width * scale) / 2.0;
    const double oy = (window_height - height * scale) / 2.0;
    lx = (wx - ox) / scale;
    ly = (wy - oy) / scale;
    return true;
  };
  const auto options_stage_from_window = [&](int wx, int wy, double& sx, double& sy) -> bool {
    double lx = 0.0;
    double ly = 0.0;
    if (!logical_from_window(wx, wy, lx, ly) || width <= 0 || height <= 0) {
      return false;
    }
    const double scale = std::min(width / 1920.0, height / 1080.0);
    const double ox = (width - 1024.0 * scale) / 2.0;
    const double oy = (height - 768.0 * scale) / 2.0;
    sx = (lx - ox) / scale;
    sy = (ly - oy) / scale;
    return true;
  };
  const auto chargen_stage_from_window = [&](int wx, int wy, double& sx, double& sy) -> bool {
    double lx = 0.0;
    double ly = 0.0;
    if (!logical_from_window(wx, wy, lx, ly) || width <= 0 || height <= 0) {
      return false;
    }
    const double scale = static_cast<double>(height) / dao::ui::kChargenStageHeight;
    const double ox = static_cast<double>(width) - dao::ui::kChargenStageWidth * scale;
    sx = (lx - ox) / scale;
    sy = (ly - 0.0) / scale;
    return true;
  };
  const auto menu_stage_from_window = [&](int wx, int wy, double& sx, double& sy) -> bool {
    double lx = 0.0;
    double ly = 0.0;
    if (!logical_from_window(wx, wy, lx, ly) || width <= 0 || height <= 0) {
      return false;
    }
    sx = lx * menu.stage_width / width;
    sy = ly * menu.stage_height / height;
    return true;
  };
  const auto save_stage_from_window = options_stage_from_window;
  std::vector<std::uint8_t> canvas;
  if (screen == Screen::SaveSelect) {
    if (use_vulkan_menu && menu_overlay.ready()) {
      update_save_stage_texture();
    } else {
      render_save_screen();
      if (renderer != nullptr) {
        SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
        SDL_RenderSetLogicalSize(renderer, width, height);
      }
    }
  } else if (screen == Screen::Options) {
    render_options_screen();
  } else {
    title.set_saved_games(menu_load_enabled);
    title.build_frame(0.0, width, height);
    if (renderer != nullptr) {
      ensure_save_surface();
      title.compose_cpu(save_canvas, width, height);
      SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
      SDL_RenderSetLogicalSize(renderer, width, height);
    }
  }
  if (!direct_save.empty()) {
    try {
      const auto save = dao::content::read_save(direct_save);
      launch_area = save.area().resref;
      launch_save = direct_save.string();
      launch_character = character_folder_from_path(launch_save);
      launch_requested = true;
      std::printf("dao-game: --load-save %s -> area %s\n", direct_save.string().c_str(),
                  launch_area.c_str());
      std::fflush(stdout);
    } catch (const std::exception& error) {
      std::fprintf(stderr, "dao-game: cannot load save %s: %s\n", direct_save.string().c_str(),
                   error.what());
      return 1;
    }
  }
  const auto activate_save = [&](const dao::ui::SaveMenuSlot* slot) -> bool {
    if (slot == nullptr) {
      status = "Load Game: no save selected";
      std::printf("dao-game: %s\n", status.c_str());
      std::fflush(stdout);
      return false;
    }
    try {
      const auto save = dao::content::read_save(slot->save_path);
      launch_area = save.area().resref;
      launch_save = slot->save_path.string();
      launch_character = character_folder_from_path(slot->save_path.string());
      launch_player.clear();
      launch_morph.clear();
      launch_requested = true;
      status = "Load Game: " + slot->label;
      std::printf("dao-game: %s -> area %s\n", status.c_str(), launch_area.c_str());
      std::fflush(stdout);
      return true;
    } catch (const std::exception& error) {
      status = std::string("Load Game failed: ") + error.what();
      std::printf("dao-game: %s\n", status.c_str());
      std::fflush(stdout);
      return false;
    }
  };
  int frame_count = 0;
  const auto activate_focus = [&]() {
    if (focus >= menu.rows.size()) {
      return;
    }
    const Row& row = menu.rows[focus];
    if (row.clip == "NewGameButton") {
      if (area_override) {
        // An explicit --area skips the picker: the caller already chose.
        std::printf("dao-game: New Game -> area %s\n", area.c_str());
        std::fflush(stdout);
        launch_area = area;
        launch_player = player;
        launch_morph = player_morph;
        launch_hero_gender = "male";
        launch_hero_race = "human";
        launch_hero_class = "warrior";
        launch_hero_name.clear();
        launch_hero_background.clear();
      launch_hero_properties.clear();
      launch_hero_abilities.clear();
      launch_hero_sound_set.clear();
    launch_hero_portrait.clear();
    launch_hero_difficulty.clear();
    launch_hero_morph.clear();
      launch_hero_morph_blob.clear();
        launch_character = allocate_character_folder();
        launch_requested = true;
        running = false;
        return;
      }
      // New Game opens character generation when its baked art is present;
      // otherwise fall back to the lightweight origin picker.
      if (chargen_ready) {
        chargen_menu.reset();
        screen = Screen::Chargen;
        SDL_StartTextInput();
        dirty = true;
        std::printf("dao-game: Character Generation\n");
      } else {
        screen = Screen::Origins;
        origin = 0;
        dirty = true;
        std::printf("dao-game: choose an origin (1-%d), Enter starts, Esc goes back\n",
                    origin_count);
      }
      std::fflush(stdout);
    } else if (row.clip == "QuitButton") {
      running = false;
    } else if (row.clip == "LoadGameButton") {
      if (!save_state.groups.empty() && save_state.group() != nullptr &&
          !save_state.group()->slots.empty()) {
        save_state.reset_hover();
        save_last_click_ticks = 0;
        save_last_click_index = static_cast<std::size_t>(-1);
        screen = Screen::SaveSelect;
        dirty = true;
        status = "Load Game: select a save";
        std::printf("dao-game: %s\n", status.c_str());
        std::fflush(stdout);
      } else {
        status = "Load Game: no save yet";
        std::printf("dao-game: %s\n", status.c_str());
        std::fflush(stdout);
      }
    } else if (row.clip == "OptionsButton") {
      dao::ui::OptionsSettings settings;
      (void)dao::ui::load_options_settings(documents_dir, settings);
      dao::platform::sync_video_settings(settings, window, width, height);
      options_state.open(settings);
      screen = Screen::Options;
      dirty = true;
      status = "Options";
      std::printf("dao-game: Options\n");
      std::fflush(stdout);
    } else {
      status = row.text + ": not wired yet";
      std::printf("dao-game: %s\n", status.c_str());
      std::fflush(stdout);
    }
  };
  if (activate) {
    SDL_Event press{};
    press.type = SDL_KEYDOWN;
    press.key.keysym.sym = SDLK_RETURN;
    SDL_PushEvent(&press);
    if (pick > 0) {
      SDL_Event digit{};
      digit.type = SDL_KEYDOWN;
      digit.key.keysym.sym = SDLK_1 + (pick - 1);
      SDL_PushEvent(&digit);
      SDL_PushEvent(&press);
    }
  }
  bool first_menu_iteration = true;
  // Retail boot: the EA and BioWare startup movies run before the title screen,
  // then the title's own black fade reveals the menu while the main theme starts.
  const bool boot_movies_enabled = [&] {
    const char* value = std::getenv("DAO_BOOT_MOVIES");
    if (value != nullptr && std::strcmp(value, "1") == 0) return true;
    if (value != nullptr && std::strcmp(value, "0") == 0) return false;
    return !skip_title_intro;
  }();
  const auto play_boot_movie = [&](const char* movie_name, const char* pcm_name,
                                   bool& skipped) -> bool {
    skipped = false;
    const auto movie_path =
        root / "packages" / "core" / "data" / "movies" / std::string(movie_name);
    dao::viewer::BikMovie movie;
    if (!movie.open(movie_path)) {
      std::printf("dao-game: startup movie %s unavailable\n", movie_name);
      std::fflush(stdout);
      return true;
    }
    double duration = movie.duration();
    std::printf("dao-game: playing startup movie %s (%.2fs)\n", movie_name, duration);
    std::fflush(stdout);
    if (duration <= 0.0) duration = 1.0;
    std::vector<std::int16_t> pcm;
    {
      std::ifstream pcm_file(title_anim_dir / pcm_name, std::ios::binary | std::ios::ate);
      if (pcm_file) {
        const auto size = static_cast<std::size_t>(pcm_file.tellg());
        pcm_file.seekg(0, std::ios::beg);
        pcm.resize(size / sizeof(std::int16_t));
        pcm_file.read(reinterpret_cast<char*>(pcm.data()),
                      static_cast<std::streamsize>(pcm.size() * sizeof(std::int16_t)));
      }
    }
    if (!pcm.empty() && menu_audio_ready) {
      menu_audio.play_movie(pcm);
    }
    bool software_movie = renderer != nullptr &&
                          !(use_vulkan_menu && menu_overlay.ready());
    SDL_Texture* movie_texture = nullptr;
    if (software_movie) {
      SDL_RenderSetLogicalSize(renderer, 0, 0);
      movie_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                        SDL_TEXTUREACCESS_STREAMING, movie.width(),
                                        movie.height());
    }
    std::vector<std::uint8_t> frame;
    bool quit = false;
    bool first_frame = true;
    const auto started = std::chrono::steady_clock::now();
    while (!quit) {
      SDL_Event event;
      while (SDL_PollEvent(&event) != 0) {
        if (event.type == SDL_QUIT) {
          quit = true;
        } else if (event.type == SDL_KEYDOWN &&
                   dao::input::effective_key(event.key) == SDLK_ESCAPE) {
          // Escape skips the startup movies and jumps straight to the settled
          // title screen; only closing the window quits the game.
          skipped = true;
        }
      }
      if (quit || skipped) break;
      const double seconds =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
      if (seconds >= duration) break;
      int frame_width = 0;
      int frame_height = 0;
      if (movie.image_at(seconds, frame, frame_width, frame_height)) {
        if (use_vulkan_menu && menu_overlay.ready()) {
          menu_overlay.set_image(std::move(frame), frame_width, frame_height);
          menu_overlay.set_aspect_override(static_cast<float>(frame_width) / frame_height);
          menu_overlay.present(window, frame_width, frame_height, true);
          frame.clear();
        } else if (movie_texture != nullptr) {
          SDL_UpdateTexture(movie_texture, nullptr, frame.data(), frame_width * 4);
          SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
          SDL_RenderClear(renderer);
          int output_width = 0;
          int output_height = 0;
          SDL_GetRendererOutputSize(renderer, &output_width, &output_height);
          const double scale = std::min(
              output_width / static_cast<double>(frame_width),
              output_height / static_cast<double>(frame_height));
          SDL_Rect destination{
              static_cast<int>((output_width - frame_width * scale) * 0.5),
              static_cast<int>((output_height - frame_height * scale) * 0.5),
              static_cast<int>(frame_width * scale),
              static_cast<int>(frame_height * scale)};
          SDL_RenderCopy(renderer, movie_texture, nullptr, &destination);
          SDL_RenderPresent(renderer);
        }
      }
      first_frame = false;
      SDL_Delay(15);
    }
    if (menu_audio_ready) {
      menu_audio.stop_movie();
    }
    if (movie_texture != nullptr) {
      SDL_DestroyTexture(movie_texture);
    }
    if (renderer != nullptr && !(use_vulkan_menu && menu_overlay.ready())) {
      SDL_RenderSetLogicalSize(renderer, width, height);
    }
    movie.close();
    (void)first_frame;
    return !quit;
  };
  if (boot_movies_enabled) {
    bool skipped = false;
    bool boot_ok = play_boot_movie("dragon_age_ea_logo.bik", "intro_ea.pcm", skipped);
    if (boot_ok && !skipped) {
      boot_ok = play_boot_movie("dragon_age_main.bik", "intro_main.pcm", skipped);
    }
    if (!boot_ok) {
      running = false;
    } else if (skipped) {
      title.settle_intro();
    } else {
      title.reset_intro();
    }
  }
  if (running) {
    start_menu_theme();
    play_menu_ui_sound("glo_gui/gui_start_show", -4.0);
  }
  int menu_refresh_hz = 120;
  if (window != nullptr) {
    const int display_index = SDL_GetWindowDisplayIndex(window);
    SDL_DisplayMode display_mode{};
    if (display_index >= 0 &&
        SDL_GetCurrentDisplayMode(display_index, &display_mode) == 0 &&
        display_mode.refresh_rate > 0) {
      menu_refresh_hz = display_mode.refresh_rate;
    } else if (display_index >= 0 &&
               SDL_GetDisplayMode(display_index, 0, &display_mode) == 0 &&
               display_mode.refresh_rate > 0) {
      menu_refresh_hz = display_mode.refresh_rate;
    }
  }
  const auto menu_frame_interval =
      std::chrono::nanoseconds(1000000000LL / std::max(1, menu_refresh_hz));
  auto menu_next_frame = std::chrono::steady_clock::now();
  auto last_anim_time = std::chrono::steady_clock::now();
  while (true) {
    if (!first_menu_iteration) {
      // Returned from the area viewer through Exit Game -> Exit: reset the
      // main menu and rediscover saves for the Load Game row.
      running = true;
      screen = Screen::Menu;
      SDL_StopTextInput();
      origin = 0;
      focus = 0;
      for (std::size_t index = 0; index < menu.rows.size(); ++index) {
        if (menu.rows[index].clip == "NewGameButton") {
          focus = index;
          break;
        }
      }
      launch_requested = false;
      launch_area.clear();
      launch_player.clear();
      launch_morph.clear();
      launch_save.clear();
      launch_character.clear();
      launch_hero_gender.clear();
      launch_hero_race.clear();
      launch_hero_class.clear();
      launch_hero_name.clear();
      launch_hero_background.clear();
      launch_hero_properties.clear();
      launch_hero_abilities.clear();
      launch_hero_sound_set.clear();
    launch_hero_portrait.clear();
    launch_hero_difficulty.clear();
    launch_hero_morph.clear();
      launch_hero_morph_blob.clear();
      dirty = true;
      frame_count = 0;
      last_anim_time = std::chrono::steady_clock::now();
      last_hover_row = -1;
      title.set_active_row(-1);
      if (skip_title_intro) {
        title.settle_intro();
      } else {
        title.reset_intro();
      }
      // The viewer can change Video options (resolution/full-screen) on the
      // shared window; restore the saved resolution so the returned menu and
      // any following area use the same back-buffer size.
      dao::ui::OptionsSettings restored_settings;
      if (!documents_dir.empty() &&
          dao::ui::load_options_settings(documents_dir, restored_settings)) {
        const auto restored_mode =
            dao::ui::options_resolution_mode(restored_settings.resolution_index);
        if (restored_mode.width > 0 && restored_mode.height > 0) {
          width = restored_mode.width;
          height = restored_mode.height;
        }
      }
      // After a Vulkan viewer ran, SDL's renderer cannot be re-created or used
      // (MangoHud aborts in SDL_CreateRenderer and sdl2-compat corrupts a
      // renderer that shared the Vulkan window).  Present the returned main
      // menu through the Vulkan overlay instead; the software/dummy path keeps
      // using SDL.
      const bool vulkan_menu = gpu && !headless_driver;
      if (vulkan_menu) {
        use_vulkan_menu = true;
        if (!menu_overlay.open(window)) {
          std::fprintf(stderr, "dao-game: Vulkan menu presenter unavailable after viewer\n");
          running = false;
          launch_requested = false;
          break;
        }
      } else {
        use_vulkan_menu = false;
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (renderer == nullptr) {
          std::fprintf(stderr, "dao-game: menu renderer after return: %s\n", SDL_GetError());
          running = false;
          launch_requested = false;
          break;
        }
        SDL_RenderSetLogicalSize(renderer, width, height);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                    SDL_TEXTUREACCESS_STATIC, menu.stage_width,
                                    menu.stage_height);
        save_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, width, height);
        save_surface_width = width;
        save_surface_height = height;
        save_canvas.assign(static_cast<std::size_t>(width) * height * 4, 0);
        if (texture == nullptr || save_texture == nullptr) {
          std::fprintf(stderr, "dao-game: menu texture after return: %s\n", SDL_GetError());
          running = false;
          launch_requested = false;
          break;
        }
      }
      SDL_SetWindowTitle(window, "Dragon Age: Origins — native runtime");
      if (!documents_dir.empty()) {
        try {
          const auto slots = dao::content::discover_save_slots(documents_dir);
          menu_load_enabled = !slots.empty();
          title.set_saved_games(menu_load_enabled);
          save_state.populate(slots);
        } catch (const std::exception&) {
        }
      }
      std::printf("dao-game: main menu restored\n");
      std::fflush(stdout);
    }
    first_menu_iteration = false;
    while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event) != 0) {
      if (event.type == SDL_QUIT) {
        running = false;
      } else if (event.type == SDL_TEXTINPUT && screen == Screen::Chargen) {
        const std::uint64_t before = chargen_menu.revision();
        chargen_menu.text_input(event.text.text);
        if (chargen_menu.revision() != before) {
          dirty = true;
        }
      } else if (event.type == SDL_KEYDOWN) {
        // Wayland can deliver keysym 0 for character keys; see dao/input/keyboard.hpp.
        const SDL_Keycode key = dao::input::effective_key(event.key);
        if (screen == Screen::Chargen) {
          const std::uint64_t before = chargen_menu.revision();
          switch (key) {
            case SDLK_LEFT:
            case SDLK_a:
              chargen_menu.key_left();
              break;
            case SDLK_RIGHT:
            case SDLK_d:
              chargen_menu.key_right();
              break;
            case SDLK_UP:
            case SDLK_w:
              chargen_menu.key_up();
              break;
            case SDLK_DOWN:
            case SDLK_s:
              chargen_menu.key_down();
              break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
            case SDLK_SPACE:
              chargen_menu.key_enter();
              break;
            case SDLK_ESCAPE:
              chargen_menu.key_escape();
              break;
            case SDLK_BACKSPACE:
              chargen_menu.key_backspace();
              break;
            default:
              break;
          }
          if (chargen_menu.revision() != before) {
            dirty = true;
          }
          finish_chargen_action();
          continue;
        }
        if (screen == Screen::Options) {
          auto& options = options_state;
          if (!options.keyboard_nav) {
            options.keyboard_nav = true;
            dirty = true;
          }
          if (options.remap_action >= 0) {
            if (key == SDLK_ESCAPE) {
              options.remap_action = -1;
            } else {
              std::string name;
              switch (key) {
                case SDLK_RETURN:
                  name = "Enter";
                  break;
                case SDLK_ESCAPE:
                  name = "Esc";
                  break;
                case SDLK_LCTRL:
                  name = "LCtrl";
                  break;
                case SDLK_RCTRL:
                  name = "RCtrl";
                  break;
                case SDLK_LSHIFT:
                  name = "LShift";
                  break;
                case SDLK_RSHIFT:
                  name = "RShift";
                  break;
                case SDLK_LALT:
                  name = "LAlt";
                  break;
                case SDLK_RALT:
                  name = "RAlt";
                  break;
                case SDLK_SPACE:
                  name = "Space";
                  break;
                case SDLK_TAB:
                  name = "Tab";
                  break;
                case SDLK_BACKSPACE:
                  name = "Backspace";
                  break;
                case SDLK_PRINTSCREEN:
                  name = "PrintScreen";
                  break;
                default: {
                  const char* raw = SDL_GetKeyName(key);
                  name = raw != nullptr ? raw : "";
                  if (name.rfind("Keypad ", 0) == 0) {
                    name = "Numpad" + name.substr(7);
                  }
                  break;
                }
              }
              if (event.key.keysym.mod & KMOD_CTRL) {
                name = "Ctrl + " + name;
              }
              if (event.key.keysym.mod & KMOD_ALT) {
                name = "Alt + " + name;
              }
              if ((event.key.keysym.mod & KMOD_SHIFT) && key != SDLK_LSHIFT &&
                  key != SDLK_RSHIFT) {
                name = "Shift + " + name;
              }
              options.set_key_binding(options.remap_action, options.remap_column, name);
              options.remap_action = -1;
            }
            dirty = true;
            continue;
          }
          if (key == SDLK_ESCAPE) {
            options.cancel();
            screen = Screen::Menu;
            dirty = true;
            std::printf("dao-game: Options cancelled\n");
            std::fflush(stdout);
            continue;
          }
          if ((key == SDLK_LEFT || key == SDLK_a || key == SDLK_TAB) &&
              options.open_picker < 0) {
            const int tab = static_cast<int>(options.tab);
            options.select_tab((tab + static_cast<int>(dao::ui::kOptionsTabCount) - 1) %
                               static_cast<int>(dao::ui::kOptionsTabCount));
            dirty = true;
          } else if ((key == SDLK_RIGHT || key == SDLK_d) && options.open_picker < 0) {
            const int tab = static_cast<int>(options.tab);
            options.select_tab((tab + 1) % static_cast<int>(dao::ui::kOptionsTabCount));
            dirty = true;
          } else if ((key == SDLK_UP || key == SDLK_w) && options.open_picker >= 0) {
            if (options.picker_hover > 0) {
              --options.picker_hover;
              dirty = true;
            }
          } else if ((key == SDLK_DOWN || key == SDLK_s) && options.open_picker >= 0) {
            options.picker_hover += 1;
            dirty = true;
          } else if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) &&
                     options.open_picker >= 0) {
            options.pick_picker(options.open_picker, options.picker_hover);
            dirty = true;
          }
          continue;
        }
        if (screen == Screen::SaveSelect) {
          if (key == SDLK_UP || key == SDLK_w) {
            save_state.reset_hover();
            save_state.move_selection(-1);
            dirty = true;
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          } else if (key == SDLK_DOWN || key == SDLK_s) {
            save_state.reset_hover();
            save_state.move_selection(1);
            dirty = true;
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          } else if (key == SDLK_LEFT || key == SDLK_a || key == SDLK_TAB ||
                     key == SDLK_RIGHT || key == SDLK_d) {
            save_state.reset_hover();
            save_state.next_character();
            dirty = true;
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            if (activate_save(save_state.selected_slot())) {
              running = false;
            }
          } else if (key == SDLK_ESCAPE) {
            save_state.reset_hover();
            screen = Screen::Menu;
            dirty = true;
            title.set_active_row(-1);
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            std::printf("dao-game: Load Game cancelled\n");
            std::fflush(stdout);
          } else if (key == SDLK_DELETE || key == SDLK_BACKSPACE) {
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            status = "Delete Save: not wired yet";
            std::printf("dao-game: %s\n", status.c_str());
            std::fflush(stdout);
          }
          continue;
        }
        if (screen == Screen::Origins) {
          if (key >= SDLK_1 && key < SDLK_1 + origin_count) {
            origin = static_cast<int>(key - SDLK_1);
            dirty = true;
          } else if (key == SDLK_UP || key == SDLK_w) {
            origin = (origin + origin_count - 1) % origin_count;
            dirty = true;
          } else if (key == SDLK_DOWN || key == SDLK_s) {
            origin = (origin + 1) % origin_count;
            dirty = true;
          } else if (key == SDLK_ESCAPE) {
            screen = Screen::Menu;
            dirty = true;
          } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) {
            area = origins[origin].area;
            player = origins[origin].player;
            player_morph = origins[origin].player_morph;
            std::printf("dao-game: %s -> area %s\n", origins[origin].name.c_str(),
                        area.c_str());
            std::fflush(stdout);
            launch_area = area;
            launch_player = player;
            launch_morph = player_morph;
            launch_hero_gender.clear();
            launch_hero_race.clear();
            launch_hero_class.clear();
            launch_hero_name.clear();
            launch_hero_background.clear();
      launch_hero_properties.clear();
      launch_hero_abilities.clear();
      launch_hero_sound_set.clear();
    launch_hero_portrait.clear();
    launch_hero_difficulty.clear();
    launch_hero_morph.clear();
      launch_hero_morph_blob.clear();
            launch_character = allocate_character_folder();
            launch_requested = true;
            running = false;
          }
          if (dirty) {
            std::string title = "Dragon Age: Origins — ";
            title += origins[origin].name;
            title += " (";
            title += origins[origin].area;
            title += ") — Enter starts, Esc goes back";
            SDL_SetWindowTitle(window, title.c_str());
            std::printf("dao-game: origin %d of %d: %s (%s)\n", origin + 1, origin_count,
                        origins[origin].name.c_str(), origins[origin].area.c_str());
            std::fflush(stdout);
          }
          continue;
        }
        if (screen == Screen::Menu) {
          auto move_focus = [&](int direction) {
            const int total = static_cast<int>(menu.rows.size());
            if (total <= 0) return;
            int next = static_cast<int>(focus);
            for (int step = 0; step < total; ++step) {
              next = (next + direction + total) % total;
              if (title.row_visible(next) && title.row_enabled(next)) {
                focus = static_cast<std::size_t>(next);
                title.set_active_row(next);
                play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
                dirty = true;
                break;
              }
            }
          };
          switch (key) {
            case SDLK_ESCAPE:
              running = false;
              break;
            case SDLK_UP:
            case SDLK_w:
              move_focus(-1);
              break;
            case SDLK_DOWN:
            case SDLK_s:
              move_focus(1);
              break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
            case SDLK_SPACE:
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              activate_focus();
              break;
            default:
              break;
          }
        }
      } else if (event.type == SDL_MOUSEMOTION && screen == Screen::Menu) {
        double lx = 0.0;
        double ly = 0.0;
        if (logical_from_window(event.motion.x, event.motion.y, lx, ly)) {
          const int row = title.row_at(static_cast<float>(lx), static_cast<float>(ly),
                                       width, height);
          if (row != last_hover_row) {
            last_hover_row = row;
            title.set_active_row(row);
            if (row >= 0) {
              focus = static_cast<std::size_t>(row);
              dirty = true;
              play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
            }
          }
        }
      } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::Menu) {
        double lx = 0.0;
        double ly = 0.0;
        if (logical_from_window(event.button.x, event.button.y, lx, ly)) {
          const int row = title.row_at(static_cast<float>(lx), static_cast<float>(ly),
                                       width, height);
          if (row >= 0) {
            focus = static_cast<std::size_t>(row);
            last_hover_row = row;
            title.set_active_row(row);
            dirty = true;
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            activate_focus();
          }
        }
      } else if (event.type == SDL_MOUSEMOTION && screen == Screen::SaveSelect) {
        double sx = 0.0;
        double sy = 0.0;
        if (save_stage_from_window(event.motion.x, event.motion.y, sx, sy)) {
          const int hover_button = save_menu->button_at(save_state, sx, sy);
          const int hover_row = save_menu->hover_row_at(save_state, sx, sy);
          const bool button_changed = save_state.hover_button != hover_button;
          const bool row_changed = save_state.hover_row != hover_row;
          save_state.hover_button = hover_button;
          save_state.hover_row = hover_row;
          if (button_changed && hover_button >= 0) {
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          } else if (row_changed && hover_row >= 0) {
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          }
          // Hover feedback is GPU-quad animation; no full-stage recomposite.
        }
      } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::SaveSelect) {
        double sx = 0.0;
        double sy = 0.0;
        if (save_stage_from_window(event.button.x, event.button.y, sx, sy)) {
          using namespace dao::ui::save_layout;
          const int button = save_menu->button_at(save_state, sx, sy);
          if (button >= 0) {
            save_state.reset_hover();
            if (button == static_cast<int>(dao::ui::SaveMenuButton::Primary)) {
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              if (activate_save(save_state.selected_slot())) {
                running = false;
              }
            } else if (button == static_cast<int>(dao::ui::SaveMenuButton::SwitchCharacter)) {
              save_state.next_character();
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              dirty = true;
            } else if (button == static_cast<int>(dao::ui::SaveMenuButton::Cancel)) {
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              screen = Screen::Menu;
              title.set_active_row(-1);
              dirty = true;
              std::printf("dao-game: Load Game cancelled\n");
              std::fflush(stdout);
            } else if (button == static_cast<int>(dao::ui::SaveMenuButton::Delete)) {
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              status = "Delete Save: not wired yet";
              std::printf("dao-game: %s\n", status.c_str());
              std::fflush(stdout);
            }
          } else if (const int row = save_menu->hover_row_at(save_state, sx, sy); row >= 0) {
            const auto* group = save_state.group();
            const std::size_t count = group != nullptr ? group->slots.size() : 0;
            std::size_t first_row = 0;
            if (save_state.selected >= static_cast<std::size_t>(kVisibleRows)) {
              first_row = save_state.selected - kVisibleRows + 1;
            }
            const std::size_t picked = first_row + static_cast<std::size_t>(row);
            if (picked < count) {
              const Uint32 now = SDL_GetTicks();
              const bool double_click =
                  save_state.selected == picked && save_last_click_index == picked &&
                  now - save_last_click_ticks <= 300;
              save_state.selected = picked;
              save_state.reset_hover();
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              dirty = true;
              if (double_click || event.button.clicks >= 2) {
                save_last_click_ticks = 0;
                save_last_click_index = static_cast<std::size_t>(-1);
                if (activate_save(save_state.selected_slot())) {
                  running = false;
                }
              } else {
                save_last_click_ticks = now;
                save_last_click_index = picked;
              }
            }
          }
        }
      } else if (event.type == SDL_MOUSEMOTION && screen == Screen::Chargen) {
        double sx = 0.0;
        double sy = 0.0;
        if (chargen_stage_from_window(event.motion.x, event.motion.y, sx, sy)) {
          if (chargen_preview_dragging) {
            if ((event.motion.state & SDL_BUTTON_LMASK) != 0) {
              const double delta = sx - chargen_drag_last_x;
              chargen_drag_last_x = sx;
              chargen_preview_yaw += delta * 0.008;
              dirty = true;
            } else {
              chargen_preview_dragging = false;
            }
          }
          if (!chargen_preview_dragging) {
            const std::uint64_t before = chargen_menu.revision();
            chargen_menu.pointer_move(sx, sy);
            if (chargen_menu.revision() != before) {
              dirty = true;
            }
          }
        }
      } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::Chargen) {
        double sx = 0.0;
        double sy = 0.0;
        if (chargen_stage_from_window(event.button.x, event.button.y, sx, sy)) {
          if (std::getenv("DAO_CHARGEN_INPUT_DEBUG") != nullptr) {
            std::fprintf(stderr, "chargen click win %d,%d -> stage %.1f,%.1f\n", event.button.x,
                         event.button.y, sx, sy);
          }
          if (sx <= dao::ui::kChargenDragRight && sy >= 0.0 &&
              sy <= dao::ui::kChargenStageHeight) {
            // Left-drag in the 3D stage orbits the character turntable.
            chargen_preview_dragging = true;
            chargen_drag_last_x = sx;
            dirty = true;
          } else {
            const std::uint64_t before = chargen_menu.revision();
            chargen_menu.pointer_move(sx, sy);
            chargen_menu.click(sx, sy);
            if (chargen_menu.revision() != before) {
              dirty = true;
            }
            finish_chargen_action();
          }
        }
      } else if (event.type == SDL_MOUSEBUTTONUP &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::Chargen) {
        if (chargen_preview_dragging) {
          chargen_preview_dragging = false;
          // Force one crisp, full-cap frame now that the orbit drag settled.
          chargen_preview_last_body_key.clear();
          dirty = true;
        }
      } else if (event.type == SDL_MOUSEWHEEL && screen == Screen::Chargen) {
        const std::uint64_t before = chargen_menu.revision();
        if (event.wheel.y > 0) {
          chargen_menu.key_up();
        } else if (event.wheel.y < 0) {
          chargen_menu.key_down();
        }
        if (chargen_menu.revision() != before) {
          dirty = true;
        }
      } else if (event.type == SDL_MOUSEMOTION && screen == Screen::Options) {
        double sx = 0.0;
        double sy = 0.0;
        if (options_stage_from_window(event.motion.x, event.motion.y, sx, sy)) {
          bool changed = false;
          if (options_state.keyboard_nav) {
            options_state.keyboard_nav = false;
            changed = true;
          }
          const int hover_tab = options_menu->tab_at(sx, sy);
          const int hover_button = options_menu->action_button_at(sx, sy);
          const dao::ui::OptionsControlHit hit =
              options_menu->control_at(options_state.tab, sx, sy);
          const bool hover_changed =
              options_state.hover_tab != hover_tab || options_state.hover_button != hover_button ||
              options_state.hover_control != hit.control;
          const bool entered_target =
              (hover_tab >= 0 && options_state.hover_tab != hover_tab) ||
              (hover_button >= 0 && options_state.hover_button != hover_button) ||
              (hit.control >= 0 && options_state.hover_control != hit.control);
          // Hover fields feed click/keyboard state; mouse motion alone does not
          // request a full-resolution menu redraw.
          options_state.hover_tab = hover_tab;
          options_state.hover_button = hover_button;
          options_state.hover_control = hit.control;
          if (options_state.open_picker >= 0) {
            const int hover_picker = options_menu->picker_entry_at(options_state, sx, sy);
            if (hover_picker != options_state.picker_hover && hover_picker >= 0) {
              play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
            }
            options_state.picker_hover = hover_picker;
          }
          if (hover_changed && entered_target) {
            play_menu_ui_sound("glo_gui/gui_rollover", -4.0);
          }
          if (options_state.dragged_slider >= 0) {
            options_state.set_slider_percent(
                options_state.dragged_slider,
                options_menu->slider_percent_at(options_state.tab,
                                                 options_state.dragged_slider, sx));
            changed = true;
          }
          const dao::ui::OptionsKeyHit key_hit =
              options_menu->keybind_at(options_state, sx, sy);
          options_state.hover_key_action = key_hit.action;
          options_state.hover_key_column = key_hit.column;
          if (changed) {
            dirty = true;
          }
        }
      } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::Options) {
        double sx = 0.0;
        double sy = 0.0;
        if (options_stage_from_window(event.button.x, event.button.y, sx, sy)) {
          options_state.keyboard_nav = false;
          if (options_state.open_picker >= 0) {
            const int entry = options_menu->picker_entry_at(options_state, sx, sy);
            if (entry >= 0) {
              options_state.pick_picker(options_state.open_picker, entry);
            } else {
              options_state.close_picker();
            }
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            dirty = true;
          } else if (const int tab = options_menu->tab_at(sx, sy); tab >= 0) {
            options_state.select_tab(tab);
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            dirty = true;
          } else if (const int button = options_menu->action_button_at(sx, sy); button >= 0) {
            play_menu_ui_sound("glo_gui/gui_button1", -3.0);
            if (button == 0) {
              const bool video_changed =
                  options_state.settings.resolution_index !=
                      options_state.initial.resolution_index ||
                  options_state.settings.fullscreen != options_state.initial.fullscreen;
              (void)dao::ui::save_options_settings(documents_dir, options_state.settings);
              if (video_changed) {
                apply_video_settings(options_state.settings);
                std::printf("dao-game: Options applied %dx%d fullscreen=%d\n", width,
                            height, options_state.settings.fullscreen ? 1 : 0);
              }
              options_state.initial = options_state.settings;
              screen = Screen::Menu;
              std::printf("dao-game: Options -> OK\n");
            } else if (button == 1) {
              options_state.cancel();
              screen = Screen::Menu;
              std::printf("dao-game: Options -> Cancel\n");
            } else if (button == 2) {
              options_state.restore_tab_defaults();
              std::printf("dao-game: Options -> Restore Defaults\n");
            }
            std::fflush(stdout);
            dirty = true;
          } else {
            const dao::ui::OptionsControlHit hit =
                options_menu->control_at(options_state.tab, sx, sy);
            if (hit.control >= 0) {
              options_state.click_control(hit.control, hit.part);
              if (hit.part == 0 && options_state.dragged_slider == hit.control) {
                options_state.set_slider_percent(
                    hit.control,
                    options_menu->slider_percent_at(options_state.tab, hit.control, sx));
              }
              play_menu_ui_sound("glo_gui/gui_button1", -3.0);
              dirty = true;
            } else {
              const dao::ui::OptionsKeyHit key_hit =
                  options_menu->keybind_at(options_state, sx, sy);
              if (key_hit.action >= 0) {
                options_state.remap_action = key_hit.action;
                options_state.remap_column = key_hit.column;
                play_menu_ui_sound("glo_gui/gui_button1", -3.0);
                dirty = true;
              }
            }
          }
        }
      } else if (event.type == SDL_MOUSEBUTTONUP &&
                 event.button.button == SDL_BUTTON_LEFT && screen == Screen::Options) {
        options_state.dragged_slider = -1;
        options_state.active_slider = -1;
        dirty = true;
      } else if (event.type == SDL_MOUSEWHEEL && screen == Screen::Options) {
        if (options_state.tab == dao::ui::OptionsTab::Controls) {
          options_state.scroll_keybindings(event.wheel.y > 0 ? -66 : 66);
          dirty = true;
        }
      }
    }
    if (screen == Screen::Chargen && chargen_menu.consume_voice_preview()) {
      const std::string soundset = chargen_menu.appearance_sound_set();
      std::printf("dao-game: voice preview %s\n", soundset.c_str());
      if (menu_audio_ready && !soundset.empty()) {
        auto pcm = dao::viewer::decode_soundset_preview(root, soundset, 48000);
        if (!pcm.empty()) {
          menu_audio.play_ui_preview(pcm);
        }
      }
      std::fflush(stdout);
    }
    if (dirty) {
      if (screen == Screen::Chargen) {
        if (use_vulkan_menu && menu_overlay.ready()) {
          build_chargen_gpu_quads();
        } else {
          render_chargen_screen();
        }
      } else if (screen == Screen::SaveSelect) {
        if (use_vulkan_menu && menu_overlay.ready()) {
          update_save_stage_texture();
        } else {
          render_save_screen();
          if (renderer != nullptr) {
            SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
            SDL_RenderSetLogicalSize(renderer, width, height);
          }
        }
        if (const auto* selected = save_state.selected_slot(); selected != nullptr) {
          std::printf("dao-game: selected save -> %s\n", selected->label.c_str());
        }
      } else if (screen == Screen::Options) {
        if (use_vulkan_menu && menu_overlay.ready()) {
          build_options_gpu_quads();
        } else {
          render_options_screen();
          if (renderer != nullptr) {
            SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
            SDL_RenderSetLogicalSize(renderer, width, height);
          }
        }
      } else if (focus < menu.rows.size()) {
        std::printf("dao-game: focus -> %s\n", menu.rows[focus].text.c_str());
      }
      std::fflush(stdout);
      dirty = false;
    }

    const auto animation_now = std::chrono::steady_clock::now();
    double animation_dt =
        std::chrono::duration<double>(animation_now - last_anim_time).count();
    last_anim_time = animation_now;
    animation_dt = std::clamp(animation_dt, 0.0, 0.1);
    update_save_rollovers(animation_dt);
    if (screen == Screen::Chargen && !(use_vulkan_menu && menu_overlay.ready())) {
      update_chargen_portrait();
      update_chargen_preview(animation_dt);
      if (renderer != nullptr) {
        render_chargen_screen();
      }
    }
    if (screen == Screen::Menu) {
      if (use_vulkan_menu && menu_overlay.ready()) {
        const auto& quads = title.build_frame(animation_dt, width, height);
        menu_overlay.set_aspect_override(static_cast<float>(width) / height);
        menu_overlay.present_quads(window, quads, width, height, true);
      } else if (renderer != nullptr) {
        title.build_frame(animation_dt, width, height);
        ensure_save_surface();
        title.compose_cpu(save_canvas, width, height);
        SDL_UpdateTexture(save_texture, nullptr, save_canvas.data(), width * 4);
        SDL_RenderSetLogicalSize(renderer, width, height);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_Rect destination{0, 0, width, height};
        SDL_RenderCopy(renderer, save_texture, nullptr, &destination);
        SDL_RenderPresent(renderer);
      }
    } else if (screen == Screen::Chargen && use_vulkan_menu && menu_overlay.ready()) {
      update_chargen_portrait();
      update_chargen_preview(animation_dt);
      build_chargen_gpu_quads();
      menu_overlay.set_aspect_override(static_cast<float>(width) / height);
      const double chargen_scale =
          static_cast<double>(height) / dao::ui::kChargenStageHeight;
      const double panel_edge = static_cast<double>(width) -
                                (dao::ui::kChargenStageWidth - dao::ui::kChargenPanelLeft) *
                                    chargen_scale;
      const int chargen_preview_w =
          std::max(0, static_cast<int>(std::lround(std::min<double>(panel_edge, width))));
      const bool bust_screen = chargen_menu.screen() == dao::ui::ChargenScreen::Appearance;
      const auto stage_scene = [&](dao::render::Backend& backend, int, int) {
        if (chargen_preview_w <= 0 || !chargen_stage || !chargen_stage->ready() ||
            !chargen_body.has_value() || !chargen_body->active) {
          return;
        }
        std::vector<dao::viewer::PaperdollPart> parts;
        dao::viewer::PaperdollPart body_part;
        body_part.meshes = &chargen_body->live;
        body_part.items = &chargen_body->items;
        if (!chargen_body->palette.empty()) {
          body_part.palette = &chargen_body->palette;
        }
        parts.push_back(body_part);
        for (const auto& weapon : chargen_weapons) {
          if (!weapon.body || !weapon.body->active || weapon.body->live.empty() ||
              weapon.body->live.size() != weapon.body->items.size()) {
            continue;
          }
          const dao::render::Mat4* node = chargen_body->node_world(weapon.socket);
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
        const bool character_changed = chargen_body_key != chargen_gpu_last_body_key ||
                                       chargen_gpu_last_body_key.empty();
        if (chargen_stage->draw_to_backend(backend, parts, width, height, chargen_preview_w,
                                           height, bust_screen, chargen_preview_yaw,
                                           chargen_fx_time, character_changed)) {
          chargen_gpu_last_body_key = chargen_body_key;
        }
      };
      menu_overlay.present_quads_with_scene(window, chargen_quads, width, height, true,
                                            stage_scene);
    } else if (screen == Screen::SaveSelect && use_vulkan_menu && menu_overlay.ready()) {
      build_save_frame_quads();
      menu_overlay.set_aspect_override(static_cast<float>(width) / height);
      menu_overlay.present_quads(window, save_frame_quads, width, height, true);
    } else if (screen == Screen::Options && use_vulkan_menu && menu_overlay.ready()) {
      // Keep the animated main-menu backdrop advancing behind the Options
      // overlay and present every frame, so the menu keeps running at the
      // normal refresh rate and the game never looks frozen.
      build_options_frame(animation_dt);
      menu_overlay.set_aspect_override(static_cast<float>(width) / height);
      menu_overlay.present_quads(window, options_frame_quads, width, height, true);
    } else if (use_vulkan_menu && menu_overlay.ready()) {
      menu_overlay.set_aspect_override(static_cast<float>(width) / height);
      menu_overlay.present(window, width, height, true);
    } else if (renderer != nullptr) {
      SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
      SDL_RenderClear(renderer);
      SDL_Rect destination{0, 0, width, height};
      SDL_RenderCopy(renderer, save_texture, nullptr, &destination);
      SDL_RenderPresent(renderer);
    }
    ++frame_count;

    if (frames > 0 && frame_count >= frames) {
      running = false;
    }
    menu_next_frame += menu_frame_interval;
    const auto menu_now = std::chrono::steady_clock::now();
    if (menu_next_frame > menu_now) {
      std::this_thread::sleep_until(menu_next_frame);
    } else if (menu_now - menu_next_frame > menu_frame_interval * 4) {
      menu_next_frame = menu_now;
    }
    }
    if (!launch_requested) {
      break;
    }
    // Release the menu presenter before the viewer/loading screen takes over
    // the window.  GPU paths no longer use any SDL renderer; the software
    // viewer creates its own on the shared window.
    menu_overlay.close();
    use_vulkan_menu = false;
    menu_audio.stop_menu_theme();
    if (save_texture != nullptr) {
      SDL_DestroyTexture(save_texture);
      save_texture = nullptr;
    }
    if (texture != nullptr) {
      SDL_DestroyTexture(texture);
      texture = nullptr;
    }
    if (renderer != nullptr) {
      SDL_DestroyRenderer(renderer);
      renderer = nullptr;
    }
    const bool returned_to_menu =
        run_viewer(window, launch_area, launch_player, launch_morph, launch_save,
                   launch_character, launch_hero_gender, launch_hero_race, launch_hero_class,
                   launch_hero_name, launch_hero_background, launch_hero_properties,
                   launch_hero_abilities, launch_hero_sound_set, launch_hero_portrait,
                   launch_hero_difficulty, launch_hero_morph, launch_hero_morph_blob,
                   launch_save.empty());
    if (!returned_to_menu) {
      break;
    }
    start_menu_theme();
    play_menu_ui_sound("glo_gui/gui_start_show", -4.0);
  }

  if (menu_backdrop_thread.joinable()) {
    menu_backdrop_thread.join();
  }

  if (!shot.empty()) {
    if (screen == Screen::Menu) {
      title.build_frame(0.0, width, height);
      title.compose_cpu(save_canvas, width, height);
    } else if (screen == Screen::Chargen) {
      update_chargen_portrait();
      update_chargen_preview(0.0);
      if (use_vulkan_menu && menu_overlay.ready()) {
        build_chargen_gpu_quads();
        compose_display_quads(chargen_quads, save_canvas, width, height);
      } else {
        render_chargen_screen();
      }
    } else if (screen == Screen::SaveSelect) {
      if (use_vulkan_menu && menu_overlay.ready()) {
        update_save_stage_texture();
        build_save_frame_quads();
        compose_display_quads(save_frame_quads, save_canvas, width, height);
      } else {
        render_save_screen();
      }
    } else if (screen == Screen::Options && use_vulkan_menu) {
      if (!options_quads.empty()) {
        build_options_frame(0.0);
        compose_display_quads(options_frame_quads, save_canvas, width, height);
      } else {
        render_options_screen();
      }
    }
    if (write_bmp(save_canvas.data(), width, height, shot)) {
      std::printf("dao-game: wrote %s (screen %s)\n", shot.c_str(),
                  screen == Screen::Chargen
                      ? "chargen"
                      : (screen == Screen::SaveSelect
                             ? "save-select"
                             : (screen == Screen::Options
                                    ? "options"
                                    : (focus < menu.rows.size() ? menu.rows[focus].text.c_str()
                                                                : "title"))));
    }
  }

  menu_overlay.close();
  if (save_texture != nullptr) {
    SDL_DestroyTexture(save_texture);
  }
  if (texture != nullptr) {
    SDL_DestroyTexture(texture);
  }
  if (renderer != nullptr) {
    SDL_DestroyRenderer(renderer);
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
