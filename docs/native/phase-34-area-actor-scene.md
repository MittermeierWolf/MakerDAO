# Phase 34 — Area actor scene (`dao-area-view`)

First tool that brings the three data paths together in a single frame: placed objects
from an area, humanoid body assembly, and the render backend.

## What it does

1. resolves `<name>.are` and reads the placed objects (`read_area_objects_from_rim`);
2. filters `kind == "creature"` with `TemplateResRef`;
3. resolves `<template>.utc` → `Appearance Data.Appearance_Type` →
   `apr_base.gda`;
4. if the appearance has a `model`, uses `mesh_names()`; if it is humanoid (empty model),
   `assemble_body` (equipment + head + nude slots);
5. for each mesh: `<name>.mmh` → `mesh_name` → `.msh` → `read_render_model`;
6. applies `placement_matrix` **and** the Y-up → Z-up swap, accumulates everything into a single
   `MeshData`, and draws with `SoftwareBackend` (lit, untextured);
7. frames the actor closest to the area centroid and looks at it
   (`--distance`, default 6 units ≈ one character height).

## Measurement (`urn200ar_ruined_temple.are`)

```
creatures 79, tried 25, bound 25, part models 23, vertices 279796, triangles 308244
```

- 79 placed creatures, 25 tried, **25 resolved geometry** (23 of them
  are humanoids assembled from parts);
- 279,796 vertices / 308,244 triangles in a single buffer — 11k vertices per actor,
  consistent with equipment + head + nude slots;
- with `--distance 6` the central actor appears whole and upright (verified in the
  image: cultist with helm, pauldrons, plate skirt, boots);
- `--distance 14` shows the neighbors; two of them appear lying down because they are
  dead creatures placed on the ground by the area itself, not by a
  transform error.

## Textures (same phase)

Each sub-mesh carries `RenderSubmesh.material` (e.g. `uh_hed_dcp`). The geometry is
grouped into **batches per material** and, for each batch, the `--` now resolves
`<material>.mao` → `<Texture Name="mml_tDiffuse" ResName=...>` → `.dds` →
`decode_rgba8`, drawing one `DrawItem` per batch with the texture.

Measurement on the same crop: **40 materials, 40 with resolved diffuse**, and the
central cultist comes out with cloth, leather, metal, and skin instead of flat
gray. The V2.2 payload is still rejected (returns without texture).

## Animation (same phase)

`dao-area-view --anim <clip>.ani --time <t>` deforms each actor on the CPU
(`dao::world::deform` / `deform_normals` over `sample_poses` + `node_world_poses`)
before accumulating the geometry. The path works end to end: the clip is
read, the skeleton is cached per mesh, the skin is deformed, and the frame changes.

Clips found and tested:

- `cs_alistair.*` match **part** of the bones: at `t=20` the difference against the bind
  is only 1.11/255 (small movement).
- **`cs_crowd.*idle*.ani` works**: `cs_crowd.idle01.ani` at `t=1.0` (6 s clip)
  takes the actor out of the A-pose — arms drop to the sides, weight shifted, one
  foot forward. Mean difference 1.24/255 in the frame, but verified visually.
  There are 11 readable `cs_crowd` clips, the usable humanoid idle family.
- The "real" humanoid `.ani` files (`hmm1.*`) are in a protected V2.2 container.

`--idle` chooses **per actor** only the phase (`(hash>>8) % 6000` ms, FNV-1a of the `Tag`).
**Fix**: the first version also randomized among `cs_crowd.idle01..11`;
the user pointed out that the pose did not look like idle, and on inspecting an isolated actor
`idle01` at `t=1` the pose is human (arms at the sides, feet apart) —
the other clips in the family were not verified and may be crowd actions
(cheer, drink, sit). Now only `idle01` is used automatically; the phase
varies per actor. Measured against the bind frame: **14,572 pixels change** and the
pose read is idle (arms at the sides, feet apart), not A-pose.

So the path for an area NPC pose is `--anim cs_crowd.idleNN.ani` or
`--idle` (default per actor),
not the `.cub` (the area's creature tags do **not** appear in cutscenes: 0
occurrences in 250 `.cut` files sampled).

## Per-actor head from the `.mor`

Each `.utc` carries `Appearance Data.HeadMorph` (e.g. `hm_urn000_cultist_archer`,
without extension — `.mor` must be appended). `dao-area-view` reads that `.mor`
(`23000` meshes, `23001` tints), **replaces** the generic face/eye/lash meshes
and applies the tints per material class (hair `14000` with luminance,
skin `14006`, eyes `14000`).

Measurement on the same crop: 35 materials, 34 textured, **5 tinted** — before
there were 33 materials and 0 tinted. Visible effect: the actors gain their own hair
and skin; on one of them the hood/helm hides the hair, which is expected.

Measured coverage: `morphs 6/6` on the 6 actors of the crop, with 103,318 vertices.
**Fix**: I had reported an actor "without a head" in an earlier frame — that was
wrong, it was the crop/angle; the user opened the image and the face is there. Lesson
recorded: do not claim missing geometry from a small crop; measure
(in this case the morph counter) before declaring.

## Per-vertex skin weights

The accumulated geometry now carries `bones[4]`/`weights[4]` per vertex, with the
blend indices mapped through the sub-mesh palette (`palette_for`) — this is what the
GPU skinning path consumes (`DrawItem.palette`).

Verification: in bind pose the drawing must remain identical. Measured
`area_heads.bmp` (before) × `area_skin.bmp` (after), 1000×760: mean difference
**0.0000**. That is, the vertex format changed without altering a single pixel — the
next step (per-actor pose palette) uses exactly this data.

## Important fix: variants drawn together (phase 35)

`Variation.mesh_names()` returns **all** the variants (`_0`, `_2`, `_3`), which are
the same model at different detail levels. `dao-area-view` drew all
three at once — hence folded surfaces ("two hands per side") and
interpenetration. The viewer now keeps **one per base** (the first):

- actor `urn110cr_genitivi`: vertices **9,572 → 7,236**, triangles 12,684 →
  10,476, with no folded limbs in the frame.
- That was the origin of the "duplicate", not the nude `glv` — the `glv` dedupe I
  had added was **reverted** (measurement: `hm_arm_nuda_0` has no hands, so
  discarding `glv` removed the right piece).

**Leg × boot (resolved):** the `hm_cth_comc_0` outfit goes down to the ground
(y[-12.04,-10.43]) and the nude boot occupies the same interval (y[-12.03,-11.55]) —
both were drawn together, hence the "leg passing through". The viewer now compares
the mesh bounds (`boo` × `rob`/`cth`) and discards the boots when the outfit
reaches as low as they do: vertices 7,236 → **6,757**, with no clipping in the frame.
Caveat: it uses the per-chunk bounds (same rig space), not the deformed AABB —
an approximation, sufficient for this case but not general.

Still open (same actor): hands, and pale hands. About the hands: the
`hm_cth_comc_0` outfit has **one** sub-mesh
(`HM_CTH_COM_ClothesM1`, material `pm_cth_comc`, `Character.mat`, diffuse
`pm_cth_comc_0d.dds`) — the hands are **painted in the clothing atlas**, not in a
separate mesh. Tinting that whole material would recolor the fabric; the right thing is to
multiply by the tint mask channel (`mml_tTintMask`).

**Implemented**: `DrawItem.tint_mask` (sampled at the same UV; **channel A
(alpha)** is the blend weight between raw texel and tinted texel, in both
backends), and `dao-area-view` loads `mml_tTintMask` from the material and
applies it to the whole `Character.mat` family — the mask decides which texels
are skin, so the fabric stays intact. Result: 6 tinted materials on the actor,
hands in a pale skin tone and clothing with the correct colors (verified in
the frame). Correction (phase 44.25): the earlier note above said channel R;
the mask's RGB channels are clothing **dye** masks (`pf_cth_coma_0t` encodes
R/G/B garment panels, all black on `pf_rob_mora_0t`), and the exposed-skin
weight is the **alpha** channel (`pf_rob_mora_0t` alpha paints the hand, chest
and neckline islands). Using R left body skin untinted (`pf_rob_mora_0t` has
R=0) while the face carried its skin palette, which is the head/body colour
mismatch on Morrigan and other NPCs.

## Open problems in actor rendering (measured, not resolved)

- **White hands**: still without a skin tone even with the tint applied
  (material `hf_arm_nuda`/`Character.mat`, diffuse `hf_arm_nuda_0d.dds`). It is not
  a missing resolved texture — it is necessary to find out which sub-mesh/material
  draws the hand (the `arm` mesh covers the arm; the hands may come from equipped
  `glv`, whose material may be another atlas).
- ~~Leg passing through the boot~~ resolved above (boots discarded by measurement).
- **Fix: there is no hood.** The head close-up shows a **bald** head, no helm and
  no hood — the "double" was the scalp (`pn_har_bld`, `Face.mat`) against
  the collar. Real diagnosis, from the batches: `pn_har_bld` appears but **not**
  `pn_har_all` (the strand layer), and `pn_har_bld` is classified as skin
  (`tint_class 2`), because its declaration is `Face.mat`. That is: the second
  hair sub-mesh is missing, and hair classification must be by
  **material/tag** (`har`), not by the `Face.mat` declaration.
  It also remains to confirm why the `PN_HAR_ALL` layer (sub-mesh
  `HM_HAR_HC1_HairM2`, present in the `.msh` and in the `.mmh`) does not appear in the draw list —
  a likely mismatch in the chunk→sub-mesh binding inside `build_render_model`.
  Earlier record (hood hypothesis) kept below only as history:
  the cultist's `.mor` gives
  `hm_har_hc1a_0` + `hm_ulm_basa_0`, but the helm/hood does not come as a separate `hlm`
  piece — it comes embedded in the armor mesh, so the guard "hide hair
  when `hlm` exists" (implemented) **does not fire** and the hair appears over
  the hood. I also discarded generic `_uhm_/_uem_/_ulm_` meshes and
  duplicates when the `.mor` exists (vertex count of the tested actor did not
  change: 9,572, i.e. there were no generics in that case).
  Next clue: identify the piece that covers the head through the `.uti`
  (armor `BaseItem`/`hlm`) instead of the type of the assembled part.
- Duplication of nude gloves: `assemble_body` now discards nude `glv` when there is
  a nude `arm` (arm already includes the hand); vertex count of the tested actor did not change
  (9,572), so that was not the case for this actor — kept as a guard.

## Load and artifact (measured)

Crop of 25 creatures with `--idle --distance 12`, 1100×800: **25/25 with
geometry, 23 with `.mor`** (the other 2 are not humanoids), 283,481 vertices /
365,978 triangles, **2.17 s** total execution (index + parse + deform + raster).

**Cause of the artifact: camera inside the geometry.** With `--distance 8` in the same
scene the frame comes out clean as soon as the distance grows: `distance 12 → 0.986` of
extreme pixels (noise), `25 → 0.002`, `60 → 0.001`. That is, it was neither the
rasterizer nor the actors: the camera was inside the mesh and the interior of a
mesh (stretched atlas) looks like "glyphs". Measurements that support this:

- 1..6 actors: 0.003–0.007; 8+ actors: 0.986 — the jump coincides with the camera
  target becoming a large actor.
- `--idle`, `--time 0`, and bind pose give the same result → it is not skinning.
- culling (both directions) and 2× supersampling do not change it → it is not aliasing.

**Fix**: without `--distance`, the distance now comes from the target actor's height
(`2.4 × height`, minimum 3) instead of the fixed 6. Frames with 8 and 12 actors now come out
clean (1 solid figure; no stippling).

**Hair × helm (resolved).** The cultist archer's helm is the piece
`hm_hlh_l01b_0` — slot **`hlh`**, not `hlm`; the guard only looked at `hlm` and therefore
did not fire. Now `hlh` also hides the `.mor` hair: the archer appears
with the helm closed, no hair passing through and no white layer. The strand layer
`pn_har_all` was also untextured **in the area viewer**: it only used
`mml_tDiffuse` and did not have the fallback to `mml_tPackedTexture` that `dao-view`
already had. With the fallback (resolving `uh_har_0d.dds`, 1024×1024, uncompressed
RGBA4444 — the decoder already supported it via masks), the batch becomes
`pn_har_all tex 1024x1024` and the cultist mage's hair appears with brown-gray
strands instead of flat white.

**Upside down (resolved).** The order was inverted:
`placement * y_up_to_z_up()` rotates the actor around the wrong axis after the axis
swap. The correct one is `y_up_to_z_up() * placement` (convert Y-up→Z-up and only
then apply the placement yaw). Verified with the cultist archer
(`quat z≈-0.985`, yaw ≈ -160°): it now stands upright, head at the top.

Earlier record: (with `--distance 5` the same actor came out upright) — orientation still not
explained. Below is the original record of the artifact:
(1-bit, dither). Investigated so far: (a) there are **not** two actors in the same
position (0 duplicates in 25), (b) increasing the resolution from 900×700 to 1800×1400
reduces but does not eliminate it, (c) `--supersample 2` (render at double + box filter,
implemented) **also does not eliminate** it — so it is not just aliasing of
small triangles. (d) **back-face culling** (implemented and tested in **both** winding
directions) also does not eliminate it, so it is not coincident front/back faces; the change was
reverted so as not to leave unverified behavior in the backend.
The visual pattern resembles **repeated glyphs** ("0"/"O" in rows), which points
to a specific mesh/actor covering the screen with an atlas texture (for
example, broken skinning generating giant triangles). Next step:
render the 12 actors **one by one** and compare, to find the culprit, instead of
touching the rasterizer. Below is the original record:
(monochrome, dither-like) instead of figures — 0 identifiable characters on
visual reading. Hypothesis: coincident surfaces/depth from many actors
overlapping in the software rasterizer (the 1-actor scene renders normally).
Not investigated; record before using this view as a reference.

## Limitations (explicit)

- **No skin**: see below.
- **Camera/orientation**: framing gained pitch and yaw, and the model axis swap
  became `(x, y, z) -> (x, -z, y)` — with `(x, z, -y)` the actor came out
  **upside down** in the area scene. This was measured by render, not
  deduced: both variants were drawn and compared. Open suspicion: the swap may be
  compensating for the placement quaternion convention (if the `placement_matrix`
  matrix is transposed, it applies the inverse rotation). Not verified — the placement test only compared
  identity (0,0,0,1) and "the image changed" for 160°, not the direction of the turn.
- **No skin**: each mesh is drawn in bind pose; the body is not deformed by
  bone (the phase 30 clothing clip remains open).
- **No props**: only `creature`. Probe done for `placeable`:
  `urn200ip_to_village.utp` carries `Appearance = 225`, but `apr_base.gda` has
  **91 rows** and none 225 — that is, placeables use **another appearance
  table**, not yet located. Template names also do not match
  meshes (`urn200ip_to_village.mmh` does not exist; 0 of 40 tested). Next
  probe: find the placeables' `Appearance` table (candidates: a `.gda` with
  `plc_*` rows, or the table used by `placeable_types_*`).
- Framing is heuristic (centroid + distance), not a game camera.


### Re-verification by render (after the GPU tint)

Render of `urn110ar_chantry` (13 creatures, 19 materials, all tinted):

```
dao-area-view <root> --area urn110ar_chantry --offscreen native/build/scratch/hands_check.bmp
area urn110ar_chantry.are: creatures 13, bound 13, part models 12, morphs 13
materials 19 (19 with diffuse texture, 19 tinted)
```

What the frame shows, seen from behind and enlarged 3×:

* **hair: renders** — there is gray/dark hair at the nape; the cutout and the color of the
  material are working;
* **leg × boot: resolved**, with no fabric passing through and no leg coming out of the boot;
* **hands: still light** at the ends of the arms, without a skin tone.

So, of the trio that stayed open, two fell (hair, boot) and one remains (hands). The
old explanation remains valid for the observed case: in these outfits the hands are
**painted in the clothing atlas**, and tinting the whole material would recolor the fabric — the
right path is a per-region mask in the atlas, not a per-material tint.

**Caveat**: the frame is dark and low-resolution; the reading of "light hands" is
visual, not measured per pixel against the face skin. If your render shows the hands
with skin, it is probably another actor/outfit — worth recording which area and which creature.


### The hands exist as a mesh (measured)

The text above assumed the hands were "painted in the atlas". An isolated render of the
outfit says otherwise:

```
dao-view <root> --model hm_cth_comc_0 --offscreen native/build/scratch/cth.bmp
wrote "...cth.bmp" (800x800, 3480 vertices, 4990 triangles)
```

The outfit **has modeled hands**, with fingers and thumb visible at the ends of the sleeves —
they are not closed sleeves or missing geometry. What appears wrong is the **color**: the
hands come out pale (grayish white), not in a skin tone.

That changes the question. It is neither "missing geometry" nor "missing
material": it is necessary to measure **what the diffuse texture (`pm_cth_comc_0d.dds`) has at
the UV coordinates of those vertices**. If there is skin there and the render comes out
white, the defect is ours (UV, tint, or sampling); if it is white there, the data expects a
skin tint that we do not apply. That measurement (hand vertex → UV → texel) is the next step,
and it is cheap.

## Neck: what the numbers say (phase 41.3)

Report: "the NPCs have no neck, the head looks glued to the torso". Measured, not
estimated.

### Where the parts are in model space (`.msh`, `z` axis = height)

| part | file | x | y | z |
|---|---|---|---|---|
| nude body (m) | `nm_bdy_dun_0.msh` | −0.646…+0.647 | −0.212…+0.187 | **−0.007…+1.603** |
| noble coat | `hm_cth_nbl_0.msh` | −0.647…+0.647 | −0.170…+0.159 | **−0.010…+1.633** |
| base head | `hm_uhm_bas_0.msh` | −0.090…+0.090 | −0.085…+0.154 | **+1.526…+1.817** |

The head starts at 1.526 and the top of the nude body is at 1.603: the **base of the head's neck
sits 7.7 cm inside the trunk**, which is how the asset was made (it is the
neck "stub"). The noble coat's collar reaches 1.633, that is, **3 cm
above the top of the neck** — the chin sits at the height of the collar.

### How this reaches the render

With `DAO_ACTOR_BBOX=1`, the per-part bounds in world space (actor
`bhn100cr_father`, area `bhn100ar_castle_cousland`):

```
part pm_cth_nblc   y[+0.037,+1.680]     (body/coat)
part uh_hed_masa   y[+1.573,+1.864]     (head)
part pn_eye_nrma   y[+1.768,+1.802]     (eyes)
part pn_har_bld    y[+1.685,+1.904]     (hair)
part pm_ulm_bas    y[+1.776,+1.792]     (lashes)
```

This is exactly the asset relationship, shifted by +0.047 (feet on the ground):
1.526 + 0.047 = 1.573 and 1.633 + 0.047 = 1.680. **The assembly does not move the head**;
it obeys the file.

### The test that rules out "head too low"

`DAO_HEAD_LIFT=<meters>` lifts the head/hair parts to test the displacement
hypothesis. With 0.06 m a **gap appears between the chin and the collar** (head
floating), not a neck. So there is no hidden offset to fix: the visible
neck depends on the clothing collar height.

### The cause: race prefix, not collar height

Comparing the parts by race in model space (top in `z`):

| part | human | elf | dwarf |
|---|---|---|---|
| coat `?f_cth_comk` | `hf_` **1.567** | `ef_` **1.442** | `df_` **1.311** |
| head `?F_UHM_BASa` | 1.817 | **1.612** | — |

The assembly used **only the gender** of the `.utc` (`hf`/`hm`) on all body parts,
including for elves and dwarves. Result: `iona` (elf, `bhn100cr_iona`) received
`hf_cth_comk` — a **human** coat, collar at 1.567 — with an elven head ending at
1.612 and starting at 1.372. That is **19.5 cm of the head inside the coat**: exactly
"no neck, head glued to the torso". The father (`bhn100cr_father`, human) had
only 10.7 cm of overlap — which is why only some figures looked wrong.

Fix: the part prefix becomes `<race><gender>` (`ef`, `df`, `qm`…),
derived from the appearance row, as the head prefix already did
(`body_prefix` in Python, the same calculation in `assemble_body` in C++).

Verification on `bhn100cr_iona`: the parts became `ef_cth_comk`, `ef_boo_nuda`,
`ef_uem_basa`…, the top of the coat dropped from 7.529 to **7.404** (world) and the base of the
head stayed at 7.334 — an overlap of **7 cm**, the same order as the male case.
In the render, the neck appears above the collar. `pytest` 425, `ctest` 34.

### Tools that remained

- `DAO_ACTOR_BBOX=1`: per-part bounds in world space (this is what made it possible to see the
  buried head without guessing the axis).
- `DAO_HEAD_LIFT=<meters>`: lifts head/hair — used to rule out a "hidden
  offset" (with 0.06 m a gap appears, not a neck). It is not a fix, it is an experiment.

## Missing head when the body is a single model (phase 41.4)

Report: the NPC `bhn100cr_duncan` appears without a head (recognizable by the armor).
`.utc` data: `Appearance_Type` 46, `HeadMorph hm_gen_duncan.mor`, `Gender` 1. The
appearance row names **a body model** (`nm_bdy_duna`), and the renderer
treated that as "not a modular humanoid": in the single-model branch it used only
`mesh_names()` and **never looked at the `.mor`**.

That is, the head (face, eyes, lashes, hair, beard) is independent of whether the body is
assembled from parts or comes whole in one model. Fixed: the `.mor` merge moved out of
inside the `appearance->model.empty()` branch and applies to both cases.

Verified on `bhn100cr_duncan` (area `bhn100ar_castle_cousland`):

```
before: nm_bdy_duna_0..3.mmh
after: nm_bdy_duna_0..3.mmh HM_UHM_BASa_0.mmh hm_uem_basa_0.mmh
        hm_har_duca_0.mmh hm_brd_duca_0.mmh hm_ulm_basa_0.mmh
```

Render: head with hair and beard seated on the body, with no visible seam at the
neck.

**Known divergence:** the Python oracle (`actor_binding.py`) has the same branch and
**does not** have a `.mor` reader, so there actors with a body model still have no
head. Closing this requires a `.mor` reader in Python; until then, the
`bind_actor` digest parity does not cover morphology heads.
