#include "dao/ui/chargen_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "dao/ui/font_face.hpp"

namespace dao::ui {
namespace {

constexpr double kStageW = 1024.0;
constexpr double kStageH = 768.0;
constexpr double kChainStep = 62.0;

const std::uint8_t kGold[4] = {206, 184, 116, 255};
const std::uint8_t kGoldBright[4] = {246, 222, 156, 255};
const std::uint8_t kGoldDim[4] = {126, 112, 78, 255};
const std::uint8_t kInk[4] = {38, 25, 6, 255};
const std::uint8_t kCream[4] = {232, 220, 192, 255};
const std::uint8_t kDark[4] = {18, 15, 11, 235};
const std::uint8_t kPanelLine[4] = {140, 126, 96, 200};
const std::uint8_t kGreen[4] = {110, 200, 90, 255};
const std::uint8_t kRed[4] = {200, 90, 70, 255};

// Appearance slider row geometry (matches the retail Slider row: arrow buttons
// at both ends, a thin line track with a diamond handle, attribute name to the
// right of the right arrow, no numeric readout or filled bar).
constexpr double kSliderRowX = 580.0;
constexpr double kSliderRowW = 390.0;
constexpr double kSliderArrowLeftX = 588.0;
constexpr double kSliderTrackX = 608.0;
constexpr double kSliderTrackW = 138.0;
constexpr double kSliderArrowRightX = 760.0;
constexpr double kSliderLabelX = 772.0;
constexpr double kSliderHitX = 584.0;
constexpr double kSliderHitW = 188.0;

struct Rect {
  double x = 0;
  double y = 0;
  double w = 0;
  double h = 0;
  [[nodiscard]] bool contains(double px, double py) const {
    return px >= x && py >= y && px < x + w && py < y + h;
  }
};

struct Image {
  std::vector<std::uint8_t> rgba;
  int w = 0;
  int h = 0;
  [[nodiscard]] bool valid() const { return w > 0 && h > 0 && !rgba.empty(); }
};

struct PortraitSliderSpec {
  const char* label;
  float minimum;
  float maximum;
  float step;
  bool integer;
};

constexpr PortraitSliderSpec kPortraitSliders[7] = {
    {"Look Up / Down", -30.0F, 30.0F, 1.0F, false},
    {"Turn Left / Right", -45.0F, 45.0F, 1.0F, false},
    {"Camera Distance", 0.5F, 0.72F, 0.005F, false},
    {"Move Left / Right", -0.036F, 0.036F, 0.004F, false},
    {"Move Up / Down", -0.02F, 0.1F, 0.01F, false},
    {"Background", 1.0F, 20.0F, 1.0F, true},
    {"Expression", 0.0F, 0.13333334F, 0.005F, false},
};


float portrait_slider_number(const ChargenPortraitSettings& settings, int index) {
  switch (index) {
    case 0:
      return settings.pitch;
    case 1:
      return settings.yaw;
    case 2:
      return settings.distance;
    case 3:
      return settings.horizontal;
    case 4:
      return settings.vertical;
    case 5:
      return static_cast<float>(settings.background);
    default:
      return settings.expression;
  }
}

void set_portrait_slider(ChargenPortraitSettings& settings, int index, float value) {
  const auto& spec = kPortraitSliders[index];
  value = std::clamp(value, spec.minimum, spec.maximum);
  if (spec.step > 0.0F) {
    value = spec.minimum + std::round((value - spec.minimum) / spec.step) * spec.step;
    value = std::clamp(value, spec.minimum, spec.maximum);
  }
  switch (index) {
    case 0:
      settings.pitch = value;
      break;
    case 1:
      settings.yaw = value;
      break;
    case 2:
      settings.distance = value;
      break;
    case 3:
      settings.horizontal = value;
      break;
    case 4:
      settings.vertical = value;
      break;
    case 5:
      settings.background = std::clamp(static_cast<int>(std::lround(value)), 1, 20);
      break;
    default:
      settings.expression = value;
      break;
  }
}

bool read_image(const std::filesystem::path& prefix, Image& out) {
  std::ifstream size_in(prefix.string() + ".size");
  if (!size_in) {
    return false;
  }
  int w = 0;
  int h = 0;
  if (!(size_in >> w >> h) || w <= 0 || h <= 0) {
    return false;
  }
  std::ifstream in(prefix.string() + ".rgba", std::ios::binary);
  if (!in) {
    return false;
  }
  std::vector<std::uint8_t> data(static_cast<std::size_t>(w) * h * 4);
  in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!in) {
    return false;
  }
  out.rgba = std::move(data);
  out.w = w;
  out.h = h;
  return true;
}

std::unique_ptr<FontFace> load_face(int px, const std::filesystem::path& dir, bool body) {
  const char* name = body ? "nogard_text.ttf" : "nogard.ttf";
  const auto candidate = dir / name;
  if (std::filesystem::exists(candidate)) {
    if (auto face = FontFace::load(candidate.string(), px)) {
      return face;
    }
  }
  for (const char* system_face :
       {"/usr/share/fonts/noto/NotoSerif-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSerif.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
        "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf"}) {
    if (std::filesystem::exists(system_face)) {
      if (auto face = FontFace::load(system_face, px)) {
        return face;
      }
    }
  }
  return FontFace::load_default(px);
}

class Draw {
 public:
  Draw(std::vector<std::uint8_t>& rgba, int w, int h, double scale)
      : rgba_(rgba), w_(w), h_(h), scale_(scale > 0.0 ? scale : 1.0) {}

  [[nodiscard]] int px(double v) const { return static_cast<int>(std::lround(v * scale_)); }

  void blend(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, double alpha) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_ || alpha <= 0.0) {
      return;
    }
    auto* p = &rgba_[static_cast<std::size_t>((y * w_ + x) * 4)];
    const double a = std::clamp(alpha, 0.0, 1.0);
    if (p[3] == 0) {
      p[0] = r;
      p[1] = g;
      p[2] = b;
      p[3] = static_cast<std::uint8_t>(std::lround(a * 255.0));
      return;
    }
    const double dst_a = p[3] / 255.0;
    const double out_a = a + dst_a * (1.0 - a);
    if (out_a <= 0.0) {
      return;
    }
    p[0] = static_cast<std::uint8_t>(std::lround((r * a + p[0] * dst_a * (1.0 - a)) / out_a));
    p[1] = static_cast<std::uint8_t>(std::lround((g * a + p[1] * dst_a * (1.0 - a)) / out_a));
    p[2] = static_cast<std::uint8_t>(std::lround((b * a + p[2] * dst_a * (1.0 - a)) / out_a));
    p[3] = static_cast<std::uint8_t>(std::lround(out_a * 255.0));
  }

  void fill_rect(double x, double y, double w, double h, const std::uint8_t c[4],
                 const Rect* clip = nullptr) {
    const int x0 = px(x);
    const int y0 = px(y);
    const int x1 = px(x + w);
    const int y1 = px(y + h);
    for (int py = y0; py < y1; ++py) {
      for (int int_x = x0; int_x < x1; ++int_x) {
        if (clip != nullptr && !point_in_clip(int_x, py, *clip)) {
          continue;
        }
        blend(int_x, py, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void stroke_rect(double x, double y, double w, double h, const std::uint8_t c[4],
                   double thickness = 1.0) {
    fill_rect(x, y, w, thickness, c);
    fill_rect(x, y + h - thickness, w, thickness, c);
    fill_rect(x, y + thickness, thickness, h - 2 * thickness, c);
    fill_rect(x + w - thickness, y + thickness, thickness, h - 2 * thickness, c);
  }

  void triangle_up(double cx, double cy, double size, const std::uint8_t c[4]) {
    const int cx_i = px(cx);
    const int cy_i = px(cy);
    const int sz = std::max(2, px(size) / 2);
    for (int dy = 0; dy < sz; ++dy) {
      const int span = (sz - dy);
      for (int dx = -span; dx <= span; ++dx) {
        blend(cx_i + dx, cy_i - sz / 2 + dy, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void triangle_down(double cx, double cy, double size, const std::uint8_t c[4]) {
    const int cx_i = px(cx);
    const int cy_i = px(cy);
    const int sz = std::max(2, px(size) / 2);
    for (int dy = 0; dy < sz; ++dy) {
      const int span = dy;
      for (int dx = -span; dx <= span; ++dx) {
        blend(cx_i + dx, cy_i - sz / 2 + dy, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void triangle_left(double cx, double cy, double size, const std::uint8_t c[4]) {
    const int cx_i = px(cx);
    const int cy_i = px(cy);
    const int sz = std::max(2, px(size) / 2);
    for (int dx = 0; dx < sz; ++dx) {
      const int span = sz - dx;
      for (int dy = -span; dy <= span; ++dy) {
        blend(cx_i - sz / 2 + dx, cy_i + dy, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void triangle_right(double cx, double cy, double size, const std::uint8_t c[4]) {
    const int cx_i = px(cx);
    const int cy_i = px(cy);
    const int sz = std::max(2, px(size) / 2);
    for (int dx = 0; dx < sz; ++dx) {
      const int span = dx + 1;
      for (int dy = -span; dy <= span; ++dy) {
        blend(cx_i - sz / 2 + dx, cy_i + dy, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void diamond(double cx, double cy, double rx, double ry, const std::uint8_t c[4]) {
    const int cx_i = px(cx);
    const int cy_i = px(cy);
    const int rx_i = std::max(2, px(rx));
    const int ry_i = std::max(2, px(ry));
    for (int dy = -ry_i; dy <= ry_i; ++dy) {
      const double falloff = 1.0 - static_cast<double>(std::abs(dy)) / (ry_i + 0.5);
      const int span = static_cast<int>(std::lround(rx_i * falloff));
      for (int dx = -span; dx <= span; ++dx) {
        blend(cx_i + dx, cy_i + dy, c[0], c[1], c[2], c[3] / 255.0);
      }
    }
  }

  void blit(const Image& image, double dx, double dy, double dw, double dh, double alpha = 1.0,
            const Rect* clip = nullptr, double dim = 1.0) {
    if (!image.valid() || dw <= 0.0 || dh <= 0.0) {
      return;
    }
    const int x0 = px(dx);
    const int y0 = px(dy);
    const int x1 = px(dx + dw);
    const int y1 = px(dy + dh);
    if (x1 <= x0 || y1 <= y0) {
      return;
    }
    for (int py = y0; py < y1; ++py) {
      if (clip != nullptr && !point_in_clip(px(0), py, *clip)) {
        // Only the row clip matters; x is checked per pixel below.
      }
      const double v = ((py + 0.5 - y0) / static_cast<double>(y1 - y0)) * image.h - 0.5;
      const int sy0 = std::clamp(static_cast<int>(std::floor(v)), 0, image.h - 1);
      const int sy1 = std::clamp(sy0 + 1, 0, image.h - 1);
      const double fy = std::clamp(v - std::floor(v), 0.0, 1.0);
      for (int int_x = x0; int_x < x1; ++int_x) {
        if (clip != nullptr && !point_in_clip(int_x, py, *clip)) {
          continue;
        }
        const double u = ((int_x + 0.5 - x0) / static_cast<double>(x1 - x0)) * image.w - 0.5;
        const int sx0 = std::clamp(static_cast<int>(std::floor(u)), 0, image.w - 1);
        const int sx1 = std::clamp(sx0 + 1, 0, image.w - 1);
        const double fx = std::clamp(u - std::floor(u), 0.0, 1.0);
        const auto sample = [&](int sx, int sy, int channel) {
          return static_cast<double>(
              image.rgba[static_cast<std::size_t>((sy * image.w + sx) * 4 + channel)]);
        };
        double channels[4] = {0.0, 0.0, 0.0, 0.0};
        for (int channel = 0; channel < 4; ++channel) {
          const double top = sample(sx0, sy0, channel) * (1.0 - fx) +
                             sample(sx1, sy0, channel) * fx;
          const double bottom = sample(sx0, sy1, channel) * (1.0 - fx) +
                                sample(sx1, sy1, channel) * fx;
          channels[channel] = top * (1.0 - fy) + bottom * fy;
        }
        const double a = (channels[3] / 255.0) * alpha;
        if (a <= 0.0) {
          continue;
        }
        blend(int_x, py, static_cast<std::uint8_t>(std::lround(channels[0] * dim)),
              static_cast<std::uint8_t>(std::lround(channels[1] * dim)),
              static_cast<std::uint8_t>(std::lround(channels[2] * dim)), a);
      }
    }
  }

  void text(const FontFace& face, std::string_view value, double x, double baseline,
            const std::uint8_t colour[4], int align = 0, double alpha = 1.0,
            const Rect* clip = nullptr) {
    const int width = face.text_width(value);
    int pen_x = px(x);
    if (align == 1) {
      pen_x -= width / 2;
    } else if (align == 2) {
      pen_x -= width;
    }
    const int baseline_px = px(baseline);
    const auto& atlas = face.atlas();
    for (const auto* it = value.data(); it != value.data() + value.size();) {
      std::size_t index = static_cast<std::size_t>(it - value.data());
      const std::uint32_t cp = next_utf8_codepoint(value, index);
      it = value.data() + index;
      const auto& metric = face.glyph(cp);
      if (metric.width > 0 && metric.height > 0) {
        const int left = pen_x + metric.bearing_x;
        const int top = baseline_px - metric.bearing_y;
        for (int gy = 0; gy < metric.height; ++gy) {
          for (int gx = 0; gx < metric.width; ++gx) {
            const int sx = metric.x + gx;
            const int sy = metric.y + gy;
            if (sx < 0 || sy < 0 || sx >= atlas.width || sy >= atlas.height) {
              continue;
            }
            if (clip != nullptr && !point_in_clip(left + gx, top + gy, *clip)) {
              continue;
            }
            const auto* p = &atlas.rgba[static_cast<std::size_t>((sy * atlas.width + sx) * 4)];
            const double a = (p[3] / 255.0) * alpha;
            if (a > 0.0) {
              blend(left + gx, top + gy, colour[0], colour[1], colour[2], a);
            }
          }
        }
      }
      pen_x += metric.advance;
    }
  }

  [[nodiscard]] int text_width(const FontFace& face, std::string_view value) const {
    return face.text_width(value);
  }

  [[nodiscard]] int line_height(const FontFace& face) const { return face.line_height(); }

  [[nodiscard]] int ascent(const FontFace& face) const { return face.ascent(); }

  [[nodiscard]] int width() const { return w_; }
  [[nodiscard]] int height() const { return h_; }

 private:
  [[nodiscard]] bool point_in_clip(int x, int y, const Rect& clip) const {
    return x >= px(clip.x) && x < px(clip.x + clip.w) && y >= px(clip.y) &&
           y < px(clip.y + clip.h);
  }

  std::vector<std::uint8_t>& rgba_;
  int w_;
  int h_;
  double scale_;
};

void draw_appearance_slider_row(Draw& d, const FontFace& face, double row_y,
                               std::string_view label, double t, bool active) {
  if (active) {
    d.fill_rect(kSliderRowX, row_y, kSliderRowW, 30.0,
                std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
  }
  const auto arrow_colour = active ? kGoldBright : kGold;
  // Draw::triangle_left/right are named for the edge they point toward the
  // track: triangle_right points left, triangle_left points right.
  d.triangle_right(kSliderArrowLeftX, row_y + 15.0, 9.0, arrow_colour);
  d.triangle_left(kSliderArrowRightX, row_y + 15.0, 9.0, arrow_colour);
  // Thin unfilled bronze track with small end caps (retail look: no bar fill).
  const std::array<std::uint8_t, 4> track_colour{150, 130, 92, 240};
  d.fill_rect(kSliderTrackX, row_y + 15.0, kSliderTrackW, 2.0, track_colour.data());
  d.fill_rect(kSliderTrackX - 1.0, row_y + 13.0, 2.0, 6.0, track_colour.data());
  d.fill_rect(kSliderTrackX + kSliderTrackW - 1.0, row_y + 13.0, 2.0, 6.0,
              track_colour.data());
  const double clamped = std::clamp(t, 0.0, 1.0);
  const double handle_x = kSliderTrackX + clamped * kSliderTrackW;
  d.diamond(handle_x, row_y + 15.5, 5.5, 7.5, arrow_colour);
  d.diamond(handle_x, row_y + 15.0, 2.5, 3.5, kCream);
  d.text(face, label, kSliderLabelX, row_y + 21.0, active ? kGoldBright : kGold, 0);
}

std::vector<std::string> wrap_text(const FontFace& face, std::string_view text, int max_width) {
  std::vector<std::string> lines;
  std::size_t pos = 0;
  while (pos < text.size()) {
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\r' || text[pos] == '\n')) {
      ++pos;
    }
    if (pos >= text.size()) {
      break;
    }
    std::size_t end = pos;
    while (end < text.size() && text[end] != ' ' && text[end] != '\r' && text[end] != '\n') {
      ++end;
    }
    const std::string word(text.substr(pos, end - pos));
    pos = end;
    // A line of its own after an explicit newline.
    if (!lines.empty() && !lines.back().empty()) {
      const std::string candidate = lines.back() + " " + word;
      if (face.text_width(candidate) <= max_width) {
        lines.back() = candidate;
      } else {
        lines.push_back(word);
      }
    } else {
      lines.push_back(word);
    }
    // Preserve explicit paragraph breaks as empty separators (handled by the
    // caller using the source text's \n earlier).
    if (end < text.size() && text[end] == '\n' && pos < text.size()) {
      lines.emplace_back();
    }
  }
  return lines;
}

std::vector<std::string> split_paragraphs(std::string_view text) {
  std::vector<std::string> paragraphs;
  std::string current;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\r' || c == '\n') {
      if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
        ++i;
      }
      paragraphs.push_back(current);
      current.clear();
      continue;
    }
    current.push_back(c);
  }
  if (!current.empty()) {
    paragraphs.push_back(current);
  }
  if (paragraphs.empty()) {
    paragraphs.emplace_back();
  }
  return paragraphs;
}

std::string roman(int rank) {
  switch (rank) {
    case 1:
      return "I";
    case 2:
      return "II";
    case 3:
      return "III";
    case 4:
      return "IV";
    default:
      return std::to_string(rank);
  }
}

std::string use_type_label(int use_type) {
  switch (use_type) {
    case 1:
      return "Activated";
    case 2:
      return "Sustained";
    case 3:
      return "Passive";
    case 4:
      return "Upgrade";
    default:
      return "";
  }
}

}  // namespace

struct ChargenMenu::Impl {
  content::ChargenData data;
  bool has_data = false;
  ChargenScreen screen = ChargenScreen::RaceGender;
  int gender_index = 0;
  int race_index = 0;
  int class_index = 0;
  int background_id = 0;
  int appearance_group = 0;
  int appearance_preset_index = 0;
  int appearance_voice_index = 0;
  int hair_index = -2;
  int beard_index = -2;
  int hair_color_index = -2;
  int eyebrows_index = -2;
  int stubble_index = -2;
  int eyebrow_color_index = -2;
  int skin_complexion_index = -2;
  int skin_tone_index = -2;
  int blush_color_index = -2;
  float blush_intensity_value = -1.0F;
  int eye_shadow_color_index = -2;
  float eye_shadow_intensity_value = -1.0F;
  int eye_shape_index = -2;
  float eye_spacing_value = -2.0F;
  float eye_height_value = -2.0F;
  float eye_size_value = -2.0F;
  int eye_color_index = -2;
  int nose_shape_index = -2;
  float nose_bridge_depth_value = -2.0F;
  float nose_bridge_width_value = -2.0F;
  float nose_height_value = -2.0F;
  float nose_depth_value = -2.0F;
  float nose_tip_width_value = -2.0F;
  float nose_size_value = -2.0F;
  float nose_tip_depth_value = -2.0F;
  float nose_nostril_width_value = -2.0F;
  float mouth_height_value = -2.0F;
  float mouth_lip_size_value = -2.0F;
  float mouth_width_value = -2.0F;
  float mouth_overbite_value = -2.0F;
  float jaw_cheekbone_depth_value = -2.0F;
  float jaw_cheekbone_width_value = -2.0F;
  float jaw_cheek_shallow_full_value = -2.0F;
  float jaw_cheekbone_height_value = -2.0F;
  float jaw_cheek_width_value = -2.0F;
  float jaw_brow_depth_value = -2.0F;
  float jaw_brow_height_value = -2.0F;
  float jaw_chin_height_value = -2.0F;
  float jaw_chin_depth_value = -2.0F;
  float jaw_chin_width_value = -2.0F;
  float jaw_jaw_width_value = -2.0F;
  float neck_ear_height_value = -2.0F;
  float neck_ear_size_value = -2.0F;
  float neck_thickness_value = -2.0F;
  int lip_color_index = -2;
  float lip_intensity_value = -1.0F;
  int tattoo_index = -2;
  int tattoo_color_index = -2;
  float tattoo_intensity_value = -1.0F;
  bool voice_preview_pending = false;
  Image portrait;
  Image body_preview;
  ChargenPortraitSettings portrait_settings;
  std::array<int, 7> spent{};
  std::vector<int> purchased;
  int difficulty_id = 1;
  bool difficulty_open = false;
  bool difficulty_picker_open = false;
  bool quick_exit = false;
  ChargenHit hover;
  int name_cursor_focus = 0;
  std::string first_name;
  std::string surname;
  bool name_edited = false;
  int selected_ability_id = 0;
  bool ability_user_selected = false;
  int ability_scroll = 0;
  int hover_attribute = -1;
  bool start_pending = false;
  bool back_pending = false;
  std::uint64_t revision = 1;
  std::array<ChargenAbilityGroupView, 2> ability_views{};
  std::vector<int> ability_chain_counts[2];

  std::filesystem::path art_dir;
  bool art_ready = false;
  std::array<render::Texture, 5> bases;
  std::array<bool, 5> base_ready{};
  mutable std::array<render::Texture, 5> chrome_bases;
  mutable std::array<bool, 5> chrome_ready{};
  mutable std::map<std::string, Image> icons;
  mutable std::map<int, std::unique_ptr<FontFace>> title_faces;
  mutable std::map<int, std::unique_ptr<FontFace>> body_faces;

  [[nodiscard]] bool ready() const { return has_data; }

  void ensure_chrome(int index) const {
    if (index < 0 || index >= 5 || chrome_ready[static_cast<std::size_t>(index)] ||
        !base_ready[static_cast<std::size_t>(index)]) {
      return;
    }
    const auto slot = static_cast<std::size_t>(index);
    const auto& base = bases[slot];
    const std::size_t pixels = static_cast<std::size_t>(base.width) * base.height;
    render::Texture texture;
    texture.width = base.width;
    texture.height = base.height;
    texture.mipmaps = false;
    texture.rgba.assign(pixels * 4U, 0U);
    for (int y = 0; y < base.height; ++y) {
      for (int x = 0; x < base.width; ++x) {
        const std::size_t i = static_cast<std::size_t>(y * base.width + x);
        const std::uint8_t* src = &base.rgba[i * 4U];
        // Flat background in the left 3D field is transparent; the right
        // panel (x >= kChargenPanelLeft) and all chrome stay opaque.
        const bool flat_bg = src[0] == 12U && src[1] == 10U && src[2] == 8U;
        if (flat_bg && x < kChargenPanelLeft) {
          continue;
        }
        std::uint8_t* dst = &texture.rgba[i * 4U];
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = 255U;
      }
    }
    chrome_bases[slot] = std::move(texture);
    chrome_ready[slot] = true;
  }
  [[nodiscard]] const content::ChargenGender* gender() const {
    return gender_index >= 0 && gender_index < static_cast<int>(data.genders.size())
               ? &data.genders[static_cast<std::size_t>(gender_index)]
               : nullptr;
  }
  [[nodiscard]] const content::ChargenRace* race() const {
    return race_index >= 0 && race_index < static_cast<int>(data.races.size())
               ? &data.races[static_cast<std::size_t>(race_index)]
               : nullptr;
  }
  [[nodiscard]] const content::ChargenClass* class_info() const {
    return class_index >= 0 && class_index < static_cast<int>(data.classes.size())
               ? &data.classes[static_cast<std::size_t>(class_index)]
               : nullptr;
  }
  [[nodiscard]] const content::ChargenBackground* background() const {
    return background_id > 0 ? &data.background(background_id) : nullptr;
  }
  [[nodiscard]] int gender_id() const {
    const auto* g = gender();
    return g != nullptr ? g->id : 0;
  }
  [[nodiscard]] int race_id() const {
    const auto* r = race();
    return r != nullptr ? r->id : 0;
  }
  [[nodiscard]] int class_id() const {
    const auto* c = class_info();
    return c != nullptr ? c->id : 0;
  }
  [[nodiscard]] int talent_type() const {
    const auto* c = class_info();
    return c != nullptr && c->uses_mana ? 2 : 1;
  }

  bool class_available_for_race(int class_id_value, int race_id_value) const {
    for (const auto& bg : data.backgrounds) {
      if (bg.valid_for(race_id_value, class_id_value)) {
        return true;
      }
    }
    return false;
  }

  std::vector<const content::ChargenBackground*> backgrounds_for(bool for_race_only) const {
    std::vector<const content::ChargenBackground*> result;
    const int r = race_id();
    const int c = class_id();
    if (r == 0 || (!for_race_only && c == 0)) {
      return result;
    }
    for (const auto& bg : data.backgrounds) {
      const bool race_ok = (r == 1 && bg.valid_race_dwarf) || (r == 2 && bg.valid_race_elf) ||
                           (r == 3 && bg.valid_race_human);
      const bool class_ok = for_race_only || c == 0 || bg.valid_for(r, c);
      if (race_ok && class_ok) {
        result.push_back(&bg);
      }
    }
    return result;
  }

  std::vector<const content::ChargenBackground*> visible_backgrounds() const {
    return backgrounds_for(class_id() == 0);
  }

  int background_index() const {
    const auto list = backgrounds_for(false);
    for (std::size_t i = 0; i < list.size(); ++i) {
      if (list[i]->id == background_id) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  [[nodiscard]] const content::ChargenHeadPresetSet* appearance_presets() const {
    if (!ready()) {
      return nullptr;
    }
    const auto* g = gender();
    return data.head_presets_for(race_id(), g != nullptr ? g->id : 1);
  }

  [[nodiscard]] std::string current_preset_name() const {
    const auto* set = appearance_presets();
    if (set == nullptr || set->presets.empty()) {
      return {};
    }
    const int index = std::clamp(appearance_preset_index, 0,
                                 static_cast<int>(set->presets.size()) - 1);
    return set->presets[static_cast<std::size_t>(index)];
  }

  struct HairSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  struct SkinSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<SkinSliderSpec> skin_slider_specs() const {
    std::vector<SkinSliderSpec> out;
    if (!data.skin_complexions.empty()) {
      out.push_back({"Skin Complexion", 0.0F,
                     static_cast<float>(data.skin_complexions.size() - 1), 1.0F, true, 0});
    }
    if (!data.skin_colors.empty()) {
      out.push_back({"Skin Tone", 0.0F, static_cast<float>(data.skin_colors.size() - 1),
                     1.0F, true, 1});
    }
    if (gender_id() == 2) {
      if (!data.blush_makeup_colors.empty()) {
        out.push_back({"Blush Color", 0.0F,
                       static_cast<float>(data.blush_makeup_colors.size() - 1), 1.0F, true, 2});
        out.push_back({"Blush Intensity", 0.0F, 1.0F, 0.01F, false, 3});
      }
      if (!data.eye_makeup_colors.empty()) {
        out.push_back({"Eye Shadow Color", 0.0F,
                       static_cast<float>(data.eye_makeup_colors.size() - 1), 1.0F, true, 4});
        out.push_back({"Eye Shadow Intensity", 0.0F, 1.0F, 0.01F, false, 5});
      }
      if (!data.lip_makeup_colors.empty()) {
        out.push_back({"Lip Color", 0.0F,
                       static_cast<float>(data.lip_makeup_colors.size() - 1), 1.0F, true, 6});
        out.push_back({"Lip Intensity", 0.0F, 1.0F, 0.01F, false, 7});
      }
    }
    const auto tattoo_list =
        data.tattoos_for(race_id(), background_id);
    if (!tattoo_list.empty()) {
      out.push_back({"Tattoo", 0.0F, static_cast<float>(tattoo_list.size() - 1), 1.0F, true, 8});
      if (!data.tattoo_colors.empty()) {
        out.push_back({"Tattoo Color", 0.0F,
                       static_cast<float>(data.tattoo_colors.size() - 1), 1.0F, true, 9});
      }
      out.push_back({"Tattoo Intensity", 0.4F, 1.0F, 0.01F, false, 10});
    }
    return out;
  }

  struct EyeSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<EyeSliderSpec> eye_slider_specs() const {
    std::vector<EyeSliderSpec> out;
    out.push_back({"Eye Shape", 0.0F, 4.0F, 1.0F, true, 0});
    out.push_back({"Eye Spacing", -1.0F, 1.0F, 0.05F, false, 1});
    out.push_back({"Eye Height", -1.0F, 1.0F, 0.05F, false, 2});
    out.push_back({"Eye Size", -1.0F, 1.0F, 0.05F, false, 3});
    if (!data.eye_colors.empty()) {
      out.push_back({"Eye Color", 0.0F,
                     static_cast<float>(data.eye_colors.size() - 1), 1.0F, true, 4});
    }
    return out;
  }

  [[nodiscard]] float eye_slider_value(int kind) const {
    switch (kind) {
      case 0:
        return static_cast<float>(eye_shape_index);
      case 1:
        return eye_spacing_value;
      case 2:
        return eye_height_value;
      case 3:
        return eye_size_value;
      default:
        return static_cast<float>(eye_color_index);
    }
  }

  void set_eye_slider_value(int kind, float value) {
    switch (kind) {
      case 0:
        eye_shape_index = static_cast<int>(std::lround(value));
        break;
      case 1:
        eye_spacing_value = value;
        break;
      case 2:
        eye_height_value = value;
        break;
      case 3:
        eye_size_value = value;
        break;
      default:
        eye_color_index = static_cast<int>(std::lround(value));
        break;
    }
  }

  void reset_eyes_overrides() {
    eye_shape_index = -2;
    eye_spacing_value = -2.0F;
    eye_height_value = -2.0F;
    eye_size_value = -2.0F;
    eye_color_index = -2;
  }

  [[nodiscard]] ChargenEyesSettings eyes_settings_array() const {
    ChargenEyesSettings settings;
    settings.shape = eye_shape_index;
    settings.spacing = eye_spacing_value;
    settings.height = eye_height_value;
    settings.size = eye_size_value;
    settings.color = eye_color_index;
    return settings;
  }

  [[nodiscard]] int nose_shape_count() const {
    const int race = race_id();
    const bool female = gender_id() == 2;
    if (race == 1) {
      return 6;
    }
    if (race == 2) {
      return female ? 6 : 5;
    }
    return female ? 4 : 6;
  }

  struct NoseSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<NoseSliderSpec> nose_slider_specs() const {
    return {
        {"Nose Shape", 0.0F, static_cast<float>(nose_shape_count()), 1.0F, true, 0},
        {"Bridge Depth", -1.0F, 1.0F, 0.05F, false, 1},
        {"Bridge Width", -1.0F, 1.0F, 0.05F, false, 2},
        {"Nose Height", -1.0F, 1.0F, 0.05F, false, 3},
        {"Nose Depth", -1.0F, 1.0F, 0.05F, false, 4},
        {"Tip Width", -1.0F, 1.0F, 0.05F, false, 5},
        {"Nose Size", -1.0F, 1.0F, 0.05F, false, 6},
        {"Tip Depth", -1.0F, 1.0F, 0.05F, false, 7},
        {"Nostril Width", -1.0F, 1.0F, 0.05F, false, 8},
    };
  }

  [[nodiscard]] float nose_slider_value(int kind) const {
    switch (kind) {
      case 0:
        return static_cast<float>(nose_shape_index);
      case 1:
        return nose_bridge_depth_value;
      case 2:
        return nose_bridge_width_value;
      case 3:
        return nose_height_value;
      case 4:
        return nose_depth_value;
      case 5:
        return nose_tip_width_value;
      case 6:
        return nose_size_value;
      case 7:
        return nose_tip_depth_value;
      default:
        return nose_nostril_width_value;
    }
  }

  void set_nose_slider_value(int kind, float value) {
    switch (kind) {
      case 0:
        nose_shape_index = static_cast<int>(std::lround(value));
        break;
      case 1:
        nose_bridge_depth_value = value;
        break;
      case 2:
        nose_bridge_width_value = value;
        break;
      case 3:
        nose_height_value = value;
        break;
      case 4:
        nose_depth_value = value;
        break;
      case 5:
        nose_tip_width_value = value;
        break;
      case 6:
        nose_size_value = value;
        break;
      case 7:
        nose_tip_depth_value = value;
        break;
      default:
        nose_nostril_width_value = value;
        break;
    }
  }

  void reset_nose_overrides() {
    nose_shape_index = -2;
    nose_bridge_depth_value = -2.0F;
    nose_bridge_width_value = -2.0F;
    nose_height_value = -2.0F;
    nose_depth_value = -2.0F;
    nose_tip_width_value = -2.0F;
    nose_size_value = -2.0F;
    nose_tip_depth_value = -2.0F;
    nose_nostril_width_value = -2.0F;
  }

  [[nodiscard]] ChargenNoseSettings nose_settings_array() const {
    ChargenNoseSettings settings;
    settings.shape = nose_shape_index;
    settings.bridge_depth = nose_bridge_depth_value;
    settings.bridge_width = nose_bridge_width_value;
    settings.nose_height = nose_height_value;
    settings.nose_depth = nose_depth_value;
    settings.tip_width = nose_tip_width_value;
    settings.nose_size = nose_size_value;
    settings.tip_depth = nose_tip_depth_value;
    settings.nostril_width = nose_nostril_width_value;
    return settings;
  }

  struct MouthSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<MouthSliderSpec> mouth_slider_specs() const {
    return {
        {"Mouth Height", -1.0F, 1.0F, 0.05F, false, 0},
        {"Lip Size", -1.0F, 1.0F, 0.05F, false, 1},
        {"Mouth Width", -1.0F, 1.0F, 0.05F, false, 2},
        {"Overbite / Underbite", -1.0F, 1.0F, 0.05F, false, 3},
    };
  }

  [[nodiscard]] float mouth_slider_value(int kind) const {
    switch (kind) {
      case 0:
        return mouth_height_value;
      case 1:
        return mouth_lip_size_value;
      case 2:
        return mouth_width_value;
      default:
        return mouth_overbite_value;
    }
  }

  void set_mouth_slider_value(int kind, float value) {
    switch (kind) {
      case 0:
        mouth_height_value = value;
        break;
      case 1:
        mouth_lip_size_value = value;
        break;
      case 2:
        mouth_width_value = value;
        break;
      default:
        mouth_overbite_value = value;
        break;
    }
  }

  void reset_mouth_overrides() {
    mouth_height_value = -2.0F;
    mouth_lip_size_value = -2.0F;
    mouth_width_value = -2.0F;
    mouth_overbite_value = -2.0F;
  }

  [[nodiscard]] ChargenMouthSettings mouth_settings_array() const {
    ChargenMouthSettings settings;
    settings.height = mouth_height_value;
    settings.lip_size = mouth_lip_size_value;
    settings.width = mouth_width_value;
    settings.overbite_underbite = mouth_overbite_value;
    return settings;
  }

  struct JawSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<JawSliderSpec> jaw_slider_specs() const {
    return {
        {"Cheekbone Depth", -1.0F, 1.0F, 0.05F, false, 0},
        {"Cheekbone Width", -1.0F, 1.0F, 0.05F, false, 1},
        {"Cheek Shallow / Full", 0.0F, 1.0F, 0.05F, false, 2},
        {"Cheekbone Height", -1.0F, 1.0F, 0.05F, false, 3},
        {"Cheek Width", 0.0F, 1.0F, 0.05F, false, 4},
        {"Brow Depth", -1.0F, 1.0F, 0.05F, false, 5},
        {"Brow Height", -1.0F, 1.0F, 0.05F, false, 6},
        {"Chin Height", -1.0F, 1.0F, 0.05F, false, 7},
        {"Chin Depth", -1.0F, 1.0F, 0.05F, false, 8},
        {"Chin Width", -1.0F, 1.0F, 0.05F, false, 9},
        {"Jaw Width", -1.0F, 1.0F, 0.05F, false, 10},
    };
  }

  [[nodiscard]] float jaw_slider_value(int kind) const {
    switch (kind) {
      case 0: return jaw_cheekbone_depth_value;
      case 1: return jaw_cheekbone_width_value;
      case 2: return jaw_cheek_shallow_full_value;
      case 3: return jaw_cheekbone_height_value;
      case 4: return jaw_cheek_width_value;
      case 5: return jaw_brow_depth_value;
      case 6: return jaw_brow_height_value;
      case 7: return jaw_chin_height_value;
      case 8: return jaw_chin_depth_value;
      case 9: return jaw_chin_width_value;
      default: return jaw_jaw_width_value;
    }
  }

  void set_jaw_slider_value(int kind, float value) {
    switch (kind) {
      case 0: jaw_cheekbone_depth_value = value; break;
      case 1: jaw_cheekbone_width_value = value; break;
      case 2: jaw_cheek_shallow_full_value = value; break;
      case 3: jaw_cheekbone_height_value = value; break;
      case 4: jaw_cheek_width_value = value; break;
      case 5: jaw_brow_depth_value = value; break;
      case 6: jaw_brow_height_value = value; break;
      case 7: jaw_chin_height_value = value; break;
      case 8: jaw_chin_depth_value = value; break;
      case 9: jaw_chin_width_value = value; break;
      default: jaw_jaw_width_value = value; break;
    }
  }

  void reset_jaw_overrides() {
    jaw_cheekbone_depth_value = -2.0F;
    jaw_cheekbone_width_value = -2.0F;
    jaw_cheek_shallow_full_value = -2.0F;
    jaw_cheekbone_height_value = -2.0F;
    jaw_cheek_width_value = -2.0F;
    jaw_brow_depth_value = -2.0F;
    jaw_brow_height_value = -2.0F;
    jaw_chin_height_value = -2.0F;
    jaw_chin_depth_value = -2.0F;
    jaw_chin_width_value = -2.0F;
    jaw_jaw_width_value = -2.0F;
  }

  [[nodiscard]] ChargenJawSettings jaw_settings_array() const {
    ChargenJawSettings settings;
    settings.cheekbone_depth = jaw_cheekbone_depth_value;
    settings.cheekbone_width = jaw_cheekbone_width_value;
    settings.cheek_shallow_full = jaw_cheek_shallow_full_value;
    settings.cheekbone_height = jaw_cheekbone_height_value;
    settings.cheek_width = jaw_cheek_width_value;
    settings.brow_depth = jaw_brow_depth_value;
    settings.brow_height = jaw_brow_height_value;
    settings.chin_height = jaw_chin_height_value;
    settings.chin_depth = jaw_chin_depth_value;
    settings.chin_width = jaw_chin_width_value;
    settings.jaw_width = jaw_jaw_width_value;
    return settings;
  }

  struct NeckSliderSpec {
    std::string label;
    float minimum = 0;
    float maximum = 0;
    float step = 1;
    bool integer = true;
    int kind = 0;
  };

  [[nodiscard]] std::vector<NeckSliderSpec> neck_slider_specs() const {
    return {
        {"Ear Height", -1.0F, 1.0F, 0.05F, false, 0},
        {"Ear Size", -1.0F, 1.0F, 0.05F, false, 1},
        {"Neck Thickness", -1.0F, 1.0F, 0.05F, false, 2},
    };
  }

  [[nodiscard]] float neck_slider_value(int kind) const {
    switch (kind) {
      case 0: return neck_ear_height_value;
      case 1: return neck_ear_size_value;
      default: return neck_thickness_value;
    }
  }

  void set_neck_slider_value(int kind, float value) {
    switch (kind) {
      case 0: neck_ear_height_value = value; break;
      case 1: neck_ear_size_value = value; break;
      default: neck_thickness_value = value; break;
    }
  }

  void reset_neck_overrides() {
    neck_ear_height_value = -2.0F;
    neck_ear_size_value = -2.0F;
    neck_thickness_value = -2.0F;
  }

  [[nodiscard]] ChargenNeckSettings neck_settings_array() const {
    ChargenNeckSettings settings;
    settings.ear_height = neck_ear_height_value;
    settings.ear_size = neck_ear_size_value;
    settings.neck_thickness = neck_thickness_value;
    return settings;
  }

  [[nodiscard]] float skin_slider_value(int kind) const {
    switch (kind) {
      case 0:
        return static_cast<float>(skin_complexion_index);
      case 1:
        return static_cast<float>(skin_tone_index);
      case 2:
        return static_cast<float>(blush_color_index);
      case 3:
        return blush_intensity_value;
      case 4:
        return static_cast<float>(eye_shadow_color_index);
      case 5:
        return eye_shadow_intensity_value;
      case 6:
        return static_cast<float>(lip_color_index);
      case 7:
        return lip_intensity_value;
      case 8:
        return static_cast<float>(tattoo_index);
      case 9:
        return static_cast<float>(tattoo_color_index);
      default:
        return tattoo_intensity_value;
    }
  }

  void set_skin_slider_value(int kind, float value) {
    switch (kind) {
      case 0:
        skin_complexion_index = static_cast<int>(std::lround(value));
        break;
      case 1:
        skin_tone_index = static_cast<int>(std::lround(value));
        break;
      case 2:
        blush_color_index = static_cast<int>(std::lround(value));
        break;
      case 3:
        blush_intensity_value = value;
        break;
      case 4:
        eye_shadow_color_index = static_cast<int>(std::lround(value));
        break;
      case 5:
        eye_shadow_intensity_value = value;
        break;
      case 6:
        lip_color_index = static_cast<int>(std::lround(value));
        break;
      case 7:
        lip_intensity_value = value;
        break;
      case 8:
        tattoo_index = static_cast<int>(std::lround(value));
        break;
      case 9:
        tattoo_color_index = static_cast<int>(std::lround(value));
        break;
      default:
        tattoo_intensity_value = value;
        break;
    }
  }

  void reset_skin_overrides() {
    skin_complexion_index = -2;
    skin_tone_index = -2;
    blush_color_index = -2;
    blush_intensity_value = -1.0F;
    eye_shadow_color_index = -2;
    eye_shadow_intensity_value = -1.0F;
    lip_color_index = -2;
    lip_intensity_value = -1.0F;
    tattoo_index = -2;
    tattoo_color_index = -2;
    tattoo_intensity_value = -1.0F;
  }

  [[nodiscard]] ChargenSkinSettings skin_settings_array() const {
    ChargenSkinSettings settings;
    settings.complexion = skin_complexion_index;
    settings.tone = skin_tone_index;
    settings.blush_color = blush_color_index;
    settings.blush_intensity = blush_intensity_value;
    settings.eye_shadow_color = eye_shadow_color_index;
    settings.eye_shadow_intensity = eye_shadow_intensity_value;
    settings.lip_color = lip_color_index;
    settings.lip_intensity = lip_intensity_value;
    settings.tattoo = tattoo_index;
    settings.tattoo_color = tattoo_color_index;
    settings.tattoo_intensity = tattoo_intensity_value;
    return settings;
  }

  [[nodiscard]] bool hair_group_has_beards() const {
    if (gender_id() != 1) {
      return false;
    }
    const auto* set = data.beard_presets_for(race_id(), gender_id());
    return set != nullptr && !set->presets.empty();
  }

  [[nodiscard]] std::vector<HairSliderSpec> hair_slider_specs() const {
    std::vector<HairSliderSpec> out;
    if (const auto* set = data.hair_presets_for(race_id(), gender_id());
        set != nullptr && !set->presets.empty()) {
      out.push_back({"Hair", 0.0F, static_cast<float>(set->presets.size() - 1), 1.0F, true, 0});
    }
    if (const auto* beards = data.beard_presets_for(race_id(), gender_id());
        gender_id() == 1 && beards != nullptr && !beards->presets.empty()) {
      out.push_back(
          {"Beard", 0.0F, static_cast<float>(beards->presets.size() - 1), 1.0F, true, 1});
    }
    if (!data.hair_colors.empty()) {
      out.push_back({hair_group_has_beards() ? "Hair / Beard Color" : "Hair Color", 0.0F,
                     static_cast<float>(data.hair_colors.size() - 1), 1.0F, true, 2});
    }
    out.push_back({"Eyebrows", -1.0F, 3.0F, 1.0F, true, 3});
    if (gender_id() == 1 && race_id() != 2) {
      out.push_back({"Stubble", 0.0F, 15.0F, 1.0F, true, 4});
    }
    if (!data.brow_stubble_colors.empty()) {
      out.push_back({"Eyebrow Color", 0.0F,
                     static_cast<float>(data.brow_stubble_colors.size() - 1), 1.0F, true, 5});
    }
    return out;
  }

  [[nodiscard]] int hair_slider_value(int kind) const {
    switch (kind) {
      case 0:
        return hair_index;
      case 1:
        return beard_index;
      case 2:
        return hair_color_index;
      case 3:
        return eyebrows_index;
      case 4:
        return stubble_index;
      default:
        return eyebrow_color_index;
    }
  }

  void set_hair_slider_value(int kind, int value) {
    switch (kind) {
      case 0:
        hair_index = value;
        break;
      case 1:
        beard_index = value;
        break;
      case 2:
        hair_color_index = value;
        break;
      case 3:
        eyebrows_index = value;
        break;
      case 4:
        stubble_index = value;
        break;
      default:
        eyebrow_color_index = value;
        break;
    }
  }

  void reset_hair_overrides() {
    hair_index = -2;
    beard_index = -2;
    hair_color_index = -2;
    eyebrows_index = -2;
    stubble_index = -2;
    eyebrow_color_index = -2;
  }

  [[nodiscard]] std::array<int, 6> hair_sliders_array() const {
    return {hair_index, beard_index, hair_color_index,
            eyebrows_index, stubble_index, eyebrow_color_index};
  }

  void cycle_preset(int delta) {
    const auto* set = appearance_presets();
    if (set == nullptr || set->presets.empty()) {
      return;
    }
    const int count = static_cast<int>(set->presets.size());
    appearance_preset_index =
        ((appearance_preset_index + delta) % count + count) % count;
    reset_hair_overrides();
    reset_skin_overrides();
    reset_eyes_overrides();
    reset_nose_overrides();
    reset_mouth_overrides();
    reset_jaw_overrides();
    reset_neck_overrides();
    bump();
  }

  [[nodiscard]] std::vector<const content::ChargenSoundSet*> appearance_sound_sets() const {
    if (!ready()) {
      return {};
    }
    const auto* g = gender();
    return data.sound_sets_for(race_id(), g != nullptr ? g->id : 1);
  }

  [[nodiscard]] std::string current_sound_set() const {
    const auto sets = appearance_sound_sets();
    if (sets.empty()) {
      return {};
    }
    const int index = std::clamp(appearance_voice_index, 0,
                                 static_cast<int>(sets.size()) - 1);
    return sets[static_cast<std::size_t>(index)]->sound_set;
  }

  [[nodiscard]] std::string current_voice_name() const {
    const auto sets = appearance_sound_sets();
    if (sets.empty()) {
      return {};
    }
    const int index = std::clamp(appearance_voice_index, 0,
                                 static_cast<int>(sets.size()) - 1);
    const auto* row = sets[static_cast<std::size_t>(index)];
    return row->name.empty() ? row->label : row->name;
  }

  void cycle_voice(int delta) {
    const auto sets = appearance_sound_sets();
    if (sets.empty()) {
      return;
    }
    const int count = static_cast<int>(sets.size());
    appearance_voice_index = ((appearance_voice_index + delta) % count + count) % count;
    bump();
  }

  [[nodiscard]] bool has_ability(int id, bool spell_mage = false) const {
    (void)spell_mage;
    if (id <= 0) {
      return false;
    }
    const auto* className = class_info();
    const auto* raceInfo = race();
    if (id == 4001 || id == 4002) {
      return true;
    }
    if (raceInfo != nullptr && (id == raceInfo->ability1 || id == raceInfo->ability2)) {
      return true;
    }
    if (className != nullptr &&
        (id == className->starting_ability1 || id == className->starting_ability2)) {
      return true;
    }
    return std::find(purchased.begin(), purchased.end(), id) != purchased.end();
  }

  int points_spent_by_type(int type) const {
    int count = 0;
    for (int id : purchased) {
      const auto* a = data.ability(id);
      if (a != nullptr && a->ability_type == type) {
        ++count;
      }
    }
    return count;
  }

  int skill_points_total() const { return 1; }
  int talent_points_total() const { return 2; }
  int skill_points_remaining() const {
    return std::max(0, skill_points_total() - points_spent_by_type(3));
  }
  int talent_points_remaining() const {
    const int type = talent_type();
    return std::max(0, talent_points_total() - points_spent_by_type(type));
  }
  int points_remaining_for(int ability_type) const {
    return ability_type == 3 ? skill_points_remaining() : talent_points_remaining();
  }

  int combat_training_rank() const {
    int rank = 0;
    for (int id : {100100, 100101, 100102, 100103}) {
      if (has_ability(id)) {
        ++rank;
      }
    }
    return std::min(rank, 4);
  }

  int attr_base(int attribute_id) const {
    int base = 10;
    const auto* r = race();
    const auto* c = class_info();
    if (r != nullptr) {
      base += static_cast<int>(std::llround(r->adjust.strength * (attribute_id == 1)));
      base += static_cast<int>(std::llround(r->adjust.dexterity * (attribute_id == 2)));
      base += static_cast<int>(std::llround(r->adjust.willpower * (attribute_id == 3)));
      base += static_cast<int>(std::llround(r->adjust.magic * (attribute_id == 4)));
      base += static_cast<int>(std::llround(r->adjust.cunning * (attribute_id == 5)));
      base += static_cast<int>(std::llround(r->adjust.constitution * (attribute_id == 6)));
    }
    if (c != nullptr) {
      base += static_cast<int>(std::llround(c->adjust.strength * (attribute_id == 1)));
      base += static_cast<int>(std::llround(c->adjust.dexterity * (attribute_id == 2)));
      base += static_cast<int>(std::llround(c->adjust.willpower * (attribute_id == 3)));
      base += static_cast<int>(std::llround(c->adjust.magic * (attribute_id == 4)));
      base += static_cast<int>(std::llround(c->adjust.cunning * (attribute_id == 5)));
      base += static_cast<int>(std::llround(c->adjust.constitution * (attribute_id == 6)));
    }
    return base;
  }

  int attr_spent(int id) const {
    return id >= 1 && id <= 6 ? spent[static_cast<std::size_t>(id)] : 0;
  }
  int attr_total(int id) const { return attr_base(id) + attr_spent(id); }
  int attr_remaining() const {
    int total = 0;
    for (int id = 1; id <= 6; ++id) {
      total += spent[static_cast<std::size_t>(id)];
    }
    return std::max(0, 5 - total);
  }

  void refresh_name_default() {
    if (!ready()) {
      first_name.clear();
      surname.clear();
      return;
    }
    const auto* names = data.default_names_for(race_id(), background_id);
    if (names == nullptr) {
      const auto* r = race();
      first_name = r != nullptr ? r->name : "";
      surname.clear();
      return;
    }
    const auto* g = gender();
    first_name = (g != nullptr && g->id == 2) ? names->given_female : names->given_male;
    surname = names->surname;
  }

  void refresh_ability_views() {
    ability_views = {};
    for (auto& counts : ability_chain_counts) {
      counts.clear();
    }
    if (!ready()) {
      return;
    }
    for (int kind = 0; kind < 2; ++kind) {
      const int wanted_type = kind == 0 ? 3 : talent_type();
      const int points_left = kind == 0 ? skill_points_remaining() : talent_points_remaining();
      // Build the ability prerequisite graph from the GDA row order. Only rows
      // with GUI type and use type already survive in data.abilities.
      const auto& abilities = data.abilities;
      std::map<int, std::size_t> index_by_id;
      for (std::size_t i = 0; i < abilities.size(); ++i) {
        if (abilities[i].ability_type == wanted_type) {
          index_by_id[abilities[i].id] = i;
        }
      }
      std::vector<std::vector<int>> children(abilities.size());
      std::vector<std::size_t> roots;
      for (std::size_t i = 0; i < abilities.size(); ++i) {
        if (abilities[i].ability_type != wanted_type) {
          continue;
        }
        const int parent_id = abilities[i].prereq_ability;
        if (parent_id == 0) {
          roots.push_back(i);
        } else if (const auto it = index_by_id.find(parent_id); it != index_by_id.end()) {
          children[it->second].push_back(static_cast<int>(i));
        }
      }
      auto gui_ok = [&](const content::ChargenAbility& ability, bool& hide) -> bool {
        const auto* gui = data.gui_type(ability.gui_type);
        if (gui == nullptr) {
          return false;
        }
        if (gui->required_ability != 0 && !has_ability(gui->required_ability)) {
          return false;
        }
        if (gui->orphanage && !has_ability(ability.id)) {
          return false;
        }
        hide = (gui->id == 12);
        return true;
      };
      auto attribute_ok = [&](const content::ChargenAbility& ability) -> bool {
        if (ability.prereq_level > 1) {
          return false;
        }
        if (ability.prereq_attribute != 0 && ability.prereq_attribute_value > 0) {
          if (attr_total(ability.prereq_attribute) < ability.prereq_attribute_value) {
            return false;
          }
        }
        const auto* gui = data.gui_type(ability.gui_type);
        if (gui != nullptr && gui->id == 16 && ability.ability_type == 1) {
          // passive racial abilities are granted, not purchased
        }
        return true;
      };
      std::map<int, int> group_by_gui;  // gui id -> vector index
      std::vector<ChargenAbilityGroupView> groups;
      std::function<void(std::size_t)> walk = [&](std::size_t node) {
        const auto& ability = abilities[node];
        const auto* gui = data.gui_type(ability.gui_type);
        bool hide = false;
        const bool gui_available = gui_ok(ability, hide);
        if (gui_available && !hide && ability.show_in_chargen) {
          auto group_it = group_by_gui.find(ability.gui_type);
          if (group_it == group_by_gui.end()) {
            ChargenAbilityGroupView group;
            group.gui_type = ability.gui_type;
            group.heading = gui->name;
            group_by_gui[ability.gui_type] = static_cast<int>(groups.size());
            groups.push_back(std::move(group));
            group_it = group_by_gui.find(ability.gui_type);
          }
          auto& group = groups[static_cast<std::size_t>(group_it->second)];
          const bool have = has_ability(ability.id);
          const bool prereq_ok =
              ability.prereq_ability == 0 || has_ability(ability.prereq_ability);
          const bool available =
              !have && prereq_ok && attribute_ok(ability) && points_left > 0;
          ChargenAbilityCell cell;
          cell.ability_id = ability.id;
          cell.group_index = group_it->second;
          cell.have = have;
          cell.available = available;
          cell.locked = !have && !available;
          // Chain row / column placement; contiguous prerequisites on the same
          // row are a 4-icon chain (AbilityChainContainer rule).
          if (group.cells.empty()) {
            cell.chain_row = 0;
            cell.column = 0;
            cell.rank = 1;
          } else {
            const auto& previous = group.cells.back();
            const auto* prev_ability = data.ability(previous.ability_id);
            const bool continues =
                prev_ability != nullptr && previous.column < 3 &&
                ability.prereq_ability == previous.ability_id;
            if (continues) {
              cell.chain_row = previous.chain_row;
              cell.column = previous.column + 1;
              cell.rank = previous.rank + 1;
            } else {
              cell.chain_row = previous.chain_row + 1;
              cell.column = 0;
              cell.rank = 1;
            }
          }
          group.cells.push_back(cell);
        }
        for (int child : children[node]) {
          walk(static_cast<std::size_t>(child));
        }
      };
      for (std::size_t root : roots) {
        walk(root);
      }
      // The engine buckets by GDA label and places class GUI types (with a
      // required ability) first; keep first-encounter order which already has
      // the class root first in the shipped table order.
      ability_views[static_cast<std::size_t>(kind)] = {};
      std::vector<ChargenAbilityGroupView> by_label;
      std::map<std::string, std::size_t> label_index;
      for (auto& group : groups) {
        const auto* gui = data.gui_type(group.gui_type);
        const std::string label = gui != nullptr ? gui->label : group.heading;
        auto it = label_index.find(label);
        if (it == label_index.end()) {
          label_index[label] = by_label.size();
          by_label.push_back(std::move(group));
        } else {
          auto& target = by_label[it->second];
          for (auto& cell : group.cells) {
            cell.group_index = static_cast<int>(it->second);
            target.cells.push_back(cell);
          }
        }
      }
      // Stably partition: class GUI types (required ability != 0) first.
      std::vector<ChargenAbilityGroupView> ordered;
      for (const auto& group : by_label) {
        const auto* gui = data.gui_type(group.gui_type);
        if (gui != nullptr && gui->required_ability != 0) {
          ordered.push_back(group);
        }
      }
      for (const auto& group : by_label) {
        const auto* gui = data.gui_type(group.gui_type);
        if (gui == nullptr || gui->required_ability == 0) {
          ordered.push_back(group);
        }
      }
      // Re-number group indices after ordering.
      std::vector<int> chain_counts;
      for (std::size_t gi = 0; gi < ordered.size(); ++gi) {
        for (auto& cell : ordered[gi].cells) {
          cell.group_index = static_cast<int>(gi);
        }
        const auto& cells = ordered[gi].cells;
        const int chains = cells.empty() ? 0 : (cells.back().chain_row + 1);
        chain_counts.push_back(chains);
      }
      ability_chain_counts[static_cast<std::size_t>(kind)] = chain_counts;
      // Pack into the fixed 2-group view: index 0 holds skills (multiple
      // groups are stored in extra_groups[0]); index 1 holds talents/spells.
      // The public array can hold only two entries, so keep full vectors here.
      all_ability_groups[static_cast<std::size_t>(kind)] = std::move(ordered);
      ability_views[static_cast<std::size_t>(kind)] =
          all_ability_groups[static_cast<std::size_t>(kind)].empty()
              ? ChargenAbilityGroupView{}
              : all_ability_groups[static_cast<std::size_t>(kind)].front();
    }
  }

  std::vector<ChargenAbilityGroupView> all_ability_groups[2];

  void select_first_valid_background() {
    const auto list = backgrounds_for(false);
    if (list.empty()) {
      background_id = 0;
      return;
    }
    const int r = race_id();
    (void)r;
    background_id = list.front()->id;
  }

  void ensure_valid_background() {
    if (background_id == 0) {
      return;
    }
    if (class_id() == 0) {
      background_id = 0;
      return;
    }
    const auto list = backgrounds_for(false);
    for (const auto* bg : list) {
      if (bg->id == background_id) {
        return;
      }
    }
    background_id = 0;
    select_first_valid_background();
  }

  void choose_race_index(int index) {
    if (index < 0 || index >= static_cast<int>(data.races.size())) {
      return;
    }
    race_index = index;
    appearance_preset_index = 0;
    appearance_voice_index = 0;
    reset_hair_overrides();
    reset_skin_overrides();
    reset_eyes_overrides();
    reset_nose_overrides();
    reset_mouth_overrides();
    reset_jaw_overrides();
    reset_neck_overrides();
    if (class_index < 0) {
      background_id = 0;
    } else if (!class_available_for_race(class_id(), race_id())) {
      class_index = -1;
      background_id = 0;
    } else {
      ensure_valid_background();
    }
    if (!name_edited) {
      refresh_name_default();
    }
    refresh_ability_views();
    bump();
  }

  void choose_class_index(int index) {
    if (index < 0 || index >= static_cast<int>(data.classes.size())) {
      return;
    }
    if (!class_available_for_race(data.classes[static_cast<std::size_t>(index)].id, race_id())) {
      return;
    }
    class_index = index;
    if (background_id == 0 || !background()->valid_for(race_id(), class_id())) {
      select_first_valid_background();
    }
    if (!name_edited) {
      refresh_name_default();
    }
    selected_ability_id = 0;
    ability_user_selected = false;
    ability_scroll = 0;
    refresh_ability_views();
    bump();
    // make sure the first ability of the current scene is a valid default
    ensure_default_ability_selection();
  }

  void choose_background_by_id(int id) {
    if (id <= 0) {
      return;
    }
    for (const auto& bg : data.backgrounds) {
      if (bg.id == id && bg.valid_for(race_id(), class_id())) {
        background_id = id;
        reset_skin_overrides();
        reset_eyes_overrides();
    reset_nose_overrides();
    reset_mouth_overrides();
    reset_jaw_overrides();
    reset_neck_overrides();
        if (!name_edited) {
          refresh_name_default();
        }
        refresh_ability_views();
        bump();
        return;
      }
    }
  }

  void choose_gender_index(int index) {
    if (index < 0 || index >= static_cast<int>(data.genders.size())) {
      return;
    }
    gender_index = index;
    appearance_preset_index = 0;
    appearance_voice_index = 0;
    reset_hair_overrides();
    reset_skin_overrides();
    reset_eyes_overrides();
    reset_nose_overrides();
    reset_mouth_overrides();
    reset_jaw_overrides();
    reset_neck_overrides();
    if (!name_edited) {
      refresh_name_default();
    }
    bump();
  }

  void ensure_default_ability_selection() {
    const int kind = screen == ChargenScreen::Skills ? 0 : 1;
    if (screen != ChargenScreen::Skills && screen != ChargenScreen::SpellsTalents) {
      return;
    }
    const auto& groups = all_ability_groups[static_cast<std::size_t>(kind)];
    if (selected_ability_id != 0 && data.ability(selected_ability_id) != nullptr) {
      // still present in views?
      for (const auto& group : groups) {
        for (const auto& cell : group.cells) {
          if (cell.ability_id == selected_ability_id) {
            return;
          }
        }
      }
    }
    selected_ability_id = 0;
    ability_user_selected = false;
    for (const auto& group : groups) {
      if (!group.cells.empty()) {
        selected_ability_id = group.cells.front().ability_id;
        return;
      }
    }
  }

  void bump() { ++revision; }

  [[nodiscard]] int background_count() const { return static_cast<int>(data.backgrounds.size()); }
  [[nodiscard]] int class_count() const { return static_cast<int>(data.classes.size()); }
  [[nodiscard]] int race_count() const { return static_cast<int>(data.races.size()); }
  [[nodiscard]] int gender_count() const { return static_cast<int>(data.genders.size()); }

  [[nodiscard]] bool class_button_visible(int index) const {
    if (index < 0 || index >= static_cast<int>(data.classes.size())) {
      return false;
    }
    return class_available_for_race(data.classes[static_cast<std::size_t>(index)].id, race_id());
  }

  [[nodiscard]] bool background_button_visible(int index) const {
    return index >= 0 && index < static_cast<int>(data.backgrounds.size());
  }
  [[nodiscard]] bool background_button_enabled(int index) const {
    if (index < 0 || index >= static_cast<int>(data.backgrounds.size()) || class_id() == 0) {
      return false;
    }
    return data.backgrounds[static_cast<std::size_t>(index)].valid_for(race_id(), class_id());
  }

  [[nodiscard]] std::string default_name_string() const {
    if (surname.empty()) {
      return first_name;
    }
    if (first_name.empty()) {
      return surname;
    }
    return first_name + " " + surname;
  }

  [[nodiscard]] bool next_enabled() const {
    if (!ready()) {
      return false;
    }
    if (difficulty_open) {
      return false;
    }
    switch (screen) {
      case ChargenScreen::RaceGender:
        return gender() != nullptr && race() != nullptr && class_info() != nullptr &&
               background() != nullptr && background()->valid_for(race_id(), class_id());
      case ChargenScreen::Appearance:
        return !first_name.empty();
      case ChargenScreen::Attributes:
        return attr_remaining() == 0;
      case ChargenScreen::Skills:
        return skill_points_remaining() == 0;
      case ChargenScreen::SpellsTalents:
        return talent_points_remaining() == 0;
    }
    return false;
  }

  void go_next() {
    if (!next_enabled()) {
      return;
    }
    if (screen == ChargenScreen::SpellsTalents) {
      quick_exit = false;
      difficulty_open = true;
      difficulty_picker_open = false;
      bump();
      return;
    }
    screen = static_cast<ChargenScreen>(static_cast<int>(screen) + 1);
    ability_scroll = 0;
    ability_user_selected = false;
    selected_ability_id = 0;
    hover = {};
    refresh_ability_views();
    ensure_default_ability_selection();
    bump();
  }

  void go_previous() {
    if (screen == ChargenScreen::RaceGender) {
      if (difficulty_open) {
        difficulty_open = false;
        difficulty_picker_open = false;
      } else {
        back_pending = true;
      }
      bump();
      return;
    }
    screen = static_cast<ChargenScreen>(static_cast<int>(screen) - 1);
    if (screen == ChargenScreen::RaceGender) {
      race_gender_scroll_ = 0;
    }
    ability_scroll = 0;
    ability_user_selected = false;
    selected_ability_id = 0;
    hover = {};
    refresh_ability_views();
    ensure_default_ability_selection();
    bump();
  }

  void auto_spend_for_quick_play() {
    // Fill any remaining attribute points on the class's primary attribute so
    // Quick Play produces a legal character.
    int primary = 1;
    if (const auto* c = class_info(); c != nullptr) {
      if (c->id == 2) {
        primary = 4;
      } else if (c->id == 3) {
        primary = 2;
      }
    }
    while (attr_remaining() > 0) {
      spent[static_cast<std::size_t>(primary)] += 1;
    }
    refresh_ability_views();
    auto buy_first = [&](int kind) {
      const auto& groups = all_ability_groups[static_cast<std::size_t>(kind)];
      for (const auto& group : groups) {
        for (const auto& cell : group.cells) {
          if (cell.available && cell.locked == false &&
              points_remaining_for(
                  kind == 0 ? 3 : talent_type()) > 0) {
            purchased.push_back(cell.ability_id);
            refresh_ability_views();
            return true;
          }
        }
      }
      return false;
    };
    while (skill_points_remaining() > 0 && buy_first(0)) {
    }
    while (talent_points_remaining() > 0 && buy_first(1)) {
    }
  }

  void accept_difficulty() {
    difficulty_open = false;
    difficulty_picker_open = false;
    if (quick_exit) {
      auto_spend_for_quick_play();
    }
    start_pending = true;
    bump();
  }

  // --- layout -----------------------------------------------------------
  struct AbilityGeom {
    int kind = 0;
    int group = 0;
    int ability_id = 0;
    int chain_row = 0;
    int column = 0;
    int rank = 1;
    bool have = false;
    bool available = false;
    bool locked = false;
    Rect rect;
    Rect chain_rect;
  };
  struct GroupGeom {
    int kind = 0;
    int group = 0;
    int gui_type = 0;
    std::string heading;
    double y = 0.0;
    double label_height = 37.0;
    bool show_label = false;
    std::vector<int> cell_indices;
  };
  struct AbilityLayout {
    std::vector<AbilityGeom> cells;
    std::vector<GroupGeom> groups;
    double total_height = 0.0;
    double scroll_max = 0.0;
  };

  static constexpr double kViewX = 419.0;
  static constexpr double kViewY = 162.0;
  static constexpr double kViewW = 261.0;
  static constexpr double kViewH = 466.0;

  AbilityLayout build_ability_layout(ChargenScreen for_screen) const {
    AbilityLayout result;
    const int kind = for_screen == ChargenScreen::Skills ? 0 : 1;
    const auto& groups = all_ability_groups[static_cast<std::size_t>(kind)];
    const bool show_labels = for_screen == ChargenScreen::SpellsTalents;
    double y = 0.0;
    for (std::size_t gi = 0; gi < groups.size(); ++gi) {
      const auto& group = groups[gi];
      GroupGeom g;
      g.kind = kind;
      g.group = static_cast<int>(gi);
      g.gui_type = group.gui_type;
      g.heading = group.heading;
      g.y = y;
      g.label_height = 37.0;
      g.show_label = show_labels;
      int chains = 0;
      for (const auto& cell : group.cells) {
        chains = std::max(chains, cell.chain_row + 1);
      }
      const std::size_t cell_base = result.cells.size();
      for (const auto& cell : group.cells) {
        AbilityGeom geom;
        geom.kind = kind;
        geom.group = static_cast<int>(gi);
        geom.ability_id = cell.ability_id;
        geom.chain_row = cell.chain_row;
        geom.column = cell.column;
        geom.rank = cell.rank;
        geom.have = cell.have;
        geom.available = cell.available;
        geom.locked = cell.locked;
        geom.chain_rect = {kViewX, kViewY + y + g.label_height + cell.chain_row * kChainStep - ability_scroll,
                           254.0, 64.0};
        geom.rect = {kViewX + 11.0 + cell.column * 66.0,
                     kViewY + y + g.label_height + cell.chain_row * kChainStep + 8.0 - ability_scroll,
                     42.0, 42.0};
        result.cells.push_back(geom);
        g.cell_indices.push_back(static_cast<int>(result.cells.size() - 1));
      }
      (void)cell_base;
      y += g.label_height + chains * kChainStep + 10.0;
      result.groups.push_back(std::move(g));
    }
    result.total_height = y;
    result.scroll_max = std::max(0.0, y - kViewH);
    return result;
  }

  [[nodiscard]] const AbilityGeom* ability_at(const AbilityLayout& layout, double sx,
                                              double sy) const {
    if (sx < kViewX || sx >= kViewX + kViewW || sy < kViewY || sy >= kViewY + kViewH) {
      return nullptr;
    }
    for (const auto& cell : layout.cells) {
      Rect hit{cell.rect.x - 2.0, cell.rect.y - 2.0, cell.rect.w + 4.0, cell.rect.h + 4.0};
      if (hit.contains(sx, sy)) {
        return &cell;
      }
    }
    return nullptr;
  }

  struct ButtonGeom {
    Rect previous{490.0, 716.0, 240.0, 40.0};
    Rect next{731.0, 716.0, 250.0, 40.0};
    Rect quick{540.0, 682.0, 390.0, 36.0};
    Rect clear{416.0, 629.0, 111.0, 42.0};
    Rect name_field{568.0, 634.0, 290.0, 36.0};
    Rect appearance_selector{580.0, 86.0, 300.0, 34.0};
  };

  [[nodiscard]] ChargenHit hit_test(double sx, double sy) const {
    ChargenHit hit;
    if (!ready()) {
      return hit;
    }
    if (difficulty_open) {
      // Dialog elements (centered panel 500x192 at 262,288).
      const Rect picker{330.0, 350.0, 364.0, 30.0};
      const Rect ok{282.0, 424.0, 230.0, 38.0};
      const Rect cancel{512.0, 424.0, 230.0, 38.0};
      if (difficulty_picker_open) {
        for (int i = 0; i < static_cast<int>(data.difficulties.size()); ++i) {
          const Rect row{330.0, 380.0 + i * 26.0, 364.0, 26.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::DifficultyEntry;
            hit.index = i;
            return hit;
          }
        }
      }
      if (picker.contains(sx, sy)) {
        hit.type = ChargenHitType::DifficultyPicker;
        return hit;
      }
      if (ok.contains(sx, sy)) {
        hit.type = ChargenHitType::DifficultyOk;
        return hit;
      }
      if (cancel.contains(sx, sy)) {
        hit.type = ChargenHitType::DifficultyCancel;
        return hit;
      }
      return hit;
    }
    const ButtonGeom buttons;
    if (screen == ChargenScreen::RaceGender || screen == ChargenScreen::Appearance ||
        screen == ChargenScreen::Attributes || screen == ChargenScreen::Skills ||
        screen == ChargenScreen::SpellsTalents) {
      if (buttons.previous.contains(sx, sy)) {
        if (screen == ChargenScreen::RaceGender) {
          // first scene Previous returns to the shell menu
          if (hover.type == ChargenHitType::Previous) {
            hit.type = ChargenHitType::Previous;
            return hit;
          }
        } else {
          hit.type = ChargenHitType::Previous;
          return hit;
        }
      }
      if (buttons.next.contains(sx, sy)) {
        hit.type = screen == ChargenScreen::SpellsTalents ? ChargenHitType::Play
                                                          : ChargenHitType::Next;
        return hit;
      }
    }
    if (screen == ChargenScreen::Appearance && buttons.quick.contains(sx, sy)) {
      hit.type = ChargenHitType::QuickPlay;
      return hit;
    }
    if (screen == ChargenScreen::Appearance && buttons.name_field.contains(sx, sy)) {
      hit.type = ChargenHitType::NameField;
      return hit;
    }

    if (screen == ChargenScreen::RaceGender) {
      // rows: 0 gender, 1 race, 2 class, 3 background
      static constexpr double kRowIconY[4] = {113.0, 216.0, 319.0, 422.0};
      static constexpr double kIconX0 = 525.0;
      static constexpr double kIconStep = 79.0;
      for (int row = 0; row < 4; ++row) {
        int count = 0;
        if (row == 0) {
          count = gender_count();
        } else if (row == 1) {
          count = race_count();
        } else if (row == 2) {
          count = class_count();
        } else {
          count = background_count();
        }
        for (int i = 0; i < count; ++i) {
          if (row == 2 && !class_button_visible(i)) {
            continue;
          }
          if (row == 3 && !background_button_enabled(i)) {
            continue;
          }
          const Rect r{kIconX0 + i * kIconStep - 3.0, kRowIconY[row] - 3.0, 62.0, 62.0};
          if (r.contains(sx, sy)) {
            switch (row) {
              case 0:
                hit.type = ChargenHitType::Gender;
                break;
              case 1:
                hit.type = ChargenHitType::Race;
                break;
              case 2:
                hit.type = ChargenHitType::Class;
                break;
              default:
                hit.type = ChargenHitType::Background;
                break;
            }
            hit.index = i;
            return hit;
          }
        }
      }
      return hit;
    }

    if (screen == ChargenScreen::Appearance) {
      for (int i = 0; i < 10; ++i) {
        const Rect r{367.0, 86.0 + i * 34.0, 208.0, 32.0};
        if (r.contains(sx, sy)) {
          hit.type = ChargenHitType::AppearanceGroup;
          hit.index = i;
          return hit;
        }
      }
      if (appearance_group == 0) {
        const Rect prev{580.0, 86.0, 40.0, 34.0};
        const Rect next{840.0, 86.0, 40.0, 34.0};
        if (prev.contains(sx, sy)) {
          hit.type = ChargenHitType::AppearancePrev;
          return hit;
        }
        if (next.contains(sx, sy)) {
          hit.type = ChargenHitType::AppearanceNext;
          return hit;
        }
      } else if (appearance_group == 9) {
        const auto sets = appearance_sound_sets();
        for (std::size_t i = 0; i < sets.size(); ++i) {
          const Rect row{580.0, 86.0 + static_cast<double>(i) * 30.0, 300.0, 28.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceVoice;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
        if (!sets.empty()) {
          const Rect test{580.0, 286.0, 190.0, 34.0};
          if (test.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceTestVoice;
            return hit;
          }
        }
      } else if (appearance_group == 1) {
        const auto specs = skin_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 2) {
        const auto specs = hair_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 3) {
        const auto specs = eye_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 4) {
        const auto specs = nose_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 5) {
        const auto specs = mouth_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 6) {
        const auto specs = jaw_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 7) {
        const auto specs = neck_slider_specs();
        for (std::size_t i = 0; i < specs.size(); ++i) {
          const Rect row{kSliderHitX, 86.0 + static_cast<double>(i) * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = static_cast<int>(i);
            return hit;
          }
        }
      } else if (appearance_group == 8) {
        for (int i = 0; i < 7; ++i) {
          const Rect row{kSliderHitX, 86.0 + i * 34.0, kSliderHitW, 30.0};
          if (row.contains(sx, sy)) {
            hit.type = ChargenHitType::AppearanceSlider;
            hit.index = i;
            return hit;
          }
        }
      }
      return hit;
    }

    if (screen == ChargenScreen::Attributes) {
      const double x0 = 605.0;
      const double y0 = 154.0;
      for (int i = 0; i < 6; ++i) {
        const double row_y = y0 + i * 36.0;
        const Rect minus{x0 + 136.0 - 14.0, row_y + 6.0, 28.0, 28.0};
        const Rect plus{x0 + 188.0 - 14.0, row_y + 6.0, 28.0, 28.0};
        if (minus.contains(sx, sy)) {
          hit.type = ChargenHitType::AttributeMinus;
          hit.index = i + 1;
          return hit;
        }
        if (plus.contains(sx, sy)) {
          hit.type = ChargenHitType::AttributePlus;
          hit.index = i + 1;
          return hit;
        }
        const Rect row{x0 - 240.0, row_y, 480.0, 34.0};
        if (row.contains(sx, sy)) {
          // hover attribute is tracked separately through pointer_move
          hit.type = ChargenHitType::None;
          return hit;
        }
      }
      return hit;
    }

    if (screen == ChargenScreen::Skills || screen == ChargenScreen::SpellsTalents) {
      if (buttons.clear.contains(sx, sy)) {
        hit.type = ChargenHitType::Clear;
        return hit;
      }
      const auto layout = build_ability_layout(screen);
      if (const auto* cell = ability_at(layout, sx, sy); cell != nullptr) {
        hit.type = ChargenHitType::Ability;
        hit.index = cell->ability_id;
        hit.sub = cell->kind;
        return hit;
      }
      return hit;
    }
    return hit;
  }

  [[nodiscard]] int attribute_at(double sx, double sy) const {
    if (screen != ChargenScreen::Attributes) {
      return -1;
    }
    const double x0 = 605.0;
    const double y0 = 154.0;
    for (int i = 0; i < 6; ++i) {
      const double row_y = y0 + i * 36.0;
      const Rect row{x0 - 240.0, row_y, 480.0, 34.0};
      if (row.contains(sx, sy)) {
        return i + 1;
      }
    }
    return -1;
  }

  [[nodiscard]] int ability_hover_id(double sx, double sy) const {
    if (screen != ChargenScreen::Skills && screen != ChargenScreen::SpellsTalents) {
      return 0;
    }
    const auto layout = build_ability_layout(screen);
    if (const auto* cell = ability_at(layout, sx, sy); cell != nullptr) {
      return cell->ability_id;
    }
    return 0;
  }

  void click_ability(int ability_id, int kind) {
    const auto* ability = data.ability(ability_id);
    if (ability == nullptr) {
      return;
    }
    const bool have = has_ability(ability_id);
    if (have) {
      // Refund a newly purchased ability when nothing purchased depends on it.
      if (std::find(purchased.begin(), purchased.end(), ability_id) != purchased.end()) {
        const bool dependent = std::any_of(purchased.begin(), purchased.end(), [&](int id) {
          const auto* other = data.ability(id);
          return other != nullptr && other->prereq_ability == ability_id;
        });
        if (!dependent) {
          purchased.erase(std::remove(purchased.begin(), purchased.end(), ability_id),
                          purchased.end());
          selected_ability_id = ability_id;
          ability_user_selected = true;
          refresh_ability_views();
          bump();
        }
      }
      return;
    }
    // Check availability from the view + points left.
    const auto& groups = all_ability_groups[static_cast<std::size_t>(kind)];
    for (const auto& group : groups) {
      for (const auto& cell : group.cells) {
        if (cell.ability_id == ability_id) {
          if (cell.available && points_remaining_for(ability->ability_type) > 0) {
            purchased.push_back(ability_id);
            selected_ability_id = ability_id;
            ability_user_selected = true;
            refresh_ability_views();
            bump();
          }
          return;
        }
      }
    }
  }

  void clear_current_scene() {
    const int type = screen == ChargenScreen::Skills ? 3 : talent_type();
    if (type == 3) {
      purchased.erase(
          std::remove_if(purchased.begin(), purchased.end(),
                         [&](int id) {
                           const auto* a = data.ability(id);
                           return a != nullptr && a->ability_type == 3;
                         }),
          purchased.end());
    } else {
      purchased.erase(
          std::remove_if(purchased.begin(), purchased.end(),
                         [&](int id) {
                           const auto* a = data.ability(id);
                           return a != nullptr && a->ability_type == type;
                         }),
          purchased.end());
    }
    ability_user_selected = false;
    refresh_ability_views();
    ensure_default_ability_selection();
    bump();
  }

  void pointer_move_impl(double sx, double sy) {
    if (!ready()) {
      return;
    }
    const ChargenHit hit = hit_test(sx, sy);
    int new_hover_attribute = -1;
    if (screen == ChargenScreen::Attributes) {
      new_hover_attribute = attribute_at(sx, sy);
    }
    bool changed = !(hit == hover);
    if (new_hover_attribute != hover_attribute) {
      changed = true;
    }
    hover = hit;
    hover_attribute = new_hover_attribute;
    if (screen == ChargenScreen::Attributes && hover_attribute >= 1) {
      selected_attribute_id = hover_attribute;
    }
    if (changed) {
      bump();
    }
  }

  void nudge_appearance_slider(int row, int direction) {
    const auto snap = [&](float raw, float minimum, float maximum, float step) {
      const float base = minimum + std::round((raw - minimum) / step) * step;
      return std::clamp(base + static_cast<float>(direction) * step, minimum, maximum);
    };
    if (appearance_group == 1) {
      const auto specs = skin_slider_specs();
      if (row < 0 || row >= static_cast<int>(specs.size())) return;
      const auto& spec = specs[static_cast<std::size_t>(row)];
      const float raw = skin_slider_value(spec.kind);
      const float value = snap(raw < spec.minimum - 0.5F ? spec.minimum : raw, spec.minimum,
                               spec.maximum, spec.step);
      set_skin_slider_value(spec.kind, spec.integer ? std::round(value) : value);
    } else if (appearance_group == 2) {
      const auto specs = hair_slider_specs();
      if (row < 0 || row >= static_cast<int>(specs.size())) return;
      const auto& spec = specs[static_cast<std::size_t>(row)];
      int raw = hair_slider_value(spec.kind);
      if (raw < static_cast<int>(spec.minimum) - 1) raw = static_cast<int>(spec.minimum);
      const int value = std::clamp(raw + direction, static_cast<int>(spec.minimum),
                                   static_cast<int>(spec.maximum));
      set_hair_slider_value(spec.kind, value);
    } else if (appearance_group == 3) {
      const auto specs = eye_slider_specs();
      if (row < 0 || row >= static_cast<int>(specs.size())) return;
      const auto& spec = specs[static_cast<std::size_t>(row)];
      const float raw = eye_slider_value(spec.kind);
      const bool preset_default = spec.integer ? static_cast<int>(std::lround(raw)) == -2
                                               : raw < -1.5F;
      const float value = snap(preset_default ? spec.minimum : raw, spec.minimum, spec.maximum,
                               spec.step);
      set_eye_slider_value(spec.kind, spec.integer ? std::round(value) : value);
    } else if (appearance_group >= 4 && appearance_group <= 7) {
      if (appearance_group == 4) {
        const auto specs = nose_slider_specs();
        if (row < 0 || row >= static_cast<int>(specs.size())) return;
        const auto& spec = specs[static_cast<std::size_t>(row)];
        const float raw = nose_slider_value(spec.kind);
        const bool preset_default = spec.integer ? static_cast<int>(std::lround(raw)) == -2
                                                 : raw < -1.5F;
        const float value = snap(preset_default ? spec.minimum : raw, spec.minimum, spec.maximum,
                                 spec.step);
        set_nose_slider_value(spec.kind, spec.integer ? std::round(value) : value);
      } else if (appearance_group == 5) {
        const auto specs = mouth_slider_specs();
        if (row < 0 || row >= static_cast<int>(specs.size())) return;
        const auto& spec = specs[static_cast<std::size_t>(row)];
        const float raw = mouth_slider_value(spec.kind);
        const float value = snap(raw < -1.5F ? spec.minimum : raw, spec.minimum, spec.maximum,
                                 spec.step);
        set_mouth_slider_value(spec.kind, spec.integer ? std::round(value) : value);
      } else if (appearance_group == 6) {
        const auto specs = jaw_slider_specs();
        if (row < 0 || row >= static_cast<int>(specs.size())) return;
        const auto& spec = specs[static_cast<std::size_t>(row)];
        const float raw = jaw_slider_value(spec.kind);
        const float value = snap(raw < -1.5F ? spec.minimum : raw, spec.minimum, spec.maximum,
                                 spec.step);
        set_jaw_slider_value(spec.kind, spec.integer ? std::round(value) : value);
      } else {
        const auto specs = neck_slider_specs();
        if (row < 0 || row >= static_cast<int>(specs.size())) return;
        const auto& spec = specs[static_cast<std::size_t>(row)];
        const float raw = neck_slider_value(spec.kind);
        const float value = snap(raw < -1.5F ? spec.minimum : raw, spec.minimum, spec.maximum,
                                 spec.step);
        set_neck_slider_value(spec.kind, spec.integer ? std::round(value) : value);
      }
    } else if (appearance_group == 8 && row >= 0 && row < 7) {
      const auto& spec = kPortraitSliders[row];
      const float raw = portrait_slider_number(portrait_settings, row);
      const float value = snap(raw, spec.minimum, spec.maximum, spec.step);
      set_portrait_slider(portrait_settings, row, value);
    }
    bump();
  }

  void click_impl(double sx, double sy) {
    if (!ready()) {
      return;
    }
    if (screen == ChargenScreen::RaceGender && !difficulty_open) {
      const Rect scroll_bar{kDescriptionScrollTrackX - 10.0, kDescriptionScrollTrackTop, 20.0,
                            kDescriptionScrollTrackHeight};
      if (scroll_bar.contains(sx, sy)) {
        const int max_scroll = description_scroll_max();
        if (max_scroll > 0) {
          int next = 0;
          if (sy <= kDescriptionScrollTrackTop + 8.0) {
            next = 0;
          } else if (sy >= kDescriptionScrollTrackTop + kDescriptionScrollTrackHeight - 8.0) {
            next = max_scroll;
          } else {
            const double t = std::clamp(
                (sy - kDescriptionScrollTrackTop) / kDescriptionScrollTrackHeight, 0.0, 1.0);
            next = std::clamp(static_cast<int>(std::lround(t * max_scroll)), 0, max_scroll);
          }
          if (next != race_gender_scroll_) {
            race_gender_scroll_ = next;
            bump();
          }
        }
        return;
      }
    }
    const ChargenHit hit = hit_test(sx, sy);
    // Background row is hover-dependent (an earlier check above used hover to
    // gate Previous); compute directly instead.
    if (difficulty_open) {
      switch (hit.type) {
        case ChargenHitType::DifficultyPicker:
          difficulty_picker_open = !difficulty_picker_open;
          bump();
          return;
        case ChargenHitType::DifficultyEntry:
          if (hit.index >= 0 &&
              hit.index < static_cast<int>(data.difficulties.size())) {
            difficulty_id = data.difficulties[static_cast<std::size_t>(hit.index)].id;
            difficulty_picker_open = false;
            bump();
          }
          return;
        case ChargenHitType::DifficultyOk:
          accept_difficulty();
          return;
        case ChargenHitType::DifficultyCancel:
          difficulty_open = false;
          difficulty_picker_open = false;
          quick_exit = false;
          bump();
          return;
        default:
          return;
      }
    }
    switch (hit.type) {
      case ChargenHitType::Gender:
        choose_gender_index(hit.index);
        set_description_for_gender();
        break;
      case ChargenHitType::Race:
        choose_race_index(hit.index);
        set_description_for_race();
        break;
      case ChargenHitType::Class:
        if (hit.index >= 0 && hit.index < static_cast<int>(data.classes.size()) &&
            class_available_for_race(data.classes[static_cast<std::size_t>(hit.index)].id,
                                     race_id())) {
          choose_class_index(hit.index);
          set_description_for_class();
        }
        break;
      case ChargenHitType::Background:
        if (class_id() != 0 && hit.index >= 0 &&
            hit.index < static_cast<int>(data.backgrounds.size())) {
          const auto& chosen = data.backgrounds[static_cast<std::size_t>(hit.index)];
          if (chosen.valid_for(race_id(), class_id())) {
            choose_background_by_id(chosen.id);
            set_description_for_background();
          }
        }
        break;
      case ChargenHitType::AppearanceGroup:
        appearance_group = std::clamp(hit.index, 0, 9);
        bump();
        break;
      case ChargenHitType::AppearancePrev:
        cycle_preset(-1);
        break;
      case ChargenHitType::AppearanceNext:
        cycle_preset(1);
        break;
      case ChargenHitType::AppearanceVoice: {
        const auto sets = appearance_sound_sets();
        if (!sets.empty()) {
          appearance_voice_index = std::clamp(
              hit.index, 0, static_cast<int>(sets.size()) - 1);
          bump();
        }
        break;
      }
      case ChargenHitType::AppearanceTestVoice:
        if (!appearance_sound_sets().empty()) {
          voice_preview_pending = true;
          bump();
        }
        break;
      case ChargenHitType::AppearanceSlider: {
        const double track_x = kSliderTrackX;
        const double track_w = kSliderTrackW;
        if (sx < track_x) {
          nudge_appearance_slider(hit.index, -1);
          break;
        }
        if (sx > track_x + track_w) {
          nudge_appearance_slider(hit.index, 1);
          break;
        }
        const double t = std::clamp((sx - track_x) / track_w, 0.0, 1.0);
        if (appearance_group == 1) {
          const auto specs = skin_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_skin_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 2) {
          const auto specs = hair_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            set_hair_slider_value(spec.kind,
                                  std::clamp(static_cast<int>(std::lround(value)),
                                             static_cast<int>(spec.minimum),
                                             static_cast<int>(spec.maximum)));
            bump();
          }
        } else if (appearance_group == 3) {
          const auto specs = eye_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_eye_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 4) {
          const auto specs = nose_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_nose_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 5) {
          const auto specs = mouth_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_mouth_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 6) {
          const auto specs = jaw_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_jaw_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 7) {
          const auto specs = neck_slider_specs();
          if (hit.index >= 0 && hit.index < static_cast<int>(specs.size())) {
            const auto& spec = specs[static_cast<std::size_t>(hit.index)];
            float value = spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum);
            value = spec.minimum +
                    std::round((value - spec.minimum) / spec.step) * spec.step;
            value = std::clamp(value, spec.minimum, spec.maximum);
            set_neck_slider_value(spec.kind, value);
            bump();
          }
        } else if (appearance_group == 8 && hit.index >= 0 && hit.index < 7) {
          const auto& spec = kPortraitSliders[hit.index];
          set_portrait_slider(portrait_settings, hit.index,
                              spec.minimum + static_cast<float>(t) * (spec.maximum - spec.minimum));
          bump();
        }
        break;
      }
      case ChargenHitType::NameField:
        name_cursor_focus = 1;
        bump();
        break;
      case ChargenHitType::AttributeMinus:
        if (attr_spent(hit.index) > 0) {
          spent[static_cast<std::size_t>(hit.index)] -= 1;
          selected_attribute_id = hit.index;
          refresh_ability_views();
          bump();
        }
        break;
      case ChargenHitType::AttributePlus:
        if (attr_remaining() > 0) {
          spent[static_cast<std::size_t>(hit.index)] += 1;
          selected_attribute_id = hit.index;
          refresh_ability_views();
          bump();
        }
        break;
      case ChargenHitType::Ability:
        click_ability(hit.index, hit.sub);
        break;
      case ChargenHitType::Clear:
        clear_current_scene();
        break;
      case ChargenHitType::Previous:
        go_previous();
        break;
      case ChargenHitType::Next:
        go_next();
        break;
      case ChargenHitType::Play:
        // Play button on the last screen opens the difficulty dialog when the
        // points are all spent.
        if (next_enabled()) {
          go_next();
        }
        break;
      case ChargenHitType::QuickPlay:
        quick_exit = true;
        difficulty_open = true;
        difficulty_picker_open = false;
        bump();
        break;
      default:
        break;
    }
  }

  // --- rendering --------------------------------------------------------
  [[nodiscard]] const FontFace& title_face(int base_px, double scale) const {
    const int px = std::max(7, static_cast<int>(std::lround(base_px * scale)));
    auto it = title_faces.find(px);
    if (it == title_faces.end()) {
      it = title_faces.emplace(px, load_face(px, art_dir, false)).first;
    }
    return *it->second;
  }
  [[nodiscard]] const FontFace& body_face(int base_px, double scale) const {
    const int px = std::max(7, static_cast<int>(std::lround(base_px * scale)));
    auto it = body_faces.find(px);
    if (it == body_faces.end()) {
      it = body_faces.emplace(px, load_face(px, art_dir, true)).first;
    }
    return *it->second;
  }

  [[nodiscard]] const Image* icon_image(const std::string& name) const {
    if (name.empty()) {
      return nullptr;
    }
    std::string safe;
    safe.reserve(name.size());
    for (char ch : name) {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (std::isalnum(c) || c == '_' || c == '-') {
        safe.push_back(static_cast<char>(std::tolower(c)));
      } else {
        safe.push_back('_');
      }
    }
    auto it = icons.find(safe);
    if (it != icons.end()) {
      return it->second.valid() ? &it->second : nullptr;
    }
    Image image;
    const auto path = art_dir / ("chargen_icon_" + safe);
    if (read_image(path, image)) {
      it = icons.emplace(safe, std::move(image)).first;
      return it->second.valid() ? &it->second : nullptr;
    }
    icons.emplace(safe, Image{});
    return nullptr;
  }

  void draw_points_bar(Draw& d, double scale, int points) const {
    (void)scale;
    const auto& strings = data.strings;
    const FontFace& face = body_face(14, d.width() > 0 ? last_scale : 1.0);
    (void)face;
    (void)strings;
    (void)points;
  }

  mutable double last_scale = 1.0;

  void draw_text_wrapped(Draw& d, const FontFace& face, std::string_view text, double x,
                         double top, double max_width, double line_height,
                         const std::uint8_t colour[4], double alpha = 1.0) const {
    const auto paragraphs = split_paragraphs(text);
    double y = top + face.ascent();
    for (const auto& paragraph : paragraphs) {
      if (paragraph.empty()) {
        y += line_height * 0.6;
        continue;
      }
      const auto lines = wrap_text(face, paragraph, static_cast<int>(max_width * d.width() /
                                                                    (last_scale * kStageW)));
      for (const auto& line : lines) {
        d.text(face, line, x, y, colour, 0, alpha);
        y += line_height;
      }
      y += line_height * 0.35;
    }
  }
  void draw_text_wrapped_px(Draw& d, const FontFace& face, std::string_view text, double x,
                            double baseline_y, double max_width, double line_height,
                            const std::uint8_t colour[4], double alpha = 1.0) const {
    const auto paragraphs = split_paragraphs(text);
    double y = baseline_y;
    for (const auto& paragraph : paragraphs) {
      if (paragraph.empty()) {
        y += line_height * 0.6;
        continue;
      }
      const auto lines = wrap_text(face, paragraph, static_cast<int>(std::lround(max_width * last_scale)));
      for (const auto& line : lines) {
        d.text(face, line, x, y, colour, 0, alpha);
        y += line_height;
      }
      y += line_height * 0.35;
    }
  }

  void draw_header(Draw& d) const {
    std::string title;
    const auto& s = data.strings;
    switch (screen) {
      case ChargenScreen::RaceGender:
        title = s.header_chargen;
        break;
      case ChargenScreen::Appearance:
        title = s.header_appearance;
        break;
      case ChargenScreen::Attributes:
        title = s.header_attributes;
        break;
      case ChargenScreen::Skills:
        title = s.header_skills;
        break;
      case ChargenScreen::SpellsTalents:
        title = talent_type() == 2 ? s.header_spells : s.header_talents;
        break;
    }
    const FontFace& face = title_face(22, last_scale);
    d.text(face, title, 935.0, 47.0, kGold, 2);
  }

  void draw_option_button(Draw& d, int row, int col, const std::string& icon,
                          bool selected, bool disabled) const {
    static constexpr double kRowIconY[4] = {113.0, 216.0, 319.0, 422.0};
    const double x = 525.0 + col * 79.0;
    const double y = kRowIconY[row];
    // Highlight/border for the selected option.
    if (selected) {
      d.stroke_rect(x - 3.0, y - 3.0, 62.0, 62.0, kGoldBright, 3.0);
      d.stroke_rect(x - 1.0, y - 1.0, 58.0, 58.0, kInk, 1.0);
    } else if (!disabled && hover.type == static_cast<ChargenHitType>(
                                         row == 0   ? ChargenHitType::Gender
                                         : row == 1 ? ChargenHitType::Race
                                         : row == 2 ? ChargenHitType::Class
                                                    : ChargenHitType::Background) &&
               hover.index == col) {
      d.stroke_rect(x - 2.0, y - 2.0, 60.0, 60.0, kGold, 2.0);
    }
    if (const Image* image = icon_image(icon); image != nullptr) {
      d.blit(*image, x, y, 56.0, 56.0, 1.0, nullptr, disabled ? 0.4 : 1.0);
    } else {
      const std::uint8_t fill[4] = {70, 62, 44, 255};
      d.fill_rect(x, y, 56.0, 56.0, fill);
    }
    if (disabled) {
      const std::uint8_t veil[4] = {10, 8, 6, 190};
      d.fill_rect(x, y, 56.0, 56.0, veil);
    }
  }

  void draw_button_label(Draw& d, const std::string& label, double cx, double baseline,
                         bool enabled) const {
    const FontFace& face = title_face(14, last_scale);
    d.text(face, label, cx, baseline, enabled ? kGoldBright : kGoldDim, 1);
  }

  void draw_nav(Draw& d) const {
    const ButtonGeom buttons;
    const auto& s = data.strings;
    const FontFace& face = title_face(14, last_scale);
    const bool prev_enabled = screen != ChargenScreen::RaceGender;
    // The shipped nav bar right-aligns Previous against the centre divider
    // and left-aligns Next on the other side (gfx ButtonText_MC placement).
    d.text(face, s.previous, 727.0, 740.0, prev_enabled ? kGoldBright : kGoldDim, 2);
    const bool next_ok = next_enabled();
    const std::string next_label =
        screen == ChargenScreen::SpellsTalents ? s.play : s.next;
    d.text(face, next_label, 740.0, 740.0, next_ok ? kGoldBright : kGoldDim, 0);
    if (screen == ChargenScreen::Appearance) {
      d.text(face, s.quick_play, 734.0, 704.0, kGoldBright, 1);
    }
  }

  void draw_race_gender(Draw& d) const {
    static constexpr const char* kHeaders[4] = {"Gender", "Race", "Class", "Background"};
    static constexpr double kRowHeaderY[4] = {80.0, 183.0, 286.0, 389.0};
    const FontFace& label_face = title_face(14, last_scale);
    for (int row = 0; row < 4; ++row) {
      d.text(label_face, kHeaders[row], 515.0, kRowHeaderY[row] + 18.0, kGold, 0);
      std::string value;
      if (row == 0 && gender() != nullptr) {
        value = gender()->name;
      } else if (row == 1 && race() != nullptr) {
        value = race()->name;
      } else if (row == 2 && class_info() != nullptr) {
        value = class_info()->display_name;
      } else if (row == 3 && background() != nullptr) {
        const int r = race_id();
        const auto* bg = background();
        if (bg != nullptr) {
          value = r >= 1 && r <= 3 ? bg->name[r] : bg->label;
        }
      }
      if (!value.empty()) {
        d.text(label_face, value, 868.0, kRowHeaderY[row] + 18.0, kInk, 1);
      }
    }
    // icon columns
    const int counts[4] = {gender_count(), race_count(), class_count(), background_count()};
    for (int row = 0; row < 4; ++row) {
      for (int i = 0; i < counts[row]; ++i) {
        std::string icon;
        bool selected = false;
        bool disabled = false;
        switch (row) {
          case 0: {
            if (i >= static_cast<int>(data.genders.size())) {
              continue;
            }
            const auto& g = data.genders[static_cast<std::size_t>(i)];
            icon = g.icon;
            selected = i == gender_index;
            break;
          }
          case 1: {
            if (i >= static_cast<int>(data.races.size())) {
              continue;
            }
            const auto& r = data.races[static_cast<std::size_t>(i)];
            const bool female = gender() != nullptr && gender()->id == 2;
            icon = female ? r.icon_female : r.icon_male;
            selected = i == race_index;
            break;
          }
          case 2: {
            if (i >= static_cast<int>(data.classes.size())) {
              continue;
            }
            const auto& c = data.classes[static_cast<std::size_t>(i)];
            icon = c.icon;
            selected = i == class_index;
            disabled = !class_button_visible(i);
            break;
          }
          default: {
            if (i >= static_cast<int>(data.backgrounds.size())) {
              continue;
            }
            const auto& bg = data.backgrounds[static_cast<std::size_t>(i)];
            const int r = race_id();
            icon = r >= 1 && r <= 3 ? bg.icon[static_cast<std::size_t>(r)] : "";
            selected = bg.id == background_id;
            disabled = !background_button_enabled(i);
            break;
          }
        }
        draw_option_button(d, row, i, icon, selected, disabled);
      }
    }
    // Description box: heading (the most recent selection) and body.
    // Which description? The engine tracks the last selected option across the
    // four rows (defaulting to the gender when nothing else is chosen).
    std::string heading = race_gender_heading_;
    if (heading.empty()) {
      heading = gender() != nullptr ? gender()->name : "";
    }
    const FontFace& header_face = title_face(14, last_scale);
    d.text(header_face, heading, 501.0, 520.0, kGold, 0);
    const FontFace& body_face_ref = body_face(14, last_scale);
    const auto description_lines =
        layout_description_lines(body_face_ref, race_gender_description_body());
    const double first_baseline = 547.0 + body_face_ref.ascent();
    const int max_scroll = description_scroll_max();
    const int scroll = std::clamp(race_gender_scroll_, 0, max_scroll);
    const Rect clip{500.0, kDescriptionViewportTop, 480.0,
                    kDescriptionViewportBottom - kDescriptionViewportTop};
    for (const auto& line : description_lines) {
      d.text(body_face_ref, line.text, kDescriptionX,
             first_baseline + line.offset - static_cast<double>(scroll), kCream, 0, 1.0, &clip);
    }
    if (max_scroll > 0) {
      const std::uint8_t track_colour[4] = {42, 36, 26, 230};
      const std::uint8_t thumb_colour[4] = {150, 140, 112, 255};
      const std::uint8_t thumb_edge[4] = {220, 206, 170, 255};
      const double cx = kDescriptionScrollTrackX;
      const double track_y = kDescriptionScrollTrackTop;
      const double track_h = kDescriptionScrollTrackHeight;
      d.fill_rect(cx - 3.0, track_y, 6.0, track_h, track_colour);
      d.diamond(cx, track_y, 5.0, 6.0, track_colour);
      d.diamond(cx, track_y + track_h, 5.0, 6.0, track_colour);
      const double content_top = 547.0;
      const double content_bottom =
          first_baseline + (description_lines.empty() ? 0.0 : description_lines.back().offset) +
          kDescriptionLineHeight;
      const double visible =
          std::clamp((kDescriptionViewportBottom - kDescriptionViewportTop) /
                         std::max(1.0, content_bottom - content_top),
                     0.12, 1.0);
      const double thumb_h = std::max(18.0, track_h * visible);
      const double thumb_y =
          track_y + (track_h - thumb_h) * (static_cast<double>(scroll) / max_scroll);
      d.fill_rect(cx - 5.0, thumb_y, 10.0, thumb_h, thumb_colour);
      d.stroke_rect(cx - 5.0, thumb_y, 10.0, thumb_h, thumb_edge, 1.5);
    }
  }

  // The currently displayed RaceGender description (set when the player
  // clicks an option; starts with Gender/Male).
  std::string race_gender_heading_;
  std::string race_gender_description_;
  int race_gender_scroll_ = 0;

  // RaceGender description viewport and scrollbar (retail
  // scrolling_description_mc sits above the footer tray; text is clipped and
  // longer descriptions scroll instead of overlapping Previous/Next).
  static constexpr double kDescriptionX = 516.0;
  static constexpr double kDescriptionWidth = 430.0;
  static constexpr double kDescriptionLineHeight = 19.0;
  static constexpr double kDescriptionViewportTop = 538.0;
  static constexpr double kDescriptionViewportBottom = 688.0;
  static constexpr double kDescriptionScrollTrackX = 964.0;
  static constexpr double kDescriptionScrollTrackTop = 538.0;
  static constexpr double kDescriptionScrollTrackHeight = 150.0;

  struct DescriptionLine {
    std::string text;
    double offset = 0.0;
  };

  [[nodiscard]] std::string race_gender_description_body() const {
    if (!race_gender_description_.empty()) {
      return race_gender_description_;
    }
    return race_gender_gender_description();
  }

  [[nodiscard]] std::vector<DescriptionLine> layout_description_lines(
      const FontFace& face, std::string_view text) const {
    std::vector<DescriptionLine> lines;
    double offset = 0.0;
    const auto paragraphs = split_paragraphs(text);
    for (const auto& paragraph : paragraphs) {
      if (paragraph.empty()) {
        offset += kDescriptionLineHeight * 0.6;
        continue;
      }
      const auto wrapped = wrap_text(
          face, paragraph,
          static_cast<int>(std::lround(kDescriptionWidth * last_scale)));
      for (const auto& line : wrapped) {
        lines.push_back(DescriptionLine{line, offset});
        offset += kDescriptionLineHeight;
      }
      offset += kDescriptionLineHeight * 0.35;
    }
    return lines;
  }

  [[nodiscard]] int description_scroll_max() const {
    if (screen != ChargenScreen::RaceGender || !has_data) {
      return 0;
    }
    const FontFace& face = body_face(14, last_scale);
    const auto lines = layout_description_lines(face, race_gender_description_body());
    if (lines.empty()) {
      return 0;
    }
    const double first_baseline = 547.0 + face.ascent();
    const double last_baseline = first_baseline + lines.back().offset;
    const double bottom_limit = kDescriptionViewportBottom - 4.0;
    return std::max(0, static_cast<int>(std::ceil(last_baseline - bottom_limit)));
  }

  void scroll_description(int delta) {
    const int max_scroll = description_scroll_max();
    if (max_scroll <= 0) {
      return;
    }
    const int next = std::clamp(race_gender_scroll_ + delta, 0, max_scroll);
    if (next != race_gender_scroll_) {
      race_gender_scroll_ = next;
      bump();
    }
  }

  [[nodiscard]] std::string race_gender_gender_description() const {
    if (gender() != nullptr && gender()->id == 2) {
      // gender.gda has no description column; the engine supplies the gender
      // blurb inline. Keep the English retail strings for now.
      return "Women in Ferelden are generally regarded as equals. Both genders are evenly "
             "represented in most organizations, noble houses, and military forces.";
    }
    return "Men and women in Ferelden are generally regarded as equals. Both genders are evenly "
           "represented in most organizations, noble houses, and military forces.";
  }

  void set_description_for_gender() {
    race_gender_scroll_ = 0;
    race_gender_heading_ = gender() != nullptr ? gender()->name : "";
    race_gender_description_ = race_gender_gender_description();
  }
  void set_description_for_race() {
    race_gender_scroll_ = 0;
    if (race() == nullptr) {
      return;
    }
    race_gender_heading_ = race()->name;
    race_gender_description_ = race()->description;
  }
  void set_description_for_class() {
    race_gender_scroll_ = 0;
    if (class_info() == nullptr) {
      return;
    }
    race_gender_heading_ = class_info()->display_name;
    race_gender_description_ = class_info()->description;
  }
  void set_description_for_background() {
    race_gender_scroll_ = 0;
    if (background() == nullptr) {
      return;
    }
    const int r = race_id();
    race_gender_heading_ = r >= 1 && r <= 3 ? background()->name[r] : background()->label;
    race_gender_description_ =
        r >= 1 && r <= 3 ? background()->description[r] : std::string{};
    if (race_gender_description_.empty()) {
      race_gender_description_ = background()->label;
    }
  }

  void draw_appearance(Draw& d) const {
    // Appearance menu list (entries live in the gfx SliderGroupNames_mc
    // container at root 477,86, 34 px per row).
    static constexpr const char* kGroups[10] = {"Preset", "Skin",  "Hair", "Eyes", "Nose",
                                                "Mouth",  "Jaw / Cheeks", "Neck / Ears",
                                                "Portrait", "Voice"};
    const FontFace& entry_face = title_face(13, last_scale);
    // Retail SliderGroupList_mc: labels right-aligned against a vertical gold
    // divider; the active row carries a dark banner with thin gold top/bottom
    // rails and a pointed gold end-cap.
    d.fill_rect(567.0, 78.0, 1.5, 374.0, kPanelLine);
    for (int i = 0; i < 10; ++i) {
      const double y = 86.0 + i * 34.0;
      const bool selected = i == appearance_group;
      const bool hovered = hover.type == ChargenHitType::AppearanceGroup && hover.index == i;
      if (selected) {
        d.fill_rect(367.0, y + 1.0, 194.0, 29.0, std::array<std::uint8_t, 4>{16, 13, 10, 190}.data());
        d.fill_rect(367.0, y + 2.0, 191.0, 1.0, kGoldDim);
        d.fill_rect(367.0, y + 29.0, 191.0, 1.0, kGoldDim);
        d.diamond(561.0, y + 16.0, 4.5, 6.0, kGold);
        d.diamond(561.0, y + 16.0, 1.5, 2.5, kGoldBright);
        d.text(entry_face, kGroups[i], 549.0, y + 21.0, kGoldBright, 2);
      } else {
        d.text(entry_face, kGroups[i], 549.0, y + 21.0,
               hovered ? kGold : kGoldDim, 2);
      }
    }
    if (appearance_group == 9) {
      // Voice/sound-set list replaces the slider selector (retail
      // AppearanceSoundSetScene shows SoundSetList_mc for group 9).
      const FontFace& voice_face = title_face(13, last_scale);
      const auto sets = appearance_sound_sets();
      for (std::size_t i = 0; i < sets.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 30.0;
        const bool selected = static_cast<int>(i) == appearance_voice_index;
        const bool hovered = hover.type == ChargenHitType::AppearanceVoice &&
                             hover.index == static_cast<int>(i);
        if (selected) {
          d.fill_rect(580.0, row_y, 300.0, 28.0, kPanelLine);
          d.stroke_rect(580.0, row_y, 300.0, 28.0, kGoldBright, 1.5);
        } else if (hovered) {
          d.fill_rect(580.0, row_y, 300.0, 28.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
          d.stroke_rect(580.0, row_y, 300.0, 28.0, kGold, 1.0);
        }
        const auto* row = sets[i];
        d.text(voice_face, row->name.empty() ? row->label : row->name, 598.0,
               row_y + 20.0, selected ? kGoldBright : (hovered ? kGold : kGoldDim), 0);
      }
      if (!sets.empty()) {
        const Rect test{580.0, 286.0, 190.0, 34.0};
        const bool hovered = hover.type == ChargenHitType::AppearanceTestVoice;
        const std::uint8_t test_bg[4] = {
            static_cast<std::uint8_t>(hovered ? 60 : 30),
            static_cast<std::uint8_t>(hovered ? 54 : 28),
            static_cast<std::uint8_t>(hovered ? 42 : 24), 245};
        d.fill_rect(test.x, test.y, test.w, test.h, test_bg);
        d.stroke_rect(test.x, test.y, test.w, test.h,
                      hovered ? kGoldBright : kPanelLine, 1.5);
        d.text(voice_face, "Test Voice", test.x + test.w * 0.5, test.y + 22.0,
               hovered ? kGoldBright : kGold, 1);
      }
    } else if (appearance_group == 1) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = skin_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = skin_slider_value(spec.kind);
        const bool preset_default = spec.integer ? static_cast<int>(std::lround(raw)) == -2
                                                 : raw < -0.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 2) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = hair_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const int raw = hair_slider_value(spec.kind);
        const bool preset_default = raw == -2;
        const float value =
            preset_default ? spec.minimum : static_cast<float>(raw);
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 3) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = eye_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = eye_slider_value(spec.kind);
        const bool preset_default = spec.integer ? static_cast<int>(std::lround(raw)) == -2
                                                 : raw < -1.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }

    } else if (appearance_group == 4) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = nose_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = nose_slider_value(spec.kind);
        const bool preset_default = spec.integer ? static_cast<int>(std::lround(raw)) == -2
                                                 : raw < -1.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 5) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = mouth_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = mouth_slider_value(spec.kind);
        const bool preset_default = raw < -1.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 6) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = jaw_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = jaw_slider_value(spec.kind);
        const bool preset_default = raw < -1.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 7) {
      const FontFace& slider_face = body_face(12, last_scale);
      const auto specs = neck_slider_specs();
      for (std::size_t i = 0; i < specs.size(); ++i) {
        const double row_y = 86.0 + static_cast<double>(i) * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == static_cast<int>(i);
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = specs[i];
        const float raw = neck_slider_value(spec.kind);
        const bool preset_default = raw < -1.5F;
        const float value = preset_default ? spec.minimum : raw;
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else if (appearance_group == 8) {
      const FontFace& slider_face = body_face(12, last_scale);
      for (int i = 0; i < 7; ++i) {
        const double row_y = 86.0 + i * 34.0;
        const bool active = hover.type == ChargenHitType::AppearanceSlider &&
                            hover.index == i;
        if (active) {
          d.fill_rect(580.0, row_y, 390.0, 30.0,
                      std::array<std::uint8_t, 4>{28, 24, 17, 190}.data());
        }
        const auto& spec = kPortraitSliders[i];
        const float value = portrait_slider_number(portrait_settings, i);
        const double t = spec.maximum > spec.minimum
                             ? static_cast<double>(std::clamp(
                                   (value - spec.minimum) / (spec.maximum - spec.minimum),
                                   0.0F, 1.0F))
                             : 0.0;
        draw_appearance_slider_row(d, slider_face, row_y, spec.label, t, active);
      }
    } else {
      // Slider group selector: left/right arrows; Preset cycles shipped head
      // presets, other slider groups remain placeholders until customisation.
      const ButtonGeom buttons;
      const Rect sel = buttons.appearance_selector;
      d.fill_rect(sel.x, sel.y, sel.w, sel.h, std::array<std::uint8_t, 4>{20, 17, 12, 180}.data());
      d.stroke_rect(sel.x, sel.y, sel.w, sel.h, kPanelLine, 1.0);
      const auto* presets = appearance_presets();
      const bool preset_active = appearance_group == 0 && presets != nullptr &&
                                 !presets->presets.empty();
      const int preset_count =
          presets != nullptr ? static_cast<int>(presets->presets.size()) : 0;
      const bool can_cycle = preset_active && preset_count > 1;
      d.triangle_right(sel.x + 18.0, sel.y + sel.h * 0.5, 10.0, can_cycle ? kGold : kGoldDim);
      d.triangle_left(sel.x + sel.w - 18.0, sel.y + sel.h * 0.5, 10.0,
                      can_cycle ? kGold : kGoldDim);
      const FontFace& small = body_face(12, last_scale);
      std::string selector_text = "-";
      if (preset_active) {
        selector_text = "Preset " + std::to_string(appearance_preset_index + 1);
      }
      d.text(small, selector_text, sel.x + sel.w * 0.5, sel.y + 21.0,
             preset_active ? kGoldBright : kGoldDim, 1);
    }

    if (portrait.valid()) {
      // Rendered head portrait (viewer/portraits.cpp) covers the baked grey
      // placeholder disk: inner circle centred (733, 546), diameter 128.
      d.blit(portrait, 669.0, 482.0, 128.0, 128.0);
    }

    // Name label and editable field.
    const FontFace& name_face = title_face(14, last_scale);
    d.text(name_face, data.strings.name, 656.0, 634.0, kGold, 0);
    const FontFace& field_face = title_face(14, last_scale);
    d.text(field_face, first_name, 578.0, 659.0, kGoldBright, 0);
    d.text(field_face, surname, 738.0, 659.0, kGold, 0);
    if (name_cursor_focus != 0) {
      const int w = field_face.text_width(first_name);
      const int px = static_cast<int>(std::lround((578.0 * last_scale)));
      const double caret_x = (px + w + 1.0) / last_scale;
      d.fill_rect(caret_x, 644.0, 1.5, 17.0, kGoldBright);
    }
  }

  void draw_attributes(Draw& d) const {
    const ButtonGeom buttons;
    const FontFace& label_face = title_face(14, last_scale);
    const FontFace& value_face = title_face(14, last_scale);
    // Points bar.
    d.text(label_face, data.strings.points_to_spend, 316.0, 99.0, kGold, 0);
    d.text(value_face, std::to_string(attr_remaining()), 773.0, 99.0, kGoldBright, 1);
    // Six attribute rows.
    const double x0 = 605.0;
    const double y0 = 154.0;
    for (int i = 0; i < 6; ++i) {
      const auto& attr = data.attributes[static_cast<std::size_t>(i)];
      const double row_y = y0 + i * 36.0;
      const int id = attr.id;
      const bool hovered = hover_attribute == id;
      if (hovered) {
        d.fill_rect(x0 - 240.0, row_y - 2.0, 480.0, 34.0,
                    std::array<std::uint8_t, 4>{60, 50, 30, 60}.data());
      }
      d.text(label_face, attr.name, x0 - 232.8, row_y + 22.0, hovered ? kGoldBright : kGold, 0);
      d.text(value_face, std::to_string(attr_total(id)), x0 + 163.0, row_y + 22.0, kCream, 1);
      const bool can_minus = attr_spent(id) > 0;
      const bool can_plus = attr_remaining() > 0;
      d.triangle_right(x0 + 136.0, row_y + 15.0, 11.0, can_minus ? kGold : kGoldDim);
      d.triangle_left(x0 + 188.0, row_y + 15.0, 11.0, can_plus ? kGold : kGoldDim);
    }
    (void)buttons;
    // Description box.
    const int show_id = hover_attribute >= 1 && hover_attribute <= 6
                            ? hover_attribute
                            : (selected_attribute_id >= 1 ? selected_attribute_id : 1);
    const auto& attr = data.attributes[static_cast<std::size_t>(show_id - 1)];
    const FontFace& header_face = title_face(14, last_scale);
    d.text(header_face, attr.name, 515.0, 528.0, kGold, 0);
    const FontFace& body_face_ref = body_face(14, last_scale);
    draw_text_wrapped_px(d, body_face_ref, attr.description, 515.0, 560.0 + body_face_ref.ascent(),
                         430.0, 19.0, kCream);
  }
  int selected_attribute_id = 1;

  void draw_ability_description(Draw& d) const {
    const int kind = screen == ChargenScreen::Skills ? 0 : 1;
    int ability_id = ability_hover_id_from_hover_or_selected();
    (void)kind;
    if (ability_id == 0) {
      return;
    }
    const auto* ability = data.ability(ability_id);
    if (ability == nullptr) {
      return;
    }
    const auto* gui = data.gui_type(ability->gui_type);
    const FontFace& header_face = title_face(16, last_scale);
    d.text(header_face, ability->name, 716.0, 202.0, kGoldBright, 0);
    if (const Image* image = icon_image(ability->icon); image != nullptr) {
      d.blit(*image, 914.0, 161.0, 42.0, 42.0);
    }
    const FontFace& body_face_ref = body_face(12, last_scale);
    std::string body;
    body += ability->name;
    if (gui != nullptr) {
      body += " (" + gui->name + ")";
    }
    body += "\n";
    const std::string usage = use_type_label(ability->use_type);
    if (!usage.empty()) {
      body += usage + "\n";
    }
    // Cost lines (the retail layout puts these above requirements).
    const auto* c = class_info();
    (void)c;
    if (ability->cost_upkeep > 0.0) {
      char line[64];
      std::snprintf(line, sizeof(line), "Upkeep: %.0f\n", ability->cost_upkeep);
      body += line;
    }
    if (ability->cost > 0.0 && ability->cost_upkeep <= 0.0) {
      char line[64];
      std::snprintf(line, sizeof(line), "Cost: %.0f\n", ability->cost);
      body += line;
    }
    if (ability->cooldown > 0.0) {
      char line[64];
      std::snprintf(line, sizeof(line), "Cooldown: %.0fs\n", ability->cooldown);
      body += line;
    }
    if (ability->prereq_attribute != 0 && ability->prereq_attribute_value > 0) {
      std::string attr_name = "Attribute";
      if (ability->prereq_attribute >= 1 && ability->prereq_attribute <= 6) {
        attr_name = data.attributes[static_cast<std::size_t>(ability->prereq_attribute - 1)].name;
      }
      body += data.strings.requires_label + ": " + std::to_string(ability->prereq_attribute_value) +
              " " + attr_name + "\n";
    }
    if (!ability->description.empty()) {
      body += "\n" + ability->description;
    } else if (!ability->tooltip.empty()) {
      body += "\n" + ability->tooltip;
    }
    draw_text_wrapped_px(d, body_face_ref, body, 716.0, 240.0 + body_face_ref.ascent(), 270.0,
                         16.0, kCream);
  }

  [[nodiscard]] int ability_hover_id_from_hover_or_selected() const {
    if (hover.type == ChargenHitType::Ability && hover.index > 0) {
      return hover.index;
    }
    return selected_ability_id;
  }

  void draw_abilities(Draw& d) const {
    const ButtonGeom buttons;
    const FontFace& label_face = title_face(14, last_scale);
    const int points = screen == ChargenScreen::Skills ? skill_points_remaining()
                                                       : talent_points_remaining();
    d.text(label_face, data.strings.points_to_spend, 316.0, 99.0, kGold, 0);
    d.text(label_face, std::to_string(points), 773.0, 99.0, kGoldBright, 1);

    const auto layout = build_ability_layout(screen);
    const Rect clip{kViewX, kViewY, kViewW, kViewH};
    const FontFace& group_face = title_face(14, last_scale);
    for (const auto& group : layout.groups) {
      const double gy = kViewY + group.y - ability_scroll;
      if (group.show_label) {
        const Rect bar{kViewX - 3.0, gy, 254.0, 28.0};
        if (bar.y < kViewY + kViewH && bar.y + bar.h > kViewY) {
          d.fill_rect(bar.x, std::max(bar.y, kViewY), bar.w,
                      std::min(bar.y + bar.h, kViewY + kViewH) - std::max(bar.y, kViewY),
                      kDark);
          d.text(group_face, group.heading, bar.x + 9.0, bar.y + 20.0, kGold, 0);
        }
      }
    }
    const FontFace& rank_face = title_face(9, last_scale);
    for (const auto& cell : layout.cells) {
      if (cell.rect.y + cell.rect.h <= kViewY || cell.rect.y >= kViewY + kViewH) {
        continue;
      }
      const auto* ability = data.ability(cell.ability_id);
      const std::string icon = ability != nullptr ? ability->icon : "";
      if (const Image* image = icon_image(icon); image != nullptr) {
        d.blit(*image, cell.rect.x, cell.rect.y, 42.0, 42.0, 1.0, &clip,
               cell.locked ? 0.42 : 1.0);
      } else {
        const std::uint8_t fill[4] = {70, 62, 44, cell.locked ? static_cast<std::uint8_t>(120)
                                                              : static_cast<std::uint8_t>(255)};
        d.fill_rect(cell.rect.x, cell.rect.y, 42.0, 42.0, fill, &clip);
      }
      if (cell.rank > 1) {
        d.text(rank_face, roman(cell.rank), cell.rect.x + 38.0, cell.rect.y + 12.0,
               cell.locked ? kGoldDim : kGoldBright, 2);
      }
      const bool hovered = hover.type == ChargenHitType::Ability &&
                           hover.index == cell.ability_id;
      const bool selected = selected_ability_id == cell.ability_id;
      if (hovered || selected) {
        const std::uint8_t* colour = cell.have ? kGreen : (cell.available ? kGreen : kGoldDim);
        d.stroke_rect(cell.rect.x - 2.0, cell.rect.y - 2.0, 46.0, 46.0, colour,
                      hovered ? 2.0 : 1.5);
      }
    }
    // Scrollbar.
    if (layout.scroll_max > 0.0) {
      const double track_x = kViewX + 263.0;
      const double track_y = kViewY;
      const double track_h = kViewH;
      const std::uint8_t track[4] = {30, 26, 18, 180};
      d.fill_rect(track_x, track_y, 4.0, track_h, track);
      const double vis = std::clamp(kViewH / layout.total_height, 0.12, 1.0);
      const double thumb_h = std::max(18.0, track_h * vis);
      const double thumb_y = track_y + (track_h - thumb_h) * (ability_scroll / layout.scroll_max);
      d.fill_rect(track_x, thumb_y, 4.0, thumb_h, kGold);
    }
    // Clear button label.
    d.text(label_face, data.strings.clear, buttons.clear.x + buttons.clear.w * 0.5,
           buttons.clear.y + 27.0, kGoldBright, 1);

    draw_ability_description(d);
  }

  void draw_difficulty(Draw& d) const {
    const std::uint8_t scrim[4] = {0, 0, 0, 150};
    d.fill_rect(0.0, 0.0, kStageW, kStageH, scrim);
    const Rect panel{262.0, 288.0, 500.0, 182.0};
    const std::uint8_t panel_bg[4] = {16, 14, 12, 240};
    d.fill_rect(panel.x, panel.y, panel.w, panel.h, panel_bg);
    d.stroke_rect(panel.x, panel.y, panel.w, panel.h, std::array<std::uint8_t, 4>{150, 148, 140, 255}.data(), 2.0);
    // Simple top/bottom flourishes.
    d.fill_rect(panel.x + panel.w * 0.5 - 30.0, panel.y - 4.0, 60.0, 4.0,
                std::array<std::uint8_t, 4>{150, 148, 140, 255}.data());
    d.fill_rect(panel.x + panel.w * 0.5 - 30.0, panel.y + panel.h, 60.0, 4.0,
                std::array<std::uint8_t, 4>{150, 148, 140, 255}.data());
    const FontFace& face = title_face(14, last_scale);
    d.text(face, data.strings.difficulty_prompt, 512.0, 332.0, kCream, 1);

    const Rect picker{330.0, 350.0, 364.0, 30.0};
    const std::uint8_t picker_bg[4] = {28, 27, 31, 255};
    d.fill_rect(picker.x, picker.y, picker.w, picker.h, picker_bg);
    d.stroke_rect(picker.x, picker.y, picker.w, picker.h, std::array<std::uint8_t, 4>{120, 118, 110, 255}.data(), 1.5);
    const auto chosen = std::find_if(data.difficulties.begin(), data.difficulties.end(),
                                     [&](const content::ChargenDifficulty& item) {
                                       return item.id == difficulty_id;
                                     });
    std::string chosen_name = chosen != data.difficulties.end() ? chosen->name : "Normal";
    d.text(face, chosen_name, picker.x + picker.w * 0.5, picker.y + 21.0, kCream, 1);
    d.triangle_down(picker.x + picker.w - 18.0, picker.y + picker.h * 0.5 + 2.0, 10.0, kGold);
    if (difficulty_picker_open) {
      for (int i = 0; i < static_cast<int>(data.difficulties.size()); ++i) {
        const Rect row{picker.x, picker.y + picker.h + i * 26.0, picker.w, 26.0};
        const std::uint8_t row_bg[4] = {
            static_cast<std::uint8_t>(i == difficulty_id ? 60 : 28), 54, 42, 245};
        d.fill_rect(row.x, row.y, row.w, row.h, row_bg);
        d.stroke_rect(row.x, row.y, row.w, row.h, std::array<std::uint8_t, 4>{90, 86, 76, 255}.data(), 1.0);
        d.text(face, data.difficulties[static_cast<std::size_t>(i)].name, row.x + row.w * 0.5,
               row.y + 18.0, i == difficulty_id ? kGoldBright : kCream, 1);
      }
    }
    const Rect ok{282.0, 424.0, 230.0, 38.0};
    const Rect cancel{512.0, 424.0, 230.0, 38.0};
    const std::uint8_t btn_bg[4] = {30, 28, 24, 255};
    d.fill_rect(ok.x, ok.y, ok.w, ok.h, btn_bg);
    d.fill_rect(cancel.x, cancel.y, cancel.w, cancel.h, btn_bg);
    d.stroke_rect(ok.x, ok.y, ok.w, ok.h, std::array<std::uint8_t, 4>{130, 126, 112, 255}.data(), 1.5);
    d.stroke_rect(cancel.x, cancel.y, cancel.w, cancel.h, std::array<std::uint8_t, 4>{130, 126, 112, 255}.data(), 1.5);
    d.fill_rect(512.0, ok.y, 1.5, ok.h, std::array<std::uint8_t, 4>{130, 126, 112, 255}.data());
    d.text(face, data.strings.ok, ok.x + ok.w * 0.5, ok.y + 25.0, kCream, 1);
    d.text(face, data.strings.cancel, cancel.x + cancel.w * 0.5, cancel.y + 25.0, kCream, 1);
  }

  void render(std::vector<std::uint8_t>& rgba, int w, int h, double scale,
              bool include_preview = true) const {
    if (!ready()) {
      return;
    }
    std::fill(rgba.begin(), rgba.end(), 0);
    last_scale = scale > 0.0 ? scale : 1.0;
    Draw d(rgba, w, h, scale);
    if (include_preview && body_preview.valid()) {
      // Direct overlay callers get the preview in the left field; the shell
      // composite (compose_frame / GPU quads) composites it separately so the
      // stage can fill the full window.
      d.blit(body_preview, 0.0, 0.0, static_cast<double>(kChargenPanelLeft),
             kChargenStageHeight);
    }
    draw_header(d);
    switch (screen) {
      case ChargenScreen::RaceGender:
        draw_race_gender(d);
        break;
      case ChargenScreen::Appearance:
        draw_appearance(d);
        break;
      case ChargenScreen::Attributes:
        draw_attributes(d);
        break;
      case ChargenScreen::Skills:
      case ChargenScreen::SpellsTalents:
        draw_abilities(d);
        break;
    }
    draw_nav(d);
    if (difficulty_open) {
      draw_difficulty(d);
    }
  }
};

ChargenMenu::ChargenMenu() : impl_(std::make_unique<Impl>()) {}
ChargenMenu::~ChargenMenu() = default;
ChargenMenu::ChargenMenu(ChargenMenu&&) noexcept = default;
ChargenMenu& ChargenMenu::operator=(ChargenMenu&&) noexcept = default;

void ChargenMenu::set_data(content::ChargenData data) {
  impl_->data = std::move(data);
  impl_->has_data = true;
  impl_->revision = 1;
  reset();
}

const content::ChargenData& ChargenMenu::data() const { return impl_->data; }

void ChargenMenu::set_portrait(std::vector<std::uint8_t> rgba, int width, int height) {
  if (width <= 0 || height <= 0 ||
      rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U) {
    impl_->portrait = {};
  } else {
    impl_->portrait.rgba = std::move(rgba);
    impl_->portrait.w = width;
    impl_->portrait.h = height;
  }
  impl_->bump();
}

void ChargenMenu::set_preview(std::vector<std::uint8_t> rgba, int width, int height) {
  if (width <= 0 || height <= 0 ||
      rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U) {
    impl_->body_preview = {};
  } else {
    impl_->body_preview.rgba = std::move(rgba);
    impl_->body_preview.w = width;
    impl_->body_preview.h = height;
  }
  impl_->bump();
}

bool ChargenMenu::load_art(const std::filesystem::path& art_directory) {
  impl_->art_dir = art_directory;
  static constexpr const char* kBaseNames[5] = {"chargen_base_race", "chargen_base_appearance",
                                                "chargen_base_attributes", "chargen_base_skills",
                                                "chargen_base_spells"};
  for (int i = 0; i < 5; ++i) {
    Image image;
    if (!read_image(art_directory / kBaseNames[i], image)) {
      impl_->base_ready[static_cast<std::size_t>(i)] = false;
      continue;
    }
    render::Texture texture;
    texture.width = image.w;
    texture.height = image.h;
    texture.rgba = std::move(image.rgba);
    impl_->bases[static_cast<std::size_t>(i)] = std::move(texture);
    impl_->base_ready[static_cast<std::size_t>(i)] = true;
  }
  impl_->art_ready = impl_->base_ready[0];
  impl_->title_faces.clear();
  impl_->body_faces.clear();
  return impl_->art_ready;
}

void ChargenMenu::reset() {
  auto& s = *impl_;
  s.screen = ChargenScreen::RaceGender;
  s.gender_index = 0;
  s.race_index = 0;
  s.class_index = -1;
  s.background_id = 0;
  s.appearance_group = 0;
  s.appearance_preset_index = 0;
  s.appearance_voice_index = 0;
  s.hair_index = -2;
  s.beard_index = -2;
  s.hair_color_index = -2;
  s.eyebrows_index = -2;
  s.stubble_index = -2;
  s.eyebrow_color_index = -2;
  s.reset_skin_overrides();
  s.reset_eyes_overrides();
  s.reset_nose_overrides();
  s.reset_mouth_overrides();
  s.reset_jaw_overrides();
  s.reset_neck_overrides();
  s.voice_preview_pending = false;
  s.portrait = {};
  s.body_preview = {};
  s.portrait_settings = {};
  s.spent = {};
  s.purchased.clear();
  s.difficulty_id = 1;
  s.difficulty_open = false;
  s.difficulty_picker_open = false;
  s.quick_exit = false;
  s.hover = {};
  s.name_cursor_focus = 0;
  s.name_edited = false;
  s.first_name.clear();
  s.surname.clear();
  s.selected_ability_id = 0;
  s.ability_user_selected = false;
  s.ability_scroll = 0;
  s.hover_attribute = -1;
  s.selected_attribute_id = 1;
  s.start_pending = false;
  s.back_pending = false;
  s.race_gender_heading_.clear();
  s.race_gender_description_.clear();
  s.race_gender_scroll_ = 0;
  if (s.has_data) {
    s.refresh_name_default();
    s.set_description_for_gender();
    s.refresh_ability_views();
  }
  s.bump();
}

ChargenScreen ChargenMenu::screen() const { return impl_->screen; }
std::uint64_t ChargenMenu::revision() const { return impl_->revision; }
int ChargenMenu::selected_gender() const { return impl_->gender_id(); }
int ChargenMenu::selected_race() const { return impl_->race_id(); }
int ChargenMenu::selected_class() const { return impl_->class_id(); }
int ChargenMenu::selected_background() const { return impl_->background_id; }
bool ChargenMenu::class_choice_enabled(int class_id) const {
  for (const auto& cls : impl_->data.classes) {
    if (cls.id == class_id) {
      return impl_->class_available_for_race(class_id, impl_->race_id());
    }
  }
  return false;
}
bool ChargenMenu::background_choice_enabled(int background_id) const {
  for (const auto& bg : impl_->data.backgrounds) {
    if (bg.id == background_id) {
      return impl_->class_id() != 0 && bg.valid_for(impl_->race_id(), impl_->class_id());
    }
  }
  return false;
}
int ChargenMenu::race_gender_description_scroll() const { return impl_->race_gender_scroll_; }
int ChargenMenu::race_gender_description_scroll_max() const {
  return impl_->description_scroll_max();
}
std::string ChargenMenu::character_name() const { return impl_->default_name_string(); }
int ChargenMenu::difficulty_id() const { return impl_->difficulty_id; }
bool ChargenMenu::difficulty_open() const { return impl_->difficulty_open; }
bool ChargenMenu::difficulty_picker_open() const { return impl_->difficulty_picker_open; }
int ChargenMenu::attribute_total(int attribute_id) const { return impl_->attr_total(attribute_id); }
int ChargenMenu::attribute_modifier(int attribute_id) const {
  const int total = impl_->attr_total(attribute_id);
  return total >= 10 ? total - 10 : 0;
}
int ChargenMenu::attribute_points_remaining() const { return impl_->attr_remaining(); }
int ChargenMenu::skill_points_remaining() const { return impl_->skill_points_remaining(); }
int ChargenMenu::talent_points_remaining() const { return impl_->talent_points_remaining(); }
bool ChargenMenu::next_enabled() const { return impl_->next_enabled(); }
int ChargenMenu::selected_appearance_group() const { return impl_->appearance_group; }
int ChargenMenu::appearance_preset_index() const { return impl_->appearance_preset_index; }
int ChargenMenu::appearance_preset_count() const {
  const auto* set = impl_->appearance_presets();
  return set != nullptr ? static_cast<int>(set->presets.size()) : 0;
}
std::string ChargenMenu::appearance_preset_name() const {
  return impl_->current_preset_name();
}
int ChargenMenu::appearance_voice_index() const { return impl_->appearance_voice_index; }
int ChargenMenu::appearance_voice_count() const {
  return static_cast<int>(impl_->appearance_sound_sets().size());
}
std::string ChargenMenu::appearance_voice_name() const {
  return impl_->current_voice_name();
}
std::string ChargenMenu::appearance_sound_set() const {
  return impl_->current_sound_set();
}

bool ChargenMenu::consume_voice_preview() {
  const bool pending = impl_->voice_preview_pending;
  impl_->voice_preview_pending = false;
  return pending;
}

const ChargenPortraitSettings& ChargenMenu::portrait_settings() const {
  return impl_->portrait_settings;
}

std::array<int, 6> ChargenMenu::appearance_hair_sliders() const {
  return impl_->hair_sliders_array();
}

ChargenSkinSettings ChargenMenu::appearance_skin_settings() const {
  return impl_->skin_settings_array();
}
ChargenEyesSettings ChargenMenu::appearance_eyes_settings() const {
  return impl_->eyes_settings_array();
}
ChargenNoseSettings ChargenMenu::appearance_nose_settings() const {
  return impl_->nose_settings_array();
}
ChargenMouthSettings ChargenMenu::appearance_mouth_settings() const {
  return impl_->mouth_settings_array();
}
ChargenJawSettings ChargenMenu::appearance_jaw_settings() const {
  return impl_->jaw_settings_array();
}
ChargenNeckSettings ChargenMenu::appearance_neck_settings() const {
  return impl_->neck_settings_array();
}
int ChargenMenu::hovered_ability_id() const {
  return impl_->hover.type == ChargenHitType::Ability ? impl_->hover.index : 0;
}
int ChargenMenu::selected_ability_id() const { return impl_->selected_ability_id; }
const std::array<ChargenAbilityGroupView, 2>& ChargenMenu::ability_groups() const {
  return impl_->ability_views;
}
bool ChargenMenu::start_pending() const { return impl_->start_pending; }
bool ChargenMenu::take_selection(ChargenSelection& out) const {
  if (!impl_->has_data) {
    return false;
  }
  out = {};
  out.gender_id = impl_->gender_id();
  out.race_id = impl_->race_id();
  out.class_id = impl_->class_id();
  out.background_id = impl_->background_id;
  out.difficulty_id = impl_->difficulty_id;
  out.name = impl_->default_name_string();
  out.attribute_spent = impl_->spent;
  for (int id = 1; id <= 6; ++id) {
    out.attribute_total[static_cast<std::size_t>(id)] = impl_->attr_total(id);
  }
  out.learned_abilities = impl_->purchased;
  out.abilities.clear();
  out.ability_types.clear();
  const auto add_ability = [&](int id) {
    if (id > 0 && std::find(out.abilities.begin(), out.abilities.end(), id) == out.abilities.end()) {
      out.abilities.push_back(id);
      const auto* info = impl_->data.ability(id);
      out.ability_types.push_back(info != nullptr && info->ability_type > 0 ? info->ability_type : 3);
    }
  };
  add_ability(4001);
  add_ability(4002);
  if (const auto* race_info = impl_->race(); race_info != nullptr) {
    add_ability(race_info->ability1);
    add_ability(race_info->ability2);
  }
  if (const auto* class_info = impl_->class_info(); class_info != nullptr) {
    add_ability(class_info->starting_ability1);
    add_ability(class_info->starting_ability2);
  }
  for (int id : impl_->purchased) {
    add_ability(id);
  }
  out.morph = impl_->current_preset_name();
  out.sound_set = impl_->current_sound_set();
  out.portrait = impl_->portrait_settings;
  out.hair_sliders = impl_->hair_sliders_array();
  out.skin = impl_->skin_settings_array();
  out.eyes = impl_->eyes_settings_array();
  out.nose = impl_->nose_settings_array();
  out.mouth = impl_->mouth_settings_array();
  out.jaw = impl_->jaw_settings_array();
  out.neck = impl_->neck_settings_array();
  return out.gender_id != 0 && out.race_id != 0 && out.class_id != 0 && out.background_id != 0;
}
void ChargenMenu::consume_start() { impl_->start_pending = false; }
bool ChargenMenu::back_pending() const { return impl_->back_pending; }
void ChargenMenu::consume_back() { impl_->back_pending = false; }

void ChargenMenu::pointer_move(double sx, double sy) { impl_->pointer_move_impl(sx, sy); }
void ChargenMenu::pointer_leave() {
  impl_->hover = {};
  impl_->hover_attribute = -1;
}
void ChargenMenu::click(double sx, double sy) { impl_->click_impl(sx, sy); }

void ChargenMenu::key_left() {
  if (impl_->screen == ChargenScreen::Appearance) {
    if (impl_->appearance_group == 0) {
      impl_->cycle_preset(-1);
    } else if (impl_->appearance_group == 9) {
      impl_->cycle_voice(-1);
    }
  }
}
void ChargenMenu::key_right() {
  if (impl_->screen == ChargenScreen::Appearance) {
    if (impl_->appearance_group == 0) {
      impl_->cycle_preset(1);
    } else if (impl_->appearance_group == 9) {
      impl_->cycle_voice(1);
    }
  }
}
void ChargenMenu::key_up() {
  if (impl_->screen == ChargenScreen::RaceGender) {
    impl_->scroll_description(-static_cast<int>(Impl::kDescriptionLineHeight * 3.0));
    return;
  }
  if (impl_->screen == ChargenScreen::Appearance) {
    impl_->appearance_group = (impl_->appearance_group + 9) % 10;
    impl_->bump();
    return;
  }
  if (impl_->screen == ChargenScreen::Skills || impl_->screen == ChargenScreen::SpellsTalents) {
    impl_->ability_scroll = std::max(0, impl_->ability_scroll - 64);
    impl_->bump();
  }
}
void ChargenMenu::key_down() {
  if (impl_->screen == ChargenScreen::RaceGender) {
    impl_->scroll_description(static_cast<int>(Impl::kDescriptionLineHeight * 3.0));
    return;
  }
  if (impl_->screen == ChargenScreen::Appearance) {
    impl_->appearance_group = (impl_->appearance_group + 1) % 10;
    impl_->bump();
    return;
  }
  if (impl_->screen == ChargenScreen::Skills || impl_->screen == ChargenScreen::SpellsTalents) {
    const auto layout = impl_->build_ability_layout(impl_->screen);
    impl_->ability_scroll = std::min(static_cast<int>(layout.scroll_max), impl_->ability_scroll + 64);
    impl_->bump();
  }
}
void ChargenMenu::key_enter() {
  if (impl_->difficulty_open) {
    if (impl_->difficulty_picker_open) {
      impl_->difficulty_picker_open = false;
    } else {
      impl_->accept_difficulty();
    }
    return;
  }
  if (impl_->screen == ChargenScreen::SpellsTalents || impl_->screen == ChargenScreen::Skills ||
      impl_->screen == ChargenScreen::Attributes || impl_->screen == ChargenScreen::Appearance ||
      impl_->screen == ChargenScreen::RaceGender) {
    impl_->go_next();
  }
}
void ChargenMenu::key_escape() {
  if (impl_->difficulty_open) {
    impl_->difficulty_open = false;
    impl_->difficulty_picker_open = false;
    impl_->quick_exit = false;
    impl_->bump();
    return;
  }
  impl_->go_previous();
}
void ChargenMenu::key_backspace() {
  if (impl_->screen == ChargenScreen::Appearance && !impl_->first_name.empty()) {
    impl_->first_name.pop_back();
    impl_->name_edited = true;
    impl_->bump();
  }
}
void ChargenMenu::text_input(std::string_view text) {
  if (impl_->screen != ChargenScreen::Appearance) {
    return;
  }
  for (char ch : text) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (impl_->first_name.size() >= 16) {
      break;
    }
    if (std::isprint(c)) {
      impl_->first_name.push_back(static_cast<char>(c));
      impl_->name_edited = true;
    }
  }
  if (!text.empty()) {
    impl_->bump();
  }
}

const render::Texture* ChargenMenu::base_texture(ChargenScreen screen) const {
  const int index = static_cast<int>(screen);
  if (index < 0 || index >= 5 || !impl_->base_ready[static_cast<std::size_t>(index)]) {
    return nullptr;
  }
  return &impl_->bases[static_cast<std::size_t>(index)];
}

const render::Texture* ChargenMenu::chrome_texture(ChargenScreen screen) const {
  const int index = static_cast<int>(screen);
  if (index < 0 || index >= 5 || !impl_->base_ready[static_cast<std::size_t>(index)]) {
    return nullptr;
  }
  impl_->ensure_chrome(index);
  return &impl_->chrome_bases[static_cast<std::size_t>(index)];
}

void ChargenMenu::render_overlay(std::vector<std::uint8_t>& rgba, int width, int height,
                                 double scale, bool include_preview) const {
  impl_->render(rgba, width, height, scale, include_preview);
}

void ChargenMenu::compose_frame(std::vector<std::uint8_t>& rgba, int width, int height,
                                double scale) const {
  rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
  for (std::size_t i = 0; i < rgba.size(); i += 4) {
    rgba[i] = 8;
    rgba[i + 1] = 7;
    rgba[i + 2] = 6;
    rgba[i + 3] = 255;
  }
  if (!(scale > 0.0)) {
    scale = 1.0;
  }
  const int stage_w =
      std::max(1, static_cast<int>(std::lround(kChargenStageWidth * scale)));
  const int stage_h =
      std::max(1, static_cast<int>(std::lround(kChargenStageHeight * scale)));
  // Right-anchored, height-filled stage: no windowboxing at any aspect ratio.
  const int origin_x = width - stage_w;
  const int origin_y = height - stage_h;
  const int panel_edge = origin_x + static_cast<int>(std::lround(kChargenPanelLeft * scale));
  if (impl_->body_preview.valid() && panel_edge > 0) {
    // Live 3D preview fills the whole left field up to the baked panel edge.
    Draw preview_draw(rgba, width, height, 1.0);
    preview_draw.blit(impl_->body_preview, 0.0, 0.0, static_cast<double>(panel_edge),
                      static_cast<double>(height));
  }
  const int base_index = static_cast<int>(impl_->screen);
  const auto* base = base_texture(impl_->screen);
  if (base != nullptr && base_index >= 0 && base_index < 5) {
    impl_->ensure_chrome(base_index);
    if (impl_->chrome_ready[static_cast<std::size_t>(base_index)]) {
      const auto& tex = impl_->chrome_bases[static_cast<std::size_t>(base_index)];
      if (tex.width > 0 && tex.height > 0) {
        const int dx0 = std::max(0, origin_x);
        const int dx1 = std::min(width, origin_x + stage_w);
        const int dy0 = std::max(0, origin_y);
        const int dy1 = std::min(height, origin_y + stage_h);
        for (int y = dy0; y < dy1; ++y) {
          const double vy = (y - origin_y + 0.5) / scale - 0.5;
          const int sy0 = std::clamp(static_cast<int>(std::floor(vy)), 0, tex.height - 1);
          const int sy1 = std::clamp(sy0 + 1, 0, tex.height - 1);
          const double fy = std::clamp(vy - std::floor(vy), 0.0, 1.0);
          for (int x = dx0; x < dx1; ++x) {
            const double vx = (x - origin_x + 0.5) / scale - 0.5;
            const int sx0 = std::clamp(static_cast<int>(std::floor(vx)), 0, tex.width - 1);
            const int sx1 = std::clamp(sx0 + 1, 0, tex.width - 1);
            const double fx = std::clamp(vx - std::floor(vx), 0.0, 1.0);
            const auto sample = [&](int sx, int sy, int channel) {
              return static_cast<double>(
                  tex.rgba[static_cast<std::size_t>((sy * tex.width + sx) * 4 + channel)]);
            };
            double channels[4] = {0.0, 0.0, 0.0, 0.0};
            for (int channel = 0; channel < 4; ++channel) {
              const double top = sample(sx0, sy0, channel) * (1.0 - fx) +
                                 sample(sx1, sy0, channel) * fx;
              const double bottom = sample(sx0, sy1, channel) * (1.0 - fx) +
                                    sample(sx1, sy1, channel) * fx;
              channels[channel] = top * (1.0 - fy) + bottom * fy;
            }
            const double a = channels[3] / 255.0;
            if (a <= 0.0) {
              continue;
            }
            auto* dst = &rgba[static_cast<std::size_t>((y * width + x) * 4)];
            for (int channel = 0; channel < 3; ++channel) {
              dst[channel] = static_cast<std::uint8_t>(
                  std::lround(std::clamp(channels[channel] * a + dst[channel] * (1.0 - a), 0.0,
                                         255.0)));
            }
            dst[3] = 255;
          }
        }
      }
    }
  }
  std::vector<std::uint8_t> overlay(static_cast<std::size_t>(stage_w) * stage_h * 4, 0);
  render_overlay(overlay, stage_w, stage_h, scale, false);
  for (int y = 0; y < stage_h; ++y) {
    const int dy = origin_y + y;
    if (dy < 0 || dy >= height) {
      continue;
    }
    for (int x = 0; x < stage_w; ++x) {
      const int dx = origin_x + x;
      if (dx < 0 || dx >= width) {
        continue;
      }
      const auto* p = &overlay[static_cast<std::size_t>((y * stage_w + x) * 4)];
      if (p[3] == 0) {
        continue;
      }
      const double a = p[3] / 255.0;
      auto* dst = &rgba[static_cast<std::size_t>((dy * width + dx) * 4)];
      for (int c = 0; c < 3; ++c) {
        dst[c] = static_cast<std::uint8_t>(std::lround(p[c] * a + dst[c] * (1.0 - a)));
      }
    }
  }
}

ChargenStageMap chargen_stage_map(int window_width, int window_height) {
  ChargenStageMap map;
  map.scale = window_height / kChargenStageHeight;
  if (!(map.scale > 0.0)) {
    map.scale = 1.0;
  }
  map.origin_x = window_width - kChargenStageWidth * map.scale;
  map.origin_y = 0.0;
  map.width = window_width;
  map.height = window_height;
  return map;
}

bool chargen_stage_from_window(const ChargenStageMap& map, double wx, double wy, double& sx,
                               double& sy) {
  if (!(map.scale > 0.0)) {
    return false;
  }
  sx = (wx - map.origin_x) / map.scale;
  sy = (wy - map.origin_y) / map.scale;
  return true;
}

}  // namespace dao::ui
