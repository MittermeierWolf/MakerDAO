// hud viewer module implementation.
#include "viewer/hud.hpp"
#include "dao/platform/platform.hpp"
#include "viewer/common.hpp"

namespace dao::viewer {
/// Adds a textured rectangle in clip space (pixels measured from the top-left).
/// Used by the cutscene movie overlay: frame pixels map 1:1 onto the rect.
void append_textured_rect(dao::render::MeshData& mesh, int x, int y, int width, int height,
                          int viewport_width, int viewport_height) {
  if (width <= 0 || height <= 0 || viewport_width <= 0 || viewport_height <= 0) {
    return;
  }
  const auto to_clip_x = [viewport_width](float pixel) {
    return pixel / static_cast<float>(viewport_width) * 2.0F - 1.0F;
  };
  const auto to_clip_y = [viewport_height](float pixel) {
    return 1.0F - pixel / static_cast<float>(viewport_height) * 2.0F;
  };
  const float xs[2] = {to_clip_x(static_cast<float>(x)),
                       to_clip_x(static_cast<float>(x + width))};
  const float ys[2] = {to_clip_y(static_cast<float>(y)),
                       to_clip_y(static_cast<float>(y + height))};
  const float us[2] = {0.0F, 1.0F};
  const float vs[2] = {0.0F, 1.0F};
  const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
  for (int row = 0; row < 2; ++row) {
    for (int column = 0; column < 2; ++column) {
      dao::render::Vertex vertex;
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

/// Draws the in-area HUD as blended, screen-space quads through the backend.
///
/// It used to blend text into the returned surface on the CPU, which is why the HUD
/// simply did not exist on the presenting path (no pixels come back from the swapchain).
void draw_hud_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width, int height,
                      std::string_view area, std::string_view mode, const double* eye,
                      const double* player, double travelled, double blocked, int frame,
                      std::string_view target, int pixel_scale,
                      const dao::ui::FontFace* face) {
  meshes.gold.vertices.clear();
  meshes.gold.indices.clear();
  meshes.white.vertices.clear();
  meshes.white.indices.clear();

  if (face != nullptr && face->valid()) {
    // Real typeface: one size, measured in pixels instead of glyph cells.
    const int margin = 8 * pixel_scale;
    const int step = face->line_height() + 4 * pixel_scale;
    const int ascent = face->ascent();
    int baseline = margin + ascent;
    char text[256];
    std::snprintf(text, sizeof(text), "AREA %.*s", static_cast<int>(area.size()), area.data());
    dao::ui::append_face_text(meshes.gold, *face, text, margin, baseline, width, height);
    baseline += step + step / 2;
    std::snprintf(text, sizeof(text), "MODE %.*s  FRAME %d", static_cast<int>(mode.size()),
                  mode.data(), frame);
    dao::ui::append_face_text(meshes.white, *face, text, margin, baseline, width, height);
    baseline += step;
    if (eye != nullptr) {
      std::snprintf(text, sizeof(text), "EYE %.1f %.1f %.1f", eye[0], eye[1], eye[2]);
      dao::ui::append_face_text(meshes.white, *face, text, margin, baseline, width, height);
      baseline += step;
    }
    if (player != nullptr) {
      std::snprintf(text, sizeof(text), "PLAYER %.1f %.1f  TRAVEL %.1f M  BLOCKED %.0f",
                    player[0], player[1], travelled, blocked);
      dao::ui::append_face_text(meshes.white, *face, text, margin, baseline, width, height);
      baseline += step;
    }
    if (!target.empty()) {
      dao::ui::append_face_text(meshes.gold, *face, target, margin, baseline, width, height);
    }
    dao::ui::append_face_text(meshes.white, *face,
                              "WASD MOVE  E USE  F FLY-WALK  KP/ WALK-JOG  RMB TALK  WHEEL ZOOM",
                              margin, height - margin - (face->line_height() - ascent), width,
                              height);

    meshes.register_with(backend);
    const auto draw_text = [&](dao::render::MeshData& mesh, float red, float green, float blue) {
      if (mesh.vertices.empty()) {
        return;
      }
      dao::render::DrawItem item;
      item.mesh = &mesh;
      item.texture = &face->atlas();
      item.blend = dao::render::Blend::Alpha;
      item.depth_test = false;
      item.tint[0] = red;
      item.tint[1] = green;
      item.tint[2] = blue;
      item.tint[3] = 1.0F;
      backend.draw(item);
    };
    draw_text(meshes.white, 0.92F, 0.92F, 0.92F);
    draw_text(meshes.gold, 0.84F, 0.75F, 0.47F);
    return;
  }

  const int unit = dao::ui::hud_scale(height, pixel_scale);
  const int line = (dao::ui::kGlyphHeight + 4) * unit;
  const int margin = 8 * unit;
  int y = margin;

  char buffer[256];
  std::snprintf(buffer, sizeof(buffer), "AREA %.*s", static_cast<int>(area.size()), area.data());
  dao::ui::append_text(meshes.gold, buffer, margin, y, 2 * unit, width, height);
  y += line * 2;

  std::snprintf(buffer, sizeof(buffer), "MODE %.*s  FRAME %d", static_cast<int>(mode.size()),
                mode.data(), frame);
  dao::ui::append_text(meshes.white, buffer, margin, y, unit, width, height);
  y += line;

  if (eye != nullptr) {
    std::snprintf(buffer, sizeof(buffer), "EYE %.1f %.1f %.1f", eye[0], eye[1], eye[2]);
    dao::ui::append_text(meshes.white, buffer, margin, y, unit, width, height);
    y += line;
  }
  if (player != nullptr) {
    std::snprintf(buffer, sizeof(buffer), "PLAYER %.1f %.1f  TRAVEL %.1f M  BLOCKED %.0f",
                  player[0], player[1], travelled, blocked);
    dao::ui::append_text(meshes.white, buffer, margin, y, unit, width, height);
    y += line;
  }
  if (!target.empty()) {
    dao::ui::append_text(meshes.gold, target, margin, y, unit, width, height);
  }
  dao::ui::append_text(meshes.white, "WASD MOVE  E USE  F FLY-WALK  KP/ WALK-JOG  RMB TALK  WHEEL ZOOM",
                       margin, height / pixel_scale - margin - dao::ui::kGlyphHeight * unit,
                       unit, width, height);

  meshes.register_with(backend);
  if (std::getenv("DAO_HUD_DEBUG") != nullptr) {
    std::fprintf(stderr, "hud: viewport %dx%d scale %d gold %zu verts white %zu verts\n", width,
                 height, pixel_scale, meshes.gold.vertices.size(), meshes.white.vertices.size());
    if (!meshes.gold.vertices.empty()) {
      std::fprintf(stderr, "hud: first gold vertex px %.4f py %.4f u %.4f v %.4f\n",
                   meshes.gold.vertices[0].px, meshes.gold.vertices[0].py,
                   meshes.gold.vertices[0].u, meshes.gold.vertices[0].v);
    }
  }
  const dao::render::Texture& atlas = dao::ui::glyph_atlas();
  const auto draw = [&](dao::render::MeshData& mesh, float red, float green, float blue) {
    if (mesh.vertices.empty()) {
      return;
    }
    dao::render::DrawItem item;
    item.mesh = &mesh;
    item.texture = &atlas;
    item.transform = dao::render::Mat4{};
    item.normals = dao::render::Mat4{};
    item.lit = false;
    item.blend = dao::render::Blend::Alpha;
    item.depth_test = false;
    item.tint[0] = red;
    item.tint[1] = green;
    item.tint[2] = blue;
    item.tint[3] = 1.0F;
    backend.draw(item);
  };
  draw(meshes.white, 0.92F, 0.92F, 0.92F);
  draw(meshes.gold, 0.84F, 0.75F, 0.47F);
}

/// Loads the UI typeface the interface itself ships: ``nogard.ttf`` is $TitleFont
/// (Nogard) and ``nogard_text.ttf`` is $BodyFont (Dragon Text, the conversation,
/// cutscene subtitle and floaty face). ``--font`` is the debug override.
[[nodiscard]] std::unique_ptr<dao::ui::FontFace> load_ui_face(
    const ResourceManager& manager, const std::string& override_path,
    const char* resource_name, int pixel_height) {
  if (pixel_height <= 0) {
    return nullptr;
  }
  if (!override_path.empty()) {
    return dao::ui::FontFace::load(override_path, pixel_height);
  }
  const auto resolution = manager.resolve(resource_name);
  if (!resolution.missing() && resolution.winner.has_value()) {
    try {
      const auto bytes = manager.read_resolution(resolution);
      if (!bytes.empty()) {
        if (auto face = dao::ui::FontFace::load_bytes(
                std::span<const std::byte>(bytes.data(), bytes.size()), pixel_height);
            face != nullptr) {
          return face;
        }
      }
    } catch (const std::exception&) {
    }
  }
  return dao::ui::FontFace::load_default(pixel_height);
}

[[nodiscard]] std::vector<FaceTextLine> layout_face_lines(const dao::ui::FontFace& face,
                                                          std::string_view text,
                                                          int max_pixels) {
  std::string normalized;
  normalized.reserve(text.size());
  for (const char character : text) {
    if (character != '\r') {
      normalized.push_back(character);
    }
  }
  std::vector<FaceTextLine> lines;
  const auto add_line = [&](std::string line) {
    const int width = face.text_width(line);
    lines.push_back({std::move(line), width});
  };
  std::size_t index = 0;
  while (index <= normalized.size()) {
    const std::size_t newline = normalized.find('\n', index);
    const std::size_t end = newline == std::string::npos ? normalized.size() : newline;
    const std::string chunk = normalized.substr(index, end - index);
    std::string current;
    std::size_t cursor = 0;
    while (cursor < chunk.size()) {
      while (cursor < chunk.size() && chunk[cursor] == ' ') {
        ++cursor;
      }
      if (cursor >= chunk.size()) {
        break;
      }
      const std::size_t word_end = chunk.find(' ', cursor);
      const std::string word =
          chunk.substr(cursor, word_end == std::string::npos ? std::string::npos
                                                             : word_end - cursor);
      const std::string candidate = current.empty() ? word : current + " " + word;
      if (!current.empty() && max_pixels > 0 && face.text_width(candidate) > max_pixels) {
        add_line(current);
        current = word;
      } else {
        current = candidate;
      }
      if (word_end == std::string::npos) {
        break;
      }
      cursor = word_end + 1;
    }
    if (!current.empty() || lines.empty() || end < normalized.size()) {
      add_line(current);
    }
    if (newline == std::string::npos) {
      break;
    }
    index = newline + 1;
  }
  return lines;
}

/// Six-draw overlay pipeline: translucent panel/backing, black outline copies, then
/// the coloured ink. Every mesh is kept alive on ``meshes`` until the backend resolves.
void draw_overlay_layers(dao::render::Backend& backend, HudMeshes& meshes,
                         const dao::ui::FontFace* face, float red, float green, float blue,
                         bool draw_panel, bool draw_backdrop) {
  meshes.register_with(backend);
  const auto draw_piece = [&](dao::render::MeshData& mesh,
                              const dao::render::Texture* texture, float tr, float tg,
                              float tb, float alpha) {
    if (mesh.vertices.empty()) {
      return;
    }
    dao::render::DrawItem item;
    item.mesh = &mesh;
    item.texture = texture;
    item.blend = dao::render::Blend::Alpha;
    item.depth_test = false;
    item.tint[0] = tr;
    item.tint[1] = tg;
    item.tint[2] = tb;
    item.tint[3] = alpha;
    backend.draw(item);
  };
  const bool use_face = face != nullptr && face->valid();
  const dao::render::Texture& text_atlas = use_face ? face->atlas() : dao::ui::glyph_atlas();
  if (draw_panel) {
    draw_piece(meshes.panel, &dao::ui::solid_texture(), 0.0F, 0.0F, 0.0F, 0.5F);
  }
  if (draw_backdrop) {
    draw_piece(meshes.backdrop, &dao::ui::solid_texture(), 0.0F, 0.0F, 0.0F, 0.5F);
  }
  draw_piece(meshes.shadow, &text_atlas, 0.0F, 0.0F, 0.0F, 1.0F);
  draw_piece(meshes.gold, &text_atlas, red, green, blue, 1.0F);
}

/// Conversation UI, reproduced from ``conversation.gfx`` / ``Conversation.as``:
/// the spoken line sits at the top centre in Dragon Text 16 px gold ``#ceb874``
/// with an 8-direction black outline over a 50 % black TextBacking strip, and
/// the numbered replies sit bottom-left in the same face/colour over the 50 %
/// black ResponseBackground band. There is no speaker header in the original
/// conversation movie (the name is only a walk-mode hover floaty).
void draw_dialogue_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                           int height, const Dialogue& dialogue, int pixel_scale,
                           const dao::ui::FontFace* face, bool show_choices,
                           bool show_line) {
  if (!dialogue.active()) {
    return;
  }
  const auto* session = dialogue.session.get();
  meshes.gold.vertices.clear();
  meshes.gold.indices.clear();
  meshes.white.vertices.clear();
  meshes.white.indices.clear();
  meshes.panel.vertices.clear();
  meshes.panel.indices.clear();
  meshes.backdrop.vertices.clear();
  meshes.backdrop.indices.clear();
  meshes.shadow.vertices.clear();
  meshes.shadow.indices.clear();

  const bool use_face = face != nullptr && face->valid();
  const double scale = static_cast<double>(height) /
                       static_cast<double>(pixel_scale > 0 ? pixel_scale : 1) / 768.0;
  const int glyph_scale = use_face ? pixel_scale : dao::ui::hud_scale(height, pixel_scale);
  const int outline =
      std::max(1, static_cast<int>(std::lround(std::max(1.0, scale * 1.0))));
  const auto append_face_line = [&](dao::render::MeshData& mesh, std::string_view text, int x,
                                    int baseline) {
    if (use_face) {
      dao::ui::append_face_text(mesh, *face, text, x, baseline, width, height);
    } else {
      dao::ui::append_text(mesh, text, x, baseline - dao::ui::kGlyphHeight * glyph_scale,
                           glyph_scale, width, height);
    }
  };
  const auto append_outlined_line = [&](std::string_view text, int x, int baseline,
                                        bool centered) {
    if (text.empty()) {
      return;
    }
    int draw_x = x;
    if (centered && use_face) {
      draw_x = (width - face->text_width(text)) / 2;
    }
    static constexpr int kOutlineOffsets[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0},
                                                 {1, 0},   {-1, 1}, {0, 1},  {1, 1}};
    for (const auto& offset : kOutlineOffsets) {
      append_face_line(meshes.shadow, text, draw_x + offset[0] * outline,
                       baseline + offset[1] * outline);
    }
    append_face_line(meshes.gold, text, draw_x, baseline);
  };

  bool has_panel = false;
  if (show_line && use_face) {
    const int margin = std::max(4, static_cast<int>(std::lround(27.0 * scale)));
    const auto lines = layout_face_lines(*face, session->text(), width - margin * 2);
    if (!lines.empty() && !(lines.size() == 1 && lines[0].text.empty())) {
      const int step = face->line_height() + std::max(1, static_cast<int>(std::lround(2.0 * scale)));
      const int top = std::max(2, static_cast<int>(std::lround(5.0 * scale)));
      int baseline = top + face->ascent();
      for (const auto& line : lines) {
        append_outlined_line(line.text, 0, baseline, true);
        baseline += step;
      }
      // Conversation.as: TextBacking._height = Text_mc._height + 10 + 40.
      const int strip_height =
          std::min(height, static_cast<int>(std::lround(lines.size() * step + 50.0 * scale)));
      dao::ui::append_solid_rect(meshes.panel, 0, 0, width, strip_height, width, height);
      has_panel = true;
    }
  } else if (show_line && !use_face && !session->text().empty()) {
    const int unit = glyph_scale;
    const int margin = 8 * unit;
    const int max_chars = std::max(1, (width - margin * 2) / (dao::ui::kGlyphAdvance * unit));
    const int lines =
        dao::ui::append_text_wrapped(meshes.gold, session->text(), margin, margin, unit, max_chars,
                                     width, height);
    const int strip_height =
        std::min(height, margin + lines * (dao::ui::kGlyphHeight + 2) * unit + 6 * unit);
    dao::ui::append_solid_rect(meshes.panel, 0, 0, width, strip_height, width, height);
    has_panel = true;
  }

  const auto choice_texts = session->choice_texts();
  const std::size_t shown = std::min<std::size_t>(choice_texts.size(), 6);
  const bool has_choices = show_choices && shown > 1;
  if (has_choices && use_face) {
    const int band_height =
        std::min(height, static_cast<int>(std::lround(175.0 * scale)));
    dao::ui::append_solid_rect(meshes.backdrop, 0, height - band_height, width, band_height,
                               width, height);
    const int left_x = static_cast<int>(std::lround(width * (73.0 / 1024.0)));
    const int step =
        std::max(face->line_height(), static_cast<int>(std::lround(21.0 * scale)));
    const int bottom_margin = std::max(2, static_cast<int>(std::lround(14.0 * scale)));
    int baseline = height - bottom_margin - static_cast<int>(shown - 1) * step;
    char buffer[512];
    for (std::size_t index = 0; index < shown; ++index) {
      std::snprintf(buffer, sizeof(buffer), "%zu. %s", index + 1, choice_texts[index].c_str());
      append_outlined_line(buffer, left_x, baseline, false);
      baseline += step;
    }
  } else if (has_choices) {
    const int unit = glyph_scale;
    const int step = (dao::ui::kGlyphHeight + 4) * unit;
    const int left_x = 12 * unit;
    int baseline = height - 8 * unit - (static_cast<int>(shown) - 1) * step;
    char buffer[512];
    for (std::size_t index = 0; index < shown; ++index) {
      std::snprintf(buffer, sizeof(buffer), "%zu. %s", index + 1, choice_texts[index].c_str());
      append_face_line(meshes.gold, buffer, left_x, baseline);
      baseline += step;
    }
  }

  // #ceb874: the conversation movie's body colour.
  draw_overlay_layers(backend, meshes, face, 206.0F / 255.0F, 184.0F / 255.0F, 116.0F / 255.0F,
                      has_panel, has_choices && use_face);
}

/// Cutscene subtitle, from ``cutscene.gfx``: top-centred Dragon Text 16 px in
/// ``#cfbe5f`` (the cutscene SubtitleBox sits at the top of the frame, unlike
/// the old debug bottom panel).
void draw_cut_subtitle_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                               int height, std::string_view text, int pixel_scale,
                               const dao::ui::FontFace* face) {
  if (text.empty()) {
    return;
  }
  meshes.gold.vertices.clear();
  meshes.gold.indices.clear();
  meshes.white.vertices.clear();
  meshes.white.indices.clear();
  meshes.panel.vertices.clear();
  meshes.panel.indices.clear();
  meshes.backdrop.vertices.clear();
  meshes.backdrop.indices.clear();
  meshes.shadow.vertices.clear();
  meshes.shadow.indices.clear();

  const bool use_face = face != nullptr && face->valid();
  const double scale = static_cast<double>(height) /
                       static_cast<double>(pixel_scale > 0 ? pixel_scale : 1) / 768.0;
  if (!use_face) {
    const int unit = dao::ui::hud_scale(height, pixel_scale);
    const int margin = 8 * unit;
    const int max_chars = std::max(1, (width - margin * 2) / (dao::ui::kGlyphAdvance * unit));
    dao::ui::append_text_wrapped(meshes.gold, text, margin, margin, unit, max_chars, width, height);
    draw_overlay_layers(backend, meshes, nullptr, 207.0F / 255.0F, 190.0F / 255.0F,
                        95.0F / 255.0F, false, false);
    return;
  }
  const int outline = std::max(1, static_cast<int>(std::lround(std::max(1.0, scale))));
  const int margin = std::max(4, static_cast<int>(std::lround(27.0 * scale)));
  const auto lines = layout_face_lines(*face, text, width - margin * 2);
  if (lines.empty()) {
    return;
  }
  const int step = face->line_height() + std::max(1, static_cast<int>(std::lround(2.0 * scale)));
  const int top = static_cast<int>(std::lround(25.0 * scale));
  int baseline = top + face->ascent();
  static constexpr int kOutlineOffsets[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0},
                                               {1, 0},   {-1, 1}, {0, 1},  {1, 1}};
  for (const auto& line : lines) {
    if (line.text.empty()) {
      baseline += step;
      continue;
    }
    const int x = (width - line.width) / 2;
    for (const auto& offset : kOutlineOffsets) {
      dao::ui::append_face_text(meshes.shadow, *face, line.text, x + offset[0] * outline,
                                baseline + offset[1] * outline, width, height);
    }
    dao::ui::append_face_text(meshes.gold, *face, line.text, x, baseline, width, height);
    baseline += step;
  }
  // #cfbe5f: the cutscene SubtitleText colour.
  draw_overlay_layers(backend, meshes, face, 207.0F / 255.0F, 190.0F / 255.0F, 95.0F / 255.0F,
                      false, false);
}

/// Debug cut HUD (--cut-hud / DAO_CUT_HUD / H): cut clock, active camera, and
/// every sampled actor with its current pose, dominant animation clip/time,
/// visibility and world position.  Used to point at exact moments and NPCs.
void draw_cut_debug_hud(dao::render::Backend& backend, HudMeshes& meshes, int width,
                        int height, std::string_view cut_name, const dao::world::CutScene& scene,
                        const dao::world::PlaybackSample& sample, double time, double duration,
                        int pixel_scale, const dao::ui::FontFace* face) {
  if (width <= 0 || height <= 0) {
    return;
  }
  meshes.gold.vertices.clear();
  meshes.gold.indices.clear();
  meshes.white.vertices.clear();
  meshes.white.indices.clear();
  meshes.panel.vertices.clear();
  meshes.panel.indices.clear();
  meshes.backdrop.vertices.clear();
  meshes.backdrop.indices.clear();
  meshes.shadow.vertices.clear();
  meshes.shadow.indices.clear();

  char buffer[512];
  std::vector<std::string> lines;
  int camera_slot = -1;
  std::string camera_name = "?";
  for (std::size_t index = 0; index < sample.actors.size(); ++index) {
    if (sample.actors[index].index == sample.camera_index) {
      camera_slot = static_cast<int>(index);
      if (index < scene.actors.size()) {
        camera_name = scene.actors[index].tag;
      }
      break;
    }
  }
  std::snprintf(buffer, sizeof(buffer),
                "cut %.*s  t=%.3f / %.3fs  cam=%s[%d] fov=%.1f  [H hides]",
                static_cast<int>(cut_name.size()), cut_name.data(), time, duration,
                camera_name.c_str(), camera_slot, sample.camera_fov);
  lines.emplace_back(buffer);
  for (std::size_t index = 0;
       index < sample.actors.size() && index < scene.actors.size(); ++index) {
    const auto& actor_sample = sample.actors[index];
    const auto& scene_actor = scene.actors[index];
    std::string clip_name = "-";
    double clip_time = 0.0;
    double clip_weight = 0.0;
    for (const auto& clip : actor_sample.clips) {
      if (clip.weight >= clip_weight && clip.weight > 0.0) {
        clip_name = clip.clip;
        clip_time = clip.clip_time;
        clip_weight = clip.weight;
      }
    }
    const std::string pose =
        actor_sample.pose_clip.empty() ? "ambient" : actor_sample.pose_clip;
    const std::string map_tag = scene_actor.mapping_tag.empty()
                                    ? std::string()
                                    : scene_actor.mapping_tag;
    std::snprintf(buffer, sizeof(buffer),
                  "[%02zu] %-24s p=%s clip=%s@%.2f(w=%.2f) vis=%d pos=(%.2f,%.2f,%.2f)",
                  index, actor_sample.tag.c_str(), pose.c_str(), clip_name.c_str(), clip_time,
                  clip_weight, actor_sample.visible ? 1 : 0, actor_sample.position[0],
                  actor_sample.position[1], actor_sample.position[2]);
    std::string line(buffer);
    if (!map_tag.empty() && map_tag != actor_sample.tag) {
      line += " map=" + map_tag;
    }
    if (actor_sample.speak_strref != 0) {
      line += " speak=" + std::to_string(actor_sample.speak_strref);
    }
    lines.push_back(std::move(line));
  }
  const bool use_face = face != nullptr && face->valid();
  const int line_step = use_face ? (face->line_height() + 2)
                                 : ((dao::ui::kGlyphHeight + 2) *
                                    dao::ui::hud_scale(height, pixel_scale));
  const int margin = use_face ? 8 : (8 * dao::ui::hud_scale(height, pixel_scale));
  const int max_lines = std::max(1, (height - margin) / std::max(1, line_step));
  if (lines.size() > static_cast<std::size_t>(max_lines)) {
    lines.resize(static_cast<std::size_t>(max_lines));
  }
  int widest = 0;
  if (use_face) {
    for (const auto& line : lines) {
      widest = std::max(widest, face->text_width(line));
    }
  } else {
    const int unit = dao::ui::hud_scale(height, pixel_scale);
    for (const auto& line : lines) {
      widest = std::max(widest, static_cast<int>(line.size()) * dao::ui::kGlyphAdvance * unit);
    }
  }
  const int panel_width = std::min(width, widest + margin * 2);
  const int panel_height =
      std::min(height, static_cast<int>(lines.size()) * line_step + margin);
  dao::ui::append_solid_rect(meshes.panel, 0, 0, panel_width, panel_height, width, height);
  if (use_face) {
    int baseline = margin + face->ascent();
    for (const auto& line : lines) {
      dao::ui::append_face_text(meshes.shadow, *face, line, margin + 1, baseline + 1, width,
                                height);
      dao::ui::append_face_text(meshes.gold, *face, line, margin, baseline, width, height);
      baseline += line_step;
    }
  } else {
    const int unit = dao::ui::hud_scale(height, pixel_scale);
    int y = margin;
    for (const auto& line : lines) {
      // append_text renders relative to width/height and returns the line count.
      std::string capped = line;
      const int max_chars = std::max(1, (width - margin * 2) /
                                           (dao::ui::kGlyphAdvance * std::max(1, unit)));
      if (static_cast<int>(capped.size()) > max_chars) {
        capped.resize(static_cast<std::size_t>(max_chars));
      }
      dao::ui::append_text(meshes.gold, capped, margin, y, unit, width, height);
      y += line_step;
    }
  }
  draw_overlay_layers(backend, meshes, face, 0.85F, 0.95F, 1.0F, true, false);
}

/// Walk-mode hover nameplate: FloatyStats / name_m (Dragon Text 14 px, shadow
/// style s{0,1}{1,1}{1,0}, centred above the target's GetHeight()+0.1 point).
void draw_floating_name_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                                int height, int center_x, int baseline, std::string_view text,
                                int pixel_scale, const dao::ui::FontFace* face,
                                const std::array<float, 3>& rgb) {
  if (text.empty() || face == nullptr || !face->valid()) {
    return;
  }
  meshes.gold.vertices.clear();
  meshes.gold.indices.clear();
  meshes.white.vertices.clear();
  meshes.white.indices.clear();
  meshes.panel.vertices.clear();
  meshes.panel.indices.clear();
  meshes.backdrop.vertices.clear();
  meshes.backdrop.indices.clear();
  meshes.shadow.vertices.clear();
  meshes.shadow.indices.clear();

  const int text_width = face->text_width(text);
  const int x = center_x - text_width / 2;
  const double scale = static_cast<double>(height) /
                       static_cast<double>(pixel_scale > 0 ? pixel_scale : 1) / 768.0;
  const int offset = std::max(1, static_cast<int>(std::lround(std::max(1.0, scale))));
  static constexpr int kShadowOffsets[3][2] = {{0, 1}, {1, 1}, {1, 0}};
  for (const auto& shadow : kShadowOffsets) {
    dao::ui::append_face_text(meshes.shadow, *face, text, x + shadow[0] * offset,
                              baseline + shadow[1] * offset, width, height);
  }
  dao::ui::append_face_text(meshes.gold, *face, text, x, baseline, width, height);
  draw_overlay_layers(backend, meshes, face, rgb[0], rgb[1], rgb[2], false, false);
}

/// Draw a ``da_colorfade`` colour as one fullscreen blended quad through the
/// backend so it works on both the software surface and the presenting GPU
/// path (which never returns pixels to the CPU).
void draw_cut_fade_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                           int height, bool active, const std::array<double, 4>& colour) {
  if (!active) {
    return;
  }
  const float alpha = static_cast<float>(std::clamp(colour[3], 0.0, 1.0));
  if (alpha <= 0.0F) {
    return;
  }
  meshes.panel.vertices.clear();
  meshes.panel.indices.clear();
  dao::ui::append_solid_rect(meshes.panel, 0, 0, width, height, width, height);
  meshes.register_with(backend);
  dao::render::DrawItem item;
  item.mesh = &meshes.panel;
  item.texture = &dao::ui::solid_texture();
  item.blend = dao::render::Blend::Alpha;
  item.depth_test = false;
  item.tint[0] = static_cast<float>(std::clamp(colour[0], 0.0, 1.0));
  item.tint[1] = static_cast<float>(std::clamp(colour[1], 0.0, 1.0));
  item.tint[2] = static_cast<float>(std::clamp(colour[2], 0.0, 1.0));
  item.tint[3] = alpha;
  backend.draw(item);
}

/// Composite a sampled ``da_colorfade`` colour (RGBA, 0..1) over the finished
/// frame: out = scene * (1 - a) + colour * a, including alpha=1 black fades.
void apply_cut_color_fade(dao::render::Surface& surface, bool active,
                          const std::array<double, 4>& colour) {
  if (!active) {
    return;
  }
  const double alpha = std::clamp(colour[3], 0.0, 1.0);
  if (alpha <= 0.0) {
    return;
  }
  double target[3] = {std::clamp(colour[0], 0.0, 1.0) * 255.0,
                      std::clamp(colour[1], 0.0, 1.0) * 255.0,
                      std::clamp(colour[2], 0.0, 1.0) * 255.0};
  for (std::size_t offset = 0; offset + 3 < surface.rgba.size(); offset += 4) {
    for (int channel = 0; channel < 3; ++channel) {
      const double blended =
          surface.rgba[offset + channel] * (1.0 - alpha) + target[channel] * alpha;
      surface.rgba[offset + channel] =
          static_cast<std::uint8_t>(std::clamp(std::lround(blended), 0L, 255L));
    }
  }
}

/// Minimal 24-bit BMP writer (the viewer keeps its own copy for the same reason).
bool write_bmp(const dao::render::Surface& surface, const std::string& path) {
  const int width = surface.width;
  const int height = surface.height;
  const int row = ((width * 3 + 3) / 4) * 4;
  const int size = row * height;
  std::vector<std::uint8_t> data(54 + size, 0);
  data[0] = 'B';
  data[1] = 'M';
  const std::int32_t file_size = size + 54;
  const std::int32_t payload_offset = 54;
  const std::int32_t header_size = 40;
  std::memcpy(&data[2], &file_size, 4);
  std::memcpy(&data[10], &payload_offset, 4);
  std::memcpy(&data[14], &header_size, 4);
  std::memcpy(&data[18], &width, 4);
  std::memcpy(&data[22], &height, 4);
  std::uint16_t planes = 1;
  std::uint16_t bits = 24;
  std::memcpy(&data[26], &planes, 2);
  std::memcpy(&data[28], &bits, 2);
  std::memcpy(&data[34], &size, 4);
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* source = surface.pixel(0, height - 1 - y);
    std::uint8_t* target = &data[54 + y * row];
    for (int x = 0; x < width; ++x) {
      target[x * 3 + 0] = source[x * 4 + 2];
      target[x * 3 + 1] = source[x * 4 + 1];
      target[x * 3 + 2] = source[x * 4 + 0];
    }
  }
  std::FILE* file = dao::platform::open_file(path, "wb");
  if (file == nullptr) {
    return false;
  }
  std::fwrite(data.data(), 1, data.size(), file);
  std::fclose(file);
  return true;
}

}  // namespace dao::viewer
