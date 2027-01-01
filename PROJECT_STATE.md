# Project State

## Handoff (read first)

Native C++20 reimplementation of *Dragon Age: Origins Ultimate Edition* (Linux x86_64
first; Windows later). Python (`src/dao_port/`) is the reverse-engineering and
validation oracle only; behaviour and canonical digests must match between both.

The port is playable end to end for the early game: animated retail title menu
(phase 128: live cloud/parallax/fog/embers/blood-drop/logo-sweep/hover/intro
layers, EA/BioWare boot movies, main theme + GUI sounds) -> choose
origin -> loading screen -> area with textured actors -> walk with Jolt collision
and navigation -> talk with replies, hover names, RMB interaction, subtitles and
dialogue line cuts -> area transitions -> pause/save/load/exit menu. New-game
intro cuts (`game_intro.cut`, origin cuts, Human Noble opening conversation chain)
play in the loaded area. Trigger scripts that call `BeginConversation` start the
placed speaker's dialogue, and script-driven followers join the active party and
follow the hero in the area (`PlotState.followers`). Saves are portable under
`<repo>/saves`.

Recent milestone (phases 89–126): runtime script state, template health and
hostility, formation tables and controlled-member switching (`F1`–`F4`),
nav-pathed former-hero following, provisional melee targeting/contact combat,
the Highever larder cook/servant/dog-sniff hooks, state-clip door animation,
persistent dead-rat hiding, the Options menu GUI (shipped `optionsmenu.gfx`
art, five tabs, DAO defaults + `DragonAge.ini` persistence, controls/key
binding UI) reachable from both the Esc pause menu and the main menu, the main
menu update (mouse hover/click on title rows, 16:9 full-window presentation,
display-refresh frame pacing, shared logical-coordinate Options/save overlays),
live Video resolution/full-screen apply in both hosts with resolution-scaled
UI/HUD typefaces, the 4K menu pass (cached Options chrome, no Options repaint
on mouse motion, FreeType Options labels, scaled Journal typography and
native 4K main-title bake), and the resolution-change stability/stutter pass
(robust Vulkan swapchain acquire/recreate semantics with no per-frame recreate
on persistent SUBOPTIMAL, no double pre-loop acquire, texture-generation
descriptor invalidation on overlay resize, target resize before acquire,
desktop-fullscreen no-toggle apply, menu hover-pick skip, cached 2x pause
chrome/buttons, and Options menu state resync after live resolution changes),
the look-parity post chain (HDR RGBA16F scene + MSAA resolve, bloom
mask/Gaussian/composite, calibrated display curve, live Video Gamma /
Framebuffer effects / AA wiring in the viewer; phase 107), and the additive
particle card blend fix matching the original `vfx0_addv.psh` (white-square
light artifacts; phase 108), and the main in-game HUD (baked `portraits.gfx` /
`navbar.gfx` / `minimap.gfx` art, party portraits with health/mana/stamina
arcs and click/F-key selection, nine-button localized menu bar with tooltips,
derived head-shot snapshots, ARL-nav-grid minimap with zoom button/facing
wedge/area label; phase 109), and combat equipment plus attack/death
animations (phase 113: equipped main/offhand weapon meshes from the UTC
`Equip_ItemList` attached to the `Prop01`/`Prop02` skeleton sockets for the
hero, followers and area creatures, `bitm_base.gda` weapon-set selection
OW/WS/TW/DW/Bow/Cbow/Staff, one-shot attack swings and death falls from the
shipped `.anb` trees with crossfades), and hostile AI aggro/nav chase plus
attack facing (phase 114: 22 m perception, nav-grid A* pathing, combat
movement walk/run clips and enemy orientation toward the controlled character),
and follower reach auto-attacks sharing the melee damage/death path (phase 115),
and a combat-ready stance holding drawn weapons in the hand sockets while the
party or hostile is engaged (phase 116), upper-body `bdmg` hit reactions
from the appearance overlay tree on non-lethal damage (phase 117), and
attack-impact timing from `.evt` event id 1 with matching native/Python
readers and parity check (phase 118). Phase 119's strict physics-ray
line-of-sight gates were reverted in phase 120 after leaving larder rats
standing still; aggro/stance/melee/follower targeting are back to
distance-based behavior (appearance heights kept for future work). Phase 121
switched hover/click picking to each actor's model AABB + active/dead
exclusion, anchored nameplates to real bounds, and initialized `actor_active`
from the ARE/save `Active` flag so hidden rats stay invisible until
activated. Phase 122 fixed the partial-channel `bdmg` hit reaction T-pose by
layering overlay channels onto the locomotion pose, and added
direct-steering/stuck fallbacks so active hostiles cannot freeze when their
nav route is missing or blocked. Phase 123 resolves weapon sockets from
bitm_base/weaponparts.gda, plays the tree's enter/exit draw-sheathe clips with
their Equip/Unequip .evt events switching back/hip <-> hand nodes, and keeps
drawn weapons gripped by the ready/attack finger pose. Phase 124 makes
draw/sheath full-body actions stationary (matching `DropWalk`), and seeds
combat movement from `apr_base` `Game_CombatSpeed`/`Game_CombatStrafeSpeed`
(4.66 / 3.5 m/s for humans vs 1.54 / 6.0 exploration) with matching clip
rates (1.287 / 1.75). Phase 125 cancels the controlled attack on movement
input with a short crossfade (dropping unlanded impacts), retains a 3 s
target lock and strafes/circles the locked target while facing it using the
six `combat_movement.anb` directional clips and personal-space range from
`apr_base` 10066. Phase 126 adds damage-triggered auto-retaliation: when a
hostile hits the controlled character without a click order, the attacker is
auto-targeted (5 s recent-attacker window, next attacker on death) and
fought through the normal attack order/approach/swing path, with movement
suppressing auto-retaliation until the next hit.
`521 passed, 20 skipped` Python tests; 54/54 ctest (adds `inventory-menu`, phase 135).
The larder dog quest now completes end to end (phase 111): cook agreement
moves the servants through the scripted command queue and chore animations,
the pantry door locks, the dog-name popup runs through `sp_module` event 76
and `SetName`, the dog joins as follower, and the rats activate for the
scripted fight. Combat equipment and attack/death animations are in place
(phase 113); engine combat formulas and hostile AI are the next open gameplay
work. The shipped script chain, popup/event conventions, VM gaps, and
implementation checklist are documented in
`docs/native/phase-110-larder-dog-quest-findings.md`,
`docs/reverse-engineering/phase-110-larder-dog-quest-script-chain.md`,
`docs/native/phase-111-larder-dog-quest-completion.md`,
`docs/native/phase-112-gilmore-trigger-and-leave.md`,
`docs/native/phase-113-combat-equipment-animations.md`,
`docs/native/phase-114-hostile-ai-chase.md`,
`docs/native/phase-115-follower-auto-attack.md`,
`docs/native/phase-116-combat-ready-stance.md`,
`docs/native/phase-117-hit-reaction-overlay.md`,
`docs/native/phase-118-attack-impact-timing.md`,
`docs/native/phase-119-line-of-sight.md`,
`docs/native/phase-120-larder-rat-aggro-regression.md`,
`docs/native/phase-121-hover-targeting-and-creature-visibility.md`,
`docs/native/phase-122-hit-reaction-overlay-and-chase-fallback.md`,
`docs/native/phase-123-weapon-sheathe-and-grip.md`,
`docs/native/phase-124-stationary-draw-and-combat-speed.md`,
`docs/native/phase-125-attack-cancel-and-target-lock.md`,
`docs/native/phase-126-auto-retaliation.md` and
`docs/reverse-engineering/phase-113-combat-equipment-animations.md`,
`docs/reverse-engineering/phase-114-hostile-ai-chase.md`,
`docs/reverse-engineering/phase-117-hit-reaction-overlay.md`,
`docs/reverse-engineering/phase-118-attack-impact-timing.md`,
`docs/reverse-engineering/phase-119-line-of-sight.md`,
`docs/reverse-engineering/phase-121-hover-targeting-and-creature-visibility.md`,
`docs/reverse-engineering/phase-122-partial-overlay-and-chase-fallback.md`,
`docs/reverse-engineering/phase-123-weapon-sheathe-and-grip.md`,
`docs/reverse-engineering/phase-124-stationary-draw-and-combat-speed.md`,
`docs/reverse-engineering/phase-125-attack-cancel-and-target-lock.md`,
`docs/reverse-engineering/phase-126-auto-retaliation.md`
(one-shot start gate
`DestroyObject`, removed-companion body cleanup, door action-result states;
gameplay weapons, attack/death clips, hostile chase, follower swings,
drawn/ready stance, hit reactions, impact timing and creature picking /
active visibility).

Completed phase narratives and the full historical state were moved to
`docs/history/project-state-archive-2026-12-25.md`; phase details remain in
`docs/native/phase-*.md` and `docs/reverse-engineering/phase-*.md`.

## Current numbers (verified 2026-12-27 after phase 101)

- Build: `cmake --build native/build -j 8` clean; `ctest --test-dir native/build --output-on-failure`: 54/54 (~0.9 s, includes `title-screen`, `journal-menu`, `inventory-menu`, `options-menu`, `party-formation`, `script-runner`; phase 135).
- Frame time (2026-12-27, phase 100): 1920x1080 Vulkan present ~7.5–8.5 ms/frame (vsync-limited ~120–133 fps) in `bhn100ar_castle_cousland` intro cut and `den360ar_slaver_compound` walking; host work ~1 ms walking (tavern) and ~2 ms walking (41 actors) after caching animation channel maps/inverse bind poses, removing the duplicate cut-body setup and per-item character lighting, and reusing dynamic HUD GPU buffers. Details `docs/native/phase-100-host-frame-time.md`.
- Lighting (2026-12-27, phase 101): level and character draws now run the original Static1/Ch1 per-pixel model — room `_ll` point lights with exact `cos²(0.5π·d/reach)` falloff, per-room ambient, baked lightmap RGB + alpha-masked static lights, `.mao` normal maps (DXT5nm) and specular masks, Blinn specular with `mml_vFalloffParams`, display gamma/grade, ARL `AtmoData` fog, and `_lc` character lighting with room fill. Batches split per (material, room, lightmap atlas) with shared `MaterialResources`; Vulkan texture descriptors grew to five samplers; `bhn100ar` cold load ~5.8 s / ~1.33 GB RSS for 191 materials; 1080p present remains vsync-bound (~8 ms) and steady-state `DAO_DRAW_PROFILE` host draw is static ~0.25 ms / actor ~0.51 ms in `den360ar_slaver_compound`. Details `docs/native/phase-101-lighting-parity.md`.
- Python oracle: `.venv/bin/pytest -q`: 521 passed, 20 skipped (~6 s; phase 135).
- Main HUD (2026-12-28, phase 109): `hud profile: draw_hud 0.03 ms` average per
  frame in `arl100ar_redcliffe_village` 1920x1080 walk (130 frames, dummy SDL);
  static HUD quad rebuilds only on state-signature changes, minimap fan/wedge
  ~100 vertices/frame, baked art loaded once. Minimap map for the 299x276
  `hrt201d` grid is 694x648 RGBA; `arl100ar_redcliffe_village` 1012x1062 grid
  is 2120x2220 (~18.8 MB). Details `docs/native/phase-109-main-hud.md`.
- CI: `.github/workflows/ci.yml` runs two jobs on Ubuntu:
  `linux-release` (Python 3.10: Ninja Release build of all native targets,
  ctest 44/44, `pytest` 474 passed / 21 skipped without the retail installation)
  and `sanitizers` (Clang with `DAO_SANITIZERS=ON DAO_FUZZERS=ON`: build,
  ctest 52/52 including the 8 fuzz smoke cases). Dependencies: SDL2, FreeType,
  Vulkan/glslc, FFmpeg and `libclang-rt-dev`; GPU tests skip cleanly without a
  device. The repository is SHA-256 (`extensions.objectFormat=sha256`), so
  `.github/workflows/ci.yml` uses `actions/checkout@v7` (v6.0.3+ is required
  for 64-hex commits); details `docs/native/phase-57-ci-sha256-checkout.md`.
- Sanitizers/fuzzers: `-DDAO_SANITIZERS=ON` enables ASan + UBSan (Jolt RTTI is
  enabled for UBSan `vptr`); `-DDAO_FUZZERS=ON` requires Clang and builds
  coverage-instrumented `dao_fuzz_core` plus `fuzz_container`, `fuzz_gff3`,
  `fuzz_gff4`, `fuzz_mesh`, `fuzz_phy`, `fuzz_opf`, `fuzz_dds`, `fuzz_ncs`.
  Verified: GCC sanitizer ctest 44/44, Clang fuzz build ctest 52/52,
  1,000-run smoke on every fuzzer with no sanitizer findings. Details:
  `docs/native/phase-49-sanitizers-and-fuzzers.md`.
- CMake helpers: `dao_add_tool`/`dao_add_test` define all tools/tests with
  include dirs and `dao_enable_warnings` (`native/CMakeLists.txt` 729 → 436
  lines); build is warning-free, ctest 45/45. Details:
  `docs/native/phase-52-cmake-helpers.md`.
- Formatters/linters: `.clang-format` (Google, 100 cols), ruff config in
  `pyproject.toml` (clean on existing tree), incremental mypy config (65 files
  checked, 23 legacy module overrides), `.pre-commit-config.yaml`
  (clang-format v23.1.8, ruff v0.17.8, local mypy). Existing files were not
  mass-reformatted. Details: `docs/native/phase-53-formatters.md` / `docs/development.md`.
- Shared native test harness: `native/tests/test_support.hpp` supplies
  `CHECK`, `CHECK_MSG`, `CHECK_TEXT`, `CHECK_NEAR`, `CHECK_NEAR_MSG` and
  `dao::test::run`; all 45 tests use it with standardized `FAIL <suite>: ...`
  output, case lists, and clean skip handling. Build warning-free, ctest 45/45.
  Details: `docs/native/phase-54-test-support.md`.
- Parallel Python sweeps: all 6 `slow` parity sweeps (`area_collision_scan`,
  `phy_scan`, `gff4_structure`, `gff4_values`, `area_templates`,
  `resource_index`) accept `--workers` (default `min(8, cpu)`); full parity
  passes with 216 / 19,451 / 29,767 / 29,767 / 6,473 / 309,667 matched rows.
  Sequential vs parallel output diffed identical on the full install where
  applicable. Details: `docs/native/phase-55-parallel-sweeps.md`.
- Minor cleanups (phase 56): origin names/areas/placeholders/`.mop` are read
  from `background_names.gda`, `background_defaults.gda`, `singleplayer.cif`
  and `chargenmorphcfg.xml` (`dao::content::load_origin_choices`); Dalish Elf /
  City Elf areas are corrected (`bed100ar_forest_clearing`,
  `bec110ar_players_house`); the Portuguese doc path is fixed; the derived
  reference BMP is removed and `render_scene.py` captures a local reference
  via `--write-reference`; milestone tags are documented in
  `docs/milestones.md`. Native ctest 46/46. Details:
  `docs/native/phase-56-cleanups.md`, facts in
  `docs/reverse-engineering/phase-56-origin-tables.md`.
- Parity harnesses: `native/tools/parity_common.py` defines the shared `TOTAL`
  oracle/native count contract (`oracle == native`, zero mismatched/only/errors);
  all 45 `compare_*.py` checks are listed in `native/parity_manifest.json` and
  run by `native/tools/parity.py` (harness mode emits `TOTAL`, paired mode
  compares ordered emitter/native stdout and prints totals). 41 checks
  validated locally (including 309,667 resource-index rows, 29,767 GFF4 rows,
  9,870 RML layouts, 6,473 templates, 253 scripts, 811 TLK files; 2 slow full
  sweeps and 2 optional save checks not run in that pass). Details:
  `docs/native/phase-50-parity-harnesses.md`; open mismatches are tracked in
  `docs/divergences.md`.
- Platform layer: `dao::platform` (`native/include/dao/platform/platform.hpp`,
  `native/src/platform/platform.cpp`) owns self path (`/proc/self/exe` vs
  `GetModuleFileNameW`), user/home/path expansion, wide-path `open_file`,
  process id, env helpers and `local_time`. All previous `/proc/self/exe`
  readers, `HOME`-only expansions, `fopen(path.c_str())` writes, `localtime_r`,
  test `getpid`/`setenv` call sites now use it; Windows branches are present
  and source-reviewed, not yet compiled on MSVC. Details:
  `docs/native/phase-51-platform-layer.md`.
- VM parity: 253/253 scripts walk to declared length; `compare_script_run`
  253/253 matched, 0 mismatched/errors after phase 87.
- `compare_plot_table`: 1,193/1,193 plots, 0 only/mismatch (186 protected V2.2 skipped).
- `compare_savegame`: 4 sampled real saves, 0 mismatches (1,129 / 1,131 / 11,011 / 12,810
  canonical lines, historical count before phase-86 `TRIGGER` lines; phase-86
  spot check on `QuickSave_1`, `AutoSave_1` and `follower_save.das`: 3,864/3,864
  canonical lines, byte-identical patch).
- `compare_saves_discovery`: 23 slots / 25 lines, 0 mismatches.
- `compare_cutscene`: 3,156 cuts / 0 divergences (542 V2.2 skipped);
  `compare_cutplay`: 40 cuts / 0 divergences; `compare_dialog`: 200 / 0;
  `compare_facefx`: 32 pairs / 0.
- Portable save root: `<repo>/saves` (`DAO_SAVES`, `DAO_DOCUMENTS`, `--documents`
  override; `.gitignore` excludes `saves/`, `*.das`, `*.das.met`).
- Load timings (160x90): `bhn100ar_castle_cousland` room load ~683 ms; materials
  ~0.6 s; interactive startup ~2.5 s with `--limit 4`; movie-only `game_intro.cut`
  pass ~867 ms.

## Commands (fish)

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
cmake --build native/build -j 8
.venv/bin/pytest -q
ctest --test-dir native/build --output-on-failure
./native/build/dao-game "$ROOT" --menu native/build/menu/title
```

Windowless frame check:

```fish
SDL_VIDEODRIVER=dummy ./native/build/dao-area-view "$ROOT" --area bhn100ar_castle_cousland \
    --limit 40 --offscreen native/build/scratch/check.bmp --width 1920 --height 1080
```

## Active work — area viewer module split (phase 48)

Goal: keep `native/tools/dao-area-view.cpp` as CLI/area wiring and
`run_area_view` orchestration; reusable viewer subsystems live in
`native/src/viewer/` and compile into `dao-area-view-lib`.

Current status: viewer split complete — `dao-area-view.cpp` is 1,614 lines (down from 17,610).
Moved modules: options/CLI, support/common, audio + Bink movies, LookAt solver,
material/DDS, effects/sky, scene geometry/Accumulator, appearance/face shading,
room layouts/lightmaps, camera, lighting, collision/walk body, triggers, actors/door
bodies, player body, dialogue/talk tables, HUD/cut overlays, input replay, ambient
patterns, cut lookup/face/pose/LookAt runtime/weapon spawning (including
`CutFaceResolver`, `CutPoseBinder`, `CutLookAtRuntime`, `spawn_cut_weapons`),
the 1,588-line interactive event loop (`viewer/interactive_loop.hpp` template over
an `InteractiveContext` of reference fields bound inside `run_area_view`),
still-frame presentation (`viewer/still_frame.hpp/.cpp`), cut role-setup
(`viewer/cut_roles.hpp/.cpp`), area/placed-entity loading
(`viewer/area_load.hpp/.cpp`), save snapshot construction and runtime
`--save-out` writing (`viewer/save_snapshot.hpp/.cpp`), the dialogue line-cut
lifecycle (`viewer/dialogue_cut.hpp/.cpp`), dialogue camera framing
(`viewer/dialogue_camera.hpp/.cpp`), pause-menu save/load wiring
(`viewer/menu_save_ops.hpp/.cpp`, including pause-menu activation),
dialogue session wiring (`viewer/dialogue_session_ops.hpp/.cpp`), and UI
overlay/input wiring (`viewer/ui_wiring.hpp/.cpp`), placed-creature
appearance binding (`viewer/actor_binding.hpp/.cpp`), prop/placeable
binding (`viewer/prop_binding.hpp/.cpp`), room/effect/sky assembly
(`viewer/room_assembly.hpp/.cpp`), diagnostic queries
(`viewer/area_queries.hpp/.cpp`), the scene draw pass
(`viewer/scene_draw.hpp/.cpp`), material batch loading
(`viewer/material_loading.hpp/.cpp`), camera framing
(`viewer/camera_framing.hpp/.cpp`), player setup
(`viewer/player_setup.hpp/.cpp`), and camera projection
(`viewer/camera_projection.hpp/.cpp`), cut frames
(`viewer/cut_frames.hpp/.cpp`), startup bootstrap
(`viewer/startup.hpp/.cpp`), area/cut bootstrap
(`viewer/area_setup.hpp/.cpp`), interactive context field list
(`viewer/interactive_context.hpp`), backend setup
(`viewer/backend_setup.hpp/.cpp`), and interactive boot
(`viewer/interactive_boot.hpp/.cpp`).

The viewer split is complete: only CLI bootstrap, state wiring and final frame
presentation remain in `run_area_view`. Details:
`docs/native/phase-48-viewer-modules.md`. Validation after the latest move:
clean build, ctest 46/46, pytest 485/17, still/cut render and interactive smokes
(walk/fly toggle) exit 0.

Guardrail work phases 49–56 (CI, sanitizers/fuzzers, parity totals + runner,
divergence ledger, platform layer, CMake tool/test helpers, formatter/linter
configs, shared native test support, parallel Python sweeps, origin data from
the shipped tables, reference-frame policy and milestone tags) is complete and
documented in the phase files below.

Other active game tracks are complete for their recorded scope (phase 44/47
cutscenes and intro chain, phase 45 save reader/writer and portable saves, phase 46
pause menu) and remain documented in the phase files.

- Journal UI: phase 72 built the screen; phase 73 added aged parchment/blood
  pages, live plot-script hooks + dialogue conversation recording, new-game
  Father's Task/conversation history (session state v2), localized codex
  category labels/counters, resRef sorting with one global index, DLC codex
  roster placeholders, collapsible category banners and starting Controls
  tutorials (Highever 126, Duncan 169, Howe 176, Controls 284/290/297 match
  the original). Phase 74 added full-height moving scrollbars from the
  journal.gfx Scrollbar/Slider sprites and disabled Make Active styling.
  Phase 75 added the Downloadable Content tab data model/metadata from the
  localized content manifests; phase 76 reformatted it to match the retail
  `downloadble.jpeg` screen: Active Content list sourced from the 19
  AddInItems in ascending priority/UID order with compact 18 px rows and a
  dark olive/white selection band, and the OfferDetails reading pane with a
  132x132 per-DLC DDS thumbnail, title, red Enabled status, Created by /
  Release date dividers, Information body with hanging-indent `*` bullets, and
  right scrollbar. Catalog `ContentItem` carries image/publisher/date fields
  with Python/native parity. Phase 77 added rich-text parsing/rendering:
  `<emp>`/`<b>`/`<title>`/`<bodytitle>` bold, `<desc>`/`<i>`/`<attrib>`/
  `<excerpt>` italic, `<u>` underline, `<center>` centered paragraphs,
  `<summary>` skipped, entities decoded; styled spans preserved through
  wrapping and drawn in generic/codex and PRC descriptions. Phase 78 resolves
  `<FirstName/>`/`<CurrentCharacterName/>`/`<DogName/>` tokens in every
  journal row (hero name, or Player fallback for empty names; dog
  name Dog). Phase 79 widened FontFace to UTF-8/codepoint glyphs (Latin-1,
  Latin Extended-A/B, Greek/Cyrillic, typographic punctuation, Euro), updated
  all software text draw loops (journal, game/save menus, loading, HUD) to
  decode UTF-8, and removed the non-ASCII -> Player fallback.
  Details: `docs/native/phase-73-journal-fidelity.md`,
  `docs/native/phase-74-journal-scrollbar.md`,
  `docs/native/phase-75-journal-content-tab.md`,
  `docs/native/phase-76-journal-content-layout.md`,
  `docs/native/phase-77-journal-rich-text.md`,
  `docs/native/phase-78-journal-tokens.md`,
  `docs/native/phase-79-font-unicode.md`,
  `docs/native/phase-80-journal-updated-markers.md`,
  `docs/native/phase-81-journal-bookback-and-offer-startup.md`,
  `docs/native/phase-82-combined-new-game-pass.md`,
  `docs/native/phase-83-trigger-talk-and-companions.md`,
  `docs/native/phase-84-follower-save-and-transitions.md`,
  `docs/native/phase-85-follower-nav-pathing.md`,
  `docs/native/phase-86-trigger-active-save.md`,
  `docs/native/phase-87-script-team-filters-dialogue.md`,
  `docs/native/phase-88-follower-formation-and-capsule-avoidance.md`,
  `docs/native/phase-89-runtime-script-state.md`,
  `docs/native/phase-90-template-health-module-hostility-queued-talks.md`,
  `docs/native/phase-91-formation-side-and-tables.md`,
  `docs/native/phase-92-active-party-switching.md`,
  `docs/native/phase-93-hero-follow-door-path.md`,
  `docs/native/phase-94-combat-contact.md`,
  `docs/native/phase-95-larder-script-and-combat-click.md`,
  `docs/native/phase-96-rat-idle-door-larder-fixes.md`,
  `docs/native/phase-97-new-game-hostility-door-walk.md`,
  `docs/native/phase-98-cook-flag3-limit-door-gate.md`,
  `docs/native/phase-99-door-animation-and-dead-rats.md`,
  `docs/native/phase-110-larder-dog-quest-findings.md` and
  `docs/reverse-engineering/phase-73-journal-codex-fidelity.md`,
  `docs/reverse-engineering/phase-75-content-offers.md`,
  `docs/reverse-engineering/phase-76-prc-layout.md`,
  `docs/reverse-engineering/phase-77-rich-text.md`,
  `docs/reverse-engineering/phase-78-name-tokens.md`,
  `docs/reverse-engineering/phase-79-font-unicode.md`,
  `docs/reverse-engineering/phase-80-journal-updated-markers.md`,
  `docs/reverse-engineering/phase-81-journal-bookback-and-offer-startup.md`,
  `docs/reverse-engineering/phase-82-loadcutscene-requests.md`,
  `docs/reverse-engineering/phase-83-trigger-talk-and-companions.md`,
  `docs/reverse-engineering/phase-84-follower-save-and-transitions.md`,
  `docs/reverse-engineering/phase-85-follower-nav-pathing.md`,
  `docs/reverse-engineering/phase-86-trigger-active-save.md`,
  `docs/reverse-engineering/phase-87-script-team-filters-dialogue.md`,
  `docs/reverse-engineering/phase-88-follower-formation-and-capsule-avoidance.md`,
  `docs/reverse-engineering/phase-89-runtime-script-state.md`,
  `docs/reverse-engineering/phase-90-template-health-module-hostility-queued-talks.md`,
  `docs/reverse-engineering/phase-91-formation-side-and-tables.md`,
  `docs/reverse-engineering/phase-92-active-party-switching.md`,
  `docs/reverse-engineering/phase-93-hero-follow-door-path.md`,
  `docs/reverse-engineering/phase-94-combat-contact.md`,
  `docs/reverse-engineering/phase-95-larder-script-and-combat-click.md`,
  `docs/reverse-engineering/phase-96-rat-idle-door-larder-fixes.md`,
  `docs/reverse-engineering/phase-97-new-game-hostility-door-walk.md`,
  `docs/reverse-engineering/phase-98-cook-flag3-limit-door-gate.md`,
  `docs/reverse-engineering/phase-99-door-animation-and-dead-rats.md`,
  `docs/reverse-engineering/phase-110-larder-dog-quest-script-chain.md`.

## Latest change — in-game Inventory UI (phase 135)

The HUD menu bar's Inventory button (and the `I` key in walking mode) now opens
a native rebuild of the shipped `inventory.gfx` open-book screen:
`InventoryMenuRenderer`/`InventoryMenuState` (new
`native/include/dao/ui/inventory_menu.hpp`, `native/src/ui/inventory_menu.cpp`)
draw the Equipment page (header, character name bar + arrows, black paper-doll
panel with gold filigree, 7 stat readouts, 11 equipment slots with UTI item
icons from atlas regions, XP bar, padlock) and the Party Inventory page (header,
close X, money pouch/coin, sort picker, 7 category tabs with selected glow,
rows from the UTC `ItemList` with 36x36 `inventory_I4E` icon frames, square gold
`PendingHighlight` roll frame, `xN` stack badges and dividers, capacity fill and
count). Art is baked from the install by `native/tools/bake_inventory_menu.py`
(also run from `bake_menu.py --mode start`): `inventory_base` uses bookback.gfx
frame 25 without its opaque BlackBack layer, the gold filigree frame replaces
the companion-only approval bar, and the previously empty slot/entry highlight
bakes are fixed (slot ring pinned to a visible nested frame; row highlight is
the square `abilities_I34.dds` PendingHighlight). The canvas paints a black
alpha-120 scrim behind the book so the dimmed world and the HUD (nav bar,
portraits, minimap) stay visible around it like the retail screen
(`hide_hud_for_menu` allows Inventory). Behind the sharp HUD/overlay pass the
live scene is blurred like the retail screen: `Backend::set_menu_backdrop_blur`
drives a 25-tap Gaussian in the Vulkan composite shader and a separable box
blur between the software backend's scene and overlay passes.
`render_paperdoll` frames the live skinned pose (or companion body) at ~85%
panel height with a 0.6 rad three-quarter camera, a three-light studio rig
(`world_lit`) and any equipped weapon riding the sheathed skeleton socket (the
sword hilt behind the shoulder). Money comes from the loaded save's party gold,
and the character selector cycles party companions: their UTC template fills
the equipment slots (area-creature-row fallback when no `--party` list exists),
their template TLK name (e.g. `Ser Gilmore`) and live follower paper-doll
render, and every party member's carried `ItemList` joins the shared Party
Inventory list/count. The RE extraction of inventory.gfx's ActionScript now
drives exact details: capacity fill uses the shipped Download_ProgressBar
100-frame strip picked by `round(size/max*100)` (baked
`inventory_capacity_frame_00..99`) with the gfx gold count text, money follows
ItemUtils' 100-copper/silver/gold denomination format with natural-size inline
coin icons, stack counts use BodyFont 12, and hover/click/keyboard actions play
the menu rollover/button sounds. Rows and equipped slots also show the retail
floating item tooltip after the 0.2 s DisplayTooltip delay: tooltips.gfx
TooltipBackground 9-slice, header "Name (MaterialType)" in 14 px gold,
separator, base item name + long material type from bitm_base/materialtypes/
materialrules through the talk table (e.g. "Red Steel (Tier 5)", "Rough Hide
(Tier 1)"); equippables also carry WeaponHandedness and ItemUtils'
ItemStatsList lines computed from itemstats.gda base values times
materialrules multipliers with itemstatdefines TLK labels/precision and
<powervalue/>/<percent/> substitution (e.g. Ceremonial Armor Red Steel: Armor
11.25, Fatigue 16.80%; Oathkeeper Steel: Damage 8.40, Critical chance 2.40%,
Armor penetration 2.60, Strength modifier 1.00); requirements lines from
bitm_base ReqProp1/2 + vals plus materialrules ReqProp1Mod (Ceremonial Armor
"Requires: 32 Strength", Oathkeeper "Requires: 15 Strength"),
WeaponHandedness includes Main hand for heavy one-hand weapons, and
ShowMaterial-gated material suffix/line plus Damaged/Irremovable/Indestructible
red flag lines; properties from the shipped itemprps.gda (engine table 107 via
m2da_base.gda) render itemprps TLK text with power*Float0/Float1 scaling in
green/red (Ceremonial Armor "-3 armor" / "+10 mental resistance", Oathkeeper
"+1.5 armor penetration" / "+10% to healing effects received"), plus rune
base-item notes; non-equippables fall back to header + UTI Description.
Follower approval VM routines (AdjustFollowerApproval/GetFollowerApproval/
SetFollowerApprovalEnabled/SetFollowerApprovalDescription) drive GameState
per-tag approval maps, and the ApprovalBar renders for companions in that
table with its baked bar/marker and TOP/BOTTOM multiline tooltip (0.2 s
delay). Party approval field 16275 {16276 id, 16277 rating, 16297 desc
TlkString} is parsed/written by both savegame readers/writers (schema template
added, patch or rebuild when absent; canonical APPROVAL lines; native/Python
byte identity), seeded from loaded saves by object_id -> follower tag, and
synced from script_state in runtime saves; VM routines covered by native and
Python synthetic NCS tests. Saves without approval entries (old port saves)
seed companion defaults on load/runtime save: Dog +100 Friendly (371489) and
other `gen00fl_*` henchmen 0 Neutral (371487), matching retail initial values;
verified Dog bar + tooltip on Hero3 Slot_2. Close,
capacity bar and category tabs show their simple floating tooltips
(LOC_CLOSE/LOC_CAPACITY/LOC_CATEGORY_* through the talk table) with the retail
TOP/BOTTOM anchor, 0.2 s delay and fixed 72 px TooltipBackground. Lists longer
than 11 rows show the retail SharedLibrary.Scrollbar (baked arrow glow/thumb/
tiled shaft, viewport-height geometry, arrow clicks +/-10% rows, track jump and
thumb drag with grab offset, hidden when the range is empty). Mouse
hover/click + keyboard drive tabs,
selection, scrolling, sort cycling, slots, padlock and close (logs `inventory:
opened character='...' items=N characters=M`, `menu: inventory closed`). New hermetic test
`inventory-menu` covers state sort/filter/selection/scroll and hit geometry.
Details and open gaps (stats come from runtime defaults, armor/defense/attack/
damage 0 until the stat system exists; placeholder hero appearance/menu pose;
tooltip rune-slot lines, requirement failure colouring / Arcane Warrior
substitution and dual-wield-master check, plus XP/stat tooltips; pixel-smooth
list scrolling (integer row scroll now);
companion approval bar (VM stubs return 0); per-character item split; item
actions):
`docs/native/phase-135-inventory-ui.md`,
`docs/reverse-engineering/phase-135-inventory-ui.md`.

## Earlier change — animated title screen, boot intro and menu audio (phase 128)

The game shell now renders `startmenu2.gfx` live instead of a static baked
frame: clouds drift (Cloud1/Cloud2 multiply shadow), parallax layers, fog,
embers, sword, smoke, logo shine sweep, the morph-shape blood drop (sprite 242
/ 7 `DefineMorphShape` blobs + 393-frame atlas), row hover roll-over with
sparkles, staggered button cascade and black/logo intro fades. The 16:9
background uses uniform scale + vertical crop (no stretch), the logo follows
`Logo_mc` ScaleToScreen MaxScale 1.3 top-right alignment, and all nine logged-in
rows/copyright are present (Login widget intentionally omitted). Presentation
runs on Vulkan (`present_quads` + new `display_multiply.frag` Multiply
pipeline) with a CPU compositor fallback (`dao-title-shot`). Startup plays
`dragon_age_ea_logo.bik` then `dragon_age_main.bik` (BikMovie video + baked DCT
audio PCM) before the title fade-in; `music.fev /main_theme` loops through the
SDL mixer and `glo_gui.fev` supplies rollover/click/start_show sounds. Oracle
gained straight-alpha blending, gradient metadata and tag-46 morph parser.
Details `docs/native/phase-128-animated-title-boot-intro-audio.md`.
Validation: clean build, ctest 53/53 (new `title-screen` test), pytest 519
passed / 20 skipped, `dao-title-shot` 1920×1080 vs retail framing/logo/rows,
oracle/native 1024×768 settled RMSE 0.024, dummy-audio dump non-silent
(peak 21101). Follow-up: Esc during the boot movies now skips to the settled
main menu (window close still exits); Options/tab stalls were removed by
caching the settled backdrop rendered once in the background (the old inline
4K CPU recomposite took 2.47 s per render). Phase 129 then removed the
remaining per-tab frametime spikes: Options is composed as a layered Vulkan
frame (live animated title quads, 20% black veil, tab chrome base, pre-rendered
dynamic widget layer) with all five layers prewarmed into persistent GPU
textures and presented every vsync, so tab clicks are pointer swaps and the
main menu keeps animating at the normal refresh rate; see
`docs/native/phase-129-options-gpu-layers.md`. Phase 130 then closed the
visual gap against the original Game/Controls/Audio/Video/Online screens:
the options renderer now loads the install's `nogard.ttf`/`nogard_text.ttf`
faces (matching GFX `font32`/`font13` advances), bitmap fills are sampled
bilinearly so the stretched panel/tab/control atlases no longer look blocky,
the active tab uses the bright `Down_mc` frame while inactive tab captions get
the shipped 50% dimming, dropdown values are centred at the GFX Picker Text
origin, and the artificial FreeType text shadows are gone; the GFX color
transform reader also retains RGB multipliers/addends for future state work.
Details `docs/native/phase-130-options-menu-fidelity.md`. Validation: clean
build, `ctest 53/53`, `pytest 519 passed / 20 skipped`. Phase 131 fixed the
remaining main-panel frame distortion: `optionsmenu.gfx` defines four
`DefineScale9Grid` tags (tag 78) including the panel sprite 289; the Python
oracle now parses and applies 9-slice scaling (corners keep authored size,
centre stretches), so the 86x103 panel atlas renders as the original square
panel with its small bottom-right ornament instead of a stretched flame
border; a follow-up cancelled the panel texture's negative-x fill mirror
(`orient_panel_sprite()`), placing the bottom tear on the right and the small
curved ornament on the left as in the original. Details
`docs/native/phase-131-gfx-scale9-grid.md`. Phase 132 fixed the blurry in-game and
returned-menu rendering on Wayland: the `VulkanBackend` constructor had created a
1280x720 fallback swapchain before the render size was known, and
`swapchain_extent_stale()` ignored Wayland's undefined `currentExtent`, so the low-res
swapchain was never recreated (the compositor upscaled it to 4K). Swapchains are now created
after `create_targets()` at the real render size, and the stale check compares the
swapchain extent against `width_`/`height_` on Wayland; details
`docs/native/phase-132-vulkan-swapchain-extent.md`. Validation after phase 132: clean
build, `ctest 53/53`, `pytest 521 passed / 20 skipped`.

Phase 133 extended the Options GPU-layer/usability approach to Load Game, Save
Game, Save Name, Exit Confirmation and the Esc pause menu: main-menu Load Game
now has mouse support (hover/click/double-click, Switch Character, Load/Cancel/
Delete) and GPU backdrop/stage overlay, in-game save/load hover and popups use
GPU quads over the cached overlay, pause RollOver animation is split into GPU
plaque/focus/label layers (no full-overlay redraw on hover), and rollover/button
GUI sounds are wired through the title-screen `play_ui_event` path across pause,
Options, save/load and modal buttons. Details:
`docs/native/phase-133-menu-usability-hover-sound.md`. Validation: clean build,
`ctest 53/53`, `pytest 521 passed / 20 skipped`, manual Xvfb XTest main-menu
hover/click run and headless viewer sound logs.

Phase 134 fixed the Save Name popup mouse hitbox and GPU hover outline at
scaled resolutions: `popup_button_at`/`popup_button_rect` wrapped the message
with unscaled `kPopupTextWidth` while the CPU renderer used the scaled width,
so at 4K the hitbox thought the prompt wrapped to two lines and sat lower than
the drawn Save/Cancel buttons; the outline quad now carries its RGB in
`DrawItem.tint` so it renders gold instead of white. Details:
`docs/native/phase-134-popup-hitbox-scale.md`. Validation: 3840x2160 headless
viewer clicks near the top of both Cancel and Save hit correctly, plus
`ctest 53/53`, `pytest 521 passed / 20 skipped`.

## Previous change — audio playback (phase 127)

The viewer now plays live audio through one SDL mixer: ARE ambient emitters
(5,229/5,313 active placed sounds resolved, 98.4 %), `MusicPreset` themes from
`music.fev`, creature idle vocals (dog/house-cat sound sets; 23 `glo_dog` bark
variants), cut-scene type-31 `ActionSound` events, and cut dialogue VO alongside
silent pre-rendered `.bik` movies. Options Audio sliders drive category gains.
Follow-up fixes in the same phase: one random loop variant per emitter (was
starting all variants, overrunning the voice cap and making sewers 4× loud),
room-based wall/floor occlusion for ambient emitters (sewers in bhn100ar rooms
48/55/47/59/58/46/45/51 vs listener room 9 attenuated ×0.06 plus squared 25 m
falloff), intro cut tracks resolved via single-project-event fallback
(`game_intro` → `/DA_intro_v8`, `bed100cs_intro` → `/bed100_intro`), area sound
bed muted only while a full-cut soundtrack plays (ducked 0.80 instead when a
cut has no resolved soundtrack so music/ambience keep playing under VO), and on
Escape skip cut slots stopped and Escape keyup no longer closes the opening
talk.
Combat music: `music.fev` `_c`/`combat` playlists are resolved per area theme
(origin aliases human→denerim, dwarf noble→pro, etc., fallback
`DA_m_miniboss_c`); main theme resolution skips combat leaves; `combat_stance`
crossfades to combat and holds 2.5 s after combat before returning to main.
Dog fixes: interior dog/wardog ambient events now resolve to the matching
`amb_ext_dog_sgl`/`amb_ext_wardog_sgl` event instead of a sibling layer mix,
and dog creature idle refs cover 58 bark/howl/yelp/snarl/growl/grunt/whimper/
whine waves. Dead/inactive creatures (inactive dog placements, killed rats)
stop their idle vocals and source-tagged voices; `amb_ratsqueak_sgl` is
suppressed while the area's rat objects are inactive/dead and dog ambient
emitters are suppressed when the area's dogs are dead/inactive; idle vocals and
ambient one-shots do not fire during cuts (explicit `PlaySoundSet` still
does). Dog cut paths `vo_dog_whine_sad`, `c_cs_wwolf_howl` and `kill_dog` now
resolve via sound-definition aliases/fuzzy/compact leaf matching.
Cut actors now play animation `.evt` sound events (id 20, e.g. the dog's
bark track in `dog00cr_main` line 175: `c_dog.com_cavort__0` three excited
barks at 0.27/2.07/2.90 s; the cut has no VO sample and plays these instead).
Line-175 dialogue cut is verified with `--opening-talk gen00fl_dog --talk-node
175` logging the clip `.evt` and three `cut sound voice ... added` bark voices.
Details: `docs/native/phase-127-audio-playback.md`,
`docs/reverse-engineering/phase-127-fev-events-and-audio.md`.
Validation: clean build, ctest 52/52, `pytest` 517 passed / 20 skipped,
`fev_events` parity 2418/2418 matched (10,511 events / 90,168 waves),
headless audio dumps for `bhn100ar_castle_cousland`,
`den360ar_slaver_compound` and `bhn100cs_intro.cut`, dog emitter resolution
logs, and `bhn100ar` larder combat music switch/switch-back logs.

## Phase 136 — Character Generation UI (first pass)

New Game now opens the native character-creation UI (when chargen art/data load; old
origin picker stays as fallback). Screens: Character Generation (Gender/Race/Class/
Background with shipped race/class compatibility — dwarves cannot be mages, human
warriors/rogues default to Human Noble, Human/Elf mages to Magi), Appearance and Voice
(UI shell: ten slider-group entries, portrait/selector placeholders, editable first name
from background_defaults default-name/surname strrefs, Quick Play), Attributes (5 points,
values from race_base/cla_data adjustments, properties.gda names/descriptions,
modifier=max(0,total-10)), Skills (1 point, abi_base skill chains), Spells/Talents
(2 points, class tree filtered by guitypes required ability, Spells header for
bUsesMana classes), and the Difficulty picker modal (difficulty.gda + TLK names/desc).
Play starts the selected race/background origin via the existing six origin seeds
(elf mage reuses the mage tower seed), choosing `player_placeholder_<race>_{m,f}` for
the selected gender. New `ChargenData` loader + `ChargenMenu` renderer/state, bake tool
(bakes 5 chrome frames + 439 atlas icons), `dao-chargen-shot` diagnostic, hermetic
`chargen-menu` test, and oracle `hidden_chars` bake support. Details and gaps (no 3D
preview; Appearance customisation deferred; combat-training requirement flag, female
morph preset, retail recommended Quick Play build, name-to-save-folder, chargen GDA
parity harness):
`docs/native/phase-136-chargen-ui.md`, `docs/reverse-engineering/phase-136-chargen-ui.md`.
Validation: clean build, ctest 55/55, pytest 524 passed/20 skipped, real-install
`dao-chargen-shot` all screens/selection flow, and a 3840x2160 headless `dao-game`
`--focus NewGameButton --activate --shot` capture.

## Phase 137 — Chargen identity and head-preset carry

Appearance **Preset** now cycles the shipped head presets from `chargenmorphcfg.xml`
(9 per race/gender; mouse selector arrows + Left/Right keys; race/gender switches reset
to the first preset); the chosen `.mop` resource is carried in
`ChargenSelection::morph` and passed as `--player-morph` (fixing the always-male origin
seed morph). New-game launch now also passes `--hero-gender`, `--hero-race`,
`--hero-class` and the new `--hero-name` to the viewer, fixing class-dependent
`gen00pt_class_race_gend` dialogue flags, `hero_class` mana/resource-pool handling and
save snapshot class ids, and showing the chosen character name in HUD/save metadata
instead of the `HeroN` folder. Attributes, learned skills/talents, difficulty and
slider-group customisation remain unwired; details in
`docs/native/phase-137-chargen-identity.md` and
`docs/reverse-engineering/phase-137-chargen-identity.md`. Also passes
`--hero-background` so new-game save `.met` metadata keeps the selected origin id
(was hardcoded 5). Validation: clean build, ctest 55/55, pytest 524 passed/20 skipped,
`dao-chargen-shot` real-install preset cycling (Preset 2/9 HM_CPS_P02.mop), and a
headless `dao-area-view` run with female placeholder + HF_CPS_P02.mop + all hero
identity/background flags.

## Phase 138 — Cutscene player morph fix

Fixed the cutscene "always the same character" bug: viewer `bind_placed_creatures`
(`ActorBindingState::player_morph`) now overrides the `PLAYER` creature body's head
morph with `--player-morph`, so embedded dialogue line cuts and standalone cuts use
the character-creator preset instead of the placeholder `.utc` default head morph.
`dao-game` standalone cut passes now also forward `--player`/`--player-morph`.
Details/verification in `docs/native/phase-138-cutscene-player-morph.md`.

## Phase 139 — Chargen attributes and abilities enter the script runtime

`ChargenSelection` now carries final `attribute_total[1..6]` (base + race/class
adjustments + spent points) and the full starting ability list (4001/4002, race
abilities, class StartingAbility1/2, purchased skills/talents/spells). `dao-game`
passes them as `--hero-property id=total` and `--hero-ability id`; the viewer
seeds `GameState::hero_properties` / `hero_abilities`. The VM now implements
`GetCreatureProperty`/`SetCreatureProperty` (hero properties) and
`HasAbility`/`AddAbility`/`RemoveAbility`; the Python oracle mirrors them, plus
missing stubs for previously native-only routines discovered while running
`script_run` parity (now 253/253). Details in
`docs/native/phase-139-chargen-stats-runtime.md`,
`docs/reverse-engineering/phase-139-chargen-stats-runtime.md`. Validation: clean
build, ctest 55/55, pytest 525 passed/20 skipped, parity script_run 253/253,
headless area-view logging `script: hero profile 6 properties, 4 abilities`.
Still open: difficulty runtime state, save persistence of the profile,
`GetCreatureAttribute`/non-hero stats, appearance sliders/portrait/3D preview.

## Phase 140 — Appearance Voice list and sound-set carry

Appearance **Voice** group (row 9) now lists the real `playersoundsets.gda` voices
for the current race/gender (6 male / 5 female-human in the install) with hover,
click selection and Left/Right cycling; race/gender changes reset to the first voice.
`ChargenSelection::sound_set` is passed as `--hero-sound-set` and lands in the fresh
save's `player.sound_set` (previously always `_wise`), with viewer options and
`SaveSnapshotInput::hero_sound_set` wiring. Details in
`docs/native/phase-140-chargen-voice.md` and
`docs/reverse-engineering/phase-140-chargen-voice.md`. Validation: clean build,
ctest 55/55 (new `appearance-voices` test), pytest 525 passed/20 skipped,
script_run parity 253/253, real-install `dao-chargen-shot` listing 6 voices and
carrying `ss_pc_mhuman_cocky` (screenshots `04_appearance_voice*.png`).
Still open: voice preview button/audio, Portrait and other appearance sliders,
3D preview, difficulty runtime state, save restore of attributes/abilities.

## Phase 141 — Chargen attributes/abilities save persistence

Save model and writers/readers now carry the player's `SavegameCreatureStats`
property list (`SavedPlayer::stats` with index/base/modifier/current) and the
spell/talent/skill ability lists (16305/16306/16307). Fresh new-game saves fill
them from `GameState::hero_properties` and `hero_abilities` split by the
`ability_types` carried from `abi_base.gda AbilityType` (`--hero-ability id:type`);
loading a save restores `hero_properties` (base+modifier) and ability sets with
types into the script runtime (sampled Aedan save loads 25 properties, 9
abilities). Canonical `PLAYERSTAT`/`PLAYERABILITY` lines are appended when
non-empty; fresh save golden sizes/digests and tests were updated. Details/gaps
(port writer currently emits ability lists on player root; patch updates of stats
not yet handled) in `docs/native/phase-141-chargen-save-persistence.md` and
`docs/reverse-engineering/phase-141-chargen-save-persistence.md`. Validation:
clean build, ctest 55/55, pytest 526 passed/20 skipped, compare_savegame
1239/1239 matched + byte-identical patch, script_run 253/253, headless
`--load-save` profile log.

## Phase 142 — Live Appearance portrait

`ChargenMenu::set_portrait` installs a rendered head snapshot into the Appearance
portrait circle (stage rect 669,482 128x128, baked frame/rim preserved).
`dao-game` loads `apr_base.gda`/`VariationTables` once, builds the selected
`player_placeholder_<race>_<m|f>` body with the chosen `.mop` preset and renders
`viewer::render_head_portrait` at 128px only when `race:gender:preset` changes
(no per-frame/hover work); both Vulkan-overlay and CPU/SDL paths share the cache.
`dao-chargen-shot` links the viewer lib conditionally and uses the same path for
real-install captures. New `appearance-portrait` test; ctest 55/55, pytest 526
passed/20 skipped, script_run 253/253; real-install shots show the rendered head
inside the gold circle and a changed portrait on Preset 2. Details/gaps (left-side
full-body 3D preview still absent) in `docs/native/phase-142-chargen-portrait.md`.

## Phase 143 — Voice preview button

Appearance Voice group adds a Test Voice button beneath the list; clicking sets
`ChargenMenu::consume_voice_preview()`, which `dao-game` drains to decode the
selected `ss_pc_*` FSB bank (`decode_soundset_preview`, first MP3/IMA sample) and
play it on the UI channel (`VoiceAudioOutput::play_ui_preview`). Voice-bank
resolution now checks `packages/core/audio/vo/en-us/vo`. `dao-chargen-shot` exercises
the button and decode; real-install output `voice preview pcm frames=57600
peak=20350` for `ss_pc_mhuman_cocky`. New consume-once test in `chargen-menu`;
ctest 55/55, pytest 526 passed/20 skipped. Details/gaps (first bank sample instead of
a mapped TestSoundSet entry; full-body preview/sliders/difficulty still open) in
`docs/native/phase-143-chargen-voice-preview.md`.

## Phase 144 — Full-body chargen preview

`ChargenMenu::set_preview` draws a straight-alpha 340x700 full-body render into the
left dark stage (rect 10,40) on every chargen screen. `dao-game`'s cached
selection-change builder now renders both the 128px portrait and
`viewer::render_paperdoll(parts, 340, 700)` from the chosen
`player_placeholder_<race>_<m|f>` body/preset (same race:gender:preset key; no
per-frame/hover work); `dao-chargen-shot` uses the same path and captures the
preview on all screens. Tests: `appearance-portrait` also checks the preview pixel;
ctest 55/55, pytest 526 passed/20 skipped, script_run 253/253. Real-install shots
show the armored male preview cleanly isolated on the left (all screens) and
unchanged right-side UI. Details/gaps (generic placeholder outfit + static pose)
in `docs/native/phase-144-chargen-body-preview.md`.

## Phase 145 — Portrait group sliders

Appearance group 8 ("Portrait") now renders and handles seven sliders using the
shipped range facts (Look Up/Down -30..30, Turn -45..45, Camera Distance 0.5..0.72,
Move LR -0.036..0.036, Move UD -0.02..0.1, Background 1..20, Expression
0..0.13333) with defaults equal to the shipped `portraits.gda` default row.
`viewer::render_head_portrait` takes `HeadPortraitOptions` (defaults neutral so HUD
output is unchanged) implementing camera orbit/zoom/offset and a circular backdrop;
the background uses a provisional 20-colour palette (`portrait_background_color`).
`dao-game`/`dao-chargen-shot` include the full settings in the cached portrait key,
so slider edits rerender only on change. New `appearance-portrait-sliders` test;
ctest 55/55, pytest 526 passed/20 skipped, script_run 253/253. Real-install shots
`06/07_appearance_portrait_*.bmp` show the seven sliders and a turned portrait over
a slate-blue backdrop at yaw 13/bg 18. Details/RE facts/gaps (provisional backdrop
palette, expression not animated, settings not persisted to HUD/save yet) in
`docs/native/phase-145-chargen-portrait-sliders.md` and
`docs/reverse-engineering/phase-145-portrait-sliders.md`.

## Phase 146 — Portrait settings in saves and HUD

`SavedPortrait` (pitch/yaw/background/expression/distance/horizontal/vertical)
reads save player-character fields 16332..16338, writes them in fresh saves,
patches them in existing saves, and canonicalizes them as `PLAYERPORTRAIT` only
when non-default. Chargen selection exports the Portrait group settings through
`--hero-portrait`, `dao-area-view` restores them on load into a local
`hero_portrait` + interactive context, the HUD party portrait passes them to
`render_head_portrait` (backdrop enabled only when background != 1), and fresh
saves snapshot them from the same source. New Python/native portrait round-trip
and patch tests; save goldens updated (+112 bytes/save). Validation: clean build,
ctest 55/55, pytest 527 passed/20 skipped, compare_savegame 1239/1239 matched +
byte-identical, script_run 253/253, headless `--hero-portrait` logs the parsed
values and loaded Aedan save loads traits as before. Details/facts/gaps in
`docs/native/phase-146-chargen-portrait-save-persistence.md` and
`docs/reverse-engineering/phase-146-portrait-save-persistence.md`.

## Phase 147 — Retail-nested ability lists and stats/list patch updates

Fresh port saves now place spell/talent/skill ability lists (16305/16306/16307)
inside `SavegameCreatureStats` like the retail Aedan save (old port-root saves still
parse through fallback). C++/Python `patch_save_bytes` now rewrite changed player
stats and ability lists; C++ creature-list patch fills empty scalar-list pointers
(0xFFFFFFFF). Goldens refreshed (fresh 2548 bytes; follower 2738->2750; hashes
updated) and new native/Python patch-update tests added. Validation: clean build,
ctest 55/55, pytest 527 passed/20 skipped, compare_savegame 1239/1239 + byte-identical,
script_run 253/253; sampled Aedan save loads 25 properties / 9 abilities and default
portrait. Details in `docs/native/phase-147-nested-ability-lists.md`.

## Phase 148 — Difficulty runtime state

Added `GameState::game_difficulty` (default 1 Normal) and implemented
`GetGameDifficulty` (routine 15) in both native and Python VMs. `ViewerOptions`
accepts `--hero-difficulty 0..3`; `dao-area-view` seeds the script state and logs
non-default values; `dao-game` forwards `ChargenSelection::difficulty_id`.
New Python/native synthetic-call tests; ctest 55/55, pytest 528 passed/20 skipped,
script_run 253/253 PASS. Headless `--hero-difficulty 2` logs `script: game
difficulty 2`, invalid 4 rejected. difficulty.gda facts (patch003.erf 1016 bytes,
sha256 f303597c...c92101d5d84d5eb69b2418df0e40123e547d, rows Casual/Normal/
Hardcore/Nightmare) recorded in `docs/reverse-engineering/phase-148-difficulty.md`;
combat scaling columns remain unmapped (state is script-queryable only). Details in
`docs/native/phase-148-difficulty-runtime.md`.

## Phase 149 — Hair group sliders with live preview

`ChargenData` now parses chargenmorphcfg.xml hair/beard race-gender presets and
hair/brow-stubble/skin/eye colour lists. Appearance group 2 ("Hair") renders real
sliders (Hair, Beard male-only, Hair/Beard Color, Eyebrows -1..3, Stubble male
non-elf 0..15, Eyebrow Color) with "Preset" sentinel defaults; clicking records
choices in `ChargenSelection::hair_sliders` and resets on preset/race/gender change.
`HeadMorphOverrides` + `apply_head_morph_overrides` replace the `_har_` / `_brd_`
mesh slots, hair/brow tints, eyebrow channel and stubble weight bits on the loaded
preset; build_player_body accepts the optional overrides. dao-game/dao-chargen-shot
include the six sliders in the preview cache key and render them; portrait head
materials now include `_brd_` so beards show in the circular portrait. New
`appearance-hair-sliders` test; ctest 55/55, pytest 528 passed/20 skipped,
script_run 253/253. Real-install hair shots `06/07_appearance_hair_*.bmp` show the
changed long white hair + full beard in both previews. Details/facts/gaps (edits
are creator-preview only; not yet in save/in-game body) in
`docs/native/phase-149-chargen-hair-sliders.md` and
`docs/reverse-engineering/phase-149-hair-sliders.md`.

## Phase 150 — Hair overrides carried into the new-game run

`ViewerOptions` parses `--hero-morph hair|beard|hairtint|browtint|eyebrows|stubble`
into `HeadMorphOverrides`; `dao-game` resolves the selected chargen Hair sliders
against the loaded catalogues (empty beard -> `none`, untouched -> `-`/`-2`) and
passes the spec on the viewer launch line. `PlayerSetupState::morph_overrides` feeds
`build_player_body`, so the in-game gameplay body and HUD portrait apply the same
hair/beard/tint/weight overrides as the preview; `dao-area-view` logs
`player morph overrides: ...`. Verification: clean build, ctest 55/55, pytest 528
passed/20 skipped; headless `--hero-morph hm_har_hb1a_0|hm_brd_b5a_0|t3_har_wht|
t1_stb_wht|0|15` logs the overrides and builds 9 meshes/13518 vertices vs 8/12887
without them. Save-persistence fact for next step: retail stores generated morph
inline in player field `SavegamePlayerMorph = 16950` as a 53,270-byte GFF4 `MORP
V0.1` blob (fields 2/23000/23001/23002; see RE phase150). Details/gaps (save/reload
still uses only the preset `.mop`; cutscene role bodies not yet covered) in
`docs/native/phase-150-hair-overrides-in-game.md` and
`docs/reverse-engineering/phase-150-save-player-morph.md`.

## Phase 151 — Fix chargen launch crash (--hero-morph -2 sentinel)

Starting a game after character creation failed because the default
`--hero-morph -|-|-|-|-2|-2` spec was rejected by the eyebrows validator (it
allowed only -1..3 and not the untouched sentinel -2), so dao-area-view exited
before loading the area. The validator now accepts -2..3; new
`viewer-options` native test covers the default spec, explicit spec, `none` beard
removal, and out-of-range rejections. Reproduced the user's
`bhn100ar_castle_cousland` / `HM_CPS_P03.mop` launch headlessly and it now loads.
ctest 56/56, pytest 528 passed/20 skipped. Details in
`docs/native/phase-151-hero-morph-sentinel-fix.md`.

## Phase 152 — Hair-group overrides on cutscene PLAYER body

Cutscene roles build their PLAYER body through `bind_placed_creatures`
(`actor_binding.cpp`), not `setup_player_body`; phase150 wired `--hero-morph` only
into the walking body. `ActorBindingState` now carries `morph_overrides` (set from
`&hero_morph` in dao-area-view) and applies `apply_head_morph_overrides` to the
loaded `.mop` morph for the player-tagged object before live-body tints/facial-hair
fields and geometry are built. Covers dialog player objects, cut-role synthetic
PLAYER bodies and standalone `--cut` passes. Verified headlessly: cut 26080
PLAYER meshes use `hf_har_ha3a_0` without overrides vs `hf_har_hd2a_0` and logged
black hair/brow tints with `--hero-morph`; ctest 56/56, pytest 528 passed/20
skipped. Details in `docs/native/phase-152-cutscene-hair-overrides.md`.

## Phase 153 — Skin group sliders (complexion, tone, makeup, tattoo)

`ChargenData` now parses the skin-group XML catalogues (`skins`,
`eyes/blush/lip_makeup_colors`, `tattoo_colors`, `tattoos`) and provides
`tattoos_for(race, background)` per DAODecomp `BuildTattooList`. Appearance group
1 ("Skin") has real sliders: Skin Complexion, Skin Tone; female-only Blush/Eye
Shadow/Lip Color + Intensity; Tattoo, Tattoo Color, Tattoo Intensity (0.4..1.0).
`ChargenSelection::skin` exports `ChargenSkinSettings`. `HeadMorph`/`FaceShadeInputs`
carry tattoo mask/weights/colour; `HeadMorphOverrides` applies complexion face
diffuse/normal, skin tint, makeup palette colours/opacity components in
`tint_mask_colours`, and tattoo mask/channel/colour/intensity; face baking and
cutscene actors composite the tattoo mask. New `native/tools/chargen_overrides.hpp`
resolves Hair+Skin choices and emits `--hero-morph` (6 tokens, or 18 with skin);
dao-game/dao-chargen-shot use it for preview keys and launch spec so in-game and
cutscene bodies get the Skin overrides too. New `appearance-skin-sliders` test and
extended `viewer-options` test; ctest 56/56, pytest 528 passed/20 skipped.
`dao-chargen-shot` shots `08_appearance_skin_group.bmp` (5 clean male rows) and
`09_appearance_skin_changed.bmp` (complexion 5, tone 6, tattoo 8, color 14,
intensity 1.00; changed skin + pink tattoo visible in portrait and body). Details
and RE facts in `docs/native/phase-153-chargen-skin-sliders.md` and
`docs/reverse-engineering/phase-153-skin-sliders.md`.

## Phase 154 — Skin Tone applies to face/head too

Skin Tone changed exposed body skin but not the head because the face palette
bake uses `mml_vTintMaskColours` slot 8 while `apply_head_morph_overrides` only
updated `morph.skin_tint` (body tint). The override now also reads the selected
`t1_skn_*` palette at `.tnt` field 14006 and writes it into
`morph.tint_mask_colours[8]`. Verified via `dao-chargen-shot` isolated Skin Tone
frame `09_appearance_skin_tone.bmp` (Skin Tone 6): 2,614 strong-diff pixels in the
circular portrait and 905 in the left-preview head crop vs the all-Preset frame,
with the face darkening to match the body. ctest 56/56, pytest 528 passed/20
skipped. Details in `docs/native/phase-154-skin-tone-header-fix.md`.

## Phase 155 — Chargen morph persistence in save field 16950

Save models in both languages now parse `SavegamePlayerMorph = 16950` (player
uint8 list: retail 53,270-byte GFF4 MORP blob preserved verbatim; port chargen
saves carry ASCII envelope `DMORPH1|<preset>|<--hero-morph spec>`). Canonical
line `PLAYERMORPH\t<len>:<fnv1a64>` emitted only when non-empty (Aedan save
1240/1240 matched + byte-identical patch; default fresh save goldens unchanged;
fresh writers add field 16950 conditionally only when blob is present). Fixed C++
generic scalar-list encoder packing for 1/2-byte element widths. `dao-game` builds
the envelope on chargen Play and passes `--hero-morph-blob` to the viewer;
`SaveSnapshotInput::hero_morph_blob` writes it into from-scratch saves.
`parse_hero_morph_spec` is exported from options.hpp; on `--load-save`,
`dao-area-view` decodes `DMORPH1|` blobs into preset + HeadMorphOverrides before
body/cutscene binding (`save morph: preset ..., overrides ...`) and logs opaque
retail MORP blobs without decoding yet. Verification: ctest 56/56, pytest 529
passed/20 skipped, compare_savegame 1240/1240; new morph-blob round-trip tests in
both languages; end-to-end reload of a custom blob save applied hair/skin
overrides and built the body with 13,006 vertices vs 13,809 without overrides.
Details in `docs/native/phase-155-chargen-morph-save-persistence.md` and
`docs/reverse-engineering/phase-155-savegame-player-morph-encoding.md`.

## Phase 156 — Decode retail embedded MORP save blobs on load

`read_head_morph`'s document parser is factored into
`parse_head_morph_document`; new `read_head_morph_blob(bytes, source)` decodes
raw GFF4 morph documents (retail save 16950 MORP V0.1). `dao-area-view` on
`--load-save` decodes non-`DMORPH1` GFF blobs and stores the resulting `HeadMorph`
in `saved_morph`, threaded into `PlayerSetupState`/`build_player_body` and
`ActorBindingState` so both the walking body and cutscene PLAYER body use the
save's final meshes/textures/tints/facial-hair/tattoo instead of the preset.
Retail Aedan save load logs `save morph: embedded MORP blob 53270 bytes decoded
(4 meshes, face=uh_hed_dwfa_0d hair=t3_har_dbr skin=t1_skn_001 eye=t3_eye_grn)`.
ctest 56/56, pytest 529 passed/20 skipped, compare_savegame 1240/1240 + byte
identical patch. Details in `docs/native/phase-156-retail-morph-blob-decode.md`.

## Phase 157 — Head morph targets + Eyes-group sliders

Preset `23018` model weights are parsed into `HeadMorph` and applied to render
vertices with the engine's material-matched, duplicate-seam-aligned
`weight*(target-base)` delta blending; applied to walking bodies, portraits and
cutscene PLAYER bodies (`morph targets:` debug log). Eyes group now has Eye Shape
(0..4), Eye Spacing/Height/Size (-1..1 scaled via GUIPaperdoll race/gender slider
scales) and Eye Color rows wired to morph weight / tint overrides; `--hero-morph`
extends to 25 tokens (6 hair + 12 skin + 7 eyes) and save `DMORPH1` envelopes
persist them. Verified real-install chargen shots (`eye sliders: shape=4
spacing=-1.00 height=1.00 size=1.00 color=10`), headless default/25-token save
reloads (weights 24→32, head applied 18→19, eye mesh 5→6), ctest 56/56, pytest
529/20 skipped. Details in
`docs/native/phase-157-chargen-morph-targets-eyes.md` and
`docs/reverse-engineering/phase-157-morph-target-sliders.md`.

## Phase 158 — Nose-group shape sliders

Appearance group 4 (`Nose`) now has nine rows (Nose Shape 0..6/4/5 by
race/gender, Bridge Depth/Width, Nose Height/Depth, Tip Width, Nose Size, Tip
Depth, Nostril Width) wired to face-mesh morph-target weight overrides using
GUIPaperdoll ids 22..29 scale tables and nose-shape tables; `--hero-morph`
extends to 35 tokens (6 hair + 12 skin + 7 eyes + 10 nose) and save `DMORPH1`
envelopes persist them. Verified real-install chargen shots (`nose sliders:
shape=6 bridge_depth=-1.00 ... nostril=1.00`), headless 35-token save reload
(applied weights 18→21, max delta 0.26194), ctest 56/56. Details in
`docs/native/phase-158-chargen-nose-sliders.md` and
`docs/reverse-engineering/phase-158-nose-sliders.md`.

## Phase 159 — Mouth-group shape sliders

Appearance group 5 (`Mouth`) now has four rows (Mouth Height, Lip Size, Mouth
Width, Overbite / Underbite) wired to face morph-target weight overrides using
GUIPaperdoll ids 0..3 scale tables; `--hero-morph` extends to 39 tokens
(35 + 4 mouth weights) and save `DMORPH1` envelopes persist them. Verified
real-install chargen shots (`mouth sliders: height=1.00 lip_size=-1.00
width=1.00 overbite=-1.00`), ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-159-chargen-mouth-sliders.md` and
`docs/reverse-engineering/phase-159-mouth-sliders.md`.

## Phase 160 — Jaw/Cheeks-group shape sliders

Appearance group 6 (`Jaw / Cheeks`) now has eleven rows (Cheekbone Depth/Width,
Cheek Shallow / Full 0..1 inverted, Cheekbone Height, Cheek Width 0..1, Brow
Depth/Height, Chin Height/Depth/Width, Jaw Width) wired to face morph-target
overrides using GUIPaperdoll ids 11..21 scale tables; `--hero-morph` extends to
50 tokens (39 + 11 jaw weights) and save `DMORPH1` envelopes persist them.
Verified real-install chargen shots (`jaw sliders: ... jaw_width=1.00`) and
vision-intact face/portrait; ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-160-chargen-jaw-sliders.md` and
`docs/reverse-engineering/phase-160-jaw-sliders.md`.

## Phase 161 — Neck / Ears-group sliders (all Appearance groups functional)

Appearance group 7 (`Neck / Ears`) now has Ear Height, Ear Size (unsigned
GUIPaperdoll id32 mapping) and Neck Thickness rows wired to face morph pairs
`UH_EAR_01/06`, `UH_EAR_05/03`, `UH_NEC_02/03`; `--hero-morph` extends to 53
tokens (50 + 3 neck/ear weights), and save `DMORPH1` envelopes persist/reload
them. All ten Appearance groups now have functional controls. Verified
real-install chargen shots (`neck/ears sliders: ear_height=1.00 ear_size=-1.00
neck_thickness=1.00`), 53-token save reload log (`save morph: preset ...`),
ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-161-chargen-neck-sliders.md` and
`docs/reverse-engineering/phase-161-neck-sliders.md`.

## Phase 162 — Chargen live animated, rotatable 3D preview

The character creator's left full-body preview is now a live posed render:
`dao-game` keeps a persistent chargen `PlayerBody`, loads `mh_m.p.ani` via
`load_player_idle_clip`, advances `advance_animation(dt,false,false)` every
Chargen frame and renders via `render_paperdoll(..., camera_yaw)`. Left-drag in
the stage rect (x10..350, y40..740) orbits the preview (`yaw += dx*0.008`).
Body rebuilds only on appearance-key changes (portrait-only slider changes keep
the body/idle animation alive). GPU menu path uploads a dedicated 340x700
preview texture quad between the base and cached overlay quads, so animation
does not re-rasterise the UI overlay; CPU fallback recomposes per frame.
`dao-chargen-shot` loads idle pose (0.35 s default, env yaw/time overrides).
Verified: idle pose vs rotated yaw 0.6 frames via vision, 46,840 pixels changed
between preview times 0.35 and 0.7, ~4.8 ms per 340x700 render, ctest 56/56,
pytest 529/20 skipped. Details in
`docs/native/phase-162-chargen-live-animated-preview.md`.

## Phase 163 — Fix missing female body in chargen preview

`render_paperdoll` forced `alpha_test=true` on every part; female light armor
`PF_ARM_LGTa` (`Character.mat`) has an all-zero-alpha diffuse atlas despite being
opaque, so the software preview discarded the whole torso/arms mesh while
Vulkan gameplay/cutscenes (preserving material alpha_test=false) rendered it
normally. Fix: preserve `source.alpha_test` in `render_paperdoll` (hair
`HairAlpha.mat` and eyelashes still test). Verified with new env-gated
`DAO_CHARGEN_FEMALE_PROBE=1` shots: female human/elf/dwarf all render complete
bodies (lit preview pixels 29,674 / 30,260 / 41,150; vision-intact torso, arms,
hips, legs, boots), male default unchanged; ctest 56/56, pytest 529/20 skipped.
Details in `docs/native/phase-163-female-chargen-preview-fix.md`.

## Phase 164 — Portrait Expression slider animated

`load_portrait_expression_clip` resolves the retail gender clip
(`default.hm_exp.ani` / `default.hf_exp.ani`, anim_base 0x2a5/0x2a6) and
`clip_skin_palette` samples it into a skinning palette at
`portrait_settings.expression`; `render_head_portrait` accepts an optional pose
palette (skinned bounds/forward + item palette). `dao-game` and
`dao-chargen-shot` re-render the 128px circular portrait with the posed head as
Expression scrubs, while the live body idle animation is unaffected. Verified
expression 0 vs 0.1333 differs in 6,202 portrait pixels (max delta 159) with an
intact face and visible brow/eye/head expression change; new shot
`appearance_portrait_expression`; ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-164-chargen-portrait-expression.md` and
`docs/reverse-engineering/phase-164-portrait-expression.md`.

## Phase 165 — Chargen preview origin/class outfits

`chargen_outfit_template(manager, race, class, background)` resolves the exact
`background_defaults.gda` `default_*.utc` row (e.g. human noble warrior
`default_hm_noble.utc`, rogue `default_hm_noble_r.utc`, human/elf mage
`default_mage.utc`). `build_player_body` takes an optional equipment template
whose `Equip_ItemList` supplies armor/clothing parts while the selected
placeholder UTC still supplies race/gender/head/skin. `dao-game`/`dao-chargen-shot`
include class/background in the body key and pass the outfit template. Verified
with env probes: noble warrior ornate `rlr` armor, human mage full apprentice
robe (39,003 lit px), human rogue leather (27,748), female rogue leather
(29,574), all complete bodies and no misplaced weapons. ctest 56/56, pytest
529/20 skipped. Details in `docs/native/phase-165-chargen-outfit-templates.md`.

## Phase 166 — Sheathed weapons in chargen preview

`build_chargen_preview_weapons` resolves the selected outfit template's primary
weapon set (`resolve_combat_loadout` + `build_equipped_weapon_body`) and
`dao-game`/`dao-chargen-shot` attach them to the preview via
`PaperdollPart::model = body.node_world(sheathed_socket)` (same pattern as the
inventory paper-doll). Fixed `cut_weapon_table` accepting shipped `dag` family
for `gen_im_wep_mel_dag_*` daggers (also affects gameplay/cutscene weapon spawn).
Verified: human noble warrior sword hilt above the shoulder + shield behind the
back; rogue dual daggers build (`preview weapons: 2`); mage 0; no floating or
giant geometry. ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-166-chargen-sheathed-weapons.md`.

## Phase 167 — Real char_stage stone backdrop for chargen

`build_chargen_backdrop` renders the shipped `char_stage.are` room (Layout
`oth999d`: three `hro_partypkr_arch` wall/column panels + `hro_partypkr_floor`
flagstones) once into a 340x700 opaque plate from the `char_player` waypoint
camera, using `el_lr_new_day2` level lights + overhead key + exposure/vignette
grade. `dao-game`/`dao-chargen-shot` composite the live transparent character
over it; backdrop built once, per-frame cost only character render + alpha
composite. `dao-area-view --rooms` no longer early-exits on empty static areas.
Verified screenshots show stone wall/column/floor with character grounded in a
dark chamber closely matching the retail reference; ctest 56/56, pytest 529/20
skipped. Details in `docs/native/phase-167-chargen-stage-backdrop.md`.

## Phase 168 — Chargen contact/cast floor shadow

`composite_chargen_preview` derives the character silhouette/foot band,
paints a two-layer soft floor shadow shifted right/back (matching upper-left
key light) onto the `char_stage` backdrop, then straight-alpha composites the
character. Shared by `dao-game` and `dao-chargen-shot`; per-frame cost is the
same pixel pass plus shadow falloff. Verified screenshots show the character
grounded on the flagstones with visible texture through the penumbra; ctest
56/56, pytest 529/20 skipped. Details in
`docs/native/phase-168-chargen-contact-shadow.md`.

## Phase 169 — Chargen UI fidelity: bust portrait, retail sliders, face zoom, stage framing

Chargen medallion now renders a bust (head + shoulders/upper-chest armor) using
the live expression palette; Appearance slider rows match retail (arrows both
ends, thin unfilled track, cream/gold diamond handle, label right, no numeric
readout, arrow clicks step values); entering the Appearance screen zooms the
340x700 live preview to a face/chest bust (retail camera preset 1) and returning
to Race/Gender restores full body (preset 0); backdrop camera places the
`char_stage` column/plinth in the left third while full-body preview stands
right-of-center/full height near-frontal (yaw -0.25), boots grounded, no edge
clipping. ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-169-chargen-ui-fidelity.md`.

## Phase 170 — Chargen studio lighting wrap, category ribbon, margins

`render_paperdoll` lighting now matches the retail frame's warm-right/cool-left
wrap (amber key from model -X, cyan fill from model +X, raised ambient/key for
full-body readability). Appearance category list is right-aligned against a
vertical gold divider with a dark selected-row banner, thin gold rails and
diamond cap. Bust framing widened slightly (`head_height * 1.86`) so both
pauldrons fit inside 340x700 with margin. Full-body right-shift tuned to 0.15.
ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-170-chargen-lighting-categories.md`.

## Phase 171 — Live `char_stage` character-creation stage

Replaced the baked 340x700 backdrop plate + separate studio `render_paperdoll`
composite with `ChargenStage`: the `char_stage` room (expanded lightmap Static1
+ realtime `_ll`/`_lc` lights after fixing a double Y/Z transform in
`level_lighting_for_room`, ARL fog, `fxe_*` haze cards), a floor contact/cast
shadow, and the live posed character are rendered together under the derived
retail chargen camera (yaw 150 deg, 10 deg down pitch, 45 deg FOV, 1.9 m fit at
the `char_chargen` waypoint, cropped to the widened 0,0 490x768 left-field
right-anchored stage whose UI panel fills the window height and whose live 3D
preview fills the remaining left field at any aspect ratio; baked UI chrome
composited over the preview in both CPU and GPU paths, no letterbox bars). Race heights are now race-accurate (dwarf visibly shorter,
matching the retail reference); character grounding, warm key/green fill, fog
and dark/warm balance match the retail stills by region-mean measurement. Room
layer snapshot + LUT grade keep steady-state frames ~10 ms. Shared
`draw_fx_cards` in `scene_draw`; `SoftwareBackend` gained
`flush`/`save_state`/`restore_state`. The chargen UI stage is now
height-scaled and right-anchored with the live preview filling the full left
field (no more windowboxing at any resolution; verified at 1024x768 and
1920x1080 via `DAO_CHARGEN_WINDOW`). The live preview now renders on the Vulkan GPU directly into the
overlay swapchain frame (`ChargenStage::draw_to_backend` +
`VulkanOverlay::present_quads_with_scene`, post chain enabled only for chargen
frames; UI chrome/overlay quads deferred after post), with the idle pose and
haze animated on the GPU and no CPU rasterisation or readback; the software
fallback stays dirty-driven with a 1080 internal cap and frozen pose. Verified
live under Xvfb at 1920x1080; ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-171-chargen-live-stage.md.

## Phase 172 — Chargen slider integrity and frame-spike removal

Fixed the Vulkan chargen corruption (hair/slider changes turning into wrong
skin/tattoo/armor textures, especially on elf and after switching race): the
GPU backend cached images/meshes by raw pointer and the rebuild loop reused
freed `Texture`/`MeshData` addresses across bodies. `Texture`/`MeshData` now
carry monotonic `instance_id` cookies and `VulkanBackend` re-uploads on id
mismatch; `vulkan_render_tests` has a same-address placement-new regression.
Slider-tick rebuilds dropped from ~110–150 ms to ~2–2.6 ms body + ~2.3 ms
portrait (shared persistent material cache, bounded mesh/morph-target/face/
normal/DDS caches, parallel morph-target decode and face pixel passes, moved
live vertices, cached idle clip); unseen preset/complexion/hair asset first use
still costs ~15–40 ms once. Also stopped appearance category clicks (stage x
367–491) from starting the 3D turntable drag (`kChargenDragRight = 366`).
Verified live under Xvfb (rapid sliders -> race switch back to human coherent),
ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-172-chargen-slider-integrity.md`.

## Phase 173 — Female and dwarf-male face morph targets

`apply_head_morph_targets` selected shared shape-target submeshes by material;
targets use `uh_hed_masa` while female base heads use `uh_hed_fema` and
dwarf-male `UH_HED_DWFa` (female lashes `pf_ulm_basa` vs `pm_ulm_bas`), so
female/dwarf-male face sliders and `.mop` preset face weights silently did
nothing (human/elf males worked). Added a role-suffix fallback (`FaceM1`,
`EyesM1`, `LashesM1`, matching retail's node-name morph lookup) after the exact
material match; all bases/targets share 1872-unique face topology. Verified live
Xvfb on human female with extreme mouth sliders and `HF_CPS_P01.mop` weights
(applied targets + visible mouth changes); ctest 56/56, pytest 529/20 skipped.
Facts in `docs/reverse-engineering/phase-173-female-morph-targets.md`, summary
in `docs/native/phase-173-female-morph-targets.md`.

## Phase 174 — Chargen body skin tone follows the head

Phase 172 stopped filling `Batch::tint_mask` for `PlayerBody` (textures moved to
shared `MaterialResources`) but the skin-tone condition still tested
`batch.tint_mask.width > 0`, so exposed body skin stayed at the preset colour
while the face palette recoloured. Switched the condition to
`material_res.tint_mask`, matching the in-game actor path. Verified live on an
elf male warrior (face, neck and upper arms all darken together); ctest 56/56,
pytest 529/20 skipped. Details in
`docs/native/phase-174-chargen-body-skin-tint.md`.

## Phase 175 — Greyed RaceGender options and scrollable class description

RaceGender now shows every class and origin slot; invalid options for the
selected race/class stay visible but greyed/disabled and are non-clickable
(user-requested deviation from retail's hiding). Long descriptions (Mage) are
clipped to a viewport above the footer with a vertical scrollbar (wheel, track
click, resets to top on new selection) so text no longer overlaps
Previous/Next. New chargen-menu subtest covers disabled class/origin state and
description scrolling; live Xvfb screenshots verified. ctest 56/56, pytest
529/20 skipped. Details in
`docs/native/phase-175-chargen-disabled-rows-and-description-scroll.md`.

## Phase 176 — Origin icon fallback for disabled backgrounds

`background_icons.gda` leaves race columns blank when an origin is invalid for
that race (Dalish/City elf-only, Commoner dwarf-only), so phase 175's always-
visible disabled origin slots showed plain squares for those origins while Magi
(icon defined for every class race) showed greyed artwork. `chargen.cpp` now
fills empty race columns from the origin's first non-empty icon; live Human and
Dwarf warrior screenshots show all five origins with recognizable greyed
artwork. ctest 56/56, pytest 529/20 skipped. Details in
`docs/native/phase-176-origin-icon-fallback.md`.

Mod support (phase 177, started): MO2-style profile parsing (`modlist.txt`
priority, `ModOrganizer.ini` paths/profile, overwrite) and a read-only content
overlay merge base + enabled mods + overwrite at case-insensitive paths in both
languages; loose `override` files and mod addin manifests resolve through the
overlay index (`mod_priority`/`loose` candidate fields), CLI flags on
`dao-resource-manager`, and parity check `mod_stack` (27/27 synthetic fixture;
real-install `resource_manager` parity 39849/39849). Not yet wired into the
viewer/runtime; renderer/shadowmap files are owned by another active agent.
Details `docs/native/phase-177-mo2-mod-profile-and-overlay.md` and
`docs/reverse-engineering/phase-177-content-aliases-and-override-folders.md`.

## Phase 178 — Runtime two-partition shadow maps (Vulkan)

Implemented the retail `Renderer::ShadowMaps` runtime shadow map system on the
Vulkan path: near/far partitions fitted to camera frustum slices (default
cameraNear/7 m and 7/20 m, detail levels 0-3), R16G16 depth+coverage targets
with the `TwoPassBlurShadows` 7-tap coverage filter, `static1.psh` 5-tap near /
4-tap far PCF, split blend, directional N.L floor, static+sun accumulation
shadowing and lightmap `0.5+0.5*shadow` scaling with a small depth bias.
Data: MMH `mshh` cast/receive shadow flags (`6176/6177/6301/6304`) in both
readers and model digests; RML fields `3054/3055/3107` (`dynShadow*`) in both
readers and the `rml_scan` digest; ARL `3122/3148/3149/3150/3152` chunk flag
and sunlight (exterior lighting + angle clamp 0.6 rad). Interiors exclude
static room/placeable/door geometry from casting (retail Umbra shell culling),
exterior keeps static casters; movable actors/player/weapons cast. Verified:
`parity.py --only model --only rml_scan` 200/200 and 9870/9870 matched;
ctest 57/57 (new hermetic Vulkan shadow test), pytest 540 passed / 20 skipped;
exterior `arl100ar_redcliffe_village` shadow-on vs off MAE 0.0102 with clean
character/fence/building shadows in `DAO_SHADOW_VIEW`, interior
`bhn100ar_castle_cousland` straight-down room direction leaves under-foot
fragments. Details `docs/native/phase-178-runtime-shadow-maps.md` and
`docs/reverse-engineering/phase-178-runtime-shadow-maps.md`.

## Next Move

1. Real combat follow-up (phases 94/95 targeting, hover glow, 1-point contact,
   click-to-attack and auto-approach; phase 113 visible weapons and
   attack/death animations; phase 114 hostile aggro/nav chase; phase 115
   follower auto-attack; phase 116 drawn/ready stance; phase 117 hit
   reactions; phase 118 `.evt` attack-impact timing; phase 120 reverted the
   phase 119 LOS gating after the larder rat standstill regression; phase 122
   fixed partial-channel hit reaction overlay and added hostile chase
   direct/stuck fallbacks; phase 123 added weaponpart socket resolution,
   sheathed/drawn node switching with enter/exit events and grip poses; phase
   124 stops movement during draw/sheath clips and applies apr_base combat
   movement speeds/rates; phase 125 cancels attacks on movement with a blend
   and strafes around a retained target lock; phase 126 auto-retaliates
   against a hostile that damages the controlled character): replace
   provisional contact damage/health with engine weapon/defense formulas and
   saved player stats, line-of-sight/room perception, per-hostile collision
   capsules, combat-mode UI health bars and script VM combat state, then
   loot/body bags.
2. Follower polish follow-ups: automatic `FlipFormationSide` on click-move,
   actor-capsule avoidance between the former hero and companions, and dynamic
   nav-grid updates for doors; persist the selected controlled character
   (`SavegameSelectedCharacter`) and thread it into script VM/player-template
   queries.
3. Remaining script/runtime follow-ups: queue plot-flag script conversation
   requests from the startup plot hook, model rank/level-derived stat scaling
   for fresh creatures, and add room/stealth-based perception.
4. Visual look parity against the original HUD and post-process: see
   `docs/native/look-parity-gaps.md` (post chain + bloom/exposure/gamma, AA,
   contact shadows/light-probe cubemaps — runtime shadow partitions landed in
   phase 178, origin player appearance/equipment, minimap POI/note icons and
   room-outline fidelity,
   quickbar/nameplate, camera framing).  The core HUD (portraits/menu
   bar/minimap) is in place since phase 109 and the Inventory book screen is
   in place since phase 135; remaining screens (Character Record, Spells &
   Talents, Skills, Tactics, Party, area map) still need renderers.
5. Audio fidelity follow-ups (phase 127 baseline in place): decode the FMOD
   event graph/music state machine (`#music:` switches, ducking,
   `SetMusicIntensity`, combat/death transitions), read sound-set GDA tables
   (`sse_ss_dog*`, `playersoundsets.gda`) and honor `PlaySoundSet` ids/volume,
   resolve the 84 remaining ambience placements (`amb_podsquish_em`,
   `amb_rootcreak`, …), and add cones/occlusion/pitch/loop points plus
   UI/combat/menu sound events (`gui.fsb`, weapon/impact events).
6. MO2-style mod support (phase 177 core done): next wire the parsed profile
   into `RuntimeConfig` and the viewer/`dao-game` launch options (coordinate
   with the shadowmap agent editing `native/tools/dao-area-view.cpp`), add
   `DAO_DOCUMENTS` user override/`AddIns`/`Offers` paths and `AddIns.xml` user
   state, per-path/mod-name conflict reporting, dazip unpacking, and reuse a
   cached base index for overlay builds.

Also update the README whenever features/controls change; keep this file short
and point to phase docs for detail.

## Open divergences and known gaps

Ledger: `docs/divergences.md` tracks the named open mismatches (`astest.ncs`,
the Python oracle's missing `.mor` reader, FEV event decoding — now partial
phase 127: event table decoded/parity-checked, FMOD graph/state machine open)
with evidence and next checks. Additional open items:

- Script VM: only the implemented routine subset runs; many engine functions
  raise `UnimplementedRoutine`. Script arrays now support indexed reads for
  tagged-object and party lists (phase 61) and nearest-object arrays sort by
  distance across repeated tags (phase 62). Phase 87 adds team membership
  (`GetTeam`/`SetTeamId`/`GetTeamId` incl. team-map type masks), group
  hostility (`Get/SetGroupHostility`, `IsObjectHostile`), `IsDead`,
  `IsPerceiving*`, `GetNearestObjects*` (all four forms) with living/perceived
  filters, and the dialogue/ambient state routines (`DialogIsAmbient`,
  `GetPCSpeaker`, `HasConversation`, `GetConversationEntryParameter`,
  `ClearAmbientDialogs`, `CommandStartConversation`). `ObjectState.perceived`,
  `conversation` and `alive` are host-supplied fields: AI perception, template
  `Conversation`/`DialogResRef` loading, real creature/placeable health,
  command queues and ambient dialog playback are not wired yet;
  only the chargen plot GUID is set above flag bits, flags above 127 are
  host-computed; only `zz_return_false` condition script is handled;
  seen/used lines, fast-path reply reorder and `SkipLine` waits are not
  modelled. Dialogue script actions, area load events, cut end scripts,
  trigger/placeable scripts, `sp_module_start.ncs` and Dalish/City origin
  wiring now execute (phases 58–59); area-script `LoadCutscene` requests during
  gameplay now launch inside the combined loaded-area pass with EndScript and
  final transforms applied (phase 82). New-game `game_intro.cut`, origin intro
  cuts, opening talks and gameplay share one area pass while cut/module plot
  state carries through `--session-state` (phase 60; combined pass phase 82).
  Script-cut actor binding covers matching live area bodies; cut-only synthetic
  creatures/static animated door models are still not spawned at script-cut
  time. Followers are persisted in save games (`party_followers` /
  `SavegamePartyPoolMembers` 16204), restored on load, use crossfaded
  walk/run/idle clips with threshold hysteresis, and follow the hero along
  nav-grid A* routes with Jolt capsule collision, raycast steering and a blocked
  retry cooldown (phase 85). Phase 88 puts them on the engine's 11-row walk
  formation table (selected through `--party` order or `--party-slot
  tag=0..10`; sorted follower fallback), targets their slot with yaw-rotated
  offsets, and steers/separates around the hero and other companion capsules
  (0.65 m centre clearance). `formationSide` flipping, the arrival/tight
  formation tables, active-companion control switching, true Jolt capsule
  collision between characters, and dynamic nav-grid updates for doors remain
  open. Phase 94 adds group-hostility driven combat targeting (right-click /
  `--attack`), hostile hover glow `{130,40,40}`, a 1-point melee contact
  exchange in a 1.8 m reach with dead-target deactivation, and fixes saved
  health 0/max>0 rows (QuickSave rats) to keep template health. Phases 95–99
  add left-click attack, auto-walk to an ordered target, script-VM
  unblocking for `GetCurrentScriptName`/`GetCurrentScriptResource` and larder
  plot flags, model-derived ambient pause clips (rat idle orientation),
  new-game default group hostility, interactive unlimited creature binding,
  servant walk clips, cook flag-3 agreement gating, state-clip pantry door
  animation, and persistent dead-body hiding across dialogue cuts. Phase 113
  adds gameplay equipment weapons (UTC `Equip_ItemList` -> main/offhand meshes
  on `Prop01`/`Prop02`) and one-shot attack/death animations from the shipped
  `.anb` trees. Phase 114 adds hostile aggro/nav-grid chase with combat
  movement clips and attack facing; phase 115 adds follower reach
  auto-attacks sharing the melee damage/death helper; phase 116 adds the
  combat-ready stance (ready/combat-movement clips swap in for the party and
  engaged hostiles, holding weapons in the hand sockets); phase 117 adds
  overlay-tree `bdmg` hit reaction clips on non-lethal damage; phase 118
  resolves hits at the attack clip's `.evt` event id 1 time; phase 120 reverts
  the phase 119 LOS gates after the larder rat standstill regression; phase
  122 layers partial-channel `bdmg` hit reactions over locomotion and adds
  hostile chase direct/stuck fallbacks; phase 123 sheathes/draws weapons via
  weaponparts.gda sockets and enter/exit equip events; phase 124 locks player
  translation during draw/sheath full-body clips and uses apr_base combat
  movement speeds/rates in stance; phase 125 cancels attacks on move input
  with a short pose blend, drops unlanded impacts and strafes/circles a
  retained target lock for a few seconds; phase 126 auto-retaliates against
  a hostile that hits the controlled character (5 s recent-attacker window,
  next attacker on death; movement suppresses until the next hit). Still
  open: engine weapon/defense damage and attack rolls, miss/evade/block
  results, saved player health, combat UI and script VM combat state,
  followed by a true parallel upper-body overlay layer, follower target
  selection/chase and line-of-sight/room perception;
  dog naming popup/follower insertion/rat-fight start and scripted chore
  command playback remain open. Saves written before phase 84 have no pool-member field and cannot
  restore a follower until re-saved after recruitment. Trigger
  `SavegameObjectActive` (16201) rows are parsed, emitted and patched from
  phase 86; one-shot talk triggers (`TRIG_TALK_REPEAT = 0`, e.g. the Highever
  cook) disable themselves after firing and stay disabled across load, so they
  no longer replay the dialogue line when the hero walks past. Port saves
  written before phase 86 may lack trigger rows or carry stale active bytes
  until re-saved; retail saves already carry the flag (`QuickSave_1` cook
  trigger is inactive). Phase 89 wires template `Conversation`/`GroupId`/
  `TeamId`, saved creature health into `ObjectState.alive`, geometric 60 m
  creature perception, saved `GroupMasterlist` hostility into a persistent
  viewer `GameState`, and executes trigger/placeable
  `CommandStartConversation` requests. Phase 90 adds UTC template health
  derivation (PropertyList index 7 default 1 + Constitution formula), a generic
  module IFO `GroupMasterlist` loader (no `.ifo` resource is exposed by the
  retail install), and queued post-conversation talk requests with dialog
  overrides from dialogue, area, module-start and cut-end scripts. Still open:
  rank/level stat scaling for fresh creatures, room/stealth perception, and
  plot-flag script conversation queuing; group-hostility patch cannot add field
  16450 to base saves lacking it.
- Combat/equipment: phase 113 attaches equipped main/offhand weapons to
  `Prop01`/`Prop02` and plays `OW/WS/TW/DW`/unarmed/rat attack and death clips
  (death falls play once, then hide the body). Phase 114 adds hostile
  aggro/nav-grid chase and target facing; phase 115 adds follower reach
  auto-attacks and shared damage/death finalization; phase 116 swaps the
  party and engaged hostiles into the weapon-set ready/combat-movement clips
  so the weapons are held in hand while in combat and returns to the sheathed
  idle pose afterwards. Phase 117 adds the appearance-overlay `bdmg` hit
  reaction on non-lethal damage; phase 118 delays hit resolution to the
  attack clip's `.evt` impact event (event id 1); phase 120 reverted the
  phase 119 physics-ray LOS gates because they froze larder rat aggro behind
  props/walls (aggro/stance/melee/follower targeting are distance-based
  again; appearance heights remain parsed for future work). A true parallel
  upper-body overlay layer, follower target selection/chase,
  line-of-sight/room perception, per-hostile collision capsules, enter/exit
  drawn animations and engine damage formulas remain open.
- Gameplay labels: Dalish/City intro cuts and opening talks are wired (phase
  59); non-cut `HasVO` from the VO bank is not read; participant ambient pattern
  restore, facial/lipsync participant state and action-clip continuity across
  lines remain open. Raw `<desc>` / `<DogName/?>` / `<act>` markup can still
  appear in subtitles or choices.
- Dialogue UX: hover pick is an area-space per-actor model AABB ray with
  static occlusion and active/dead filtering (phase 121), not per-triangle
  hits or the engine cursor/physics pick; scripted `SetObjectActive` still
  needs a full larder-flow check; nameplate anchors use real model bounds;
  only digits select replies; floaty health bars/flags are not drawn; ambient
  playback is not played; no auto-walk to distant talk targets; placeable blue
  highlight is approximate.
- Cut audit: 551 genuinely unmatched area actors and 4 missing pose ids
  (`pose_100`, `pose_134`) still need triage; 382 authored missing transition
  nodes and 384 authored empty cubs are handled/skipped by design.
- Face rendering: specular palette pairs, facial hair/stubble, age normal maps and
  BSSRDF remain open (phase 44 face work).
- Saves/UI: sampled real saves carry health only on the 3 creatures with a
  CRS1 stats struct (16209), parsed and patchable now (phase 67); from-scratch
  saves now emit the real 16209 stats layout with a health property entry
  (phase 68), and viewer loaded saves now use that health for
  `ObjectState.alive` (phase 89), while from-scratch snapshots now seed
  template-derived default health (1 for ordinary UTC templates; phase 90)
  until rank/level scaling is wired; runtime journal/codex/destination
  side effects of `SetPlotFlag`/`SetStoryPlot` are modelled (phase 65),
  from-scratch saves serialize/restore active and completed journal entries
  (phase 66), patch saves resize journal/unread strings and lists by appending
  blocks (phase 69), and destination/conversation/orphan/group lists are
  parsed, emitted and resized too (phase 71), and the in-game journal UI
  (quest log, codex index, conversation history, Mark All as Read / Make
  Active, active plot persistence through field 16510) is implemented and
  verified headlessly (phase 72). Unread codex gold category/tile pulses and
  updated/completed subplot bullets landed in phase 80; bookback.gfx open-book
  chrome, exact journal.gfx blood timeline and Stone Prisoner DLC offer
  startup landed in phase 81. The Content-tab store/purchase/download flow
  stays out of scope (retired BioWare servers).
  Rich-text emphasis (phase 77), name-token substitution (phase 78) and UTF-8
  FontFace glyph coverage (phase 79) are done; the retail DLC screenshot shows
  no underlined links (zoomed reference is plain text). Content tab is formatted per retail in phase 76 (Addin Active Content list
  with thumbnails/OfferDetails layout). Delete Save/Options/Profile/character-select, pause during
  cutscenes remain open. Startup `--documents`/launcher save-root forwarding
  and new-game session carry are done (phase 60). `saveload.gfx` is not
  rasterizable; `menu_shell.py --mode pause` is flat gray.
- Resource/data uncertainties: package search order inside a package and
  module/Addin activation remain inferred (30,767 names tie in layer + `Priority`);
  talk-table merge order and base/`_f` choice remain `conflict` rather than a
  chosen winner; module/DLC `modelhierarchies.erf` `.phy` precedence and
  `_m`/`_f`/`_a`/`_a2`/`_v` variant handling need observation. `AreaGridData`
  values 1/9/10 semantics and per-cell height (`3093`) remain unproven.
- Environment: Wayland SDL does not deliver keysym for letters/space; movement uses
  scancodes and `SDL_VIDEODRIVER=x11` works. Software frame costs ~1.5–2 s on the
  full grid; Vulkan is the real interactive path.

## Blocked

- Installation pointed to by `DAO_ROOT`/`ROOT` is strictly read-only; never
  create, modify, rename, delete or replace anything inside it.
- `DAOrigins.exe` `.text` is Steam CEG-encrypted (entropy 7.997, entry in `.bind`);
  static code analysis is blocked until a decrypted image from a running process
  is available. Do not infer code absence from searches in the on-disk `.text`.
- 346 V2.2 containers (flags `0x21`, encryption `2`) are protected DLC payloads;
  the 52 opaque `.are` and 868 protected templates stay opaque. Never decrypt V2.2
  payloads or run DLC installers.
- Remote push is manual by the user; never run `git push` or authenticate.
- Full semantics of `State`, `RequiresAuthorization` and V2.2 protection flags are
  not proven; `.fev` event decoding is not implemented (FMOD event compiler;
  4,713/5,442 placed sounds resolve without it).

## Working rules and persistent facts

- Hard rules live in `AGENTS.md`: game data in `DAO_ROOT` is truth; DAODecomp facts
  only (never copy decompiled code); no game assets/binaries/saves committed; docs
  in English; commits one verified change with
  `Co-authored-by: DeepSeek <noreply@deepseek.com>` trailer; update this file and
  phase docs after validated work.
- Oracle and native stay in lockstep: change both readers and re-run matching
  `native/tools/compare_*.py` scripts; C++ output must match Python byte-for-byte
  (FNV digests, counts, ordering). Resource resolution is case-insensitive per path
  component. Never read whole ARL/NAVI lists into memory; use selective reads.
- Container precedence: layer -> `Priority` -> highest patch number -> path
  (patches are cumulative; newest wins). Entry tables are cached by
  path+size+mtime in `native/src/content/container.cpp`.
- `_ll`/`_lowlod` are not LOD twins (0 name pairs in either direction). Humanoid
  body-part meshes share one 104-bone skeleton with identical rest transforms, so
  bind-pose merging is correct; `HED_DCPa` (`hf_hed_dcpa_0`) is the decapitation
  neck stump, not a living head (living head = UHM + UEM + ULM). Area objects are
  Z-up while part meshes are Y-up: convert `(x,y,z) -> (x,z,-y)`.
- Skip a running dialogue line cut with Esc/Space; it must not clear queued
  `--opening-talk-next` (Human Noble chain line 61 -> 62 -> 89 -> Duncan 78).
- `DAO_SIM_INPUT` format `frame:key:down` tuples, `SDL_VIDEODRIVER=dummy`,
  `DAO_TRACE_VIEWER=1`, `DAO_LOAD_TIMING=1`, `DAO_AREA_DEBUG=1`, `DAO_CUT_DEBUG=1`,
  `DAO_CUT_HUD=1` are the interactive QA hooks. Keep scratch output in
  `native/build/scratch/`, not the home root.

## References

- Phase docs: `docs/native/phase-49-sanitizers-and-fuzzers.md`,
  `docs/native/phase-50-parity-harnesses.md`,
  `docs/native/phase-51-platform-layer.md`,
  `docs/native/phase-52-cmake-helpers.md`,
  `docs/native/phase-53-formatters.md`,
  `docs/native/phase-54-test-support.md`,
  `docs/native/phase-55-parallel-sweeps.md`,
  `docs/native/phase-56-cleanups.md`,
  `docs/native/phase-57-ci-sha256-checkout.md`,
  `docs/reverse-engineering/phase-56-origin-tables.md`,
  `docs/milestones.md`, `docs/divergences.md`,
  `docs/native/phase-47-new-game-intro.md`,
  `docs/native/phase-48-viewer-modules.md`, `docs/native/phase-46-pause-menu.md`,
  `docs/native/phase-45-persistent-state.md`,
  `docs/native/phase-44-cutscene-playback.md`,
  `docs/native/phase-42-physics-and-state.md`,
  `docs/native/phase-60-session-state-and-save-root.md`,
  `docs/native/phase-61-script-arrays.md`,
  `docs/native/phase-62-script-nearest-and-team-arrays.md`,
  `docs/native/phase-63-writearray-and-ut-nearest.md`,
  `docs/native/phase-64-save-load-skips-area-events.md`,
  `docs/native/phase-65-journal-and-codex-side-effects.md`,
  `docs/native/phase-66-journal-save-persistence.md`,
  `docs/native/phase-67-creature-health-stats.md`,
  `docs/native/phase-68-from-scratch-health-stats.md`,
  `docs/native/phase-69-patch-save-journal-resizing.md`,
  `docs/native/phase-70-from-scratch-unread-codex.md`,
  `docs/native/phase-71-complete-journal-save-model.md`,
  `docs/native/phase-72-journal-ui.md`;
  matching `docs/reverse-engineering/phase-*.md`.
- Historical full state: `docs/history/project-state-archive-2026-12-25.md`.
- Key source: `native/tools/dao-area-view.cpp`, `native/src/viewer/`,
  `native/tools/dao-game.cpp`, `native/src/content/origins.cpp`,
  `native/src/content/container.cpp`, `native/src/ui/`, `src/dao_port/`,
  `native/tools/compare_*.py`.
- Portable saves: `saves/` (gitignored); `PROJECT_STATE.md` at repo root marks the
  portable root.
