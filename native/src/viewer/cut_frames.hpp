#pragma once
// Sequential cutscene frame rendering for the area viewer (extracted from
// run_area_view): `--cut-frames` loop sampling the cut at each time, posing
// bound actors, following the cut camera, overlaying subtitles/HUD/fades and
// writing numbered BMP frames.
#include "viewer/support.hpp"
#include "viewer/common.hpp"
#include "viewer/camera.hpp"
#include "viewer/scene.hpp"
#include "viewer/hud.hpp"
#include "viewer/cut_binding.hpp"

#include <functional>

namespace dao::viewer {

struct CutFramesState {
  const std::optional<dao::world::CutScene>& cut_scene_data;
  std::optional<dao::world::PlaybackSample>& cut_sample;
  const std::optional<dao::world::Stage>& cut_stage_data;
  const dao::world::StagePlacement& cut_stage_placement;
  bool cut_has_stage = false;
  double cut_time = 0.0;
  double cut_fps = 30.0;
  int cut_frames = 0;
  double aspect_ratio = 1.0;
  float near_plane = 0.05F;
  double far_plane = 1000.0;
  const std::array<double, 3>& conversation_turn_offset;
  const std::array<double, 3>& world_up;
  std::function<std::optional<double>(double, double, double)> cut_ground_height;
  std::function<double(const dao::world::CutActor&)> cut_actor_height;
  std::function<void()> reset_cut_lookat;
  std::function<void(double)> simulate_lookat_to;
  std::function<void(const dao::world::PlaybackSample&, double)> refresh_cut_bodies_final;
  std::function<void(const Mat4&, const std::array<double, 3>&, const std::array<double, 3>&)>
      draw_scene;
  std::function<std::string(int)> cut_line_text;
  dao::render::Backend& backend;
  const fs::path& root;
  const std::string& output;
  const std::string& active_cut_name;
  dao::ui::FontFace* overlay_face = nullptr;
  int render_width = 0;
  int render_height = 0;
  int width = 0;
  int height = 0;
  int supersample = 1;
  bool cut_subtitles = false;
  bool cut_hud_visible = false;
};

/// Runs the cut-frame loop; returns false if a frame could not be written.
[[nodiscard]] bool run_cut_frames(CutFramesState& state);

}  // namespace dao::viewer
