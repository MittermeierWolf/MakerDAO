# Phase 48 — area viewer module split

`native/tools/dao-area-view.cpp` grew to 17,610 lines (about 13× the next-largest
tool), mixing reusable viewer subsystems with the coroutine shell. The reusable
subsystems now live under `native/src/viewer/` and are compiled as separate
translation units into `dao-area-view-lib`; `dao-area-view.cpp` keeps the CLI,
resource/area setup and `run_area_view` wiring.

## Modules

| Module | Contents |
|---|---|
| `viewer/support.hpp` | Shared SDL/FFmpeg/DAO includes and viewer-wide aliases |
| `viewer/common.cpp/.hpp` | `lower_text`, file reads, quaternion helpers |
| `viewer/audio.cpp/.hpp` | FSB/voice bank lookup, MP3/ADPCM voice decode, `BikMovie`, Bink audio, PlayMovie track selection |
| `viewer/look_at.cpp/.hpp` | Engine LookAt resources/solver, crust-eye hooks, y-up conversion |
| `viewer/material.cpp/.hpp` | DDS loading, material diffuse/tint texture resolution |
| `viewer/effects.cpp/.hpp` | `.nemt` FX emitter parsing/evaluation, sky settings, FX blend |
| `viewer/scene.cpp/.hpp` | Render `Batch`, face normal-map helpers, `Accumulator` scene assembly, model bounds/submesh transforms |
| `viewer/appearance.cpp/.hpp` | Head morph, tint, body-part naming, face shading/morph texture baking |
| `viewer/room.cpp/.hpp` | RML room layouts, tile offsets/shrink, room model transforms |
| `viewer/camera.cpp/.hpp` | `Pose`, look-at/view-projection helpers |
| `viewer/lighting.cpp/.hpp` | Room character light sets, point-light collection, per-actor lighting |
| `viewer/collision.cpp/.hpp` | `CollisionSoup`, OPF/PHY soup builders, `WalkBody` capsule setup |
| `viewer/triggers.cpp/.hpp` | Trigger talk plan/merge and script-trigger / placeable-use dispatch |
| `viewer/actors.cpp/.hpp` | Material cache, door clips/bodies, `ActorBody` (skeleton/clip/look-at/cut layers), face rig binding |
| `viewer/player.cpp/.hpp` | `PlayerBody` and `build_player_body` |
| `viewer/dialogue.cpp/.hpp` | Talk tables, dialogue session wrapper, line reporting, plot line actions |
| `viewer/hud.cpp/.hpp` | HUD meshes, cut movie overlay, dialogue/subtitle/cut-debug/floating-name/fade overlays, BMP writer |
| `viewer/input.cpp/.hpp` | `DAO_SIM_INPUT` replay parser, MainMenu hit testing and window→stage mapping |
| `viewer/interactive_loop.hpp` | Extracted `while (running && ...)` event loop as a header template over a reference-bound shell context |
| `viewer/options.cpp/.hpp` | `ViewerOptions` struct and CLI parser (`parse_viewer_options`) |
| `viewer/ambient.cpp/.hpp` | `AmbientAnimations`: ambient pattern/table loading, `idle_for`/`ambient_for` |
| `viewer/cut_binding.cpp/.hpp` | Cut weapon-table/node naming, cut line text, voice-bank probes, face blueprint/set caches |

## Notes

- All declarations/definitions moved verbatim; no behaviour change was intended.
- `character_light_sets` and the collision-room pointer are now accessed through
  `character_light_sets()` / `set_collision_soup()` instead of file-global variables.
- Header/source split uses the original inline structs; free functions live in the
  module `.cpp` files. Later passes can move large inline `ActorBody`/`DoorBody`
  methods out of `actors.hpp` if header compile time becomes an issue.
- Follow-up split: CLI options, ambient resolution and cut lookup helpers were
  moved to modules, followed by the cut face resolver, pose/layer binder,
  LookAt simulation runtime and cut weapon spawner. The interactive event loop
  (`while (running && ...)`, 1,588 lines) now lives in
  `viewer/interactive_loop.hpp` as a template over an `InteractiveContext` local
  struct of reference fields bound to `run_area_view`'s state, removing it from
  `dao-area-view.cpp` (now 7,511 lines). It still compiles at the call site
  because the shell state uses coroutine-local types; the loop itself is a
  viewer module. Remaining in `run_area_view`: CLI validation, area/entity
  loading, cut role-setup state machine, dialogue/menu lambda wiring and frame
  presentation.
- Still-frame presentation (`viewer/still_frame.hpp/.cpp`): the non-interactive
  HUD/talk/cut overlay drawing, `backend.resolve()`, supersample box filter, cut
  colour fade and BMP write moved into `present_still_frame(StillFrameRequest&)`
  (viewer module).
- Cut role-setup state machine (`viewer/cut_roles.hpp/.cpp`): the cut actor
  role/mapping-tag/OWNER/party resolution, synthetic role creature spawning and
  cut animated model creation moved into `setup_cut_roles(CutRoleSetupState&)`.
- Area / placed-entity loading (`viewer/area_load.hpp/.cpp`): ARE resolution and
  read, saved-creature state restore, standalone cut final-placement application
  and `--use` placeable dispatch moved into
  `prepare_area_objects(AreaLoadInput&) -> AreaLoadOutput` (Continue/Done/Failed
  with the shell's exit code).
- Save snapshot construction (`viewer/save_snapshot.hpp/.cpp`): the menu-save
  lambda body (`build_save_game`) moved into
  `build_save_snapshot(SaveSnapshotInput&)`; the shell keeps a thin lambda that
  fills the input from local state.
- Dialogue line-cut lifecycle (`viewer/dialogue_cut.hpp/.cpp`): the
  `end_dialogue_cut` and `maybe_start_dialogue_cut` lambda bodies moved into
  `dialogue_cut_end` / `dialogue_cut_maybe_start` over a `DialogueCutState`
  reference struct built once; the shell keeps forwarding lambdas.
- Runtime `--save-out` writer (`viewer/save_snapshot.cpp`): the post-loop save
  patch/write block moved into `write_runtime_save_out(RuntimeSaveOutInput&)`
  (player pose, plot words, door state, runtime object moves; `.met`/portable
  slot handling unchanged).
- Dialogue camera framing (`viewer/dialogue_camera.hpp/.cpp`): the
  `dialogue_camera_pose` lambda body moved into
  `compute_dialogue_camera_pose(DialogueCameraState&)`.
- Menu save/load/exit wiring (`viewer/menu_save_ops.hpp/.cpp`): the pause-menu
  save/load screen opening, name prompt, manual slot selection, `perform_save`,
  saving overlay, leave/resume helpers and clear-hover lambda bodies moved into
  `menu_*` functions over a `MenuSaveState` reference struct; shell keeps
  forwarding lambdas.
- Dialogue session wiring (`viewer/dialogue_session_ops.hpp/.cpp`): talk-table
  loading, reply/line-finish/auto-line draining, conversation start/close and
  opening-talk queue lambda bodies moved into `session_*` functions over a
  `DialogueSessionState` reference struct; shell keeps forwarding lambdas.
- UI overlay / menu input wiring (`viewer/ui_wiring.hpp/.cpp`): the menu input
  reset, area display name, time played, menu string localization, overlay
  redraw and overlay draw lambda bodies moved into `ui_*` functions over a
  `UiWiringState` reference struct.
- Menu activation wiring (`viewer/menu_save_ops.cpp`): the pause-menu
  `activate_pause` / `activate_save_row` / `activate_exit_choice` /
  `activate_name_choice` lambda bodies moved into `menu_activate_*` over a
  `MenuActivationState` reference/callback struct.
- Placed-creature appearance binding (`viewer/actor_binding.hpp/.cpp`): the
  per-creature template/appearance/morph/body-part/mesh loop moved into
  `bind_placed_creatures(ActorBindingState&)`.
- Placeable props, doors/interactables and markers (`viewer/prop_binding.hpp/.cpp`):
  the `render_props` `.utp`/door/interactable-prop loop and `show_markers`
  octahedron block moved into `bind_area_props(PropBindingState&)`.
- Room / lightmap / effect / sky assembly (`viewer/room_assembly.hpp/.cpp`):
  the `render_rooms` block (RML rooms, OPF collision, baked lightmaps,
  `fxe_*` effect instances/kinds/textures, ARL skydome mesh and `FxInstance`/
  `FxKind` types) moved into `assemble_area_rooms(RoomAssemblyState&)`.
- Diagnostic queries (`viewer/area_queries.hpp/.cpp`): `--path`
  query/walk/trigger report, `--walk-test` fan-out and `--floor` probes moved
  into `run_area_queries(AreaQueriesState&)` returning `{handled, code}`;
  shell returns the original exit codes.
- Scene draw pass (`viewer/scene_draw.hpp/.cpp`): the ~430-line `draw_scene`
  lambda body (sky, batches, actors, doors, player body, hover/interactable
  glow, effect sprites) moved into `draw_area_scene(SceneDrawState&, ...)`.
- Material batch loading (`viewer/material_loading.hpp/.cpp`): accumulator
  batch → render mesh transfer, diffuse loading, hair/skin/eye tint handling
  and the parallel material loader moved into
  `load_area_materials(MaterialLoadingState&)`.
- Camera framing (`viewer/camera_framing.hpp/.cpp`): the framed-creature /
  explicit-viewpoint / auto-distance / yaw/pitch / world-up selection block
  moved into `frame_area_camera(CameraFramingState&) -> CameraFramingResult`.
- Player setup (`viewer/player_setup.hpp/.cpp`): spawn point selection
  (`--waypoint`, `--at`, first creature, area centre), player body assembly and
  idle/walk/jog clip loading moved into
  `setup_player_body(PlayerSetupState&) -> PlayerSetupResult`.
- Camera projection (`viewer/camera_projection.hpp/.cpp`): orbit-eye math,
  cutscene camera override/sample update, scene-radius depth range, combined
  view-projection and the orbit/free-camera matrix builders moved into
  `setup_camera_projection(CameraProjectionState&)` plus
  `camera_orbit_eye`/`camera_build_projection`/`camera_build_view`.
- Cut frames (`viewer/cut_frames.hpp/.cpp`): the `--cut-frames` loop moved
  into `run_cut_frames(CutFramesState&)` (sampling, actor posing, cut camera,
  subtitles/HUD/fades and numbered BMP output).
- Startup bootstrap (`viewer/startup.hpp/.cpp`): save-load / option
  post-processing / CLI validation (`prepare_viewer_run`), plot table and flag
  state (`setup_plot_state`) and LookAt resources + HUD/dialogue typefaces
  (`load_viewer_resources`). 
- Area / cut bootstrap (`viewer/area_setup.hpp/.cpp`): cutscene playback
  loading (`load_cut_playback`), cut player gender lookup, ARE environment +
  navigation loading (`load_area_environment`) and active-party tag resolution
  (`build_active_party`).
- Interactive context field list (`viewer/interactive_context.hpp`): X-macro
  consolidating the 164 reference-bound fields of the shell-built
  `InteractiveContext` (type aliases, struct fields and aggregate initialiser
  now share one list).
- Render backend setup (`viewer/backend_setup.hpp/.cpp`): SDL Vulkan
  window/surface target creation and Vulkan-vs-software backend selection
  moved into `setup_render_backend(BackendSetupState&)`.
- Interactive boot (`viewer/interactive_boot.hpp/.cpp`): cut playback audio
  start + initial voice-trigger scan (`start_cut_voice_session`), door-collider
  attachment and lazy walk-body build (`attach_door_colliders`,
  `ensure_area_walk_body`). Menu art directory / character-folder helpers moved
  to `viewer/startup.cpp`. `dao-area-view.cpp` is 1,614 lines.

**The viewer split is complete.** `dao-area-view.cpp` is now 1,614 lines (from
17,611): every reusable renderer/viewer subsystem lives in a `viewer/` module;
what remains in the tool is CLI parsing/validation, resource/area bootstrap
calls and `run_area_view` wiring (state structs, forwarding lambdas, context
field list and final frame presentation).

## Validation

- `cmake --build native/build` clean.
- `ctest --test-dir native/build` 46/46; `.venv/bin/pytest -q` 485 passed / 17 skipped.
- Interactive smoke on `bhn100ar_castle_cousland` with `--limit 4 --frames 3`
  exits 0, loads 150 material batches, 4 live NPC bodies and the player body.
