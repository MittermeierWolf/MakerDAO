#include "dao/ui/inventory_menu.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "dao/content/resource_manager.hpp"
#include "dao/render/dds.hpp"
#include "dao/ui/font_face.hpp"
#include "dao/xml/xml.hpp"

namespace dao::ui {

namespace {

// inventory.gfx 1024x768 stage geometry (facts from the shipped movie; see
// native/tools/bake_inventory_menu.py for how the chrome was baked).
constexpr int kStageWidth = 1024;
constexpr int kStageHeight = 768;

// Root depths used at frame 24 (fade-in settled).
constexpr double kHeaderLeftCenterX = 280.0;   // EquipmentHeader 65,60 + 430x30.8 centred
constexpr double kHeaderRightCenterX = 739.0;  // InventoryHeader 512,60 + 453x30.8 centred
constexpr double kHeaderBaseline = 84.5;
constexpr double kNameCenterX = 276.5;   // CharSelect 82,93 + Name_mc 32,9 (325x23.6)
constexpr double kNameBaseline = 122.0;

// Paper-doll panel interior (paperdoll_mc 733 at 143,138: black 270x459).
constexpr double kPanelX = 143.0;
constexpr double kPanelY = 138.0;
constexpr double kPanelW = 270.0;
constexpr double kPanelH = 459.0;

// MiniStats (147 at 149,144): field boxes and stat colours.
constexpr double kStatTextX = 177.5;
constexpr std::array<double, 7> kStatBoxTop = {147.3, 172.3, 197.3, 484.0, 512.0, 539.0, 566.0};
constexpr double kStatBaselineOffset = 12.5;

// Equipment slots: Equipment (41,59) + inv_slots_all (10.6,159.4); each slot
// sprite is 80x80 with its silhouette at +11,+11 (58x58).
constexpr double kSlotLeftX = 53.55;
constexpr double kSlotRightX = 421.55;
constexpr std::array<std::array<double, 2>, kInventorySlotCount> kSlotOrigin = {{
    {kSlotLeftX, 218.4},   // Weapon1
    {kSlotLeftX, 292.4},   // Helm
    {kSlotLeftX, 366.4},   // Gloves
    {kSlotLeftX, 440.4},   // Armor
    {kSlotLeftX, 514.4},   // Boots
    {kSlotRightX, 144.4},  // Ammo
    {kSlotRightX, 218.4},  // Weapon2
    {kSlotRightX, 292.4},  // Belt
    {kSlotRightX, 366.4},  // Amulet
    {kSlotRightX, 440.4},  // Ring1
    {kSlotRightX, 514.4},  // Ring2
}};
constexpr double kSlotIconInset = 11.0;

// CharSelect arrows: CharSelect 82,93 + (2,11)/(361,11); 35x30 sprites.
constexpr double kArrowLeftX = 84.0;
constexpr double kArrowRightX = 443.0;
constexpr double kArrowY = 104.0;
constexpr double kArrowW = 35.0;
constexpr double kArrowH = 30.0;

// Party Inventory geometry.
constexpr double kMoneyTextX = 564.0;
constexpr double kMoneyBaseline = 117.5;
// Inline coin images in the HTML money field (ItemUtils.FormatMoneyString):
// 23x24 gold/silver/copper icons after each number, space-separated.
constexpr double kMoneyCoinTop = 104.0;

// ItemSortPicker (763,98) scaled 0.9 by the root placement.
constexpr double kSortX = 763.0;
constexpr double kSortY = 98.0;
constexpr double kSortScale = 0.9;
constexpr double kSortW = 190.0 * kSortScale;
constexpr double kSortH = 32.0 * kSortScale;
// PickerStyle2_Text: button local (-3.1,0)+(12,5) TitleFont 14 gold.
constexpr double kSortTextX = 763.0 + (12.0 - 3.1) * kSortScale;
constexpr double kSortTextBaseline = 98.0 + (5.0 + 13.5) * kSortScale;

// ItemCategories (554,133) icon0..6 local placements (frame 24) and baked
// 80x80 canvas anchor (12,12).
constexpr std::array<double, kInventoryTabCount> kTabLocalX = {27.0,   68.0,  109.0,
                                                              150.0,  199.0, 240.45,
                                                              275.0};
constexpr double kTabLocalY = -9.0;
constexpr double kNavAnchor = 12.0;
constexpr double kTabCanvas = 80.0;
constexpr double kTabHitW = 42.0;
constexpr double kTabHitH = 56.0;

// InventoryContents (534,172) -> ItemList (-14,0): entries are 360 px wide
// and 40 px tall; the 36x36 ItemEntry icon frame starts at list (545,174)
// (item icon 32x32 at +2,+4), name pen at +39, row divider at +39 y.
constexpr double kListX = 545.0;
constexpr double kListY = 172.0;
constexpr double kListW = 385.0;
constexpr double kListH = 442.0;
constexpr double kRowHeight = 40.0;
constexpr int kListVisibleRows = 11;
constexpr double kRowFrameX = 0.0;  // relative to the row origin
constexpr double kRowFrameY = 2.0;
constexpr double kRowFrameSize = 36.0;
constexpr double kRowIconX = 2.0;
constexpr double kRowIconY = 4.0;
constexpr double kRowIconSize = 32.0;
constexpr double kRowNameX = 39.0;
constexpr double kRowNameBaseline = 18.0;
// PendingHighlight (sprite 135) is baked 70x70 with a 14 px anchor; the
// template places it at (1.8,3.8) scaled 0.7714 (54x54 footprint).
constexpr double kPendingHighlightX = 1.8 - 14.0 * 0.7714385986328125;
constexpr double kPendingHighlightY = 3.8 - 14.0 * 0.7714385986328125;
constexpr double kPendingHighlightSize = 70.0 * 0.7714385986328125;

// ProgressBar (545,624.15): background shape 351x20; fill bitmap 348x9 at
// (1.3,-1) inside Download_ProgressBar (2.3,4.05).
// Capacity bar fill frames: root depth 26 ProgressBar_mc (545,624.15) child
// Download_ProgressBar at +(2.3,4.0).
constexpr double kCapacityFrameX = 545.0 + 2.3;
constexpr double kCapacityFrameY = 624.15 + 4.0;
constexpr double kCapacityTextCenterX = 720.5;
constexpr double kCapacityBaseline = 639.0;

// ApprovalBar (inventory.gfx root 685 at (123,554); SharedLibrary.ApprovalBar):
// static bar canvas 330x80 baked at anchor 10 with bar 280x18 at root +(13,42)
// and end icons 30x32 at +(4,30) / +(278,30); rating marker 23x26 (sprite 668
// shape 667) rides Anim_Rating_mc 669 at root +(28,31) with frame tx -8..233
// across 100 frames. GotoAndStopPercent((rating+100)/200) selects the frame.
// Tooltip host = Approval_HitArea 665 at (20.9,42) -> shape 664 bounds x7 y0
// 250x10 -> stage 150.9,596; HostAnchor TOP / TooltipAnchor BOTTOM, Max 200.
constexpr double kApprovalOriginX = 123.0;
constexpr double kApprovalOriginY = 554.0;
constexpr double kApprovalBarAnchor = 10.0;
constexpr double kApprovalMarkerX = 123.0 + 28.0;
constexpr double kApprovalMarkerY = 554.0 + 31.0;
constexpr double kApprovalMarkerStart = -8.0;
constexpr double kApprovalMarkerEnd = 233.0;
constexpr double kApprovalHitX = 150.9;
constexpr double kApprovalHitY = 596.0;
constexpr double kApprovalHitW = 250.0;
constexpr double kApprovalHitH = 10.0;

// Scrollbar (SharedLibrary.Scrollbar / Slider / ScrollingWindow): the root
// symbol bounds are 31x100 (Scrollbar_mc at InventoryContents (534,172) +365;
// Viewport_mc shape 405x436 scaled 1.02 gives the bar height 436.56).
// Scrollbar.SetHeight(436.56) sets Slider height = height - (100 - 34) =
// 370.56 (Track_mc height) and DownArrow._y = 436.56 - (100 - 69) = 405.56.
constexpr double kScrollbarX = 899.0;
constexpr double kScrollbarY = 172.0;
constexpr double kScrollbarViewportH = 436.56;
constexpr double kScrollbarSymbolH = 100.0;
constexpr double kScrollbarTrackInitialH = 34.0;
constexpr double kScrollbarThumbH = 34.0;
constexpr double kScrollbarSliderX = 12.0;
constexpr double kScrollbarSliderY = 29.0;
constexpr double kScrollbarTrackH = kScrollbarViewportH - (kScrollbarSymbolH - kScrollbarTrackInitialH);
constexpr double kScrollbarThumbRange = kScrollbarThumbH > 0.0 ? kScrollbarTrackH - kScrollbarThumbH : 0.0;
constexpr double kScrollbarTrackTop = kScrollbarY + kScrollbarSliderY;
constexpr double kScrollbarDownArrowOffset = kScrollbarSymbolH - 69.0;
constexpr double kScrollbarDownArrowOriginX = kScrollbarX + 10.0;
constexpr double kScrollbarDownArrowOriginY = kScrollbarY + (kScrollbarViewportH - kScrollbarDownArrowOffset);
constexpr double kScrollbarUpArrowOriginX = kScrollbarX + 6.0;
constexpr double kScrollbarUpArrowOriginY = kScrollbarY;
// Baked canvases: arrows use anchor (16,16), thumb uses anchor (10,10).
constexpr double kScrollbarArrowAnchor = 16.0;
constexpr double kScrollbarThumbAnchor = 10.0;
constexpr double kScrollbarThumbOriginX = kScrollbarX + kScrollbarSliderX - 9.0;

// Experience bar: root 816 at (43,607.5) -> 815 (0,-0.5) -> XPLabel (62.7,14.6)
// right aligned TitleFont 14 (text 744), XPBar (110,21).
constexpr double kXpLabelRightX = 145.35;
constexpr double kXpLabelBaseline = 637.0;

// Lock indicator (green keyhole square + double chevron) at the bottom-right
// of the paper-doll panel; position measured from the reference screen.
constexpr double kLockX = 370.0;
constexpr double kLockY = 536.0;
constexpr double kLockW = 30.0;
constexpr double kLockH = 48.0;

// Colours (ColorDefines from inventory.gfx EditText / embedded markup).
constexpr std::uint8_t kInk[4] = {57, 38, 18, 255};
constexpr std::uint8_t kHighlightInk[4] = {86, 75, 44, 255};
constexpr std::uint8_t kTooltipRed[4] = {204, 0, 0, 255};      // ITEM_TEXT_RED_ON_DARK
constexpr std::uint8_t kTooltipGreen[4] = {85, 255, 34, 255};  // ITEM_TEXT_GREEN_ON_DARK
constexpr std::uint8_t kGold[4] = {206, 184, 116, 255};
constexpr std::uint8_t kWhite[4] = {255, 255, 255, 255};
constexpr std::uint8_t kGreen[4] = {102, 255, 51, 255};

std::string lower_ascii(std::string value) {
  for (char& character : value) {
    if (character >= 'A' && character <= 'Z') {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }
  return value;
}

void blend_pixel(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y,
                 const std::uint8_t colour[4], double alpha) {
  if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0.0) {
    return;
  }
  alpha = std::min(1.0, alpha);
  const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
  auto* pixel = canvas.data() + index;
  const double source_alpha = (colour[3] / 255.0) * alpha;
  if (source_alpha <= 0.0) {
    return;
  }
  if (source_alpha >= 1.0) {
    pixel[0] = colour[0];
    pixel[1] = colour[1];
    pixel[2] = colour[2];
    pixel[3] = 255;
    return;
  }
  const double destination_alpha = pixel[3] / 255.0;
  if (destination_alpha <= 0.0) {
    pixel[0] = colour[0];
    pixel[1] = colour[1];
    pixel[2] = colour[2];
    pixel[3] = static_cast<std::uint8_t>(std::clamp(source_alpha * 255.0, 0.0, 255.0) + 0.5);
    return;
  }
  const double inverse = 1.0 - source_alpha;
  const double out_alpha = source_alpha + destination_alpha * inverse;
  if (out_alpha <= 0.0) {
    return;
  }
  for (int channel = 0; channel < 3; ++channel) {
    const double value =
        (colour[channel] * source_alpha + pixel[channel] * destination_alpha * inverse) /
        out_alpha;
    pixel[channel] = static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0) + 0.5);
  }
  pixel[3] = static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
}

/// Bilinear blit of a straight-alpha RGBA image into the canvas at pixel rect
/// (dst_x, dst_y, dst_w, dst_h), optionally clipped to clip rect in stage
/// coordinates.
void blit(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
          int dst_w, int dst_h, const std::uint8_t* source, int source_w, int source_h,
          double opacity = 1.0) {
  if (source == nullptr || source_w <= 0 || source_h <= 0 || dst_w <= 0 || dst_h <= 0 ||
      opacity <= 0.0) {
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
      double top[4], bottom[4], channels[4];
      for (int channel = 0; channel < 4; ++channel) {
        top[channel] = sample(x0, y0, channel) * (1.0 - fx) + sample(x1, y0, channel) * fx;
        bottom[channel] = sample(x0, y1, channel) * (1.0 - fx) + sample(x1, y1, channel) * fx;
        channels[channel] = top[channel] * (1.0 - fy) + bottom[channel] * fy;
      }
      const double alpha = (channels[3] / 255.0) * opacity;
      if (alpha <= 0.001) {
        continue;
      }
      const std::uint8_t colour[4] = {
          static_cast<std::uint8_t>(std::clamp(channels[0], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[1], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[2], 0.0, 255.0) + 0.5), 255};
      blend_pixel(canvas, width, height, target_x, target_y, colour, alpha);
    }
  }
}

void blit_image(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
                int dst_w, int dst_h, const InventoryMenuImage& image, double opacity = 1.0) {
  if (!image.valid()) {
    return;
  }
  blit(canvas, width, height, dst_x, dst_y, dst_w, dst_h, image.rgba.data(), image.width,
       image.height, opacity);
}


/// Bilinear blit of a sub-rectangle of a straight-alpha image, used by the
/// 9-slice tooltip background.  Source coordinates are in source pixels;
/// sampling clamps inside [sx0, sx1) x [sy0, sy1).
void blit_region(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
                 int dst_w, int dst_h, const std::uint8_t* source, int source_w, int source_h,
                 double sx0, double sy0, double sx1, double sy1, double opacity = 1.0) {
  if (source == nullptr || source_w <= 0 || source_h <= 0 || dst_w <= 0 || dst_h <= 0 ||
      sx1 <= sx0 || sy1 <= sy0 || opacity <= 0.0) {
    return;
  }
  const auto sample = [&](int px, int py, int channel) -> double {
    return source[(static_cast<std::size_t>(py) * source_w + px) * 4 + channel];
  };
  for (int y = 0; y < dst_h; ++y) {
    const int target_y = dst_y + y;
    if (target_y < 0 || target_y >= height) {
      continue;
    }
    const double v = (static_cast<double>(y) + 0.5) / dst_h;
    const double sy = sy0 + v * (sy1 - sy0) - 0.5;
    const int y0 = std::clamp(static_cast<int>(std::floor(sy)), static_cast<int>(std::ceil(sy0)) - 1,
                              static_cast<int>(std::floor(sy1)) - 1);
    const int y1 = std::clamp(y0 + 1, 0, source_h - 1);
    const double fy = std::clamp(sy - y0, 0.0, 1.0);
    for (int x = 0; x < dst_w; ++x) {
      const int target_x = dst_x + x;
      if (target_x < 0 || target_x >= width) {
        continue;
      }
      const double u = (static_cast<double>(x) + 0.5) / dst_w;
      const double sx = sx0 + u * (sx1 - sx0) - 0.5;
      const int x0 = std::clamp(static_cast<int>(std::floor(sx)), static_cast<int>(std::ceil(sx0)) - 1,
                                static_cast<int>(std::floor(sx1)) - 1);
      const int x1 = std::clamp(x0 + 1, 0, source_w - 1);
      const double fx = std::clamp(sx - x0, 0.0, 1.0);
      double channels[4];
      for (int channel = 0; channel < 4; ++channel) {
        const double top = sample(x0, y0, channel) * (1.0 - fx) + sample(x1, y0, channel) * fx;
        const double bottom = sample(x0, y1, channel) * (1.0 - fx) + sample(x1, y1, channel) * fx;
        channels[channel] = top * (1.0 - fy) + bottom * fy;
      }
      const double alpha = (channels[3] / 255.0) * opacity;
      if (alpha <= 0.001) {
        continue;
      }
      const std::uint8_t colour[4] = {
          static_cast<std::uint8_t>(std::clamp(channels[0], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[1], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[2], 0.0, 255.0) + 0.5), 255};
      blend_pixel(canvas, width, height, target_x, target_y, colour, alpha);
    }
  }
}

/// 9-slice blit: corners stay 1:1, edges stretch along one axis, the centre
/// stretches both (Scaleform Scale9Grid equivalent).  ``cx0, cy0, cx1, cy1``
/// are the centre rect in source pixels (from tooltips.gfx scale9 40).
void blit_nine_slice(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x,
                     int dst_y, int dst_w, int dst_h, const InventoryMenuImage& image, double cx0,
                     double cy0, double cx1, double cy1, double opacity = 1.0) {
  if (!image.valid() || dst_w <= 0 || dst_h <= 0) {
    return;
  }
  const double src_w = image.width;
  const double src_h = image.height;
  const double xs[4] = {0.0, cx0, cx1, src_w};
  const double ys[4] = {0.0, cy0, cy1, src_h};
  // Destination edge sizes: corner borders keep source size, middle takes the
  // remainder (clamped to >= 0).
  const double left = std::min(cx0, static_cast<double>(dst_w));
  const double right = std::min(src_w - cx1, std::max(0.0, static_cast<double>(dst_w) - left));
  const double top = std::min(cy0, static_cast<double>(dst_h));
  const double bottom = std::min(src_h - cy1, std::max(0.0, static_cast<double>(dst_h) - top));
  const double dst_x0 = static_cast<double>(dst_x);
  const double dst_y0 = static_cast<double>(dst_y);
  const double dst_x1 = static_cast<double>(dst_x + dst_w);
  const double dst_y1 = static_cast<double>(dst_y + dst_h);
  const double xd[4] = {dst_x0, dst_x0 + left, dst_x1 - right, dst_x1};
  const double yd[4] = {dst_y0, dst_y0 + top, dst_y1 - bottom, dst_y1};
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) {
      const int dx = static_cast<int>(std::lround(xd[col]));
      const int dy = static_cast<int>(std::lround(yd[row]));
      const int dw = static_cast<int>(std::lround(xd[col + 1] - xd[col]));
      const int dh = static_cast<int>(std::lround(yd[row + 1] - yd[row]));
      if (dw <= 0 || dh <= 0 || xs[col + 1] <= xs[col] || ys[row + 1] <= ys[row]) {
        continue;
      }
      blit_region(canvas, width, height, dx, dy, dw, dh, image.rgba.data(), image.width,
                  image.height, xs[col], ys[row], xs[col + 1], ys[row + 1], opacity);
    }
  }
}

/// Greedy word wrap for tooltip text (FloatingTooltip wordWrap once the field
/// exceeds MaxTooltipWidth=240): splits on newlines and words, breaking a
/// single over-long word by characters.
std::vector<std::string> wrap_tooltip_lines(const FontFace& face, const std::string& text,
                                            int max_width) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t newline = text.find('\n', start);
    const std::string paragraph =
        text.substr(start, newline == std::string::npos ? std::string::npos : newline - start);
    if (paragraph.empty()) {
      lines.emplace_back();
    } else {
      std::string current;
      std::size_t position = 0;
      while (position < paragraph.size()) {
        while (position < paragraph.size() && paragraph[position] == ' ') {
          ++position;
        }
        std::size_t end = paragraph.find(' ', position);
        if (end == std::string::npos) {
          end = paragraph.size();
        }
        std::string word = paragraph.substr(position, end - position);
        position = end;
        while (face.text_width(word) > max_width && word.size() > 1) {
          std::size_t take = word.size();
          while (take > 1 && face.text_width(word.substr(0, take)) > max_width) {
            --take;
          }
          if (!current.empty()) {
            lines.push_back(current);
            current.clear();
          }
          lines.push_back(word.substr(0, take));
          word.erase(0, take);
        }
        if (current.empty()) {
          current = word;
        } else if (face.text_width(current + " " + word) <= max_width) {
          current += " " + word;
        } else {
          lines.push_back(current);
          current = word;
        }
      }
      if (!current.empty() || lines.empty()) {
        lines.push_back(current);
      }
    }
    if (newline == std::string::npos) {
      break;
    }
    start = newline + 1;
  }
  return lines;
}

/// Bilinear blit restricted to an axis-aligned pixel clip rect (used for the
/// paper-doll panel).
void blit_clipped(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y,
                  int dst_w, int dst_h, const std::uint8_t* source, int source_w, int source_h,
                  int clip_x, int clip_y, int clip_w, int clip_h) {
  if (source == nullptr || source_w <= 0 || source_h <= 0 || dst_w <= 0 || dst_h <= 0) {
    return;
  }
  for (int y = 0; y < dst_h; ++y) {
    const int target_y = dst_y + y;
    if (target_y < clip_y || target_y >= clip_y + clip_h || target_y < 0 || target_y >= height) {
      continue;
    }
    const double sy = (static_cast<double>(y) + 0.5) * source_h / dst_h - 0.5;
    const int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, source_h - 1);
    const int y1 = std::clamp(y0 + 1, 0, source_h - 1);
    const double fy = std::clamp(sy - y0, 0.0, 1.0);
    for (int x = 0; x < dst_w; ++x) {
      const int target_x = dst_x + x;
      if (target_x < clip_x || target_x >= clip_x + clip_w || target_x < 0 || target_x >= width) {
        continue;
      }
      const double sx = (static_cast<double>(x) + 0.5) * source_w / dst_w - 0.5;
      const int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, source_w - 1);
      const int x1 = std::clamp(x0 + 1, 0, source_w - 1);
      const double fx = std::clamp(sx - x0, 0.0, 1.0);
      const auto sample = [&](int px, int py, int channel) -> double {
        return source[(static_cast<std::size_t>(py) * source_w + px) * 4 + channel];
      };
      double channels[4];
      for (int channel = 0; channel < 4; ++channel) {
        const double top =
            sample(x0, y0, channel) * (1.0 - fx) + sample(x1, y0, channel) * fx;
        const double bottom =
            sample(x0, y1, channel) * (1.0 - fx) + sample(x1, y1, channel) * fx;
        channels[channel] = top * (1.0 - fy) + bottom * fy;
      }
      const double alpha = channels[3] / 255.0;
      if (alpha <= 0.001) {
        continue;
      }
      const std::uint8_t colour[4] = {
          static_cast<std::uint8_t>(std::clamp(channels[0], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[1], 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[2], 0.0, 255.0) + 0.5), 255};
      blend_pixel(canvas, width, height, target_x, target_y, colour, alpha);
    }
  }
}

void draw_text(std::vector<std::uint8_t>& canvas, int width, int height, const FontFace& face,
               std::string_view text, int pen_x, int baseline, const std::uint8_t colour[4],
               double opacity = 1.0) {
  if (face.pixel_height() <= 0 || text.empty()) {
    return;
  }
  const auto& atlas = face.atlas();
  int pen = pen_x;
  std::size_t index = 0;
  while (index < text.size()) {
    const auto& metric = face.glyph(next_utf8_codepoint(text, index));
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
                    baseline - metric.bearing_y + row, colour, (coverage / 255.0) * opacity);
      }
    }
    pen += metric.advance;
  }
}

InventoryMenuImage load_image_file(const std::filesystem::path& path) {
  InventoryMenuImage image;
  std::ifstream size_file(path.string() + ".size");
  int width = 0;
  int height = 0;
  if (!(size_file >> width >> height) || width <= 0 || height <= 0) {
    return image;
  }
  std::ifstream data_file(path.string() + ".rgba", std::ios::binary);
  if (!data_file) {
    return image;
  }
  const std::size_t expected =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
  std::vector<std::uint8_t> bytes(expected);
  data_file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(expected));
  if (data_file.gcount() != static_cast<std::streamsize>(expected)) {
    return image;
  }
  image.width = width;
  image.height = height;
  image.rgba = std::move(bytes);
  return image;
}

std::unique_ptr<FontFace> load_ui_font(const dao::content::ResourceManager* manager,
                                       const std::string& resource_name, int pixel_height,
                                       bool serif_fallback) {
  if (manager != nullptr) {
    try {
      const auto resolution = manager->resolve(resource_name);
      if (!resolution.missing() && resolution.winner.has_value()) {
        const auto bytes = manager->read_resolution(resolution);
        if (!bytes.empty()) {
          if (auto face = FontFace::load_bytes(bytes, pixel_height)) {
            return face;
          }
        }
      }
    } catch (const std::exception&) {
    }
  }
  if (serif_fallback) {
    for (const char* candidate :
         {"/usr/share/fonts/noto/NotoSerif-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSerif.ttf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
          "/usr/share/fonts/liberation/LiberationSerif-Regular.ttf"}) {
      if (std::filesystem::exists(candidate)) {
        if (auto face = FontFace::load(candidate, pixel_height)) {
          return face;
        }
      }
    }
  }
  return FontFace::load_default(pixel_height);
}

}  // namespace

// ---------------------------------------------------------------------------
// State

void InventoryMenuState::clear() {
  characters.clear();
  character = 0;
  items.clear();
  money = 0;
  capacity = 0;
  capacity_max = 70;
  tab = InventoryTab::All;
  sort_mode = 0;
  selected_item = -1;
  list_scroll = 0;
  hover_tab = -1;
  hover_close = false;
  hover_arrow = -1;
  hover_row = -1;
  hover_slot = -1;
  hover_sort = 0;
  hover_lock = false;
  hover_capacity = false;
  hover_scroll_arrow = -1;
  hover_scroll_thumb = false;
  scroll_drag = false;
  scroll_drag_grab = 0.0;
  tooltip_host = -1;
}

const InventoryCharacterView* InventoryMenuState::current_character() const {
  if (character < 0 || character >= static_cast<int>(characters.size())) {
    return nullptr;
  }
  return &characters[static_cast<std::size_t>(character)];
}

std::vector<int> InventoryMenuState::display_items() const {
  std::vector<int> indices;
  indices.reserve(items.size());
  for (std::size_t index = 0; index < items.size(); ++index) {
    const auto& item = items[index];
    if (tab != InventoryTab::All && item.category != tab) {
      continue;
    }
    indices.push_back(static_cast<int>(index));
  }
  const auto name_of = [this](int index) { return lower_ascii(items[static_cast<std::size_t>(index)].name); };
  std::stable_sort(indices.begin(), indices.end(), [&](int left, int right) {
    if (sort_mode == 1) {
      return name_of(left) < name_of(right);
    }
    if (sort_mode == 2) {
      const auto& l = items[static_cast<std::size_t>(left)];
      const auto& r = items[static_cast<std::size_t>(right)];
      if (l.order != r.order) {
        return l.order > r.order;  // newest first
      }
      return name_of(left) < name_of(right);
    }
    // Sort by type: bucket then name (then acquisition order as tie-break).
    const auto& l = items[static_cast<std::size_t>(left)];
    const auto& r = items[static_cast<std::size_t>(right)];
    if (l.category != r.category) {
      return static_cast<int>(l.category) < static_cast<int>(r.category);
    }
    if (name_of(left) != name_of(right)) {
      return name_of(left) < name_of(right);
    }
    return l.order < r.order;
  });
  return indices;
}

std::size_t InventoryMenuState::selected_row() const {
  if (selected_item < 0) {
    return kNoInventoryRow;
  }
  const auto display = display_items();
  for (std::size_t row = 0; row < display.size(); ++row) {
    if (display[row] == selected_item) {
      return row;
    }
  }
  return kNoInventoryRow;
}

void InventoryMenuState::select_item(int item_index) {
  selected_item = item_index;
}

void InventoryMenuState::set_tab(InventoryTab value) {
  if (tab != value) {
    list_scroll = 0;
    hover_row = -1;
  }
  tab = value;
}

void InventoryMenuState::cycle_sort() {
  sort_mode = (sort_mode + 1) % kInventorySortModeCount;
  list_scroll = 0;
  hover_row = -1;
}

int InventoryMenuState::visible_rows() const { return kListVisibleRows; }

// ---------------------------------------------------------------------------
// Art

void InventoryMenuArt::load(const std::filesystem::path& directory) {
  base = load_image_file(directory / "inventory_base");
  close_normal = load_image_file(directory / "inventory_close_normal");
  close_hover = load_image_file(directory / "inventory_close_hover");
  sort_normal = load_image_file(directory / "inventory_sort_normal");
  sort_hover = load_image_file(directory / "inventory_sort_hover");
  sort_down = load_image_file(directory / "inventory_sort_down");
  for (std::size_t tab = 0; tab < kInventoryTabCount; ++tab) {
    const std::string prefix = "inventory_nav_" + std::to_string(tab);
    nav_normal[tab] = load_image_file(directory / (prefix + "_normal"));
    nav_hover[tab] = load_image_file(directory / (prefix + "_hover"));
    nav_selected[tab] = load_image_file(directory / (prefix + "_selected"));
  }
  const std::array<const char*, 2> sides = {"left", "right"};
  const std::array<const char*, 3> states = {"normal", "hover", "down"};
  for (std::size_t side = 0; side < 2; ++side) {
    for (std::size_t state = 0; state < 3; ++state) {
      const std::string name = std::string("inventory_arrow_") + sides[side] + "_" + states[state];
      arrow[side][state] = load_image_file(directory / name);
    }
  }
  slot_highlight = load_image_file(directory / "inventory_slot_highlight");
  entry_highlight = load_image_file(directory / "inventory_entry_highlight");
  icon_frame = load_image_file(directory / "inventory_icon_frame");
  slot_bg = load_image_file(directory / "inventory_slot_bg");
  lock_icon = load_image_file(directory / "inventory_lock_icon");
  tooltip_bg = load_image_file(directory / "inventory_tooltip_bg");
  scroll_shaft = load_image_file(directory / "inventory_scroll_shaft");
  {
    const std::array<const char*, 3> states = {"normal", "hover", "down"};
    const std::array<const char*, 2> arrows = {"up", "down"};
    for (std::size_t state = 0; state < 3; ++state) {
      scroll_thumb[state] = load_image_file(directory / (std::string("inventory_scroll_thumb_") + states[state]));
      for (std::size_t arrow = 0; arrow < 2; ++arrow) {
        scroll_arrow[arrow][state] = load_image_file(
            directory / (std::string("inventory_scroll_arrow_") + arrows[arrow] + "_" + states[state]));
      }
    }
  }
  approval_bar = load_image_file(directory / "inventory_approval_bar");
  approval_marker = load_image_file(directory / "inventory_approval_marker");
  capacity_frames.resize(100);
  for (int frame = 0; frame < 100; ++frame) {
    char name[40];
    std::snprintf(name, sizeof(name), "inventory_capacity_frame_%02d", frame);
    capacity_frames[static_cast<std::size_t>(frame)] = load_image_file(directory / name);
  }
}

// ---------------------------------------------------------------------------
// Renderer

struct InventoryMenuRenderer::Impl {
  InventoryMenuArt art;
  std::unique_ptr<FontFace> title24;
  std::unique_ptr<FontFace> title18;
  std::unique_ptr<FontFace> title14;
  std::unique_ptr<FontFace> title12;
  std::unique_ptr<FontFace> body14;
  std::unique_ptr<FontFace> body12;
  std::unique_ptr<FontFace> body11;
  const dao::content::ResourceManager* manager = nullptr;
  double font_scale = 1.0;
  bool art_ready = false;

  // Item icon atlas index (atl_*_dat.xml -> page crop regions).
  struct IconRegion {
    std::string page;
    double ox = 0.0;
    double oy = 0.0;
    double sx = 0.0;
    double sy = 0.0;
  };
  bool regions_loaded = false;
  std::map<std::string, IconRegion> regions;
  struct PageImage {
    std::vector<std::uint8_t> rgba;
    int width = 0;
    int height = 0;
  };
  std::map<std::string, PageImage> pages;
  mutable std::map<std::string, InventoryMenuImage> icon_cache;

  void ensure_font_scale(double scale) {
    if (!(scale > 0.0)) {
      scale = 1.0;
    }
    if (std::abs(scale - font_scale) < 0.001) {
      return;
    }
    font_scale = scale;
    const auto pixels = [scale](int base) {
      return std::max(8, static_cast<int>(std::lround(base * scale)));
    };
    title24 = load_ui_font(manager, "nogard.ttf", pixels(24), true);
    title18 = load_ui_font(manager, "nogard.ttf", pixels(18), true);
    title14 = load_ui_font(manager, "nogard.ttf", pixels(14), true);
    title12 = load_ui_font(manager, "nogard.ttf", pixels(12), true);
    body14 = load_ui_font(manager, "nogard_text.ttf", pixels(14), false);
    body12 = load_ui_font(manager, "nogard_text.ttf", pixels(12), false);
    body11 = load_ui_font(manager, "nogard_text.ttf", pixels(11), false);
  }

  void ensure_regions() {
    if (regions_loaded || manager == nullptr) {
      return;
    }
    regions_loaded = true;
    std::vector<std::string> xml_names;
    try {
      xml_names = manager->list_extension(".xml");
    } catch (const std::exception&) {
      return;
    }
    for (const auto& name : xml_names) {
      if (lower_ascii(name).rfind("atl_", 0) != 0) {
        continue;
      }
      try {
        const auto resolution = manager->resolve(name);
        if (resolution.missing() || !resolution.winner.has_value()) {
          continue;
        }
        const auto bytes = manager->read_resolution(resolution);
        if (bytes.empty()) {
          continue;
        }
        const auto root = dao::xml::parse(bytes);
        for (const auto& atlas : root.children) {
          if (atlas.name != "AtlasTexture") {
            continue;
          }
          const std::string* page = atlas.attribute("Name");
          if (page == nullptr || page->empty()) {
            continue;
          }
          for (const auto& source : atlas.children) {
            if (source.name != "SourceTexture") {
              continue;
            }
            const std::string* source_name = source.attribute("Name");
            const std::string* offset = source.attribute("OffsetAndScale");
            if (source_name == nullptr || offset == nullptr) {
              continue;
            }
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (std::sscanf(offset->c_str(), "%lf %lf %lf %lf", &values[0], &values[1], &values[2],
                            &values[3]) != 4) {
              continue;
            }
            if (!(values[2] > 0.0) || !(values[3] > 0.0)) {
              continue;
            }
            IconRegion region;
            region.page = *page;
            region.ox = values[0];
            region.oy = values[1];
            region.sx = values[2];
            region.sy = values[3];
            regions.emplace(lower_ascii(*source_name), std::move(region));
          }
        }
      } catch (const std::exception&) {
        // Skip unreadable atlas documents; the icon simply falls back to the
        // loose resource lookup.
      }
    }
  }

  const PageImage* page_image(const std::string& page) {
    const std::string key = lower_ascii(page);
    if (const auto found = pages.find(key); found != pages.end()) {
      return found->second.width > 0 ? &found->second : nullptr;
    }
    PageImage decoded;
    if (manager != nullptr) {
      try {
        const auto resolution = manager->resolve(page);
        if (!resolution.missing() && resolution.winner.has_value()) {
          const auto bytes = manager->read_resolution(resolution);
          if (!bytes.empty()) {
            const auto dds = dao::render::parse_dds(bytes, page);
            decoded.width = static_cast<int>(dds.header.width);
            decoded.height = static_cast<int>(dds.header.height);
            decoded.rgba = dao::render::decode_rgba8(dds);
          }
        }
      } catch (const std::exception&) {
        decoded = PageImage{};
      }
    }
    const auto [it, inserted] = pages.emplace(key, std::move(decoded));
    return it->second.width > 0 ? &it->second : nullptr;
  }

};

InventoryMenuRenderer::InventoryMenuRenderer(const std::filesystem::path& art_directory,
                                             const dao::content::ResourceManager* manager)
    : impl_(std::make_unique<Impl>()) {
  impl_->manager = manager;
  impl_->art.load(art_directory);
  impl_->art_ready = impl_->art.base.valid();
  impl_->title24 = load_ui_font(manager, "nogard.ttf", 24, true);
  impl_->title18 = load_ui_font(manager, "nogard.ttf", 18, true);
  impl_->title14 = load_ui_font(manager, "nogard.ttf", 14, true);
  impl_->title12 = load_ui_font(manager, "nogard.ttf", 12, true);
  impl_->body14 = load_ui_font(manager, "nogard_text.ttf", 14, false);
  impl_->body12 = load_ui_font(manager, "nogard_text.ttf", 12, false);
  impl_->body11 = load_ui_font(manager, "nogard_text.ttf", 11, false);
  impl_->ensure_regions();
}

InventoryMenuRenderer::~InventoryMenuRenderer() = default;
InventoryMenuRenderer::InventoryMenuRenderer(InventoryMenuRenderer&&) noexcept = default;
InventoryMenuRenderer& InventoryMenuRenderer::operator=(InventoryMenuRenderer&&) noexcept =
    default;

bool InventoryMenuRenderer::ready() const { return impl_ != nullptr && impl_->art_ready; }

namespace {

const InventoryMenuImage& pick_image(const InventoryMenuImage& first,
                                     const InventoryMenuImage& second) {
  return first.valid() ? first : second;
}

}  // namespace

const InventoryMenuImage* InventoryMenuRenderer::item_icon(const std::string& name) const {
  if (impl_ == nullptr || name.empty() || impl_->manager == nullptr) {
    return nullptr;
  }
  const std::string key = lower_ascii(name);
  if (const auto found = impl_->icon_cache.find(key); found != impl_->icon_cache.end()) {
    return found->second.valid() ? &found->second : nullptr;
  }
  // Build the atlas index lazily (item icons are resolved by name from UTI
  // ``Icon`` fields like "ico_longsword.dds" -> atl_shared_dxt5_dat.xml).
  InventoryMenuImage image;
  Impl& impl = *impl_;
  impl.ensure_regions();
  const auto region = impl.regions.find(key);
  if (region != impl.regions.end()) {
    const auto* page = impl.page_image(region->second.page);
    if (page != nullptr) {
      const int x0 = std::max(0, static_cast<int>(region->second.ox * page->width));
      const int y0 = std::max(0, static_cast<int>(region->second.oy * page->height));
      const int crop_w =
          std::min(page->width - x0, static_cast<int>(region->second.sx * page->width));
      const int crop_h =
          std::min(page->height - y0, static_cast<int>(region->second.sy * page->height));
      if (crop_w > 0 && crop_h > 0) {
        image.width = crop_w;
        image.height = crop_h;
        image.rgba.resize(static_cast<std::size_t>(crop_w) * crop_h * 4);
        for (int row = 0; row < crop_h; ++row) {
          const auto* src =
              page->rgba.data() +
              (static_cast<std::size_t>(y0 + row) * page->width + x0) * 4;
          std::memcpy(image.rgba.data() + static_cast<std::size_t>(row) * crop_w * 4, src,
                      static_cast<std::size_t>(crop_w) * 4);
        }
      }
    }
  }
  auto [it, inserted] = impl.icon_cache.emplace(key, std::move(image));
  return it->second.valid() ? &it->second : nullptr;
}

void InventoryMenuRenderer::render(
    std::vector<std::uint8_t>& canvas, int width, int height, const InventoryMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize) const {
  if (impl_ == nullptr || canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  const double scale = std::min(width / 1920.0, height / 1080.0);
  impl_->ensure_font_scale(scale);
  const int origin_x = static_cast<int>(std::lround((width - kStageWidth * scale) / 2.0));
  const int origin_y = static_cast<int>(std::lround((height - kStageHeight * scale) / 2.0));
  const auto px = [&](double value) {
    return origin_x + static_cast<int>(std::lround(value * scale));
  };
  const auto py = [&](double value) {
    return origin_y + static_cast<int>(std::lround(value * scale));
  };
  const auto ps = [&](double value) {
    return std::max(1, static_cast<int>(std::lround(value * scale)));
  };
  const auto localize_text = [&](std::uint32_t strref, std::string_view fallback) {
    if (localize) {
      std::string text = localize(strref, fallback);
      if (!text.empty()) {
        return text;
      }
    }
    return std::string(fallback);
  };
  const auto center_text = [&](const FontFace& face, const std::string& text, double center_x,
                               double baseline, const std::uint8_t colour[4]) {
    const int text_width = face.text_width(text);
    const int pen = px(center_x) - text_width / 2;
    draw_text(canvas, width, height, face, text, pen,
              py(baseline) - face.line_height() / 2 + face.ascent() / 2 + face.ascent() / 8,
              colour);
  };
  const auto baseline_text = [&](const FontFace& face, const std::string& text, double x,
                                 double baseline, const std::uint8_t colour[4]) {
    draw_text(canvas, width, height, face, text, px(x),
              py(baseline) - face.line_height() / 2 + face.ascent() / 2 + face.ascent() / 8,
              colour);
  };
  const auto right_text = [&](const FontFace& face, const std::string& text, double right_x,
                              double baseline, const std::uint8_t colour[4]) {
    const int text_width = face.text_width(text);
    draw_text(canvas, width, height, face, text, px(right_x) - text_width,
              py(baseline) - face.line_height() / 2 + face.ascent() / 2 + face.ascent() / 8,
              colour);
  };
  const auto& art = impl_->art;

  // Dim the live scene and HUD behind the book like the original screen. The
  // bookback BlackBack layer is dropped at bake time so the canvas stays
  // transparent outside the open book; the scrim (measured HUD brightness
  // ratio ~0.53) darkens everything behind.
  std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
  for (std::size_t index = 3; index < canvas.size(); index += 4) {
    canvas[index] = 120;
  }

  blit_image(canvas, width, height, px(0.0), py(0.0), ps(kStageWidth), ps(kStageHeight),
             art.base, 1.0);

  // ---- Left page: Equipment ----
  if (impl_->title24) {
    center_text(*impl_->title24, localize_text(0, "Equipment"), kHeaderLeftCenterX,
                kHeaderBaseline, kInk);
    center_text(*impl_->title24, localize_text(0, "Party Inventory"), kHeaderRightCenterX,
                kHeaderBaseline, kInk);
  }

  const InventoryCharacterView* character = state.current_character();
  if (character != nullptr) {
    // Character name and selector arrows.
    if (impl_->title18) {
      center_text(*impl_->title18, character->name, kNameCenterX, kNameBaseline, kInk);
    }
    for (int side = 0; side < 2; ++side) {
      const int state_index = state.hover_arrow == side ? 1 : 0;
      const auto& arrow = pick_image(art.arrow[side][state_index], art.arrow[side][0]);
      blit_image(canvas, width, height,
                 px(side == 0 ? kArrowLeftX : kArrowRightX), py(kArrowY), ps(kArrowW),
                 ps(kArrowH), arrow, 1.0);
    }

    // Paper-doll render inside the black panel, then the stat readouts on top.
    if (character->paperdoll.valid()) {
      blit_clipped(canvas, width, height, px(kPanelX), py(kPanelY), ps(kPanelW), ps(kPanelH),
                   character->paperdoll.rgba.data(), character->paperdoll.width,
                   character->paperdoll.height, px(kPanelX), py(kPanelY), ps(kPanelW),
                   ps(kPanelH));
    }
    if (impl_->body12) {
      const auto& face = *impl_->body12;
      const std::string health =
          std::to_string(character->health) + " / " + std::to_string(character->max_health);
      const std::string resource =
          std::to_string(character->resource) + " / " + std::to_string(character->max_resource);
      char fatigue_text[32];
      if (character->fatigue > 0.0) {
        std::snprintf(fatigue_text, sizeof(fatigue_text), "-%.1f%%", character->fatigue);
      } else if (character->fatigue < 0.0) {
        std::snprintf(fatigue_text, sizeof(fatigue_text), "%.1f%%", -character->fatigue);
      } else {
        std::snprintf(fatigue_text, sizeof(fatigue_text), "0.0%%");
      }
      baseline_text(face, health, kStatTextX, kStatBoxTop[0] + kStatBaselineOffset, kWhite);
      baseline_text(face, resource, kStatTextX, kStatBoxTop[1] + kStatBaselineOffset, kWhite);
      baseline_text(face, fatigue_text, kStatTextX, kStatBoxTop[2] + kStatBaselineOffset,
                    kWhite);
      char number[32];
      std::snprintf(number, sizeof(number), "%.0f", character->armor);
      baseline_text(face, number, kStatTextX, kStatBoxTop[3] + kStatBaselineOffset,
                    character->armor_green ? kGreen : kWhite);
      std::snprintf(number, sizeof(number), "%.0f", character->defense);
      baseline_text(face, number, kStatTextX, kStatBoxTop[4] + kStatBaselineOffset,
                    character->defense_green ? kGreen : kWhite);
      std::snprintf(number, sizeof(number), "%.0f", character->attack);
      baseline_text(face, number, kStatTextX, kStatBoxTop[5] + kStatBaselineOffset,
                    character->attack_green ? kGreen : kWhite);
      std::snprintf(number, sizeof(number), "%.1f", character->damage);
      baseline_text(face, number, kStatTextX, kStatBoxTop[6] + kStatBaselineOffset,
                    character->damage_green ? kGreen : kWhite);
    }

    // Equipped item icons over the slot backgrounds (which replace the baked
    // empty-slot silhouette), highlight ring on hover.
    for (std::size_t slot = 0; slot < kInventorySlotCount; ++slot) {
      const double slot_x = kSlotOrigin[slot][0];
      const double slot_y = kSlotOrigin[slot][1];
      const auto& icon_name = character->slot_icons[slot];
      if (!icon_name.empty()) {
        if (art.slot_bg.valid()) {
          // Replace the baked empty-slot silhouette with bare slot chrome so
          // the item art sits on the plain recessed background.
          blit_image(canvas, width, height, px(slot_x), py(slot_y), ps(art.slot_bg.width),
                     ps(art.slot_bg.height), art.slot_bg, 1.0);
        }
        if (const auto* icon = item_icon(icon_name); icon != nullptr) {
          // Item art fills the 58x58 Empty_mc box at slot +(11,11).
          blit_image(canvas, width, height, px(slot_x + kSlotIconInset),
                     py(slot_y + kSlotIconInset), ps(58.0), ps(58.0), *icon, 1.0);
        }
      }
      if (state.hover_slot == static_cast<int>(slot) && art.slot_highlight.valid()) {
        blit_image(canvas, width, height, px(slot_x - 6.0), py(slot_y - 6.0),
                   ps(art.slot_highlight.width), ps(art.slot_highlight.height),
                   art.slot_highlight, 1.0);
      }
    }
  }

  // XP label (the baked chrome omits the EditText layer) and lock icon.
  if (impl_->title14) {
    right_text(*impl_->title14, "XP", kXpLabelRightX, kXpLabelBaseline, kGold);
  }
  if (art.lock_icon.valid()) {
    blit_image(canvas, width, height, px(kLockX), py(kLockY), ps(kLockW), ps(kLockH),
               art.lock_icon, state.hover_lock ? 1.0 : 0.9);
  }

  // ---- Right page: Party Inventory ----
  if (const auto& close = state.hover_close ? art.close_hover : art.close_normal;
      close.valid()) {
    blit_image(canvas, width, height, px(897.45), py(60.5), ps(close.width), ps(close.height),
               close, 1.0);
  }

  // Money: baked pouch icon + HTMLMoney text in the ItemUtils.FormatMoneyString
  // format (100 copper = 1 silver, 100 silver = 1 gold): "<n>+gold <n>+silver
  // <n>+copper" dropping zero higher denominations (gold shown when >0, silver
  // when gold is 0 and silver > 0; copper always).
  if (impl_->body14) {
    const int total = std::max(0, state.money);
    const int gold = total / 10000;
    const int silver = (total % 10000) / 100;
    const int copper = total % 100;
    struct MoneyPart {
      int amount = 0;
      const char* coin = nullptr;
    };
    std::vector<MoneyPart> parts;
    if (gold > 0) {
      parts.push_back({gold, "ico_gold.dds"});
      parts.push_back({silver, "ico_silver.dds"});
    } else if (silver > 0) {
      parts.push_back({silver, "ico_silver.dds"});
    }
    parts.push_back({copper, "ico_copper.dds"});
    double cursor_x = kMoneyTextX;
    for (std::size_t index = 0; index < parts.size(); ++index) {
      const std::string digits = std::to_string(parts[index].amount);
      baseline_text(*impl_->body14, digits, cursor_x, kMoneyBaseline, kGold);
      cursor_x += std::max(0, impl_->body14->text_width(digits));
      if (const auto* coin = item_icon(parts[index].coin); coin != nullptr) {
        blit_image(canvas, width, height, px(cursor_x + 0.5), py(kMoneyCoinTop),
                   ps(coin->width), ps(coin->height), *coin, 1.0);
        cursor_x += coin->width + 1.0;
      }
      if (index + 1 < parts.size() && parts[index].coin != nullptr) {
        cursor_x += std::max(1, impl_->body14->text_width(" "));
      }
    }
  }

  // Sort dropdown: button art + current sort label (TitleFont 14 gold).
  {
    const auto& button = state.hover_sort == 2   ? pick_image(art.sort_down, art.sort_normal)
                         : state.hover_sort == 1 ? pick_image(art.sort_hover, art.sort_normal)
                                                 : art.sort_normal;
    blit_image(canvas, width, height, px(kSortX), py(kSortY), ps(kSortW), ps(kSortH), button,
               1.0);
    if (impl_->title14) {
      static const char* kSortFalls[kInventorySortModeCount] = {"Sort by type", "Sort by Name",
                                                                "Sort by newest"};
      const int mode = std::clamp(state.sort_mode, 0, kInventorySortModeCount - 1);
      baseline_text(*impl_->title14, localize_text(0, kSortFalls[mode]), kSortTextX,
                    kSortTextBaseline, kGold);
    }
  }

  // Category tab icons.
  for (std::size_t tab = 0; tab < kInventoryTabCount; ++tab) {
    const auto& image = (static_cast<int>(tab) == static_cast<int>(state.tab))
                            ? art.nav_selected[tab]
                            : pick_image(state.hover_tab == static_cast<int>(tab) ? art.nav_hover[tab]
                                                                                  : art.nav_normal[tab],
                                         art.nav_normal[tab]);
    const double canvas_x = 554.0 + kTabLocalX[tab] - kNavAnchor;
    const double canvas_y = 133.0 + kTabLocalY - kNavAnchor;
    blit_image(canvas, width, height, px(canvas_x), py(canvas_y), ps(kTabCanvas), ps(kTabCanvas),
               image, 1.0);
  }

  // Inventory rows.
  const auto display = state.display_items();
  const std::size_t selected_row = state.selected_row();
  const int scroll =
      std::clamp(state.list_scroll, 0, std::max(0, static_cast<int>(display.size()) - kListVisibleRows));
  for (int row = 0; row < kListVisibleRows; ++row) {
    const int index_pos = scroll + row;
    if (index_pos < 0 || index_pos >= static_cast<int>(display.size())) {
      break;
    }
    const int item_index = display[static_cast<std::size_t>(index_pos)];
    const auto& item = state.items[static_cast<std::size_t>(item_index)];
    const double row_x = kListX;
    const double row_y = kListY + static_cast<double>(row) * kRowHeight;
    const bool selected = static_cast<std::size_t>(index_pos) == selected_row;
    const bool hovered = state.hover_row == row;
    const bool highlighted = hovered || selected;

    // Hover/selected square gold frame (ItemEntry roll state PendingHighlight,
    // PendingHighlight placed (1.8,3.8) scale 0.7714 around the icon).
    if (highlighted && art.entry_highlight.valid()) {
      blit_image(canvas, width, height, px(row_x + kPendingHighlightX),
                 py(row_y + kPendingHighlightY), ps(kPendingHighlightSize),
                 ps(kPendingHighlightSize), art.entry_highlight, 1.0);
    }

    // 36x36 beveled icon frame (inventory_I4E) behind the 32x32 item icon.
    if (art.icon_frame.valid()) {
      blit_image(canvas, width, height, px(row_x + kRowFrameX), py(row_y + kRowFrameY),
                 ps(kRowFrameSize), ps(kRowFrameSize), art.icon_frame, 1.0);
    }
    // Item icon (32x32 at row +(2,4)).
    if (const auto* icon = item_icon(item.icon); icon != nullptr) {
      blit_image(canvas, width, height, px(row_x + kRowIconX), py(row_y + kRowIconY),
                 ps(kRowIconSize), ps(kRowIconSize), *icon, 1.0);
    }
    // Stack count "xN" at the icon's lower-right corner.
    if (item.stack > 1 && impl_->body12) {
      // ItemEntry StackSize markup: $BodyFont 12 white.
      const std::string stack_text = "x" + std::to_string(item.stack);
      const int text_w = impl_->body12->text_width(stack_text);
      draw_text(canvas, width, height, *impl_->body12, stack_text,
                px(row_x + kRowIconX + kRowIconSize - 1.0) - text_w,
                py(row_y + kRowIconY + kRowIconSize + 1.5), kWhite);
    }
    // Item name.
    if (impl_->title14) {
      baseline_text(*impl_->title14, item.name, row_x + kRowNameX, row_y + kRowNameBaseline,
                    highlighted ? kHighlightInk : kInk);
    }
    // Divider between rows (not after the last visible item).
    if (index_pos + 1 < static_cast<int>(display.size()) && row + 1 < kListVisibleRows) {
      const std::uint8_t divider[4] = {110, 76, 46, 255};
      const int line_y = py(row_y + kRowHeight - 1.0);
      if (line_y >= 0 && line_y < height) {
        const int x0 = px(row_x + 1.0);
        const int x1 = px(row_x + 338.0);
        for (int x = x0; x < x1; ++x) {
          const double edge = std::min(1.0, std::min(x - x0, x1 - 1 - x) / 24.0);
          blend_pixel(canvas, width, height, x, line_y, divider, 0.72 * edge);
        }
      }
    }
  }

  // ---- Scrollbar (visible only when the list overflows the viewport) ----
  {
    const int content_rows = static_cast<int>(display.size());
    const int max_scroll = std::max(0, content_rows - kListVisibleRows);
    if (max_scroll > 0 && art.scroll_shaft.valid()) {
      const int shaft_x = px(kScrollbarX + kScrollbarSliderX);
      const int shaft_top = py(kScrollbarTrackTop);
      const int shaft_width = ps(art.scroll_shaft.width);
      const int tile_height = ps(art.scroll_shaft.height);
      // Track_mc's 13x34 shape has a tiled fill: repeat the tile vertically.
      if (tile_height > 0) {
        int drawn = 0;
        const int total_height = ps(kScrollbarTrackH);
        while (drawn < total_height) {
          const int remaining = total_height - drawn;
          if (remaining >= tile_height) {
            blit_image(canvas, width, height, shaft_x, shaft_top + drawn, shaft_width,
                       tile_height, art.scroll_shaft, 1.0);
            drawn += tile_height;
          } else {
            const double fraction = static_cast<double>(remaining) / tile_height;
            blit_region(canvas, width, height, shaft_x, shaft_top + drawn, shaft_width,
                        remaining, art.scroll_shaft.rgba.data(), art.scroll_shaft.width,
                        art.scroll_shaft.height, 0.0, 0.0, art.scroll_shaft.width,
                        art.scroll_shaft.height * fraction, 1.0);
            drawn = total_height;
          }
        }
      }
      const double percent =
          static_cast<double>(std::clamp(state.list_scroll, 0, max_scroll)) / max_scroll;
      const double thumb_y = kScrollbarTrackTop + kScrollbarThumbRange * percent;
      const int thumb_state = state.scroll_drag ? 2 : (state.hover_scroll_thumb ? 1 : 0);
      if (art.scroll_thumb[static_cast<std::size_t>(thumb_state)].valid()) {
        const auto& thumb = art.scroll_thumb[static_cast<std::size_t>(thumb_state)];
        blit_image(canvas, width, height, px(kScrollbarThumbOriginX - kScrollbarThumbAnchor),
                   py(thumb_y - kScrollbarThumbAnchor), ps(thumb.width), ps(thumb.height),
                   thumb, 1.0);
      }
      const int up_state =
          state.hover_scroll_arrow == 0 ? 1 : 0;
      const int down_state =
          state.hover_scroll_arrow == 1 ? 1 : 0;
      if (art.scroll_arrow[0][static_cast<std::size_t>(up_state)].valid()) {
        const auto& up = art.scroll_arrow[0][static_cast<std::size_t>(up_state)];
        blit_image(canvas, width, height,
                   px(kScrollbarUpArrowOriginX - kScrollbarArrowAnchor),
                   py(kScrollbarUpArrowOriginY - kScrollbarArrowAnchor), ps(up.width),
                   ps(up.height), up, 1.0);
      }
      if (art.scroll_arrow[1][static_cast<std::size_t>(down_state)].valid()) {
        const auto& down = art.scroll_arrow[1][static_cast<std::size_t>(down_state)];
        blit_image(canvas, width, height,
                   px(kScrollbarDownArrowOriginX - kScrollbarArrowAnchor),
                   py(kScrollbarDownArrowOriginY - kScrollbarArrowAnchor), ps(down.width),
                   ps(down.height), down, 1.0);
      }
    }
  }

  // Capacity bar text (the bar art itself is baked) and fill marker.
  if (impl_->title12) {
    const std::string capacity_text =
        std::to_string(state.capacity) + " / " + std::to_string(state.capacity_max);
    center_text(*impl_->title12, capacity_text, kCapacityTextCenterX, kCapacityBaseline,
                kGold);
  }
  if (state.capacity_max > 0 && !art.capacity_frames.empty()) {
    const double ratio = std::clamp(static_cast<double>(state.capacity) /
                                        static_cast<double>(state.capacity_max),
                                    0.0, 1.0);
    // Inventory.as UpdateCapacity: gotoAndStop(size / max * totalFrames) on
    // the 100-frame Download_ProgressBar timeline.
    const int frame =
        std::clamp(static_cast<int>(std::lround(ratio * 100.0)), 0,
                   static_cast<int>(art.capacity_frames.size()) - 1);
    const auto& bar = art.capacity_frames[static_cast<std::size_t>(frame)];
    if (bar.valid()) {
      blit_image(canvas, width, height, px(kCapacityFrameX), py(kCapacityFrameY),
                 ps(bar.width), ps(bar.height), bar, 1.0);
    }
  }

  // ApprovalBar (SharedLibrary.ApprovalBar.UpdateApproval): only companions
  // present in the approval table show the bar; marker frame =
  // GotoAndStopPercent((rating+100)/200) -> round(percent*100) clamped 1..100.
  if (const auto* approval_character = state.current_character();
      approval_character != nullptr && approval_character->approval_enabled &&
      art.approval_bar.valid()) {
    blit_image(canvas, width, height,
               px(kApprovalOriginX - kApprovalBarAnchor),
               py(kApprovalOriginY - kApprovalBarAnchor), ps(art.approval_bar.width),
               ps(art.approval_bar.height), art.approval_bar, 1.0);
    if (art.approval_marker.valid()) {
      const double percent =
          std::clamp((static_cast<double>(approval_character->approval_rating) + 100.0) / 200.0,
                     0.0, 1.0);
      const int flash_frame = std::clamp(
          static_cast<int>(std::lround(percent * 100.0)), 1, 100);
      const int frame_index = flash_frame - 1;
      const double tx = kApprovalMarkerStart +
                        (kApprovalMarkerEnd - kApprovalMarkerStart) *
                            (static_cast<double>(frame_index) / 99.0);
      blit_image(canvas, width, height, px(kApprovalMarkerX + tx), py(kApprovalMarkerY),
                 ps(art.approval_marker.width), ps(art.approval_marker.height),
                 art.approval_marker, 1.0);
    }
  }

  // ---- Floating item tooltip (ItemEntry / EquipSlot DisplayTooltip) ----
  // SharedLibrary.Item sets TooltipType=MULTILINE_FLOATING (word wrap at
  // MaxTooltipWidth 240 after MinTooltipWidth 170), InitialDelay 0.2 s,
  // BodyFont 11 bold italic #ceb874; SetupEquipableTooltip's <header> renders
  // at font size 14 followed by the 165x1 linebreak image. Anchors live in
  // SharedLibrary.DisplayTooltip: host on the right half (x > 512) puts the
  // tooltip's top-right at the host's top-left with a 2+2 px offset, host on
  // the left half its top-left at host's top-right + 2+2. Background is
  // tooltips.gfx TooltipBackground (Tooltips_I26, 80x71) at (-9,-9); text at
  // (10,8); panel size = text + 46 x text + 34.
  const InventoryTooltip* hover_tooltip = nullptr;
  InventoryTooltip approval_tooltip;
  double host_x = 0.0;
  double host_y = 0.0;
  double host_w = 0.0;
  double host_h = 80.0;
  const bool tooltip_ready = state.hover_since >= 0.0 &&
                             state.time_seconds - state.hover_since >= 0.2;
  if (tooltip_ready) {
    if (state.hover_slot >= 0 && state.hover_slot < kInventorySlotCount) {
      const auto* slot_character = state.current_character();
      if (slot_character != nullptr) {
        const auto& slot_tooltip =
            slot_character->slot_tooltips[static_cast<std::size_t>(state.hover_slot)];
        if (!slot_tooltip.empty()) {
          hover_tooltip = &slot_tooltip;
          host_x = kSlotOrigin[static_cast<std::size_t>(state.hover_slot)][0];
          host_y = kSlotOrigin[static_cast<std::size_t>(state.hover_slot)][1];
          host_w = 80.0;
          host_h = 80.0;
        }
      }
    } else if (state.hover_row >= 0 && state.hover_row < kListVisibleRows) {
      const int hover_index_pos =
          std::clamp(state.list_scroll, 0, std::max(0, static_cast<int>(display.size()) - kListVisibleRows)) +
          state.hover_row;
      if (hover_index_pos >= 0 && hover_index_pos < static_cast<int>(display.size())) {
        const auto& hover_item =
            state.items[static_cast<std::size_t>(display[static_cast<std::size_t>(hover_index_pos)])];
        if (!hover_item.tooltip.empty()) {
          hover_tooltip = &hover_item.tooltip;
          host_x = kListX;
          host_y = kListY + static_cast<double>(state.hover_row) * kRowHeight;
          host_w = kListW;
          host_h = kRowHeight;
        }
      }
    } else if (state.hover_approval) {
      if (const auto* approval_character = state.current_character();
          approval_character != nullptr && approval_character->approval_enabled) {
        // SharedLibrary.ApprovalBar.UpdateApprovalTooltip:
        // "<LOC_APPROVAL>: [+]<rating>[(<description>)]\n\n<LOC_APPROVAL_DESC>"
        std::string first = localize_text(371241, "Approval") + ": ";
        if (approval_character->approval_rating > 0) {
          first += "+";
        }
        first += std::to_string(approval_character->approval_rating);
        std::string description =
            approval_character->approval_description_strref != 0
                ? localize_text(approval_character->approval_description_strref, "")
                : std::string();
        if (description.empty()) {
          description = approval_character->approval_description;
        }
        if (!description.empty()) {
          first += " (" + description + ")";
        }
        approval_tooltip.header.clear();
        approval_tooltip.lines.push_back({first, false});
        approval_tooltip.lines.push_back({std::string(), false});
        approval_tooltip.lines.push_back(
            {localize_text(371483, "Party approval description"), false});
        approval_tooltip.min_width = 170;
        approval_tooltip.max_width = 200;
        approval_tooltip.anchor_bottom = true;
        hover_tooltip = &approval_tooltip;
        host_x = kApprovalHitX;
        host_y = kApprovalHitY;
        host_w = kApprovalHitW;
        host_h = kApprovalHitH;
      }
    }
  }
  if (hover_tooltip != nullptr && impl_->body11 && impl_->body14 && art.tooltip_bg.valid()) {
    const int max_width = ps(hover_tooltip->max_width);
    const int min_width = ps(hover_tooltip->min_width);
    std::vector<std::string> header_lines;
    if (!hover_tooltip->header.empty()) {
      header_lines = wrap_tooltip_lines(*impl_->body14, hover_tooltip->header, max_width);
    }
    std::vector<std::pair<std::string, std::uint8_t>> body_lines;
    for (const auto& line : hover_tooltip->lines) {
      const std::uint8_t line_colour = line.green ? 2 : (line.red ? 1 : 0);
      for (auto& wrapped : wrap_tooltip_lines(*impl_->body11, line.text, max_width)) {
        body_lines.emplace_back(std::move(wrapped), line_colour);
      }
    }
    int content_width = 0;
    for (const auto& line : header_lines) {
      content_width = std::max(content_width, impl_->body14->text_width(line));
    }
    for (const auto& line : body_lines) {
      content_width = std::max(content_width, impl_->body11->text_width(line.first));
    }
    const int field_width = std::clamp(content_width, min_width, max_width);
    const int header_line_h = impl_->body14->line_height();
    const int body_line_h = impl_->body11->line_height();
    const int gap_before_separator = ps(4.0);
    const int separator_h = std::max(1, ps(1.0));
    const int gap_after_separator = ps(6.0);
    int text_height = static_cast<int>(header_lines.size()) * header_line_h;
    if (!body_lines.empty()) {
      if (!header_lines.empty()) {
        text_height += gap_before_separator + separator_h + gap_after_separator;
      }
      text_height += static_cast<int>(body_lines.size()) * body_line_h;
    }
    const int panel_w = field_width + ps(46.0);
    const int panel_h = std::max(ps(28.0), text_height + ps(34.0));
    int panel_left = host_x > kStageWidth * 0.5
                         ? px(host_x) - ps(4.0) - panel_w
                         : px(host_x) + ps(host_w) + ps(4.0);
    int panel_top = py(host_y);
    if (hover_tooltip->anchor_bottom) {
      panel_left = px(host_x + host_w * 0.5) - panel_w / 2;
      panel_top = py(host_y) - ps(4.0) - panel_h;
    }
    panel_left = std::clamp(panel_left, px(0.0), px(kStageWidth) - panel_w);
    panel_top = std::clamp(panel_top, py(0.0), py(kStageHeight) - panel_h);
    blit_nine_slice(canvas, width, height, panel_left, panel_top, panel_w, panel_h, art.tooltip_bg,
                    24.5, 24.25, 56.5, 48.75, 1.0);
    const int text_x = panel_left + ps(19.0);
    int cursor_y = panel_top + ps(17.0);
    for (const auto& line : header_lines) {
      draw_text(canvas, width, height, *impl_->body14, line, text_x, cursor_y + impl_->body14->ascent(),
                kGold);
      cursor_y += header_line_h;
    }
    if (!body_lines.empty()) {
      if (!header_lines.empty()) {
        cursor_y += gap_before_separator;
        const int line_width = std::min(ps(165.0), field_width);
        const int sep_y = cursor_y;
        if (sep_y >= 0 && sep_y < height) {
          for (int x = text_x; x < text_x + line_width && x < width; ++x) {
            blend_pixel(canvas, width, height, x, sep_y, kGold, 0.55);
          }
        }
        cursor_y += separator_h + gap_after_separator;
      }
      for (const auto& line : body_lines) {
        const std::uint8_t* line_colour =
            line.second == 0 ? kGold : (line.second == 1 ? kTooltipRed : kTooltipGreen);
        draw_text(canvas, width, height, *impl_->body11, line.first, text_x,
                  cursor_y + impl_->body11->ascent(), line_colour);
        cursor_y += body_line_h;
      }
    }
  }

  // ---- Simple floating tooltips (CloseButton / Capacity_mc / category) ----
  // SharedLibrary DisplayTooltip SIMPLE_FLOATING: HostAnchor TOP, Tooltip
  // Anchor BOTTOM for CloseButton (LOC_CLOSE 371224), Capacity_mc
  // (LOC_CAPACITY 377713) and ItemCategoryButton (LOC_CATEGORY_* 363227..);
  // tooltip is horizontally centred on the host and sits Offset(2)+2 px
  // above it. Text BodyFont 11 bold italic #ceb874, no word wrap; the
  // background keeps its original 71 px height and its width is
  // text.width + x*2 + 2 plus the 9 px edge extensions (text.width + 40).
  if (hover_tooltip == nullptr && tooltip_ready && impl_->body11 && art.tooltip_bg.valid()) {
    std::string simple_text;
    double simple_host_x = 0.0;
    double simple_host_y = 0.0;
    double simple_host_w = 0.0;
    if (state.hover_close) {
      simple_text = localize_text(371224, "Close");
      simple_host_x = 897.45;
      simple_host_y = 60.5;
      simple_host_w = 27.0;
    } else if (state.hover_capacity) {
      simple_text = localize_text(377713, "Capacity");
      simple_host_x = 545.0;
      simple_host_y = 624.0;
      simple_host_w = 348.0;
    } else if (state.hover_tab >= 0 && state.hover_tab < kInventoryTabCount) {
      static constexpr std::array<std::uint32_t, kInventoryTabCount> kCategoryStrrefs = {
          363227u, 363228u, 363229u, 363230u, 363231u, 393726u, 363232u};
      static constexpr std::array<const char*, kInventoryTabCount> kCategoryFallbacks = {
          "All", "Weapons", "Armor", "Accessories", "Other", "Crafting", "Plot"};
      const auto tab_index = static_cast<std::size_t>(state.hover_tab);
      simple_text = localize_text(kCategoryStrrefs[tab_index], kCategoryFallbacks[tab_index]);
      simple_host_x = 554.0 + kTabLocalX[tab_index] + 8.0;
      simple_host_y = 136.0;
      simple_host_w = 40.0;
    }
    if (!simple_text.empty()) {
      const int text_width = impl_->body11->text_width(simple_text);
      const int panel_w = text_width + ps(40.0);
      const int panel_h = ps(static_cast<double>(art.tooltip_bg.height));
      int panel_left = px(simple_host_x + simple_host_w * 0.5) - panel_w / 2;
      int panel_top = py(simple_host_y) - panel_h - ps(4.0);
      panel_left = std::clamp(panel_left, px(0.0), px(kStageWidth) - panel_w);
      panel_top = std::clamp(panel_top, py(0.0), py(kStageHeight) - panel_h);
      blit_nine_slice(canvas, width, height, panel_left, panel_top, panel_w, panel_h,
                      art.tooltip_bg, 24.5, 24.25, 56.5, 48.75, 1.0);
      draw_text(canvas, width, height, *impl_->body11, simple_text, panel_left + ps(19.0),
                panel_top + ps(17.0) + impl_->body11->ascent(), kGold);
    }
  }
}

// ---------------------------------------------------------------------------
// Hit tests (stage coordinates)

bool InventoryMenuRenderer::close_at(double sx, double sy) const {
  return sx >= 895.0 && sx < 927.0 && sy >= 60.0 && sy < 86.0;
}

int InventoryMenuRenderer::tab_at(double sx, double sy) const {
  // Category icons sit at stage y ~140..172 (ItemCategories 554,133 + local
  // -9, 80px canvas anchor 12) — keep the hit band below the sort picker.
  if (sy < 128.0 || sy >= 176.0) {
    return -1;
  }
  for (std::size_t tab = 0; tab < kInventoryTabCount; ++tab) {
    const double x0 = 554.0 + kTabLocalX[tab] - 2.0;
    if (sx >= x0 && sx < x0 + kTabHitW) {
      return static_cast<int>(tab);
    }
  }
  return -1;
}

int InventoryMenuRenderer::arrow_at(double sx, double sy) const {
  if (sy < kArrowY || sy >= kArrowY + kArrowH) {
    return -1;
  }
  if (sx >= kArrowLeftX && sx < kArrowLeftX + kArrowW) {
    return 0;
  }
  if (sx >= kArrowRightX && sx < kArrowRightX + kArrowW) {
    return 1;
  }
  return -1;
}

int InventoryMenuRenderer::sort_at(double sx, double sy) const {
  if (sx >= kSortX && sx < kSortX + kSortW && sy >= kSortY && sy < kSortY + kSortH) {
    return 1;
  }
  return -1;
}

int InventoryMenuRenderer::row_at(const InventoryMenuState& state, double sx, double sy) const {
  if (sx < kListX || sx >= kListX + 360.0 || sy < kListY || sy >= kListY + kListH) {
    return -1;
  }
  // The visible Scrollbar_mc overlays the right edge of the list rows.
  if (static_cast<int>(state.display_items().size()) > kListVisibleRows &&
      scrollbar_at(sx, sy) >= 0) {
    return -1;
  }
  const int row = static_cast<int>((sy - kListY) / kRowHeight);
  if (row < 0 || row >= kListVisibleRows) {
    return -1;
  }
  const auto display = state.display_items();
  const int index_pos = state.list_scroll + row;
  if (index_pos < 0 || index_pos >= static_cast<int>(display.size())) {
    return -1;
  }
  return row;
}

int InventoryMenuRenderer::slot_at(double sx, double sy) const {
  for (std::size_t slot = 0; slot < kInventorySlotCount; ++slot) {
    const double x0 = kSlotOrigin[slot][0];
    const double y0 = kSlotOrigin[slot][1];
    if (sx >= x0 && sx < x0 + 74.0 && sy >= y0 && sy < y0 + 74.0) {
      return static_cast<int>(slot);
    }
  }
  return -1;
}

bool InventoryMenuRenderer::lock_at(double sx, double sy) const {
  return sx >= kLockX && sx < kLockX + kLockW && sy >= kLockY && sy < kLockY + kLockH;
}

bool InventoryMenuRenderer::capacity_at(double sx, double sy) const {
  // Capacity_mc host = ProgressBar_mc (545,624.1) + fill 348x28 (Downloads
  // Timeline at (547.3,628.15), progress shape 356x18, count text inside).
  return sx >= 545.0 && sx < 893.0 && sy >= 624.0 && sy < 652.0;
}

bool InventoryMenuRenderer::approval_at(double sx, double sy) const {
  return sx >= kApprovalHitX && sx < kApprovalHitX + kApprovalHitW &&
         sy >= kApprovalHitY && sy < kApprovalHitY + kApprovalHitH;
}

int InventoryMenuRenderer::scrollbar_at(double sx, double sy) const {
  if (sx < 899.0 || sx >= 931.0) {
    return -1;
  }
  // UpArrow_mc HitArea_mc at up-sprite local (-6,1), 21x21.
  if (sy >= 173.0 && sy < 194.0) {
    return 0;
  }
  // DownArrow_mc HitArea_mc at down-sprite local (-5,4), 21x21.
  if (sy >= kScrollbarDownArrowOriginY + 4.0 && sy < kScrollbarDownArrowOriginY + 25.0) {
    return 1;
  }
  if (sy >= 194.0 && sy < kScrollbarDownArrowOriginY + 4.0) {
    return 2;
  }
  return -1;
}

bool InventoryMenuRenderer::scrollbar_thumb_at(double sy,
                                               const InventoryMenuState& state) const {
  const auto display = state.display_items();
  const int max_scroll = std::max(0, static_cast<int>(display.size()) - kListVisibleRows);
  if (max_scroll <= 0) {
    return false;
  }
  const double percent =
      static_cast<double>(std::clamp(state.list_scroll, 0, max_scroll)) / max_scroll;
  const double thumb_top = kScrollbarTrackTop + kScrollbarThumbRange * percent;
  // Thumb_mc HitArea_mc = shape 212 21x21 scaled 0.9 x 1.38 at local (3,0) ->
  // 18.9 x 29 px; allow the full visual 34 px height for forgiving grabs.
  return sy >= thumb_top && sy < thumb_top + kScrollbarThumbH;
}

int InventoryMenuRenderer::scroll_row_at(double sy, int content_rows) const {
  const int max_scroll = std::max(0, content_rows - kListVisibleRows);
  if (max_scroll <= 0) {
    return 0;
  }
  const double percent = std::clamp((sy - kScrollbarTrackTop) / kScrollbarThumbRange, 0.0, 1.0);
  return std::clamp(static_cast<int>(std::lround(percent * max_scroll)), 0, max_scroll);
}

int InventoryMenuRenderer::scroll_row_for_drag(double sy, double grab, int content_rows) const {
  const int max_scroll = std::max(0, content_rows - kListVisibleRows);
  if (max_scroll <= 0) {
    return 0;
  }
  const double percent =
      std::clamp((sy - kScrollbarTrackTop - grab) / kScrollbarThumbRange, 0.0, 1.0);
  return std::clamp(static_cast<int>(std::lround(percent * max_scroll)), 0, max_scroll);
}

int InventoryMenuRenderer::scrollbar_arrow_step(int content_rows) const {
  const int max_scroll = std::max(0, content_rows - kListVisibleRows);
  if (max_scroll <= 0) {
    return 0;
  }
  // Scrollbar arrows ChangeValueBy(-10/+10) on the 0..100 ConstrainedInteger
  // percentage; integer row lists need at least one row per click.
  return std::max(1, static_cast<int>(std::lround(0.10 * max_scroll)));
}

double InventoryMenuRenderer::scrollbar_drag_grab(double sy, bool on_thumb,
                                                  const InventoryMenuState& state) const {
  const double y_rel = sy - kScrollbarTrackTop;
  if (!on_thumb) {
    // Slider.InitializeTrack onPressHitArea: ClickOffset = thumb centre.
    return kScrollbarThumbH * 0.5;
  }
  const auto display = state.display_items();
  const int max_scroll = std::max(0, static_cast<int>(display.size()) - kListVisibleRows);
  const double percent =
      max_scroll > 0
          ? static_cast<double>(std::clamp(state.list_scroll, 0, max_scroll)) / max_scroll
          : 0.0;
  return y_rel - kScrollbarThumbRange * percent;
}

void InventoryMenuRenderer::ensure_selection_visible(InventoryMenuState& state) const {
  const auto display = state.display_items();
  const int total = static_cast<int>(display.size());
  const int max_scroll = std::max(0, total - kListVisibleRows);
  state.list_scroll = std::clamp(state.list_scroll, 0, max_scroll);
  const std::size_t row = state.selected_row();
  if (row == kNoInventoryRow) {
    return;
  }
  const int index = static_cast<int>(row);
  if (index < state.list_scroll) {
    state.list_scroll = index;
  } else if (index >= state.list_scroll + kListVisibleRows) {
    state.list_scroll = index - kListVisibleRows + 1;
  }
  state.list_scroll = std::clamp(state.list_scroll, 0, max_scroll);
}

void InventoryMenuRenderer::scroll_list(InventoryMenuState& state, int delta_rows) const {
  const auto display = state.display_items();
  const int max_scroll = std::max(0, static_cast<int>(display.size()) - kListVisibleRows);
  state.list_scroll = std::clamp(state.list_scroll + delta_rows, 0, max_scroll);
  state.hover_row = -1;
}

}  // namespace dao::ui
