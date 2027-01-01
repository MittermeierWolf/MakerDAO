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

### Preview/chrome compositing and full-window layout

The retail UI does not windowbox a 4:3 stage inside a wider window: the
original screenshot (932x619 with grid overlay) shows the right UI panel
occupying only ~36% of the width while the character centre is at ~0.40 of the
screen and the 3D viewport runs to ~0.63 — i.e. the 1024x768 logical UI stage is
scaled by window **height** and anchored to the **right** edge, while the live
3D scene fills the entire remaining left field. We now do the same:

- `chargen_stage_map` uses `scale = window_height / 768`, `origin_x =
  window_width - 1024 * scale`, `origin_y = 0`. The logical stage therefore
  always fills the window height and reaches the right edge; no black
  letterbox/pillarbox bars appear at any aspect ratio.
- The live preview is rendered at exactly the window pixels left of the baked
  panel edge: `preview_width = width - (1024 - 492) * scale`,
  `preview_height = height`. `ChargenStage::render` now frames directly to the
  preview viewport aspect (vertical FOV 45 deg, fit margin 1.086, subject
  centre at 63.5% of the viewport width, head ~7.6% below the top / boots at the
  bottom edge) instead of cropping a fixed 1024x768 full frame, so the
  character stays the retail size and right-of-centre composition at every
  aspect ratio.
- The baked base plates are treated as a two-layer source: flat background
  `(12,10,8)` in the left field (`x < 492`) is transparent, everything else
  (right panel including its flat bg, header rules, title ornament, caps and
  borders) is opaque chrome. `ChargenMenu::chrome_texture(screen)` exposes that
  layer; `compose_frame` composites preview -> chrome -> dynamic text/icons
  (CPU/SDL path), and the GPU quad path draws base -> preview -> chrome ->
  overlay cache. Dynamic icons/text remain square (uniform height scale).
- Mouse input uses `chargen_stage_from_window` with the same height-scaled,
  right-anchored mapping; dragging anywhere left of `kChargenPanelLeft` orbits
  the character.
- `dao-chargen-shot` accepts `DAO_CHARGEN_WINDOW=WxH` to render the same
  sequence at any window size for QA (defaults 1024x768).

Verified at 1920x1080 and 1024x768 on the real install: full-bleed frames with
no black bars, 3D scene extending edge-to-edge on the left to the panel edge,
panel ~39-43% of width at 16:9 (retail ~36% at ~1.94), title ornament intact
over the scene, no UI stretching/artifacts.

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

## Performance and Vulkan rendering

Software rasterisation scales with output pixels (~300 ns per pixel single
threaded) and cannot hold 120 Hz at 1080p/4K or animate the idle pose. The
Vulkan UI path now renders the stage **on the GPU directly into the swapchain
frame**:

- `ChargenStage::draw_to_backend(backend, parts, window_w, window_h, preview_w,
  preview_h, ...)` builds the same retail camera and draws the room, `fxe_*`
  haze cards, contact shadow and skinned character into an already-open
  `dao::render::Backend` frame, mapping the preview camera NDC into the left
  `preview_w/window_w` fraction of the window. No CPU rasteriser, no readback
  and no texture re-upload round trip.
- `VulkanOverlay::present_quads_with_scene(...)` runs a scene callback after
  `backend.begin_frame` and before the 2D UI quads. For chargen frames the
  backend enables the engine post chain (`RenderSettings.post_process = true`,
  bloom on, default gamma) so the HDR scene gets the calibrated display curve;
  the 2D quads (`depth_test=false`, alpha) are deferred by `VulkanBackend` and
  replayed after the post composite. UI chrome (`chrome_texture`, opaque panel
  + transparent left field) and the dynamic text/icon overlay cache are drawn
  over the post-processed 3D scene in the same frame. Menus without a scene
  keep `post_process = false` (legacy 2D path).
- `dao-game` now skips preview pixel generation on the Vulkan path entirely:
  `update_chargen_preview` only advances the skinned idle clip and the haze
  time (`dt`), and `build_chargen_gpu_quads` removed the base/preview texture
  quads (only chrome + overlay remain). The character mesh cache is invalidated
  via `Backend::mark_dynamic` when the body key changes (handles vector
  address reuse); the shadow quad is rewritten as a dynamic mapped buffer each
  frame. The stage is created before the GPU branch so the first frame works.
- The idle breathing animation is back (it was frozen only while the software
  path was continuous-rendering). Live Xvfb capture of
  `dao-game … --activate --width 1920 --height 1080` shows the full Vulkan
  frame at ~0.3 ms begin + ~0.8 ms submit/wait + ~0.8 ms resolve on the CPU
  side, with the scene, post-chain look and UI quads all correct and no black
  bars or readback.
- The software path remains for non-Vulkan/SDL fallbacks and headless stills:
  dirty-driven (render only on character/screen/orbit/size change), frozen idle
  pose, backdrop cache per camera, 1080 internal cap (640 while dragging).
  `dao-chargen-shot` keeps its software default and accepts
  `DAO_CHARGEN_RENDERER=gpu` to exercise the GPU scene via a headless Vulkan
  backend (post chain enabled) for QA/parity stills.

The GPU scene uses the Vulkan legacy/post shaders with the character `_lc`
light boost still applied; the software LUT grade is not applied on the GPU
path because the Vulkan post chain performs the display transform (measured
preview crop means `37/21/13` vs software `35/24/15`, highlights slightly
hotter but the same dark warm balance). First use of the chargen stage uploads
the room/character/fx textures and buffers once (~200 ms one-time hitch in the
headless test); a preload during chargen entry is the remaining polish.

## Verification

- `cmake --build native/build` clean.
- `ctest --test-dir native/build --output-on-failure`: 56/56 passed.
- `.venv/bin/pytest -q`: 529 passed, 20 skipped.
- Real-install stills via `dao-chargen-shot` at 1024x768 and 1920x1080
  (`DAO_CHARGEN_WINDOW=1920x1080`): Race human/dwarf and Appearance screens
  fill the entire window with no black bars, the coherent chamber spans the
  left field to the panel edge, title ornament/panel chrome sit intact over
  the scene, grounded character with contact shadow, correct race-relative
  heights and retail placement, and the dark/warm balance. Dwarf probe is
  env-gated (`DAO_CHARGEN_DWARF_PROBE=1`). `DAO_CHARGEN_PROFILE=1` prints the
  per-stage timing breakdown. The Vulkan path was verified live under Xvfb
  (`xvfb-run -a -s "-screen 0 1920x1080x24" dao-game … --activate --width 1920
  --height 1080`) with an `import` root capture showing the lit character in
  the stone room behind the UI panel and no black bars.

## Remaining gaps

- Haze wisp lands mid-left vs retail upper-right near the panel (fx emitter
  placement/camera-dependent).
- The baked UI panel edge sits at logical x=492 (48% of the 1024 stage); retail
  at ~1.94 aspect puts it at ~0.63 of screen / ~36% width, which matches the
  height-scaled right-anchored layout (532/768 = 0.693 height -> 0.643 screen
  edge at 1.94, 0.610 at 16:9).
- The stage is still rendered in software; a GPU quad path would remove the
  ~10 ms CPU frame budget from the live menu.
