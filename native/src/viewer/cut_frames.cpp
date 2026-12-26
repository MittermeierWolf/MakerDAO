#include "viewer/cut_frames.hpp"

namespace dao::viewer {

bool run_cut_frames(CutFramesState& state) {
  const auto& cut_scene_data = state.cut_scene_data;
  auto& cut_sample = state.cut_sample;
  const auto& cut_stage_data = state.cut_stage_data;
  const auto& cut_stage_placement = state.cut_stage_placement;
  const bool cut_has_stage = state.cut_has_stage;
  const auto& cut_time = state.cut_time;
  const auto& cut_fps = state.cut_fps;
  const int cut_frames = state.cut_frames;
  const auto& aspect_ratio = state.aspect_ratio;
  const auto near_plane = state.near_plane;
  const auto far_plane = state.far_plane;
  const auto& conversation_turn_offset = state.conversation_turn_offset;
  const auto& world_up = state.world_up;
  const auto& cut_ground_height = state.cut_ground_height;
  const auto& cut_actor_height = state.cut_actor_height;
  const auto& reset_cut_lookat = state.reset_cut_lookat;
  const auto& simulate_lookat_to = state.simulate_lookat_to;
  const auto& refresh_cut_bodies_final = state.refresh_cut_bodies_final;
  const auto& draw_scene = state.draw_scene;
  const auto& cut_line_text = state.cut_line_text;
  auto& backend = state.backend;
  const auto& root = state.root;
  const auto& output = state.output;
  const auto& active_cut_name = state.active_cut_name;
  auto* overlay_face = state.overlay_face;
  const int render_width = state.render_width;
  const int render_height = state.render_height;
  const int width = state.width;
  const int height = state.height;
  const int supersample = state.supersample;
  const bool cut_subtitles = state.cut_subtitles;
  const bool cut_hud_visible = state.cut_hud_visible;
  // Sequential cutscene frames: re-sample the cut at each time, move/pose
  // the bound cut actors, follow the active camera and write numbered BMPs
  // next to ``--offscreen`` (stem_0000.bmp, stem_0001.bmp, ...).
  HudMeshes cut_subtitle_meshes;
  HudMeshes cut_hud_meshes;
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
  CutMovieOverlay cut_movie_overlay;
#endif
  int last_cut_line_strref = 0;
  reset_cut_lookat();
  for (int frame = 0; frame < cut_frames; ++frame) {
    const double frame_time = cut_time + static_cast<double>(frame) / cut_fps;
    cut_sample = dao::world::sample_playback(
        *cut_scene_data, frame_time, cut_has_stage ? &*cut_stage_data : nullptr,
        cut_stage_placement, cut_ground_height, cut_actor_height, conversation_turn_offset);
    simulate_lookat_to(frame_time);
    refresh_cut_bodies_final(*cut_sample, frame_time);
    const auto to_render = [](const std::array<double, 3>& value) {
      return std::array<double, 3>{value[0], value[2], -value[1]};
    };
    const auto frame_eye = to_render(cut_sample->camera_position);
    const auto forward = rotate_vector(cut_sample->camera_orientation, {0.0, 1.0, 0.0});
    const auto frame_target = to_render({cut_sample->camera_position[0] + forward[0] * 10.0,
                                         cut_sample->camera_position[1] + forward[1] * 10.0,
                                         cut_sample->camera_position[2] + forward[2] * 10.0});
    const double fov_degrees = cut_sample->camera_fov > 0.0 ? cut_sample->camera_fov : 45.0;
    const double frame_fov =
        std::clamp((fov_degrees / aspect_ratio) * 3.14159265358979323846 / 180.0, 0.05, 2.8);
    const auto frame_view = make_look_at(frame_eye, frame_target, world_up);
    const auto frame_projection = Mat4::multiply(
        make_perspective(frame_fov, aspect_ratio, near_plane, far_plane), frame_view);
    draw_scene(frame_projection, frame_eye, frame_target);
#if defined(DAO_HAVE_SDL) && defined(DAO_HAVE_FFMPEG)
    cut_movie_overlay.update(root, *cut_scene_data, frame_time, backend, nullptr, render_width,
                             render_height);
#endif
    if (cut_sample.has_value()) {
      const dao::world::ActorSample* line_actor = nullptr;
      for (const auto& candidate : cut_sample->actors) {
        if (candidate.speak_strref != 0) {
          line_actor = &candidate;
          break;
        }
      }
      if (line_actor != nullptr) {
        const std::string line_text = cut_line_text(line_actor->speak_strref);
        if (line_actor->speak_strref != last_cut_line_strref) {
          std::cout << "cut line " << line_actor->tag << " strref=" << line_actor->speak_strref
                    << " \"" << line_text << "\"\n";
          last_cut_line_strref = line_actor->speak_strref;
        }
        if (cut_subtitles && !line_text.empty()) {
          draw_cut_subtitle_overlay(backend, cut_subtitle_meshes, render_width, render_height,
                                    line_text, supersample, overlay_face);
        }
      } else {
        last_cut_line_strref = 0;
      }
      if (cut_hud_visible && cut_scene_data.has_value()) {
        draw_cut_debug_hud(backend, cut_hud_meshes, render_width, render_height, active_cut_name,
                           *cut_scene_data, *cut_sample, frame_time, cut_scene_data->duration,
                           supersample, overlay_face);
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
    if (cut_sample.has_value()) {
      apply_cut_color_fade(surface, cut_sample->fade_active, cut_sample->fade_colour);
    }
    std::string numbered = output;
    const auto dot = numbered.rfind('.');
    const auto slash = numbered.find_last_of("/\\");
    const bool has_extension =
        dot != std::string::npos && (slash == std::string::npos || dot > slash);
    char suffix[32];
    std::snprintf(suffix, sizeof(suffix), "_%04d", frame);
    if (has_extension) {
      numbered.insert(dot, suffix);
    } else {
      numbered += suffix;
      numbered += ".bmp";
    }
    if (!write_bmp(surface, numbered)) {
      std::cerr << "dao-area-view: failed to write " << numbered << '\n';
      return false;
    }
    std::cout << "wrote \"" << numbered << "\" (" << width << 'x' << height << ") t=" << frame_time
              << '\n';
  }
  return true;
}

}  // namespace dao::viewer
