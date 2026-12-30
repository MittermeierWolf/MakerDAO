#include "dao/ui/options_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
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
constexpr std::uint8_t kInk[4] = {18, 14, 9, 255};
constexpr std::uint8_t kShadow[4] = {10, 6, 2, 170};
constexpr std::uint8_t kDarkPanel[4] = {24, 20, 14, 235};
constexpr std::uint8_t kKeyFill[4] = {20, 16, 11, 230};
constexpr std::uint8_t kKeyBorder[4] = {138, 124, 100, 220};
constexpr std::uint8_t kScrim[4] = {0, 0, 0, 255};

enum class ControlKind { Toggle, Picker, Slider, SliderPicker };

enum class OptionField {
  Difficulty,
  PlotAssist,
  ShowGore,
  AutoPause,
  AutoSave,
  LootShimmer,
  Subtitles,
  PartyDamage,
  HostileDamage,
  SpecialFloaties,
  ShowTutorials,
  MouseSensitivity,
  ZoomSensitivity,
  InvertX,
  InvertY,
  SwapMouseButtons,
  DisableSfx,
  DisableMusic,
  DisableDialog,
  UseStereo,
  SfxVolume,
  DialogVolume,
  MusicVolume,
  FullScreen,
  Resolution,
  VSync,
  Gamma,
  TextureQuality,
  GraphicsDetail,
  AntiAliasing,
  FrameBufferFx,
  OnlineTelemetry,
  AutoDownloadOldEntitlements,
  AutoScreenshots,
  AutoScreenshotsNotification,
  UploadScreenshot,
  UploadProfile,
};

struct ControlDef {
  OptionField field;
  ControlKind kind;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
};

// Geometry measured from optionsmenu.gfx frames 9 (Game), 19 (Controls),
// 29 (Audio), 39 (Video), 49 (Online).  Each control root comes from the
// ActionScript-named clip's composed matrix at the settled frame; the hit
// heights follow the authored PickerButton (28 px box at y+5), checkbox
// plaque (27 px) and Slider/arrow rows.
constexpr ControlDef kGameControls[] = {
    {OptionField::Difficulty, ControlKind::Picker, 89.0, 200.0, 355.0, 33.0},
    {OptionField::PlotAssist, ControlKind::Picker, 89.0, 260.0, 355.0, 33.0},
    {OptionField::ShowGore, ControlKind::Toggle, 85.0, 323.0, 415.0, 28.0},
    {OptionField::AutoPause, ControlKind::Toggle, 85.0, 358.0, 415.0, 28.0},
    {OptionField::AutoSave, ControlKind::Toggle, 85.0, 393.0, 415.0, 28.0},
    {OptionField::LootShimmer, ControlKind::Toggle, 85.0, 428.0, 415.0, 28.0},
    {OptionField::Subtitles, ControlKind::Picker, 566.0, 200.0, 355.0, 33.0},
    {OptionField::PartyDamage, ControlKind::Toggle, 561.0, 263.0, 410.0, 28.0},
    {OptionField::HostileDamage, ControlKind::Toggle, 561.0, 298.0, 410.0, 28.0},
    {OptionField::SpecialFloaties, ControlKind::Toggle, 561.0, 333.0, 410.0, 28.0},
    {OptionField::ShowTutorials, ControlKind::Toggle, 561.0, 366.0, 410.0, 28.0},
};

constexpr ControlDef kControlControls[] = {
    {OptionField::MouseSensitivity, ControlKind::Slider, 125.0, 223.0, 285.0, 40.0},
    {OptionField::ZoomSensitivity, ControlKind::Slider, 124.0, 264.0, 285.0, 40.0},
    {OptionField::InvertX, ControlKind::Toggle, 85.0, 322.0, 380.0, 28.0},
    {OptionField::InvertY, ControlKind::Toggle, 85.0, 356.0, 380.0, 28.0},
    {OptionField::SwapMouseButtons, ControlKind::Toggle, 85.0, 390.0, 380.0, 28.0},
};

constexpr ControlDef kAudioControls[] = {
    {OptionField::DisableSfx, ControlKind::Toggle, 84.0, 222.95, 415.0, 28.0},
    {OptionField::DisableMusic, ControlKind::Toggle, 84.0, 378.95, 415.0, 28.0},
    {OptionField::DisableDialog, ControlKind::Toggle, 84.0, 535.95, 415.0, 28.0},
    {OptionField::UseStereo, ControlKind::Toggle, 563.0, 186.6, 410.0, 28.0},
    {OptionField::SfxVolume, ControlKind::Slider, 126.0, 183.0, 285.0, 40.0},
    {OptionField::DialogVolume, ControlKind::Slider, 125.0, 494.0, 285.0, 40.0},
    {OptionField::MusicVolume, ControlKind::Slider, 126.0, 339.0, 285.0, 40.0},
};

constexpr ControlDef kVideoControls[] = {
    {OptionField::FullScreen, ControlKind::Toggle, 85.0, 325.0, 415.0, 28.0},
    {OptionField::Resolution, ControlKind::Picker, 91.0, 226.0, 355.0, 33.0},
    {OptionField::VSync, ControlKind::Toggle, 85.0, 507.0, 415.0, 28.0},
    {OptionField::Gamma, ControlKind::Slider, 126.0, 358.0, 285.0, 40.0},
    {OptionField::TextureQuality, ControlKind::SliderPicker, 599.5, 316.0, 285.0, 40.0},
    {OptionField::GraphicsDetail, ControlKind::SliderPicker, 599.0, 224.0, 285.0, 40.0},
    {OptionField::AntiAliasing, ControlKind::SliderPicker, 599.5, 270.0, 285.0, 40.0},
    {OptionField::FrameBufferFx, ControlKind::Toggle, 562.0, 421.9, 390.0, 28.0},
};

constexpr ControlDef kOnlineControls[] = {
    {OptionField::OnlineTelemetry, ControlKind::Toggle, 87.0, 222.0, 420.0, 28.0},
    {OptionField::AutoDownloadOldEntitlements, ControlKind::Toggle, 87.0, 258.0, 420.0, 28.0},
    {OptionField::AutoScreenshots, ControlKind::Toggle, 538.0, 222.0, 435.0, 28.0},
    {OptionField::AutoScreenshotsNotification, ControlKind::Toggle, 563.6, 258.0, 410.0, 28.0},
    {OptionField::UploadScreenshot, ControlKind::Toggle, 538.0, 294.0, 435.0, 28.0},
    {OptionField::UploadProfile, ControlKind::Toggle, 538.0, 330.0, 435.0, 28.0},
};

template <std::size_t N>
constexpr std::size_t control_count(const ControlDef (&)[N]) {
  return N;
}
constexpr std::size_t kGameControlCount = control_count(kGameControls);
constexpr std::size_t kControlControlCount = control_count(kControlControls);
constexpr std::size_t kAudioControlCount = control_count(kAudioControls);
constexpr std::size_t kVideoControlCount = control_count(kVideoControls);
constexpr std::size_t kOnlineControlCount = control_count(kOnlineControls);

[[nodiscard]] const ControlDef* controls_for(OptionsTab tab, std::size_t& count) {
  switch (tab) {
    case OptionsTab::Game:
      count = kGameControlCount;
      return kGameControls;
    case OptionsTab::Controls:
      count = kControlControlCount;
      return kControlControls;
    case OptionsTab::Audio:
      count = kAudioControlCount;
      return kAudioControls;
    case OptionsTab::Video:
      count = kVideoControlCount;
      return kVideoControls;
    case OptionsTab::Online:
      count = kOnlineControlCount;
      return kOnlineControls;
  }
  count = 0;
  return nullptr;
}

[[nodiscard]] const ControlDef* control_def(OptionsTab tab, int index) {
  std::size_t count = 0;
  const ControlDef* controls = controls_for(tab, count);
  if (index < 0 || static_cast<std::size_t>(index) >= count) {
    return nullptr;
  }
  return &controls[index];
}

// Tab buttons, bottom action buttons and the key-bindings viewport measured
// from optionsmenu.gfx root placements (OptionTabsGroup_mc at (39,63),
// buttons group at (84.5,674.5), KeyBindings_mc at (550,195)).
constexpr double kTabY = 63.0;
constexpr double kTabWidth = 199.0;
constexpr double kTabHeight = 36.0;
constexpr double kTabX[kOptionsTabCount] = {40.0, 230.0, 420.0, 610.0, 800.0};
constexpr double kOkX = 488.5;
constexpr double kOkY = 705.5;
constexpr double kOkW = 257.0;
constexpr double kOkH = 46.0;
constexpr double kCancelX = 728.5;
constexpr double kRestoreX = 558.5;
constexpr double kRestoreY = 628.5;
constexpr double kRestoreW = 358.0;
constexpr double kButtonH = 46.0;

constexpr double kKeyViewportX = 550.0;
constexpr double kKeyViewportY = 195.0;
constexpr double kKeyViewportW = 371.0;
constexpr double kKeyViewportH = 395.0;
constexpr double kKeyScrollbarX = 931.0;
constexpr double kKeyScrollbarY = 200.0;
constexpr double kKeyScrollbarW = 14.0;
constexpr double kKeyScrollbarH = 360.0;
constexpr int kKeyRowHeaderHeight = 23;
constexpr int kKeyRowActionHeight = 33;
constexpr double kKeyPrimaryX = 152.0;
constexpr double kKeySecondaryX = 252.0;
constexpr double kKeyButtonY = 1.0;
constexpr double kKeyButtonW = 89.0;
constexpr double kKeyButtonH = 25.0;
constexpr double kKeyButtonInsetX = 21.0;

struct KeyRowDef {
  bool header;
  std::uint32_t strref;
  const char* fallback;
};

constexpr KeyRowDef kKeyRows[] = {
    {true, 376842, "Party Selection"},
    {false, 373294, "Select full party"},
    {false, 373290, "Select party member 1"},
    {false, 373291, "Select party member 2"},
    {false, 373292, "Select party member 3"},
    {false, 373293, "Select party member 4"},
    {false, 374368, "Add party member 1 to group"},
    {false, 374369, "Add party member 2 to group"},
    {false, 374370, "Add party member 3 to group"},
    {false, 374371, "Add party member 4 to group"},
    {true, 376843, "Quickbar"},
    {false, 373310, "Quickslot 1"},
    {false, 373311, "Quickslot 2"},
    {false, 373312, "Quickslot 3"},
    {false, 373313, "Quickslot 4"},
    {false, 373314, "Quickslot 5"},
    {false, 373315, "Quickslot 6"},
    {false, 373316, "Quickslot 7"},
    {false, 373317, "Quickslot 8"},
    {false, 373318, "Quickslot 9"},
    {false, 373319, "Quickslot 10"},
    {true, 376844, "Camera Controls"},
    {false, 373322, "Pan camera up"},
    {false, 373323, "Pan camera down"},
    {false, 373324, "Pan camera left"},
    {false, 373325, "Pan camera right"},
    {false, 373330, "Move camera left"},
    {false, 373331, "Move camera right"},
    {false, 373332, "Pan camera"},
    {false, 376594, "Zoom in"},
    {false, 376595, "Zoom out"},
    {true, 376845, "Player Controls"},
    {false, 373326, "Move forward"},
    {false, 373327, "Move backward"},
    {false, 373328, "Move left"},
    {false, 373329, "Move right"},
    {false, 390806, "Toggle run / walk"},
    {false, 373295, "Swap weapon sets"},
    {true, 376846, "Menus"},
    {false, 373296, "Character Record"},
    {false, 373297, "Journal"},
    {false, 373298, "Inventory"},
    {false, 373299, "Skills"},
    {false, 373300, "Spells & Talents"},
    {false, 373302, "Map"},
    {false, 373303, "World Map"},
    {false, 373304, "Main Menu"},
    {false, 373305, "Tactics"},
    {true, 376847, "Miscellaneous"},
    {false, 373306, "Pause"},
    {false, 383016, "Hold position / move freely"},
    {false, 373309, "Highlight useable objects"},
    {false, 373307, "Quick save"},
    {false, 373308, "Quick load"},
    {false, 373320, "Screenshot"},
    {false, 373321, "Hide main interface"},
};
constexpr std::size_t kKeyRowCount = sizeof(kKeyRows) / sizeof(kKeyRows[0]);

// Default bindings extracted from Input::SetDefaultKeyBindings (DAO 1.05
// DirectInput scan codes converted to their displayed key names).
constexpr const char* kDefaultKeys[][2] = {
    {"=", "Ctrl + A"},
    {"F1", ""},
    {"F2", ""},
    {"F3", ""},
    {"F4", ""},
    {"Shift + F1", ""},
    {"Shift + F2", ""},
    {"Shift + F3", ""},
    {"Shift + F4", ""},
    {"1", ""},
    {"2", ""},
    {"3", ""},
    {"4", ""},
    {"5", ""},
    {"6", ""},
    {"7", ""},
    {"8", ""},
    {"9", ""},
    {"0", ""},
    {"Up", ""},
    {"Down", ""},
    {"Left", ""},
    {"Right", ""},
    {"A", "Shift + A"},
    {"D", "Shift + D"},
    {"MMB", ""},
    {"Wheel Up", "PgDn"},
    {"Wheel Down", "PgUp"},
    {"W", ""},
    {"S", ""},
    {"Q", ""},
    {"E", ""},
    {"Numpad/", ""},
    {"/", ""},
    {"C", ""},
    {"J", ""},
    {"I", ""},
    {"K", ""},
    {"P", ""},
    {"M", ""},
    {"N", ""},
    {"Esc", ""},
    {"\\", ""},
    {"Space", ""},
    {"H", ""},
    {"Tab", ""},
    {"F5", ""},
    {"F9", ""},
    {"PrintScreen", ""},
    {"V", ""},
};

std::string clean_text(std::string value) {
  while (!value.empty() &&
         (value.back() == '\0' || value.back() == '\r' || value.back() == '\n' ||
          value.back() == ' ')) {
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

std::string localize(const std::function<std::string(std::uint32_t, std::string_view)>& fn,
                     std::uint32_t strref, std::string_view fallback) {
  if (!fn) {
    return clean_text(std::string(fallback));
  }
  return clean_text(fn(strref, fallback));
}

std::unique_ptr<FontFace> load_serif_face(
    int pixel_height, const std::filesystem::path& directory,
    bool body_text = false) {
  const std::array<std::pair<std::string, bool>, 2> bundled = {
      std::make_pair("nogard.ttf", false), std::make_pair("nogard_text.ttf", true)};
  for (const auto& [name, is_body] : bundled) {
    if (is_body != body_text) continue;
    const std::filesystem::path candidate = directory / name;
    if (std::filesystem::exists(candidate)) {
      if (auto face = FontFace::load(candidate.string(), pixel_height)) {
        return face;
      }
    }
  }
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

struct OptionsImage {
  std::vector<std::uint8_t> rgba;
  int width = 0;
  int height = 0;
  mutable std::unique_ptr<render::Texture> gpu;

  [[nodiscard]] bool valid() const {
    return width > 0 && height > 0 &&
           (!rgba.empty() || (gpu != nullptr && !gpu->rgba.empty()));
  }

  [[nodiscard]] const std::uint8_t* data() const {
    if (gpu != nullptr && !gpu->rgba.empty()) {
      return gpu->rgba.data();
    }
    return rgba.data();
  }

  /// Moves the CPU pixels into a GPU-ready Texture on first use.
  [[nodiscard]] const render::Texture* ensure_gpu() const {
    if (gpu == nullptr && !rgba.empty() && width > 0 && height > 0) {
      auto texture = std::make_unique<render::Texture>();
      texture->width = width;
      texture->height = height;
      texture->mipmaps = false;
      texture->rgba = std::move(rgba);
      gpu = std::move(texture);
    }
    return gpu.get();
  }
};

OptionsImage read_image(const std::filesystem::path& directory, const std::string& name) {
  OptionsImage image;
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
               std::string_view text, int pen_x, int baseline, const std::uint8_t colour[4],
               double opacity = 1.0) {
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
                    baseline - metric.bearing_y + row, colour, coverage / 255.0 * opacity);
      }
    }
    pen += metric.advance;
  }
}

void draw_text_right(std::vector<std::uint8_t>& canvas, int width, int height,
                     const FontFace& face, std::string_view text, int right_x, int baseline,
                     const std::uint8_t colour[4], double opacity = 1.0) {
  const int text_width = face.text_width(text);
  draw_text(canvas, width, height, face, text, right_x - text_width, baseline, colour,
            opacity);
}

void draw_text_centered(std::vector<std::uint8_t>& canvas, int width, int height,
                        const FontFace& face, std::string_view text, int center_x,
                        int baseline, const std::uint8_t colour[4],
                        double opacity = 1.0) {
  const int text_width = face.text_width(text);
  draw_text(canvas, width, height, face, text, center_x - text_width / 2, baseline, colour,
            opacity);
}

// ---- option value accessors -------------------------------------------------

[[nodiscard]] bool get_bool(const OptionsSettings& s, OptionField field) {
  switch (field) {
    case OptionField::ShowGore:
      return s.show_gore;
    case OptionField::AutoPause:
      return s.auto_pause_combat;
    case OptionField::AutoSave:
      return s.auto_save;
    case OptionField::LootShimmer:
      return s.loot_shimmer;
    case OptionField::PartyDamage:
      return s.show_party_damage_numbers;
    case OptionField::HostileDamage:
      return s.show_hostile_damage_numbers;
    case OptionField::SpecialFloaties:
      return s.show_special_move_floaties;
    case OptionField::ShowTutorials:
      return s.show_tutorials;
    case OptionField::InvertX:
      return s.invert_x_axis;
    case OptionField::InvertY:
      return s.invert_y_axis;
    case OptionField::SwapMouseButtons:
      return s.swap_mouse_buttons;
    case OptionField::DisableSfx:
      return s.sfx_disabled;
    case OptionField::DisableMusic:
      return s.music_disabled;
    case OptionField::DisableDialog:
      return s.dialog_disabled;
    case OptionField::UseStereo:
      return s.use_stereo_sound;
    case OptionField::FullScreen:
      return s.fullscreen;
    case OptionField::VSync:
      return s.use_vsync;
    case OptionField::FrameBufferFx:
      return s.enable_framebuffer_effects;
    case OptionField::OnlineTelemetry:
      return s.enable_online_telemetry;
    case OptionField::AutoDownloadOldEntitlements:
      return s.auto_download_old_entitlements;
    case OptionField::AutoScreenshots:
      return s.auto_screenshots;
    case OptionField::AutoScreenshotsNotification:
      return s.auto_screenshots_notification;
    case OptionField::UploadScreenshot:
      return s.auto_upload_screenshot;
    case OptionField::UploadProfile:
      return s.auto_upload_profile;
    default:
      return false;
  }
}

void set_bool(OptionsSettings& s, OptionField field, bool value) {
  switch (field) {
    case OptionField::ShowGore:
      s.show_gore = value;
      break;
    case OptionField::AutoPause:
      s.auto_pause_combat = value;
      break;
    case OptionField::AutoSave:
      s.auto_save = value;
      break;
    case OptionField::LootShimmer:
      s.loot_shimmer = value;
      break;
    case OptionField::PartyDamage:
      s.show_party_damage_numbers = value;
      break;
    case OptionField::HostileDamage:
      s.show_hostile_damage_numbers = value;
      break;
    case OptionField::SpecialFloaties:
      s.show_special_move_floaties = value;
      break;
    case OptionField::ShowTutorials:
      s.show_tutorials = value;
      break;
    case OptionField::InvertX:
      s.invert_x_axis = value;
      break;
    case OptionField::InvertY:
      s.invert_y_axis = value;
      break;
    case OptionField::SwapMouseButtons:
      s.swap_mouse_buttons = value;
      break;
    case OptionField::DisableSfx:
      s.sfx_disabled = value;
      break;
    case OptionField::DisableMusic:
      s.music_disabled = value;
      break;
    case OptionField::DisableDialog:
      s.dialog_disabled = value;
      break;
    case OptionField::UseStereo:
      s.use_stereo_sound = value;
      break;
    case OptionField::FullScreen:
      s.fullscreen = value;
      break;
    case OptionField::VSync:
      s.use_vsync = value;
      break;
    case OptionField::FrameBufferFx:
      s.enable_framebuffer_effects = value;
      break;
    case OptionField::OnlineTelemetry:
      s.enable_online_telemetry = value;
      break;
    case OptionField::AutoDownloadOldEntitlements:
      s.auto_download_old_entitlements = value;
      break;
    case OptionField::AutoScreenshots:
      s.auto_screenshots = value;
      if (!value) {
        s.auto_screenshots_notification = false;
      }
      break;
    case OptionField::AutoScreenshotsNotification:
      s.auto_screenshots_notification = value;
      break;
    case OptionField::UploadScreenshot:
      s.auto_upload_screenshot = value;
      break;
    case OptionField::UploadProfile:
      s.auto_upload_profile = value;
      break;
    default:
      break;
  }
}

[[nodiscard]] int get_int(const OptionsSettings& s, OptionField field) {
  switch (field) {
    case OptionField::Difficulty:
      return s.difficulty_level;
    case OptionField::PlotAssist:
      return s.plot_assist;
    case OptionField::Subtitles:
      return s.subtitles_level;
    case OptionField::Resolution:
      return s.resolution_index;
    case OptionField::TextureQuality:
      return s.texture_quality;
    case OptionField::GraphicsDetail:
      return s.graphics_detail;
    case OptionField::AntiAliasing:
      return s.antialiasing_index;
    default:
      return 0;
  }
}

void set_int(OptionsSettings& s, OptionField field, int value) {
  switch (field) {
    case OptionField::Difficulty:
      s.difficulty_level = value;
      break;
    case OptionField::PlotAssist:
      s.plot_assist = value;
      break;
    case OptionField::Subtitles:
      s.subtitles_level = value;
      break;
    case OptionField::Resolution:
      s.resolution_index = value;
      break;
    case OptionField::TextureQuality:
      s.texture_quality = value;
      break;
    case OptionField::GraphicsDetail:
      s.graphics_detail = value;
      break;
    case OptionField::AntiAliasing:
      s.antialiasing_index = value;
      break;
    default:
      break;
  }
}

[[nodiscard]] float get_float(const OptionsSettings& s, OptionField field) {
  switch (field) {
    case OptionField::MouseSensitivity:
      return s.mouse_sensitivity;
    case OptionField::ZoomSensitivity:
      return s.mouse_zoom_sensitivity;
    case OptionField::SfxVolume:
      return s.sfx_volume;
    case OptionField::DialogVolume:
      return s.dialog_volume;
    case OptionField::MusicVolume:
      return s.music_volume;
    case OptionField::Gamma:
      return s.gamma;
    default:
      return 0.0F;
  }
}

void set_float(OptionsSettings& s, OptionField field, float value) {
  switch (field) {
    case OptionField::MouseSensitivity:
      s.mouse_sensitivity = value;
      break;
    case OptionField::ZoomSensitivity:
      s.mouse_zoom_sensitivity = value;
      break;
    case OptionField::SfxVolume:
      s.sfx_volume = value;
      break;
    case OptionField::DialogVolume:
      s.dialog_volume = value;
      break;
    case OptionField::MusicVolume:
      s.music_volume = value;
      break;
    case OptionField::Gamma:
      s.gamma = value;
      break;
    default:
      break;
  }
}

[[nodiscard]] double slider_min(OptionField field) {
  switch (field) {
    case OptionField::MouseSensitivity:
      return 0.0;
    case OptionField::ZoomSensitivity:
      return 1.0;
    case OptionField::SfxVolume:
    case OptionField::DialogVolume:
    case OptionField::MusicVolume:
      return 0.0;
    case OptionField::Gamma:
      return 0.0;
    default:
      return 0.0;
  }
}

[[nodiscard]] double slider_max(OptionField field) {
  switch (field) {
    case OptionField::MouseSensitivity:
      return 2.5;
    case OptionField::ZoomSensitivity:
      return 3.0;
    case OptionField::SfxVolume:
    case OptionField::DialogVolume:
    case OptionField::MusicVolume:
      return 10.0;
    case OptionField::Gamma:
      return 1.0;
    default:
      return 1.0;
  }
}

std::vector<std::string> value_labels(
    OptionField field,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_fn) {
  std::vector<std::string> labels;
  switch (field) {
    case OptionField::Difficulty:
      labels.push_back(localize(localize_fn, 371126, "Easy"));
      labels.push_back(localize(localize_fn, 371127, "Normal"));
      labels.push_back(localize(localize_fn, 371128, "Hard"));
      labels.push_back(localize(localize_fn, 397737, "Nightmare"));
      break;
    case OptionField::PlotAssist:
      labels.push_back(localize(localize_fn, 325617, "Off"));
      labels.push_back(
          localize(localize_fn, 363764, "Show plot helpers in explored areas only"));
      labels.push_back(localize(localize_fn, 363765, "Show plot helpers in all areas"));
      break;
    case OptionField::Subtitles:
      labels.push_back(localize(localize_fn, 325584, "No subtitles"));
      labels.push_back(localize(localize_fn, 325585, "Conversations only"));
      labels.push_back(
          localize(localize_fn, 325586, "Conversations and ambient dialogue"));
      break;
    case OptionField::Resolution:
      labels = options_resolution_choices();
      break;
    case OptionField::TextureQuality:
      labels.push_back(localize(localize_fn, 325487, "Low"));
      labels.push_back(localize(localize_fn, 325490, "Medium"));
      labels.push_back(localize(localize_fn, 325486, "High"));
      break;
    case OptionField::GraphicsDetail:
      labels.push_back(localize(localize_fn, 325487, "Low"));
      labels.push_back(localize(localize_fn, 325490, "Medium"));
      labels.push_back(localize(localize_fn, 325486, "High"));
      labels.push_back(localize(localize_fn, 325485, "Very High"));
      break;
    case OptionField::AntiAliasing: {
      const std::string pattern = localize(localize_fn, 398797, "<arg1/>x");
      labels.push_back(localize(localize_fn, 325617, "Off"));
      for (int samples : {2, 4, 8}) {
        std::string text = pattern;
        const auto marker = text.find("<arg1/>");
        if (marker != std::string::npos) {
          text.replace(marker, 7, std::to_string(samples));
        } else if (text.find('?') != std::string::npos) {
          text.replace(text.find('?'), 1, std::to_string(samples));
        } else {
          text = std::to_string(samples) + "x";
        }
        labels.push_back(text);
      }
      break;
    }
    default:
      break;
  }
  return labels;
}

[[nodiscard]] int value_index(const OptionsSettings& settings, OptionField field,
                              std::size_t count) {
  if (count == 0) {
    return 0;
  }
  const int value = get_int(settings, field);
  return std::clamp(value, 0, static_cast<int>(count) - 1);
}

std::string format_float(float value) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.2f", value);
  return buffer;
}

std::string control_value_text(
    const OptionsSettings& settings, const ControlDef& def,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_fn) {
  if (def.kind == ControlKind::Picker) {
    const auto labels = value_labels(def.field, localize_fn);
    return labels.empty() ? std::string()
                          : labels[static_cast<std::size_t>(
                                value_index(settings, def.field, labels.size()))];
  }
  if (def.kind == ControlKind::Slider) {
    return format_float(get_float(settings, def.field));
  }
  if (def.kind == ControlKind::SliderPicker) {
    const auto labels = value_labels(def.field, localize_fn);
    return labels.empty() ? std::string()
                          : labels[static_cast<std::size_t>(
                                value_index(settings, def.field, labels.size()))];
  }
  return {};
}

[[nodiscard]] double slider_fraction(const OptionsSettings& settings, OptionField field) {
  const double minimum = slider_min(field);
  const double maximum = slider_max(field);
  if (maximum <= minimum) {
    return 0.0;
  }
  return std::clamp((get_float(settings, field) - minimum) / (maximum - minimum), 0.0, 1.0);
}

std::string localized_key_row(std::size_t row,
                              const std::function<std::string(std::uint32_t, std::string_view)>&
                                  localize_fn) {
  return localize(localize_fn, kKeyRows[row].strref, kKeyRows[row].fallback);
}

[[nodiscard]] int row_total_height() {
  int total = 0;
  for (std::size_t index = 0; index < kKeyRowCount; ++index) {
    total += kKeyRows[index].header ? kKeyRowHeaderHeight : kKeyRowActionHeight;
  }
  return total;
}

[[nodiscard]] int max_key_scroll() {
  return std::max(0, row_total_height() - static_cast<int>(kKeyViewportH));
}

// ---- ini persistence --------------------------------------------------------

[[nodiscard]] std::filesystem::path options_ini_path(const std::filesystem::path& docs) {
  return docs / "Settings" / "DragonAge.ini";
}

std::string trim(std::string value) {
  while (!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' ' ||
                            value.back() == '\t')) {
    value.pop_back();
  }
  std::size_t start = 0;
  while (start < value.size() && (value[start] == ' ' || value[start] == '\t')) {
    ++start;
  }
  return value.substr(start);
}

using IniMap = std::map<std::string, std::string>;

void load_ini(const std::filesystem::path& path, IniMap& values) {
  std::ifstream handle(path);
  if (!handle) {
    return;
  }
  std::string section;
  std::string line;
  while (std::getline(handle, line)) {
    line = trim(line);
    if (line.empty() || line[0] == ';' || line[0] == '#') {
      continue;
    }
    if (line.front() == '[' && line.back() == ']') {
      section = line.substr(1, line.size() - 2);
      continue;
    }
    const auto equals = line.find('=');
    if (equals == std::string::npos) {
      continue;
    }
    values[section + "." + trim(line.substr(0, equals))] = trim(line.substr(equals + 1));
  }
}

bool ini_bool(const IniMap& values, const std::string& key, bool fallback) {
  const auto found = values.find(key);
  if (found == values.end()) {
    return fallback;
  }
  const std::string text = found->second;
  return text == "1" || text == "true" || text == "True" || text == "TRUE";
}

int ini_int(const IniMap& values, const std::string& key, int fallback) {
  const auto found = values.find(key);
  if (found == values.end()) {
    return fallback;
  }
  try {
    return std::stoi(found->second);
  } catch (...) {
    return fallback;
  }
}

float ini_float(const IniMap& values, const std::string& key, float fallback) {
  const auto found = values.find(key);
  if (found == values.end()) {
    return fallback;
  }
  try {
    return std::stof(found->second);
  } catch (...) {
    return fallback;
  }
}

}  // namespace

std::vector<OptionsKeyBinding> default_options_key_bindings() {
  std::vector<OptionsKeyBinding> bindings;
  constexpr std::size_t count = sizeof(kDefaultKeys) / sizeof(kDefaultKeys[0]);
  bindings.reserve(count);
  for (const auto& entry : kDefaultKeys) {
    bindings.push_back(OptionsKeyBinding{entry[0], entry[1]});
  }
  return bindings;
}

std::vector<std::string> options_resolution_choices() {
  return {"1024x768", "1280x720", "1280x1024", "1366x768",
          "1600x900", "1920x1080", "2560x1440", "3840x2160"};
}

OptionsVideoMode options_resolution_mode(int index) {
  static constexpr OptionsVideoMode kModes[] = {
      {1024, 768},  {1280, 720},  {1280, 1024}, {1366, 768},
      {1600, 900},  {1920, 1080}, {2560, 1440}, {3840, 2160}};
  constexpr int count = static_cast<int>(sizeof(kModes) / sizeof(kModes[0]));
  if (index < 0 || index >= count) {
    return {};
  }
  return kModes[index];
}

int options_resolution_index_for_size(int width, int height) {
  const auto choices = options_resolution_choices();
  for (std::size_t index = 0; index < choices.size(); ++index) {
    const auto mode = options_resolution_mode(static_cast<int>(index));
    if (mode.width == width && mode.height == height) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

bool load_options_settings(const std::filesystem::path& documents_root,
                           OptionsSettings& settings) {
  if (documents_root.empty()) {
    return false;
  }
  IniMap values;
  load_ini(options_ini_path(documents_root), values);
  if (values.empty()) {
    return false;
  }
  const OptionsSettings d;
  settings.difficulty_level =
      ini_int(values, "GameOptions.DifficultyLevel", d.difficulty_level);
  settings.plot_assist = ini_int(values, "GameOptions.PlotAssist", d.plot_assist);
  settings.show_gore = ini_bool(values, "GameOptions.ShowGore", d.show_gore);
  settings.show_tutorials = ini_bool(values, "GameOptions.ShowTutorials", d.show_tutorials);
  settings.auto_pause_combat =
      ini_bool(values, "GameOptions.AutoPauseCombat", d.auto_pause_combat);
  settings.auto_save = ini_bool(values, "GameOptions.AutoSave", d.auto_save);
  settings.loot_shimmer = ini_bool(values, "GameOptions.LootShimmer", d.loot_shimmer);
  settings.subtitles_level =
      ini_int(values, "GameOptions.SubtitlesLevel", d.subtitles_level);
  settings.show_party_damage_numbers = ini_bool(
      values, "GameOptions.ShowPartyDamageNumbers", d.show_party_damage_numbers);
  settings.show_hostile_damage_numbers = ini_bool(
      values, "GameOptions.ShowHostileDamageNumbers", d.show_hostile_damage_numbers);
  settings.show_special_move_floaties = ini_bool(
      values, "GameOptions.ShowSpecialMoveFloaties", d.show_special_move_floaties);

  settings.mouse_sensitivity =
      ini_float(values, "ControlOptions.MouseSensitivity", d.mouse_sensitivity);
  settings.mouse_zoom_sensitivity =
      ini_float(values, "ControlOptions.MouseZoomSensitivity", d.mouse_zoom_sensitivity);
  settings.invert_x_axis =
      ini_bool(values, "ControlOptions.InvertXAxis", d.invert_x_axis);
  settings.invert_y_axis =
      ini_bool(values, "ControlOptions.InvertYAxis", d.invert_y_axis);
  settings.swap_mouse_buttons =
      ini_bool(values, "ControlOptions.SwapMouseButtons", d.swap_mouse_buttons);

  settings.sfx_disabled = ini_bool(values, "AudioOptions.SFXDisabled", d.sfx_disabled);
  settings.music_disabled = ini_bool(values, "AudioOptions.MusicDisabled", d.music_disabled);
  settings.dialog_disabled = ini_bool(values, "AudioOptions.DialogDisabled", d.dialog_disabled);
  settings.use_stereo_sound =
      ini_bool(values, "AudioOptions.UseStereoSound", d.use_stereo_sound);
  settings.sfx_volume = ini_float(values, "AudioOptions.SoundFXVolume", d.sfx_volume);
  settings.dialog_volume = ini_float(values, "AudioOptions.DialogVolume", d.dialog_volume);
  settings.music_volume = ini_float(values, "AudioOptions.MusicVolume", d.music_volume);

  settings.fullscreen = ini_bool(values, "VideoOptions.FullScreen", d.fullscreen);
  const std::string resolution_key = "VideoOptions.Resolution";
  if (const auto found = values.find(resolution_key); found != values.end()) {
    const auto choices = options_resolution_choices();
    for (std::size_t index = 0; index < choices.size(); ++index) {
      if (choices[index] == found->second) {
        settings.resolution_index = static_cast<int>(index);
        break;
      }
    }
  }
  const int width = ini_int(values, "VideoOptions.ResolutionWidth", 0);
  const int height = ini_int(values, "VideoOptions.ResolutionHeight", 0);
  if (!values.count(resolution_key) && width > 0 && height > 0) {
    const std::string text = std::to_string(width) + "x" + std::to_string(height);
    const auto choices = options_resolution_choices();
    for (std::size_t index = 0; index < choices.size(); ++index) {
      if (choices[index] == text) {
        settings.resolution_index = static_cast<int>(index);
        break;
      }
    }
  }
  settings.use_vsync = ini_bool(values, "VideoOptions.UseVSync", d.use_vsync);
  settings.gamma = ini_float(values, "VideoOptions.Gamma", d.gamma);
  settings.texture_quality = ini_int(values, "VideoOptions.TexturePack", d.texture_quality);
  settings.graphics_detail =
      ini_int(values, "VideoOptions.GraphicsDetailLevel", d.graphics_detail);
  settings.enable_framebuffer_effects = ini_bool(
      values, "VideoOptions.EnableFrameBufferEffects", d.enable_framebuffer_effects);
  settings.antialiasing_index =
      ini_int(values, "VideoOptions.AntialiasIndex", d.antialiasing_index);

  settings.enable_online_telemetry = ini_bool(
      values, "OnlineOptions.EnableOnlineTelemetry", d.enable_online_telemetry);
  settings.auto_download_old_entitlements = ini_bool(
      values, "OnlineOptions.AutoDownloadOldEntitlements", d.auto_download_old_entitlements);
  settings.auto_screenshots =
      ini_bool(values, "OnlineOptions.AutoScreenshots", d.auto_screenshots);
  settings.auto_screenshots_notification = ini_bool(
      values, "OnlineOptions.AutoScreenshotsNotification", d.auto_screenshots_notification);
  settings.auto_upload_screenshot =
      ini_bool(values, "OnlineOptions.AutoUploadScreenshot", d.auto_upload_screenshot);
  settings.auto_upload_profile =
      ini_bool(values, "OnlineOptions.AutoUploadProfile", d.auto_upload_profile);
  return true;
}

bool save_options_settings(const std::filesystem::path& documents_root,
                           const OptionsSettings& settings) {
  if (documents_root.empty()) {
    return false;
  }
  const std::filesystem::path path = options_ini_path(documents_root);
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  std::ofstream handle(path, std::ios::binary | std::ios::trunc);
  if (!handle) {
    return false;
  }
  const auto flag = [](bool value) { return value ? "1" : "0"; };
  const auto number = [](float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.6g", static_cast<double>(value));
    return std::string(buffer);
  };
  const auto resolutions = options_resolution_choices();
  const std::string resolution =
      resolutions[static_cast<std::size_t>(std::clamp(
          settings.resolution_index, 0, static_cast<int>(resolutions.size()) - 1))];
  const auto x_pos = resolution.find('x');
  const int resolution_width =
      x_pos == std::string::npos ? 0 : std::atoi(resolution.substr(0, x_pos).c_str());
  const int resolution_height =
      x_pos == std::string::npos ? 0 : std::atoi(resolution.substr(x_pos + 1).c_str());

  handle << "[GameOptions]\n"
         << "DifficultyLevel=" << settings.difficulty_level << "\n"
         << "SubtitlesLevel=" << settings.subtitles_level << "\n"
         << "ShowGore=" << flag(settings.show_gore) << "\n"
         << "ShowTutorials=" << flag(settings.show_tutorials) << "\n"
         << "PlotAssist=" << settings.plot_assist << "\n"
         << "AutoPauseCombat=" << flag(settings.auto_pause_combat) << "\n"
         << "AutoSave=" << flag(settings.auto_save) << "\n"
         << "LootShimmer=" << flag(settings.loot_shimmer) << "\n"
         << "ShowPartyDamageNumbers=" << flag(settings.show_party_damage_numbers) << "\n"
         << "ShowHostileDamageNumbers=" << flag(settings.show_hostile_damage_numbers) << "\n"
         << "ShowSpecialMoveFloaties=" << flag(settings.show_special_move_floaties) << "\n"
         << "\n[OnlineOptions]\n"
         << "EnableOnlineTelemetry=" << flag(settings.enable_online_telemetry) << "\n"
         << "AutoDownloadOldEntitlements=" << flag(settings.auto_download_old_entitlements)
         << "\n"
         << "AutoScreenshots=" << flag(settings.auto_screenshots) << "\n"
         << "AutoScreenshotsNotification=" << flag(settings.auto_screenshots_notification)
         << "\n"
         << "AutoUploadScreenshot=" << flag(settings.auto_upload_screenshot) << "\n"
         << "AutoUploadProfile=" << flag(settings.auto_upload_profile) << "\n"
         << "\n[ControlOptions]\n"
         << "InvertXAxis=" << flag(settings.invert_x_axis) << "\n"
         << "InvertYAxis=" << flag(settings.invert_y_axis) << "\n"
         << "SwapMouseButtons=" << flag(settings.swap_mouse_buttons) << "\n"
         << "MouseSensitivity=" << number(settings.mouse_sensitivity) << "\n"
         << "MouseZoomSensitivity=" << number(settings.mouse_zoom_sensitivity) << "\n"
         << "\n[AudioOptions]\n"
         << "SFXDisabled=" << flag(settings.sfx_disabled) << "\n"
         << "MusicDisabled=" << flag(settings.music_disabled) << "\n"
         << "DialogDisabled=" << flag(settings.dialog_disabled) << "\n"
         << "UseStereoSound=" << flag(settings.use_stereo_sound) << "\n"
         << "SoundFXVolume=" << number(settings.sfx_volume) << "\n"
         << "DialogVolume=" << number(settings.dialog_volume) << "\n"
         << "MusicVolume=" << number(settings.music_volume) << "\n"
         << "\n[VideoOptions]\n"
         << "FullScreen=" << flag(settings.fullscreen) << "\n"
         << "Resolution=" << resolution << "\n"
         << "ResolutionWidth=" << resolution_width << "\n"
         << "ResolutionHeight=" << resolution_height << "\n"
         << "UseVSync=" << flag(settings.use_vsync) << "\n"
         << "Gamma=" << number(settings.gamma) << "\n"
         << "TexturePack=" << settings.texture_quality << "\n"
         << "GraphicsDetailLevel=" << settings.graphics_detail << "\n"
         << "EnableFrameBufferEffects=" << flag(settings.enable_framebuffer_effects) << "\n"
         << "AntialiasIndex=" << settings.antialiasing_index << "\n";
  return static_cast<bool>(handle);
}

// ---- OptionsMenuState --------------------------------------------------------

void OptionsMenuState::open(const OptionsSettings& current) {
  tab = OptionsTab::Game;
  keyboard_nav = false;
  settings = current;
  initial = current;
  key_bindings = default_options_key_bindings();
  initial_key_bindings = key_bindings;
  reset_hover();
  key_scroll = 0;
  remap_action = -1;
  remap_column = 0;
}

void OptionsMenuState::reset_hover() {
  hover_tab = -1;
  hover_button = -1;
  hover_control = -1;
  active_slider = -1;
  dragged_slider = -1;
  open_picker = -1;
  picker_hover = -1;
  hover_key_action = -1;
  hover_key_column = -1;
}

void OptionsMenuState::select_tab(int index) {
  if (index < 0 || index >= static_cast<int>(kOptionsTabCount)) {
    return;
  }
  tab = static_cast<OptionsTab>(index);
  hover_control = -1;
  active_slider = -1;
  dragged_slider = -1;
  open_picker = -1;
  picker_hover = -1;
  hover_key_action = -1;
  hover_key_column = -1;
  remap_action = -1;
  key_scroll = 0;
}

void OptionsMenuState::close_picker() {
  open_picker = -1;
  picker_hover = -1;
}

bool OptionsMenuState::control_enabled(int control) const {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr) {
    return false;
  }
  switch (def->field) {
    case OptionField::SfxVolume:
      return !settings.sfx_disabled;
    case OptionField::DialogVolume:
      return !settings.dialog_disabled;
    case OptionField::MusicVolume:
      return !settings.music_disabled;
    case OptionField::Gamma:
      return settings.fullscreen;
    case OptionField::AutoScreenshotsNotification:
      return settings.auto_screenshots;
    default:
      return true;
  }
}

void OptionsMenuState::toggle_control(int control) {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr || def->kind != ControlKind::Toggle || !control_enabled(control)) {
    return;
  }
  set_bool(settings, def->field, !get_bool(settings, def->field));
}

int OptionsMenuState::picker_value(int control) const {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr) {
    return 0;
  }
  const auto labels = value_labels(def->field, {});
  if (def->kind == ControlKind::Picker || def->kind == ControlKind::SliderPicker) {
    const int count = static_cast<int>(labels.size());
    if (def->field == OptionField::Resolution) {
      return settings.resolution_index;
    }
    return count > 0 ? std::clamp(get_int(settings, def->field), 0, count - 1) : 0;
  }
  return 0;
}

void OptionsMenuState::click_control(int control, int part) {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr) {
    return;
  }
  if (!control_enabled(control)) {
    return;
  }
  if (def->kind == ControlKind::Toggle) {
    toggle_control(control);
    return;
  }
  if (def->kind == ControlKind::Picker) {
    if (open_picker == control) {
      close_picker();
    } else {
      open_picker = control;
      picker_hover = picker_value(control);
      active_slider = -1;
      dragged_slider = -1;
    }
    return;
  }
  if (part == 1) {
    step_slider(control, -1);
  } else if (part == 2) {
    step_slider(control, 1);
  } else {
    dragged_slider = control;
    active_slider = control;
  }
  hover_control = control;
}

void OptionsMenuState::pick_picker(int control, int entry) {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr || def->kind != ControlKind::Picker || !control_enabled(control)) {
    return;
  }
  const auto labels = value_labels(def->field, {});
  if (entry < 0 || static_cast<std::size_t>(entry) >= labels.size()) {
    return;
  }
  set_int(settings, def->field, entry);
  open_picker = -1;
  picker_hover = -1;
}

void OptionsMenuState::step_slider(int control, int direction) {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr || !control_enabled(control) || direction == 0) {
    return;
  }
  if (def->kind == ControlKind::SliderPicker) {
    const auto labels = value_labels(def->field, {});
    const int count = static_cast<int>(labels.size());
    if (count <= 0) {
      return;
    }
    const int current = std::clamp(get_int(settings, def->field), 0, count - 1);
    set_int(settings, def->field, std::clamp(current + (direction > 0 ? 1 : -1), 0, count - 1));
    return;
  }
  if (def->kind != ControlKind::Slider) {
    return;
  }
  const double minimum = slider_min(def->field);
  const double maximum = slider_max(def->field);
  const double step = (maximum - minimum) * 0.1;
  const double current = static_cast<double>(get_float(settings, def->field));
  const double next = std::clamp(current + step * (direction > 0 ? 1.0 : -1.0), minimum, maximum);
  set_float(settings, def->field, static_cast<float>(next));
}

void OptionsMenuState::set_slider_percent(int control, double percent) {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr || !control_enabled(control)) {
    return;
  }
  percent = std::clamp(percent, 0.0, 1.0);
  if (def->kind == ControlKind::SliderPicker) {
    const auto labels = value_labels(def->field, {});
    const int count = static_cast<int>(labels.size());
    if (count <= 0) {
      return;
    }
    set_int(settings, def->field,
            static_cast<int>(std::lround(percent * (count - 1))));
    return;
  }
  if (def->kind != ControlKind::Slider) {
    return;
  }
  const double minimum = slider_min(def->field);
  const double maximum = slider_max(def->field);
  set_float(settings, def->field,
            static_cast<float>(minimum + (maximum - minimum) * percent));
}

void OptionsMenuState::restore_tab_defaults() {
  const OptionsSettings d;
  switch (tab) {
    case OptionsTab::Game:
      settings.difficulty_level = d.difficulty_level;
      settings.plot_assist = d.plot_assist;
      settings.show_gore = d.show_gore;
      settings.show_tutorials = d.show_tutorials;
      settings.auto_pause_combat = d.auto_pause_combat;
      settings.auto_save = d.auto_save;
      settings.loot_shimmer = d.loot_shimmer;
      settings.subtitles_level = d.subtitles_level;
      settings.show_party_damage_numbers = d.show_party_damage_numbers;
      settings.show_hostile_damage_numbers = d.show_hostile_damage_numbers;
      settings.show_special_move_floaties = d.show_special_move_floaties;
      break;
    case OptionsTab::Controls:
      settings.mouse_sensitivity = d.mouse_sensitivity;
      settings.mouse_zoom_sensitivity = d.mouse_zoom_sensitivity;
      settings.invert_x_axis = d.invert_x_axis;
      settings.invert_y_axis = d.invert_y_axis;
      settings.swap_mouse_buttons = d.swap_mouse_buttons;
      reset_key_bindings();
      break;
    case OptionsTab::Audio:
      settings.sfx_disabled = d.sfx_disabled;
      settings.music_disabled = d.music_disabled;
      settings.dialog_disabled = d.dialog_disabled;
      settings.use_stereo_sound = d.use_stereo_sound;
      settings.sfx_volume = d.sfx_volume;
      settings.dialog_volume = d.dialog_volume;
      settings.music_volume = d.music_volume;
      break;
    case OptionsTab::Video:
      settings.fullscreen = d.fullscreen;
      settings.resolution_index = d.resolution_index;
      settings.use_vsync = d.use_vsync;
      settings.gamma = d.gamma;
      settings.texture_quality = d.texture_quality;
      settings.graphics_detail = d.graphics_detail;
      settings.enable_framebuffer_effects = d.enable_framebuffer_effects;
      settings.antialiasing_index = d.antialiasing_index;
      break;
    case OptionsTab::Online:
      settings.enable_online_telemetry = d.enable_online_telemetry;
      settings.auto_download_old_entitlements = d.auto_download_old_entitlements;
      settings.auto_screenshots = d.auto_screenshots;
      settings.auto_screenshots_notification = d.auto_screenshots_notification;
      settings.auto_upload_screenshot = d.auto_upload_screenshot;
      settings.auto_upload_profile = d.auto_upload_profile;
      break;
  }
  hover_control = -1;
  open_picker = -1;
  active_slider = -1;
  dragged_slider = -1;
  remap_action = -1;
}

void OptionsMenuState::commit_tab_defaults() { restore_tab_defaults(); }

void OptionsMenuState::cancel() {
  settings = initial;
  key_bindings = initial_key_bindings;
  reset_hover();
  remap_action = -1;
}

void OptionsMenuState::set_key_binding(int action, int column, std::string text) {
  if (action < 0 || static_cast<std::size_t>(action) >= key_bindings.size()) {
    return;
  }
  if (column == 0) {
    key_bindings[static_cast<std::size_t>(action)].primary = std::move(text);
  } else {
    key_bindings[static_cast<std::size_t>(action)].secondary = std::move(text);
  }
}

void OptionsMenuState::reset_key_bindings() {
  key_bindings = default_options_key_bindings();
  remap_action = -1;
}

void OptionsMenuState::scroll_keybindings(int delta) {
  key_scroll = std::clamp(key_scroll + delta, 0, max_key_scroll());
}

// ---- renderer -----------------------------------------------------------------

struct OptionsMenuRenderer::Impl {
  std::array<OptionsImage, kOptionsTabCount> bases;
  OptionsImage checkmark;
  OptionsImage slider_thumb;
  OptionsImage picker_row;
  OptionsImage keybind_row;
  OptionsImage keybind_header;
  std::unique_ptr<FontFace> value_face;
  std::unique_ptr<FontFace> picker_face;
  std::unique_ptr<FontFace> slider_face;
  std::unique_ptr<FontFace> key_face;
  std::unique_ptr<FontFace> key_label_face;
  std::unique_ptr<FontFace> key_header_face;
  std::filesystem::path art_directory;
  bool ready = false;

  struct StaticCache {
    int width = 0;
    int height = 0;
    int tab = -1;
    const std::vector<std::uint8_t>* backdrop = nullptr;
    int backdrop_width = 0;
    int backdrop_height = 0;
    std::vector<std::uint8_t> pixels;
    bool valid = false;
  };
  StaticCache cache;

  struct StaticLabel {
    std::uint32_t strref = 0;
    std::string fallback;
    double x = 0.0;
    double y = 0.0;
    int align = 0;
    int base_px = 13;
    std::uint8_t colour[4] = {206, 184, 116, 255};
  };
  std::array<std::vector<StaticLabel>, kOptionsTabCount> labels;
  std::map<int, std::unique_ptr<FontFace>> label_faces;
  double font_scale = 0.0;

  void load_labels(const std::filesystem::path& art_directory) {
    std::ifstream in(art_directory / "options_labels.txt");
    if (!in) {
      return;
    }
    std::string line;
    while (std::getline(in, line)) {
      if (line.empty()) {
        continue;
      }
      std::vector<std::string> parts;
      std::size_t start = 0;
      while (start <= line.size()) {
        const std::size_t pipe = line.find('|', start);
        parts.push_back(line.substr(start, pipe == std::string::npos ? std::string::npos : pipe - start));
        if (pipe == std::string::npos) {
          break;
        }
        start = pipe + 1;
      }
      if (parts.size() < 8) {
        continue;
      }
      const int tab = std::atoi(parts[0].c_str());
      if (tab < 0 || tab >= static_cast<int>(kOptionsTabCount)) {
        continue;
      }
      StaticLabel label;
      label.strref = static_cast<std::uint32_t>(std::strtoul(parts[1].c_str(), nullptr, 10));
      label.fallback = parts[2];
      label.x = std::atof(parts[3].c_str());
      label.y = std::atof(parts[4].c_str());
      label.align = std::atoi(parts[5].c_str());
      label.base_px = std::max(6, std::atoi(parts[6].c_str()));
      int r = 206;
      int g = 184;
      int b = 116;
      int a = 255;
      if (std::sscanf(parts[7].c_str(), "%d,%d,%d,%d", &r, &g, &b, &a) == 4) {
        label.colour[0] = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
        label.colour[1] = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
        label.colour[2] = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
        label.colour[3] = static_cast<std::uint8_t>(std::clamp(a, 0, 255));
      }
      labels[static_cast<std::size_t>(tab)].push_back(std::move(label));
    }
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
      // FreeType at pixel height N matches the GFX vector font's advances and
      // cap height (font32 -> nogard.ttf, font13 -> nogard_text.ttf) almost
      // exactly; verified against GFX glyph advances at base sizes 12..24.
      return std::max(8, static_cast<int>(std::lround(base * scale)));
    };
    value_face = load_serif_face(pixels(12.0), art_directory, false);
    picker_face = load_serif_face(pixels(12.0), art_directory, false);
    slider_face = load_serif_face(pixels(10.0), art_directory, true);
    key_face = load_serif_face(pixels(12.0), art_directory, true);
    key_label_face = load_serif_face(pixels(10.0), art_directory, true);
    key_header_face = load_serif_face(pixels(14.0), art_directory, false);
    label_faces.clear();
    for (const auto& tab_labels : labels) {
      for (const auto& label : tab_labels) {
        if (label_faces.find(label.base_px) == label_faces.end()) {
          label_faces[label.base_px] =
              load_serif_face(pixels(static_cast<double>(label.base_px)),
                              art_directory, false);
        }
      }
    }
  }
};

OptionsMenuRenderer::OptionsMenuRenderer(const std::filesystem::path& art_directory)
    : impl_(std::make_unique<Impl>()) {
  impl_->art_directory = art_directory;
  static constexpr const char* kBaseNames[kOptionsTabCount] = {
      "options_game", "options_controls", "options_audio", "options_video", "options_online"};
  for (std::size_t index = 0; index < kOptionsTabCount; ++index) {
    impl_->bases[index] = read_image(art_directory, kBaseNames[index]);
  }
  impl_->checkmark = read_image(art_directory, "options_checkmark");
  impl_->slider_thumb = read_image(art_directory, "options_slider_thumb");
  impl_->picker_row = read_image(art_directory, "options_picker_row");
  impl_->keybind_row = read_image(art_directory, "options_keybind_row");
  impl_->keybind_header = read_image(art_directory, "options_keybind_header");
  impl_->load_labels(art_directory);
  impl_->ready = impl_->bases[0].valid() && impl_->checkmark.valid() &&
                 impl_->slider_thumb.valid();
  impl_->ensure_font_scale(1.0);
}

OptionsMenuRenderer::~OptionsMenuRenderer() = default;
OptionsMenuRenderer::OptionsMenuRenderer(OptionsMenuRenderer&&) noexcept = default;
OptionsMenuRenderer& OptionsMenuRenderer::operator=(OptionsMenuRenderer&&) noexcept = default;

bool OptionsMenuRenderer::ready() const { return impl_ != nullptr && impl_->ready; }

void OptionsMenuRenderer::render(
    std::vector<std::uint8_t>& canvas, int width, int height, const OptionsMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_fn,
    const std::vector<std::uint8_t>* backdrop, int backdrop_width, int backdrop_height,
    bool overlay_only, double forced_scale) const {
  if (impl_ == nullptr || canvas.size() < static_cast<std::size_t>(width) * height * 4 ||
      width <= 0 || height <= 0) {
    return;
  }
  const double scale = forced_scale > 0.0 ? forced_scale
                                          : std::min(width / 1920.0, height / 1080.0);
  const int origin_x =
      overlay_only ? 0 : static_cast<int>(std::lround((width - kStageWidth * scale) / 2.0));
  const int origin_y =
      overlay_only ? 0 : static_cast<int>(std::lround((height - kStageHeight * scale) / 2.0));
  impl_->ensure_font_scale(scale);
  const auto px = [&](double x) { return origin_x + static_cast<int>(std::lround(x * scale)); };
  const auto py = [&](double y) { return origin_y + static_cast<int>(std::lround(y * scale)); };
  const auto ps = [&](double value) {
    return std::max(1, static_cast<int>(std::lround(value * scale)));
  };

  const std::size_t canvas_bytes = static_cast<std::size_t>(width) * height * 4;
  const int tab_index = static_cast<int>(state.tab);
  if (!overlay_only) {
    auto& cache = impl_->cache;
    const bool cache_matches = cache.valid && cache.width == width && cache.height == height &&
                               cache.tab == tab_index && cache.backdrop == backdrop &&
                               cache.backdrop_width == backdrop_width &&
                               cache.backdrop_height == backdrop_height &&
                               cache.pixels.size() == canvas_bytes;
    if (!cache_matches) {
      cache.pixels.assign(canvas_bytes, 0);
      if (backdrop != nullptr && backdrop_width > 0 && backdrop_height > 0 &&
          backdrop->size() >=
              static_cast<std::size_t>(backdrop_width) * backdrop_height * 4) {
        blit_image(cache.pixels, width, height, 0, 0, width, height, backdrop->data(),
                   backdrop_width, backdrop_height);
        fill_black_scrim(cache.pixels, width, height, 51, false);
      } else {
        fill_black_scrim(cache.pixels, width, height, 51, true);
      }
      const auto& base = impl_->bases[static_cast<std::size_t>(state.tab)];
      if (base.valid()) {
        blit_image(cache.pixels, width, height, px(0), py(0), ps(kStageWidth),
                   ps(kStageHeight), base.data(), base.width, base.height);
      }
      cache.width = width;
      cache.height = height;
      cache.tab = tab_index;
      cache.backdrop = backdrop;
      cache.backdrop_width = backdrop_width;
      cache.backdrop_height = backdrop_height;
      cache.valid = true;
    }
    std::memcpy(canvas.data(), cache.pixels.data(), canvas_bytes);
  }

  // Static labels hidden from the baked GFX chrome, rendered with FreeType at
  // the current resolution so they stay sharp at 4K.
  const auto& static_labels = impl_->labels[static_cast<std::size_t>(state.tab)];
  for (const auto& label : static_labels) {
    const auto fit = impl_->label_faces.find(label.base_px);
    if (fit == impl_->label_faces.end() || fit->second == nullptr) {
      continue;
    }
    const std::string text = localize(localize_fn, label.strref, label.fallback);
    if (text.empty()) {
      continue;
    }
    const FontFace& face = *fit->second;
    const int width_px = face.text_width(text);
    int pen_x = px(label.x);
    if (label.align == 1) {
      pen_x -= width_px;
    } else if (label.align == 2) {
      pen_x -= width_px / 2;
    }
    draw_text(canvas, width, height, face, text, pen_x, py(label.y), label.colour, 1.0);
  }

  std::size_t controlCount = 0;
  const ControlDef* controls = controls_for(state.tab, controlCount);

  // Hover/focus outlines are keyboard-navigation feedback only.  Mouse motion
  // must not repaint the full-resolution overlay (phase 105 performance).
  if (state.keyboard_nav) {
    if (state.hover_tab >= 0 && state.hover_tab < static_cast<int>(kOptionsTabCount) &&
        state.hover_tab != static_cast<int>(state.tab)) {
      const double x = kTabX[static_cast<std::size_t>(state.hover_tab)];
      draw_rect_border(canvas, width, height, px(x + 4), py(kTabY + 2), ps(kTabWidth - 8),
                       ps(kTabHeight - 3), kGoldSoft, std::max(1, ps(1)));
    }
    if (state.hover_button == 0) {
      draw_rect_border(canvas, width, height, px(kOkX + 2), py(kOkY + 2), ps(kOkW - 4),
                       ps(kOkH - 4), kGoldBright, std::max(1, ps(1)));
    } else if (state.hover_button == 1) {
      draw_rect_border(canvas, width, height, px(kCancelX + 2), py(kOkY + 2), ps(kOkW - 4),
                       ps(kOkH - 4), kGoldBright, std::max(1, ps(1)));
    } else if (state.hover_button == 2) {
      draw_rect_border(canvas, width, height, px(kRestoreX + 2), py(kRestoreY + 2),
          ps(kRestoreW - 4), ps(kButtonH - 4), kGoldBright, std::max(1, ps(1)));
    }
  }

  for (std::size_t index = 0; index < controlCount; ++index) {
    const ControlDef& def = controls[index];
    const int control_index = static_cast<int>(index);
    const bool enabled = state.control_enabled(control_index);
    const bool hovered = state.keyboard_nav && state.hover_control == control_index;
    const double row_alpha = enabled ? 1.0 : 0.5;

    if (def.kind == ControlKind::Toggle) {
      if (get_bool(state.settings, def.field) && impl_->checkmark.valid()) {
        const auto& art = impl_->checkmark;
        blit_image(canvas, width, height, px(def.x + 12.0), py(def.y + 2.0), ps(art.width),
                   ps(art.height), art.data(), art.width, art.height, row_alpha);
      }
    } else if (def.kind == ControlKind::Picker || def.kind == ControlKind::SliderPicker) {
      const std::string text = control_value_text(state.settings, def, localize_fn);
      if (impl_->value_face && !text.empty()) {
        const int baseline = py(def.y + 14.0) + impl_->value_face->ascent();
        // GFX Picker Text is centred inside the 355px field (text origin 167).
        draw_text_centered(canvas, width, height, *impl_->value_face, text,
                           px(def.x + 167.0), baseline, kGold, row_alpha);
      }
      if (def.kind == ControlKind::SliderPicker) {
        const double fraction = static_cast<double>(state.picker_value(control_index)) /
                                 std::max(1.0, static_cast<double>(
                                                   value_labels(def.field, localize_fn).size() -
                                                   1));
        if (impl_->slider_thumb.valid()) {
          const double thumb_x = def.x - 1.75 + fraction * 256.0;
          const auto& art = impl_->slider_thumb;
          blit_image(canvas, width, height, px(thumb_x), py(def.y + 10.5), ps(art.width),
                     ps(art.height), art.data(), art.width, art.height, row_alpha);
        }
      }
    } else if (def.kind == ControlKind::Slider) {
      const std::string text = format_float(get_float(state.settings, def.field));
      if (impl_->slider_face && !text.empty()) {
        const int baseline = py(def.y + 5.0) + impl_->slider_face->ascent();
        draw_text_right(canvas, width, height, *impl_->slider_face, text,
                        px(def.x + 280.0), baseline, kGold, row_alpha);
      }
      if (impl_->slider_thumb.valid()) {
        const double fraction = slider_fraction(state.settings, def.field);
        const double thumb_x = def.x - 1.75 + fraction * 256.0;
        const auto& art = impl_->slider_thumb;
        blit_image(canvas, width, height, px(thumb_x), py(def.y + 10.5), ps(art.width),
                   ps(art.height), art.data(), art.width, art.height, row_alpha);
      }
    }
    if (hovered && def.kind != ControlKind::Slider && def.kind != ControlKind::SliderPicker) {
      draw_rect_border(canvas, width, height, px(def.x), py(def.y - 2.0), ps(def.w),
                       ps(def.h), kGoldSoft, std::max(1, ps(1)));
    }
  }

  // Open dropdown list.
  if (state.open_picker >= 0 && state.open_picker < static_cast<int>(controlCount)) {
    const ControlDef& def = controls[static_cast<std::size_t>(state.open_picker)];
    if (def.kind == ControlKind::Picker) {
      const auto labels = value_labels(def.field, localize_fn);
      const int row_height = 19;
      const double list_x = def.x;
      const double list_y = def.y + 29.0;
      const int list_h = static_cast<int>(labels.size()) * row_height;
      fill_rect(canvas, width, height, px(list_x - 2.0), py(list_y - 5.0),
                ps(def.w + 4.0), ps(list_h + 10.0), kDarkPanel);
      draw_rect_border(canvas, width, height, px(list_x - 2.0), py(list_y - 5.0),
                       ps(def.w + 4.0), ps(list_h + 10.0), kGoldSoft, std::max(1, ps(1)));
      for (std::size_t row = 0; row < labels.size(); ++row) {
        const double row_y = list_y + static_cast<double>(row) * row_height;
        if (impl_->picker_row.valid()) {
          const auto& art = impl_->picker_row;
          blit_image(canvas, width, height, px(list_x), py(row_y), ps(def.w),
                     ps(row_height), art.data(), art.width, art.height);
        } else {
          fill_rect(canvas, width, height, px(list_x), py(row_y), ps(def.w), ps(row_height),
                    kKeyFill);
        }
        if (state.keyboard_nav && state.picker_hover == static_cast<int>(row)) {
          fill_rect(canvas, width, height, px(list_x), py(row_y), ps(def.w), ps(row_height),
                    kGoldSoft, 0.28);
        }
        if (impl_->picker_face) {
          const int baseline = py(row_y + 4.0) + impl_->picker_face->ascent();
          draw_text(canvas, width, height, *impl_->picker_face, labels[row],
                    px(list_x + 8.0), baseline, kGold);
        }
      }
    }
  }

  // Controls tab: key bindings list (rows, remapping buttons, scrollbar thumb).
  if (state.tab == OptionsTab::Controls) {
    const int viewport_top = static_cast<int>(kKeyViewportY);
    const int viewport_bottom = viewport_top + static_cast<int>(kKeyViewportH);
    int y = viewport_top - state.key_scroll;
    int action_index = 0;
    for (std::size_t row = 0; row < kKeyRowCount; ++row) {
      const int row_height =
          kKeyRows[row].header ? kKeyRowHeaderHeight : kKeyRowActionHeight;
      if (y + row_height > viewport_top && y < viewport_bottom) {
        const std::string label = localized_key_row(row, localize_fn);
        if (kKeyRows[row].header) {
          if (impl_->keybind_header.valid()) {
            const auto& art = impl_->keybind_header;
            blit_image(canvas, width, height, px(kKeyViewportX), py(y), ps(356.0),
                       ps(row_height), art.data(), art.width, art.height);
          } else {
            fill_rect(canvas, width, height, px(kKeyViewportX), py(y), ps(356.0),
                      ps(row_height), kDarkPanel);
          }
          if (impl_->key_header_face) {
            const int baseline = py(y + (row_height - impl_->key_header_face->line_height()) / 2 +
                                    impl_->key_header_face->ascent());
            draw_text_centered(canvas, width, height, *impl_->key_header_face, label,
                               px(kKeyViewportX + 178.0), baseline, kGoldBright);
          }
        } else {
          if (impl_->keybind_row.valid()) {
            const auto& art = impl_->keybind_row;
            blit_image(canvas, width, height, px(kKeyViewportX), py(y), ps(371.0),
                       ps(row_height), art.data(), art.width, art.height);
          } else {
            fill_rect(canvas, width, height, px(kKeyViewportX), py(y), ps(371.0),
                      ps(row_height), kKeyFill);
          }
          if (action_index >= 0 &&
              static_cast<std::size_t>(action_index) < state.key_bindings.size()) {
            if (impl_->key_face && impl_->key_label_face) {
              const int baseline = py(y + 4.0) + impl_->key_label_face->ascent();
              draw_text(canvas, width, height, *impl_->key_label_face, label,
                        px(kKeyViewportX + 11.0), baseline, kInk);
              const auto& binding =
                  state.key_bindings[static_cast<std::size_t>(action_index)];
              const std::array<std::string, 2> keys = {binding.primary, binding.secondary};
              const std::array<double, 2> offsets = {kKeyPrimaryX, kKeySecondaryX};
              for (int column = 0; column < 2; ++column) {
                const double button_x =
                    kKeyViewportX + offsets[static_cast<std::size_t>(column)] +
                    kKeyButtonInsetX;
                const double button_y =
                    static_cast<double>(y) + kKeyButtonY +
                    (kKeyButtonH - static_cast<double>(kKeyButtonH)) / 2.0;
                const bool remapping =
                    state.remap_action == action_index && state.remap_column == column;
                const bool hovered =
                    state.keyboard_nav && state.hover_key_action == action_index &&
                    state.hover_key_column == column;
                fill_rect(canvas, width, height, px(button_x), py(button_y + 4.0),
                          ps(kKeyButtonW), ps(kKeyButtonH), kKeyFill);
                draw_rect_border(canvas, width, height, px(button_x), py(button_y + 4.0),
                                 ps(kKeyButtonW), ps(kKeyButtonH),
                                 remapping ? kGoldBright : (hovered ? kGold : kKeyBorder),
                                 std::max(1, ps(1)));
                const std::string key_text =
                    remapping ? std::string("Press key...") : keys[static_cast<std::size_t>(column)];
                const int key_baseline =
                    py(button_y + 4.0 + (kKeyButtonH - impl_->key_face->line_height()) / 2.0 +
                       impl_->key_face->ascent());
                draw_text_centered(canvas, width, height, *impl_->key_face, key_text,
                                   px(button_x + kKeyButtonW / 2.0), key_baseline,
                                   remapping ? kGoldBright : kCream);
              }
            }
            ++action_index;
          }
        }
      } else if (!kKeyRows[row].header) {
        ++action_index;
      }
      y += row_height;
    }
    // Dynamic scrollbar thumb over the baked scrollbar shaft.
    const int maximum = max_key_scroll();
    const double fraction = maximum > 0
                                ? static_cast<double>(state.key_scroll) /
                                      static_cast<double>(maximum)
                                : 0.0;
    const double thumb_h = std::max(30.0, kKeyScrollbarH * kKeyViewportH /
                                              static_cast<double>(row_total_height()));
    const double thumb_y = kKeyScrollbarY + fraction * (kKeyScrollbarH - thumb_h);
    fill_rect(canvas, width, height, px(kKeyScrollbarX + 2.0), py(thumb_y),
              ps(kKeyScrollbarW - 4.0), ps(thumb_h), kKeyFill);
    draw_rect_border(canvas, width, height, px(kKeyScrollbarX + 2.0), py(thumb_y),
                     ps(kKeyScrollbarW - 4.0), ps(thumb_h), kGoldSoft, std::max(1, ps(1)));
  }
}

void OptionsMenuRenderer::render_overlay(
    std::vector<std::uint8_t>& canvas, int width, int height, const OptionsMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize_fn,
    double scale) const {
  if (impl_ == nullptr || width <= 0 || height <= 0 ||
      canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  std::fill(canvas.begin(),
            canvas.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(width) *
                                                         height * 4),
            static_cast<std::uint8_t>(0));
  render(canvas, width, height, state, localize_fn, nullptr, 0, 0, true, scale);
}

const render::Texture* OptionsMenuRenderer::base_texture(OptionsTab tab) const {
  if (impl_ == nullptr) return nullptr;
  const auto index = static_cast<std::size_t>(tab);
  if (index >= kOptionsTabCount) return nullptr;
  const auto& base = impl_->bases[index];
  return base.valid() ? base.ensure_gpu() : nullptr;
}

std::vector<const render::Texture*> OptionsMenuRenderer::preload_textures() const {
  std::vector<const render::Texture*> textures;
  if (impl_ == nullptr) return textures;
  for (const auto& base : impl_->bases) {
    if (base.valid()) {
      if (const auto* texture = base.ensure_gpu()) {
        textures.push_back(texture);
      }
    }
  }
  return textures;
}

void OptionsMenuRenderer::prewarm(int width, int height) const {
  if (impl_ == nullptr || !impl_->ready || width <= 0 || height <= 0) return;
  const double scale = std::min(width / 1920.0, height / 1080.0);
  impl_->ensure_font_scale(scale);
}

int OptionsMenuRenderer::tab_at(double sx, double sy) const {
  if (sy < kTabY || sy > kTabY + kTabHeight) {
    return -1;
  }
  for (int index = 0; index < static_cast<int>(kOptionsTabCount); ++index) {
    const double x = kTabX[static_cast<std::size_t>(index)];
    if (sx >= x && sx <= x + kTabWidth) {
      return index;
    }
  }
  return -1;
}

int OptionsMenuRenderer::action_button_at(double sx, double sy) const {
  if (sx >= kOkX && sx <= kOkX + kOkW && sy >= kOkY && sy <= kOkY + kOkH) {
    return 0;
  }
  if (sx >= kCancelX && sx <= kCancelX + kOkW && sy >= kOkY && sy <= kOkY + kOkH) {
    return 1;
  }
  if (sx >= kRestoreX && sx <= kRestoreX + kRestoreW && sy >= kRestoreY &&
      sy <= kRestoreY + kButtonH) {
    return 2;
  }
  return -1;
}

OptionsControlHit OptionsMenuRenderer::control_at(OptionsTab tab, double sx, double sy) const {
  OptionsControlHit hit;
  std::size_t count = 0;
  const ControlDef* controls = controls_for(tab, count);
  for (std::size_t index = 0; index < count; ++index) {
    const ControlDef& def = controls[index];
    if (def.kind == ControlKind::Toggle || def.kind == ControlKind::Picker) {
      if (sx >= def.x && sx <= def.x + def.w && sy >= def.y && sy <= def.y + def.h) {
        hit.control = static_cast<int>(index);
        hit.part = 0;
        return hit;
      }
    } else if (def.kind == ControlKind::Slider || def.kind == ControlKind::SliderPicker) {
      // Down arrow (-33,+14), track row, Up arrow (+276,+14).
      if (sx >= def.x - 42.0 && sx <= def.x - 8.0 && sy >= def.y + 2.0 && sy <= def.y + 40.0) {
        hit.control = static_cast<int>(index);
        hit.part = 1;
        return hit;
      }
      if (sx >= def.x + 266.0 && sx <= def.x + 302.0 && sy >= def.y + 2.0 &&
          sy <= def.y + 40.0) {
        hit.control = static_cast<int>(index);
        hit.part = 2;
        return hit;
      }
      if (sx >= def.x && sx <= def.x + 285.0 && sy >= def.y && sy <= def.y + 42.0) {
        hit.control = static_cast<int>(index);
        hit.part = 0;
        return hit;
      }
    }
  }
  return hit;
}

double OptionsMenuRenderer::slider_percent_at(OptionsTab tab, int control, double sx) const {
  const ControlDef* def = control_def(tab, control);
  if (def == nullptr ||
      (def->kind != ControlKind::Slider && def->kind != ControlKind::SliderPicker)) {
    return 0.0;
  }
  return std::clamp((sx - def->x) / 285.0, 0.0, 1.0);
}

int OptionsMenuRenderer::picker_entry_at(const OptionsMenuState& state, double sx,
                                         double sy) const {
  if (state.open_picker < 0) {
    return -1;
  }
  const ControlDef* def = control_def(state.tab, state.open_picker);
  if (def == nullptr || def->kind != ControlKind::Picker) {
    return -1;
  }
  const auto labels = value_labels(def->field, {});
  const double list_y = def->y + 29.0;
  const double row_height = 19.0;
  if (sx < def->x || sx > def->x + def->w || sy < list_y) {
    return -1;
  }
  const int row = static_cast<int>((sy - list_y) / row_height);
  if (row < 0 || static_cast<std::size_t>(row) >= labels.size()) {
    return -1;
  }
  return row;
}

OptionsKeyHit OptionsMenuRenderer::keybind_at(const OptionsMenuState& state, double sx,
                                              double sy) const {
  OptionsKeyHit hit;
  if (state.tab != OptionsTab::Controls) {
    return hit;
  }
  if (sx < kKeyViewportX || sx > kKeyViewportX + kKeyViewportW || sy < kKeyViewportY ||
      sy > kKeyViewportY + kKeyViewportH) {
    return hit;
  }
  int y = static_cast<int>(kKeyViewportY) - state.key_scroll;
  int action_index = 0;
  for (std::size_t row = 0; row < kKeyRowCount; ++row) {
    const int row_height = kKeyRows[row].header ? kKeyRowHeaderHeight : kKeyRowActionHeight;
    if (sy >= y && sy < y + row_height) {
      if (kKeyRows[row].header) {
        return hit;
      }
      const double local_x = sx - kKeyViewportX;
      if (local_x >= kKeyPrimaryX + kKeyButtonInsetX &&
          local_x <= kKeyPrimaryX + kKeyButtonInsetX + kKeyButtonW) {
        hit.action = action_index;
        hit.column = 0;
        return hit;
      }
      if (local_x >= kKeySecondaryX + kKeyButtonInsetX &&
          local_x <= kKeySecondaryX + kKeyButtonInsetX + kKeyButtonW) {
        hit.action = action_index;
        hit.column = 1;
        return hit;
      }
      return hit;
    }
    if (!kKeyRows[row].header) {
      ++action_index;
    }
    y += row_height;
  }
  return hit;
}

int OptionsMenuRenderer::keybind_visible_rows(const OptionsMenuState& state) const {
  int visible = 0;
  int y = static_cast<int>(kKeyViewportY) - state.key_scroll;
  const int bottom = static_cast<int>(kKeyViewportY + kKeyViewportH);
  for (std::size_t row = 0; row < kKeyRowCount; ++row) {
    const int height = kKeyRows[row].header ? kKeyRowHeaderHeight : kKeyRowActionHeight;
    if (y + height > static_cast<int>(kKeyViewportY) && y < bottom) {
      ++visible;
    }
    y += height;
  }
  return visible;
}

int OptionsMenuRenderer::keybind_max_scroll() const { return max_key_scroll(); }

}  // namespace dao::ui
