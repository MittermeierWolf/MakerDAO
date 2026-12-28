# Phase 101 — Lighting parity with the original Static1 / Ch1 model

## Symptom

The reimplementation rendered meshes with their baked lightmaps only as a
per-vertex RGB multiplier; there were no real-time room point lights in the
fragment shader, no normal maps or specular masks, no per-room ambient fill for
characters, and no display tone/gamma pass. Interiors read flat and muddy next
to Dragon Age: Origins even though the level geometry and textures were the
same assets.

## Original lighting model (from the shipped shaders and DAODecomp)

Disassembled `.fxo` shaders (Wine `D3DDisassemble`, kept in build scratch, not
committed) and the `Static1`/`Character` `.mat.xml` parameter sets show:

- `static1.psh`: baked lightmap sampled with the second UV through
  `mml_vLightmapOffsetAndScale` (`smpLightmap`); its RGB is added to the
  lighting sum and its alpha scales the static-light group. Per-pixel normal
  map (`smpNormalMap`, DXT5nm), specular mask (`smpSpecularMask`, rgb mask and
  alpha gloss exponent `alpha * 255 + 1`), up to three static point lights plus
  one dynamic light (registers `g_vLightParams`), a directional sun slot,
  `g_vLightParams` ambient, and a Blinn specular term scaled by `3.0`,
  `mml_vFalloffParams` grazing-angle fade and `mml_fSpecularReflectionMult`.
  Point attenuation is `cos²(0.5π · saturate(d/reach))` (`static1.psh` lines
  44-51 / 73-80). Output ends in `tonemapshader.psh` / `bloomblend.psh`.
- `static1.vsh` feeds the per-vertex light vector and second UV; DAO materials
  declare `mml_tLightmap` (`smpLightmap`), `mml_tDiffuse` (`smpDecal`),
  `mml_tNormalMap`, `mml_tSpecularMask`, `mml_vFalloffParams` and
  `mml_fSpecularReflectionMult`.
- `ch1.psh` uses the same constant layout (`g_vLightParams`, `mml_vFogParams`,
  `mml_vTintColor`, `mml_vTintMaskColours`, cubemap reflection, specular mask)
  and the `Character.mat` tint formula `(1 - a) * saturate(colour / (1 - rgb))`.
- DAODecomp `LightManagerDefault::ChooseForPoint/ChooseForLevel/ChooseForMoving`
  and `LightState::SetSunOf`: level geometry uses the room `_ll`
  `levelStatic` group plus `levelDynamic`; moving actors use `_lc` recipes
  (`figureStatic`/`figureDynamic`); `RenderContext` ambient is zero for moving
  actors, with `probeGroup` supplying indirect fill. Room ambient from `_ll`
  `nalt` in `hrt201d` is `(0.225, 0.225, 0.2475)`.
- `IAreaLayout` reads the `ARL` `AtmoData` struct: fog colour `(0.16, 0.19,
  0.16)`, intensity `0.0083`, cap `0.65` in `hrt201d`; `static1.psh`
  `mml_vFogParams` is an `exp2(-d²·intensity²)` mix clamped to `1 - cap`.
- Mip/alpha check on `hrt201d_Room1000.dds` / `Room400.dds`: lightmap alpha is
  a sparse illumination mask (most texels near 0, valid islands near 1), so
  static point lights must be scaled by it instead of adding at full strength.

## What changed

- **Vulkan fragment/vertex shaders** (`native/shaders/dao_simple.{vert,frag}`):
  - New world-lit branch when `frame.lighting_flags.x` is set. Evaluates all
    room point lights (4 slots) with the exact `cos²(0.5π·d/reach)` falloff,
    per-pixel surface normal with a derivative tangent basis and DXT5nm normal
    map, Blinn specular with the specular mask's gloss exponent, grazing fade
    from `mml_vFalloffParams` and `3.0` gain, lightmap RGB + alpha-masked
    lights + ambient, a display gamma (`1/1.35`) and a mild cool-shadow /
    contrast grade matching the original's post pass, then `AtmoData` fog.
  - Characters use the same world-lit branch with their `_lc` lights; the
    legacy vertex-light branch stays for unlit/flat/HUD/parity draws.
  - Doors/static props now use the same room lights, normal/spec maps and fog.
- **Renderer data path** (`render.hpp`, `vulkan.cpp`, `render.cpp`):
  - `Vertex` carries lightmap atlas UVs (`u2/v2`); `DrawItem`/`WorldLighting`
    carry four lights, ambient, view position, material maps, falloff and fog.
  - `FrameUniforms` grew to the full Static1 block (100 floats) with the UBO
    visible to both vertex and fragment stages.
  - Texture descriptor layout now has five combined image samplers (diffuse,
    tint mask, lightmap, normal, specular). The texture-set cache keys the full
    five-texture combination and shares decoded images (`ensure_image`) instead
    of re-uploading per draw; the descriptor pool ceiling is raised to 8192
    sets (8192 × 5 samplers).
  - Material resources (`MaterialResources`) are decoded once per material name
    and shared across batches; `load_material_shading()` parses the `.mao` for
    `mml_tNormalMap`, `mml_tSpecularMask`, `mml_vFalloffParams` and
    `mml_fSpecularReflectionMult`; DXT5nm normals are unpacked at load.
  - Room batches are bucketed by (material, room id, lightmap atlas) so each
    draw gets the right `_ll` light set and atlas; `level_lighting_for_room()`
    converts the area z-up lights to the renderer's Y-up space and picks the
    four strongest.
  - `SceneFog` parses `AtmoData` from the ARL and applies fog to every
    world-lit item (static, props, actors, player, doors).
  - `actor` and `player` draws resolve character lighting once per actor and
    pass camera position for specular; moving actors receive the room `_ll`
    ambient as stand-in probe fill.
  - CPU software rasteriser interpolates `u2/v2`, samples the lightmap atlas
    per pixel and applies the same fog mix (no normal/specular in the software
    reference).
  - Additive point FX cards are scaled to 0.5 so dozens of stacked brazier
    sprites keep readable flame structure instead of clipping the hearth to a
    white blob (oriented sun-beam cards stay full strength).
- **Diagnostics**: `DAO_LIGHT_DEBUG` now prints the resolved level lighting
  (room id, light count, ambient, lightmap presence) for the first batches.

## Verification

- `cmake --build native/build -j 8`: clean; `ctest --test-dir native/build
  --output-on-failure`: 50/50 passed including `vulkan_render` software/Vulkan
  parity and `render` tests.
- Stills (`bhn100ar_castle_cousland` hall at `-48.5 -5.93 1.2`): mean RGB
  went from warm/dark flat to `83/69/66` against the reference interior
  screenshot's `86/77/72`; `vision_analyze` reports warm fire/cool stone
  separation, visible stone normal relief and readable layered flame after the
  additive scale; no black/NaN or lightmap-bleed artifacts.
- Phase 107 implements the HDR post chain, bloom, display gamma and
  anti-aliasing, and wires the Video Gamma / Framebuffer effects / AA options
  to the Vulkan backend; tests and docs in
  `docs/native/phase-107-hdr-post-chain-gamma-aa.md`.
- Tavern (`arl150ar_tavern`) at eye level: 16 actors render lit by the room
  ambient/lantern rather than black/flat, with no visible seams.
- Performance (Vulkan `DAO_DRAW_PROFILE=1 DAO_FRAME_STATS=1`):
  `den360ar_slaver_compound` line cut steady state still shows ~0.25 ms static
  / ~0.51 ms actor host draw (previous phase ~0.50 ms actor), `refresh_bodies`
  ~1.3 ms, `sample_playback` ~0.48 ms; 1080p present remains vsync-bound at
  ~8 ms/frame. Load cost for `bhn100ar` (191 materials) is ~5.8 s cold and
  ~1.33 GB peak RSS after decoding normal/specular maps for all visible
  materials; this is the main cost of parity.

## Follow-up fix: character textures after batch-key split

The per-(material, room, lightmap atlas) accumulator split stores composite
map keys (`material#R<room>#L<atlas>`). `ActorBody::finalize` and the player
setup still looked up `materials.get(name)` using the map key instead of
`batch.material`, so every character material miss-resolved to a missing `.mao`
and used the white fallback texture (the static hall batches were unaffected).
Both now resolve `batch.material` (falling back to the map key only when a
batch has no material), including the face/morph material lookups and debug
names. Verified on the `bhn100ar_castle_cousland` intro cut and walking frame:
skin, hair, faces and clothing textures are back; the hall lighting is
unchanged.

## Known limits

- No cubemap/reflection probe (`aur_cmLightProbe0`) sampling; specular uses the
  light solutions and specular mask only. No baked static shadow partition
  (`smpShadowPartition1/2`) maps; lightmap RGB carries the baked occlusion.
- Face normals stay morph-baked/vertex-applied; face normal maps are skipped.
- Rooms without an `_ll` set use a 0.22 neutral ambient fallback.
- ARL directional sunlight is parsed into `SkySettings` but the chunked
  exterior layout path (`EnvAreaChunkIsChunk`, layoutType 1) is not wired to
  the new world-lit branch yet; the tested castle/tavern interiors are
  layoutType 2 where `LightManagerDefault::GetSun` returns zero level colour.
