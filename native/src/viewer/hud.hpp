#pragma once
// hud viewer module.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/audio.hpp"
#include "viewer/dialogue.hpp"
#include "viewer/appearance.hpp"
#include "viewer/scene.hpp"
#include "viewer/material.hpp"
#include "viewer/lighting.hpp"

namespace dao::viewer {
/// Draws the on-screen HUD: area, mode, position and the control reminder.
///
/// Text is the runtime's own 5x7 font (``dao/ui/font5x7.hpp``). The engine's glyphs live
/// inside Scaleform movies this port cannot execute yet, and without any text there is
/// no way to tell the player which area they are in or what the controls are.
/// Reusable geometry for the HUD: one mesh per colour, rebuilt every frame and marked
/// dynamic so the Vulkan path re-uploads instead of trusting a stale cache entry.
struct HudMeshes {
  dao::render::MeshData gold;
  dao::render::MeshData white;
  dao::render::MeshData panel;
  dao::render::MeshData backdrop;
  dao::render::MeshData shadow;
  bool registered = false;

  void register_with(dao::render::Backend& backend) {
    if (registered) {
      return;
    }
    backend.mark_dynamic(gold);
    backend.mark_dynamic(white);
    backend.mark_dynamic(panel);
    backend.mark_dynamic(backdrop);
    backend.mark_dynamic(shadow);
    registered = true;
  }
};

/// Adds a textured rectangle in clip space (pixels measured from the top-left).
/// Used by the cutscene movie overlay: frame pixels map 1:1 onto the rect.
void append_textured_rect(dao::render::MeshData& mesh, int x, int y, int width, int height,
                          int viewport_width, int viewport_height);

/// Owns the current Bink movie of a cutscene (action type 42).  The
/// cutscene clock drives frame selection, so the movie seeks/slides exactly
/// as the timeline advances and restarts on a cutscene loop.
struct CutMovieOverlay {
  BikMovie movie;
  std::string movie_name;
  bool audio_checked = false;
  bool audio_queued = false;
  double last_local = -1e9;
  dao::render::Texture texture;
  dao::render::MeshData mesh;
  bool registered = false;
  int mesh_viewport_width = 0;
  int mesh_viewport_height = 0;
  int mesh_src_width = 0;
  int mesh_src_height = 0;

  bool update(const std::filesystem::path& root, const dao::world::CutScene& scene, double t,
              dao::render::Backend& backend, VoiceAudioOutput* audio, int width, int height) {
    const auto selection = active_cut_movie(scene, t, root);
    if (!selection.has_value()) {
      if (audio != nullptr && audio_queued) {
        audio->stop_movie();
      }
      audio_checked = false;
      audio_queued = false;
      movie_name.clear();
      last_local = -1e9;
      return false;
    }
    const double local = std::max(0.0, t - selection->start);
    if (selection->movie != movie_name) {
      movie_name = selection->movie;
      const auto path = bink_movie_path(root, movie_name);
      if (!movie.open(path)) {
        if (audio != nullptr && audio_queued) {
          audio->stop_movie();
        }
        audio_checked = false;
        audio_queued = false;
        return false;
      }
      audio_checked = false;
      audio_queued = false;
      last_local = -1e9;
    }
    if (local + 0.1 < last_local) {
      // Cutscene clock wrapped/restarted: replay the movie audio from 0.
      if (audio != nullptr && audio_queued) {
        audio->stop_movie();
      }
      audio_checked = false;
      audio_queued = false;
    }
    if (audio != nullptr && !audio_checked) {
      const auto path = bink_movie_path(root, movie_name);
      const auto pcm = decode_bink_audio(path);
      if (!pcm.empty()) {
        int peak = 0;
        for (const auto sample : pcm) {
          peak = std::max(peak, std::abs(static_cast<int>(sample)));
        }
        if (peak > 4) {
          audio->stop_movie();
          audio->play_movie(pcm);
          audio_queued = true;
          std::printf("cut movie %s audio frames=%zu peak=%d\n", movie_name.c_str(),
                      pcm.size() / 2, peak);
          std::fflush(stdout);
        } else {
          // Shipped .bik tracks are measured silent; do not let them steal or
          // mute the cut dialogue VO / area soundscape.
          std::printf("cut movie %s audio silent frames=%zu peak=%d\n", movie_name.c_str(),
                      pcm.size() / 2, peak);
          std::fflush(stdout);
        }
      } else {
        std::printf("cut movie %s audio decode failed\n", movie_name.c_str());
        std::fflush(stdout);
      }
      audio_checked = true;
    }
    last_local = local;
    std::vector<std::uint8_t> frame;
    int frame_width = 0;
    int frame_height = 0;
    if (!movie.image_at(local, frame, frame_width, frame_height)) {
      return false;
    }
    texture.width = frame_width;
    texture.height = frame_height;
    texture.rgba = std::move(frame);
    texture.mipmaps = false;
    ++texture.revision;
    const double src_aspect = static_cast<double>(frame_width) / frame_height;
    const double dst_aspect = static_cast<double>(width) / std::max(1, height);
    int draw_width = width;
    int draw_height = height;
    if (src_aspect > dst_aspect) {
      draw_height = static_cast<int>(std::lround(width / src_aspect));
    } else {
      draw_width = static_cast<int>(std::lround(height * src_aspect));
    }
    const int draw_x = (width - draw_width) / 2;
    const int draw_y = (height - draw_height) / 2;
    if (!registered || mesh_viewport_width != width || mesh_viewport_height != height ||
        mesh_src_width != frame_width || mesh_src_height != frame_height) {
      mesh.vertices.clear();
      mesh.indices.clear();
      append_textured_rect(mesh, draw_x, draw_y, draw_width, draw_height, width, height);
      if (!registered) {
        backend.mark_dynamic(mesh);
        registered = true;
      }
      mesh_viewport_width = width;
      mesh_viewport_height = height;
      mesh_src_width = frame_width;
      mesh_src_height = frame_height;
    }
    dao::render::DrawItem item;
    item.mesh = &mesh;
    item.texture = &texture;
    item.lit = false;
    item.blend = dao::render::Blend::Opaque;
    item.depth_test = false;
    item.debug_name = "cut-movie";
    backend.draw(item);
    return true;
  }

  void stop_audio(VoiceAudioOutput* audio) {
    if (audio != nullptr && audio_queued) {
      audio->stop_movie();
    }
    audio_queued = false;
    audio_checked = false;
  }
};

/// Draws the in-area HUD as blended, screen-space quads through the backend.
///
/// It used to blend text into the returned surface on the CPU, which is why the HUD
/// simply did not exist on the presenting path (no pixels come back from the swapchain).
void draw_hud_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width, int height,
                      std::string_view area, std::string_view mode, const double* eye,
                      const double* player, double travelled, double blocked, int frame,
                      std::string_view target = {}, int pixel_scale = 1,
                      const dao::ui::FontFace* face = nullptr);

/// Loads the UI typeface the interface itself ships: ``nogard.ttf`` is $TitleFont
/// (Nogard) and ``nogard_text.ttf`` is $BodyFont (Dragon Text, the conversation,
/// cutscene subtitle and floaty face). ``--font`` is the debug override.
[[nodiscard]] std::unique_ptr<dao::ui::FontFace> load_ui_face(
    const ResourceManager& manager, const std::string& override_path,
    const char* resource_name, int pixel_height);

/// One wrapped line measured with a real face.
struct FaceTextLine {
  std::string text;
  int width = 0;
};


[[nodiscard]] std::vector<FaceTextLine> layout_face_lines(const dao::ui::FontFace& face,
                                                          std::string_view text,
                                                          int max_pixels);

/// Six-draw overlay pipeline: translucent panel/backing, black outline copies, then
/// the coloured ink. Every mesh is kept alive on ``meshes`` until the backend resolves.
void draw_overlay_layers(dao::render::Backend& backend, HudMeshes& meshes,
                         const dao::ui::FontFace* face, float red, float green, float blue,
                         bool draw_panel, bool draw_backdrop);

/// Conversation UI, reproduced from ``conversation.gfx`` / ``Conversation.as``:
/// the spoken line sits at the top centre in Dragon Text 16 px gold ``#ceb874``
/// with an 8-direction black outline over a 50 % black TextBacking strip, and
/// the numbered replies sit bottom-left in the same face/colour over the 50 %
/// black ResponseBackground band. There is no speaker header in the original
/// conversation movie (the name is only a walk-mode hover floaty).
void draw_dialogue_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                           int height, const Dialogue& dialogue, int pixel_scale = 1,
                           const dao::ui::FontFace* face = nullptr, bool show_choices = true,
                           bool show_line = true);

/// Cutscene subtitle, from ``cutscene.gfx``: top-centred Dragon Text 16 px in
/// ``#cfbe5f`` (the cutscene SubtitleBox sits at the top of the frame, unlike
/// the old debug bottom panel).
void draw_cut_subtitle_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                               int height, std::string_view text, int pixel_scale = 1,
                               const dao::ui::FontFace* face = nullptr);

/// Debug cut HUD (--cut-hud / DAO_CUT_HUD / H): cut clock, active camera, and
/// every sampled actor with its current pose, dominant animation clip/time,
/// visibility and world position.  Used to point at exact moments and NPCs.
void draw_cut_debug_hud(dao::render::Backend& backend, HudMeshes& meshes, int width,
                        int height, std::string_view cut_name, const dao::world::CutScene& scene,
                        const dao::world::PlaybackSample& sample, double time, double duration,
                        int pixel_scale = 1, const dao::ui::FontFace* face = nullptr);

/// Walk-mode hover nameplate: FloatyStats / name_m (Dragon Text 14 px, shadow
/// style s{0,1}{1,1}{1,0}, centred above the target's GetHeight()+0.1 point).
void draw_floating_name_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                                int height, int center_x, int baseline, std::string_view text,
                                int pixel_scale = 1, const dao::ui::FontFace* face = nullptr,
                                const std::array<float, 3>& rgb = {1.0F, 1.0F, 1.0F});

/// Draw a ``da_colorfade`` colour as one fullscreen blended quad through the
/// backend so it works on both the software surface and the presenting GPU
/// path (which never returns pixels to the CPU).
void draw_cut_fade_overlay(dao::render::Backend& backend, HudMeshes& meshes, int width,
                           int height, bool active, const std::array<double, 4>& colour);

/// Composite a sampled ``da_colorfade`` colour (RGBA, 0..1) over the finished
/// frame: out = scene * (1 - a) + colour * a, including alpha=1 black fades.
void apply_cut_color_fade(dao::render::Surface& surface, bool active,
                          const std::array<double, 4>& colour);

/// Minimal 24-bit BMP writer (the viewer keeps its own copy for the same reason).
bool write_bmp(const dao::render::Surface& surface, const std::string& path);

}  // namespace dao::viewer
