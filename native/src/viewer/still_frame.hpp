#pragma once
// Still single-frame presentation for the area viewer (extracted from
// run_area_view): draw the overlays, resolve the frame, box-filter
// supersampling, apply the cut colour fade and write the BMP.
#include "viewer/support.hpp"
#include "viewer/hud.hpp"
#include "viewer/dialogue.hpp"

namespace dao::viewer {

struct StillFrameRequest {
  dao::render::Backend* backend = nullptr;
  const dao::render::SoftwareBackend* software_backend = nullptr;
  const std::filesystem::path* root = nullptr;
  ResourceManager* manager = nullptr;
  const std::vector<const AreaObject*>* creatures = nullptr;
  dao::content::PlotFlagQuery plot_flag_lookup;
  const std::array<double, 3>* eye = nullptr;
  const std::string* area_name = nullptr;
  const std::string* output = nullptr;
  const dao::ui::FontFace* hud_face = nullptr;
  const dao::ui::FontFace* overlay_face = nullptr;
  const std::optional<dao::world::PlaybackSample>* cut_sample = nullptr;
  const std::optional<dao::world::CutScene>* cut_scene_data = nullptr;
  const std::string* active_cut_name = nullptr;
  std::function<std::string(int)> cut_line_text;
  int width = 0;
  int height = 0;
  int supersample = 1;
  int render_width = 0;
  int render_height = 0;
  int talk_advance = 0;
  double cut_time = 0.0;
  bool no_hud = false;
  bool talk_requested = false;
  bool cut_requested = false;
  bool cut_subtitles = false;
  bool cut_hud_visible = false;
};

/// Draws the still frame's overlays and writes the requested BMP image.
/// Returns false when the image cannot be written.
[[nodiscard]] bool present_still_frame(StillFrameRequest& request);

}  // namespace dao::viewer
