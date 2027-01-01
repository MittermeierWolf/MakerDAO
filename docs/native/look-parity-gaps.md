# Visual look parity gaps — Castle Cousland hall

Comparison of `native/build/scratch/original_look.jpeg` (retail DAO, 3839×2097)
with `native/build/scratch/reimplementation_look.jpeg` (walking view,
3829×2139). Evidence comes from the two stills, the renderer source
(`native/shaders/dao_simple.frag`, `native/src/render/vulkan.cpp`,
`native/src/viewer/lighting.cpp`, `native/src/viewer/hud.cpp`), and the
extracted original shaders in `native/build/scratch/lightsrc/`
(`tonemapshader.psh`, `bloomblend.psh`, `illuminationmask.psh`,
`lightprobeproj.psh`, `da_bloom.ffx.xml`).

## Measured difference

Whole frame (ImageStat on the JPEGs):

| metric | original | reimplementation |
| --- | --- | --- |
| mean RGB | 69 / 53 / 48 | 74 / 68 / 62 |
| mean luma | 57.3 | 68.7 |
| luma std-dev | 43.5 | 30.6 |
| luma p5 / p50 / p99 | 6 / 48 / 208 | 30 / 64 / 183 |
| pixels ≤ 5 % luma | 4.65 % | 0.17 % |
| R : G ratio | 1.31 | 1.09 |

Zone samples (fraction boxes, indicative — framing differs slightly):

| zone | original RGB / L | reimplementation RGB / L |
| --- | --- | --- |
| centre torso | 105 / 77 / 61 · 84 | 74 / 61 / 56 · 64 |
| hearth area | 58 / 44 / 42 · 48 | 114 / 90 / 79 · 96 |
| left pillar | 70 / 53 / 53 · 58 | 77 / 70 / 72 · 72 |
| upper wall | 72 / 67 / 72 · 69 | 65 / 61 / 66 · 62 |

So the gap is not only gamma/AA: blacks are lifted (p5 30 vs 6), highlights are
capped (p99 183 vs 208), the frame is cooler (R:G 1.09 vs 1.31), characters are
underlit/cool, and the hearth is roughly twice as bright as the original's
while the rest of the room is flatter.

## Gaps to implement (impact order)

### 1. Post-processing: exposure/tonemap + bloom + display gamma

**Status (phase 108, fixed):** the emitted white squares were additive
particle cards drawn with `ONE/ONE` instead of the original `SRC_ALPHA/ONE`
blend and `alpha = min(alpha, max(rgb))` clamp (`vfx0_addv.psh`); fixed in
both Vulkan and software paths, regression test added, see
`docs/native/phase-108-additive-card-blending.md`. Measured still after the
fix: RGB 68.8/54.7/38.1, luma 57.0, std 31.3, p5/p99 7/172, 0 % pixels >250.

**Status (phase 107, implemented on Vulkan):** HDR RGBA16F scene target, bloom
mask/downsample + separable Gaussian + composite, calibrated display curve,
Video Gamma slider wired (exponent mapping), Framebuffer effects toggle and
Options apply wired in the viewer. Measured still after the change: RGB
69.8/56.2/39.8, luma 58.4, std 35.1, p5/p99 7/198, R:G 1.24 (baseline
68.0/63.7/51.9, luma 63.6, std 29.5, p5/p99 19/173, R:G 1.07; retail
69.3/52.9/48.3, luma 57.3, std 43.5, p5/p99 6/208, R:G 1.31). Dead end
measured: forcing the retail B:G ratio on this different framing (B gain
~1.28) turns stone magenta, rejected. Fire core still clips sightly more than
retail. Details: `docs/native/phase-107-hdr-post-chain-gamma-aa.md`.

- Renderer draws to one `VK_FORMAT_R8G8B8A8_UNORM` colour attachment with
  `VK_SAMPLE_COUNT_1_BIT`; the transform is inline at the end of
  `dao_simple.frag`: `pow(shaded, 1/1.35)`, then `*= vec3(0.95, 1.0, 1.12)`,
  then contrast 1.06 about 0.5. No HDR target and no post pass.
- Original pipeline: float scene target → `da_bloom.ffx` (`EndFrame`):
  2× downsample (`Downsampled16`), illumination mask (`illuminationmask.psh`:
  desaturate by luminance `c2=(0.2125, 0.7154, 0.0721)`, brightness 0.5 /
  contrast 0.5, multiply back), separable Gaussian H+V (2 targets, blur
  widths 2), `bloomblend.psh` additive with `GlowIntensity` 0.25; then
  `tonemapshader.psh` (eye-adaptation: samples scene + adaptation texture,
  luminance `dp4` with `c0`, reciprocal scaling, `saturate`) and the display
  gamma driven by the Video "Gamma" option (default 0.50).
- The inline blue bias (`vec3(0.95, 1.0, 1.12)`) cools a frame that the
  original grades warm, and `pow(x, 1/1.35)` is what lifts the shadows so
  blacks never land. Implement the real chain: RGBA16F target, bloom chain,
  exposure/tonemap, display gamma from `OptionsSettings::gamma`; calibrate
  the whole-frame stats above back to the reference.
- The fire is over-bright partly because there is no exposure/bloom roll-off
  and the additive fire cards are hot (hearth zone L96 vs 48). Re-check the
  `0.5` additive scale from phase 101 together with the post chain.
- Wire Video "Framebuffer effects" to the bloom toggle and the Gamma slider
  live (phase 102/104 currently only store them).

### 2. Anti-aliasing + options wiring

**Status (phase 107):** MSAA 2x/4x/8x on the HDR scene target with resolve,
selected by `VideoOptions.AntialiasIndex` and applied live (recreates the pass/
targets on the next frame); gamma / framebuffer effects / AA read from
DragonAge.ini at viewer startup and from the Options OK callback. FXAA is not
implemented.

- No MSAA (`samples = 1`) and no FXAA/resolve pass. Add MSAA on the offscreen
  target and/or FXAA on the final pass, driven by the Video "Anti-aliasing"
  setting (default Off in `DragonAge.ini`).
- Confirm `vsync`/audio volume/AA/gamma settings from phase 102 actually
  reach the renderer; they are documented as later wiring.

### 3. Shadows / occlusion

**Status (phase 178, implemented on Vulkan):** two-partition near/far runtime
shadow maps with the retail `static1.psh` sampling (5-tap near / 4-tap far,
split blend, directional N.L floor), `TwoPassBlurShadows` coverage filter,
room `dynShadow*` records, ARL exterior sunlight + angle clamp, per-mesh
`mshh` cast/receive flags, and interior static-caster exclusion. Details and
verification: `docs/native/phase-178-runtime-shadow-maps.md` and
`docs/reverse-engineering/phase-178-runtime-shadow-maps.md`. Measured exterior
(`arl100ar_redcliffe_village`) shadow-on vs shadow-off mean abs diff 0.0102
normalized; debug shadow factor shows clean character/fence/building shadows
with no acne. Interior `bhn100ar_castle_cousland` uses the room's straight-down
shadow direction, leaving only under-foot fragments.

Remaining:
- The software backend keeps the legacy unshadowed path (Vulkan-only feature).
- Baked static shadow-partition maps (`smpShadowPartition1/2`) remain folded
  into the room lightmap; the runtime partition is sampled instead.
- Character/feet contact AO, light-probe cubemaps and the retail dynamic light
  slot distinction are still open (lightmap RGB alone carries baked occlusion;
  the port's four uniform lights are the static group and are shadowed as one).

### 4. Light probes/cubemaps and character (`_lc`) lighting

- `lightprobeproj.psh` samples a cubemap (`texld ... s10`) for irradiance;
  the code comments and phase 101 Known limits say there is no probe
  (`aur_cmLightProbe0`) sampling and moving actors use the room `_ll` `nalt`
  ambient as stand-in fill. Specular has no environment probe either.
- Result: armour/metal is matte grey, faces are evenly cool-lit, and there is
  no warm fire rim on shoulders/hair (torso RGB 105/77/61 vs 74/61/56).
  Implement `probeGroup` cubemap irradiance + environment specular for
  actors, and use the `_lc` figureStatic/figureDynamic recipe for moving
  actors.
- `level_lighting_for_room` sorts `level_lights` by `reach × colour` and
  keeps four. Verify the hearth's dynamic light (`levelDynamic`) survives
  that cut and that its colour/reach match the `_ll` groups (the original's
  warmth is largely the fire light); compare `DAO_LIGHT_DEBUG` output with
  the room data.

### 5. Player appearance / equipment

- Original player: short swept dark hair, stubble, layered armour (segmented
  pauldrons, riveted cuirass, crossed studded leather straps, scale/lamellar
  skirt, trousers, knee plates) and a sword hilt over the right shoulder.
- Reimplementation player: shoulder-length centre-parted brown hair and
  goatee, bare biceps and thighs, fringed leather strip skirt, embossed
  greaves, and a blade sticking out nearly horizontal behind the shoulder.
  This reads as the `player_placeholder_human_m` template rather than the
  origin player.
- Render the real origin player (`HM_CPS_P01.mop` head/hair + the UTC
  `Equip_ItemList` armour and weapon appearance sockets) so the body, outfit,
  hair and back weapon match the retail frame.

### 6. HUD / UI

- Original screen has two circular party portraits top-left with rings/stance
  icons, the top-centre icon menu bar (~8 icons) and a top-right circular
  minimap labelled "Castle Cousland".
- `draw_hud_overlay` only draws debug strings (`AREA`, `MODE`, `EYE`, ...);
  there is no party-frame, menu-bar or minimap art, and the debug text is
  visible by default. Build the in-area HUD from the shipped GFX assets
  (minimap projection can use the ARL `minimap_lower_left`/`upper_right`
  GFF fields 3138/3139), and keep the debug overlay behind `--debug`.

### 7. Camera framing

- Original frames the player about knee-up (character ~55 % of frame height);
  the reimplementation shows head-to-toe at smaller scale.
- The walk camera uses a fixed vertical FOV of 0.9 rad (`camera_projection.cpp`)
  and `--distance`; match DAO's default follow-camera distance, pitch, target
  height, shoulder offset and FOV, and verify wheel-zoom framing.

### 8. Scene / actor state

- Original has a tight group of two figures at the left pillar and a
  dark-armoured man right of the player near the lattice; the
  reimplementation shows four figures at the left and no right-side man.
  Check actor placement/visibility/room assignment (and equipment) so the
  scene contents match the retail frame.

### Minor / open

- `da_dof` / `da_bloom` cutscene framebuffer effects are still unrendered
  (not visible in this frame).
- Face normal maps remain skipped (phase 101 Known limits).
- AtmoData fog is applied in the shader, but the original's visible haze is
  mostly bloom/exposure; revisit after the post chain.
- Vulkan sampler already does trilinear + up to 8× anisotropy; the original's
  "Texture Medium" setting is softer, so re-compare filtering once the grade
  is fixed.
