# Phase 171 — Live `char_stage` character-creation stage (room + character in one frame)

## What changed

The phase-167/168 design (a baked 340x700 backdrop plate composited with a
separately-cameraed, studio-lit `render_paperdoll` character) split the preview
into two unrelated worlds: the character was framed/lit by a studio rig while
the stone chamber was a flat grey plate behind him, he appeared pasted on the
wallpaper, and every race used the same fixed subject height. Phase 171
replaces that with one coherent live software frame:

- `viewer/chargen_backdrop.hpp/.cpp` now expose `class ChargenStage`
  (`build(manager, error)` once, `render(parts, width, height, head_preset,
  orbit_yaw, fx_seconds, out_rgba)` per frame). `build_chargen_backdrop` /
  `composite_chargen_preview` are removed.
- `ChargenStage::build` assembles `char_stage.are`'s room (Layout `oth999d`,
  `hro_partypkr_arch` + `hro_partypkr_floor`), loads its materials/lightmap
  textures, keeps the room's `fxe_*` emitters instead of excluding them, reads
  ARL fog settings, and locates the `char_chargen` waypoint (falling back to
  `char_player`; this install has `char_chargen` at area
  `(-2.3638, -2.6535, 0.901)` yaw 30 deg).
- `ChargenStage::render` draws the room, a floor contact/cast shadow, the live
  posed character (+ sheathed weapons), and the `fxe_*` haze cards from one
  camera into one software frame, so lighting/fog/contact are shared. The
  preview is opaque RGBA ready for `menu.set_preview`.
- `dao-game` and `dao-chargen-shot` use `ChargenStage`; `render_paperdoll`
  stays for the inventory paperdoll and as the fallback when the stage cannot
  load. `DAO_CHARGEN_PREVIEW_YAW` now drives the stage orbit yaw.
- `scene_draw.cpp/.hpp`: the `fxe_*` card renderer was factored out as
  `draw_fx_cards(...)` so both the area viewer and the chargen stage share it.

## Camera and screen placement

Retail reference: `GUIPaperdollScene.cpp` (`char_chargen` waypoint,
`Quaternion::FromYawPitchRoll(30, 0, 0)`, camera yaw/pitch globals). The camera
uses the same derived retail framing the area viewer probe used:

- orbit yaw **150 deg** (`2.618 rad`, Y-up), pitch **10 deg down**, vertical
  FOV **45 deg**;
- subject height **1.9 m** at the waypoint, fit margin 1.1 over the full
  1024x768 stage so a human fills ~91% of the panel height and a dwarf sits
  visibly shorter (measured: dwarf head top ~25% down vs human ~5%, matching
  the retail dwarf reference);
- the preview rect is now the full flat left field up to the baked UI panel
  edge (`0,0,490,768` instead of `10,40,340,700`), so the 3D scene extends
  behind the title flourish and sits at the retail viewport width (~48% of the
  screen); the retail camera framing is cropped with an off-axis clip
  transform and the right-rail slide is 0.53 m, which places the character
  centre at ~0.31 of the stage width matching the retail still (~0.23..0.39);
- the view is built from `eye + forward` (camera slides along its rail without
  re-aiming at the subject; re-aiming cancelled the off-centre composition).

### Preview/chrome compositing

The baked UI base plates are now treated as a two-layer source: flat background
pixels exact `(12,10,8)` are transparent, everything else (title ornament,
header rules, panel caps/borders) is "chrome". `ChargenMenu` builds a lazy
per-screen chrome mask + texture; the CPU overlay masks preview pixels where
the base has chrome, and the GPU quad path draws `chrome_texture(screen)` after
the preview quad (before the text/icon overlay). The preview therefore spans
the full left field without repainting over the UI chrome, and the shell and
Appearance screens keep the retail look of the 3D stage running up to the
panel edge. Orientation: bust framing keeps the phase-170 head-height*1.86
scale, which under the wider 490 px aspect leaves ~65 px margins beside both
pauldrons instead of clipping.

Result on the real install: human head top near the top margin and boots near
the bottom; dwarf head ~25% down with boots at the bottom (matches
`character_creation_original_dwarf.jpeg`); column screen-left, wall/arch
screen-right, stone floor receding below; warm key from screen-right/front
with green/teal fill in deep shadow; haze cards drifting in the chamber.

## Lighting, fog, shadow and grade

- **Room**: Static1 per-pixel model — lightmap RGB + alpha-masked realtime
  `_ll` level lights + `nalt` ambient. Fixed `level_lighting_for_room()`: the
  room assembly already stores `_ll` light positions transformed by
  `y_up_to_z_up()`, and the old code swapped Y/Z a second time, putting the
  stage lights behind the camera and leaving the room lit only by its 0.026
  ambient. `dao-area-view` now also marks lightmapped batches `lit` (unless
  `--debug-ids`/`DAO_UNLIT`) so still frames use the same realtime lights.
- **Character**: `_lc` figure lights (affect domain 1; warm key + green/teal
  fills) evaluated in world space, with the `_ll` `nalt` ambient (0.026) as
  indirect fill. A `kCharacterLightBoost` of 2.0 compensates for the software
  renderer applying no engine post chain before the grade.
- **Fog**: ARL `oth999d` atmosphere fog (density 0.0081, warm colour) applied
  to room/character items plus the room's `fxe_*` haze cards.
- **Contact/cast shadow**: a 64x64 radial-alpha texture on a floor-aligned quad
  under the posed foot band, shifted along the key light direction. Floor
  height probe at the waypoint is `y = 0.902` (waypoint y 0.901); the shadow
  sits 8 mm above `max(foot_min_y, floor)` so it is not hidden by the floor.
- **Display grade** (LUT, calibrated on region means vs the retail 1280x425
  reference): `c = pow(clamp(c*0.90), 0.86) * (1.08, 1.00, 0.86)`. Measured on
  `01_race_selected` preview vs retail targets: far-left 13.2/11.5/9.1 vs
  11.7/10.3/8.0; top 21.4/13.3/8.5 vs 23.9/16.1/12.4; floor 41.9/32.2/23.4 vs
  40/32/23; torso 45.3/28.1/16.8 vs 50.8/34/16.1; p97 70.0 vs 69.3; max
  highlight 161 vs 146.

## Performance

Per-frame cost was 20–23 ms initially (340x700). At the widened 490x768 rect a
camera-change frame costs ~24 ms; two cheap wins bring steady-state animation
frames to ~11.5 ms (`dao-chargen-shot`, real install):

- `SoftwareBackend` gained `flush()`, `save_state()` and `restore_state()`;
  `ChargenStage` snapshots the static room colour+depth per camera
  view-projection and restores it instead of re-rasterising the room on every
  animation/hover frame (camera-change frames still pay ~16–17 ms).
- The display grade runs from a 3x256 LUT instead of 714k `pow` calls per
  frame (~5 ms saved).

## Verification

- `cmake --build native/build` clean.
- `ctest --test-dir native/build --output-on-failure`: 56/56 passed.
- `.venv/bin/pytest -q`: 529 passed, 20 skipped.
- Real-install stills via `dao-chargen-shot`: Race human/dwarf and Appearance
  screens show the coherent chamber spanning the left field to the panel edge,
  intact title ornament/panel chrome over the scene, grounded character with
  contact shadow, correct race-relative heights and screen placement (human
  bbox ~15–43% of width, centre ~29% vs retail ~23–39%, centre ~31%), and the
  retail dark/warm balance. Dwarf probe is env-gated
  (`DAO_CHARGEN_DWARF_PROBE=1`).

## Remaining gaps

- Haze wisp lands mid-left vs retail upper-right near the panel (fx emitter
  placement/camera-dependent).
- The retail UI panel edge sits at ~0.53 of the frame while our baked panel
  edge is at ~0.49; the remaining strip difference is in the baked UI layout.
- The stage is still rendered in software; a GPU quad path would remove the
  ~10 ms CPU frame budget from the live menu.
