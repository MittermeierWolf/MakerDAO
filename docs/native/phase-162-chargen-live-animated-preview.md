# Phase 162 — Live animated, drag-rotatable 3D character preview in chargen

## What changed

- `render_paperdoll` (`viewer/portraits.hpp/.cpp`) takes an optional
  `camera_yaw` (default `-0.6` rad = the existing front three-quarter view), so
  the chargen stage can orbit the character around the vertical axis without
  recomputing any camera-relative lighting assumptions (studio lights are in
  model space).
- New `load_player_idle_clip(manager, PlayerBody&)` (`viewer/player.hpp/.cpp`)
  resolves `mh_m.p.ani` and parses it into `PlayerBody::idle_clip`, reusing the
  same clip the walking player already loads in `player_setup.cpp`.
- `dao-game` chargen preview now keeps a persistent `PlayerBody` (plus separate
  body key vs portrait key):
  - body rebuilds only when race/gender/preset/morph overrides change
    (`body_key`); portrait-only changes re-render the 128px head portrait without
    rebuilding the full body or resetting the idle animation;
  - after build, the idle clip is loaded and `advance_animation(0.0, false,
    false)` initialises the pose; every chargen frame calls `advance_animation(dt,
    false, false)` and renders the posed/skinned body with `render_paperdoll`
    using the current `chargen_preview_yaw`;
  - left-drag inside the left stage preview rect (`x 10..350`, `y 40..740` in
    1024x768 stage coordinates) orbits the preview: mouse-down starts a drag
    instead of clicking the menu, mouse-motion adds `delta_x * 0.008` rad,
    mouse-up ends it. Normal clicks outside the stage still drive the UI.
- GPU menu path (`VulkanOverlay`):
  - `ChargenMenu::render_overlay(..., include_preview=false)` can skip the
    static stored preview; `dao-game` now uploads the per-frame preview into its
    own 340x700 `dao::render::Texture` (`chargen_preview_texture`) and inserts a
    quad for it between the base stage quad and the cached overlay UI quad.
    Animation frames therefore only upload the preview texture + rebuild quads
    and never re-rasterise the 1024x768 UI overlay (`chargen_menu.revision()`
    stays unchanged);
  - the texture is preloaded into the overlay backend on first upload.
- CPU SDL fallback path composes the chargen screen each frame while on the
  Chargen screen so the animation/rotation remains live there too (the preview
  keeps going through `ChargenMenu::set_preview`).
- `dao-chargen-shot` now loads the idle clip and poses the body at a default
  preview time of 0.35 s (env `DAO_CHARGEN_PREVIEW_TIME` overrides), and accepts
  `DAO_CHARGEN_PREVIEW_YAW` for capturing a rotated view. It also has an
  optional `DAO_CHARGEN_TIMING` log around `render_paperdoll`.

## Verification

- Real-install `dao-chargen-shot` with `native/build/menu` produced idle-posed
  previews (arms relaxed, natural stance, no T-pose/breakage):
  - default yaw -0.6: 3/4 front view;
  - `DAO_CHARGEN_PREVIEW_YAW=0.6`: character visibly rotated to face the other
    way (vision check: left-facing 3/4, intact limbs/armor);
  - `DAO_CHARGEN_PREVIEW_TIME=0.35` vs `0.7`: preview crop differs in 46,840
    pixels (max channel delta 179), showing the idle clip animates the posed
    body between frames.
- `render_paperdoll` CPU cost measured on this machine: ~4.8 ms per 340x700
  preview (11 samples: 4.05–5.51 ms), compatible with 60 fps preview updates in
  the menu.
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. (No automated GUI drag injection test yet; drag path is
  compiled and the same yaw/pose path is exercised headlessly through the shot
  tool.)

## Notes / still open

- The 128px circular portrait remains a separate static render driven by the
  Portrait group's yaw/pitch/distance/background sliders; the live animated
  turntable is the full-body left-stage preview (like the retail creator's
  paper-doll stage).
- Further polish could add wheel zoom, a subtle rotate cursor/hint, or an
  expression-preview hook on the live body once expression animations are
  decoded.
