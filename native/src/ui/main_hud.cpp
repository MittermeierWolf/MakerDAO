#include "dao/ui/main_hud.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <span>
#include <utility>

#include "dao/content/resource_manager.hpp"
#include "dao/ui/font_face.hpp"
#include "dao/ui/hud.hpp"

namespace dao::ui {

namespace {

// Layout of the shipped HUD movies on their 1024x768 stage.
constexpr int kStageWidth = 1024;
constexpr int kStageHeight = 768;

// portraits.gfx: Portraits_mc at (3,8); Portrait{1..4}_mc at (3, -6/93/193/292)
// inside it -> absolute stage top-lefts (6, 2/101/201/300).
constexpr double kPortraitX = 6.0;
constexpr double kPortraitSlotY[kHudPartyMax] = {2.0, 101.0, 201.0, 300.0};
constexpr double kPortraitCenterX = 59.0;  // inside the 114x113 widget
constexpr double kPortraitCenterY = 57.0;
constexpr double kPortraitHitRadius = 47.0;
// SelectAllToggle_mc / HoldPositionToggle_mc at Portraits_mc local (27,397) and
// (55,397): stage x = 3+27 / 3+55 = 30 / 58.
constexpr double kPartyModeX[2] = {30.0, 58.0};
constexpr double kPartyModeCenterOffset = 20.0;
constexpr double kPartyModeHitRadius = 15.0;

// navbar.gfx: NavBar_mc (286,-7) -> Background_mc (2,0) -> Buttons_mc
// (43.2,-2) = (331.2,-9); each button's local offset follows.
constexpr double kNavBaseX = 331.2;
constexpr double kNavBaseY = -9.0;
constexpr double kNavButtonX[kHudNavCount] = {2.0,   38.0,  76.0,  112.0, 151.0,
                                              188.0, 225.0, 266.5, 305.0};
constexpr double kNavButtonY[kHudNavCount] = {0.0, 0.0, 0.0, 0.0, 0.0, 2.0, -1.0, 0.0, 0.0};
constexpr double kNavBarX = 288.0;  // NavBar_mc (286,-7) + Background_mc (2,0)
constexpr double kNavBarY = -7.0;
constexpr double kNavCellSize = 62.0;
constexpr double kNavCellAnchor = 6.0;
constexpr double kNavIconAtlasWidth = 62.0 * 9.0;
constexpr double kNavIconAtlasHeight = 62.0 * 3.0;

// minimap.gfx frame 24.  The baked frame is cropped from stage x=820..1024,
// y=0..230; root MinimapContainer (841,-1) + panel (-10,-1) puts the circular
// mask (shape63) at crop centre (104.5, 98.4) with radius 87.5.
constexpr double kMinimapCropX = 820.0;
constexpr double kMinimapFrameWidth = 204.0;
constexpr double kMinimapFrameHeight = 230.0;
constexpr double kMinimapCenterX = 924.5;  // stage
constexpr double kMinimapCenterY = 98.4;   // stage
constexpr double kMinimapRadius = 86.0;    // interior map radius (stage px)
constexpr double kMinimapHitRadius = 87.5;
constexpr double kMinimapButtonX = 989.0;  // stage
constexpr double kMinimapButtonY = 9.0;
constexpr double kMinimapButtonW = 28.0;
constexpr double kMinimapButtonH = 27.0;
constexpr double kMinimapLabelX = 926.0;  // stage centre
constexpr double kMinimapLabelTop = 196.0;
// Map window sizes in metres across the circular minimap.
constexpr double kMinimapWindowMetres[4] = {22.0, 32.0, 44.0, 64.0};
constexpr int kMinimapMapCellPixels = 2;
constexpr int kMinimapMapPadCells = 24;

constexpr int kNavAtlasCols = 9;
constexpr int kNavAtlasRows = 3;

struct Image {
  render::Texture texture;
  bool valid() const { return texture.width > 0 && texture.height > 0 && !texture.rgba.empty(); }
};

bool read_image(const std::filesystem::path& directory, const std::string& name, Image& out) {
  std::ifstream size_handle(directory / (name + ".size"));
  int width = 0;
  int height = 0;
  if (!(size_handle >> width >> height) || width <= 0 || height <= 0) {
    return false;
  }
  std::ifstream pixels(directory / (name + ".rgba"), std::ios::binary);
  if (!pixels) {
    return false;
  }
  out.texture.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
  pixels.read(reinterpret_cast<char*>(out.texture.rgba.data()),
              static_cast<std::streamsize>(out.texture.rgba.size()));
  if (pixels.gcount() != static_cast<std::streamsize>(out.texture.rgba.size())) {
    out.texture.rgba.clear();
    return false;
  }
  out.texture.width = width;
  out.texture.height = height;
  out.texture.mipmaps = false;
  return true;
}

std::unique_ptr<FontFace> load_title_face(const content::ResourceManager& manager,
                                          int pixel_height) {
  const auto resolution = manager.resolve("nogard.ttf");
  if (!resolution.missing() && resolution.winner.has_value()) {
    try {
      const auto bytes = manager.read_resolution(resolution);
      if (!bytes.empty()) {
        if (auto face = FontFace::load_bytes(std::span<const std::byte>(bytes.data(), bytes.size()),
                                             pixel_height);
            face != nullptr) {
          return face;
        }
      }
    } catch (const std::exception&) {
    }
  }
  return FontFace::load_default(pixel_height);
}

void append_quad(render::MeshData& mesh, double x0, double y0, double x1, double y1, double u0,
                 double v0, double u1, double v1, int viewport_width, int viewport_height) {
  if (x1 <= x0 || y1 <= y0 || viewport_width <= 0 || viewport_height <= 0) {
    return;
  }
  const auto clip_x = [viewport_width](double pixel) {
    return static_cast<float>(pixel / viewport_width * 2.0 - 1.0);
  };
  const auto clip_y = [viewport_height](double pixel) {
    return static_cast<float>(1.0 - pixel / viewport_height * 2.0);
  };
  const float xs[2] = {clip_x(x0), clip_x(x1)};
  const float ys[2] = {clip_y(y0), clip_y(y1)};
  const float us[2] = {static_cast<float>(u0), static_cast<float>(u1)};
  const float vs[2] = {static_cast<float>(v0), static_cast<float>(v1)};
  const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
  for (int row = 0; row < 2; ++row) {
    for (int column = 0; column < 2; ++column) {
      render::Vertex vertex;
      vertex.px = xs[column];
      vertex.py = ys[row];
      vertex.pz = 0.0F;
      vertex.nz = 1.0F;
      vertex.u = us[column];
      vertex.v = vs[row];
      mesh.vertices.push_back(vertex);
    }
  }
  mesh.indices.insert(mesh.indices.end(),
                      {base + 0, base + 1, base + 2, base + 2, base + 1, base + 3});
}

void append_image(render::MeshData& mesh, double x, double y, double width, double height,
                  double atlas_width, double atlas_height, double cell_x, double cell_y,
                  double cell_width, double cell_height, int viewport_width, int viewport_height) {
  if (atlas_width <= 0.0 || atlas_height <= 0.0) {
    return;
  }
  append_quad(mesh, x, y, x + width, y + height, cell_x / atlas_width, cell_y / atlas_height,
              (cell_x + cell_width) / atlas_width, (cell_y + cell_height) / atlas_height,
              viewport_width, viewport_height);
}

void append_full_image(render::MeshData& mesh, double x, double y, double width, double height,
                       const Image& image, int viewport_width, int viewport_height) {
  if (!image.valid()) {
    return;
  }
  append_quad(mesh, x, y, x + width, y + height, 0.0, 0.0, 1.0, 1.0, viewport_width,
              viewport_height);
}

void append_vertex(render::MeshData& mesh, double pixel_x, double pixel_y, float u, float v,
                   int viewport_width, int viewport_height) {
  render::Vertex vertex;
  vertex.px = static_cast<float>(pixel_x / viewport_width * 2.0 - 1.0);
  vertex.py = static_cast<float>(1.0 - pixel_y / viewport_height * 2.0);
  vertex.pz = 0.0F;
  vertex.nz = 1.0F;
  vertex.u = u;
  vertex.v = v;
  mesh.vertices.push_back(vertex);
}

std::uint64_t hash_mix(std::uint64_t hash, std::uint64_t value) {
  hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6U) + (hash >> 2U);
  return hash;
}

std::uint64_t hash_text(std::uint64_t hash, std::string_view text) {
  for (const char character : text) {
    hash = hash_mix(hash, static_cast<unsigned char>(character));
  }
  return hash_mix(hash, text.size());
}

}  // namespace

int hud_arc_frame(int value, int maximum) {
  if (maximum <= 0 || value <= 0) {
    return 0;
  }
  if (value >= maximum) {
    return 99;
  }
  const double fraction = static_cast<double>(value) / static_cast<double>(maximum);
  return std::clamp(static_cast<int>(std::lround(fraction * 99.0)), 0, 99);
}

double hud_ui_scale(int width, int height) {
  if (width <= 0 || height <= 0) {
    return 1.0;
  }
  return std::min(static_cast<double>(width) / 1920.0, static_cast<double>(height) / 1080.0);
}

double hud_x_left(double stage_x, int width, int height) {
  return stage_x * hud_ui_scale(width, height);
}

double hud_x_center(double stage_x, int width, int height) {
  const double scale = hud_ui_scale(width, height);
  return (static_cast<double>(width) - kStageWidth * scale) / 2.0 + stage_x * scale;
}

double hud_x_right(double stage_x, int width, int height) {
  const double scale = hud_ui_scale(width, height);
  return static_cast<double>(width) - kStageWidth * scale + stage_x * scale;
}

double hud_y_top(double stage_y, int width, int height) {
  return stage_y * hud_ui_scale(width, height);
}

double hud_y_bottom(double stage_y, int width, int height) {
  const double scale = hud_ui_scale(width, height);
  return static_cast<double>(height) - kStageHeight * scale + stage_y * scale;
}

double hud_party_mode_y(int party_count) {
  const int index = std::clamp(party_count, 1, kHudPartyMax) - 1;
  return kPortraitSlotY[index] + 105.0;
}

int hud_portrait_at(int party_count, int width, int height, double x, double y) {
  const int count = std::clamp(party_count, 0, kHudPartyMax);
  const double scale = hud_ui_scale(width, height);
  for (int index = 0; index < count; ++index) {
    const double center_x = hud_x_left(kPortraitX + kPortraitCenterX, width, height);
    const double center_y = hud_y_top(kPortraitSlotY[index] + kPortraitCenterY, width, height);
    const double dx = x - center_x;
    const double dy = y - center_y;
    const double radius = kPortraitHitRadius * scale;
    if (dx * dx + dy * dy <= radius * radius) {
      return index;
    }
  }
  return -1;
}

int hud_nav_button_at(int width, int height, double x, double y) {
  for (int index = 0; index < kHudNavCount; ++index) {
    const double anchor_x = kNavBaseX + kNavButtonX[index];
    const double anchor_y = kNavBaseY + kNavButtonY[index];
    double left = anchor_x + 7.0;
    double right = anchor_x + 43.0;
    double top = anchor_y + 8.0;
    double bottom = anchor_y + 42.0;
    if (index == kHudNavTactics) {
      left = anchor_x + 8.9;
      right = anchor_x + 41.3;
      top = anchor_y + 9.8;
      bottom = anchor_y + 40.4;
    }
    const double x0 = hud_x_center(left, width, height);
    const double x1 = hud_x_center(right, width, height);
    const double y0 = hud_y_top(top, width, height);
    const double y1 = hud_y_top(bottom, width, height);
    if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
      return index;
    }
  }
  return -1;
}

int hud_party_mode_at(int party_count, int width, int height, double x, double y) {
  const int count = std::clamp(party_count, 0, kHudPartyMax);
  if (count <= 0) {
    return -1;
  }
  const double scale = hud_ui_scale(width, height);
  const double mode_y = hud_y_top(hud_party_mode_y(count), width, height);
  const double radius = kPartyModeHitRadius * scale;
  for (int index = 0; index < 2; ++index) {
    const double center_x = hud_x_left(kPartyModeX[index] + kPartyModeCenterOffset, width, height);
    const double center_y = hud_y_top(20.0, width, height) + mode_y;
    const double dx = x - center_x;
    const double dy = y - center_y;
    if (dx * dx + dy * dy <= radius * radius) {
      return index;
    }
  }
  return -1;
}

bool hud_minimap_button_at(int width, int height, double x, double y) {
  const double x0 = hud_x_right(kMinimapButtonX, width, height);
  const double x1 = hud_x_right(kMinimapButtonX + kMinimapButtonW, width, height);
  const double y0 = hud_y_top(kMinimapButtonY, width, height);
  const double y1 = hud_y_top(kMinimapButtonY + kMinimapButtonH, width, height);
  return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

bool hud_minimap_circle_at(int width, int height, double x, double y) {
  const double center_x = hud_x_right(kMinimapCenterX, width, height);
  const double center_y = hud_y_top(kMinimapCenterY, width, height);
  const double radius = kMinimapHitRadius * hud_ui_scale(width, height);
  const double dx = x - center_x;
  const double dy = y - center_y;
  return dx * dx + dy * dy <= radius * radius;
}

HudMinimapMap build_minimap_map(const dao::world::NavGrid& grid, int cell_pixels, int pad_cells) {
  HudMinimapMap map;
  const int columns = grid.columns();
  const int rows = grid.rows();
  if (columns <= 0 || rows <= 0 || grid.cell_size() <= 0.0) {
    return map;
  }
  cell_pixels = std::max(1, cell_pixels);
  pad_cells = std::max(0, pad_cells);
  map.width = (columns + pad_cells * 2) * cell_pixels;
  map.height = (rows + pad_cells * 2) * cell_pixels;
  map.rgba.assign(static_cast<std::size_t>(map.width) * map.height * 4, 255);
  // Wall/background sepia from the retail minimap interior.
  constexpr int kWallR = 54;
  constexpr int kWallG = 39;
  constexpr int kWallB = 26;
  constexpr int kFloorR = 212;
  constexpr int kFloorG = 192;
  constexpr int kFloorB = 143;
  constexpr int kEdgeR = 104;
  constexpr int kEdgeG = 76;
  constexpr int kEdgeB = 44;
  for (std::size_t index = 0; index < static_cast<std::size_t>(map.width) * map.height; ++index) {
    map.rgba[index * 4] = kWallR;
    map.rgba[index * 4 + 1] = kWallG;
    map.rgba[index * 4 + 2] = kWallB;
    map.rgba[index * 4 + 3] = 255;
  }
  const auto walkable = [&grid, columns](int column, int row) {
    if (column < 0 || row < 0 || column >= grid.columns() || row >= grid.rows()) {
      return false;
    }
    const auto flat = static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) +
                      static_cast<std::size_t>(column);
    const auto& flags = grid.flags();
    const auto& regions = grid.regions();
    if (flat >= flags.size()) {
      return false;
    }
    if (flags[flat] != dao::world::kNavWalkableFlag) {
      return false;
    }
    return flat >= regions.size() || regions[flat] >= 0;
  };
  const auto set_pixel = [&map](int x, int y, int red, int green, int blue) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) {
      return;
    }
    const std::size_t offset = (static_cast<std::size_t>(y) * map.width + x) * 4;
    map.rgba[offset] = static_cast<std::uint8_t>(red);
    map.rgba[offset + 1] = static_cast<std::uint8_t>(green);
    map.rgba[offset + 2] = static_cast<std::uint8_t>(blue);
    map.rgba[offset + 3] = 255;
  };
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < columns; ++column) {
      if (!walkable(column, row)) {
        continue;
      }
      // North is up: navigation row 0 starts at the south (base y).
      const int image_y = (rows - 1 - row + pad_cells) * cell_pixels;
      const int image_x = (column + pad_cells) * cell_pixels;
      const int tint = ((column * 7 + row * 13) % 9) - 4;
      for (int py = 0; py < cell_pixels; ++py) {
        for (int px = 0; px < cell_pixels; ++px) {
          set_pixel(image_x + px, image_y + py, kFloorR + tint, kFloorG + tint, kFloorB + tint);
        }
      }
      // Wall outline on edges facing non-walkable space (two pixels wide when
      // the cell is big enough to read as separate from the fill).
      const int edge = std::max(1, cell_pixels / 2);
      const bool edge_left = !walkable(column - 1, row);
      const bool edge_right = !walkable(column + 1, row);
      const bool edge_up = !walkable(column, row + 1);
      const bool edge_down = !walkable(column, row - 1);
      for (int pixel = 0; pixel < cell_pixels; ++pixel) {
        if (edge_left) {
          for (int thickness = 0; thickness < edge; ++thickness) {
            set_pixel(image_x + thickness, image_y + pixel, kEdgeR, kEdgeG, kEdgeB);
          }
        }
        if (edge_right) {
          for (int thickness = 0; thickness < edge; ++thickness) {
            set_pixel(image_x + cell_pixels - 1 - thickness, image_y + pixel, kEdgeR, kEdgeG,
                      kEdgeB);
          }
        }
        if (edge_up) {
          for (int thickness = 0; thickness < edge; ++thickness) {
            set_pixel(image_x + pixel, image_y + thickness, kEdgeR, kEdgeG, kEdgeB);
          }
        }
        if (edge_down) {
          for (int thickness = 0; thickness < edge; ++thickness) {
            set_pixel(image_x + pixel, image_y + cell_pixels - 1 - thickness, kEdgeR, kEdgeG,
                      kEdgeB);
          }
        }
      }
    }
  }
  const double cell = grid.cell_size();
  map.min_x = grid.base_position()[0] - pad_cells * cell;
  map.min_y = grid.base_position()[1] - pad_cells * cell;
  map.max_x = grid.base_position()[0] + (columns + pad_cells) * cell;
  map.max_y = grid.base_position()[1] + (rows + pad_cells) * cell;
  return map;
}

struct MainHudRenderer::Impl {
  std::filesystem::path directory;
  const content::ResourceManager* manager = nullptr;

  Image dark;
  Image bg;
  Image health;
  Image mana;
  Image stamina;
  Image frame;
  Image selected;
  Image party_buttons;
  Image navbar_bar;
  Image nav_icons;
  Image minimap_frame;
  Image minimap_buttons;
  Image minimap_player;
  Image placeholder_portrait;

  std::unique_ptr<FontFace> title_face;
  double font_scale = 0.0;

  render::MeshData mesh_dark;
  render::MeshData mesh_bg;
  render::MeshData mesh_health;
  render::MeshData mesh_mana;
  render::MeshData mesh_stamina;
  render::MeshData mesh_frame;
  render::MeshData mesh_selected;
  std::array<render::MeshData, kHudPartyMax> mesh_portrait;
  render::MeshData mesh_party_buttons;
  render::MeshData mesh_navbar_bar;
  render::MeshData mesh_nav_normal;
  render::MeshData mesh_nav_hover;
  render::MeshData mesh_nav_pressed;
  render::MeshData mesh_minimap_frame;
  render::MeshData mesh_minimap_buttons;
  render::MeshData mesh_minimap_map;
  render::MeshData mesh_minimap_cone;
  render::MeshData mesh_minimap_player;
  render::MeshData mesh_text_shadow;
  render::MeshData mesh_text_title;

  std::uint64_t static_signature = 0;
  bool static_built = false;

  void load_art() {
    read_image(directory, "hud_portrait_dark", dark);
    read_image(directory, "hud_portrait_bg", bg);
    read_image(directory, "hud_portrait_health", health);
    read_image(directory, "hud_portrait_mana", mana);
    read_image(directory, "hud_portrait_stamina", stamina);
    read_image(directory, "hud_portrait_frame", frame);
    read_image(directory, "hud_portrait_selected", selected);
    read_image(directory, "hud_party_buttons", party_buttons);
    read_image(directory, "hud_navbar_bar", navbar_bar);
    read_image(directory, "hud_nav_icons", nav_icons);
    read_image(directory, "hud_minimap_frame", minimap_frame);
    read_image(directory, "hud_minimap_buttons", minimap_buttons);
    read_image(directory, "hud_minimap_player", minimap_player);
    read_image(directory, "hud_portrait_placeholder", placeholder_portrait);
  }

  bool ready() const {
    return dark.valid() && bg.valid() && health.valid() && mana.valid() && stamina.valid() &&
           frame.valid() && selected.valid() && party_buttons.valid() && navbar_bar.valid() &&
           nav_icons.valid() && minimap_frame.valid() && minimap_buttons.valid() &&
           minimap_player.valid();
  }

  void ensure_fonts(double scale, int height) {
    if (title_face != nullptr && std::fabs(scale - font_scale) < 0.001) {
      return;
    }
    font_scale = scale;
    const int pixel_height = std::clamp(static_cast<int>(std::lround(20.0 * scale)), 10, 96);
    title_face = load_title_face(*manager, pixel_height);
    if (title_face != nullptr && !title_face->valid()) {
      title_face.reset();
    }
    static_cast<void>(height);
  }

  std::uint64_t signature(const MainHudState& state, int width, int height) const {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    hash = hash_mix(hash, static_cast<std::uint64_t>(width));
    hash = hash_mix(hash, static_cast<std::uint64_t>(height));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.party_count));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.controlled + 8));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.hover_portrait + 8));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.hover_nav + 8));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.pressed_nav + 8));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.hover_party_mode + 8));
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.pressed_party_mode + 8));
    hash = hash_mix(hash, state.select_all ? 1U : 0U);
    hash = hash_mix(hash, state.hold_position ? 1U : 0U);
    hash = hash_mix(hash, static_cast<std::uint64_t>(state.hover_minimap_button + 8));
    hash = hash_mix(hash, state.minimap_button_pressed ? 1U : 0U);
    hash = hash_text(hash, state.area_label);
    hash = hash_text(hash, state.notice);
    for (const auto& label : state.nav_labels) {
      hash = hash_text(hash, label);
    }
    for (int index = 0; index < kHudPartyMax; ++index) {
      const auto& member = state.party[static_cast<std::size_t>(index)];
      hash = hash_mix(hash, static_cast<std::uint64_t>(member.health));
      hash = hash_mix(hash, static_cast<std::uint64_t>(member.max_health));
      hash = hash_mix(hash, static_cast<std::uint64_t>(member.resource));
      hash = hash_mix(hash, static_cast<std::uint64_t>(member.max_resource));
      hash = hash_mix(hash, member.uses_mana ? 1U : 0U);
      hash = hash_mix(hash, member.alive ? 1U : 0U);
      hash = hash_mix(hash, member.portrait_ready ? 1U : 0U);
      hash = hash_mix(hash, static_cast<std::uint64_t>(member.portrait.revision));
      hash = hash_text(hash, member.portrait_key);
      hash = hash_text(hash, member.name);
    }
    return hash;
  }

  void rebuild_static(const MainHudState& state, int width, int height) {
    render::MeshData* const meshes[] = {
        &mesh_dark,          &mesh_bg,
        &mesh_health,        &mesh_mana,
        &mesh_stamina,       &mesh_frame,
        &mesh_selected,      &mesh_portrait[0],
        &mesh_portrait[1],   &mesh_portrait[2],
        &mesh_portrait[3],   &mesh_party_buttons,
        &mesh_navbar_bar,    &mesh_nav_normal,
        &mesh_nav_hover,     &mesh_nav_pressed,
        &mesh_minimap_frame, &mesh_minimap_buttons,
        &mesh_text_shadow,   &mesh_text_title,
    };
    for (auto* mesh : meshes) {
      mesh->vertices.clear();
      mesh->indices.clear();
    }
    const double scale = hud_ui_scale(width, height);

    // ---- Party portraits -------------------------------------------------
    for (int index = 0; index < state.party_count && index < kHudPartyMax; ++index) {
      const auto& member = state.party[static_cast<std::size_t>(index)];
      const double x = hud_x_left(kPortraitX, width, height);
      const double y = hud_y_top(kPortraitSlotY[index], width, height);
      const double w = 114.0 * scale;
      const double h = 113.0 * scale;
      append_full_image(mesh_dark, x, y, w, h, dark, width, height);
      append_full_image(mesh_bg, x + 20.0 * scale, y + 20.0 * scale, 74.0 * scale, 74.0 * scale, bg,
                        width, height);
      if (member.portrait_ready && member.portrait.width > 0 && member.portrait.height > 0) {
        auto& portrait_mesh = mesh_portrait[static_cast<std::size_t>(index)];
        append_quad(portrait_mesh, x + 23.0 * scale, y + 21.0 * scale,
                    x + 23.0 * scale + 72.0 * scale, y + 21.0 * scale + 72.0 * scale, 0.0, 0.0, 1.0,
                    1.0, width, height);
      }
      const int health_frame = hud_arc_frame(member.health, member.max_health);
      append_sheet_cell(mesh_health, x, y, w, h, 114.0, 113.0, 10, health_frame, width, height);
      const int resource_frame = hud_arc_frame(member.resource, member.max_resource);
      render::MeshData& resource_mesh = member.uses_mana ? mesh_mana : mesh_stamina;
      append_sheet_cell(resource_mesh, x, y, w, h, 114.0, 113.0, 10, resource_frame, width, height);
      append_full_image(mesh_frame, x, y, w, h, frame, width, height);
      if (index == state.controlled) {
        append_full_image(mesh_selected, x, y, w, h, selected, width, height);
      }
    }

    // ---- Select-all / hold-position buttons ------------------------------
    if (state.party_count > 0) {
      const double mode_stage_y = hud_party_mode_y(state.party_count);
      for (int mode = 0; mode < 2; ++mode) {
        int column = 0;
        const bool active = mode == 0 ? state.select_all : state.hold_position;
        if (state.pressed_party_mode == mode) {
          column = 2;
        } else if (active) {
          column = 2;
        } else if (state.hover_party_mode == mode) {
          column = 1;
        }
        const double x = hud_x_left(kPartyModeX[mode], width, height);
        const double y = hud_y_top(mode_stage_y, width, height);
        append_image(mesh_party_buttons, x, y, 38.0 * scale, 38.0 * scale, 114.0, 76.0,
                     column * 38.0, mode * 38.0, 38.0, 38.0, width, height);
      }
    }

    // ---- Top menu bar -----------------------------------------------------
    append_full_image(mesh_navbar_bar, hud_x_center(kNavBarX, width, height),
                      hud_y_top(kNavBarY, width, height), 449.0 * scale, 49.0 * scale, navbar_bar,
                      width, height);
    for (int index = 0; index < kHudNavCount; ++index) {
      const double anchor_x = kNavBaseX + kNavButtonX[index];
      const double anchor_y = kNavBaseY + kNavButtonY[index];
      const double x = hud_x_center(anchor_x - kNavCellAnchor, width, height);
      const double y = hud_y_top(anchor_y - kNavCellAnchor, width, height);
      const double cell = kNavCellSize * scale;
      append_image(mesh_nav_normal, x, y, cell, cell, kNavIconAtlasWidth, kNavIconAtlasHeight,
                   index * kNavCellSize, 0.0, kNavCellSize, kNavCellSize, width, height);
      if (state.hover_nav == index && state.pressed_nav != index) {
        append_image(mesh_nav_hover, x, y, cell, cell, kNavIconAtlasWidth, kNavIconAtlasHeight,
                     index * kNavCellSize, kNavCellSize, kNavCellSize, kNavCellSize, width, height);
      }
      if (state.pressed_nav == index) {
        append_image(mesh_nav_pressed, x, y, cell, cell, kNavIconAtlasWidth, kNavIconAtlasHeight,
                     index * kNavCellSize, 2.0 * kNavCellSize, kNavCellSize, kNavCellSize, width,
                     height);
      }
    }

    // ---- Minimap frame, button and label ----------------------------------
    append_full_image(mesh_minimap_frame, hud_x_right(kMinimapCropX, width, height),
                      hud_y_top(0.0, width, height), kMinimapFrameWidth * scale,
                      kMinimapFrameHeight * scale, minimap_frame, width, height);
    {
      int column = 0;
      if (state.minimap_button_pressed) {
        column = 2;
      } else if (state.hover_minimap_button >= 0) {
        column = 1;
      }
      append_image(mesh_minimap_buttons, hud_x_right(kMinimapButtonX, width, height),
                   hud_y_top(kMinimapButtonY, width, height), kMinimapButtonW * scale,
                   kMinimapButtonH * scale, 84.0, 27.0, column * 28.0, 0.0, 28.0, 27.0, width,
                   height);
    }

    if (title_face != nullptr && title_face->valid()) {
      const auto add_label = [&](const std::string& text, double center_x_px, double top_px,
                                 bool gold) {
        if (text.empty()) {
          return;
        }
        const int text_width = title_face->text_width(text);
        const int x = static_cast<int>(std::lround(center_x_px - text_width * 0.5));
        const int baseline = static_cast<int>(std::lround(top_px)) + title_face->ascent();
        static constexpr int kShadowOffsets[3][2] = {{0, 1}, {1, 1}, {1, 0}};
        const int offset = std::max(1, static_cast<int>(std::lround(scale)));
        for (const auto& shadow : kShadowOffsets) {
          append_face_text(mesh_text_shadow, *title_face, text, x + shadow[0] * offset,
                           baseline + shadow[1] * offset, width, height);
        }
        auto& target = gold ? mesh_text_title : mesh_text_shadow;
        append_face_text(target, *title_face, text, x, baseline, width, height);
      };
      add_label(state.area_label, hud_x_right(kMinimapLabelX, width, height),
                hud_y_top(kMinimapLabelTop, width, height), true);

      if (!state.notice.empty()) {
        add_label(state.notice, hud_x_center(512.0, width, height),
                  hud_y_top(72.0, width, height), true);
      }

      if (state.hover_nav >= 0 && state.hover_nav < kHudNavCount &&
          !state.nav_labels[static_cast<std::size_t>(state.hover_nav)].empty()) {
        const int index = state.hover_nav;
        const double center_x = hud_x_center(kNavBaseX + kNavButtonX[index] + 25.0, width, height);
        add_label(state.nav_labels[static_cast<std::size_t>(index)], center_x,
                  hud_y_top(46.0, width, height), true);
      }
      if (state.hover_portrait >= 0 && state.hover_portrait < state.party_count &&
          state.hover_portrait < kHudPartyMax &&
          !state.party[static_cast<std::size_t>(state.hover_portrait)].name.empty()) {
        const double left_px = hud_x_left(126.0, width, height);
        const double top_px = hud_y_top(kPortraitSlotY[state.hover_portrait] + 39.0, width, height);
        const std::string& text = state.party[static_cast<std::size_t>(state.hover_portrait)].name;
        const int text_width = title_face->text_width(text);
        add_label(text, left_px + text_width * 0.5, top_px, true);
      }
    }
  }

  void append_sheet_cell(render::MeshData& mesh, double x, double y, double width, double height,
                         double cell_width, double cell_height, int columns, int frame_index,
                         int viewport_width, int viewport_height) const {
    const Image* sheet = nullptr;
    if (&mesh == &mesh_health) {
      sheet = &health;
    } else if (&mesh == &mesh_mana) {
      sheet = &mana;
    } else {
      sheet = &stamina;
    }
    if (sheet == nullptr || !sheet->valid()) {
      return;
    }
    const int column = frame_index % columns;
    const int row = frame_index / columns;
    append_image(mesh, x, y, width, height, sheet->texture.width, sheet->texture.height,
                 column * cell_width, row * cell_height, cell_width, cell_height, viewport_width,
                 viewport_height);
  }

  void rebuild_dynamic_minimap(const MainHudState& state, int width, int height) {
    mesh_minimap_map.vertices.clear();
    mesh_minimap_map.indices.clear();
    mesh_minimap_cone.vertices.clear();
    mesh_minimap_cone.indices.clear();
    mesh_minimap_player.vertices.clear();
    mesh_minimap_player.indices.clear();
    if (state.minimap_map.width <= 0 || state.minimap_map.height <= 0 ||
        state.minimap_map.rgba.empty()) {
      return;
    }
    const double scale = hud_ui_scale(width, height);
    const double center_x = hud_x_right(kMinimapCenterX, width, height);
    const double center_y = hud_y_top(kMinimapCenterY, width, height);
    const double radius = kMinimapRadius * scale;
    const double zoom = kMinimapWindowMetres[std::clamp(state.zoom_index, 0, 3)];
    const double metres_per_pixel = zoom / (2.0 * radius);
    const double range_x = std::max(1e-6, state.map_max_x - state.map_min_x);
    const double range_y = std::max(1e-6, state.map_max_y - state.map_min_y);
    const auto world_uv = [&](double world_x, double world_y, float& u, float& v) {
      u = static_cast<float>(std::clamp((world_x - state.map_min_x) / range_x, 0.0, 1.0));
      v = static_cast<float>(std::clamp((state.map_max_y - world_y) / range_y, 0.0, 1.0));
    };

    // Circular triangle fan around the player, sampling the fixed map texture.
    constexpr int kSegments = 48;
    float u = 0.0F;
    float v = 0.0F;
    world_uv(state.player_x, state.player_y, u, v);
    append_vertex(mesh_minimap_map, center_x, center_y, u, v, width, height);
    for (int index = 0; index <= kSegments; ++index) {
      const double angle = static_cast<double>(index) / kSegments * 6.28318530717958647692;
      const double offset_x = radius * std::cos(angle);
      const double offset_y = radius * std::sin(angle);
      const double world_x = state.player_x + offset_x * metres_per_pixel;
      const double world_y = state.player_y - offset_y * metres_per_pixel;
      world_uv(world_x, world_y, u, v);
      append_vertex(mesh_minimap_map, center_x + offset_x, center_y + offset_y, u, v, width,
                    height);
    }
    for (int index = 0; index < kSegments; ++index) {
      mesh_minimap_map.indices.push_back(0);
      mesh_minimap_map.indices.push_back(static_cast<std::uint32_t>(index + 1));
      mesh_minimap_map.indices.push_back(static_cast<std::uint32_t>(index + 2));
    }

    // Player facing: actor local +Y rotated by yaw -> world (-sin yaw, cos yaw);
    // screen y is -world y.
    const double facing_x = -std::sin(state.player_yaw);
    const double facing_y = std::cos(state.player_yaw);
    const double facing_screen = std::atan2(-facing_y, facing_x);
    const double cone_radius = radius * 0.72;
    constexpr double kConeHalfAngle = 0.62;
    constexpr int kConeSteps = 8;
    append_vertex(mesh_minimap_cone, center_x, center_y, 0.5F, 0.5F, width, height);
    for (int index = 0; index <= kConeSteps; ++index) {
      const double angle =
          facing_screen - kConeHalfAngle + (2.0 * kConeHalfAngle) * index / kConeSteps;
      append_vertex(mesh_minimap_cone, center_x + cone_radius * std::cos(angle),
                    center_y + cone_radius * std::sin(angle), 0.5F, 0.5F, width, height);
    }
    for (int index = 0; index < kConeSteps; ++index) {
      mesh_minimap_cone.indices.push_back(0);
      mesh_minimap_cone.indices.push_back(static_cast<std::uint32_t>(index + 1));
      mesh_minimap_cone.indices.push_back(static_cast<std::uint32_t>(index + 2));
    }

    append_full_image(mesh_minimap_player, center_x - 8.0 * scale, center_y - 8.0 * scale,
                      16.0 * scale, 16.0 * scale, minimap_player, width, height);
  }

  void mark_all(render::Backend& backend) {
    render::MeshData* const meshes[] = {
        &mesh_dark,           &mesh_bg,
        &mesh_health,         &mesh_mana,
        &mesh_stamina,        &mesh_frame,
        &mesh_selected,       &mesh_portrait[0],
        &mesh_portrait[1],    &mesh_portrait[2],
        &mesh_portrait[3],    &mesh_party_buttons,
        &mesh_navbar_bar,     &mesh_nav_normal,
        &mesh_nav_hover,      &mesh_nav_pressed,
        &mesh_minimap_frame,  &mesh_minimap_buttons,
        &mesh_minimap_map,    &mesh_minimap_cone,
        &mesh_minimap_player, &mesh_text_shadow,
        &mesh_text_title,
    };
    for (auto* mesh : meshes) {
      backend.mark_dynamic(*mesh);
    }
  }
};

MainHudRenderer::MainHudRenderer(const std::filesystem::path& art_directory,
                                 const content::ResourceManager& manager)
    : impl_(std::make_unique<Impl>()) {
  impl_->directory = art_directory;
  impl_->manager = &manager;
  impl_->load_art();
}

MainHudRenderer::~MainHudRenderer() = default;
MainHudRenderer::MainHudRenderer(MainHudRenderer&&) noexcept = default;
MainHudRenderer& MainHudRenderer::operator=(MainHudRenderer&&) noexcept = default;

bool MainHudRenderer::ready() const { return impl_ != nullptr && impl_->ready(); }

const dao::render::Texture* MainHudRenderer::placeholder_portrait() const {
  if (impl_ == nullptr || !impl_->placeholder_portrait.valid()) {
    return nullptr;
  }
  return &impl_->placeholder_portrait.texture;
}

void MainHudRenderer::draw(render::Backend& backend, const MainHudState& state, int width,
                           int height, double ui_time_seconds) {
  if (impl_ == nullptr || !impl_->ready() || width <= 0 || height <= 0) {
    return;
  }
  Impl& impl = *impl_;
  const double scale = hud_ui_scale(width, height);
  impl.ensure_fonts(scale, height);

  const std::uint64_t signature = impl.signature(state, width, height);
  if (!impl.static_built || signature != impl.static_signature) {
    impl.rebuild_static(state, width, height);
    impl.static_signature = signature;
    impl.static_built = true;
  }
  impl.rebuild_dynamic_minimap(state, width, height);
  impl.mark_all(backend);

  const auto draw_mesh = [&](render::MeshData& mesh, const render::Texture* texture, float red,
                             float green, float blue, float alpha) {
    if (mesh.vertices.empty() || mesh.indices.size() < 3) {
      return;
    }
    render::DrawItem item;
    item.mesh = &mesh;
    item.texture = texture;
    item.blend = render::Blend::Alpha;
    item.depth_test = false;
    item.lit = false;
    item.tint[0] = red;
    item.tint[1] = green;
    item.tint[2] = blue;
    item.tint[3] = alpha;
    backend.draw(item);
  };

  // Minimap map + player marker under the frame.
  draw_mesh(impl.mesh_minimap_map, &state.minimap_map, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_minimap_cone, &solid_texture(), 0.96F, 0.93F, 0.82F, 0.24F);
  draw_mesh(impl.mesh_minimap_player, &impl.minimap_player.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_minimap_frame, &impl.minimap_frame.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_minimap_buttons, &impl.minimap_buttons.texture, 1.0F, 1.0F, 1.0F, 1.0F);

  // Party portraits.
  draw_mesh(impl.mesh_dark, &impl.dark.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_bg, &impl.bg.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  for (int index = 0; index < state.party_count && index < kHudPartyMax; ++index) {
    const auto& member = state.party[static_cast<std::size_t>(index)];
    if (member.portrait.width > 0 && member.portrait.height > 0) {
      draw_mesh(impl.mesh_portrait[static_cast<std::size_t>(index)], &member.portrait, 1.0F, 1.0F,
                1.0F, 1.0F);
    }
  }
  draw_mesh(impl.mesh_health, &impl.health.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_mana, &impl.mana.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_stamina, &impl.stamina.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_frame, &impl.frame.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_selected, &impl.selected.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_party_buttons, &impl.party_buttons.texture, 1.0F, 1.0F, 1.0F, 1.0F);

  // Top menu bar.
  draw_mesh(impl.mesh_navbar_bar, &impl.navbar_bar.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  draw_mesh(impl.mesh_nav_normal, &impl.nav_icons.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  if (state.hover_nav >= 0 && state.hover_nav < kHudNavCount &&
      state.pressed_nav != state.hover_nav) {
    const double start = state.nav_hover_start[static_cast<std::size_t>(state.hover_nav)];
    const double alpha = std::clamp((ui_time_seconds - start) / 0.12, 0.0, 1.0);
    if (alpha > 0.001) {
      draw_mesh(impl.mesh_nav_hover, &impl.nav_icons.texture, 1.0F, 1.0F, 1.0F,
                static_cast<float>(alpha));
    }
  }
  if (!impl.mesh_nav_pressed.vertices.empty()) {
    draw_mesh(impl.mesh_nav_pressed, &impl.nav_icons.texture, 1.0F, 1.0F, 1.0F, 1.0F);
  }

  if (impl.title_face != nullptr && impl.title_face->valid()) {
    const render::Texture& atlas = impl.title_face->atlas();
    draw_mesh(impl.mesh_text_shadow, &atlas, 0.0F, 0.0F, 0.0F, 1.0F);
    draw_mesh(impl.mesh_text_title, &atlas, 206.0F / 255.0F, 184.0F / 255.0F, 116.0F / 255.0F,
              1.0F);
  }
}

}  // namespace dao::ui
