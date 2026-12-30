#include "dao/ui/save_menu.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include "dao/platform/platform.hpp"
#include "dao/render/dds.hpp"
#include "dao/ui/font_face.hpp"
#include "dao/ui/save_menu_layout.hpp"

namespace dao::ui {

namespace {

constexpr int kStageWidth = 1024;
constexpr int kStageHeight = 768;
constexpr std::uint8_t kGold[4] = {206, 184, 116, 255};
constexpr std::uint8_t kGoldDim[4] = {138, 124, 100, 255};
constexpr std::uint8_t kGoldSoft[4] = {150, 130, 84, 255};
constexpr std::uint8_t kWhite[4] = {255, 255, 255, 255};
constexpr std::uint8_t kDarkText[4] = {33, 23, 12, 255};
constexpr std::uint8_t kBorder[4] = {166, 166, 124, 180};
constexpr std::uint8_t kShadow[4] = {10, 6, 2, 180};
constexpr std::uint8_t kButtonFill[4] = {28, 19, 10, 210};
constexpr std::uint8_t kButtonDim[4] = {0, 0, 0, 150};
constexpr std::uint8_t kThumbBacking[4] = {0, 0, 0, 220};
constexpr int kListX = static_cast<int>(save_layout::kListX);
constexpr int kListY = static_cast<int>(save_layout::kListY);
constexpr int kListWidth = static_cast<int>(save_layout::kListWidth);
constexpr int kListHeight = static_cast<int>(save_layout::kListHeight);
constexpr int kRowStride = static_cast<int>(save_layout::kRowStride);
constexpr int kRowHeight = static_cast<int>(save_layout::kRowHeight);
constexpr int kVisibleRows = save_layout::kVisibleRows;

std::string clean_text(std::string value) {
  while (!value.empty() && (value.back() == '\0' || value.back() == '\r' ||
                            value.back() == '\n' || value.back() == ' ')) {
    value.pop_back();
  }
  std::size_t start = 0;
  while (start < value.size() &&
         (value[start] == '\0' || value[start] == '\r' || value[start] == '\n' ||
          value[start] == ' ')) {
    ++start;
  }
  return value.substr(start);
}

std::string format_duration(std::uint32_t seconds) {
  const std::uint32_t hours = seconds / 3600;
  const std::uint32_t minutes = (seconds / 60) % 60;
  const std::uint32_t secs = seconds % 60;
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%u:%02u:%02u", hours, minutes, secs);
  return buffer;
}

std::string format_file_mtime(const std::filesystem::path& path) {
  std::error_code error;
  const auto file_time = std::filesystem::last_write_time(path, error);
  if (error) {
    return {};
  }
  const auto adjusted = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      file_time - std::filesystem::file_time_type::clock::now() +
      std::chrono::system_clock::now());
  const std::time_t time = std::chrono::system_clock::to_time_t(adjusted);
  const std::tm local = dao::platform::local_time(time);
  // DateTimeLocalization en-us 0xa2 row 1: "[12h]:[mm] [AM/PM], [d]/[M]/[yyyy]".
  // Hour/day/month are not zero-padded (12h = %d, mm = %02d).
  const int hour12 = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
  const char* meridiem = local.tm_hour < 12 ? "AM" : "PM";
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%d:%02d %s, %d/%d/%d", hour12, local.tm_min,
                meridiem, local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
  return buffer;
}

std::string slot_display_label(const dao::content::SaveSlotInfo& slot,
                               const std::string& area) {
  const std::string& folder = slot.save_folder;
  const auto underscore = folder.find('_');
  const std::string prefix = underscore == std::string::npos ? folder : folder.substr(0, underscore);
  std::string number = underscore == std::string::npos ? std::string() : folder.substr(underscore + 1);
  if (!number.empty() && !std::all_of(number.begin(), number.end(),
                                      [](unsigned char c) { return std::isdigit(c) != 0; })) {
    number.clear();
  }
  const std::string custom = slot.metadata ? clean_text(slot.metadata->save_name) : std::string();
  const std::string tail = !custom.empty() ? custom : area;
  // DAODecomp SaveLoadProxy::AddSaveFileInfo: prefix is empty for manual
  // slots, QuickSave_* -> LOC_QUICK_SAVE, AutoSave_* -> LOC_AUTOSAVE,
  // PostCampaign_* -> LOC_POSTCAMPAIGN; the " (N) - " separator is only
  // inserted when a prefix is present (0x52173/0x618db/0x6074a).
  if (prefix == "QuickSave" && !number.empty()) {
    return "Quick Save (" + number + ") - " + tail;
  }
  if (prefix == "AutoSave" && !number.empty()) {
    return "Auto-save (" + number + ") - " + tail;
  }
  if (prefix == "PostCampaign" && !number.empty()) {
    return "Post-Campaign Save (" + number + ") - " + tail;
  }
  if (!custom.empty()) {
    return custom;
  }
  return !area.empty() ? area : folder;
}

SaveMenuImage read_image(const std::filesystem::path& directory, const std::string& name) {
  SaveMenuImage image;
  std::ifstream size_handle(directory / (name + ".size"));
  int width = 0;
  int height = 0;
  if (!(size_handle >> width >> height) || width <= 0 || height <= 0) {
    return image;
  }
  std::ifstream handle(directory / (name + ".rgba"), std::ios::binary);
  if (!handle) {
    return image;
  }
  const std::size_t expected =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
  std::vector<std::uint8_t> bytes(expected);
  handle.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(expected));
  if (handle.gcount() != static_cast<std::streamsize>(expected)) {
    return image;
  }
  image.width = width;
  image.height = height;
  image.rgba = std::move(bytes);
  return image;
}

std::unique_ptr<FontFace> load_serif_face(int pixel_height) {
  for (const char* candidate :
       {"/usr/share/fonts/noto/NotoSerif-Regular.ttf",
        "/usr/share/fonts/noto/NotoSerif-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSerif.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf"}) {
    if (std::filesystem::exists(candidate)) {
      if (auto face = FontFace::load(candidate, pixel_height)) {
        return face;
      }
    }
  }
  return FontFace::load_default(pixel_height);
}

void fill_black_scrim(std::vector<std::uint8_t>& canvas, int width, int height,
                      std::uint8_t alpha) {
  std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
  const std::size_t count = static_cast<std::size_t>(width) * height;
  for (std::size_t index = 3; index < count * 4; index += 4) {
    canvas[index] = alpha;
  }
}

void blend_pixel(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y,
                 const std::uint8_t colour[4], double alpha) {
  if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0.0) {
    return;
  }
  alpha = std::min(1.0, alpha);
  const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
  auto* pixel = canvas.data() + index;
  if (alpha >= 1.0 && colour[3] == 255) {
    pixel[0] = colour[0];
    pixel[1] = colour[1];
    pixel[2] = colour[2];
    pixel[3] = 255;
    return;
  }
  const double source_alpha = (colour[3] / 255.0) * alpha;
  if (source_alpha <= 0.0) {
    return;
  }
  const double dest_alpha = pixel[3] / 255.0;
  if (dest_alpha <= 0.0) {
    pixel[0] = colour[0];
    pixel[1] = colour[1];
    pixel[2] = colour[2];
    pixel[3] = static_cast<std::uint8_t>(std::clamp(source_alpha * 255.0, 0.0, 255.0) + 0.5);
    return;
  }
  if (dest_alpha >= 1.0) {
    for (int channel = 0; channel < 3; ++channel) {
      pixel[channel] = static_cast<std::uint8_t>(
          pixel[channel] * (1.0 - source_alpha) + colour[channel] * source_alpha + 0.5);
    }
    pixel[3] = 255;
    return;
  }
  const double out_alpha = source_alpha + dest_alpha * (1.0 - source_alpha);
  for (int channel = 0; channel < 3; ++channel) {
    const double value = (colour[channel] * source_alpha +
                          pixel[channel] * dest_alpha * (1.0 - source_alpha)) /
                         out_alpha;
    pixel[channel] = static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0) + 0.5);
  }
  pixel[3] = static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
}

void fill_rect(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y, int w,
               int h, const std::uint8_t colour[4]) {
  for (int row = std::max(0, y); row < std::min(height, y + h); ++row) {
    for (int column = std::max(0, x); column < std::min(width, x + w); ++column) {
      blend_pixel(canvas, width, height, column, row, colour, 1.0);
    }
  }
}

void draw_line(std::vector<std::uint8_t>& canvas, int width, int height, int x0, int y0, int x1,
               int y1, const std::uint8_t colour[4]) {
  const int dx = std::abs(x1 - x0);
  const int dy = std::abs(y1 - y0);
  const int sx = x0 < x1 ? 1 : -1;
  const int sy = y0 < y1 ? 1 : -1;
  int error = dx - dy;
  int x = x0;
  int y = y0;
  for (;;) {
    blend_pixel(canvas, width, height, x, y, colour, 1.0);
    if (x == x1 && y == y1) {
      break;
    }
    const int e2 = 2 * error;
    if (e2 > -dy) {
      error -= dy;
      x += sx;
    }
    if (e2 < dx) {
      error += dx;
      y += sy;
    }
  }
}

void blit_image(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
                int dst_w, int dst_h, const std::uint8_t* source, int source_w, int source_h,
                double opacity = 1.0) {
  if (source == nullptr || source_w <= 0 || source_h <= 0 || dst_w <= 0 || dst_h <= 0 ||
      opacity <= 0.0) {
    return;
  }
  opacity = std::min(1.0, opacity);
  if (dst_w == source_w && dst_h == source_h) {
    for (int y = 0; y < dst_h; ++y) {
      const int target_y = dst_y + y;
      if (target_y < 0 || target_y >= height) {
        continue;
      }
      const int x_start = std::max(0, -dst_x);
      const int x_end = std::min(source_w, width - dst_x);
      const std::uint8_t* source_row =
          source + static_cast<std::size_t>(y) * source_w * 4;
      std::uint8_t* target_row =
          canvas.data() + (static_cast<std::size_t>(target_y) * width + dst_x) * 4;
      for (int x = x_start; x < x_end; ++x) {
        const std::uint8_t* sp = source_row + static_cast<std::size_t>(x) * 4;
        const std::uint8_t a = sp[3];
        if (a == 0) {
          continue;
        }
        std::uint8_t* dp = target_row + static_cast<std::size_t>(x) * 4;
        if (a == 255 && opacity >= 0.999) {
          dp[0] = sp[0];
          dp[1] = sp[1];
          dp[2] = sp[2];
          dp[3] = 255;
          continue;
        }
        const double sa = a / 255.0 * opacity;
        if (sa <= 0.0) {
          continue;
        }
        const double da = dp[3] / 255.0;
        if (da <= 0.0) {
          dp[0] = sp[0];
          dp[1] = sp[1];
          dp[2] = sp[2];
          dp[3] = static_cast<std::uint8_t>(std::clamp(sa * 255.0, 0.0, 255.0) + 0.5);
          continue;
        }
        if (da >= 1.0) {
          for (int c = 0; c < 3; ++c) {
            dp[c] = static_cast<std::uint8_t>(dp[c] * (1.0 - sa) + sp[c] * sa + 0.5);
          }
          dp[3] = 255;
          continue;
        }
        const double out_alpha = sa + da * (1.0 - sa);
        for (int c = 0; c < 3; ++c) {
          dp[c] = static_cast<std::uint8_t>(
              std::clamp((sp[c] * sa + dp[c] * da * (1.0 - sa)) / out_alpha, 0.0, 255.0) + 0.5);
        }
        dp[3] = static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
      }
    }
    return;
  }
  for (int y = 0; y < dst_h; ++y) {
    const int target_y = dst_y + y;
    if (target_y < 0 || target_y >= height) {
      continue;
    }
    const double sy = (static_cast<double>(y) + 0.5) * source_h / dst_h - 0.5;
    const int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, source_h - 1);
    const int y1 = std::clamp(y0 + 1, 0, source_h - 1);
    const double fy = std::clamp(sy - y0, 0.0, 1.0);
    for (int x = 0; x < dst_w; ++x) {
      const int target_x = dst_x + x;
      if (target_x < 0 || target_x >= width) {
        continue;
      }
      const double sx = (static_cast<double>(x) + 0.5) * source_w / dst_w - 0.5;
      const int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, source_w - 1);
      const int x1 = std::clamp(x0 + 1, 0, source_w - 1);
      const double fx = std::clamp(sx - x0, 0.0, 1.0);
      const auto sample = [&](int px, int py, int channel) -> double {
        return source[(static_cast<std::size_t>(py) * source_w + px) * 4 + channel];
      };
      double channels[4] = {0.0, 0.0, 0.0, 0.0};
      for (int channel = 0; channel < 4; ++channel) {
        const double top = sample(x0, y0, channel) * (1.0 - fx) + sample(x1, y0, channel) * fx;
        const double bottom = sample(x0, y1, channel) * (1.0 - fx) + sample(x1, y1, channel) * fx;
        channels[channel] = top * (1.0 - fy) + bottom * fy;
      }
      const double alpha = channels[3] / 255.0 * opacity;
      if (alpha <= 0.001) {
        continue;
      }
      const std::size_t index = (static_cast<std::size_t>(target_y) * width + target_x) * 4;
      auto* pixel = canvas.data() + index;
      const double dest_alpha = pixel[3] / 255.0;
      const double out_alpha = alpha + dest_alpha * (1.0 - alpha);
      if (out_alpha <= 0.0) {
        continue;
      }
      for (int channel = 0; channel < 3; ++channel) {
        const double value = (channels[channel] * alpha +
                              pixel[channel] * dest_alpha * (1.0 - alpha)) /
                             out_alpha;
        pixel[channel] = static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0) + 0.5);
      }
      pixel[3] = static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
    }
  }
}

void draw_text(std::vector<std::uint8_t>& canvas, int width, int height, const FontFace& face,
               std::string_view text, int pen_x, int baseline, const std::uint8_t colour[4]) {
  const auto& atlas = face.atlas();
  int pen = pen_x;
  std::size_t cursor = 0;
  while (cursor < text.size()) {
    const auto& metric = face.glyph(next_utf8_codepoint(text, cursor));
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
        blend_pixel(canvas, width, height, pen + metric.bearing_x + column,
                    baseline - metric.bearing_y + row, colour, coverage / 255.0);
      }
    }
    pen += metric.advance;
  }
}

void draw_text_shadowed(std::vector<std::uint8_t>& canvas, int width, int height,
                        const FontFace& face, std::string_view text, int pen_x, int baseline,
                        const std::uint8_t colour[4]) {
  draw_text(canvas, width, height, face, text, pen_x + 1, baseline + 1, kShadow);
  draw_text(canvas, width, height, face, text, pen_x, baseline, colour);
}

std::vector<std::string> wrap_text(const FontFace& face, std::string_view text, int max_width) {
  std::vector<std::string> lines;
  std::size_t line_start = 0;
  while (line_start <= text.size()) {
    const std::size_t newline = text.find('\n', line_start);
    const std::string_view paragraph =
        newline == std::string_view::npos ? text.substr(line_start)
                                          : text.substr(line_start, newline - line_start);
    std::string line;
    std::size_t position = 0;
    while (position < paragraph.size()) {
      while (position < paragraph.size() && paragraph[position] == ' ') {
        ++position;
      }
      std::size_t end = position;
      while (end < paragraph.size() && paragraph[end] != ' ') {
        ++end;
      }
      if (end == position) {
        break;
      }
      const std::string word(paragraph.substr(position, end - position));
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
    if (newline == std::string_view::npos) {
      break;
    }
    line_start = newline + 1;
  }
  return lines;
}

std::optional<std::vector<std::uint8_t>> read_screenshot(
    const std::filesystem::path& path, int& width, int& height) {
  if (path.empty()) {
    return std::nullopt;
  }
  try {
    const auto dds = dao::render::read_dds(path);
    auto rgba = dao::render::decode_rgba8(dds);
    width = static_cast<int>(dds.header.width);
    height = static_cast<int>(dds.header.height);
    if (width <= 0 || height <= 0 ||
        rgba.size() < static_cast<std::size_t>(width) * height * 4) {
      return std::nullopt;
    }
    return rgba;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

}  // namespace

struct SaveMenuRenderer::Impl {
  SaveMenuArt art;
  std::unique_ptr<FontFace> title_face;
  std::unique_ptr<FontFace> button_face;
  std::unique_ptr<FontFace> body_face;
  double font_scale = 1.0;
  bool art_ready = false;

  struct ScreenshotCache {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
    bool valid = false;
  };
  mutable std::map<std::string, ScreenshotCache> screenshots;

  // Persistent GPU copies of the baked art for layered main-menu presentation
  // and in-game hover quads (same role as OptionsImage::ensure_gpu()).
  mutable bool gpu_ready = false;
  mutable render::Texture background_gpu;
  mutable render::Texture highlight_gpu;
  mutable render::Texture button_gpu;
  mutable render::Texture button_hover_gpu;
  mutable render::Texture split_gpu;
  mutable render::Texture split_hover_gpu;

  void ensure_gpu() const {
    if (gpu_ready) {
      return;
    }
    const auto copy_image = [](const SaveMenuImage& image, render::Texture& texture) {
      if (!image.valid()) {
        return;
      }
      texture.width = image.width;
      texture.height = image.height;
      texture.rgba = image.rgba;
      texture.mipmaps = false;
      ++texture.revision;
    };
    copy_image(art.background, background_gpu);
    copy_image(art.highlight, highlight_gpu);
    copy_image(art.button, button_gpu);
    copy_image(art.button_hover, button_hover_gpu);
    copy_image(art.split, split_gpu);
    copy_image(art.split_hover, split_hover_gpu);
    gpu_ready = true;
  }

  void ensure_font_scale(double scale) {
    if (!(scale > 0.0)) {
      scale = 1.0;
    }
    if (std::abs(scale - font_scale) < 0.001) {
      return;
    }
    font_scale = scale;
    const auto pixels = [scale](double base) {
      return std::max(8, static_cast<int>(std::lround(base * scale)));
    };
    title_face = load_serif_face(pixels(24.0));
    button_face = load_serif_face(pixels(18.0));
    body_face = load_serif_face(pixels(14.0));
  }
};

void SaveMenuState::reset_hover() {
  hover_button = -1;
  hover_row = -1;
  button_rollover.fill(0.0);
  row_rollover.fill(0.0);
}

void SaveMenuState::populate(const std::vector<dao::content::SaveSlotInfo>& slots) {
  reset_hover();
  groups.clear();
  character_index = 0;
  selected = 0;
  std::map<std::string, std::vector<SaveMenuSlot>> by_character;
  std::map<std::string, std::pair<std::string, std::filesystem::file_time_type>> metadata;
  for (const auto& slot : slots) {
    SaveMenuSlot entry;
    const std::string area = slot.metadata ? clean_text(slot.metadata->area_name) : std::string();
    entry.area = area;
    entry.story = slot.metadata ? clean_text(slot.metadata->description) : std::string();
    entry.time_played = static_cast<std::uint32_t>(slot.metadata ? slot.metadata->time_played : 0);
    entry.character_name =
        slot.metadata ? clean_text(slot.metadata->name)
                      : (slot.character ? clean_text(slot.character->name) : slot.character_folder);
    entry.label = slot_display_label(slot, area);
    entry.last_played = format_file_mtime(slot.save_path);
    entry.save_path = slot.save_path;
    const auto screenshot = slot.save_path.parent_path() / "screen.dds";
    if (std::filesystem::is_regular_file(screenshot)) {
      entry.screenshot_path = screenshot;
    }
    by_character[slot.character_folder].push_back(std::move(entry));
    auto& info = metadata[slot.character_folder];
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(slot.save_path, error);
    if (info.first.empty()) {
      info.first = slot.character && !slot.character->name.empty()
                       ? clean_text(slot.character->name)
                       : (slot.metadata ? clean_text(slot.metadata->name) : slot.character_folder);
      info.second = error ? std::filesystem::file_time_type{} : modified;
    }
  }
  // Recompute newest timestamp per character properly.
  for (const auto& [folder, entries] : by_character) {
    std::filesystem::file_time_type newest{};
    bool have_newest = false;
    for (const auto& slot : slots) {
      if (slot.character_folder != folder) {
        continue;
      }
      std::error_code error;
      const auto modified = std::filesystem::last_write_time(slot.save_path, error);
      if (!error && (!have_newest || modified > newest)) {
        newest = modified;
        have_newest = true;
      }
    }
    metadata[folder].second = newest;
  }
  std::vector<std::string> folders;
  for (const auto& [folder, entries] : by_character) {
    folders.push_back(folder);
  }
  std::sort(folders.begin(), folders.end(), [&](const std::string& left, const std::string& right) {
    const auto& left_time = metadata[left].second;
    const auto& right_time = metadata[right].second;
    if (left_time != right_time) {
      return left_time > right_time;
    }
    return left < right;
  });
  for (const auto& folder : folders) {
    SaveMenuGroup group;
    group.folder = folder;
    group.character_name = metadata[folder].first;
    group.slots = std::move(by_character[folder]);
    // Newest saves first (matching the engine's SaveFileList ordering).
    std::sort(group.slots.begin(), group.slots.end(),
              [](const SaveMenuSlot& left, const SaveMenuSlot& right) {
                std::error_code left_error;
                std::error_code right_error;
                const auto left_time =
                    std::filesystem::last_write_time(left.save_path, left_error);
                const auto right_time =
                    std::filesystem::last_write_time(right.save_path, right_error);
                if (left_error || right_error) {
                  return left.save_path < right.save_path;
                }
                if (left_time != right_time) {
                  return left_time > right_time;
                }
                return left.save_path < right.save_path;
              });
    groups.push_back(std::move(group));
  }
}

void SaveMenuState::populate_for_save(const std::vector<dao::content::SaveSlotInfo>& slots,
                                      const std::string& character_folder,
                                      const std::string& character_name,
                                      const std::string& area_name,
                                      std::uint32_t time_played) {
  mode = SaveMenuMode::Save;
  reset_hover();
  groups.clear();
  character_index = 0;
  selected = 0;
  current_character_folder = character_folder;
  current_character_name = character_name;
  SaveMenuGroup group;
  group.folder = character_folder;
  group.character_name = character_name.empty() ? character_folder : character_name;
  SaveMenuSlot new_save;
  new_save.label = "New Save";
  new_save.area = area_name;
  new_save.character_name = group.character_name;
  new_save.time_played = time_played;
  new_save.is_new_save = true;
  group.slots.push_back(std::move(new_save));
  std::vector<SaveMenuSlot> existing;
  for (const auto& slot : slots) {
    if (slot.character_folder != character_folder) {
      continue;
    }
    SaveMenuSlot entry;
    const std::string area = slot.metadata ? clean_text(slot.metadata->area_name) : std::string();
    entry.label = slot_display_label(slot, area);
    entry.area = area;
    entry.story = slot.metadata ? clean_text(slot.metadata->description) : std::string();
    entry.time_played =
        static_cast<std::uint32_t>(slot.metadata ? slot.metadata->time_played : 0);
    entry.character_name =
        slot.metadata ? clean_text(slot.metadata->name) : group.character_name;
    entry.last_played = format_file_mtime(slot.save_path);
    entry.save_path = slot.save_path;
    const auto screenshot = slot.save_path.parent_path() / "screen.dds";
    if (std::filesystem::is_regular_file(screenshot)) {
      entry.screenshot_path = screenshot;
    }
    existing.push_back(std::move(entry));
  }
  std::sort(existing.begin(), existing.end(),
            [](const SaveMenuSlot& left, const SaveMenuSlot& right) {
              std::error_code left_error;
              std::error_code right_error;
              const auto left_time =
                  std::filesystem::last_write_time(left.save_path, left_error);
              const auto right_time =
                  std::filesystem::last_write_time(right.save_path, right_error);
              if (left_error || right_error) {
                return left.save_path < right.save_path;
              }
              if (left_time != right_time) {
                return left_time > right_time;
              }
              return left.save_path < right.save_path;
            });
  for (auto& entry : existing) {
    group.slots.push_back(std::move(entry));
  }
  groups.push_back(std::move(group));
}

const SaveMenuGroup* SaveMenuState::group() const {
  if (character_index >= groups.size()) {
    return nullptr;
  }
  return &groups[character_index];
}

const SaveMenuSlot* SaveMenuState::selected_slot() const {
  const SaveMenuGroup* current = group();
  if (current == nullptr || selected >= current->slots.size()) {
    return nullptr;
  }
  return &current->slots[selected];
}

void SaveMenuState::move_selection(int delta) {
  const SaveMenuGroup* current = group();
  if (current == nullptr || current->slots.empty()) {
    selected = 0;
    return;
  }
  const int count = static_cast<int>(current->slots.size());
  int next = (static_cast<int>(selected) + delta) % count;
  if (next < 0) {
    next += count;
  }
  selected = static_cast<std::size_t>(next);
}

void SaveMenuState::next_character() {
  if (groups.empty()) {
    return;
  }
  character_index = (character_index + 1) % groups.size();
  selected = 0;
}

void SaveMenuArt::load(const std::filesystem::path& directory) {
  background = read_image(directory, "save_bg");
  button = read_image(directory, "save_button");
  button_hover = read_image(directory, "save_button_hover");
  split = read_image(directory, "save_split");
  split_hover = read_image(directory, "save_split_hover");
  highlight = read_image(directory, "save_highlight");
  icon = read_image(directory, "save_icon");
  default_screenshot = read_image(directory, "save_default_screenshot");
}

SaveMenuRenderer::SaveMenuRenderer(const std::filesystem::path& art_directory)
    : impl_(std::make_unique<Impl>()) {
  impl_->art.load(art_directory);
  impl_->art_ready = impl_->art.background.valid();
  impl_->title_face = load_serif_face(24);
  impl_->button_face = load_serif_face(18);
  impl_->body_face = load_serif_face(14);
}

SaveMenuRenderer::~SaveMenuRenderer() = default;
SaveMenuRenderer::SaveMenuRenderer(SaveMenuRenderer&&) noexcept = default;
SaveMenuRenderer& SaveMenuRenderer::operator=(SaveMenuRenderer&&) noexcept = default;

bool SaveMenuRenderer::ready() const {
  return impl_ != nullptr && impl_->art_ready;
}

void SaveMenuRenderer::render(
    std::vector<std::uint8_t>& canvas, int width, int height, const SaveMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize,
    const std::vector<std::uint8_t>* backdrop, int backdrop_width,
    int backdrop_height, bool overlay, bool stage_only, double forced_scale,
    bool include_hover) const {
  if (impl_ == nullptr || canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  const auto text = [&](std::uint32_t strref, std::string_view fallback) {
    return localize ? localize(strref, fallback) : std::string(fallback);
  };

  const bool save_mode = state.mode == SaveMenuMode::Save;
  // Background: the supplied scene (in-game pause) or the baked title plate.
  // In overlay mode the viewer composites this UI layer over the live game
  // frame, so the canvas starts transparent and only the dark scrim is
  // painted. TempBackground2_mc in saveload.gfx darkens the scene heavily.
  const std::uint8_t* source = nullptr;
  int source_w = 0;
  int source_h = 0;
  if (!stage_only) {
    if (overlay) {
      fill_black_scrim(canvas, width, height, 185);
    } else if (backdrop != nullptr && !backdrop->empty() && backdrop_width > 0 &&
               backdrop_height > 0) {
      source = backdrop->data();
      source_w = backdrop_width;
      source_h = backdrop_height;
    } else if (impl_->art.background.valid()) {
      source = impl_->art.background.rgba.data();
      source_w = impl_->art.background.width;
      source_h = impl_->art.background.height;
    }
    if (!overlay && source != nullptr) {
      blit_image(canvas, width, height, 0, 0, width, height, source, source_w, source_h);
      // TempBackground2_mc covers the backdrop with a heavy dark scrim; the
      // retail Load Game shot is almost black around the interface.
      for (std::size_t i = 0; i + 3 < canvas.size(); i += 4) {
        for (int channel = 0; channel < 3; ++channel) {
          canvas[i + channel] =
              static_cast<std::uint8_t>(canvas[i + channel] * 0.30);
        }
        canvas[i + 3] = 255;
      }
    } else if (!overlay) {
      std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
      for (std::size_t i = 0; i + 3 < canvas.size(); i += 4) {
        canvas[i] = 18;
        canvas[i + 1] = 11;
        canvas[i + 2] = 6;
        canvas[i + 3] = 255;
      }
    }
  }

  // The Scaleform movie is 1024x768 centred at native size in 1920x1080 (and
  // scales by the same safe-area factor on other 16:9 targets).
  const double scale = forced_scale > 0.0 ? forced_scale
                                         : std::min(width / 1920.0, height / 1080.0);
  const int origin_x =
      stage_only || forced_scale > 0.0
          ? 0
          : static_cast<int>(std::lround((width - kStageWidth * scale) / 2.0));
  const int origin_y =
      stage_only || forced_scale > 0.0
          ? 0
          : static_cast<int>(std::lround((height - kStageHeight * scale) / 2.0));
  impl_->ensure_font_scale(scale);
  const auto px = [&](double x) { return origin_x + static_cast<int>(std::lround(x * scale)); };
  const auto py = [&](double y) { return origin_y + static_cast<int>(std::lround(y * scale)); };
  const auto ps = [&](double value) {
    return std::max(1, static_cast<int>(std::lround(value * scale)));
  };

  // ScrollingSaveList viewport: Viewport_mc char34 is the scroll clip mask;
  // Scaleform masks are invisible, so it must not paint a dark rectangle.

  const SaveMenuGroup* group = state.group();
  const std::vector<SaveMenuSlot>* slots = group != nullptr ? &group->slots : nullptr;
  std::size_t first_row = 0;
  if (slots != nullptr && !slots->empty()) {
    if (state.selected >= static_cast<std::size_t>(kVisibleRows)) {
      first_row = state.selected - kVisibleRows + 1;
    }
  }
  if (slots != nullptr) {
    // List rows: OptimizedList places items with ItemHeight 30 and the
    // hardcoded 2 px gap -> stride 32, starting at the ScrollingSaveList
    // origin (4,87).  The 500x352 mask clips the list.
    for (int row = 0; row < kVisibleRows; ++row) {
      const std::size_t index = first_row + static_cast<std::size_t>(row);
      if (index >= slots->size()) {
        break;
      }
      const int row_y = kListY + row * kRowStride;
      if (row_y + static_cast<int>(kRowHeight) > kListY + kListHeight) {
        break;
      }
      const bool selected = index == state.selected;
      const SaveMenuSlot& slot = (*slots)[index];
      if (selected && impl_->art.highlight.valid()) {
        // Down_mc frame 1 shows char24 (SaveLoad_I16, 500x28, alpha 0.801)
        // at bu_savefile_m local (0,1).
        blit_image(canvas, width, height, px(kListX), py(row_y + 1), ps(kListWidth),
                   ps(save_layout::kRowHighlightHeight), impl_->art.highlight.rgba.data(), impl_->art.highlight.width,
                   impl_->art.highlight.height);
      } else if (include_hover && !selected && state.hover_row == row &&
                 impl_->art.highlight.valid()) {
        const double progress =
            std::clamp(state.row_rollover[static_cast<std::size_t>(row)], 0.0, 1.0);
        if (progress > 0.001) {
          blit_image(canvas, width, height, px(kListX), py(row_y + 1), ps(kListWidth),
                     ps(save_layout::kRowHighlightHeight), impl_->art.highlight.rgba.data(),
                     impl_->art.highlight.width, impl_->art.highlight.height,
                     0.55 * progress);
        }
      }
      if (impl_->button_face) {
        const std::string label =
            slot.is_new_save ? text(336242, "New Save") : slot.label;
        const int text_width = impl_->button_face->text_width(label);
        // module_bu_txt TextField 25: bounds (-2,-2,498,23.6), align right;
        // placed at item-local (1.9, 2) -> right edge x=500, top y=2.
        const int x = px(kListX + kListWidth) - text_width;
        const int baseline =
            py(row_y + save_layout::kRowTextTop) + impl_->button_face->ascent();
        draw_text_shadowed(canvas, width, height, *impl_->button_face, label, x, baseline,
                           kGold);
      }
    }
    if (slots->empty() && impl_->button_face) {
      const std::string empty = text(336199, "No saves");
      const int x = px(kListX + kListWidth / 2) - impl_->button_face->text_width(empty) / 2;
      draw_text_shadowed(canvas, width, height, *impl_->button_face, empty, x,
                         py(kListY + 30) + impl_->button_face->ascent(), kGold);
    }
  }

  const SaveMenuSlot* selected = state.selected_slot();
  // Screenshot thumbnail at Screenshot_mc/ScreenGrab_mc: (529,87) 410x231.
  const int shot_x = px(529);
  const int shot_y = py(87);
  const int shot_w = ps(410);
  const int shot_h = ps(231);
  fill_rect(canvas, width, height, shot_x, shot_y, shot_w, shot_h, kThumbBacking);
  int shot_source_w = 0;
  int shot_source_h = 0;
  std::optional<std::vector<std::uint8_t>> screenshot;
  if (selected != nullptr) {
    const std::string cache_key = selected->screenshot_path.string();
    if (!selected->screenshot_path.empty() && !cache_key.empty()) {
      auto found = impl_->screenshots.find(cache_key);
      if (found == impl_->screenshots.end()) {
        auto decoded = read_screenshot(selected->screenshot_path, shot_source_w, shot_source_h);
        Impl::ScreenshotCache entry;
        entry.width = shot_source_w;
        entry.height = shot_source_h;
        entry.valid = decoded.has_value();
        if (decoded.has_value()) {
          entry.rgba = std::move(*decoded);
        }
        found = impl_->screenshots.emplace(cache_key, std::move(entry)).first;
      }
      if (found != impl_->screenshots.end() && found->second.valid) {
        shot_source_w = found->second.width;
        shot_source_h = found->second.height;
        screenshot = found->second.rgba;
      }
    }
  }
  if (screenshot.has_value()) {
    blit_image(canvas, width, height, shot_x, shot_y, shot_w, shot_h, screenshot->data(),
               shot_source_w, shot_source_h);
  } else if (impl_->art.default_screenshot.valid()) {
    blit_image(canvas, width, height, shot_x, shot_y, shot_w, shot_h,
               impl_->art.default_screenshot.rgba.data(), impl_->art.default_screenshot.width,
               impl_->art.default_screenshot.height);
  }
  draw_line(canvas, width, height, shot_x - 1, shot_y - 1, shot_x + shot_w, shot_y - 1,
            kBorder);
  draw_line(canvas, width, height, shot_x - 1, shot_y + shot_h, shot_x + shot_w,
            shot_y + shot_h, kBorder);
  draw_line(canvas, width, height, shot_x - 1, shot_y - 1, shot_x - 1, shot_y + shot_h,
            kBorder);
  draw_line(canvas, width, height, shot_x + shot_w, shot_y - 1, shot_x + shot_w,
            shot_y + shot_h, kBorder);

  // Header/PlayerName/divider rules and metadata table.
  if (impl_->body_face) {
    draw_line(canvas, width, height, px(529), py(354), px(939), py(354), kGoldSoft);
    draw_line(canvas, width, height, px(529), py(391), px(939), py(391), kGoldSoft);
    draw_line(canvas, width, height, px(529), py(418), px(939), py(418), kGoldSoft);
    draw_line(canvas, width, height, px(529), py(445), px(939), py(445), kGoldSoft);
    const std::string name = selected != nullptr ? selected->character_name : std::string();
    if (!name.empty()) {
      // PlayerHeader_mc (3,251.95) in SaveDetails (517,75); PlayerName
      // TextField bounds (-2,-2,387,...) at (520,326.95), right edge 907.
      const int width_px = impl_->body_face->text_width(name);
      draw_text_shadowed(canvas, width, height, *impl_->body_face, name, px(907) - width_px,
                         py(327) + impl_->body_face->ascent(), kWhite);
    }
    if (impl_->art.icon.valid()) {
      blit_image(canvas, width, height, px(915), py(325), ps(24), ps(24),
                 impl_->art.icon.rgba.data(), impl_->art.icon.width, impl_->art.icon.height);
    }
    const std::string location_label = text(363234, "Location");
    const std::string time_label = text(336197, "Time played");
    const std::string last_label = text(336196, "Last played");
    const int label_y[3] = {372, 399, 426};
    draw_text_shadowed(canvas, width, height, *impl_->body_face, location_label, px(527),
                       py(label_y[0]) + impl_->body_face->ascent(), kGold);
    draw_text_shadowed(canvas, width, height, *impl_->body_face, time_label, px(527),
                       py(label_y[1]) + impl_->body_face->ascent(), kGold);
    const bool show_last =
        !save_mode || (selected != nullptr && !selected->last_played.empty());
    if (show_last) {
      draw_text_shadowed(canvas, width, height, *impl_->body_face, last_label, px(527),
                         py(label_y[2]) + impl_->body_face->ascent(), kGold);
    }
    if (selected != nullptr) {
      const std::string values[3] = {selected->area, format_duration(selected->time_played),
                                     selected->last_played};
      for (int index = 0; index < 3; ++index) {
        if (values[index].empty() || (index == 2 && !show_last)) {
          continue;
        }
        const int width_px = impl_->body_face->text_width(values[index]);
        draw_text_shadowed(canvas, width, height, *impl_->body_face, values[index],
                           px(939) - width_px,
                           py(label_y[index]) + impl_->body_face->ascent(), kGold);
      }
      if (!save_mode && !selected->story.empty()) {
        // StoryText_mc at DetailsData (9,296.75)+(0,83.25) -> (526,455);
        // TextField char194 bounds x=-2..412 -> x=526, width 412.
        const auto lines = wrap_text(*impl_->body_face, selected->story, ps(412));
        const int line_step = impl_->body_face->line_height() + 1;
        int baseline = py(455) + impl_->body_face->ascent();
        const int bottom = py(655);
        for (const auto& line : lines) {
          if (baseline > bottom) {
            break;
          }
          draw_text_shadowed(canvas, width, height, *impl_->body_face, line, px(526), baseline,
                             kGold);
          baseline += ps(line_step);
        }
      }
    }
  }

  // Title: LoadHeader_mc (617,25) / field char197 at (2,2) bounds (-2..320.4),
  // align right -> right edge 939.4, top 25.
  if (impl_->title_face) {
    const std::string title =
        save_mode ? text(336194, "Save Game") : text(169422, "Load Game");
    const int width_px = impl_->title_face->text_width(title);
    draw_text_shadowed(canvas, width, height, *impl_->title_face, title, px(939) - width_px,
                       py(25) + impl_->title_face->ascent(), kGold);
  }

  // ButtonGroup geometry from the movie's button rollover shapes.
  const auto draw_button = [&](double x, double y, double w, double h,
                               const SaveMenuImage& image, const SaveMenuImage& hover_image,
                               int button_id, const std::string& label,
                               const std::uint8_t* colour, bool dimmed = false) {
    if (image.valid()) {
      blit_image(canvas, width, height, px(x), py(y), ps(w), ps(h), image.rgba.data(),
                 image.width, image.height);
    } else {
      fill_rect(canvas, width, height, px(x), py(y), ps(w), ps(h), kButtonFill);
      draw_line(canvas, width, height, px(x), py(y), px(x + w), py(y), kGoldSoft);
      draw_line(canvas, width, height, px(x), py(y + h), px(x + w), py(y + h), kGoldSoft);
    }
    if (include_hover && hover_image.valid() && button_id >= 0) {
      const double progress =
          std::clamp(state.button_rollover[static_cast<std::size_t>(button_id)], 0.0, 1.0);
      if (progress > 0.001) {
        blit_image(canvas, width, height, px(x), py(y), ps(w), ps(h),
                   hover_image.rgba.data(), hover_image.width, hover_image.height, progress);
      }
    }
    if (dimmed) {
      fill_rect(canvas, width, height, px(x), py(y), ps(w), ps(h), kButtonDim);
    }
    if (impl_->button_face) {
      const int text_width = impl_->button_face->text_width(label);
      const int x_text = px(x + w / 2.0) - text_width / 2;
      const int baseline = py(y) + (ps(h) - impl_->button_face->line_height()) / 2 +
                           impl_->button_face->ascent();
      draw_text_shadowed(canvas, width, height, *impl_->button_face, label, x_text, baseline,
                         colour);
    }
  };
  if (!save_mode) {
    // SelectHeroButton_mc (92,619) 400x51.
    draw_button(92, 619, 400, 51, impl_->art.button, impl_->art.button_hover,
                static_cast<int>(SaveMenuButton::SwitchCharacter),
                text(336195, "Switch Character") + " ...", kGold);
  }
  // SaveButton_mc clip origin (601,622)/LoadButton (600,622), rollover art
  // shape 221 placed at (-67,-3) -> Save (534,619), Load (533,619).
  draw_button(save_mode ? 534 : 533, 619, 400, 51, impl_->art.button,
              impl_->art.button_hover, static_cast<int>(SaveMenuButton::Primary),
              save_mode ? text(336194, "Save Game") : text(169422, "Load Game"), kGold);
  const bool empty_load = !save_mode && (slots == nullptr || slots->empty());
  const bool delete_enabled =
      !(save_mode && selected != nullptr && selected->is_new_save) && !empty_load;
  // DeleteButton (485,655) and CloseButton (725,655), shape 228 257x46.
  draw_button(485, 655, 256, 46, impl_->art.split, impl_->art.split_hover,
              static_cast<int>(SaveMenuButton::Delete), text(336200, "Delete Save"),
              delete_enabled ? kGold : kGoldDim, !delete_enabled);
  draw_button(725, 655, 256, 46, impl_->art.split, impl_->art.split_hover,
              static_cast<int>(SaveMenuButton::Cancel), text(325484, "Cancel"), kGold);
}

void SaveMenuRenderer::render_overlay(
    std::vector<std::uint8_t>& canvas, int width, int height, const SaveMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize, double scale,
    bool include_hover) const {
  if (width <= 0 || height <= 0 ||
      canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  std::fill(canvas.begin(),
            canvas.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(width) *
                                                         height * 4),
            static_cast<std::uint8_t>(0));
  render(canvas, width, height, state, localize, nullptr, 0, 0, true, true, scale,
         include_hover);
}

void SaveMenuRenderer::prewarm(int width, int height) const {
  if (impl_ == nullptr || width <= 0 || height <= 0) {
    return;
  }
  impl_->ensure_font_scale(std::min(width / 1920.0, height / 1080.0));
}

int SaveMenuRenderer::button_at(const SaveMenuState& state, double sx, double sy) const {
  using namespace dao::ui::save_layout;
  const bool save_mode = state.mode == SaveMenuMode::Save;
  const SaveMenuGroup* group = state.group();
  const std::size_t count = group != nullptr ? group->slots.size() : 0;
  const SaveMenuSlot* selected = state.selected_slot();
  const bool empty_load = !save_mode && count == 0;
  const bool delete_enabled =
      !(save_mode && selected != nullptr && selected->is_new_save) && !empty_load;
  if (!save_mode && kSwitchCharacterButton.contains(sx, sy)) {
    return static_cast<int>(SaveMenuButton::SwitchCharacter);
  }
  if ((save_mode ? kPrimarySaveButton : kPrimaryLoadButton).contains(sx, sy)) {
    return static_cast<int>(SaveMenuButton::Primary);
  }
  if (delete_enabled && kDeleteButton.contains(sx, sy)) {
    return static_cast<int>(SaveMenuButton::Delete);
  }
  if (kCancelButton.contains(sx, sy)) {
    return static_cast<int>(SaveMenuButton::Cancel);
  }
  return -1;
}

int SaveMenuRenderer::hover_row_at(const SaveMenuState& state, double sx, double sy) const {
  if (sx < save_layout::kListX || sx > save_layout::kListX + save_layout::kListWidth ||
      sy < save_layout::kListY || sy > save_layout::kListY + save_layout::kListHeight) {
    return -1;
  }
  const SaveMenuGroup* group = state.group();
  const std::size_t count = group != nullptr ? group->slots.size() : 0;
  if (count == 0) {
    return -1;
  }
  std::size_t first_row = 0;
  if (state.selected >= static_cast<std::size_t>(save_layout::kVisibleRows)) {
    first_row = state.selected - save_layout::kVisibleRows + 1;
  }
  const int row =
      static_cast<int>(std::floor((sy - save_layout::kListY) / save_layout::kRowStride));
  if (row < 0 || row >= save_layout::kVisibleRows ||
      first_row + static_cast<std::size_t>(row) >= count) {
    return -1;
  }
  return row;
}

const render::Texture* SaveMenuRenderer::background_texture() const {
  if (impl_ == nullptr) {
    return nullptr;
  }
  impl_->ensure_gpu();
  return impl_->background_gpu.width > 0 ? &impl_->background_gpu : nullptr;
}

const render::Texture* SaveMenuRenderer::highlight_texture() const {
  if (impl_ == nullptr) {
    return nullptr;
  }
  impl_->ensure_gpu();
  return impl_->highlight_gpu.width > 0 ? &impl_->highlight_gpu : nullptr;
}

const render::Texture* SaveMenuRenderer::hover_button_texture(int button) const {
  if (impl_ == nullptr) {
    return nullptr;
  }
  impl_->ensure_gpu();
  const auto valid = [](const render::Texture& texture) {
    return texture.width > 0 && texture.height > 0 && !texture.rgba.empty();
  };
  if (button == static_cast<int>(SaveMenuButton::SwitchCharacter) ||
      button == static_cast<int>(SaveMenuButton::Primary)) {
    return valid(impl_->button_hover_gpu) ? &impl_->button_hover_gpu : nullptr;
  }
  if (button == static_cast<int>(SaveMenuButton::Delete) ||
      button == static_cast<int>(SaveMenuButton::Cancel)) {
    return valid(impl_->split_hover_gpu) ? &impl_->split_hover_gpu : nullptr;
  }
  return nullptr;
}

std::vector<const render::Texture*> SaveMenuRenderer::preload_textures() const {
  std::vector<const render::Texture*> textures;
  if (impl_ == nullptr) {
    return textures;
  }
  impl_->ensure_gpu();
  for (const render::Texture* texture : {&impl_->background_gpu, &impl_->highlight_gpu,
                                         &impl_->button_gpu, &impl_->button_hover_gpu,
                                         &impl_->split_gpu, &impl_->split_hover_gpu}) {
    if (texture->width > 0 && texture->height > 0 && !texture->rgba.empty()) {
      textures.push_back(texture);
    }
  }
  return textures;
}

}  // namespace dao::ui
