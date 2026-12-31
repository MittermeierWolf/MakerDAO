#include "dao/ui/game_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>

#include "dao/ui/font_face.hpp"

namespace dao::ui {

namespace {

constexpr int kStageWidth = 1024;
constexpr int kStageHeight = 768;
constexpr std::uint8_t kGold[4] = {206, 184, 116, 255};
constexpr std::uint8_t kGoldBright[4] = {246, 222, 156, 255};
constexpr std::uint8_t kGoldSoft[4] = {150, 130, 84, 255};
constexpr std::uint8_t kCream[4] = {232, 220, 192, 255};
constexpr std::uint8_t kShadow[4] = {10, 6, 2, 170};
constexpr std::uint8_t kGoldDim[4] = {138, 124, 100, 255};

// Geometry measured from mainmenu.gfx (Menu_mc frame 12): buttons are the
// 294x57 plaques at x=365 with 50 px row spacing, Exit separated by 100 px.
constexpr int kPauseButtonX = 365;
constexpr int kPauseButtonY = 216;
constexpr int kPauseButtonW = 294;
constexpr int kPauseButtonH = 57;
constexpr int kPauseOffsets[6] = {0, 50, 100, 150, 200, 300};
constexpr std::uint32_t kPauseStrrefs[6] = {336209, 336194, 169422,
                                            169423, 378170, 336210};
constexpr const char* kPauseFallbacks[6] = {"Resume Game", "Save Game", "Load Game",
                                            "Options",     "Player Profile", "Exit Game"};
// mainmenu.gfx RollOver_mc (char31) is a 10-frame 60 fps animation between
// two copies of shape29/MainMenu_I1C (char30): depth 1 alpha fades
// 0.80078125 -> 1.0 and depth 3 fades 0.0 -> 1.0.  Frames extracted after
// fixing PlaceObject2 move/color-transform merging in dao_port/gfx.py.
constexpr double kPauseRollAlpha1[10] = {
    0.80078125, 0.82421875, 0.84375,  0.8671875, 0.890625,
    0.91015625, 0.93359375, 0.95703125, 0.9765625, 1.0};
constexpr double kPauseRollAlpha2[10] = {
    0.0, 0.109375, 0.22265625, 0.33203125, 0.4453125,
    0.5546875, 0.66796875, 0.77734375, 0.890625, 1.0};

// popuplayer.gfx DiagPop_2_m (PopupLayer.as/LayOutProperly):
//   dialog box OriginStageWidth/2, width 518 (Background_mc -259..259)
//   Text_mc at (-220.4,68.8), field width 434; FootDivider_mc height 24.9
//   DiagInputField 450x36.9; Buttons_mc at (-245, ...), two 252.9x46 buttons
//   237 px apart (depth 1 left, depth 13 right -> right wins their 16 px overlap)
//   Background height = Buttons.y + 46 - Text.y + 120; dialog top = (768-h)/2.
constexpr double kPopupCenterX = 512.0;
constexpr double kPopupWidth = 518.0;
constexpr double kPopupX = 253.0;
constexpr double kPopupTextX = -220.4;
constexpr double kPopupTextY = 68.8;
constexpr double kPopupTextWidth = 434.0;
constexpr double kPopupDividerX = -172.0;
constexpr double kPopupDividerHeight = 24.9;
constexpr double kPopupInputWidth = 450.0;
constexpr double kPopupInputHeight = 36.9;
constexpr double kPopupButtonGroupX = -245.0;
constexpr double kPopupButtonX1 = 0.0;
constexpr double kPopupButtonX2 = 237.0;
constexpr double kPopupButtonW = 252.9;
constexpr double kPopupButtonH = 46.0;

struct PopupMetrics {
  int lines = 1;
  double line_height = 24.0;
  double text_height = 24.0;
  double top = 0.0;
  double height = 0.0;
  double text_top = 0.0;
  double divider_y = 0.0;
  double input_y = 0.0;
  double button_y = 0.0;
};

double popup_line_height(const FontFace* face) {
  return face != nullptr ? static_cast<double>(face->line_height()) : 24.0;
}

PopupMetrics make_popup_metrics(int line_count, double line_height, bool with_input,
                                const std::string& input_value) {
  PopupMetrics metrics;
  metrics.lines = std::max(1, line_count);
  metrics.line_height = line_height;
  metrics.text_height = metrics.lines * metrics.line_height;
  const double foot_y = kPopupTextY + metrics.text_height;
  const double input_y = foot_y + kPopupDividerHeight;
  metrics.divider_y = foot_y;
  metrics.input_y = input_y;
  metrics.button_y =
      with_input ? input_y + kPopupInputHeight : input_y;
  metrics.height = metrics.button_y + kPopupButtonH - kPopupTextY + 120.0;
  metrics.top = (kStageHeight - metrics.height) / 2.0;
  metrics.text_top = metrics.top + kPopupTextY;
  (void)input_value;
  return metrics;
}

constexpr int kBannerX = 232;
constexpr int kBannerY = 344;
constexpr int kBannerW = 560;
constexpr int kBannerH = 46;

std::string clean_text(std::string value) {
  while (!value.empty() && (value.back() == '\0' || value.back() == '\r' ||
                            value.back() == '\n' || value.back() == ' ')) {
    value.pop_back();
  }
  return value;
}

std::unique_ptr<FontFace> load_serif_face(int pixel_height) {
  for (const char* candidate :
       {"/usr/share/fonts/noto/NotoSerif-Regular.ttf",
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

GameMenuImage read_image(const std::filesystem::path& directory, const std::string& name) {
  GameMenuImage image;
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

void fill_black_scrim(std::vector<std::uint8_t>& canvas, int width, int height,
                      std::uint8_t alpha, bool erase_first) {
  const std::size_t count = static_cast<std::size_t>(width) * height;
  if (count * 4 > canvas.size()) {
    return;
  }
  if (erase_first) {
    std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
    for (std::size_t index = 3; index < count * 4; index += 4) {
      canvas[index] = alpha;
    }
    return;
  }
  // Source-over black over the existing straight-alpha canvas.
  const double source_alpha = alpha / 255.0;
  const double keep = 1.0 - source_alpha;
  for (std::size_t index = 0; index < count * 4; index += 4) {
    const double dest_alpha = canvas[index + 3] / 255.0;
    const double out_alpha = source_alpha + dest_alpha * keep;
    if (out_alpha <= 0.0) {
      continue;
    }
    const double factor = dest_alpha * keep / out_alpha;
    canvas[index] = static_cast<std::uint8_t>(canvas[index] * factor + 0.5);
    canvas[index + 1] = static_cast<std::uint8_t>(canvas[index + 1] * factor + 0.5);
    canvas[index + 2] = static_cast<std::uint8_t>(canvas[index + 2] * factor + 0.5);
    canvas[index + 3] =
        static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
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
               int h, const std::uint8_t colour[4], double alpha = 1.0) {
  for (int row = std::max(0, y); row < std::min(height, y + h); ++row) {
    for (int column = std::max(0, x); column < std::min(width, x + w); ++column) {
      blend_pixel(canvas, width, height, column, row, colour, alpha);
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

void draw_rect_border(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y,
                      int w, int h, const std::uint8_t colour[4], int thickness = 1) {
  for (int offset = 0; offset < thickness; ++offset) {
    draw_line(canvas, width, height, x + offset, y + offset, x + w - 1 - offset, y + offset,
              colour);
    draw_line(canvas, width, height, x + offset, y + h - 1 - offset, x + w - 1 - offset,
              y + h - 1 - offset, colour);
    draw_line(canvas, width, height, x + offset, y + offset, x + offset, y + h - 1 - offset,
              colour);
    draw_line(canvas, width, height, x + w - 1 - offset, y + offset, x + w - 1 - offset,
              y + h - 1 - offset, colour);
  }
}

void blit_image(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
                int dst_w, int dst_h, const std::uint8_t* source, int source_w, int source_h,
                double opacity = 1.0) {
  if (source == nullptr || source_w <= 0 || source_h <= 0 || dst_w <= 0 || dst_h <= 0 ||
      opacity <= 0.0) {
    return;
  }
  opacity = std::clamp(opacity, 0.0, 1.0);
  if (dst_w == source_w && dst_h == source_h) {
    // Native-size fast path: the baked UI art is composited 1:1, and most of
    // its pixels are fully transparent or fully opaque.  This is the hot loop
    // that kept the menu stuttering on every hover change.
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
        const double value =
            (channels[channel] * alpha + pixel[channel] * dest_alpha * (1.0 - alpha)) /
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

}  // namespace

void GameMenuArt::load(const std::filesystem::path& directory) {
  pause_chrome = read_image(directory, "pause_chrome");
  pause_button_normal = read_image(directory, "pause_button_normal");
  pause_button_focus = read_image(directory, "pause_button_focus");
  popup_background = read_image(directory, "popup_background");
  popup_divider = read_image(directory, "popup_divider");
  popup_button = read_image(directory, "popup_button");
}

struct GameMenuRenderer::Impl {
  GameMenuArt art;
  std::unique_ptr<OptionsMenuRenderer> options;
  std::unique_ptr<FontFace> title_face;
  std::unique_ptr<FontFace> button_face;
  std::unique_ptr<FontFace> body_face;
  std::unique_ptr<FontFace> dialog_face;
  std::unique_ptr<FontFace> small_face;
  double font_scale = 1.0;
  bool ready = false;

  struct PauseCache {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;
    bool valid = false;
  };
  PauseCache pause_cache;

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
    dialog_face = load_serif_face(pixels(16.0));
    small_face = load_serif_face(pixels(12.0));
  }
};

GameMenuRenderer::GameMenuRenderer(const std::filesystem::path& art_directory)
    : impl_(std::make_unique<Impl>()) {
  impl_->art.load(art_directory);
  impl_->options = std::make_unique<OptionsMenuRenderer>(art_directory);
  impl_->ready = impl_->art.pause_chrome.valid();
  impl_->title_face = load_serif_face(24);
  impl_->button_face = load_serif_face(18);
  impl_->body_face = load_serif_face(14);
  impl_->dialog_face = load_serif_face(16);
  impl_->small_face = load_serif_face(12);
}

GameMenuRenderer::~GameMenuRenderer() = default;
GameMenuRenderer::GameMenuRenderer(GameMenuRenderer&&) noexcept = default;
GameMenuRenderer& GameMenuRenderer::operator=(GameMenuRenderer&&) noexcept = default;

bool GameMenuRenderer::ready() const {
  return impl_ != nullptr && impl_->ready;
}

void GameMenuRenderer::render(
    std::vector<std::uint8_t>& canvas, int width, int height, const GameMenuState& state,
    const SaveMenuState& save_state, const SaveMenuRenderer& save_renderer,
    const JournalMenuState& journal_state, const JournalMenuRenderer& journal_renderer,
    const InventoryMenuState& inventory_state, const InventoryMenuRenderer& inventory_renderer,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize,
    bool include_save_hover) const {
  if (impl_ == nullptr || state.screen == GameMenuScreen::None ||
      canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  if (!((state.screen == GameMenuScreen::Options && impl_->options != nullptr) ||
        (state.screen == GameMenuScreen::Journal && journal_renderer.ready()) ||
        (state.screen == GameMenuScreen::Inventory && inventory_renderer.ready()))) {
    std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
  }
  const auto text = [&](std::uint32_t strref, std::string_view fallback) {
    return localize ? localize(strref, fallback) : clean_text(std::string(fallback));
  };
  const double scale = std::min(width / 1920.0, height / 1080.0);
  const int origin_x = static_cast<int>(std::lround((width - kStageWidth * scale) / 2.0));
  const int origin_y = static_cast<int>(std::lround((height - kStageHeight * scale) / 2.0));
  impl_->ensure_font_scale(scale);
  const auto px = [&](double x) { return origin_x + static_cast<int>(std::lround(x * scale)); };
  const auto py = [&](double y) { return origin_y + static_cast<int>(std::lround(y * scale)); };
  const auto ps = [&](double value) {
    return std::max(1, static_cast<int>(std::lround(value * scale)));
  };
  const auto draw_pause = [&]() {
    const std::size_t canvas_bytes = static_cast<std::size_t>(width) * height * 4;
    auto& pause_cache = impl_->pause_cache;
    if (!pause_cache.valid || pause_cache.width != width || pause_cache.height != height ||
        pause_cache.pixels.size() != canvas_bytes) {
      pause_cache.pixels.assign(canvas_bytes, 0);
      fill_black_scrim(pause_cache.pixels, width, height, 150, true);
      if (impl_->art.pause_chrome.valid()) {
        blit_image(pause_cache.pixels, width, height, px(0), py(0), ps(kStageWidth),
                   ps(kStageHeight), impl_->art.pause_chrome.rgba.data(),
                   impl_->art.pause_chrome.width, impl_->art.pause_chrome.height);
      } else {
        fill_rect(pause_cache.pixels, width, height, px(280), py(170), ps(464), ps(430),
                  kGoldSoft, 0.30);
      }
      pause_cache.width = width;
      pause_cache.height = height;
      pause_cache.valid = true;
    }
    std::memcpy(canvas.data(), pause_cache.pixels.data(), canvas_bytes);
    if (impl_->button_face) {
      if (include_save_hover) {
        for (int index = 0; index < 6; ++index) {
          const int y = kPauseButtonY + kPauseOffsets[index];
          const double progress =
              std::clamp(state.pause_rollover[static_cast<std::size_t>(index)], 0.0, 1.0);
          const int roll_frame =
              std::clamp(static_cast<int>(std::lround(progress * 9.0)), 0, 9);
          if (impl_->art.pause_button_normal.valid()) {
            const auto& art = impl_->art.pause_button_normal;
            blit_image(canvas, width, height, px(kPauseButtonX), py(y), ps(kPauseButtonW),
                       ps(kPauseButtonH), art.rgba.data(), art.width, art.height,
                       kPauseRollAlpha1[roll_frame]);
            if (kPauseRollAlpha2[roll_frame] > 0.0) {
              blit_image(canvas, width, height, px(kPauseButtonX), py(y), ps(kPauseButtonW),
                         ps(kPauseButtonH), art.rgba.data(), art.width, art.height,
                         kPauseRollAlpha2[roll_frame]);
            }
          }
          // In the original interface the gold outlined plaque is the hover /
          // keyboard-focus state as well as the held-down state; the user sees
          // it by simply moving the mouse over a button (PushButton RollOver /
          // FocusItem), so draw it for hover, focus and pressed alike.
          if ((state.pause_pressed == index || state.pause_hover == index ||
               state.pause_focus == index) &&
              impl_->art.pause_button_focus.valid()) {
            const auto& art = impl_->art.pause_button_focus;
            blit_image(canvas, width, height, px(kPauseButtonX), py(y), ps(kPauseButtonW),
                       ps(kPauseButtonH), art.rgba.data(), art.width, art.height);
          }
          const std::string label = text(kPauseStrrefs[index], kPauseFallbacks[index]);
          const int label_width = impl_->button_face->text_width(label);
          const int x_text = px(kPauseButtonX + kPauseButtonW / 2.0) - label_width / 2;
          const int baseline = py(y) + (ps(kPauseButtonH) - impl_->button_face->line_height()) / 2 +
                               impl_->button_face->ascent();
          // ButtonText_MC is not part of RollOver_mc's alpha tween; its color
          // stays the $TitleFont gold (#ceb874) in every button state.
          draw_text_shadowed(canvas, width, height, *impl_->button_face, label, x_text,
                             baseline, kGold);
        }
      }
      // Login prompt bottom-left from mainmenu.gfx LoginWidgetContainer.
      const std::string login = text(325624, "Log In");
      draw_text_shadowed(canvas, width, height, *impl_->button_face, login, px(4),
                         py(717) + impl_->button_face->ascent(), kGold);
      if (impl_->small_face) {
        const std::string desc = text(378159, "(Click here to connect to the Dragon Age servers)");
        draw_text_shadowed(canvas, width, height, *impl_->small_face, desc, px(2),
                           py(748) + impl_->small_face->ascent(), kGoldSoft);
      }
    }
  };

  const auto draw_popup = [&](const std::string& message, bool with_input,
                              const std::string& left_label,
                              const std::string& right_label, int focus,
                              const std::string& input_text) {
    std::vector<std::string> lines;
    if (impl_->button_face) {
      lines = wrap_text(*impl_->button_face, message, ps(kPopupTextWidth));
    }
    if (lines.empty()) {
      lines.push_back(message);
    }
    const double line_height = popup_line_height(impl_->button_face.get());
    const PopupMetrics metrics = make_popup_metrics(
        static_cast<int>(lines.size()), line_height, with_input, input_text);
    if (impl_->art.popup_background.valid()) {
      blit_image(canvas, width, height, px(kPopupX), py(metrics.top), ps(kPopupWidth),
                 ps(metrics.height), impl_->art.popup_background.rgba.data(),
                 impl_->art.popup_background.width, impl_->art.popup_background.height);
    } else {
      const std::uint8_t panel[4] = {7, 6, 4, 240};
      fill_rect(canvas, width, height, px(kPopupX), py(metrics.top), ps(kPopupWidth),
                ps(metrics.height), panel);
      draw_rect_border(canvas, width, height, px(kPopupX), py(metrics.top), ps(kPopupWidth),
                       ps(metrics.height), kGoldSoft, 1);
    }
    const auto draw_divider = [&](double local_x, double local_y) {
      if (impl_->art.popup_divider.valid()) {
        blit_image(canvas, width, height, px(kPopupCenterX + local_x), py(local_y),
                   ps(impl_->art.popup_divider.width), ps(impl_->art.popup_divider.height),
                   impl_->art.popup_divider.rgba.data(), impl_->art.popup_divider.width,
                   impl_->art.popup_divider.height);
      } else {
        draw_line(canvas, width, height, px(kPopupCenterX + local_x), py(local_y),
                  px(kPopupCenterX + local_x + 344), py(local_y), kGoldDim);
      }
    };
    // HeadDivider_mc (char111) at (-173,50.5), FootDivider_mc at
    // (-172, Text_mc.y + text height) -- PopupLayer.LayOutProperly.
    draw_divider(-173.0, metrics.top + 50.5);
    draw_divider(-172.0, metrics.top + metrics.divider_y);
    if (impl_->button_face) {
      const double text_center = kPopupCenterX + kPopupTextX + kPopupTextWidth / 2.0;
      int baseline = py(metrics.text_top) + impl_->button_face->ascent();
      for (const auto& line : lines) {
        const int line_width = impl_->button_face->text_width(line);
        draw_text_shadowed(canvas, width, height, *impl_->button_face, line,
                           px(text_center) - line_width / 2, baseline, kGold);
        baseline += ps(line_height);
      }
    }
    if (with_input) {
      const double input_x = kPopupCenterX - kPopupInputWidth / 2.0;
      const double input_y = metrics.top + metrics.input_y;
      const std::uint8_t input_fill[4] = {0, 0, 0, 220};
      fill_rect(canvas, width, height, px(input_x), py(input_y), ps(kPopupInputWidth),
                ps(kPopupInputHeight), input_fill);
      draw_rect_border(canvas, width, height, px(input_x), py(input_y),
                       ps(kPopupInputWidth), ps(kPopupInputHeight), kGoldSoft, 1);
      if (impl_->button_face) {
        const int text_width = impl_->button_face->text_width(input_text);
        const int text_x = px(kPopupCenterX) - text_width / 2;
        const int baseline = py(input_y) +
                             (ps(kPopupInputHeight) - impl_->button_face->line_height()) / 2 +
                             impl_->button_face->ascent();
        draw_text(canvas, width, height, *impl_->button_face, input_text, text_x, baseline,
                  kGold);
        if (std::fmod(state.time_seconds, 1.0) < 0.55) {
          const int caret_x = text_x + text_width + ps(2);
          if (caret_x <= px(input_x + kPopupInputWidth - 6)) {
            draw_line(canvas, width, height, caret_x, py(input_y + 8), caret_x,
                      py(input_y + kPopupInputHeight - 8), kGold);
          }
        }
      }
    }
    const double button_y = metrics.top + metrics.button_y;
    const double left_x = kPopupCenterX + kPopupButtonGroupX + kPopupButtonX1;
    const double right_x = kPopupCenterX + kPopupButtonGroupX + kPopupButtonX2;
    const auto draw_popup_button = [&](double bx, const std::string& label, bool left_button,
                                       bool focused) {
      if (impl_->art.popup_button.valid()) {
        blit_image(canvas, width, height, px(bx), py(button_y), ps(kPopupButtonW),
                   ps(kPopupButtonH), impl_->art.popup_button.rgba.data(),
                   impl_->art.popup_button.width, impl_->art.popup_button.height);
      } else {
        const std::uint8_t button_fill[4] = {28, 19, 10, 235};
        fill_rect(canvas, width, height, px(bx), py(button_y), ps(kPopupButtonW),
                  ps(kPopupButtonH), button_fill);
        draw_rect_border(canvas, width, height, px(bx), py(button_y), ps(kPopupButtonW),
                         ps(kPopupButtonH), kGoldSoft, 1);
      }
      if (impl_->button_face) {
        const int label_width = impl_->button_face->text_width(label);
        // Button1 TextField bounds right edge -> stage x=506.3 (right aligned);
        // Button2 mirrored TextField bounds left edge -> stage x=516.05.
        const int x_text =
            left_button ? px(506.3) - label_width : px(516.05);
        const int baseline = py(button_y + 12.5) + impl_->button_face->ascent();
        draw_text_shadowed(canvas, width, height, *impl_->button_face, label, x_text,
                           baseline, focused ? kGoldBright : kGold);
        if (focused) {
          draw_line(canvas, width, height, x_text, baseline + ps(4),
                    x_text + label_width, baseline + ps(4), kGoldBright);
        }
      }
    };
    draw_popup_button(left_x, left_label, true, focus == 0);
    if (!right_label.empty()) {
      draw_popup_button(right_x, right_label, false, focus == 1);
    }
  };

  if (state.screen == GameMenuScreen::Pause) {
    draw_pause();
    return;
  }
  if (state.screen == GameMenuScreen::SaveSelect ||
      state.screen == GameMenuScreen::LoadSelect) {
    save_renderer.render(canvas, width, height, save_state, localize, nullptr, 0, 0, true,
                         false, 0.0, include_save_hover);
    return;
  }
  if (state.screen == GameMenuScreen::Journal) {
    journal_renderer.render(canvas, width, height, journal_state, localize);
    return;
  }
  if (state.screen == GameMenuScreen::Inventory) {
    inventory_renderer.render(canvas, width, height, inventory_state, localize);
    return;
  }
  if (state.screen == GameMenuScreen::Options) {
    if (impl_->options != nullptr) {
      impl_->options->render(canvas, width, height, state.options, localize);
    }
    return;
  }
  if (state.screen == GameMenuScreen::Saving) {
    // In-game saving banner: the live scene stays visible, the game is paused
    // by the viewer while this overlay is showing.
    fill_rect(canvas, width, height, px(kBannerX), py(kBannerY), ps(kBannerW), ps(kBannerH),
              kShadow, 0.55);
    const std::uint8_t fill[4] = {12, 8, 4, 225};
    fill_rect(canvas, width, height, px(kBannerX), py(kBannerY), ps(kBannerW), ps(kBannerH),
              fill);
    draw_line(canvas, width, height, px(kBannerX), py(kBannerY), px(kBannerX + kBannerW),
              py(kBannerY), kGoldSoft);
    draw_line(canvas, width, height, px(kBannerX), py(kBannerY + kBannerH),
              px(kBannerX + kBannerW), py(kBannerY + kBannerH), kGoldSoft);
    draw_line(canvas, width, height, px(kBannerX - 36), py(kBannerY + kBannerH / 2),
              px(kBannerX), py(kBannerY + kBannerH / 2), kGoldSoft);
    draw_line(canvas, width, height, px(kBannerX + kBannerW), py(kBannerY + kBannerH / 2),
              px(kBannerX + kBannerW + 36), py(kBannerY + kBannerH / 2), kGoldSoft);
    if (impl_->button_face) {
      const std::string label = text(336213, "Saving game...");
      const int label_width = impl_->button_face->text_width(label);
      const int x_text = px(kBannerX + kBannerW / 2.0) - label_width / 2;
      const int baseline = py(kBannerY) +
                           (ps(kBannerH) - impl_->button_face->line_height()) / 2 +
                           impl_->button_face->ascent();
      draw_text_shadowed(canvas, width, height, *impl_->button_face, label, x_text, baseline,
                         kGoldBright);
    }
    return;
  }
  if (state.screen == GameMenuScreen::ScriptPopup) {
    fill_black_scrim(canvas, width, height, 128, false);
    draw_popup(state.popup_message, state.popup_with_input, state.popup_left_label,
               state.popup_button_count >= 2 ? state.popup_right_label : std::string(),
               state.modal_focus, state.popup_input);
    return;
  }
  if (state.screen == GameMenuScreen::SaveName) {
    save_renderer.render(canvas, width, height, save_state, localize, nullptr, 0, 0, true,
                         false, 0.0, include_save_hover);
    // PopupLayer root Background_mc is a full-screen black scrim at alpha 0.5.
    fill_black_scrim(canvas, width, height, 128, false);
    const std::string prompt =
        state.overwrite_prompt
            ? text(336206, "Are you sure you want to overwrite this saved game?")
            : text(363233, "Please name this saved game.");
    draw_popup(prompt, true, text(363239, "Save"), text(325484, "Cancel"),
               state.modal_focus, state.name_input);
    return;
  }
  if (state.screen == GameMenuScreen::ExitConfirm) {
    draw_pause();
    fill_black_scrim(canvas, width, height, 128, false);
    const std::string message = text(
        325620,
        "Are you sure you want to quit the game in progress and return to the main menu?");
    draw_popup(message, false, text(363223, "Exit"), text(325484, "Cancel"),
               state.modal_focus, std::string());
    return;
  }
}

const OptionsMenuRenderer& GameMenuRenderer::options_renderer() const {
  static const OptionsMenuRenderer empty{std::filesystem::path{}};
  return impl_ != nullptr && impl_->options != nullptr ? *impl_->options : empty;
}

int GameMenuRenderer::popup_button_at(
    const GameMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize,
    double sx, double sy) const {
  if (impl_ == nullptr || impl_->button_face == nullptr) {
    return -1;
  }
  const auto text = [&](std::uint32_t strref, std::string_view fallback) {
    return localize ? localize(strref, fallback) : clean_text(std::string(fallback));
  };
  std::string message;
  bool with_input = false;
  bool two_buttons = false;
  if (state.screen == GameMenuScreen::ScriptPopup) {
    message = state.popup_message;
    with_input = state.popup_with_input;
    two_buttons = state.popup_button_count >= 2;
  } else if (state.screen == GameMenuScreen::SaveName) {
    message = state.overwrite_prompt
                  ? text(336206, "Are you sure you want to overwrite this saved game?")
                  : text(363233, "Please name this saved game.");
    with_input = true;
    two_buttons = true;
  } else if (state.screen == GameMenuScreen::ExitConfirm) {
    message = text(
        325620,
        "Are you sure you want to quit the game in progress and return to the main menu?");
    two_buttons = true;
  } else {
    return -1;
  }
  const double popup_scale = impl_->font_scale > 0.0 ? impl_->font_scale : 1.0;
  auto lines = wrap_text(
      *impl_->button_face, message,
      std::max(1, static_cast<int>(std::lround(kPopupTextWidth * popup_scale))));
  if (lines.empty()) {
    lines.push_back(message);
  }
  const PopupMetrics metrics = make_popup_metrics(
      static_cast<int>(lines.size()), popup_line_height(impl_->button_face.get()),
      with_input, state.screen == GameMenuScreen::ScriptPopup ? state.popup_input
                                                               : state.name_input);
  const double button_y = metrics.top + metrics.button_y;
  const double left_x = kPopupCenterX + kPopupButtonGroupX + kPopupButtonX1;
  const double right_x = kPopupCenterX + kPopupButtonGroupX + kPopupButtonX2;
  if (two_buttons && sx >= right_x && sx <= right_x + kPopupButtonW && sy >= button_y &&
      sy <= button_y + kPopupButtonH) {
    return 1;
  }
  if (sx >= left_x && sx <= left_x + kPopupButtonW && sy >= button_y &&
      sy <= button_y + kPopupButtonH) {
    return 0;
  }
  return -1;
}

GameMenuRenderer::StageRect GameMenuRenderer::popup_button_rect(
    const GameMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize,
    int button) const {
  StageRect rect;
  if (impl_ == nullptr || impl_->button_face == nullptr || button < 0 || button > 1) {
    return rect;
  }
  const auto text = [&](std::uint32_t strref, std::string_view fallback) {
    return localize ? localize(strref, fallback) : clean_text(std::string(fallback));
  };
  std::string message;
  bool with_input = false;
  bool two_buttons = false;
  bool active = false;
  if (state.screen == GameMenuScreen::ScriptPopup) {
    message = state.popup_message;
    with_input = state.popup_with_input;
    two_buttons = state.popup_button_count >= 2;
    active = true;
  } else if (state.screen == GameMenuScreen::SaveName) {
    message = state.overwrite_prompt
                  ? text(336206, "Are you sure you want to overwrite this saved game?")
                  : text(363233, "Please name this saved game.");
    with_input = true;
    two_buttons = true;
    active = true;
  } else if (state.screen == GameMenuScreen::ExitConfirm) {
    message = text(
        325620,
        "Are you sure you want to quit the game in progress and return to the main menu?");
    two_buttons = true;
    active = true;
  }
  if (!active || (button == 1 && !two_buttons)) {
    return rect;
  }
  const double popup_scale = impl_->font_scale > 0.0 ? impl_->font_scale : 1.0;
  auto lines = wrap_text(
      *impl_->button_face, message,
      std::max(1, static_cast<int>(std::lround(kPopupTextWidth * popup_scale))));
  if (lines.empty()) {
    lines.push_back(message);
  }
  const PopupMetrics metrics = make_popup_metrics(
      static_cast<int>(lines.size()), popup_line_height(impl_->button_face.get()), with_input,
      state.screen == GameMenuScreen::ScriptPopup ? state.popup_input : state.name_input);
  rect.y = metrics.top + metrics.button_y;
  rect.x = kPopupCenterX + kPopupButtonGroupX +
           (button == 0 ? kPopupButtonX1 : kPopupButtonX2);
  rect.w = kPopupButtonW;
  rect.h = kPopupButtonH;
  return rect;
}

GameMenuRenderer::StageRect GameMenuRenderer::pause_button_rect(int button) const {
  StageRect rect;
  if (button < 0 || button >= 6) {
    return rect;
  }
  rect.x = kPauseButtonX;
  rect.y = kPauseButtonY + kPauseOffsets[button];
  rect.w = kPauseButtonW;
  rect.h = kPauseButtonH;
  return rect;
}

std::array<double, 2> GameMenuRenderer::pause_roll_alphas(int frame) const {
  const int clamped = std::clamp(frame, 0, 9);
  return {kPauseRollAlpha1[clamped], kPauseRollAlpha2[clamped]};
}

const GameMenuImage* GameMenuRenderer::pause_button_normal_image() const {
  if (impl_ == nullptr || !impl_->art.pause_button_normal.valid()) {
    return nullptr;
  }
  return &impl_->art.pause_button_normal;
}

const GameMenuImage* GameMenuRenderer::pause_button_focus_image() const {
  if (impl_ == nullptr || !impl_->art.pause_button_focus.valid()) {
    return nullptr;
  }
  return &impl_->art.pause_button_focus;
}

void GameMenuRenderer::render_pause_labels(
    std::vector<std::uint8_t>& rgba, int stage_width, int stage_height,
    const GameMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize) const {
  if (stage_width <= 0 || stage_height <= 0) {
    rgba.clear();
    return;
  }
  rgba.assign(static_cast<std::size_t>(stage_width) * stage_height * 4, 0);
  if (impl_ == nullptr || impl_->button_face == nullptr) {
    return;
  }
  const double scale = std::min(stage_width / kStageWidth, stage_height / kStageHeight);
  impl_->ensure_font_scale(scale);
  const auto px = [&](double x) { return static_cast<int>(std::lround(x * scale)); };
  const auto py = [&](double y) { return static_cast<int>(std::lround(y * scale)); };
  const auto ps = [&](double value) {
    return std::max(1, static_cast<int>(std::lround(value * scale)));
  };
  const auto text = [&](std::uint32_t strref, std::string_view fallback) {
    return localize ? localize(strref, fallback) : clean_text(std::string(fallback));
  };
  for (int index = 0; index < 6; ++index) {
    const int y = kPauseButtonY + kPauseOffsets[index];
    const std::string label = text(kPauseStrrefs[index], kPauseFallbacks[index]);
    const int label_width = impl_->button_face->text_width(label);
    const int x_text = px(kPauseButtonX + kPauseButtonW / 2.0) - label_width / 2;
    const int baseline =
        py(y) + (ps(kPauseButtonH) - impl_->button_face->line_height()) / 2 +
        impl_->button_face->ascent();
    draw_text_shadowed(rgba, stage_width, stage_height, *impl_->button_face, label, x_text,
                       baseline, kGold);
  }
}

}  // namespace dao::ui
