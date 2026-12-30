#include "dao/ui/title_screen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>

namespace dao::ui {
namespace {

constexpr float kStageWidth = 1024.0F;
constexpr float kStageHeight = 768.0F;
constexpr float kDesignWidth = 1920.0F;
constexpr float kDesignHeight = 1080.0F;
// BackgroundImageContainer placement inside the 1024x768 stage.
constexpr float kBgScale = 0.64F;
constexpr float kBgTx = -102.8F;
constexpr float kBgTy = -0.1F;
constexpr double kCloud1Loop = 7498.0;
constexpr double kCloud1Speed = 7498.0 / 900.0;
constexpr double kCloud2Loop = 3150.0;
constexpr double kCloud2Speed = 3150.0 / 200.0;
constexpr double kCloud2StartX = 865.0;
constexpr double kCloud2PanelWidth = 2301.75F;
constexpr double kCloud2PanelHeight = 352.0;
constexpr float kLogoBaseX = 423.1F;
// Retail AlignedLayout right-anchors the menu closer to the screen edge than
// the raw GFX text bounds (native right bound 990 vs safe-area right ~1019).
constexpr float kMenuRightShift = 29.0F;
// Logo_mc ScaleToScreen: PreserveAspectRatio + MaxScale 1.3, top/right aligned.
constexpr float kLogoScale = 1.3F;
constexpr float kLogoRightMargin = 3.0F;

std::string trim(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::vector<std::string> split_space(const std::string& line) {
  std::istringstream stream(line);
  std::vector<std::string> parts;
  std::string part;
  while (stream >> part) parts.push_back(part);
  return parts;
}

std::vector<std::string> split_char(const std::string& line, char separator) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const auto position = line.find(separator, start);
    if (position == std::string::npos) {
      parts.push_back(line.substr(start));
      return parts;
    }
    parts.push_back(line.substr(start, position - start));
    start = position + 1;
  }
}

struct Curve {
  int frames = 0;
  int channels = 0;
  std::vector<float> values;

  [[nodiscard]] float at(double frame, int channel, bool loop) const {
    if (frames <= 0 || channels <= 0) return 0.0F;
    if (channel < 0 || channel >= channels) return 0.0F;
    double index = frame;
    if (loop) {
      index = std::fmod(index, static_cast<double>(frames));
      if (index < 0.0) index += frames;
    } else {
      index = std::clamp(index, 0.0, static_cast<double>(frames - 1));
    }
    const int frame_index = static_cast<int>(std::floor(index + 1e-6));
    return values[static_cast<std::size_t>(frame_index) * channels + channel];
  }
};

struct UiDesc {
  std::string texture;
  float x = 0.0F;
  float y = 0.0F;
  float width = 0.0F;
  float height = 0.0F;
  std::string anchor;
};

struct Sample {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 0;
};

Sample sample_texture(const dao::render::Texture& texture, double u, double v) {
  if (texture.width <= 0 || texture.height <= 0 || texture.rgba.empty()) return {};
  const double fx = u * texture.width - 0.5;
  const double fy = v * texture.height - 0.5;
  const int x0 = static_cast<int>(std::floor(fx));
  const int y0 = static_cast<int>(std::floor(fy));
  const double tx = fx - x0;
  const double ty = fy - y0;
  const auto pixel = [&](int x, int y) -> Sample {
    x = std::clamp(x, 0, texture.width - 1);
    y = std::clamp(y, 0, texture.height - 1);
    const auto offset = (static_cast<std::size_t>(y) * texture.width + x) * 4;
    return {texture.rgba[offset], texture.rgba[offset + 1], texture.rgba[offset + 2],
            texture.rgba[offset + 3]};
  };
  const Sample p00 = pixel(x0, y0);
  const Sample p10 = pixel(x0 + 1, y0);
  const Sample p01 = pixel(x0, y0 + 1);
  const Sample p11 = pixel(x0 + 1, y0 + 1);
  const auto blend = [&](std::uint8_t a00, std::uint8_t a10, std::uint8_t a01,
                         std::uint8_t a11) -> std::uint8_t {
    const double top = a00 + (a10 - a00) * tx;
    const double bottom = a01 + (a11 - a01) * tx;
    return static_cast<std::uint8_t>(
        std::clamp(std::lround(top + (bottom - top) * ty), 0L, 255L));
  };
  Sample out;
  out.r = blend(p00.r, p10.r, p01.r, p11.r);
  out.g = blend(p00.g, p10.g, p01.g, p11.g);
  out.b = blend(p00.b, p10.b, p01.b, p11.b);
  out.a = blend(p00.a, p10.a, p01.a, p11.a);
  return out;
}

}  // namespace

struct TitleScreen::Impl {
  bool loaded = false;
  bool has_saves = false;
  bool intro = true;
  double intro_time = 0.0;
  double bg_time = 0.0;
  int active_row = -1;
  double hover_progress[9] = {};
  double hover_time[9] = {};
  int last_width = 1920;
  int last_height = 1080;

  std::vector<std::unique_ptr<dao::render::Texture>> owned_textures;
  std::unordered_map<std::string, dao::render::Texture*> textures;
  std::unordered_map<std::string, Curve> curves;
  std::unordered_map<std::string, UiDesc> ui;
  std::unordered_map<std::string, UiDesc> ui_dim;
  UiDesc logo;
  UiDesc copyright;
  float rowblock_x = 604.1F;
  float rowblock_y = 334.0F;
  std::unordered_map<std::string, std::pair<float, float>> row_offsets;
  std::vector<TitleRow> rows;
  std::vector<TitleQuad> quads;

  // Blood drop atlas descriptor.
  std::string blood_texture;
  float blood_x = 0.0F;
  float blood_y = 0.0F;
  float blood_tile_w = 0.0F;
  float blood_tile_h = 0.0F;
  int blood_cols = 20;
  int blood_rows = 20;
  int blood_frames = 393;
  int blood_period = 1124;

  float logo_settle_x = kLogoBaseX;

  std::unique_ptr<dao::render::Texture> sweep_texture;
  const dao::render::Texture* logo_mask = nullptr;

  dao::render::Texture* texture(const std::string& key) const {
    const auto found = textures.find(key);
    return found == textures.end() ? nullptr : found->second;
  }

  const Curve* curve(const std::string& key) const {
    const auto found = curves.find(key);
    return found == curves.end() ? nullptr : &found->second;
  }

  bool row_visible(int row) const {
    if (row < 0 || row >= static_cast<int>(rows.size())) return false;
    if (rows[row].clip == "ResumeButton" && !has_saves) return false;
    return true;
  }

  bool row_enabled(int row) const {
    if (!row_visible(row)) return false;
    if (rows[row].clip == "LoadGameButton" && !has_saves) return false;
    return true;
  }

  float ui_scale(int width, int height) const {
    return std::max(1.0F, std::min(width / kDesignWidth, height / kDesignHeight));
  }

  void update_sweep(int frame, float logo_alpha) {
    if (!sweep_texture || logo_mask == nullptr) return;
    const Curve* sweep = curve("sweep");
    if (sweep == nullptr || sweep->frames <= frame) return;
    const float a = sweep->at(frame, 0, false);
    const float b = sweep->at(frame, 1, false);
    const float c = sweep->at(frame, 2, false);
    const float d = sweep->at(frame, 3, false);
    const float tx = sweep->at(frame, 4, false);
    const float ty = sweep->at(frame, 5, false);
    const float spark_alpha = sweep->at(frame, 6, false);
    (void)logo_alpha;
    auto& out = *sweep_texture;
    if (spark_alpha <= 0.002F) {
      std::fill(out.rgba.begin(), out.rgba.end(), 0);
      ++out.revision;
      return;
    }
    const auto* spark = texture("spark_i14");
    const float det = a * d - b * c;
    if (spark == nullptr || std::fabs(det) < 1e-6F) return;
    // mask and sweep share the logo layer's auth rectangle
    const float mask_w = static_cast<float>(logo_mask->width);
    const float mask_h = static_cast<float>(logo_mask->height);
    const float out_w = static_cast<float>(out.width);
    const float out_h = static_cast<float>(out.height);
    // Logo layer origin in auth stage coordinates.
    const float origin_x = logo.x;
    const float origin_y = logo.y;
    const float logo_w = logo.width;
    const float logo_h = logo.height;
    for (int py = 0; py < out.height; ++py) {
      const float auth_y = origin_y + (static_cast<float>(py) + 0.5F) * logo_h / out_h;
      const float mask_v = (static_cast<float>(py) + 0.5F) / out_h;
      for (int px = 0; px < out.width; ++px) {
        const float auth_x =
            origin_x + (static_cast<float>(px) + 0.5F) * logo_w / out_w;
        const float mask_u = (static_cast<float>(px) + 0.5F) / out_w;
        const Sample mask_px = sample_texture(*logo_mask, mask_u, mask_v);
        if (mask_px.a == 0) continue;
        const float qx = auth_x - (kLogoBaseX + 37.2F + tx);
        const float qy = auth_y - (55.0F + 2.3F + ty);
        const float u = (qx * d - c * qy) / det;
        const float v = (-b * qx + a * qy) / det;
        if (u < 0.0F || u > 70.0F || v < 0.0F || v > 70.0F) continue;
        const Sample spark_px = sample_texture(*spark, u / 70.0F, v / 70.0F);
        if (spark_px.a == 0) continue;
        const float alpha = (static_cast<float>(spark_px.a) / 255.0F) *
                            (static_cast<float>(mask_px.a) / 255.0F) * spark_alpha;
        if (alpha <= 0.001F) continue;
        const auto offset = (static_cast<std::size_t>(py) * out.width + px) * 4;
        out.rgba[offset] = spark_px.r;
        out.rgba[offset + 1] = spark_px.g;
        out.rgba[offset + 2] = spark_px.b;
        out.rgba[offset + 3] = static_cast<std::uint8_t>(
            std::clamp(std::lround(alpha * 255.0F), 0L, 255L));
      }
    }
    (void)mask_w;
    (void)mask_h;
    ++out.revision;
  }
};

TitleScreen::TitleScreen() : impl_(std::make_unique<Impl>()) {}
TitleScreen::~TitleScreen() = default;

bool TitleScreen::loaded() const { return impl_->loaded; }
bool TitleScreen::has_saved_games() const { return impl_->has_saves; }
void TitleScreen::set_saved_games(bool has_saves) { impl_->has_saves = has_saves; }
int TitleScreen::active_row() const { return impl_->active_row; }
double TitleScreen::elapsed_seconds() const { return impl_->bg_time; }

void TitleScreen::reset_intro() {
  impl_->intro = true;
  impl_->intro_time = 0.0;
  impl_->bg_time = 0.0;
  for (double& value : impl_->hover_progress) value = 0.0;
  for (double& value : impl_->hover_time) value = 0.0;
  impl_->active_row = -1;
}

void TitleScreen::settle_intro() {
  impl_->intro = false;
  impl_->intro_time = 10.0;
  impl_->bg_time = 100.0 / 60.0;
  for (double& value : impl_->hover_progress) value = 0.0;
  for (double& value : impl_->hover_time) value = 0.0;
  impl_->active_row = -1;
}

void TitleScreen::set_active_row(int row) {
  if (row == impl_->active_row) return;
  if (row >= 0 && !impl_->row_enabled(row)) row = -1;
  impl_->active_row = row;
  if (row >= 0) impl_->hover_time[row] = 0.0;
}

float TitleScreen::row_hover_seconds(int row) const {
  if (row < 0 || row >= 9) return 0.0F;
  return static_cast<float>(impl_->hover_progress[row] >= 1.0 ? impl_->hover_time[row]
                                                               : 0.0);
}

const std::vector<TitleRow>& TitleScreen::rows() const { return impl_->rows; }

int TitleScreen::row_index(std::string_view clip) const {
  for (std::size_t index = 0; index < impl_->rows.size(); ++index) {
    if (impl_->rows[index].clip == clip) return static_cast<int>(index);
  }
  return -1;
}

bool TitleScreen::row_enabled(int row) const { return impl_->row_enabled(row); }
bool TitleScreen::row_visible(int row) const { return impl_->row_visible(row); }

int TitleScreen::row_at(float logical_x, float logical_y, int width, int height) const {
  if (width <= 0 || height <= 0) return -1;
  const float scale = impl_->ui_scale(width, height);
  const float origin_x = static_cast<float>(width) - kStageWidth * scale;
  const float origin_y = static_cast<float>(height) - kStageHeight * scale;
  for (int index = 0; index < static_cast<int>(impl_->rows.size()); ++index) {
    if (!impl_->row_visible(index) || !impl_->row_enabled(index)) continue;
    const TitleRow& row = impl_->rows[index];
    const float x0 = origin_x + (row.x + kMenuRightShift) * scale;
    const float y0 = origin_y + row.y * scale;
    const float x1 = x0 + row.width * scale;
    const float y1 = origin_y + (row.y + row.height) * scale;
    if (logical_x >= x0 && logical_x <= x1 && logical_y >= y0 && logical_y <= y1) {
      return index;
    }
  }
  return -1;
}

bool TitleScreen::load(const std::filesystem::path& asset_dir) {
  Impl& state = *impl_;
  state.loaded = false;
  state.owned_textures.clear();
  state.textures.clear();
  state.curves.clear();
  state.ui.clear();
  state.ui_dim.clear();
  state.rows.clear();
  state.row_offsets.clear();
  state.quads.clear();

  const auto meta_path = asset_dir / "title.meta";
  std::ifstream meta(meta_path);
  if (!meta) return false;
  struct TextureDesc {
    std::string key;
    int width = 0;
    int height = 0;
    std::string file;
  };
  std::vector<TextureDesc> texture_descs;
  struct CurveDesc {
    std::string name;
    int frames = 0;
    int channels = 0;
    std::string file;
  };
  std::vector<CurveDesc> curve_descs;

  std::string line;
  while (std::getline(meta, line)) {
    line = trim(line);
    if (line.empty()) continue;
    const auto parts = split_space(line);
    if (parts.empty()) continue;
    if (parts[0] == "tex" && parts.size() >= 5) {
      texture_descs.push_back({parts[1], std::stoi(parts[2]), std::stoi(parts[3]),
                               parts[4]});
    } else if (parts[0] == "curve" && parts.size() >= 5) {
      curve_descs.push_back({parts[1], std::stoi(parts[2]), std::stoi(parts[3]),
                             parts[4]});
    } else if (parts[0] == "ui" && parts.size() >= 8) {
      UiDesc desc;
      desc.texture = parts[2];
      desc.x = std::stof(parts[3]);
      desc.y = std::stof(parts[4]);
      desc.width = std::stof(parts[5]);
      desc.height = std::stof(parts[6]);
      desc.anchor = parts[7];
      if (parts[1] == "logo") {
        state.logo = desc;
      } else if (parts[1] == "copyright") {
        state.copyright = desc;
      } else {
        state.ui[parts[1]] = desc;
      }
    } else if (parts[0] == "uidim" && parts.size() >= 6) {
      UiDesc desc;
      desc.texture = parts[2];
      desc.x = std::stof(parts[3]);
      desc.y = std::stof(parts[4]);
      desc.width = std::stof(parts[5]);
      desc.height = std::stof(parts[6]);
      desc.anchor = "bottom-right";
      state.ui_dim[parts[1]] = desc;
    } else if (parts[0] == "rowblock" && parts.size() >= 3) {
      state.rowblock_x = std::stof(parts[1]);
      state.rowblock_y = std::stof(parts[2]);
    } else if (parts[0] == "rowo" && parts.size() >= 4) {
      state.row_offsets[parts[1]] = {std::stof(parts[2]), std::stof(parts[3])};
    } else if (parts[0] == "blood" && parts.size() >= 10) {
      state.blood_texture = parts[1];
      state.blood_x = std::stof(parts[2]);
      state.blood_y = std::stof(parts[3]);
      state.blood_tile_w = std::stof(parts[4]);
      state.blood_tile_h = std::stof(parts[5]);
      state.blood_cols = std::stoi(parts[6]);
      state.blood_rows = std::stoi(parts[7]);
      state.blood_frames = std::stoi(parts[8]);
      state.blood_period = std::stoi(parts[9]);
    }
  }
  for (const auto& desc : texture_descs) {
    std::ifstream file(asset_dir / desc.file, std::ios::binary);
    if (!file) {
      std::fprintf(stderr, "title: missing texture %s\n", desc.file.c_str());
      return false;
    }
    auto texture = std::make_unique<dao::render::Texture>();
    texture->width = desc.width;
    texture->height = desc.height;
    texture->rgba.resize(static_cast<std::size_t>(desc.width) * desc.height * 4);
    file.read(reinterpret_cast<char*>(texture->rgba.data()),
              static_cast<std::streamsize>(texture->rgba.size()));
    if (file.gcount() != static_cast<std::streamsize>(texture->rgba.size())) {
      std::fprintf(stderr, "title: short texture %s\n", desc.file.c_str());
      return false;
    }
    texture->mipmaps = true;
    state.textures[desc.key] = texture.get();
    state.owned_textures.push_back(std::move(texture));
  }
  for (const auto& desc : curve_descs) {
    std::ifstream file(asset_dir / "curves" / desc.file, std::ios::binary);
    if (!file) {
      std::fprintf(stderr, "title: missing curve %s\n", desc.file.c_str());
      return false;
    }
    Curve curve_data;
    curve_data.frames = desc.frames;
    curve_data.channels = desc.channels;
    curve_data.values.resize(static_cast<std::size_t>(desc.frames) * desc.channels);
    file.read(reinterpret_cast<char*>(curve_data.values.data()),
              static_cast<std::streamsize>(curve_data.values.size() * sizeof(float)));
    if (file.gcount() !=
        static_cast<std::streamsize>(curve_data.values.size() * sizeof(float))) {
      std::fprintf(stderr, "title: short curve %s\n", desc.file.c_str());
      return false;
    }
    state.curves[desc.name] = std::move(curve_data);
  }
  // Rows (hit rects + labels) in top-to-bottom visual order.
  std::ifstream rows_file(asset_dir / "title.rows");
  if (!rows_file) return false;
  while (std::getline(rows_file, line)) {
    line = trim(line);
    if (line.empty() || line.rfind("stage|", 0) == 0) continue;
    const auto fields = split_char(line, '|');
    if (fields.size() < 6) continue;
    TitleRow row;
    row.clip = fields[0];
    row.text = fields[1];
    row.x = std::stof(fields[2]);
    row.y = std::stof(fields[3]);
    row.width = std::stof(fields[4]);
    row.height = std::stof(fields[5]);
    state.rows.push_back(std::move(row));
  }
  std::sort(state.rows.begin(), state.rows.end(),
            [](const TitleRow& left, const TitleRow& right) { return left.y < right.y; });
  if (state.rows.empty() || state.texture(state.logo.texture) == nullptr) return false;

  // Logo shine sweep dynamic layer (same pixel size as the baked mask).
  state.logo_mask = state.texture("ui_logo_mask");
  if (state.logo_mask == nullptr) return false;
  state.sweep_texture = std::make_unique<dao::render::Texture>();
  state.sweep_texture->width = state.logo_mask->width;
  state.sweep_texture->height = state.logo_mask->height;
  state.sweep_texture->rgba.assign(
      static_cast<std::size_t>(state.sweep_texture->width) * state.sweep_texture->height * 4,
      0);
  state.sweep_texture->mipmaps = false;

  if (const Curve* logo_x = state.curve("root_logo_x")) {
    const int settled_frame = std::min(239, logo_x->frames - 1);
    state.logo_settle_x = logo_x->at(settled_frame, 0, false);
  }
  state.loaded = true;
  return true;
}

namespace {

struct QuadBuilder {
  int width;
  int height;
  float ui_scale;
  float stage_origin_x;
  float stage_origin_y;
  float bg_scale;
  float bg_origin_x;
  float bg_origin_y;

  QuadBuilder(int w, int h)
      : width(w),
        height(h),
        ui_scale(std::max(1.0F, std::min(w / kDesignWidth, h / kDesignHeight))),
        stage_origin_x(static_cast<float>(w) - kStageWidth * ui_scale),
        stage_origin_y(static_cast<float>(h) - kStageHeight * ui_scale),
        bg_scale(std::max(w / kStageWidth, h / kStageHeight)),
        bg_origin_x((static_cast<float>(w) - kStageWidth * bg_scale) * 0.5F),
        bg_origin_y((static_cast<float>(h) - kStageHeight * bg_scale) * 0.5F) {}

  void auth_point(float ax, float ay, float& sx, float& sy) const {
    sx = stage_origin_x + (ax + kMenuRightShift) * ui_scale;
    sy = stage_origin_y + ay * ui_scale;
  }

  void art_point(float ax, float ay, float& sx, float& sy) const {
    sx = bg_origin_x + (kBgTx + kBgScale * ax) * bg_scale;
    sy = bg_origin_y + (kBgTy + kBgScale * ay) * bg_scale;
  }
};

void push_rect(std::vector<TitleQuad>& quads, const dao::render::Texture* texture,
               float x0, float y0, float x1, float y1, float alpha, bool multiply) {
  if (texture == nullptr || alpha <= 0.001F || x1 <= x0 || y1 <= y0) return;
  TitleQuad quad;
  quad.texture = texture;
  quad.alpha = alpha;
  quad.multiply = multiply;
  quad.corners[0][0] = x0;
  quad.corners[0][1] = y0;
  quad.corners[1][0] = x1;
  quad.corners[1][1] = y0;
  quad.corners[2][0] = x0;
  quad.corners[2][1] = y1;
  quad.corners[3][0] = x1;
  quad.corners[3][1] = y1;
  quads.push_back(quad);
}

void push_auth_rect(std::vector<TitleQuad>& quads, const QuadBuilder& layout,
                    const dao::render::Texture* texture, const UiDesc& desc, float dx,
                    float dy, float alpha, bool multiply) {
  if (texture == nullptr || alpha <= 0.001F) return;
  float x0 = 0.0F;
  float y0 = 0.0F;
  if (desc.anchor == "top-right") {
    x0 = static_cast<float>(layout.width) -
         (kStageWidth - (desc.x + dx)) * layout.ui_scale;
    y0 = (desc.y + dy) * layout.ui_scale;
  } else if (desc.anchor == "center-bottom") {
    x0 = layout.width * 0.5F + (desc.x + dx - kStageWidth * 0.5F) * layout.ui_scale;
    y0 = static_cast<float>(layout.height) -
         (kStageHeight - (desc.y + dy)) * layout.ui_scale;
  } else {
    x0 = layout.stage_origin_x +
         (desc.x + dx + kMenuRightShift) * layout.ui_scale;
    y0 = layout.stage_origin_y + (desc.y + dy) * layout.ui_scale;
  }
  push_rect(quads, texture, x0, y0, x0 + desc.width * layout.ui_scale,
            y0 + desc.height * layout.ui_scale, alpha, multiply);
}

void push_auth_affine(std::vector<TitleQuad>& quads, const QuadBuilder& layout,
                      const dao::render::Texture* texture, float x0, float y0, float x1,
                      float y1, float x2, float y2, float x3, float y3, float alpha) {
  if (texture == nullptr || alpha <= 0.001F) return;
  TitleQuad quad;
  quad.texture = texture;
  quad.alpha = alpha;
  const float xs[4] = {x0, x1, x2, x3};
  const float ys[4] = {y0, y1, y2, y3};
  for (int index = 0; index < 4; ++index) {
    layout.auth_point(xs[index], ys[index], quad.corners[index][0], quad.corners[index][1]);
  }
  quads.push_back(quad);
}

}  // namespace

const std::vector<TitleQuad>& TitleScreen::build_frame(double dt, int width, int height) {
  Impl& state = *impl_;
  state.quads.clear();
  if (!state.loaded || width <= 0 || height <= 0) return state.quads;
  state.last_width = width;
  state.last_height = height;
  if (dt < 0.0) dt = 0.0;
  state.bg_time += dt;
  if (state.intro) {
    state.intro_time += dt;
    if (state.intro_time > 10.0) {
      state.intro_time = 10.0;
      state.intro = false;
    }
  }
  for (int row = 0; row < 9; ++row) {
    const bool target = row == state.active_row && state.row_enabled(row);
    const double step = dt * 60.0 / 13.0;
    if (target) {
      state.hover_progress[row] = std::min(1.0, state.hover_progress[row] + step);
      state.hover_time[row] += dt;
    } else if (state.hover_progress[row] > 0.0) {
      state.hover_progress[row] = std::max(0.0, state.hover_progress[row] - step);
      state.hover_time[row] = 0.0;
    }
  }
  if (state.active_row >= 0 && !state.row_enabled(state.active_row)) {
    state.active_row = -1;
  }

  const QuadBuilder layout(width, height);
  auto& quads = state.quads;
  quads.reserve(48);

  const auto add_bg_rect = [&](const char* key, float ax, float ay, float aw, float ah,
                               float alpha, bool multiply) {
    const auto* texture = state.texture(key);
    if (texture == nullptr || alpha <= 0.001F) return;
    float x0, y0, x1, y1;
    layout.art_point(ax, ay, x0, y0);
    layout.art_point(ax + aw, ay + ah, x1, y1);
    push_rect(quads, texture, x0, y0, x1, y1, alpha, multiply);
  };
  const auto add_fullscreen = [&](const char* key, float alpha, bool multiply) {
    const auto* texture = state.texture(key);
    if (texture == nullptr || alpha <= 0.001F) return;
    push_rect(quads, texture, 0.0F, 0.0F, static_cast<float>(width),
              static_cast<float>(height), alpha, multiply);
  };

  // ------------------------------------------------------------------ sky
  const double cloud1_x = -std::fmod(kCloud1Speed * state.bg_time, kCloud1Loop);
  const double cloud1_panels[4] = {0.0, 2500.0, 5000.0, 7500.0};
  const char* cloud1_keys[4] = {"cloud1a", "cloud1b", "cloud1c", "cloud1a"};
  for (int index = 0; index < 4; ++index) {
    add_bg_rect(cloud1_keys[index],
                static_cast<float>(cloud1_x + cloud1_panels[index]), 0.0F, 2500.0F,
                1200.0F, 1.0F, false);
  }
  double cloud2_x = std::fmod(kCloud2StartX - kCloud2Speed * state.bg_time, kCloud2Loop);
  if (cloud2_x < -kCloud2Loop) cloud2_x += kCloud2Loop;
  add_bg_rect("cloud2f", static_cast<float>(cloud2_x), 0.0F,
              static_cast<float>(kCloud2PanelWidth),
              static_cast<float>(kCloud2PanelHeight), 1.0F, true);
  add_bg_rect("cloud2f", static_cast<float>(cloud2_x + kCloud2Loop), 0.0F,
              static_cast<float>(kCloud2PanelWidth),
              static_cast<float>(kCloud2PanelHeight), 1.0F, true);

  // BackgroundImageContainer depth 9 glow, then sprite 228's layers.
  add_bg_rect("glow_id1", 168.0F, 428.0F, 1137.0F, 529.0F, 0.80078125F, false);

  const Curve* bg_loop = state.curve("bg_loop");
  const double bg_frame =
      std::fmod(state.bg_time * 60.0, 1487.0);
  add_bg_rect("id4", 308.0F, 625.0F, 894.0F, 393.0F, 1.0F, false);
  if (bg_loop != nullptr) {
    add_bg_rect("id7", bg_loop->at(bg_frame, 0, true), bg_loop->at(bg_frame, 1, true),
                1194.0F, 522.0F, 1.0F, false);
  }
  add_bg_rect("ida", 58.0F, 435.0F, 1148.0F, 672.0F, 1.0F, false);
  if (bg_loop != nullptr) {
    add_bg_rect("id7", bg_loop->at(bg_frame, 2, true), bg_loop->at(bg_frame, 3, true),
                1194.0F, 522.0F, 1.0F, false);
  }
  add_bg_rect("idd", 446.0F, 921.0F, 607.0F, 279.0F, 1.0F, false);
  add_bg_rect("ide", 0.0F, 487.0F, 446.0F, 713.0F, 1.0F, false);
  add_bg_rect("idf", 1053.0F, 0.0F, 867.0F, 1200.0F, 1.0F, false);
  if (bg_loop != nullptr) {
    add_bg_rect("grad_vignettef", 0.0F, 0.0F, 1920.0F, 1200.0F,
                bg_loop->at(bg_frame, 4, true), true);
  }

  // Drifting fog.
  const Curve* fog = state.curve("fog");
  if (fog != nullptr) {
    const double fog_frame = std::fmod(state.bg_time * 60.0, 10463.0);
    add_bg_rect("ie5", -182.0F + fog->at(fog_frame, 0, true), 700.0F, 1626.0F, 358.0F,
                fog->at(fog_frame, 1, true), false);
  }

  // Morph-shape blood drop (frames 0..392 of a 1124-frame loop).
  if (const auto* atlas = state.texture(state.blood_texture)) {
    const int blood_frame =
        static_cast<int>(std::floor(std::fmod(state.bg_time * 60.0, state.blood_period)));
    if (blood_frame >= 0 && blood_frame < state.blood_frames) {
      const int column = blood_frame % state.blood_cols;
      const int row = blood_frame / state.blood_cols;
      TitleQuad quad;
      quad.texture = atlas;
      quad.alpha = 1.0F;
      quad.uv[0][0] = static_cast<float>(column * state.blood_tile_w) / atlas->width;
      quad.uv[0][1] = static_cast<float>(row * state.blood_tile_h) / atlas->height;
      quad.uv[1][0] =
          static_cast<float>((column + 1) * state.blood_tile_w) / atlas->width;
      quad.uv[1][1] = quad.uv[0][1];
      quad.uv[2][0] = quad.uv[0][0];
      quad.uv[2][1] =
          static_cast<float>((row + 1) * state.blood_tile_h) / atlas->height;
      quad.uv[3][0] = quad.uv[1][0];
      quad.uv[3][1] = quad.uv[2][1];
      float x0, y0, x1, y1;
      layout.art_point(state.blood_x, state.blood_y, x0, y0);
      layout.art_point(state.blood_x + state.blood_tile_w,
                       state.blood_y + state.blood_tile_h, x1, y1);
      quad.corners[0][0] = x0;
      quad.corners[0][1] = y0;
      quad.corners[1][0] = x1;
      quad.corners[1][1] = y0;
      quad.corners[2][0] = x0;
      quad.corners[2][1] = y1;
      quad.corners[3][0] = x1;
      quad.corners[3][1] = y1;
      quads.push_back(quad);
    }
  }

  // Sword blood (IF4) and foreground mound (IF3), then embers.
  add_bg_rect("if4", 407.0F, 87.0F, 388.0F, 755.0F, 1.0F, false);
  add_bg_rect("if3", 0.0F, 842.0F, 1920.0F, 358.0F, 1.0F, false);
  const Curve* embers = state.curve("embers");
  if (embers != nullptr) {
    const double ember_frame = std::fmod(state.bg_time * 60.0, 1155.0);
    const float alpha = embers->at(ember_frame, 0, true);
    if (alpha > 0.001F) {
      add_bg_rect("if6", 0.0F, 708.0F, 1602.0F, 492.0F, alpha, false);
    }
  }
  add_bg_rect("ifa", -303.0F, 278.0F, 1548.0F, 870.0F, 1.0F, false);
  add_bg_rect("id7", 0.0F, 474.0F, 1194.0F, 522.0F, 1.0F, false);

  // ------------------------------------------------------------ UI / intro
  // The root timeline hides the menu after frame 240; frames 0..239 are the
  // boot intro + settled title screen.
  const double intro_frame = std::min(state.intro_time * 60.0, 239.0);
  auto intro_curve = [&](const char* name, double frame, bool loop) -> float {
    const Curve* curve = state.curve(name);
    return curve != nullptr ? curve->at(frame, 0, loop) : 1.0F;
  };
  const float edge_alpha = intro_curve("root_edge_a", intro_frame, false);
  const float black_alpha = intro_curve("root_black_a", intro_frame, false);
  const float logo_alpha =
      intro_curve("root_logo_a", intro_frame, false);
  float logo_x = state.logo_settle_x;
  if (const Curve* curve = state.curve("root_logo_x")) {
    logo_x = curve->at(intro_frame, 0, false);
  }
  const float logo_dx = logo_x - state.logo_settle_x;

  // Copyright is under the overlay/edge stack in the movie.
  push_auth_rect(quads, layout, state.texture(state.copyright.texture), state.copyright,
                 0.0F, 0.0F, 1.0F, false);

  add_fullscreen("grad_overlayf", 1.0F, true);
  add_fullscreen("grad_edge", edge_alpha, false);

  if (logo_alpha > 0.001F) {
    // Logo_mc uses ScaleToScreen (max scale 1.3) + top/right alignment.
    const float logo_scale = kLogoScale * layout.ui_scale;
    const float logo_x0 = static_cast<float>(width) -
                          kLogoRightMargin * layout.ui_scale - state.logo.width * logo_scale +
                          logo_dx * layout.ui_scale;
    const float logo_y0 = state.logo.y * layout.ui_scale;
    if (const auto* logo_texture = state.texture(state.logo.texture)) {
      push_rect(quads, logo_texture, logo_x0, logo_y0,
                logo_x0 + state.logo.width * logo_scale,
                logo_y0 + state.logo.height * logo_scale, logo_alpha, false);
    }
    // Logo shine sweep (sprite 182).
    const int sweep_frame =
        static_cast<int>(std::floor(std::fmod(state.bg_time * 60.0, 760.0)));
    if (sweep_frame >= 0 && sweep_frame < 151) {
      const Curve* sweep = state.curve("sweep");
      state.update_sweep(sweep_frame, logo_alpha);
      const float sweep_alpha =
          sweep != nullptr ? sweep->at(sweep_frame, 6, false) * logo_alpha : 0.0F;
      if (sweep_alpha > 0.002F) {
        push_rect(quads, state.sweep_texture.get(), logo_x0, logo_y0,
                  logo_x0 + state.logo.width * logo_scale,
                  logo_y0 + state.logo.height * logo_scale, logo_alpha, false);
      }
    }
  }
  add_fullscreen("black", black_alpha, false);

  // Menu rows with cascade, hover roll-over and sparkles.
  const Curve* cascade = state.curve("cascade");
  const int cascade_frame =
      static_cast<int>(std::clamp(std::floor(intro_frame + 1e-6), 0.0, 42.0));
  for (int index = 0; index < static_cast<int>(state.rows.size()); ++index) {
    if (!state.row_visible(index)) continue;
    const TitleRow& row = state.rows[index];
    const float cascade_alpha =
        cascade != nullptr
            ? cascade->at(cascade_frame, std::min(index, cascade->channels - 1), false)
            : 1.0F;
    if (cascade_alpha <= 0.001F) continue;
    const UiDesc& desc = state.ui["row_" + row.clip];
    const bool enabled = state.row_enabled(index);
    if (enabled && state.hover_progress[index] > 0.0) {
      const double progress = state.hover_progress[index];
      const float highlight_x =
          row.x + static_cast<float>(113.65 - 156.65 * progress);
      const float highlight_y = row.y - 20.0F;
      UiDesc highlight;
      highlight.anchor = "bottom-right";
      highlight.texture = "hover_art";
      highlight.x = highlight_x;
      highlight.y = highlight_y;
      highlight.width = 721.0F;
      highlight.height = 62.0F;
      push_auth_rect(quads, layout, state.texture("hover_art"), highlight, 0.0F, 0.0F,
                     cascade_alpha * static_cast<float>(progress), false);
    }
    const UiDesc& used = enabled ? desc : state.ui_dim["row_" + row.clip];
    const auto* row_texture = state.texture(used.texture);
    if (row_texture != nullptr) {
      push_auth_rect(quads, layout, row_texture, used, 0.0F, 0.0F, cascade_alpha, false);
    }
    if (enabled && state.hover_progress[index] >= 1.0) {
      const int hover_frame =
          static_cast<int>(std::floor(state.hover_time[index] * 60.0));
      if (hover_frame >= 99 && hover_frame <= 178) {
        const Curve* spark = state.curve("rowspark");
        if (spark != nullptr) {
          const int spark_index = std::min(hover_frame - 99, spark->frames - 1);
          const float origin_x = row.x + 345.65F;
          const float origin_y = row.y - 38.45F;
          const char* spark_keys[2] = {"spark_i17", "spark_i14"};
          const float spark_sizes[2] = {15.0F, 70.0F};
          for (int particle = 0; particle < 2; ++particle) {
            const float pa = spark->at(spark_index, particle * 7 + 0, false);
            const float pb = spark->at(spark_index, particle * 7 + 1, false);
            const float pc = spark->at(spark_index, particle * 7 + 2, false);
            const float pd = spark->at(spark_index, particle * 7 + 3, false);
            const float ptx = spark->at(spark_index, particle * 7 + 4, false);
            const float pty = spark->at(spark_index, particle * 7 + 5, false);
            const float palpha = spark->at(spark_index, particle * 7 + 6, false);
            const float size = spark_sizes[particle];
            const auto* spark_texture = state.texture(spark_keys[particle]);
            if (spark_texture == nullptr || palpha <= 0.001F) continue;
            auto transform = [&](float u, float v, float& out_x, float& out_y) {
              out_x = origin_x + ptx + pa * u + pc * v;
              out_y = origin_y + pty + pb * u + pd * v;
            };
            float x0, y0, x1, y1, x2, y2, x3, y3;
            transform(0.0F, 0.0F, x0, y0);
            transform(size, 0.0F, x1, y1);
            transform(0.0F, size, x2, y2);
            transform(size, size, x3, y3);
            push_auth_affine(quads, layout, spark_texture, x0, y0, x1, y1, x2, y2, x3, y3,
                             cascade_alpha * palpha);
          }
        }
      }
    }
  }
  return quads;
}

void compose_display_quads(const std::vector<DisplayQuad>& quads,
                           std::vector<std::uint8_t>& rgba, int width, int height) {
  const std::size_t bytes = static_cast<std::size_t>(width) * height * 4;
  if (rgba.size() < bytes) rgba.resize(bytes);
  for (std::size_t index = 0; index < bytes; index += 4) {
    rgba[index] = 0;
    rgba[index + 1] = 0;
    rgba[index + 2] = 0;
    rgba[index + 3] = 255;
  }
  for (const DisplayQuad& quad : quads) {
    if (quad.texture == nullptr) continue;
    const auto* texture = quad.texture;
    const float ax = quad.corners[1][0] - quad.corners[0][0];
    const float ay = quad.corners[1][1] - quad.corners[0][1];
    const float bx = quad.corners[2][0] - quad.corners[0][0];
    const float by = quad.corners[2][1] - quad.corners[0][1];
    const float det = ax * by - bx * ay;
    if (std::fabs(det) < 1e-6F) continue;
    float min_x = quad.corners[0][0];
    float max_x = min_x;
    float min_y = quad.corners[0][1];
    float max_y = min_y;
    for (int corner = 1; corner < 4; ++corner) {
      min_x = std::min(min_x, quad.corners[corner][0]);
      max_x = std::max(max_x, quad.corners[corner][0]);
      min_y = std::min(min_y, quad.corners[corner][1]);
      max_y = std::max(max_y, quad.corners[corner][1]);
    }
    const int x_start = std::clamp(static_cast<int>(std::floor(min_x)), 0, width - 1);
    const int x_end = std::clamp(static_cast<int>(std::ceil(max_x)), 0, width);
    const int y_start = std::clamp(static_cast<int>(std::floor(min_y)), 0, height - 1);
    const int y_end = std::clamp(static_cast<int>(std::ceil(max_y)), 0, height);
    for (int y = y_start; y < y_end; ++y) {
      for (int x = x_start; x < x_end; ++x) {
        const float px = static_cast<float>(x) + 0.5F;
        const float py = static_cast<float>(y) + 0.5F;
        const float dx = px - quad.corners[0][0];
        const float dy = py - quad.corners[0][1];
        const float s = (dx * by - bx * dy) / det;
        const float t = (ax * dy - dx * ay) / det;
        if (s < -1e-4F || s > 1.0F + 1e-4F || t < -1e-4F || t > 1.0F + 1e-4F) continue;
        const double u = quad.uv[0][0] + s * (quad.uv[1][0] - quad.uv[0][0]) +
                         t * (quad.uv[2][0] - quad.uv[0][0]);
        const double v = quad.uv[0][1] + s * (quad.uv[1][1] - quad.uv[0][1]) +
                         t * (quad.uv[2][1] - quad.uv[0][1]);
        const Sample source = sample_texture(*texture, u, v);
        const auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
        const std::uint8_t tinted_r = static_cast<std::uint8_t>(std::clamp(
            std::lround(source.r * quad.tint[0]), 0L, 255L));
        const std::uint8_t tinted_g = static_cast<std::uint8_t>(std::clamp(
            std::lround(source.g * quad.tint[1]), 0L, 255L));
        const std::uint8_t tinted_b = static_cast<std::uint8_t>(std::clamp(
            std::lround(source.b * quad.tint[2]), 0L, 255L));
        if (quad.multiply) {
          const float amount = std::clamp(quad.alpha, 0.0F, 1.0F);
          const float factor_r = 1.0F - amount * (1.0F - tinted_r / 255.0F);
          const float factor_g = 1.0F - amount * (1.0F - tinted_g / 255.0F);
          const float factor_b = 1.0F - amount * (1.0F - tinted_b / 255.0F);
          rgba[offset] = static_cast<std::uint8_t>(
              std::clamp(std::lround(rgba[offset] * factor_r), 0L, 255L));
          rgba[offset + 1] = static_cast<std::uint8_t>(
              std::clamp(std::lround(rgba[offset + 1] * factor_g), 0L, 255L));
          rgba[offset + 2] = static_cast<std::uint8_t>(
              std::clamp(std::lround(rgba[offset + 2] * factor_b), 0L, 255L));
          rgba[offset + 3] = 255;
        } else {
          const float alpha =
              (source.a / 255.0F) * std::clamp(quad.alpha, 0.0F, 1.0F);
          if (alpha <= 0.001F) continue;
          const float inverse = 1.0F - alpha;
          rgba[offset] = static_cast<std::uint8_t>(std::clamp(
              std::lround(tinted_r * alpha + rgba[offset] * inverse), 0L, 255L));
          rgba[offset + 1] = static_cast<std::uint8_t>(std::clamp(
              std::lround(tinted_g * alpha + rgba[offset + 1] * inverse), 0L, 255L));
          rgba[offset + 2] = static_cast<std::uint8_t>(std::clamp(
              std::lround(tinted_b * alpha + rgba[offset + 2] * inverse), 0L, 255L));
          rgba[offset + 3] = 255;
        }
      }
    }
  }
}
void TitleScreen::compose_cpu(std::vector<std::uint8_t>& rgba, int width, int height) const {
  compose_display_quads(impl_->quads, rgba, width, height);
}

}  // namespace dao::ui
