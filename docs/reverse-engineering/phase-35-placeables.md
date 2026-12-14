# Phase 35 — Placeables (placed props)

Source: retail installation (read-only), test area
`urn200ar_ruined_temple`.

## What a placeable is in the data

A placed object with `kind = placeable` in the `.are` points to a `.utp`
template, which is **GFF3** (`UTP V3.28`, not GFF4 — the "missing GFF signature"
error appears if you pass the payload to the GFF4 reader). The field of interest is
`Appearance` (integer), and it is a **row id** of `placeable_types.gda`.

Measured in `urn200ar_ruined_temple.are`: 64 placeables, all with
`TemplateResRef` filled. In `urn110cr_genitivi`-style fixtures there is nothing
special; the path is always `.are` → object → `.utp` → `Appearance` → table.

## `placeable_types.gda`

GFF4, winner `packages/core/patch/patch003.erf`, **527 rows** (ids 0..526),
**525 with a model** — ids `0` and `16` are the "Invalid" rows without a model.

| column | meaning | example |
| --- | --- | --- |
| `10005` | appearance id used by the `.utp` | `225` |
| `10006` | display name | `Area Transition, Tevinter, Large` |
| `10008` | mesh base, **already with the variant suffix** | `PLC_LrgWdDrR_01_0` |
| `10009` | animation base (`.anb`), empty in most | `prb_wpnstd.anb` |

Verified examples:

- `225` → `PLC_LrgWdDrR_01_0` (large Tevinter door)
- `63` → `PLC_CabinetOrn01_0`, animation `prb_wpnstd.anb`
- `178` → `plc_tevbrazier1_0` (brazier)

**Recorded pitfall:** `10008` already ends in `_0`. The creature path
appends `_<n>` to the base name; doing the same here generates
`plc_lrgwddrr_01_0_0.mmh`, which does not resolve. The correct rule is: use the value
as is and only append `_0` when it does not end in a digit.

The meshes resolve as `.mmh` (hierarchy + `.msh`), for example
`plc_lrgwddrr_01_0.mmh` in `patch002.erf` and `plc_lrgwddrr_01_0.msh` in
`modelmeshdata.erf`. Measured extents (game units, ~meters): door
`2.78 × 3.89 × 0.54`, brazier `3.03 × 1.59 × 3.03`, ornate chest
`1.43 × 0.75 × 1.38`. The `.utp` does **not** carry `Scale`; the scale comes from the model.

## Implementation

Python (oracle): `src/dao_port/placeables.py`

- `PlaceableTable.from_document/from_bytes/from_manager`, `lookup`,
  `PlaceableType.mesh_names()`.
- `appearance_of(utp)` reads `Appearance` from the GFF3 root.
- `resolve_placeable(table, appearance)`.

Tests: `tests/test_placeables.py` (6), including the duplicate suffix case.

C++: `native/tools/dao-area-view.cpp`

- `load_placeable_table()` reads the table via `dao::gff4::parse_gff4` (columns
  `10005`/`10008`).
- `--props` flag: for each placeable, resolves `.utp` (GFF3), reads `Appearance`,
  looks up the model, assembles the mesh and accumulates into the same renderer as the creatures,
  with the same placement matrix (`y_up_to_z_up() * placement`).
- Guards: non-finite coordinates and indices outside the vertex range
  discard the prop instead of reaching the rasterizer; textures with absurd
  dimensions are rejected before decode.

Validation: `native/tools/compare_placeables.py` compares the
`PROP <tag> <appearance> <model>` lines from C++ (via `DAO_DUMP_PROPS=1`) with the
resolution in Python, area by area.

## Observed result

`--props --limit 10 --distance 20`: character and large Tevinter door
rendered, clean, in the same frame; 19 materials (18 textured). The
count header of `dao-area-view` still counts only creatures —
props appear on the separate line `props N with model M`.

## Open items

- ~~Props outside the automatic framing~~: now the automatic distance
  also considers the objects within a radius of 10 units of the target and moves away
  enough not to end up inside them (`max(2.4*altura, raio+1)`). The target
  remains the creature closest to the centroid.
- `10009` (`.anb`) is read for the table but does not animate anything yet: doors and chests
  stay static.
- Placeables also exist as `sound`/`stage`/`waypoint`; only `placeable` was
  wired up.
