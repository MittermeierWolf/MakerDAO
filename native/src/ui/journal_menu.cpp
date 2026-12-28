#include "dao/ui/journal_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "dao/content/resource_manager.hpp"
#include "dao/render/dds.hpp"
#include "dao/ui/font_face.hpp"
#include "dao/ui/rich_text.hpp"

namespace dao::ui {

namespace {

constexpr int kStageWidth = 1024;
constexpr int kStageHeight = 768;
constexpr std::uint8_t kInk[4] = {57, 38, 18, 255};      // #392612 text on parchment
constexpr std::uint8_t kGold[4] = {206, 184, 116, 255};  // #ceb874 header + buttons
constexpr std::uint8_t kGoldDim[4] = {132, 120, 92, 255};
constexpr std::uint8_t kWhite[4] = {255, 255, 255, 255};
constexpr std::uint8_t kEnabledRed[4] = {156, 30, 24, 255};  // "Enabled" status
// journal.gfx ColorDefines.JOURNAL_TEXT_UPDATED / JOURNAL_TEXT_COMPLETE.
constexpr std::uint8_t kUpdatedInk[4] = {112, 46, 1, 255};   // #702e01 subplot update
constexpr std::uint8_t kCompleteInk[4] = {69, 69, 69, 255};  // #454545 subplot done

constexpr double kRowX = 94.0;
constexpr double kRowWidth = 369.0;
constexpr double kListX = 100.0;
constexpr double kListY = 235.0;
constexpr double kListW = 357.0;
constexpr double kListH = 331.0;
constexpr double kDescriptionX = 548.0;
constexpr double kDescriptionY = 145.0;
constexpr double kDescriptionW = 342.0;
constexpr double kDescriptionH = 495.0;
constexpr double kTitleX = 545.0;
constexpr double kTitleY = 103.0;
constexpr double kTitleW = 349.0;
constexpr double kHeaderTitleX = 124.5;
constexpr double kHeaderTitleY = 61.0;
constexpr double kHeaderTitleW = 307.4;
constexpr double kSubtitleX = 118.0;
constexpr double kSubtitleY = 99.0;
constexpr double kSubtitleW = 319.4;

constexpr int kGroupHeaderHeight = 40;
constexpr int kQuestRowHeight = 37;
constexpr int kCodexCellWidth = 48;
constexpr int kCodexCellHeight = 57;
constexpr int kCodexColumns = 6;
constexpr int kCodexIndentX = 31;
constexpr int kConversationRowHeight = 32;
constexpr double kContentRowHeight = 18.0;
// Downloadable Content (PRC) reading pane from journal.gfx OfferDetails:
// thumbnail at stage (547,110) 132x132, title to its right, status/created/
// release rows below, Information body from y350, scrollbar at x888.
constexpr double kContentThumbX = 547.0;
constexpr double kContentThumbY = 110.0;
constexpr double kContentThumbSize = 132.0;
constexpr double kContentTitleX = 680.0;
constexpr double kContentTitleY = 111.0;
constexpr double kContentTitleW = 204.0;
constexpr double kContentRightX = 889.0;
constexpr double kContentStatusY = 212.0;
constexpr double kContentCreatedY = 268.0;
constexpr double kContentReleaseY = 295.0;
constexpr double kContentInfoHeadingY = 326.0;
constexpr double kContentDescriptionX = 547.0;
constexpr double kContentDescriptionY = 350.0;
constexpr double kContentDescriptionW = 342.0;
constexpr double kContentDescriptionH = 272.0;
constexpr double kContentScrollbarX = 888.0;
constexpr double kContentScrollbarY = 108.0;
// journal.gfx places the shared Scrollbar component at (469,176) on the list
// page and (893,144) on the reading page; its AS stretches the slider to 486 px
// (the list mask height). The arrows keep their natural offsets while the
// shaft and diamond thumb follow the scroll position.
constexpr double kListScrollbarX = 469.0;
constexpr double kListScrollbarY = 176.0;
constexpr double kDescriptionScrollbarX = 893.0;
constexpr double kDescriptionScrollbarY = 144.0;
constexpr double kScrollbarHeight = 486.0;
constexpr double kScrollbarSliderTop = 29.0;    // Slider_mc y inside Scrollbar
constexpr double kScrollbarBottomInset = 64.0;  // down arrow + slider clearance

struct StageRect {
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
  [[nodiscard]] bool contains(double px, double py) const {
    return px >= x && py >= y && px < x + w && py < y + h;
  }
};

constexpr std::array<StageRect, kJournalTabCount> kTabHit = {{
    {180.0, 124.0, 48.0, 54.0},  // NavIco1 leaf
    {216.0, 117.0, 54.0, 57.0},  // NavIco2 check
    {258.0, 121.0, 49.0, 58.0},  // NavIco4 page
    {297.0, 124.0, 57.0, 54.0},  // NavIco5 speech
    {343.0, 125.0, 60.0, 55.0},  // NavIco6 chest
}};
// Root NavIcons_mc sits at (173,117); these are the NavIco placements inside
// its frame 20 (NavIcons.as). Baked icons are 100x100 with a (20,20) anchor.
constexpr std::array<std::array<double, 2>, kJournalTabCount> kTabAnchor = {{
    {173.0 + 0.0, 117.0 + 7.0},
    {173.0 + 42.0, 117.0 + 4.0},
    {173.0 + 84.0, 117.0 + 1.0},
    {173.0 + 125.0, 117.0 + 5.0},
    {173.0 + 169.0, 117.0 + 4.0},
}};
constexpr double kNavAnchor = 20.0;

struct RowLayout {
  std::size_t index = 0;
  JournalListRow::Kind kind = JournalListRow::Kind::QuestEntry;
  double x = 0.0;
  double y = 0.0;
  double w = 0.0;
  double h = 0.0;
};

constexpr std::array<const char*, kJournalTabCount> kTabFallbacks = {
    "Current Quests", "Completed Quests", "Codex", "Conversation History", "Downloadable Content"};
constexpr std::array<std::uint32_t, kJournalTabCount> kTabStrrefs = {336164, 336165, 336163, 336167,
                                                                     0};
constexpr std::uint32_t kStrrefTitle = 373297;
constexpr std::uint32_t kStrrefMakeActive = 299991;
constexpr std::uint32_t kStrrefMarkAllRead = 5000737;

std::string lower_ascii(std::string value) {
  for (char& character : value) {
    if (character >= 'A' && character <= 'Z') {
      character = static_cast<char>(character - 'A' + 'a');
    }
  }
  return value;
}

JournalMenuImage load_image_file(const std::filesystem::path& path) {
  JournalMenuImage image;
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

JournalMenuImage load_content_image(const dao::content::ResourceManager* manager,
                                    const std::string& resource_name) {
  JournalMenuImage image;
  if (manager == nullptr || resource_name.empty()) {
    return image;
  }
  std::string name = resource_name;
  if (name.size() < 4 || lower_ascii(name.substr(name.size() - 4)) != ".dds") {
    name += ".dds";
  }
  try {
    const auto resolution = manager->resolve(name);
    if (resolution.missing() || !resolution.winner.has_value()) {
      return image;
    }
    const auto bytes = manager->read_resolution(resolution);
    if (bytes.empty()) {
      return image;
    }
    const auto dds = dao::render::parse_dds(bytes, resource_name);
    image.width = static_cast<int>(dds.header.width);
    image.height = static_cast<int>(dds.header.height);
    image.rgba = dao::render::decode_rgba8(dds);
  } catch (const std::exception&) {
    return JournalMenuImage{};
  }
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

void fill_scrim(std::vector<std::uint8_t>& canvas, int width, int height, std::uint8_t alpha) {
  std::fill(canvas.begin(), canvas.end(), std::uint8_t{0});
  const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  for (std::size_t index = 3; index < count * 4; index += 4) {
    canvas[index] = alpha;
  }
}

void blend_pixel(std::vector<std::uint8_t>& canvas, int width, int height, int x, int y,
                 const std::uint8_t colour[4], double alpha, const StageRect* clip_pixels) {
  if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0.0) {
    return;
  }
  if (clip_pixels != nullptr) {
    if (static_cast<double>(x) < clip_pixels->x ||
        static_cast<double>(x) >= clip_pixels->x + clip_pixels->w ||
        static_cast<double>(y) < clip_pixels->y ||
        static_cast<double>(y) >= clip_pixels->y + clip_pixels->h) {
      return;
    }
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
      pixel[channel] = static_cast<std::uint8_t>(pixel[channel] * (1.0 - source_alpha) +
                                                 colour[channel] * source_alpha + 0.5);
    }
    pixel[3] = 255;
    return;
  }
  const double out_alpha = source_alpha + dest_alpha * (1.0 - source_alpha);
  for (int channel = 0; channel < 3; ++channel) {
    const double value =
        (colour[channel] * source_alpha + pixel[channel] * dest_alpha * (1.0 - source_alpha)) /
        out_alpha;
    pixel[channel] = static_cast<std::uint8_t>(std::clamp(value, 0.0, 255.0) + 0.5);
  }
  pixel[3] = static_cast<std::uint8_t>(std::clamp(out_alpha * 255.0, 0.0, 255.0) + 0.5);
}

void blit(std::vector<std::uint8_t>& canvas, int width, int height, int dst_x, int dst_y, int dst_w,
          int dst_h, const JournalMenuImage& image, double opacity, const StageRect* clip_pixels) {
  if (!image.valid() || dst_w <= 0 || dst_h <= 0 || opacity <= 0.0) {
    return;
  }
  const auto* source = image.rgba.data();
  const int source_w = image.width;
  const int source_h = image.height;
  const double base_opacity = std::clamp(opacity, 0.0, 1.0);
  if (dst_w == source_w && dst_h == source_h) {
    for (int y = 0; y < dst_h; ++y) {
      const int target_y = dst_y + y;
      if (target_y < 0 || target_y >= height) {
        continue;
      }
      if (clip_pixels != nullptr &&
          (target_y < clip_pixels->y || target_y >= clip_pixels->y + clip_pixels->h)) {
        continue;
      }
      for (int x = 0; x < dst_w; ++x) {
        const int target_x = dst_x + x;
        if (target_x < 0 || target_x >= width) {
          continue;
        }
        if (clip_pixels != nullptr &&
            (target_x < clip_pixels->x || target_x >= clip_pixels->x + clip_pixels->w)) {
          continue;
        }
        const std::uint8_t* sp = source + (static_cast<std::size_t>(y) * source_w + x) * 4;
        const double alpha = (sp[3] / 255.0) * base_opacity;
        if (alpha <= 0.0) {
          continue;
        }
        const std::uint8_t colour[4] = {sp[0], sp[1], sp[2], 255};
        blend_pixel(canvas, width, height, target_x, target_y, colour, alpha, nullptr);
      }
    }
    return;
  }
  for (int y = 0; y < dst_h; ++y) {
    const int target_y = dst_y + y;
    if (target_y < 0 || target_y >= height) {
      continue;
    }
    if (clip_pixels != nullptr &&
        (target_y < clip_pixels->y || target_y >= clip_pixels->y + clip_pixels->h)) {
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
      if (clip_pixels != nullptr &&
          (target_x < clip_pixels->x || target_x >= clip_pixels->x + clip_pixels->w)) {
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
        channels[channel] = (top * (1.0 - fy) + bottom * fy) / 255.0;
      }
      const double alpha = channels[3] * base_opacity;
      if (alpha <= 0.001) {
        continue;
      }
      const std::uint8_t colour[4] = {
          static_cast<std::uint8_t>(std::clamp(channels[0] * 255.0, 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[1] * 255.0, 0.0, 255.0) + 0.5),
          static_cast<std::uint8_t>(std::clamp(channels[2] * 255.0, 0.0, 255.0) + 0.5), 255};
      blend_pixel(canvas, width, height, target_x, target_y, colour, alpha, nullptr);
    }
  }
}

void draw_text(std::vector<std::uint8_t>& canvas, int width, int height, const FontFace& face,
               std::string_view text, int pen_x, int baseline, const std::uint8_t colour[4],
               double opacity, const StageRect* clip_pixels) {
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
                    baseline - metric.bearing_y + row, colour, (coverage / 255.0) * opacity,
                    clip_pixels);
      }
    }
    pen += metric.advance;
  }
}

void draw_text_span(std::vector<std::uint8_t>& canvas, int width, int height, const FontFace& face,
                    const RichTextSpan& span, int pen_x, int baseline, const std::uint8_t colour[4],
                    double opacity, const StageRect* clip_pixels) {
  if (face.pixel_height() <= 0 || span.text.empty()) {
    return;
  }
  const auto& atlas = face.atlas();
  int pen = pen_x;
  const int bold_offset = span.style.bold ? std::max(1, face.pixel_height() / 14) : 0;
  std::size_t index = 0;
  while (index < span.text.size()) {
    const auto& metric = face.glyph(next_utf8_codepoint(span.text, index));
    for (int row = 0; row < metric.height; ++row) {
      const int glyph_y = baseline - metric.bearing_y + row;
      const int italic_shift = span.style.italic ? std::max(0, baseline - glyph_y) / 6 : 0;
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
        const double alpha = (coverage / 255.0) * opacity;
        const int x = pen + metric.bearing_x + column + italic_shift;
        blend_pixel(canvas, width, height, x, glyph_y, colour, alpha, clip_pixels);
        if (bold_offset > 0) {
          blend_pixel(canvas, width, height, x + bold_offset, glyph_y, colour, alpha, clip_pixels);
        }
      }
    }
    pen += metric.advance;
  }
  if (span.style.underline) {
    const int underline_y = baseline + std::max(1, face.pixel_height() / 12);
    for (int x = pen_x; x < pen; ++x) {
      blend_pixel(canvas, width, height, x, underline_y, colour, opacity * 0.9, clip_pixels);
    }
  }
}

void draw_rich_line(std::vector<std::uint8_t>& canvas, int width, int height, const FontFace& face,
                    const RichTextLine& line, int x, int baseline, const std::uint8_t colour[4],
                    double opacity, const StageRect* clip_pixels, int max_width) {
  int pen = x;
  if (line.center && max_width > 0) {
    pen += std::max(0, (max_width - rich_line_width(face, line)) / 2);
  }
  for (const auto& span : line.spans) {
    draw_text_span(canvas, width, height, face, span, pen, baseline, colour, opacity, clip_pixels);
    pen += face.text_width(span.text);
  }
}

std::string strip_markup(std::string_view source) {
  std::string output;
  output.reserve(source.size());
  bool in_tag = false;
  for (std::size_t index = 0; index < source.size(); ++index) {
    const char character = source[index];
    if (character == '<') {
      // Codex strings carry a <summary>...</summary> block for list summaries;
      // the reading pane shows only the article body (the retail Codex right
      // pane starts at "Castle Highever has stood..." for Highever).
      if (source.substr(index, 9) == "<summary>") {
        const std::size_t close = source.find("</summary>", index + 9);
        if (close != std::string_view::npos) {
          index = close + 9;
          continue;
        }
      }
      in_tag = true;
      if (index + 1 < source.size() &&
          (source[index + 1] == 'b' || source[index + 1] == 'i' || source[index + 1] == 'p' ||
           source[index + 1] == '/' || source[index + 1] == 'f')) {
        // Opening/closing formatting tags only; keep literal < in prose.
      }
      continue;
    }
    if (character == '>') {
      if (in_tag) {
        in_tag = false;
      } else {
        output.push_back(character);
      }
      continue;
    }
    if (in_tag) {
      continue;
    }
    if (character == '\r') {
      continue;
    }
    if (character == '&') {
      const std::string_view rest = source.substr(index);
      if (rest.starts_with("&lt;")) {
        output.push_back('<');
        index += 3;
        continue;
      }
      if (rest.starts_with("&gt;")) {
        output.push_back('>');
        index += 3;
        continue;
      }
      if (rest.starts_with("&amp;")) {
        output.push_back('&');
        index += 4;
        continue;
      }
      if (rest.starts_with("&quot;")) {
        output.push_back('"');
        index += 5;
        continue;
      }
      if (rest.starts_with("&apos;")) {
        output.push_back('\'');
        index += 5;
        continue;
      }
    }
    if (character == '\t') {
      output.push_back(' ');
      continue;
    }
    output.push_back(character);
  }
  return output;
}

std::vector<std::string> wrap_text(const FontFace& face, std::string_view text, int max_width) {
  std::vector<std::string> lines;
  std::size_t line_start = 0;
  const std::string clean = strip_markup(text);
  const std::string_view view(clean);
  while (line_start <= view.size()) {
    const std::size_t newline = view.find('\n', line_start);
    const std::string_view paragraph = newline == std::string_view::npos
                                           ? view.substr(line_start)
                                           : view.substr(line_start, newline - line_start);
    if (paragraph.empty()) {
      lines.emplace_back();
    } else {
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
    }
    if (newline == std::string_view::npos) {
      break;
    }
    line_start = newline + 1;
  }
  return lines;
}

struct ContentTextLine {
  std::vector<RichTextSpan> spans;
  std::string marker;
  double indent = 0.0;
};

std::vector<ContentTextLine> wrap_content_lines(const FontFace& face, std::string_view text,
                                                int max_width) {
  std::vector<ContentTextLine> result;
  const RichText rich = parse_rich_text(text);
  const std::string_view view(rich.plain);
  const auto sub_rich = [&rich](std::size_t begin, std::size_t end) {
    RichText sub;
    sub.plain = rich.plain.substr(begin, end - begin);
    if (begin < rich.styles.size()) {
      const std::size_t style_end = std::min(end, rich.styles.size());
      sub.styles.assign(rich.styles.begin() + static_cast<std::ptrdiff_t>(begin),
                        rich.styles.begin() + static_cast<std::ptrdiff_t>(style_end));
    }
    sub.styles.resize(sub.plain.size());
    return sub;
  };
  std::size_t start = 0;
  while (start <= view.size()) {
    const std::size_t newline = view.find('\n', start);
    const std::size_t paragraph_end = newline == std::string_view::npos ? view.size() : newline;
    std::size_t paragraph_start = start;
    while (paragraph_start < paragraph_end && view[paragraph_start] == ' ') {
      ++paragraph_start;
    }
    const bool is_bullet = paragraph_start < paragraph_end && view[paragraph_start] == '*';
    if (is_bullet) {
      std::size_t text_start = paragraph_start + 1;
      while (text_start < paragraph_end && view[text_start] == ' ') {
        ++text_start;
      }
      const RichText sub = sub_rich(text_start, paragraph_end);
      const auto wrapped = wrap_rich_text(face, sub, std::max(40, max_width - 12));
      for (std::size_t index = 0; index < wrapped.size(); ++index) {
        ContentTextLine line;
        line.spans = wrapped[index].spans;
        line.marker = index == 0 ? "*" : "";
        line.indent = 12.0;
        result.push_back(std::move(line));
      }
    } else if (paragraph_start == paragraph_end) {
      result.push_back(ContentTextLine{});
    } else {
      const RichText sub = sub_rich(paragraph_start, paragraph_end);
      const auto wrapped = wrap_rich_text(face, sub, max_width);
      for (const auto& wrapped_line : wrapped) {
        ContentTextLine line;
        line.spans = wrapped_line.spans;
        result.push_back(std::move(line));
      }
    }
    if (newline == std::string_view::npos) {
      break;
    }
    start = newline + 1;
  }
  return result;
}

std::string format_release_date(std::string value) {
  std::string result;
  std::size_t start = 0;
  while (start <= value.size()) {
    const std::size_t slash = value.find('/', start);
    std::string part =
        value.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part.size() > 1) {
      std::size_t first = 0;
      while (first + 1 < part.size() && part[first] == '0') {
        ++first;
      }
      part.erase(0, first);
    }
    if (!result.empty()) {
      result.push_back('/');
    }
    result += part;
    if (slash == std::string::npos) {
      break;
    }
    start = slash + 1;
  }
  return result;
}

std::vector<RowLayout> layout_rows(const JournalMenuState& state, JournalTab tab,
                                   double* total_height = nullptr) {
  std::vector<RowLayout> layout;
  const auto& rows = state.lists[static_cast<std::size_t>(tab)];
  double y = 0.0;
  std::size_t index = 0;
  while (index < rows.size()) {
    const auto& row = rows[index];
    if (row.is_group()) {
      layout.push_back(
          RowLayout{index, row.kind, kRowX, y, kRowWidth, static_cast<double>(kGroupHeaderHeight)});
      double body_y = y + kGroupHeaderHeight;
      const JournalListRow::Kind child_kind =
          row.kind == JournalListRow::Kind::CodexGroup
              ? JournalListRow::Kind::CodexEntry
              : (row.kind == JournalListRow::Kind::ContentGroup ? JournalListRow::Kind::ContentEntry
                                                                : JournalListRow::Kind::QuestEntry);
      std::size_t end = index + 1;
      while (end < rows.size() && rows[end].kind == child_kind && rows[end].key == row.key) {
        ++end;
      }
      const bool expanded = row.expanded;
      if (expanded && row.kind == JournalListRow::Kind::CodexGroup) {
        const std::size_t count = end - (index + 1);
        for (std::size_t entry = 0; entry < count; ++entry) {
          const std::size_t column = entry % kCodexColumns;
          const std::size_t grid_row = entry / kCodexColumns;
          layout.push_back(
              RowLayout{index + 1 + entry, JournalListRow::Kind::CodexEntry,
                        kRowX + kCodexIndentX + static_cast<double>(column) * kCodexCellWidth,
                        body_y + static_cast<double>(grid_row) * kCodexCellHeight, 40.0, 53.0});
        }
        const std::size_t grid_rows = count == 0 ? 0 : (count + kCodexColumns - 1) / kCodexColumns;
        y = body_y + static_cast<double>(grid_rows) * kCodexCellHeight;
      } else if (expanded && row.kind == JournalListRow::Kind::QuestGroup) {
        for (std::size_t entry = index + 1; entry < end; ++entry) {
          layout.push_back(RowLayout{entry, JournalListRow::Kind::QuestEntry, kRowX, body_y,
                                     kRowWidth, static_cast<double>(kQuestRowHeight)});
          body_y += kQuestRowHeight;
        }
        y = body_y;
      } else if (expanded && row.kind == JournalListRow::Kind::ContentGroup) {
        for (std::size_t entry = index + 1; entry < end; ++entry) {
          layout.push_back(RowLayout{entry, JournalListRow::Kind::ContentEntry, kRowX, body_y,
                                     kRowWidth, kContentRowHeight});
          body_y += kContentRowHeight;
        }
        y = body_y;
      } else {
        y = body_y;
      }
      index = end;
      continue;
    }
    if (row.kind == JournalListRow::Kind::CodexEntry) {
      layout.push_back(RowLayout{index, row.kind, kRowX + kCodexIndentX, y, 40.0, 53.0});
      y += kCodexCellHeight;
      ++index;
      continue;
    }
    if (row.kind == JournalListRow::Kind::QuestEntry) {
      layout.push_back(
          RowLayout{index, row.kind, kRowX, y, kRowWidth, static_cast<double>(kQuestRowHeight)});
      y += kQuestRowHeight;
      ++index;
      continue;
    }
    if (row.kind == JournalListRow::Kind::ContentEntry) {
      layout.push_back(RowLayout{index, row.kind, kRowX, y, kRowWidth, kContentRowHeight});
      y += kContentRowHeight;
      ++index;
      continue;
    }
    if (row.kind == JournalListRow::Kind::ConversationEntry) {
      layout.push_back(RowLayout{index, row.kind, kRowX, y, kRowWidth,
                                 static_cast<double>(kConversationRowHeight)});
      y += kConversationRowHeight;
      ++index;
      continue;
    }
    layout.push_back(
        RowLayout{index, row.kind, kRowX, y, kRowWidth, static_cast<double>(kGroupHeaderHeight)});
    y += kGroupHeaderHeight;
    ++index;
  }
  if (total_height != nullptr) {
    *total_height = y;
  }
  return layout;
}

std::string row_title(const JournalListRow& row) {
  if (row.is_group() || row.kind == JournalListRow::Kind::ConversationEntry) {
    return {};
  }
  return row.title.empty() ? row.label : row.title;
}

// ParentPlot/ChildPlot/GrandchildPlot right-pane description rules from
// journal.gfx: the selected quest's own body has no bullet; nested child and
// grandchild plots sit in a 55 px row with a 59x54 state bullet at x=0/x=30,
// text indented 40/70 px (DefineEditText LeftMargin), 13/12 pt body fonts.
constexpr double kSubplotChildIndent = 40.0;
constexpr double kSubplotGrandchildIndent = 70.0;
constexpr double kSubplotChildBulletX = 0.0;
constexpr double kSubplotGrandchildBulletX = 30.0;
constexpr double kSubplotBulletY = -7.0;
constexpr double kSubplotIconHeight = 55.0;
constexpr double kSubplotSpacing = 4.0;

struct QuestDescriptionBlock {
  const JournalListRow* row = nullptr;
  int depth = 0;
  const FontFace* face = nullptr;
  double top = 0.0;
  double height = 0.0;
  double text_x = 0.0;
  double bullet_x = 0.0;
  std::vector<RichTextLine> lines;
};

struct QuestDescriptionLayout {
  std::vector<QuestDescriptionBlock> blocks;
  double content_height = 0.0;
  int base_line_height = 18;
};

QuestDescriptionLayout build_quest_description_layout(const JournalMenuState& state,
                                                      std::size_t selected_index,
                                                      const FontFace* body14,
                                                      const FontFace* body13,
                                                      const FontFace* body12,
                                                      double scale = 1.0) {
  QuestDescriptionLayout layout;
  if (!(scale > 0.0)) {
    scale = 1.0;
  }
  if (body14 != nullptr) {
    layout.base_line_height =
        std::max(12, static_cast<int>(std::lround(body14->line_height() / scale)));
  }
  if (state.tab != JournalTab::CurrentQuests && state.tab != JournalTab::CompletedQuests) {
    return layout;
  }
  const auto& rows = state.lists[static_cast<std::size_t>(state.tab)];
  if (selected_index >= rows.size() ||
      rows[selected_index].kind != JournalListRow::Kind::QuestEntry) {
    return layout;
  }
  const FontFace* parent_face = body14;
  if (parent_face == nullptr) {
    return layout;
  }
  const auto body_face = [&](int depth) -> const FontFace* {
    if (depth == 1 && body13 != nullptr) {
      return body13;
    }
    if (depth == 2 && body12 != nullptr) {
      return body12;
    }
    return parent_face;
  };
  double cursor = kDescriptionY;
  const auto append_block = [&](const JournalListRow& row, int depth) {
    if (row.description.empty()) {
      return;
    }
    const FontFace* face = body_face(depth);
    const double text_x =
        depth == 0 ? 0.0 : (depth == 1 ? kSubplotChildIndent : kSubplotGrandchildIndent);
    const double bullet_x =
        depth == 1 ? kSubplotChildBulletX : (depth == 2 ? kSubplotGrandchildBulletX : 0.0);
    const int wrap_width =
        std::max(40, static_cast<int>(std::lround((kDescriptionW - text_x) * scale)));
    const RichText rich = parse_rich_text(row.description);
    QuestDescriptionBlock block;
    block.row = &row;
    block.depth = depth;
    block.face = face;
    block.text_x = text_x;
    block.bullet_x = bullet_x;
    block.lines = wrap_rich_text(*face, rich, wrap_width);
    if (block.lines.empty()) {
      return;
    }
    const int line_height =
        std::max(12, static_cast<int>(std::lround(face->line_height() / scale)));
    block.top = cursor;
    block.height = static_cast<double>(block.lines.size()) * line_height;
    if (depth > 0) {
      block.height = std::max(kSubplotIconHeight, block.height + 2.0);
    }
    cursor = block.top + block.height + kSubplotSpacing;
    layout.blocks.push_back(std::move(block));
  };

  const JournalListRow& parent = rows[selected_index];
  append_block(parent, 0);
  std::set<std::string> seen;
  seen.insert(lower_ascii(parent.resref));
  const auto add_children = [&](auto&& self, std::string_view parent_resref, int depth) -> void {
    if (depth > 2) {
      return;
    }
    const std::string wanted = lower_ascii(std::string(parent_resref));
    if (wanted.empty()) {
      return;
    }
    for (const auto& row : rows) {
      if (row.kind != JournalListRow::Kind::QuestEntry || row.resref.empty()) {
        continue;
      }
      if (lower_ascii(row.parent_plot) != wanted) {
        continue;
      }
      const std::string key = lower_ascii(row.resref);
      if (!seen.insert(key).second) {
        continue;
      }
      append_block(row, depth);
      self(self, row.resref, depth + 1);
    }
  };
  add_children(add_children, parent.resref, 1);
  if (!layout.blocks.empty()) {
    layout.content_height =
        std::max(0.0, layout.blocks.back().top + layout.blocks.back().height - kDescriptionY);
  }
  return layout;
}

bool group_has_updated_children(const std::vector<JournalListRow>& rows, std::size_t header_index) {
  if (header_index >= rows.size() || !rows[header_index].is_group()) {
    return false;
  }
  const std::string& key = rows[header_index].key;
  for (const auto& row : rows) {
    if (!row.is_group() && row.key == key && (row.updated || row.unread)) {
      return true;
    }
  }
  return false;
}

std::string row_description(const JournalListRow& row) {
  if (row.kind == JournalListRow::Kind::QuestGroup ||
      row.kind == JournalListRow::Kind::CodexGroup) {
    return {};
  }
  return row.description;
}

}  // namespace

void JournalMenuArt::load(const std::filesystem::path& directory) {
  base = load_image_file(directory / "journal_base");
  close_normal = load_image_file(directory / "journal_close_normal");
  close_hover = load_image_file(directory / "journal_close_hover");
  button_wide_normal = load_image_file(directory / "journal_button_wide_normal");
  button_wide_hover = load_image_file(directory / "journal_button_wide_hover");
  button_left_normal = load_image_file(directory / "journal_button_left_normal");
  button_left_hover = load_image_file(directory / "journal_button_left_hover");
  button_right_normal = load_image_file(directory / "journal_button_right_normal");
  button_right_hover = load_image_file(directory / "journal_button_right_hover");
  group_normal = load_image_file(directory / "journal_group_normal");
  group_hover = load_image_file(directory / "journal_group_hover");
  row_hover = load_image_file(directory / "journal_row_hover");
  row_selected = load_image_file(directory / "journal_row_selected");
  codex_entry_normal = load_image_file(directory / "journal_codex_entry_normal");
  codex_entry_disabled = load_image_file(directory / "journal_codex_entry_disabled");
  codex_entry_glow = load_image_file(directory / "journal_codex_entry_glow");
  codex_entry_brackets = load_image_file(directory / "journal_codex_entry_brackets");
  quest_bullet_updated = load_image_file(directory / "journal_quest_bullet_updated");
  quest_bullet_completed = load_image_file(directory / "journal_quest_bullet_completed");
  quest_bullet_active = load_image_file(directory / "journal_quest_bullet_active");
  active_ornament = load_image_file(directory / "journal_active_ornament");
  scroll_arrow_up = load_image_file(directory / "journal_scroll_arrow_up");
  scroll_arrow_down = load_image_file(directory / "journal_scroll_arrow_down");
  scroll_shaft = load_image_file(directory / "journal_scroll_shaft");
  scroll_thumb = load_image_file(directory / "journal_scroll_thumb");
  for (std::size_t tab = 0; tab < kJournalTabCount; ++tab) {
    const std::string prefix = "journal_nav_" + std::to_string(tab);
    nav_normal[tab] = load_image_file(directory / (prefix + "_normal"));
    nav_hover[tab] = load_image_file(directory / (prefix + "_hover"));
    nav_selected[tab] = load_image_file(directory / (prefix + "_selected"));
  }
}

void JournalMenuState::clear() {
  for (auto& list : lists) {
    list.clear();
  }
  selected = {kNoJournalRow, kNoJournalRow, kNoJournalRow, kNoJournalRow, kNoJournalRow};
  list_scroll = {0, 0, 0, 0, 0};
  description_scroll = 0;
  hover_tab = -1;
  hover_button = -1;
  hover_close = false;
  hover_row = -1;
}

void JournalMenuState::reset_navigation() {
  for (std::size_t index = 0; index < kJournalTabCount; ++index) {
    selected[index] = kNoJournalRow;
    list_scroll[index] = 0;
  }
  description_scroll = 0;
  hover_tab = -1;
  hover_button = -1;
  hover_close = false;
  hover_row = -1;
}

void JournalMenuState::set_tab(JournalTab value) {
  if (value != tab) {
    list_scroll[static_cast<std::size_t>(value)] = 0;
  }
  tab = value;
  hover_row = -1;
  hover_button = -1;
  description_scroll = 0;
  const auto tab_index = static_cast<std::size_t>(value);
  if (selected[tab_index] != kNoJournalRow) {
    const auto* row = row_at_index(selected[tab_index]);
    if (row == nullptr || (row->kind == JournalListRow::Kind::CodexEntry && row->locked)) {
      selected[tab_index] = kNoJournalRow;
    }
  }
  if (selected[tab_index] == kNoJournalRow) {
    select_default(value);
  }
}

std::vector<JournalListRow>& JournalMenuState::rows() {
  return lists[static_cast<std::size_t>(tab)];
}

const std::vector<JournalListRow>& JournalMenuState::rows() const {
  return lists[static_cast<std::size_t>(tab)];
}

bool JournalMenuState::group_expanded(std::string_view group_key) const {
  for (const auto& row : rows()) {
    if (row.is_group() && row.key == group_key) {
      return row.expanded;
    }
  }
  return true;
}

std::vector<std::size_t> JournalMenuState::visible_rows() const { return visible_rows(tab); }

std::vector<std::size_t> JournalMenuState::visible_rows(JournalTab tab_value) const {
  std::vector<std::size_t> result;
  const auto& list = lists[static_cast<std::size_t>(tab_value)];
  for (std::size_t index = 0; index < list.size(); ++index) {
    const auto& row = list[index];
    if (!row.is_group() && !row.key.empty()) {
      bool expanded = true;
      for (const auto& candidate : list) {
        if (candidate.is_group() && candidate.key == row.key) {
          expanded = candidate.expanded;
          break;
        }
      }
      if (!expanded) {
        continue;
      }
    }
    result.push_back(index);
  }
  return result;
}

const JournalListRow* JournalMenuState::row_at_index(std::size_t index) const {
  const auto& list = lists[static_cast<std::size_t>(tab)];
  return index < list.size() ? &list[index] : nullptr;
}

JournalListRow* JournalMenuState::row_at_index(std::size_t index) {
  auto& list = lists[static_cast<std::size_t>(tab)];
  return index < list.size() ? &list[index] : nullptr;
}

const JournalListRow* JournalMenuState::selected_row() const {
  return row_at_index(selected[static_cast<std::size_t>(tab)]);
}

JournalListRow* JournalMenuState::selected_row() {
  return row_at_index(selected[static_cast<std::size_t>(tab)]);
}

void JournalMenuState::select_row(std::size_t row_index) {
  const auto visible = visible_rows();
  if (std::find(visible.begin(), visible.end(), row_index) == visible.end()) {
    return;
  }
  const auto& list = rows();
  if (row_index >= list.size()) {
    return;
  }
  const auto& row = list[row_index];
  if (!row.is_group() && !row.is_selectable()) {
    return;
  }
  selected[static_cast<std::size_t>(tab)] = row_index;
  description_scroll = 0;
}

void JournalMenuState::select_default(JournalTab tab_value) {
  const auto visible = visible_rows(tab_value);
  const auto& list = lists[static_cast<std::size_t>(tab_value)];
  std::size_t picked = kNoJournalRow;
  if (tab_value == JournalTab::CurrentQuests) {
    for (const std::size_t index : visible) {
      const auto& row = list[index];
      if (row.kind == JournalListRow::Kind::QuestEntry && row.active && row.is_selectable()) {
        picked = index;
        break;
      }
    }
  }
  if (picked == kNoJournalRow) {
    for (const std::size_t index : visible) {
      const auto& row = list[index];
      if (!row.is_group() && row.is_selectable()) {
        picked = index;
        break;
      }
    }
  }
  selected[static_cast<std::size_t>(tab_value)] = picked;
  if (tab_value == tab) {
    description_scroll = 0;
  }
}

void JournalMenuState::select_default() { select_default(tab); }

void JournalMenuState::move_selection(int delta) {
  if (delta == 0) {
    return;
  }
  const auto visible = visible_rows();
  const auto& list = rows();
  std::vector<std::size_t> navigable;
  for (const std::size_t index : visible) {
    const auto& row = list[index];
    if (row.is_group() || row.is_selectable()) {
      navigable.push_back(index);
    }
  }
  if (navigable.empty()) {
    selected[static_cast<std::size_t>(tab)] = kNoJournalRow;
    return;
  }
  const std::size_t current = selected[static_cast<std::size_t>(tab)];
  const auto found = std::find(navigable.begin(), navigable.end(), current);
  if (found == navigable.end()) {
    selected[static_cast<std::size_t>(tab)] = delta > 0 ? navigable.front() : navigable.back();
    description_scroll = 0;
    return;
  }
  const auto position = static_cast<std::ptrdiff_t>(found - navigable.begin());
  const auto next = std::clamp<std::ptrdiff_t>(position + delta, 0,
                                               static_cast<std::ptrdiff_t>(navigable.size()) - 1);
  selected[static_cast<std::size_t>(tab)] = navigable[static_cast<std::size_t>(next)];
  description_scroll = 0;
}

bool JournalMenuState::toggle_group(std::size_t row_index) {
  auto& list = rows();
  if (row_index >= list.size() || !list[row_index].is_group()) {
    return false;
  }
  auto& header = list[row_index];
  const std::string key = header.key;
  header.expanded = !header.expanded;
  const std::size_t current = selected[static_cast<std::size_t>(tab)];
  const auto visible = visible_rows();
  if (current == kNoJournalRow || current >= list.size() ||
      std::find(visible.begin(), visible.end(), current) == visible.end()) {
    if (std::find(visible.begin(), visible.end(), row_index) != visible.end()) {
      selected[static_cast<std::size_t>(tab)] = row_index;
      description_scroll = 0;
    } else {
      selected[static_cast<std::size_t>(tab)] = kNoJournalRow;
    }
  }
  return true;
}

void JournalMenuState::mark_all_quests_read() {
  for (auto& row : lists[static_cast<std::size_t>(JournalTab::CurrentQuests)]) {
    if (row.kind == JournalListRow::Kind::QuestEntry) {
      row.updated = false;
    }
  }
}

void JournalMenuState::mark_all_codex_read() {
  for (auto& row : lists[static_cast<std::size_t>(JournalTab::Codex)]) {
    if (row.kind == JournalListRow::Kind::CodexEntry) {
      row.updated = false;
      row.unread = false;
    }
  }
}

void JournalMenuState::mark_codex_entry_read(std::size_t row_index) {
  auto& list = lists[static_cast<std::size_t>(JournalTab::Codex)];
  if (row_index < list.size() && list[row_index].kind == JournalListRow::Kind::CodexEntry) {
    list[row_index].updated = false;
    list[row_index].unread = false;
  }
}

void JournalMenuState::set_active_resref(std::string_view resref) {
  const std::string wanted = lower_ascii(std::string(resref));
  for (auto& row : lists[static_cast<std::size_t>(JournalTab::CurrentQuests)]) {
    if (row.kind == JournalListRow::Kind::QuestEntry) {
      row.active = !wanted.empty() && lower_ascii(row.resref) == wanted;
    }
  }
  for (auto& row : lists[static_cast<std::size_t>(JournalTab::CompletedQuests)]) {
    if (row.kind == JournalListRow::Kind::QuestEntry) {
      row.active = false;
    }
  }
}

bool JournalMenuState::has_updated_quests() const {
  for (const auto& row : lists[static_cast<std::size_t>(JournalTab::CurrentQuests)]) {
    if (row.kind == JournalListRow::Kind::QuestEntry && row.updated) {
      return true;
    }
  }
  return false;
}

bool JournalMenuState::has_unread_codex() const {
  for (const auto& row : lists[static_cast<std::size_t>(JournalTab::Codex)]) {
    if (row.kind == JournalListRow::Kind::CodexEntry && (row.unread || row.updated)) {
      return true;
    }
  }
  return false;
}

struct JournalMenuRenderer::Impl {
  JournalMenuArt art;
  std::unique_ptr<FontFace> title24;
  std::unique_ptr<FontFace> title18;
  std::unique_ptr<FontFace> title14;
  std::unique_ptr<FontFace> body18;
  std::unique_ptr<FontFace> body14;
  std::unique_ptr<FontFace> body13;
  std::unique_ptr<FontFace> body12;
  const dao::content::ResourceManager* manager = nullptr;
  std::map<std::string, JournalMenuImage> content_images;
  double font_scale = 1.0;
  bool art_ready = false;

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
    body18 = load_ui_font(manager, "nogard_text.ttf", pixels(18), false);
    body14 = load_ui_font(manager, "nogard_text.ttf", pixels(14), false);
    body13 = load_ui_font(manager, "nogard_text.ttf", pixels(13), false);
    body12 = load_ui_font(manager, "nogard_text.ttf", pixels(12), false);
  }
};

JournalMenuRenderer::JournalMenuRenderer(const std::filesystem::path& art_directory,
                                         const dao::content::ResourceManager* manager)
    : impl_(std::make_unique<Impl>()) {
  impl_->manager = manager;
  impl_->art.load(art_directory);
  impl_->art_ready = impl_->art.base.valid();
  impl_->title24 = load_ui_font(manager, "nogard.ttf", 24, true);
  impl_->title18 = load_ui_font(manager, "nogard.ttf", 18, true);
  impl_->title14 = load_ui_font(manager, "nogard.ttf", 14, true);
  impl_->body18 = load_ui_font(manager, "nogard_text.ttf", 18, false);
  impl_->body14 = load_ui_font(manager, "nogard_text.ttf", 14, false);
  impl_->body13 = load_ui_font(manager, "nogard_text.ttf", 13, false);
  impl_->body12 = load_ui_font(manager, "nogard_text.ttf", 12, false);
}

JournalMenuRenderer::~JournalMenuRenderer() = default;
JournalMenuRenderer::JournalMenuRenderer(JournalMenuRenderer&&) noexcept = default;
JournalMenuRenderer& JournalMenuRenderer::operator=(JournalMenuRenderer&&) noexcept = default;

bool JournalMenuRenderer::ready() const { return impl_ != nullptr && impl_->art_ready; }

void JournalMenuRenderer::render(
    std::vector<std::uint8_t>& canvas, int width, int height, const JournalMenuState& state,
    const std::function<std::string(std::uint32_t, std::string_view)>& localize) const {
  if (impl_ == nullptr || canvas.size() < static_cast<std::size_t>(width) * height * 4) {
    return;
  }
  fill_scrim(canvas, width, height, 175);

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
  const auto clip_rect = [&](const StageRect& rect) {
    return StageRect{static_cast<double>(px(rect.x)), static_cast<double>(py(rect.y)),
                     static_cast<double>(ps(rect.w)), static_cast<double>(ps(rect.h))};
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
  const auto& art = impl_->art;

  blit(canvas, width, height, px(0.0), py(0.0), ps(kStageWidth), ps(kStageHeight), art.base, 1.0,
       nullptr);

  // Header title ($LOC_JOURNAL) and tab subtitle.
  if (impl_->title24) {
    const std::string title = localize_text(kStrrefTitle, "Journal");
    const int title_width = impl_->title24->text_width(title);
    const int pen = px(kHeaderTitleX + (kHeaderTitleW - title_width / scale) / 2.0);
    draw_text(canvas, width, height, *impl_->title24, title, pen,
              py(kHeaderTitleY) + impl_->title24->ascent(), kGold, 1.0, nullptr);
  }
  if (impl_->title18) {
    const auto tab_index = static_cast<std::size_t>(state.tab);
    const std::string subtitle = localize_text(kTabStrrefs[tab_index], kTabFallbacks[tab_index]);
    const int subtitle_width = impl_->title18->text_width(subtitle);
    const int pen = px(kSubtitleX + (kSubtitleW - subtitle_width / scale) / 2.0);
    const std::uint8_t black[4] = {0, 0, 0, 255};
    draw_text(canvas, width, height, *impl_->title18, subtitle, pen,
              py(kSubtitleY) + impl_->title18->ascent(), black, 1.0, nullptr);
  }

  // Close button.
  if (const auto& close = state.hover_close ? art.close_hover : art.close_normal; close.valid()) {
    blit(canvas, width, height, px(897.0), py(60.0), ps(close.width), ps(close.height), close, 1.0,
         nullptr);
  }

  // Navigation icons.
  for (std::size_t tab = 0; tab < kJournalTabCount; ++tab) {
    const JournalMenuImage* image = nullptr;
    if (static_cast<int>(tab) == static_cast<int>(state.tab)) {
      image = &art.nav_selected[tab];
    } else if (state.hover_tab == static_cast<int>(tab)) {
      image = &art.nav_hover[tab];
    } else {
      image = &art.nav_normal[tab];
    }
    if (image != nullptr && image->valid()) {
      blit(canvas, width, height, px(kTabAnchor[tab][0] - kNavAnchor),
           py(kTabAnchor[tab][1] - kNavAnchor), ps(image->width), ps(image->height), *image, 1.0,
           nullptr);
    }
  }

  // Rows clipped to the parchment list viewport.
  const StageRect list_clip_stage{kListX, kListY, kListW, kListH};
  const StageRect list_clip = clip_rect(list_clip_stage);
  const StageRect right_clip = clip_rect(StageRect{521.0, 78.0, 412.0, 575.0});
  const StageRect desc_clip =
      clip_rect(StageRect{kDescriptionX, kDescriptionY, kDescriptionW, kDescriptionH});
  const auto& rows = state.rows();
  double list_total_height = 0.0;
  const auto layout = layout_rows(state, state.tab, &list_total_height);
  const int scroll = state.list_scroll[static_cast<std::size_t>(state.tab)];
  const int list_max_scroll = std::max(0, static_cast<int>(std::ceil(list_total_height - kListH)));
  const std::size_t selected = state.selected[static_cast<std::size_t>(state.tab)];

  for (const auto& laid : layout) {
    if (laid.index >= rows.size()) {
      continue;
    }
    const auto& row = rows[laid.index];
    const double row_y = kListY - static_cast<double>(scroll) + laid.y;
    const bool is_selected = laid.index == selected;
    const bool is_hovered =
        state.hover_row >= 0 && laid.index == static_cast<std::size_t>(state.hover_row);
    if (laid.kind == JournalListRow::Kind::QuestGroup ||
        laid.kind == JournalListRow::Kind::CodexGroup ||
        laid.kind == JournalListRow::Kind::ContentGroup) {
      const bool group_updated = group_has_updated_children(rows, laid.index);
      const auto& header =
          (is_hovered || is_selected || group_updated) ? art.group_hover : art.group_normal;
      if (header.valid()) {
        blit(canvas, width, height, px(laid.x), py(row_y), ps(header.width), ps(header.height),
             header, 1.0, &list_clip);
      } else {
        const std::uint8_t plaque[4] = {126, 108, 66, 220};
        for (int y = 0; y < ps(laid.h); ++y) {
          for (int x = 0; x < ps(laid.w); ++x) {
            blend_pixel(canvas, width, height, px(laid.x) + x, py(row_y) + y, plaque, 1.0,
                        &list_clip);
          }
        }
      }
      if (impl_->title18) {
        if (laid.kind == JournalListRow::Kind::CodexGroup) {
          const int baseline = py(row_y + 6.0) + impl_->title18->ascent();
          draw_text(canvas, width, height, *impl_->title18, row.label, px(laid.x + 38.0), baseline,
                    kInk, 1.0, &list_clip);
          if (!row.progress.empty() && impl_->body14) {
            const int width_px = impl_->body14->text_width(row.progress);
            draw_text(canvas, width, height, *impl_->body14, row.progress,
                      px(laid.x + laid.w - 20.0) - width_px, baseline, kInk, 1.0, &list_clip);
          }
        } else {
          const int baseline = py(row_y + 6.0) + impl_->title18->ascent();
          const int width_px = impl_->title18->text_width(row.label);
          draw_text(canvas, width, height, *impl_->title18, row.label,
                    px(laid.x + laid.w / 2.0) - width_px / 2, baseline, kInk, 1.0, &list_clip);
        }
      }
      continue;
    }

    if (row.kind == JournalListRow::Kind::QuestEntry) {
      if (is_selected || is_hovered) {
        const auto& strip =
            is_selected && art.row_selected.valid() ? art.row_selected : art.row_hover;
        if (strip.valid()) {
          blit(canvas, width, height, px(laid.x + 1.0), py(row_y + 2.0), ps(strip.width),
               ps(strip.height), strip, is_selected ? 0.82 : 0.48, &list_clip);
        }
      }
      if (row.active && art.active_ornament.valid()) {
        blit(canvas, width, height, px(laid.x - 13.0), py(row_y - 18.0),
             ps(art.active_ornament.width), ps(art.active_ornament.height), art.active_ornament,
             1.0, &list_clip);
      }
      if (impl_->title14) {
        const int width_px = impl_->title14->text_width(row.label);
        const int baseline = py(row_y + 2.0) + impl_->title14->ascent();
        draw_text(canvas, width, height, *impl_->title14, row.label,
                  px(laid.x + laid.w / 2.0) - width_px / 2, baseline, kInk, 1.0, &list_clip);
      }
      continue;
    }

    if (row.kind == JournalListRow::Kind::ContentEntry) {
      if (is_selected || is_hovered) {
        // The PRC list uses a dark olive selection band with white text
        // (unlike the light parchment highlight on quest/codex rows).
        const std::uint8_t band[4] = {54, 48, 24,
                                      static_cast<std::uint8_t>(is_selected ? 235 : 100)};
        const int band_top = py(row_y - 1.0);
        const int band_bottom = py(row_y + laid.h + 1.0);
        for (int y = band_top; y < band_bottom; ++y) {
          for (int x = px(laid.x + 1.0); x < px(laid.x + laid.w - 1.0); ++x) {
            blend_pixel(canvas, width, height, x, y, band, 1.0, &list_clip);
          }
        }
      }
      if (impl_->title14) {
        const int width_px = impl_->title14->text_width(row.label);
        const int baseline = py(row_y + 1.0) + impl_->title14->ascent();
        draw_text(canvas, width, height, *impl_->title14, row.label,
                  px(laid.x + laid.w / 2.0) - width_px / 2, baseline, is_selected ? kWhite : kInk,
                  1.0, &list_clip);
      }
      continue;
    }

    if (row.kind == JournalListRow::Kind::CodexEntry) {
      const JournalMenuImage* icon =
          row.locked ? &art.codex_entry_disabled : &art.codex_entry_normal;
      if (icon != nullptr && icon->valid()) {
        blit(canvas, width, height, px(laid.x), py(row_y), ps(laid.w), ps(laid.h), *icon, 1.0,
             &list_clip);
      } else {
        const std::uint8_t paper[4] = {214, 203, 174, 255};
        for (int y = 0; y < ps(laid.h); ++y) {
          for (int x = 0; x < ps(laid.w); ++x) {
            blend_pixel(canvas, width, height, px(laid.x) + x, py(row_y) + y, paper, 1.0,
                        &list_clip);
          }
        }
      }
      if (!row.locked && (row.updated || row.unread) && art.codex_entry_glow.valid()) {
        // CodexEntry.Highlight_mc: the 60-frame alpha triangle pulse in
        // journal.gfx (frames 0..29 fade up, 30..59 down).
        const double cycle = std::fmod(std::max(0.0, state.time_seconds) * 30.0, 60.0);
        const int frame = static_cast<int>(std::floor(cycle));
        const double pulse = frame <= 29 ? static_cast<double>(frame) / 29.0
                                         : static_cast<double>(59 - frame) / 29.0;
        if (pulse > 0.0) {
          blit(canvas, width, height, px(laid.x - 6.0), py(row_y - 6.0),
               ps(art.codex_entry_glow.width), ps(art.codex_entry_glow.height),
               art.codex_entry_glow, pulse, &list_clip);
        }
      }
      if (!row.locked && is_selected && art.codex_entry_brackets.valid()) {
        // CodexEntry.Down_mc (journal_IF7.dds) is the selected-state frame;
        // it sits (-8,-8) around the page.
        blit(canvas, width, height, px(laid.x - 8.0), py(row_y - 8.0),
             ps(art.codex_entry_brackets.width), ps(art.codex_entry_brackets.height),
             art.codex_entry_brackets, 1.0, &list_clip);
      }
      if (!row.locked && !row.index_label.empty() && impl_->body18) {
        const int width_px = impl_->body18->text_width(row.index_label);
        const int baseline = py(row_y + 14.0) + impl_->body18->ascent();
        draw_text(canvas, width, height, *impl_->body18, row.index_label,
                  px(laid.x + 21.0) - width_px / 2, baseline, kInk, 1.0, &list_clip);
      }
      continue;
    }

    if (row.kind == JournalListRow::Kind::ConversationEntry) {
      if (is_selected || is_hovered) {
        const auto& strip =
            is_selected && art.row_selected.valid() ? art.row_selected : art.row_hover;
        if (strip.valid()) {
          blit(canvas, width, height, px(laid.x + 1.0), py(row_y + 4.0), ps(strip.width),
               ps(strip.height), strip, is_selected ? 0.75 : 0.42, &list_clip);
        }
      }
      if (impl_->title14) {
        const int baseline = py(row_y + 5.0) + impl_->title14->ascent();
        draw_text(canvas, width, height, *impl_->title14, row.label, px(laid.x + 8.0), baseline,
                  kInk, 1.0, &list_clip);
      }
    }
  }

  const bool has_selected = selected != kNoJournalRow && selected < rows.size();
  const JournalListRow* selected_row = has_selected ? &rows[selected] : nullptr;

  int description_max_scroll = 0;
  double desc_scrollbar_x = kDescriptionScrollbarX;
  double desc_scrollbar_y = kDescriptionScrollbarY;
  if (state.tab == JournalTab::Content && selected_row != nullptr && impl_->body14) {
    const JournalListRow& row = *selected_row;
    desc_scrollbar_x = kContentScrollbarX;
    desc_scrollbar_y = kContentScrollbarY;
    const StageRect content_desc_clip = clip_rect(StageRect{
        kContentDescriptionX, kContentDescriptionY, kContentDescriptionW, kContentDescriptionH});
    const auto draw_line = [&](double x1, double x2, double y, double alpha) {
      const int line_y = py(y);
      for (int x = px(x1); x < px(x2); ++x) {
        blend_pixel(canvas, width, height, x, line_y, kInk, alpha, &right_clip);
      }
    };

    // Square offer thumbnail at the top-left of the reading pane. The DDS
    // name comes from the AddIn manifest's <Image> field and is resolved
    // through the game's resource index (loose Addins/Offers or packages).
    if (!row.image.empty()) {
      auto found = impl_->content_images.find(row.image);
      if (found == impl_->content_images.end()) {
        found =
            impl_->content_images.emplace(row.image, load_content_image(impl_->manager, row.image))
                .first;
      }
      if (found->second.valid()) {
        blit(canvas, width, height, px(kContentThumbX), py(kContentThumbY), ps(kContentThumbSize),
             ps(kContentThumbSize), found->second, 1.0, &right_clip);
      } else {
        const std::uint8_t placeholder[4] = {44, 30, 18, 90};
        for (int y = py(kContentThumbY); y < py(kContentThumbY + kContentThumbSize); ++y) {
          for (int x = px(kContentThumbX); x < px(kContentThumbX + kContentThumbSize); ++x) {
            blend_pixel(canvas, width, height, x, y, placeholder, 1.0, &right_clip);
          }
        }
      }
    }
    const double thumb_x0 = kContentThumbX;
    const double thumb_y0 = kContentThumbY;
    const double thumb_x1 = kContentThumbX + kContentThumbSize;
    const double thumb_y1 = kContentThumbY + kContentThumbSize;
    for (int x = px(thumb_x0); x <= px(thumb_x1); ++x) {
      blend_pixel(canvas, width, height, x, py(thumb_y0), kInk, 0.85, &right_clip);
      blend_pixel(canvas, width, height, x, py(thumb_y1), kInk, 0.85, &right_clip);
    }
    for (int y = py(thumb_y0); y <= py(thumb_y1); ++y) {
      blend_pixel(canvas, width, height, px(thumb_x0), y, kInk, 0.85, &right_clip);
      blend_pixel(canvas, width, height, px(thumb_x1), y, kInk, 0.85, &right_clip);
    }

    const std::string title = row_title(row);
    if (!title.empty()) {
      const FontFace* title_face = impl_->title18 ? impl_->title18.get() : impl_->title14.get();
      if (impl_->title14 && title_face == impl_->title18.get() &&
          title_face->text_width(title) > ps(kContentTitleW)) {
        title_face = impl_->title14.get();
      }
      if (title_face != nullptr) {
        const auto lines = wrap_text(*title_face, title, ps(kContentTitleW));
        const int line_height = std::max(1, title_face->line_height());
        int line_top = py(kContentTitleY);
        for (std::size_t index = 0; index < lines.size() && index < 3; ++index) {
          if (line_top + line_height > py(kContentStatusY) - ps(4.0)) {
            break;
          }
          draw_text(canvas, width, height, *title_face, lines[index], px(kContentTitleX),
                    line_top + title_face->ascent(), kInk, 1.0, &right_clip);
          line_top += line_height;
        }
      }
    }

    const auto draw_content_row = [&](double label_x, double top_y, const std::string& label,
                                      const std::string& value, bool enabled_red) {
      const int baseline = py(top_y) + impl_->body14->ascent();
      if (!label.empty()) {
        draw_text(canvas, width, height, *impl_->body14, label, px(label_x), baseline, kInk, 1.0,
                  &right_clip);
      }
      if (!value.empty()) {
        const int value_width = impl_->body14->text_width(value);
        draw_text(canvas, width, height, *impl_->body14, value, px(kContentRightX) - value_width,
                  baseline, enabled_red ? kEnabledRed : kInk, 1.0, &right_clip);
      }
    };
    draw_content_row(kContentTitleX, kContentStatusY, localize_text(378294, "Status:"),
                     localize_text(381983, "Enabled"), true);
    draw_line(kContentTitleX, kContentRightX, kContentStatusY + 19.0, 0.42);
    if (!row.publisher.empty()) {
      draw_content_row(kContentDescriptionX, kContentCreatedY, localize_text(378261, "Created by:"),
                       row.publisher, false);
      draw_line(kContentDescriptionX, kContentRightX, kContentCreatedY + 19.0, 0.42);
    }
    if (!row.release_date.empty()) {
      draw_content_row(kContentDescriptionX, kContentReleaseY,
                       localize_text(378262, "Release date:"),
                       format_release_date(row.release_date), false);
      draw_line(kContentDescriptionX, kContentRightX, kContentReleaseY + 19.0, 0.42);
    }
    draw_text(canvas, width, height, *impl_->body14, localize_text(378263, "Information:"),
              px(kContentDescriptionX), py(kContentInfoHeadingY) + impl_->body14->ascent(),
              kInk, 1.0, &right_clip);

    const auto lines =
        wrap_content_lines(*impl_->body14, row.description, ps(kContentDescriptionW));
    const int line_height = std::max(1, impl_->body14->line_height());
    const int visible_lines = std::max(1, ps(kContentDescriptionH) / std::max(1, line_height));
    description_max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_lines);
    const int first_line = std::max(0, state.description_scroll);
    for (std::size_t index = static_cast<std::size_t>(first_line); index < lines.size(); ++index) {
      const int line_row = static_cast<int>(index) - first_line;
      const int top = py(kContentDescriptionY) + line_row * line_height;
      if (top >= py(kContentDescriptionY) + ps(kContentDescriptionH)) {
        break;
      }
      const auto& line = lines[index];
      const int baseline = top + impl_->body14->ascent();
      if (!line.marker.empty()) {
        draw_text(canvas, width, height, *impl_->body14, line.marker, px(kContentDescriptionX),
                  baseline, kInk, 1.0, &content_desc_clip);
      }
      const int text_x = px(kContentDescriptionX + line.indent);
      draw_rich_line(canvas, width, height, *impl_->body14, RichTextLine{line.spans, false}, text_x,
                     baseline, kInk, 1.0, &content_desc_clip, 0);
    }
  } else {
    // Right pane title (absent on Conversation History, per journal.gfx).
    if (state.tab != JournalTab::ConversationHistory && selected_row != nullptr && impl_->title18) {
      const std::string title = row_title(*selected_row);
      if (!title.empty()) {
        draw_text(canvas, width, height, *impl_->title18, title, px(kTitleX),
                  py(kTitleY) + impl_->title18->ascent(), kInk, 1.0, &right_clip);
      }
    }
    if (selected_row != nullptr && impl_->body14) {
      if (state.tab == JournalTab::CurrentQuests || state.tab == JournalTab::CompletedQuests) {
        const std::size_t selected_index = state.selected[static_cast<std::size_t>(state.tab)];
        const QuestDescriptionLayout desc_layout = build_quest_description_layout(
            state, selected_index, impl_->body14.get(), impl_->body13.get(), impl_->body12.get(), scale);
        const double scroll_offset =
            static_cast<double>(state.description_scroll * desc_layout.base_line_height);
        description_max_scroll =
            desc_layout.content_height > kDescriptionH
                ? static_cast<int>(
                      std::ceil((desc_layout.content_height - kDescriptionH) /
                                static_cast<double>(std::max(1, desc_layout.base_line_height))))
                : 0;
        for (const auto& block : desc_layout.blocks) {
          if (block.row == nullptr || block.face == nullptr) {
            continue;
          }
          const double block_top = block.top - scroll_offset;
          if (block_top >= kDescriptionY + kDescriptionH ||
              block_top + block.height <= kDescriptionY) {
            continue;
          }
          const std::uint8_t* colour = kInk;
          if (block.depth > 0) {
            if (block.row->completed) {
              colour = kCompleteInk;
            } else if (block.row->updated) {
              colour = kUpdatedInk;
            }
            const JournalMenuImage* bullet = nullptr;
            if (block.row->completed) {
              bullet = &art.quest_bullet_completed;
            } else if (block.row->updated) {
              bullet = &art.quest_bullet_updated;
            } else {
              bullet = &art.quest_bullet_active;
            }
            if (bullet != nullptr && bullet->valid()) {
              blit(canvas, width, height, px(kDescriptionX + block.bullet_x),
                   py(block.top + kSubplotBulletY - scroll_offset), ps(bullet->width),
                   ps(bullet->height), *bullet, 1.0, &desc_clip);
            }
          }
          const int line_height =
              std::max(12, static_cast<int>(std::lround(block.face->line_height() / scale)));
          for (std::size_t index = 0; index < block.lines.size(); ++index) {
            const double line_top = block_top + static_cast<double>(index) * line_height;
            if (line_top >= kDescriptionY + kDescriptionH) {
              break;
            }
            if (line_top + line_height <= kDescriptionY) {
              continue;
            }
            draw_rich_line(canvas, width, height, *block.face, block.lines[index],
                           px(kDescriptionX + block.text_x),
                           py(line_top) + block.face->ascent(), colour, 1.0, &desc_clip,
                           ps(kDescriptionW - block.text_x));
          }
        }
      } else {
        const std::string description = row_description(*selected_row);
        if (!description.empty()) {
          const RichText rich = parse_rich_text(description);
          const auto lines = wrap_rich_text(*impl_->body14, rich, ps(kDescriptionW));
          const int line_height = std::max(1, impl_->body14->line_height());
          const int visible_lines = std::max(1, ps(kDescriptionH) / std::max(1, line_height));
          description_max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_lines);
          const int first_line = std::max(0, state.description_scroll);
          for (std::size_t index = static_cast<std::size_t>(first_line); index < lines.size();
               ++index) {
            const int line_row = static_cast<int>(index) - first_line;
            const int top = py(kDescriptionY) + line_row * line_height;
            if (top >= py(kDescriptionY) + ps(kDescriptionH)) {
              break;
            }
            draw_rich_line(canvas, width, height, *impl_->body14, lines[index], px(kDescriptionX),
                           top + impl_->body14->ascent(), kInk, 1.0, &desc_clip,
                           ps(kDescriptionW));
          }
        }
      }
    }
  }

  // Full-height Scrollbar components with a thumb driven by the list and
  // description scroll positions (the movie stretches Scrollbar at runtime).
  const auto draw_scrollbar = [&](double bar_x, double bar_y, double bar_height, double fraction) {
    const double slider_height = std::max(34.0, bar_height - kScrollbarBottomInset);
    if (art.scroll_shaft.valid()) {
      blit(canvas, width, height, px(bar_x + 12.0), py(bar_y + kScrollbarSliderTop),
           ps(art.scroll_shaft.width), ps(slider_height), art.scroll_shaft, 1.0, nullptr);
    }
    if (art.scroll_thumb.valid()) {
      const double travel = std::max(0.0, slider_height - 30.0);
      const double thumb_y =
          bar_y + kScrollbarSliderTop - 1.0 + std::clamp(fraction, 0.0, 1.0) * travel;
      blit(canvas, width, height, px(bar_x + 3.0), py(thumb_y), ps(art.scroll_thumb.width),
           ps(art.scroll_thumb.height), art.scroll_thumb, 1.0, nullptr);
    }
    if (art.scroll_arrow_up.valid()) {
      blit(canvas, width, height, px(bar_x + 6.0), py(bar_y), ps(art.scroll_arrow_up.width),
           ps(art.scroll_arrow_up.height), art.scroll_arrow_up, 1.0, nullptr);
    }
    if (art.scroll_arrow_down.valid()) {
      blit(canvas, width, height, px(bar_x + 10.0), py(bar_y + bar_height - 29.0),
           ps(art.scroll_arrow_down.width), ps(art.scroll_arrow_down.height), art.scroll_arrow_down,
           1.0, nullptr);
    }
  };
  const double list_fraction =
      list_max_scroll > 0
          ? std::clamp(static_cast<double>(scroll) / static_cast<double>(list_max_scroll), 0.0, 1.0)
          : 0.0;
  draw_scrollbar(kListScrollbarX, kListScrollbarY, kScrollbarHeight, list_fraction);
  const double description_fraction =
      description_max_scroll > 0 ? std::clamp(static_cast<double>(state.description_scroll) /
                                                  static_cast<double>(description_max_scroll),
                                              0.0, 1.0)
                                 : 0.0;
  draw_scrollbar(desc_scrollbar_x, desc_scrollbar_y, kScrollbarHeight, description_fraction);

  // Bottom action buttons.
  const bool can_make_active = selected_row != nullptr &&
                               selected_row->kind == JournalListRow::Kind::QuestEntry &&
                               !selected_row->active;
  if (state.tab == JournalTab::CurrentQuests) {
    const bool hover_left = state.hover_button == 0 && state.has_updated_quests();
    const bool hover_right = state.hover_button == 1 && can_make_active;
    const auto& left = hover_left ? art.button_left_hover : art.button_left_normal;
    const auto& right = hover_right ? art.button_right_hover : art.button_right_normal;
    if (left.valid()) {
      blit(canvas, width, height, px(99.0), py(640.0), ps(left.width), ps(left.height), left, 1.0,
           nullptr);
    }
    if (right.valid()) {
      blit(canvas, width, height, px(279.0), py(640.0), ps(right.width), ps(right.height), right,
           can_make_active ? 1.0 : 0.72, nullptr);
    }
    if (impl_->title14) {
      const std::string mark_label = localize_text(kStrrefMarkAllRead, "Mark All as Read");
      const std::string active_label = localize_text(kStrrefMakeActive, "Make Active");
      const int mark_width = impl_->title14->text_width(mark_label);
      const int active_width = impl_->title14->text_width(active_label);
      const int baseline = py(640.0 + 13.0) + impl_->title14->ascent();
      const std::uint8_t mark_colour[4] = {
          kGold[0], kGold[1], kGold[2],
          static_cast<std::uint8_t>(state.has_updated_quests() ? 255 : 165)};
      draw_text(canvas, width, height, *impl_->title14, mark_label,
                px(99.0 + 90.0) - mark_width / 2, baseline, mark_colour, 1.0, nullptr);
      const std::uint8_t active_colour[4] = {
          kGold[0], kGold[1], kGold[2], static_cast<std::uint8_t>(can_make_active ? 255 : 165)};
      draw_text(canvas, width, height, *impl_->title14, active_label,
                px(279.0 + 90.0) - active_width / 2, baseline, active_colour, 1.0, nullptr);
    }
  } else if (state.tab == JournalTab::Codex) {
    const bool hover = state.hover_button == 0;
    const auto& wide = hover ? art.button_wide_hover : art.button_wide_normal;
    if (wide.valid()) {
      blit(canvas, width, height, px(99.0), py(631.0), ps(wide.width), ps(wide.height), wide, 1.0,
           nullptr);
    }
    if (impl_->title14) {
      const std::string label = localize_text(kStrrefMarkAllRead, "Mark All as Read");
      const int label_width = impl_->title14->text_width(label);
      const std::uint8_t colour[4] = {
          kGold[0], kGold[1], kGold[2],
          static_cast<std::uint8_t>(state.has_unread_codex() ? 255 : 165)};
      const int baseline = py(631.0 + 14.0) + impl_->title14->ascent();
      draw_text(canvas, width, height, *impl_->title14, label, px(99.0 + 181.5) - label_width / 2,
                baseline, colour, 1.0, nullptr);
    }
  }

  if (state.tab == JournalTab::Content && impl_->body14 && state.lists[4].empty()) {
    const std::string message = "No downloadable content available";
    const int width_px = impl_->body14->text_width(message);
    draw_text(canvas, width, height, *impl_->body14, message,
              px(kListX + (kListW - width_px / std::max(1.0, scale)) / 2.0),
              py(kListY + 40.0) + impl_->body14->ascent(), kInk, 0.85, nullptr);
  }
}

int JournalMenuRenderer::tab_at(double sx, double sy) const {
  for (std::size_t index = 0; index < kJournalTabCount; ++index) {
    if (kTabHit[index].contains(sx, sy)) {
      return static_cast<int>(index);
    }
  }
  return -1;
}

bool JournalMenuRenderer::close_at(double sx, double sy) const {
  return StageRect{897.0, 60.0, 28.0, 24.0}.contains(sx, sy);
}

int JournalMenuRenderer::button_at(const JournalMenuState& state, double sx, double sy) const {
  if (state.tab == JournalTab::CurrentQuests) {
    if (StageRect{99.0, 640.0, 180.0, 42.0}.contains(sx, sy)) {
      return 0;
    }
    if (StageRect{279.0, 640.0, 181.0, 41.0}.contains(sx, sy)) {
      return 1;
    }
    return -1;
  }
  if (state.tab == JournalTab::Codex) {
    return StageRect{99.0, 631.0, 363.0, 45.0}.contains(sx, sy) ? 0 : -1;
  }
  return -1;
}

int JournalMenuRenderer::row_at(const JournalMenuState& state, double sx, double sy) const {
  if (sx < kRowX - 1.0 || sx >= kRowX + kRowWidth + 1.0 || sy < kListY || sy >= kListY + kListH) {
    return -1;
  }
  const double content_y =
      sy - kListY + static_cast<double>(state.list_scroll[static_cast<std::size_t>(state.tab)]);
  const auto layout = layout_rows(state, state.tab);
  const auto& rows = state.rows();
  for (auto it = layout.rbegin(); it != layout.rend(); ++it) {
    const auto& laid = *it;
    if (laid.index >= rows.size()) {
      continue;
    }
    if (sx >= laid.x && sx < laid.x + laid.w && content_y >= laid.y &&
        content_y < laid.y + laid.h) {
      return static_cast<int>(laid.index);
    }
  }
  return -1;
}

bool JournalMenuRenderer::description_at(double sx, double sy) const {
  return StageRect{521.0, 78.0, 412.0, 575.0}.contains(sx, sy);
}

void JournalMenuRenderer::ensure_selection_visible(JournalMenuState& state) const {
  const std::size_t tab_index = static_cast<std::size_t>(state.tab);
  const std::size_t selected = state.selected[tab_index];
  if (selected == kNoJournalRow) {
    state.list_scroll[tab_index] = 0;
    return;
  }
  double total_height = 0.0;
  const auto layout = layout_rows(state, state.tab, &total_height);
  const auto found = std::find_if(layout.begin(), layout.end(),
                                  [&](const RowLayout& item) { return item.index == selected; });
  const int max_scroll = std::max(0, static_cast<int>(std::ceil(total_height - kListH)));
  int scroll = std::clamp(state.list_scroll[tab_index], 0, max_scroll);
  if (found != layout.end()) {
    if (found->y < scroll) {
      scroll = static_cast<int>(std::floor(found->y));
    } else if (found->y + found->h > scroll + kListH) {
      scroll = static_cast<int>(std::ceil(found->y + found->h - kListH));
    }
  }
  state.list_scroll[tab_index] = std::clamp(scroll, 0, max_scroll);
}

void JournalMenuRenderer::scroll_list(JournalMenuState& state, int delta_rows) const {
  const std::size_t tab_index = static_cast<std::size_t>(state.tab);
  double total_height = 0.0;
  layout_rows(state, state.tab, &total_height);
  const int max_scroll = std::max(0, static_cast<int>(std::ceil(total_height - kListH)));
  state.list_scroll[tab_index] =
      std::clamp(state.list_scroll[tab_index] + delta_rows * 38, 0, max_scroll);
  state.hover_row = -1;
}

void JournalMenuRenderer::scroll_description(JournalMenuState& state, int delta_lines) const {
  const auto* selected = state.selected_row();
  if (selected == nullptr) {
    state.description_scroll = 0;
    return;
  }
  const std::string description = selected->description;
  const double scale =
      (impl_ != nullptr && impl_->font_scale > 0.0) ? impl_->font_scale : 1.0;
  const auto stage_line_height = [scale](const FontFace& face) {
    return std::max(12, static_cast<int>(std::lround(face.line_height() / scale)));
  };
  int max_scroll = 0;
  if (impl_ != nullptr && impl_->body14) {
    if (state.tab == JournalTab::Content && selected->kind == JournalListRow::Kind::ContentEntry &&
        !description.empty()) {
      const auto lines = wrap_content_lines(
          *impl_->body14, description,
          static_cast<int>(std::lround(kContentDescriptionW * scale)));
      const int line_height = stage_line_height(*impl_->body14);
      const int visible_lines =
          std::max(1, static_cast<int>(kContentDescriptionH) / std::max(1, line_height));
      max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_lines);
    } else if (state.tab == JournalTab::CurrentQuests || state.tab == JournalTab::CompletedQuests) {
      const std::size_t selected_index = state.selected[static_cast<std::size_t>(state.tab)];
      const QuestDescriptionLayout layout = build_quest_description_layout(
          state, selected_index, impl_->body14.get(), impl_->body13.get(), impl_->body12.get(), scale);
      const int line_height = std::max(12, layout.base_line_height);
      if (layout.content_height > kDescriptionH) {
        max_scroll = static_cast<int>(
            std::ceil((layout.content_height - kDescriptionH) / static_cast<double>(line_height)));
      }
    } else if (!description.empty()) {
      const RichText rich = parse_rich_text(description);
      const auto lines = wrap_rich_text(*impl_->body14, rich,
                                        static_cast<int>(std::lround(kDescriptionW * scale)));
      const int line_height = stage_line_height(*impl_->body14);
      const int visible_lines =
          std::max(1, static_cast<int>(std::lround(kDescriptionH)) / std::max(1, line_height));
      max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_lines);
    }
  }
  state.description_scroll = std::clamp(state.description_scroll + delta_lines, 0, max_scroll);
}

}  // namespace dao::ui
