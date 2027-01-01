# Phase 172 — Chargen slider integrity and frame-spike removal

## Bug: stale GPU resources on rapid chargen changes

Symptom (live Vulkan path): changing hair style could also change skin colour and
paint a tattoo on the face; changing eye size on an elf could change skin tone,
complexion and even the visible class outfit/armor; rapid preset changes
corrupted the armor texture; the corruption followed the user after switching
back to a human. The software (`--software`) fallback never reproduced it.

Root cause: `VulkanBackend` caches GPU images/descriptors by `const Texture*`
and vertex/index buffers by `const MeshData*`. `build_player_body` creates a new
`PlayerBody` on every slider tick and the previous body is destroyed; glibc
reuses the freed blocks immediately. A new texture at the same address with the
same dimensions/mip flag and default `revision == 0` matched `image_slots_`
and returned the old face/armor texture (skin/tattoo/class textures from an
earlier body); a `MeshData` at a reused address with the same counts could
return old buffers when not marked dynamic. Fast changes increase how often the
allocator recycles those addresses, and switching race/class keeps recycling
them.

Fix: every `Texture` and `MeshData` carries a monotonic `instance_id`
(`next_resource_instance()` in `dao/render/render.hpp`; copy assigns a new id,
move preserves it). `VulkanBackend::ensure_image` re-uploads when the id changes
(same-shape images are updated in place; shape changes destroy/recreate the view
and bump `texture_generation_` so descriptor sets refresh), and
`mesh_slot` treats an id mismatch as a new object (dynamic mapped buffers are
rewritten in place when they fit, otherwise recreated). Regression test in
`native/tests/vulkan_render_tests.cpp` placement-news a `Texture` and a
`MeshData` at the same storage with different content and checks the rendered
pixels change.

## Bug: frame spikes when changing sliders

Measured live on an elf male under Xvfb: a slider click rebuilt the whole
`PlayerBody` in ~110–150 ms every tick. Profiling (`DAO_PLAYER_PROFILE`, same
profile output as `DAO_CHARGEN_TIMING`):

- 57 ms: `load_diffuse` decoded every body/armor material DDS again per rebuild.
- 22 ms: morph-target head meshes re-read/reparsed per rebuild (cache was local
  to the build).
- 15 ms: `bake_morph_face_texture` (age/stubble DDS reload plus single-thread
  pixel passes), repeated even for eye/nose sliders that do not change the face.
- 11 ms: `apply_morph_face_normal_map` re-decoded/unpacked the head normal DDS.
- 4–5 ms: base mesh `.mmh`/`.msh` parse + `build_render_model`; ~10 ms idle
  `.ani` parse; live vertex copy out of the accumulator batches.

Fixes:

- `PlayerBody` materials now use the persistent `material_resource_cache()`
  keyed by material name (decode diffuse/tint once; normal/specular are not
  sampled by player items, and `load_area_materials` now replaces any cached
  partial entry with its full pack). Shared stable texture addresses also
  remove repeated GPU uploads.
- `load_player_idle_clip` caches the parsed `mh_m.p.ani` once.
- Base body meshes (`mmh`/`msh`/`RenderModel`/`SkinData`/skeleton) are cached by
  mesh name (bounded clear at 192 entries); morph-target `RenderModel`s are
  cached by target name and missing targets are decoded in parallel across up
  to 8 threads before weighting (bounded clear at 256).
- Baked face textures are cached in a bounded (8) shared-owner LRU keyed by the
  complete `FaceShadeInputs` state (material name, skin diffuse/normal/age,
  facial-hair/tattoo masks/weights/colours, age weight); shape sliders and
  hair/beard style changes that leave the face palette identical hit the cache
  with a stable GPU texture pointer. `apply_tattoo_layer` and face pixel passes
  run row-parallel across cores; age/stubble/tattoo DDS loads use a bounded
  decoded-DDS cache.
- Processed face normal maps are cached (bounded LRU) by normal name + age
  normal + age weight; `apply_morph_face_normal_map` accepts a shared normal map
  and only re-decodes when the source actually changes.
- `PlayerBody` live meshes move the accumulator batch vertex/index vectors
  instead of copying them.

Result (live Vulkan, 1280x720): steady slider ticks rebuild the body in
~1.9–2.6 ms + portrait 2.2–2.5 ms + Vulkan CPU frame ~1–2 ms (was 110–150 ms);
eye/nose/mouth/jaw/neck/hair-style sliders are ~2.6 ms; skin tone/complexion,
preset and first-use hair/outfit material changes have one-time cold costs
~15–40 ms per unseen asset (first handoff of the chargen stage still loads the
room/character/fx GPU resources once, ~20–40 ms on its first two frames). The
software fallback still runs its capped CPU raster path (~28 ms at 781x720).

## Also fixed

- Clicking the left part of the appearance category list (stage x 367–491,
  which overlaps the left 3D preview field) used to start the turntable drag
  instead of selecting the category. `kChargenDragRight = 366` now limits orbit
  drags to the preview field left of the category list.

## Verification

- `cmake --build native/build -j 8` clean.
- `ctest --test-dir native/build --output-on-failure` 56/56.
- `.venv/bin/pytest -q` 529 passed, 20 skipped.
- Live Xvfb Vulkan runs (`--width 1280 --height 720 --documents <scratch>`)
  driven with XTest: rapid hair style / preset / eye-size / skin tone /
  complexion changes, then race switch back to human: screenshots show
  coherent face/skin/hair/armor with no wrong face texture, tattoo or class
  armor swap; body rebuild logs ~2.6 ms/step. Same sequence with `--software`
  also coherent (it was never affected by the GPU cache bug).
- New regression in `native/tests/vulkan_render_tests.cpp` covers address reuse
  for both `Texture` and `MeshData`; passes in ctest.
