# Phase 108 — Additive particle cards (white-square light artifacts)

## Symptom

Light sources rendered with hard, flat white **squares** around lanterns,
bonfires and window light shafts (`square.jpeg`, `square_bonfire.jpeg`,
`square_windows.jpeg`): `fxe_fire_*` and window/day-beam emitters use additive
particle cards whose texture supplies the shape through alpha (or through a
near-black RGB mask) and the renderer painted the whole billboard quad.

## Root cause

The extracted original pixel shader `vfx0_addv.psh` (also used by
`ContactSheetAddv`) is:

```
texld_pp r0, v0, s0
mul_pp r0, r0, v1          ; vertex colour
mul_pp r0, r0, c0          ; material colour
max_pp r1.x, r0.x, r0.y
max_pp r2.x, r1.x, r0.z
min_pp oC0.w, r0.w, r2.x   ; alpha = min(texA*colourA, max(rgb))
mov_pp oC0.xyz, r0
```

so the additive blend state is `SRC_ALPHA / ONE`, and a card's alpha is
clamped to its brightest colour channel. The reimplementation had three
mismatches:

- Vulkan additive pipelines used `ONE / ONE` (texture/vertex alpha ignored),
  so white-RGB shape-in-alpha cards (`dot_blur.dds`, used by `dotblur_add`
  glow/embers/fire Glow emitters) painted their opaque square.
- `fx_fireflamefb*`, `fx_fireringfb*`, `fx_firetorchfb*`, `fxe_day_beam`,
  `fxe_day_dust_shine` and `fxe_day_sunshine` textures carry their shape in
  RGB or alpha; with `ONE / ONE` stacking 7–10 overlapping cards drove the
  whole quad (including its dark border texels) above white, showing the
  billboard edge as a hard square/rectangle.
- A `dotblur` RGB-premultiply hack in `room_assembly.cpp` worked around the
  missing blend state but gave a squared falloff and still left every other
  additive material broken.

## Fix

- Vulkan additive blend state (`mode 2`) is now `VK_BLEND_FACTOR_SRC_ALPHA` /
  `VK_BLEND_FACTOR_ONE`; alpha blend factor stays `ZERO / ONE`.
- `dao_simple.frag` clamps additive draws' output alpha with the original rule
  `min(out_alpha, max(shaded.rgb))` (tagged per draw through the unused
  `fog_params.w` frame slot, set from `pending_additive_`).
- Removed the `dotblur` premultiply hack and the temporary `DAO_FX_DEBUG`
  print from `room_assembly.cpp`; `dot_blur.dds` is uploaded as authored and the
  blend state supplies the shape.
- The software renderer (`render.cpp`) mirrors the same rule for parity:
  `source_alpha = min(texA * colourA, max(rgb))`, then adds `colour * alpha`.
- Regression test (`vulkan_render`): a 64x64 white-RGB texture with a 24x24
  opaque alpha square drawn additively must leave the quad corners black
  (both backends) and the opaque centre at 255.

## Verified

- `cmake --build native/build -j 8` clean; `ctest --test-dir native/build`
  51/51 passed; `.venv/bin/pytest -q` 513 passed, 17 skipped.
- Test output: `additive card centre 255 255 255 corner 0 0 0`.
- Castle hall still (`bhn100ar_castle_cousland`, neutral gamma, 4x MSAA,
  `--no-hud`): RGB 68.8/54.7/38.1, luma 57.0, std 31.3, p5/p50/p95/p99
  7/55/111/172, 0.00 % pixels >250 (before this fix: p99 198, 0.56 % clipped).
  Vision on the new still: no hard-edged white squares, rectangular glow
  quads or billboard edges; fire reads as a soft warm plume with bloom.
- Wall fire close-ups at the `fxe_fire_l_ns_p` lantern (`--at -48.5 -6.01
  1.25`): no white squares/rectangles, glow fades organically into stone.

## Known limits

- `Additive_DBA`, `ChunkyAddv`, `Blend_DBA`, `VolTexBlend` and distortion
  particle flavours still fall back to the simple/legacy material path (their
  own original shaders exist; not needed for the static light sources here).
- `frame.fog_params.z/w` are now reserved (z zero, w additive tag); the fog
  model only uses x/y.

## Follow-up — flame sheet anchor and the faint square/cube border

Two regressions from the first centring attempt were fixed:

- **Fire dropped below the bowl:** centring *every* `fire_small` card put the
  flame/fire-ring contact-sheet sheets half a metre below their emitter base.
  Hanging-lamp flame/fire sheets rise from their emitter (bottom-anchored, as
  before); only the radial `dotblur` Glow halo is centred on its authored
  offset (+0.314 m). `instance.bottom_anchor = fog || (lamp_flame &&
  !radial_glow)`; verified the flame sits in the lantern neck under the cap.
- **Thin square/cube border around the glow:** `dao_simple.frag` wrapped UVs
  with `fract(in_uv)` before `texture()`. At a billboard's quad edge, helper
  invocations just outside the triangle extrapolate UV past 1.0; `fract`
  wraps that to ~0.0 across the 0/1 seam, the derivative explodes and the
  hardware picks the 1x1 mip, which holds the averaged glow colour — drawing a
  bright one-pixel quad border around every additive card (the "almost
  invisible cube"). Removed `fract()` for the diffuse/tint-mask/normal/spec
  samples and rely on the sampler's REPEAT address mode, which wraps without a
  derivative discontinuity. Verified with an isolated FX-minus-noFX diff at
  the close camera: the straight quad border is gone and the halo falls off
  softly on all four sides (test suite 51/51, pytest 513 passed, 17 skipped).

## Follow-up — torch/lamp glow placement above the fixture

`light_source.jpeg` showed the hanging lantern (`fxe_fire_small_p`) emitting
its warm glow above the cap instead of at the flame. Root cause:
`room_assembly.cpp` marked every `fire_small` emitter as `bottom_anchor`, which
skipped the `-0.5 * card_height` centering offset. The authored `Glow`
(`dotblur_add`) emitter already sits at +0.314 m (its own `trsl`) with a 1.25 m
card, so anchoring its base at the bowl pushed the whole glow card above the
lantern roof and lit the ceiling/beam above. Centering the radial glow on its
authored offset (while keeping the fire sheets bottom-anchored — see the
follow-up above) puts the glow back around the cage, keeps the flame sheet in
the neck under the cap, and leaves the beam above dark. Verified by re-rendering
the hanging lantern at `hrt201d_10` (`--at -54.9 56.21 6.05 --distance 2.2
--yaw 3.14159 --pitch -0.05`, 640x480) before/after and by FX-filter renders
(dotblur / torch flame / ring / base sheets).
