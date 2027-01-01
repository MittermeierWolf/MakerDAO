# Phase 167 — Real `char_stage` stone-chamber backdrop for the chargen preview

> Superseded by phase 171 (`docs/native/phase-171-chargen-live-stage.md`): the
> baked backdrop plate and the separate studio character render were replaced by
> a single live `ChargenStage` frame (room + character + shadow + haze under the
> retail camera/lighting). Kept as the historical record of the baked plate.

## What changed

- Added `viewer/chargen_backdrop.hpp/.cpp`:
  - `build_chargen_backdrop(manager, width, height, out_rgba)` resolves the
    shipped `char_stage.are`, reads its `Layout` environment (`oth999d`), finds
    the `char_player` waypoint, assembles the room with the existing
    `assemble_area_rooms` path (three `hro_partypkr_arch` stone wall/column
    panels + `hro_partypkr_floor` flagstone floor; `fxe_` effects skipped), loads
    materials via `load_area_materials`, and renders the room once with the
    software backend into an opaque 340x700 RGBA plate.
  - Camera matches the retail stage composition: eye opposite the `char_player`
    waypoint (render-space target `(x, z, -y)`), yaw π looking at the front of
    the arches, pitch 0.22, distance 5.4, vertical FOV 0.9, aspect matching the
    preview panel. This frames the stone wall/column behind the character and
    the slab floor under the feet.
  - Lighting uses the shipped `el_lr_new_day2` paperdoll light rig's level
    (`*_L`, domain-2) lights at reduced strength plus an overhead warm stage key
    (floor pool) and low ambient; the software backdrop bypasses the baked room
    lightmap attenuation that otherwise crushed the wall/floor to black in the
    preview. A low-key exposure lift + soft edge vignette grades the plate to the
    retail chargen mood and blends it into the dark UI.
- `dao-game` chargen preview:
  - builds the backdrop lazily once when the first preview renders (no per-frame
    room/materials/asset work);
  - composites the transparent character `render_paperdoll` RGBA over the
    opaque backdrop before uploading/setting the preview texture;
  - CPU fallback and the GPU menu path both receive the composited opaque image.
- `dao-chargen-shot` builds the backdrop once and uses the same compositing;
  env hooks: `DAO_CHARGEN_BACKDROP_DEBUG` logs readiness,
  `DAO_CHARGEN_BACKDROP_DUMP=<path>` writes the raw 340x700 RGBA backdrop.
- `dao-area-view`: fixed the early "nothing to render" exit so `--rooms` (and
  `--props`) areas with zero static area objects/creatures can render, which
  made `char_stage` renderable for validation/baking.

## Verification on the real install

- `dao-chargen-shot` logs `chargen backdrop: ready (952000 bytes)` (340x700x4)
  and captures `00_race_initial`, `02_appearance`, etc.
- Backdrop plate inspection: stone block wall with visible mortar courses,
  fluted column + capital/ledge, large flagstone slab floor with perspective
  seams, warm low-key lighting and dark edge vignette; no black void.
- Composite screenshots (`00_race_initial`, `02_appearance`) show the character
  standing in the chamber with the wall behind and floor underfoot, matching the
  original chargen reference composition/mood (dark stone wall/column/floor
  behind a brightly key-lit full-body character); no seam/halo around the
  character, no HUD in the backdrop, preview panel edges blend to dark UI.
- Preview render timing with `DAO_CHARGEN_TIMING=1`: ~5.5–7.7 ms per 340x700
  render+frame in the shot tool (backdrop is built once before the sequence,
  not per frame); per-frame work after that is only character render + a
  straight-alpha composite pass over the fixed plate.
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped.

## Notes

- The backdrop uses the real chargen stage assets (`char_stage.are`,
  `oth999d` room layout, `hro_partypkr_*` meshes, `hro_party_pkr_master.mat`,
  `hro_party_pkr_d/n/s.dds`) read read-only from `DAO_ROOT`; nothing extracted is
  committed. The retail dynamic paperdoll lighting on the room is approximated
  with the shipped light-rig data plus a tuned key/exposure grade rather than
  running the game's GPU lighting rig.
- Character and backdrop still use separate cameras/composition (character is
  the existing paper-doll camera; backdrop is the char_stage room plate), so
  floor contact shadow is still absent; that is the remaining grounding item.
