#include "viewer/still_frame.hpp"

namespace dao::viewer {

bool present_still_frame(StillFrameRequest& request) {
  dao::render::Backend& backend = *request.backend;
  const int width = request.width;
  const int height = request.height;
  const int supersample = request.supersample;
  const int render_width = request.render_width;
  const int render_height = request.render_height;

  // The mesh must outlive ``resolve()``: the backend rasterises queued draws there and
  // only holds a pointer to the vertices. A scope-local mesh here corrupted the frame.
  HudMeshes still_hud;
  HudMeshes still_dialogue;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  CutMovieOverlay still_movie_overlay;
  if (request.cut_requested && request.cut_scene_data != nullptr &&
      request.cut_scene_data->has_value()) {
    still_movie_overlay.update(*request.root, **request.cut_scene_data, request.cut_time, backend,
                               nullptr, render_width, render_height);
  }
#else
  (void)render_width;
  (void)render_height;
  (void)request.root;
  (void)request.cut_time;
#endif
  if (!request.no_hud) {
    draw_hud_overlay(backend, still_hud, width * supersample, height * supersample,
                     *request.area_name, "STILL", nullptr, nullptr, 0.0, 0.0, 0, {}, supersample,
                     request.hud_face);
  }
  if (request.talk_requested && !request.no_hud) {
    const TalkTexts texts = load_talk_tables(*request.root);
    Dialogue dialogue;
    // Render space is (x, z, -y) of area space, so the camera maps back to (x, -z).
    const auto& eye = *request.eye;
    if (begin_nearest_dialogue(*request.manager, texts, *request.creatures, eye[0], -eye[2],
                               dialogue, nullptr, request.plot_flag_lookup)) {
      std::printf("talk: %s (%zu nodes)\n", dialogue.title.c_str(), dialogue.file.lines.size());
      report_line(dialogue);
      for (int step = 0; step < request.talk_advance; ++step) {
        if (!dialogue.session->advance()) {
          // A pending choice is a real branch; the headless run takes the first reply so
          // the whole path can still be exercised.
          if (dialogue.session->choices().size() > 1) {
            std::printf("talk: auto-picking reply 1 of %zu\n", dialogue.session->choices().size());
            dialogue.session->choose(0);
          }
        }
        report_line(dialogue);
      }
      draw_dialogue_overlay(backend, still_dialogue, width * supersample, height * supersample,
                            dialogue, supersample, request.overlay_face);
    }
  }
  HudMeshes cut_subtitle_meshes;
  HudMeshes cut_hud_meshes;
  if (request.cut_requested && request.cut_sample != nullptr && request.cut_sample->has_value()) {
    const auto& cut_sample = **request.cut_sample;
    const dao::world::ActorSample* line_actor = nullptr;
    for (const auto& candidate : cut_sample.actors) {
      if (candidate.speak_strref != 0) {
        line_actor = &candidate;
        break;
      }
    }
    if (line_actor != nullptr) {
      const std::string line_text = request.cut_line_text(line_actor->speak_strref);
      std::cout << "cut line " << line_actor->tag << " strref=" << line_actor->speak_strref << " \""
                << line_text << "\"\n";
      if (request.cut_subtitles && !line_text.empty()) {
        draw_cut_subtitle_overlay(backend, cut_subtitle_meshes, render_width, render_height,
                                  line_text, supersample, request.overlay_face);
      }
    }
    if (request.cut_hud_visible && request.cut_scene_data != nullptr &&
        request.cut_scene_data->has_value()) {
      const auto& cut_scene = **request.cut_scene_data;
      draw_cut_debug_hud(backend, cut_hud_meshes, render_width, render_height,
                         *request.active_cut_name, cut_scene, cut_sample, request.cut_time,
                         cut_scene.duration, supersample, request.overlay_face);
    }
  }
  auto surface = backend.resolve();
  if (supersample > 1) {
    dao::render::Surface reduced;
    reduced.width = width;
    reduced.height = height;
    reduced.rgba.assign(static_cast<std::size_t>(width) * height * 4, 0);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        int sums[4] = {0, 0, 0, 0};
        for (int sy = 0; sy < supersample; ++sy) {
          for (int sx = 0; sx < supersample; ++sx) {
            const auto* pixel = surface.pixel(x * supersample + sx, y * supersample + sy);
            for (int channel = 0; channel < 4; ++channel) {
              sums[channel] += pixel[channel];
            }
          }
        }
        auto* pixel_target = reduced.rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
        for (int channel = 0; channel < 4; ++channel) {
          pixel_target[channel] =
              static_cast<std::uint8_t>(sums[channel] / (supersample * supersample));
        }
      }
    }
    surface = std::move(reduced);
  }
  if (request.cut_sample != nullptr && request.cut_sample->has_value()) {
    const auto& sample = **request.cut_sample;
    apply_cut_color_fade(surface, sample.fade_active, sample.fade_colour);
  }
  if (request.software_backend != nullptr && std::getenv("DAO_AREA_DEBUG") != nullptr) {
    std::cerr << "raster triangles " << request.software_backend->stats().triangles << " fragments "
              << request.software_backend->stats().fragments << " drawn "
              << request.software_backend->stats().depth_passed << std::endl;
  }
  if (write_bmp(surface, *request.output)) {
    std::cout << "wrote \"" << *request.output << "\" (" << width << 'x' << height << ")\n";
    return true;
  }
  std::cerr << "dao-area-view: failed to write " << *request.output << '\n';
  return false;
}

}  // namespace dao::viewer
