#pragma once
// Area-load script gating shared by the viewer and its tests.

namespace dao::viewer {

/// Area-load events (SPECIAL 40, PRELOADEXIT 38, POSTLOADEXIT 39) belong to a
/// fresh area entry.  A save restores its own area/plot/creature state and must
/// not replay first-load events (which otherwise auto-start the Human Noble
/// opening conversation every time the save loads).
[[nodiscard]] inline bool should_run_area_load_events(bool loaded_save, bool cut_requested,
                                                      bool has_area_script) {
  return !loaded_save && !cut_requested && has_area_script;
}

}  // namespace dao::viewer
