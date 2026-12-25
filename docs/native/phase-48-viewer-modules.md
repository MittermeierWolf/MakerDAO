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
  LookAt simulation runtime and cut weapon spawner. `dao-area-view.cpp` is now
  8,600 lines. Area loading/entity setup and the interactive event loop still
  live in `run_area_view`; the event loop needs a state-owned `ViewerSession`
  rewrite (local declarations/lambdas become member fields/methods) rather than
  another mechanical move, and is the remaining step.

## Validation

- `cmake --build native/build` clean.
- `ctest --test-dir native/build` 44/44; `.venv/bin/pytest -q` 478 passed / 17 skipped.
- Interactive smoke on `bhn100ar_castle_cousland` with `--limit 4 --frames 3`
  exits 0, loads 150 material batches, 4 live NPC bodies and the player body.
