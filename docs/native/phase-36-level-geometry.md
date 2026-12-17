# Phase 36 — Level geometry (RML / `core/env`)

Goal: draw the *scenery* of an area (walls, terrain, water, trees), which was
what was missing for the scene to stop being actors floating in the void.

## Where the geometry lives

- An environment's geometry layout lives in
  `packages/core/env/<env>/<env>.rim` (base) or
  `Addins/<addin>/core/env/<env>/<env>.rim` (DLC). Measured example:
  `Addins/dao_prc_cp_1/core/env/kcc000d/kcc000d.rim`.
- The container holds one `.rml` per room, named `<env>_<x>_<y>_<z>.rml`
  (`kcc000d_10_10_0.rml`) plus the root layout `<env>.rml`.
  Measured: **359 `.rml`** in `kcc000d.rim`.
- Each `RML V4.0` (GFF4) lists placed models: `file` (mesh base),
  `position`, `orientation`, `scale`, plus `bounds_center`/`bounds_radius`.
  The mesh is `<file>.mmh`.
- `kcc000d.rml` (root) measured: **41 models**, `position (0,0,0)`, scale 1.0;
  examples: `kcc000d_water_10325`, `prp_treeline1_1` (with `name`
  `prp_treeline1_0`).

Axis convention used in the tool: `y_up_to_z_up() * placement`, the same one that
resolved the actors' orientation in phase 34. The model is scaled by `scale`
(1.0 in the overwhelming majority).

## Tool

`native/tools/dao-room-view.cpp` → binary `dao-room-view`:

```
dao-room-view "<root>" --env kcc000d --offscreen out.bmp --width 1200 --height 800
```

- Finds the environment's containers through the resource index (`.rml` names with
  prefix `<env>`), reads each layout, resolves each model and accumulates everything into a single
  mesh for the software backend (per-normal lighting, no texture for now).
- `--limit N` limits the number of placed models (useful for debugging).
- Camera: frames the AABB of all the geometry (`1.1 × extent`), yaw 0.6,
  pitch -0.5.
- Guard: models with more than 200 thousand vertices are discarded (a corrupted
  chunk header must not turn into an absurd allocation).

## Measurements

`kcc000d` (DLC, environment with terrain, water and trees):

| metric | value |
| --- | --- |
| rooms (`.rml`) | 359 |
| placed models | 2,866 |
| models without a mesh | 33 |
| accumulated vertices | 4,516,214 |
| total time (index + parse + raster 1200×800) | 5.07 s |

Visual check: the frame shows masses of rocky terrain, coherent bands and mesh
pieces (not noise), still **without texture** and without frustum clipping.

## The missing link: `Layout` in the `.are`

The `.are` (GFF3) does **not** have `RoomList`; it has a single **`Layout`** field with the
environment's resref. For `urn200ar_ruined_temple`: `Layout = 'lak401d'`, and
`packages/core/env/lak401d/` exists (with `lak401d.arl`, `.opf` and the `.rim`).
That is, the temple area **uses the `lak401d` environment** — the environment name has no
relation to the area name.

With that, `dao-area-view --rooms` resolves the scenery on its own: it reads `Layout` from the
`.are`, collects the `<env>_*.rml`, assembles the geometry and draws it into the same buffer as the
creatures/props, with materials/diffuse from the normal path.

Measured (`urn200ar_ruined_temple --rooms --limit 3`, 1000×700): **30 rooms,
2,765 models, 212 unique meshes, 2,553 reused, 32 without a mesh, 1.87 s**
(before the geometry cache: 12.4 s — the same mesh was re-parsed once per
placement); the frame comes out as an aerial view of the temple
ruins (correct stone/textures), characters too small for the area's
scale. Automatic framing with `--rooms` now uses the center and extent
of the whole scene (`1.6 × extent`) instead of the nearest actor — before, the camera
would end up inside a wall and the frame would turn into noise.

## Negative finding (historical): the temple area has no geometry in the indexed packages

`urn200ar_ruined_temple` (the temple of ashes) has a `.are` in the module
(`al_urn200ar_ruined_temple.rim`) but **no `.rml`/`.arl`**:

- `packages/core/env` has 448 entries and **none** of them starts with `urn`;
- the whole index has **0** `.arl` and **no** `.rml` with prefix `urn`;
- `RoomList` does not exist in the `.are` that was read (GFF3), so there isn't even a room list.

Recorded conclusion: for this area the geometry does not come from `core/env`; either it uses
an environment shared under another name, or it is in a package the index does not
cover. It is not a reader blocker — the environment name has to be discovered.

## Near-plane clipping (the "broken glass")

Views from inside the scenery came out as shards: triangles that **cross**
the camera plane project inverted and paint a wedge across the whole screen. The
software rasterizer clipped nothing. Now `SoftwareBackend::rasterise`
clips the triangle against `w > 1e-3` (Sutherland-Hodgman at the near plane,
interpolating `x/y/w/u/v/light`) and triangulates the resulting polygon in
`rasterise_triangle`. After that the interior starts showing stone walls,
arches and textures instead of noise.

The `--eye` camera was also added (it sits at the target actor's position, a little
above the center, looking where it is facing — yaw comes from the `.are` quaternion),
so you can look at the level from inside instead of from above.

Also observed: at this point (`lak401d`, `urn200ar_ruined_temple`) the interior frame
shows walls/arches and **empty floor** — where the floor is placed still has to be discovered
(probably other rooms/`.rml` or a separate floor model), and
`DAO_CULL` is still experimental (the two winding signs have not been
classified as "right").

## The `*_ll` and `*_lc` files are not geometry

Each room also appears in the RML as `<resref>_ll` (and one as `_lc`). Those
`.mmh` **have no `mesh_name` and have 0 sub-meshes** — they are layout/LOD stubs, not
meshes. Measured: `lak401d_0_ll`, `lak401d_8_ll`, `lak401d_13885_lc` all with
`mesh_name=''`, `submeshes=0`. The loader now tries the literal name first
(`<file>.mmh`) and only then the `_0` variant; the stubs keep being skipped
because they have no geometry.

## Floor: the data says what exists, and there is no floor under that actor

Check against the data (not the image):

- Floors exist as **props**: 103 instances (`TVI_Floor_01_0`,
  `Tvi_DomeFloor_*`, `prp_rockfloor0{1,2,3}_0`) across the 30 rooms.
- For the actor at `(0.53, -11.00, -3.83)` (genitivi), the nearest floor is
  **27.3 m** away (`Tvi_DomeFloor_1_0`, room `lak401d_8`), and **no** model with
  `bounds_center`/`bounds_radius` covers the actor's column — the only one that covers it is the
  stub `lak401d_13885_lc` (radius 294, no geometry).

That is: at that point the RML really does not place any floor. Before calling that a
renderer defect, we need to decide what the source of the ground is there — collision
(`.opf`/`.phy`) or a `blk_*` without bounds metadata. Recorded as open.

## Distance culling (`--room-radius`)

The whole level has 2,765 models; only those near the viewpoint
matter. `--room-radius R` keeps only models whose
`bounds_center`/`bounds_radius` (plus the room position) is within `R + radius` of the
first placed creature:

| crop | models | unique | time (900×650) |
| --- | --- | --- | --- |
| no culling | 2,765 | 212 | 1.87 s |
| `--room-radius 25` | 40 | 17 | ~1.07 s |
| `--room-radius 30` | 48 | 18 | ~1.1 s |

It is still culling **by distance**, not by frustum: it does not use the camera.
Recorded side effect: with the crop on and the camera in "whole
area" mode, framing uses only the geometry that is left, so the
frame becomes a small patch in the void — the crop is for the close-up view
(`--eye`/`--distance`), not for the aerial view.

## First controllable viewer (`--interactive`)

`dao-area-view --interactive` opens an SDL2 window and lets you **actually walk**:

- `W`/`S` forward/back, `A`/`D` sideways, `←`/`→` turns the camera, `↑`/`↓` tilts,
  `Esc` exits.
- Movement at 1.6 m/s, accepted only when the destination cell is walkable in the nav
  grid (`nav_grid::is_walkable`); rejected steps are counted.
- Third-person camera at 6 m, target 1.5 m above the feet; area→render
  conversion `(x, y, z) → (x, z, −y)`.
- `--frames N` (finite loop) and `--auto-forward` exist to test without a display:
  with `SDL_VIDEODRIVER=dummy` the check passed (60 frames, 0.29 m walked,
  final position `(0.69, −10.76)`), and `--offscreen` saves the last frame.

Measured limit: with the **software** backend and `--room-radius 120` a frame costs
hundreds of ms (full grid ≈ 1.5–2 s), so this is good for validating the
logic, not for playing. For real use a **Vulkan swapchain** is missing (today the
Vulkan backend is offscreen only).

The interior frame near `(0.53, −11.0, −3.83)` shows an actor, skeletons and
snow patches **without a continuous floor**. Investigated (see "No floor in the courtyard"
below): it is not a loading bug — the data does not have that floor.

## Vulkan backend in the viewer (`--backend vulkan`)

`dao-area-view` accepts `--backend vulkan` and uses `create_vulkan_backend()`
(offscreen; the result is resolved and presented by the caller).

**The "Vulkan divergence" was a software rasterizer bug.** Measured per batch:

| batch | before | after | cause |
| --- | --- | --- | --- |
| `tvi_master` | 44.8% | 0.4% | software did not apply lighting in the textured path |
| `snowpack` | 21.1% | 0.1% | same |
| `trashpile` | 0.0% | 0.0% | — |
| full frame | 54.6% | **0.3%** | same |

The software textured branch (which has existed since the hair/skin tint)
multiplied the texture by `tint` and **forgot `light`**, while the shader
did `base * in_light`. The symptom looked like missing geometry because darker
pixels fell below the threshold used to count "lit".

Diagnostics left along the way that will serve the future:

- synthetic test of **64 draws** with 256² textures: difference 0 → not a draw
  limit, descriptors or texture size;
- `DAO_UNLIT=1` separated shading from geometry (it is what found the bug);
- far plane (`DAO_FAR`) ruled out; two coplanar quads tie the same in
  both backends (z-fighting ruled out).

0.3% residue: `alpha_test` (only software discards alpha) and per-material `tint`
(Vulkan ignores `item.tint`, uses only `item.colour`).

### Markers for objects without geometry (`--markers`)

The `ARE` lists six object types; creatures and placeables have a model, the other
four do not. `--markers` draws an octahedron per waypoint (blue), sound emitter
(green), trigger (red) and stage (yellow), without entering automatic
framing.

Counts in the temple match the oracle: `waypoint 14, sound 49, trigger 60,
stage 4` (oracle: 14/49/60/4, plus 79 creatures and 64 placeables). Over the whole
corpus: 303 areas with 8,760 creatures, 7,299 placeables, 6,076 waypoints, 5,442
sounds, 4,366 triggers and 1,250 stages.

The markers use one batch per color with explicit `unlit`, otherwise lighting
darkens the debug color; software×Vulkan on that path is **0.02 %** of
differing pixels, with the same marker pixel count in both backends.

### Physics: semantic fields of the shapes (oracle × runtime)

`PhyShape` now exposes physical material (6059), collision group (6245), collision
mask (10 byte fields + the engine's two derivations), `allowEmitterSpawn`
(6244), `fadeable` (6252), and `PhyScene.volume` (6237); the **name** now comes from
6241 (`CollisionBox03`) and 6059 became the material — before, the reader used 6059 as the
name.

Mask bits, measured in 40 area `.phy` files (`lak`/`kcc`/`dfi`) against 40 character
ones (`c_`/`uh_`/`hm_`): level geometry carries **0x20 or 0x10000** (masks
`0x82002020`, `0x80010000`), characters carry **0x2** (`0x81000002`), and the **group
is 0 in all of them**. In the two measured areas (`lak401d`, `kcc000d`, 170 files) the rule
separates 84 static shapes from 1 non-static.

Convention checked by the soup's extent in `lak401d`: `x −74.6..116.0`,
`y −30.9..248.0`, `z −10.3..41.2` — `z` is the height, so the query is on the
right axis. The level shell contributes no collision: the 31 `lak401d_*.phy` (`_ll`, `_lc`)
are valid GFF4 PHY with **0 shapes**; the 19,466 triangles come from the positioned
models (tiles and props).

### Walking on collision, not on the nav grid

`dao-area-view` builds a `CollisionSoup` in world space from the `.phy` of the
**positioned models** (not the shell, which has no shapes) and a `WalkGate` decides
the step: there is floor at the destination and the height difference is ≤ **0.45 m** (one step);
the foot follows `height_at`, so a ramp raises the camera. Without a soup, it falls back to the nav grid — the
old behavior.

The composition is the oracle's (`pose_from` + `compose` of the room and the model, plus the
shape's own pose), **not** the render matrix: `tile_shrink` and
`stacked_offset` are drawing patches and do not enter the collision.

Parity with the oracle in `lak401d` (`--no-static`, `.phy` only): **9,877 triangles
on both sides** and the same heights — `(-11.52, 16.40)` → **1.2559571577512898**
native `1.256`, and the other four points "unsupported" in both. Without `--no-static`
the oracle has 19,466 triangles because it adds the **static `.opf`**, which the native
side does not read yet: the surfaces at 24.69/24.33 come from there.

The **static `.opf`** now enters the native soup via `parse_collision_scene` +
`build_triangle_soup` (which already existed and already had their own parity): 9,589
triangles, adding up to **19,466** with the models — the exact oracle number. It
**is not in the resource index**: the `.opf` files are loose on disk (8.3 MB in
`packages/core/env/lak401d.opf`), like the audio, so the viewer falls back to the loose path
when the index does not list the name.

Headless walking test (`--at -11.52 16.40 1.256 --walk-test 60`): 36 steps
walked, 24 rejected, end at `y = 12.80` with floor 1.360 — the edge of the collision
island, not a nav grid cell.

### Correction: the nav grid is the source of walkability, not collision

`--walk-test` became a fan of 16 headings with **both gates side by side**, and
the result undid the previous conclusion. From the temple spawn (`0.533, -10.996`,
floor −4.045), 200 steps of 0.1 m:

```
headings 0..15  collision 0.50–6.00 m   nav 2.00–20.00 m
```

With collision alone the player is stuck on a **6 m island**: 14 of the 16 headings stop at a
**hole** (no surface), not at a wall. The nav grid opens 20 m in two headings
where collision stops at 0.5 m. That is: the `.phy`/`.opf` geometry covers 19,466
triangles over a 190 × 279 m terrain — it is sparse by nature, and the 2009 engine
walks on the **precomputed ARL grid**, using collision for physics and height.

After inverting the gate (`nav` decides, collision only vetoes a step > 0.45 m and gives the
height, hole = unknown height and not a wall), the two agree in 13 of the 16
headings; collision vetoes **one** (90°, 13.80 m against the nav's 20.00 m — a real step) and
heading 270° is fully open (20 m, floor descending from −4.04 to −10.14).

Separate parity test: at 9 points of the height grid, native × oracle match
(`24.690` × `24.68977297655432`, `1.256` × `1.2559571577512898`, six "unsupported"
in both) and the total triangle count is the same (19,466).

### Pathfinding (A*) and what actually walking revealed

`find_path` now exists on both sides: A* over 8 neighbors with **integer costs**
(1000 straight, 1414 diagonal), fixed expansion order and no corner cutting. The
costs are integers on purpose — paths of equal cost must resolve to the same cells
in C++ and Python, and floating-point cost would make tie-breaking
depend on rounding. `tests/test_nav_path.py` (5 cases) and
`native/tests/nav_path_tests.cpp` pin **the same digests** (`3ec7b5cbec5a687e`,
`ef02bba37673068b`, `fb6f1fc6bd05f058`); if the implementations diverge, one of the
two suites fails. The oracle runs on synthetic grids because the Python ARL reader
deliberately skips the `NAVI` lists wholesale (never load 242 thousand cells).

Walking a real path (`--path`) found three defects that no parity check would show:

1. **The ceiling was read as the floor.** `height_at` returns the *highest* surface under the
   point; at `(0.42, 2.72)` the floor is at 0.018 and the roof at **19.133**, so the
   gate saw a 19 m step and rejected everything. The query now carries a ceiling of
   `feet_height + 0.45`.
2. **Following the height climbed onto the roof.** The same problem, one step further: the
   vertical position now only accepts a surface within one step of the current
   height.
3. **Recomputing the nav every 10 cm rejected a legal path.** Interpolating between two
   cell centers on the diagonal passes through the shared corner, which may fall in a
   blocked cell; following a path now uses only the collision half
   (`step_ok`), because the route was already validated cell by cell.

Result in the temple, from the spawn `(0.533, -10.996)`:

```
183 cells, cost 184070, digest 046f5e0cb1b01c57 -> walked 91.97 m, 0 rejections
103 cells, cost 102000, digest 14c0a0659470b6ea -> walked 50.93 m, 0 rejections
```

Floor along both paths: −4.04 to −3.97 (flat; collision only covers stretches).

The route is also tested against the **scenery triggers** (`TriggerList`): the 60 in
the temple, with a 1.5 m radius (the width of a doorway). Of the 60, the 91.97 m route
crosses **2**: `urn200tr_genitivi_intro` at `(0.26, -4.40, -1.52)` at step 70 (0.16 m
from the route) and a trigger **without a tag** at `(0.09, 26.49, 0.50)` at step 403 (0.33 m).
The first is the temple's opening scene — the path the player walks fires the
area start, which is the link between movement and area transition.

### The trigger does not carry a script: it points to a template

The `TriggerList` line in the `.are` **has no script field**. Its fields are
`TemplateResRef`, position, orientation, `Active`, `Geometry`, `Importance`,
`VarTable`, `Tag` (and, in some, `Type`, `ReverbPreset`, `SoundList`). The script comes from the
**`.utt` template**:

```
urn200tr_genitivi_intro.utt -> EventScript gen00tr_talk
gen00tr_talk.ncs  9106 bytes  digest d22f2cb56276cb32  (packages/core/data/designerscripts.rim)
```

The `.ncs` digest matches the FNV-1a 64 computed by the Python oracle over the same
9,106 bytes — the piped path (ARE → `.utt` → `.ncs`) is verified from both
sides.

### The trigger's script, decoded

`gen00tr_talk.ncs` is now read in full: **1,363 instructions**, 56 distinct engine
routines, digest `bbbcd842c51c2b03`. The opcode table, the type codes
(0 none, 1 direct, 3 int, 4 float, 5 string, 6 object, 96 resource) and the
operand sizes came from xoreos facts (GPLv3, recorded in `THIRD_PARTY.md`), but the
`action` layout **did not**: xoreos reads embedded arguments, and that reading
misaligns the scan at offset 165. In the game's small scripts
(`merchant_core`, `zz_upgrade`, `zz_test_restriction`, `fillstamina`, `georg`) the
`action` always lands on 5 bytes and the next instruction is the final `retn`; with 5 bytes,
**253/253 scripts in `designerscripts.rim` walk to the declared length**.

The trigger's strings say what it does: `TRIG_TALK_SPEAKER`, `TRIG_TALK_REPEAT`,
`TRIG_TALK_DIALOG_OVERRIDE`, `TRIG_TALK_SET_PLOT`, `TRIG_TALK_SET_FLAG`,
`TRIG_TALK_SET_PLOT2` — it is Genitivi's conversation trigger, not a scene: the
"intro" in the name refers to the entry conversation, and the script reads the object's local
variables to decide whether to speak, repeat or open a specific dialog.

### The numbers became names: `script.ldf`

The game itself ships the table: `script.ldf` (306,005 bytes, inside
`packages/core/patch/patch003.erf`, "(c) BioWare Corp, 2007", "The list of actions
and pre-defined constants") declares each action in the form the compiler sees —
`int GetLocalInt( object oObject, string sVarName ) = 63;`. There are **653 actions**
declared, and `= <id>` is exactly the id the `action` instruction stores.

With that the trigger's script becomes readable: 56 distinct routines, **55 declared**,
one not (`504`). The most called:

```
11x int GetLocalInt(object, string)          7x string GetLocalString(object, string)
 5x int IsFollower(object)                   5x object GetHero()
 5x string ToString(any)                     4x string GetTag(object)
 4x int GetObjectActive(object)              4x void SendGameEventRunDatabase(...)
 4x object GetModule()                       3x int IsObjectValid(object)
```

That is: the trigger reads the object's local variables, checks whether whoever stepped on it is a follower /
the hero, and fires an event through the event database
(`SendGameEventRunDatabase`) — it is a variable-driven conversation trigger, not
a scene.

### The trigger, read: variables, reads and the write

Crossing `urn200tr_genitivi_intro`, what the object answers does not come from the `.are` — the
line's `VarTable` is **empty**. It comes from the `.utt` template, **17 variables**:

```
TRIG_TALK_SPEAKER          3 = urn110cr_genitivi
TRIG_TALK_REPEAT           1 = 0
TRIG_TALK_DIALOG_OVERRIDE 12 = NONE
TRIG_TALK_ACTIVE_FOR_PLOT  3 = 8CE4023E92AE438DABFA2CDAB9A8290E
TRIG_TALK_ACTIVE_FOR_FLAG  1 = 12
TRIG_TALK_NO_TALK_IF_STEALTH 1 = 0
```

The script reads 18 local variables in that order — starting with the speaker and the plot
gate — and writes **one**: `CREATURE_RULES_FLAG0` (which the object does not declare). Four
of the reads are of names absent from the template, so they answer the typed default (0),
which is already behavior: the script is prepared for an object without those variables.

The argument reader is a **proximity heuristic** (the constant pushed before
the call), not a virtual machine: it says what is read and with what value, and does not
decide any branching. Two calls (offsets 5986 and 6161) remain unnamed
because no string precedes them in the linear stretch — recorded as such, not
invented.

### Executing instead of reading: the stack VM

`script_vm.py` executes the subset the data proves: typed stack, arithmetic,
comparisons, logic, shifts, jumps (`jmp`/`jz`/`jnz`/`jsr`/`retn`), `rsadd`, the
frame moves (`cptopsp`/`cpdownsp`/`movsp`/`cpdownbp`) and a base
pointer stack (`savebp`/`restorebp`/`incbp`/`decbp`). Two details cost corrections:
`cpdownsp`/`cptopsp` count **bytes** (word = 4 bytes), not slots; and `const`
has the type at `+1` and the value at `+2`.

Of engine functions, only two: `GetLocalInt`/`GetLocalString`, whose behavior the
variable tables demonstrate (absent → typed default). Any other raises
`UnimplementedRoutine` with the id, and the report says where it stopped.

The event context came from the data itself: `script.ldf` declares
**`EVENT_TYPE_ENTER = 8`** (473 constants, 116 `EVENT_TYPE_*`), so the trigger
delivers an event with `type_id = 8` and creator = the trigger object.

Running Genitivi's script with the template's 17 variables and that event:
**140 instructions** and the **first real game decision** —
`GetEventType(ev) == EVENT_TYPE_ENTER` → `8 == 8`, true. It stops at
**`IsModalAbilityActive` (id 726)**, which needs live creature state: that is the
honest limit today.

After that, object queries came in (`GetTag` 209, `GetObjectType` 207,
`IsObjectValid` 206, `GetObjectActive` 141) over an `ObjectState` (tag, type, active,
variables), with the types coming from `script.ldf` (trigger 128, creature 32, placeable
512, area 8). They **did not move the frontier**: the script still stops at instruction
140, at `IsModalAbilityActive` (726), which asks about modal abilities of a
creature — state the runtime does not have yet. Recording that is better than answering
zero and pretending the decision was made.

**The stack was modeled wrong**, and that cost three iterations. The engine pre-allocates
slots and moves a pointer: `cpdownsp` writes the slot **without freeing** the source, and
`movsp` (operating in **bytes**, `-4` = one slot) is what frees it. Modeled as a list
that erases on copy, the event was overwritten by a reserved zero and the guard never
saw the event. There is now an explicit `sp`, `_push`/`_pop`, and `cpdownsp` **fails** on
a destination outside the live stack instead of silently skipping the write — it was that silence
that hid the defect.

### Script corpus sweep

`packages/` has 2,884 `.ncs` in the index: **2,744 walk to the declared length** and
**140 fail**, all with `bad NCS signature` in `Addins/` payloads
(`08 5a 34 27 …`) — the protected V2.2 DLC, which policy keeps opaque. No
read failure outside those.

Opcode `0x2E` is not in the xoreos table (`OPCODE0`); measuring it by the rule
"it must land exactly at the declared end" gives **2 bytes** (opcode + type), the only
consistent size — it is the same method that resolved the 5-byte `action`.

### The action table has gaps, and the patches contradict each other

Four copies of `script.ldf`: base **651** actions, patch001 **653**, patch002 **657**,
patch003 **653**. patch003 is not a superset of patch002 — 443
`GetConversationEntryParameter`, 860 `RequestTarget`, 861 `SetPlotActionCooldown`,
862 `IsPackageLoaded` are lost. That is why resolution uses the **union** of the four (657), and not
"the newest patch wins" (which is precisely the precedence defect already recorded
for the resource index).

Even with the union, **20 ids are called and not declared in any copy** (691
calls in total), with `712` in **268** calls, `673` in 113, `504` in 109,
`180` in 56. `cscript.ldf` does not resolve it: 160 actions in its own id space
(0..171). Genitivi's script's `504` is one of those twenty, so its name stays
open for now — what is known is that the script calls it once.

The second crossed trigger **is not a script** one: it has no `TemplateResRef` or `Tag`;
it has `Type = 4`, `ReverbPreset = "DA custom large chamber"` and `SoundList` — it is a
sound/reverb region. That is, "crossed trigger" does not imply an area transition, and
now the data says which is which.

This becomes `is_static_world()` in `collision_scene.py` — an **opt-in** filter: the
official meaning of each bit is not decoded, so the rule is a measured
correlation, not a truth of the format, and it is never applied silently.

Parity with a semantic digest column (`attrs_digest`) in the scan on both sides:
**19,451 labels, `diff 0`** over the whole corpus, `Addins/` included. The path to
that number is recorded because each step hid the next: the harness's local reader
did not inflate compressed V2.0/V2.1 payloads; once that was fixed, the new digest threw
`AttributeError` on every shape with a group and a per-entry `except Exception`
swallowed 6,688 files without logging; with both fixed, the scan closed at 19,451.

### Shader: alpha cutout and tint on the GPU path

The fragment shader only sampled the texture and multiplied by light: `alpha_test`,
`tint` and `tint_luminance` from the `DrawItem` existed only in the software rasterizer.
The `push_constant` carried `flags` and `info` unused, so the fix used fields that were already
in the block (without growing the 112 bytes): `flags.w` = cutout, `info.xyz` = tint and
`info.w` = luminance mode (hair).

Result measured in the temple, `DAO_VK_NEAREST=1` (same filtering on both sides):

```
1 creature, 480x360:  0.02 % differing pixels
5 creatures (56,753 vertices, 72,812 triangles): 0.09 %
```

The **`tint_mask` blend** (skin painted inside the clothing atlas) also moved
to the GPU: set 1 gained a second sampler (binding 1) and the shading mode is
packed into `info.w` (0 plain tint, 1 luminance, 2 mask):

```
weight = texture(mask).r
base = texel * (1 + (tint - 1) * weight)
```

One detail that mattered: the mask upload uses its **own** `TextureSlot` —
reusing the diffuse slot overwrote the main image's handles and leaked the diffuse
texture.

Parity after that, same framing:

```
1 actor: 0.02 %     5 actors (72,812 triangles): 0.09 % → 0.03 %
```

The old 0.3 % numbers were measured in another framing, so they are not
comparable line by line — what can be stated is that tint, cutout and mask
now exist in both backends and that the remaining difference is sampling
rounding, not a missing path.

### Floor shimmering: cause found (backface culling)

The user gave the camera position and the material: `tvi_master | tvi_master` — the same
material drawn twice at the same pixel (`DAO_ZFIGHT_DEBUG`). Investigating the
geometry at the point:

- `Tvi_DomeFloor_1_0` goes from **z = 0.00 to 0.18**; `Tvi_DomeFloor_2_0` goes from
  **z = −0.20 to 0.00**, in the same place. That is: the **bottom face** of one floor and the
  **top face** of the other are exactly coplanar at z = 0.
- The original engine discards back faces; we discarded nothing, so the
  two faces were rasterized and competed for the pixel.

Global culling was tested and **reverted**: the level mixes orientation between assets
(floor and walls disagree), so a global rule erases one of the groups — the user
reported "almost all the floor disappeared". Culling is now opt-in (`DAO_CULL=1|2`).

Fix that stayed: **models stacked at the same XY get 1 mm of descent**
(`stacked_offset`), separating touching faces. Measured at the user's point:
contention drops from **1600 → 558** pixels. Combining with `--tile-shrink 0.97` brings it to 539;
the remaining ~539 are between different placements of the same material and still have
no identified pair — the batch merges several models, so identity is lost.

Record of what was tried before (all measured, all reverted): global
`backface culling` (fixes 1600→33 but erases the floor), reversed-Z, `GREATER_OR_EQUAL`,
`DAO_VK_DEPTHBIAS`, `--tile-shrink`.

Old passage (kept as history): **backface culling on by default** in both backends (software keeps
positive screen area; GPU uses `frontFace = CLOCKWISE` + `CULL_MODE_BACK`).
Measured at the user's point: contended pixels drop from **1600 → 33**. software×Vulkan
parity with culling and nearest sampling: **0.29%** difference.
`DAO_CULL=0` turns it off (the rasterization unit tests use that).

### Shimmering of overlapping floor (earlier investigation)

Symptom reported with `--present`: textured surfaces shimmer while walking, and
**disappear with `DAO_VK_NODEPTH=1`** — so it is depth contention, not
shading. The user located it as "two overlapping floors".

Measurements made here:

- **static** frames on the GPU are identical (0% difference over 4 captures) → it is not
  temporal instability;
- rotating 0.0005 rad changes 0.32% of the pixels, in blotches, not silhouettes;
- reversed-Z and `GREATER_OR_EQUAL` did **not** change that number (reverted);
- the `.rml` lists **21 duplicate models** with the same file/position/orientation —
  now discarded (`placed_once`), with a warning under `DAO_AREA_DEBUG`.

Optional fix for nearly coincident surfaces: `DAO_VK_DEPTHBIAS=1` applies
a monotonic per-draw depth bias (`-1e-6 * (index % 64)`, via
`VK_DYNAMIC_STATE_DEPTH_BIAS`), so the last draw wins deterministically
instead of by float noise.

### Texture filtering (mipmaps + anisotropy)

The GPU sampler was `NEAREST` with `maxLod = 0` and a single mip: textured
surfaces "crawled" while moving the camera. Now:

- `upload_texture` generates the **mip chain** by linear blit (image created with
  `TRANSFER_SRC | TRANSFER_DST | SAMPLED`, `mipLevels = floor(log2(max(w,h))) + 1`);
- default sampler with `LINEAR`/`LINEAR`/`MIPMAP_MODE_LINEAR`, free `maxLod` and
  **anisotropy** up to 8 (bounded by the device's `maxSamplerAnisotropy`).

`DAO_VK_NEAREST=1` returns to the exact mode (nearest, no mips) that the parity tests
use — `native/tests/vulkan_render_tests.cpp` turns that mode on at the start. Measured:
default frame vs `DAO_VK_NEAREST=1` differs in 15.3% of the pixels, that is, the mip
chain is in fact in use.

### Swapchain and presentation (`--present`)

`--present` creates a Vulkan window (SDL + `SDL_Vulkan_CreateSurface`) and the backend
presents directly to the swapchain: the frame is rendered to the offscreen target, copied
by **blit** into the acquired image and handed to the presentation engine (`FIFO`,
vsync). The old path (readback + SDL texture) remains the default.

Verified with **Xvfb** (`:99`) and X11 WSI: a screen capture shows the frame
rendered inside the window, and 200 frames at 640×480 take ~2.55 s wall time
(including ~1.5 s of scene setup) — that is, ~5 ms/frame without vsync.

Honest caveats:

- tested only on **X11/Xvfb**; on the user's Wayland desktop SDL uses Wayland
  WSI, which was not exercised here;
- `resolve()` returns an empty `Surface` while presenting (there are no pixels for
  the caller);
- window resize recreates the swapchain only when `vkAcquireNextImageKHR`
  returns `VK_ERROR_OUT_OF_DATE_KHR`.

### Interactive viewer on the GPU

`--interactive --backend vulkan` works: Vulkan frames are resolved and
presented via an SDL texture (no swapchain). Cost per frame at 480×360:
`begin 0.01 ms` + `resolve 2.46 ms` after **caching the mesh buffers between
frames** — before, `begin_frame` re-uploaded all the geometry and cost ~5.8 ms.
The cache is indexed by the `MeshData` address + vertex/index counts;
valid because animation goes through palettes, not by rewriting vertices.

The camera orbit had the wrong basis: the spherical formula still assumed
**Z-up** (`x/y` in the plane, `z` as height), while the render space is **Y-up**.
Result: the left/right arrow turned the camera **up/down** (elliptical motion)
instead of orbiting the character. Fixed: `eye = (t.x − d·cosP·sinY,
t.y + d·sinP, t.z + d·cosP·cosY)`; `DAO_UP_Z=1` keeps the old variant.
Verified by measurement (constant height 13.258 at yaw 0/90/180/270) and by frame
(floor medallion and standing columns). The interactive mode's pitch is now limited to
±1.35 rad.

### Free camera (`--fly`, key `F`)

Besides walking (WASD tied to the nav grid), there is now a free camera: `--fly` starts
in it and `F` toggles it in real time. Controls: **W/S** forward/back along the view
direction, **A/D** strafe, **Q/E** down/up along the world axis, **Shift** speeds up
(4×), **right button + mouse** turns (relative mouse), arrows keep turning.

Turns now come from the **key state**, not the OS auto-repeat: before, rotation
only advanced on each repeated event, so pressing any other key stole the repeat and
the camera stopped. `D` and `F` read the wrong variable (`down`, which
is Q's descent flag), which left D inoperative and F dead; fixed to
`down_state`. The yaw sign was inverted to "left arrow turns left"
(forward is `(sin yaw, cos yaw)`), the strafe vector became
`(cos yaw, 0, sin yaw)` and the mouse now adds instead of subtracting.

Movement keys now also come from `SDL_GetKeyboardState` (by **scancode**),
not only from events: on the user's Wayland, SDL does not resolve letter keysyms
(arrows and numeric keypad arrive, letters and space do not), and polling keeps WASD/QE
working in that case. `Tab` toggles fly/walk as a layout-independent shortcut
(the letters may not arrive). If the keyboard stays mute, `SDL_VIDEODRIVER=x11`
fixes it — verified with Xvfb: under the x11 driver the letters arrive normally.

Verified without a window (dummy driver): starting from `(-7.61, 14.76, -64.19)` with
`--auto-forward`, after 600 frames the camera is at `(-3.95, 12.39, -69.54)` —
displacement parallel to the view vector `(cosP·sinY, −sinP, −cosP·cosY)` and with a
negative vertical component, as expected for pitch 0.35.

The interactive mode camera now respects `--distance` (before it was fixed at 6 m
and went into walls).

Data observation: from the genitivi spawn the view is the actor + bones over an
empty background — it is the gap already recorded (room 0's `.rml` has no floor/structure
at that point).

## No floor in the courtyard (verified, not our bug)

Genitivi point `(0.53, −11.0, −3.83)`:

- **42 models** from all the `.rml` have bounds containing the point — and **all**
  come from `lak401d_0.rml`, which has only **76 models**: `prp_snow*`, `prp_icicle*`,
  `TVI_Smstair_01_0`, `blk_05_0`, `fxe_swampcloud_p`.
- `lak401d_0_ll` (the level "shell") **has no mesh**: GFF4 with `6000` name,
  `6005` empty, `6306` empty child list, scales 0. That is, the shell is an empty
  marker, not geometry.
- With the interior filter off the view fills with **snow** (the courtyard ground is
  made of `prp_snow*`), and even so it does not form a continuous surface.

Conclusion: the courtyard floor **is not in the `rml`** (nor in a large model from another
room — the bounds sweep covers all 30). What exists there is snow/ice and
props. Either the terrain comes from another system (heightmap/terrain not yet
decoded), or room 0 is just decoration over a floor the game assembles by
another path. Recorded as a **data gap**, not as a loading defect — and that is why
`--interior` makes exactly that view worse.

## Free camera (`--at`) and the open problem of close-up framing

`--at x y z` was added (explicit viewpoint, without needing an actor) and
`--room-radius` culling now anchors at that point when it exists.

Measurements while trying to frame the interior:

| target | result |
| --- | --- |
| genitivi actor `(0.53, -11.0)` | empty + props passing close |
| center of room 8 `(0, 30)` | empty (only a snow fragment in the corner) |
| dense cluster of room 8 `(-16, 44)` | empty (1 fragment) |

That is: at small distance the current camera **does not frame** the geometry that
exists — and the data confirm there is geometry there (22 models within a radius of 5
units at `(-16, 44, 0)`; room 8 has 323 models and `TVI_Floor_01/02_0` floors).

Recorded conclusion: the problem is now the **camera**, not loading.

**Canonical camera implemented** (`make_look_at` + `make_perspective`, up `+Z`,
eye on a sphere around the target). Two real defects appeared in the swap:

1. **Multiplication order**: with a row-vector convention the combined matrix is
   `view * projection`; I was using `projection * view`, which sent every
   triangle off-screen (12,104 triangles processed, **0 fragments**).
2. **`m[15]` of `Mat4`**: the identity matrix leaves `m[15] = 1`, so the `w` row
   became `(0,0,-1,1)` and `w = -z + 1`. With the level's depth in
   large units that also threw everything out. Now `m[15] = 0`.

After the two fixes rasterization actually happens:
`triangles 81,144, fragments 1,391,788, drawn 1,170,004`.

To investigate, `--yaw`, `--pitch` and `--exclude <substr>` were added
(discards room models whose name contains the text). Orbital sweep at
`(-16, 44, 2)` with `--distance 18 --pitch 0.15`:

| yaw | result |
| --- | --- |
| 0.0 | flat bands |
| 1.57 | empty |
| 3.14 | (same, no readable geometry) |
| 4.71 | (same) |

That is, coverage is asymmetric: in one direction there is a huge surface, in the
opposite one the void. This is consistent with the camera being **stuck/entering**
a large mesh (terrain/`blk*`) and not with missing geometry.

**Real bug found along the way**: some room models decode with
degenerate extent of **3.4641e9 units** (`prp_collision_wall_0`,
`fxe_tree_beam_blur`, `fxe_swampcloud_p`, `fxe_snow_light`, `fxe_moonbm_s_p`,
`fxe_fire_*`). Drawn like that, they surround the camera and the frame becomes a
flat wall — that is what produced the "flat bands" at any angle.
Now the viewer **discards models with diagonal > 5,000 units** (counted under
`missing`): `models 133` instead of 147, `missing` rises from 13 to 27.

After that the frame is still filled by nearby geometry (a wall at
18 units with FOV 0.9 covers the screen), but the materials resolve: `13` materials,
**11 with diffuse**, 5 tinted. That is: it is no longer a projection or
material problem, but a framing/occlusion one — what is missing is an inspection camera in
wireframe/per-material ID to separate "real wall" from "mesh stuck to the lens".

**Blockout materials**: `BLK_Master.mao` and `black.mao` (in `global.rim`) have
**zero texture bindings** — they are blocking/collision volumes, not visible
geometry. Walls, pillars and domes that use `BLK_Master` (measured: `tvi_wall_01_0`,
`tvi_smdoorw_02_0`, `tvi_pil_06/10_0`, `tvi_dome_01/02_0`, `blk_05_0`) appeared
as a flat surface covering the camera. The viewer **discards the `BLK_Master`/`black`
submeshes** (escape hatch: `DAO_SHOW_BLOCKOUT=1`). **Correction (phase 42.21):**
this is per **submesh**, not per model. Many architectural meshes carry a blockout
submesh *next to* visible submeshes (`FCA_LrgWall06_0`: `BLK_Master` + two
`fca_master`; `FCA_Pillar01_0`: `fca_master` + `BLK_Master` + `fca_master`;
`FCA_Arch01_0` likewise). The earlier whole-model check dropped those walls,
pillars and arches entirely, which is what made the castle look roofless and
open; dropping only the blockout submesh restores the walls/arches/roofs.
`models 147 → 88`, `missing 13 → 74` was measured for the pure-blockout case; in
the castle (`hrt201d`) the visible count rises from 2,146 to 2,640 placements
(298 unique meshes) after the submesh-level fix.

With that the point `(-16, 44, 4)` stops being a uniform wall, but the frame
keeps being dominated by nearby surface. The view that **works reliably**
is the whole-area/overhead one (it is the one that has been used as a
reference); "from inside" framings at arbitrary points are still not reliable,
and I will not claim otherwise.

What is **not** solved: even drawing 1.17 M fragments, the frame at
`(-16, 44, 2)` at `distance 22` comes out as flat bands — that is, the camera
is probably inside/stuck to a large surface, and there is no way to
distinguish that today without testing culling (done: `DAO_CULL=1/2` does not change it) nor
without an orbital inspection camera. Recorded as open.

## Attempt to use the cutscene camera as an oracle (negative)

The idea was to take an **authored** camera position in a `.cut` instead of guessing
coordinates. Probe: scan the first 400 of the 3,698 `.cut` files looking for actors
with the temple tag (`urn200*`, `genitivi`, `cultist`).

Result: **0 of 400**. That is, cutscene actors do not use the area's tags
(`urn200cr_*`), so that matching does not work as a shortcut — the correct binding is
by `CutActor.tag`/`index` mapped in the `.cut` + area `.cut`, not by prefix.

Also tested: isolating room 8 (`--room-radius 12`, 13 models) and looking from 30
units with pitch 0.6 → empty frame; the camera/orientation at that point is still
unreliable. The **whole-area** view remains the only reproducible one.

## `--at` now uses area coordinates (correct mapping)

`y_up_to_z_up` maps area `(x, y, z)` to **`(x, z, -y)`** (checked in the
matrix itself), and not `(x, -z, y)` as I had written before. With the pair
swapped, a target at `(-16, 44, 2)` landed at `z = 44` while **all** the area
geometry lives in `z ∈ [-96.9, 11.2]` — result: black frame, no
fragments at all. Fixed, the same `--at` starts rasterizing for real
(`triangles 32,776, fragments 1,160,451`).

What this shows: the earlier interior views did not fail because of projection, but
because the target was above the level. With the mapping fixed, `--at (-16, 44, 2)`
at 18 units lands **inside** a wall (flat bands) — the next step toward
"looking from inside" is a camera collision test (`pull back until out of the mesh`)
or using the navigation grid height as the floor reference.

## First controllable viewer (`--interactive`)

`dao-area-view --interactive` opens an SDL2 window and lets you **actually walk**:

- `W`/`S` forward/back, `A`/`D` sideways, `←`/`→` turns the camera, `↑`/`↓` tilts,
  `Esc` exits.
- Movement at 1.6 m/s, accepted only when the destination cell is walkable in the nav
  grid (`nav_grid::is_walkable`); rejected steps are counted.
- Third-person camera at 6 m, target 1.5 m above the feet; area→render
  conversion `(x, y, z) → (x, z, −y)`.
- `--frames N` (finite loop) and `--auto-forward` exist to test without a display:
  with `SDL_VIDEODRIVER=dummy` the check passed (60 frames, 0.29 m walked,
  final position `(0.69, −10.76)`), and `--offscreen` saves the last frame.

Measured limit: with the **software** backend and `--room-radius 120` a frame costs
hundreds of ms (full grid ≈ 1.5–2 s), so this is good for validating the
logic, not for playing. For real use a **Vulkan swapchain** is missing (today the
Vulkan backend is offscreen only).

The interior frame near `(0.53, −11.0, −3.83)` shows an actor, skeletons and
snow patches **without a continuous floor**. Investigated (see "No floor in the courtyard"
below): it is not a loading bug — the data does not have that floor.

## Vulkan backend in the viewer (`--backend vulkan`)

`dao-area-view` now accepts `--backend vulkan` and uses `create_vulkan_backend()`
(offscreen; the result is resolved and presented by the caller). It runs: the hall
scene renders with the Vulkan backend and writes a BMP.

**But it is not yet equivalent to software.** Same view, same size
(640×480), same arguments:

```
mean abs diff 116.7   pixels differing >12: 167,629 (54.6%)
```

### Where the divergence begins (measured)

Bisection by number of batches (`DAO_MAX_BATCHES`, 320×240, same view):

| batches | diff | lit software | lit vulkan |
| --- | --- | --- | --- |
| 28 | 1.3% | 76,796 | 76,735 |
| 32 | 1.4% | 76,794 | 76,721 |
| 34 | **21.5%** | 76,794 | 76,736 |
| 36 | **54.6%** | 76,543 | 61,078 |
| 40 | **54.6%** | 76,541 | 61,054 |

That is: up to 32 batches the GPU matches (1.3–1.4%, sampling noise); at 34 a
**color** error starts (equal coverage, 21.5%); at 36+ geometry disappears (lit drops ~15k).

Two causes found in the backend code, both per-draw allocation:

1. `texture_set()` allocated **one descriptor set per draw without a texture** and did not
   reuse it — fixed with `white_set_` (cache of the white set).
2. `draw_instanced()` creates **one instance `VkBuffer` per draw** and never
   frees it; with dozens of batches that exhausts allocations and the draws start reading
   the wrong state. The correct approach is an instance arena with a per-draw offset (as is already
   done with the UBO via `STORAGE_BUFFER_DYNAMIC`), not one buffer per call.

Fixed this round (real hygiene, but **without changing the divergence**):

- per-frame instance arena (`instance_arena_` + per-draw offset), with a
  fallback to a standalone buffer when the capacity estimate is wrong;
- `uniform_slot_` and palette cursor **reset every frame** — before, the UBO
  wrapped after ~13 frames with 40 draws, and all palette instances
  were written at offset 0 (the last draw won);
- `white_set_` cached (one set per draw without a texture).

**Bisection by count was misleading**: the problem is per *batch*, not per number. With
`DAO_ONLY_BATCH`:

| batch | diff |
| --- | --- |
| `trashpile` | 0.0% |
| `prp_pot01` | 0.0% |
| `snowpack` | **21.1%** |

That is, the 21.5% of "34 batches" is just `snowpack` entering the list (index 33), and
the 54.6% of 36+ adds the large batches (`tti_master` 4096×1024, `tvi_master`
4096×512). The backend passes the synthetic test of **64 draws with 256×256 textures**
(difference 0), so it is not a draw, descriptor or texture limit.

Per isolated batch (`DAO_ONLY_BATCH`, 320×240):

| batch | diff | lit software | lit vulkan |
| --- | --- | --- | --- |
| `trashpile` | 0.0% | — | — |
| `prp_pot01` | 0.0% | — | — |
| `tti_master` (4096×1024) | 0.0% | 76,800 | 76,800 |
| `snowpack` | 21.1% | 76,800 | 76,800 |
| `tvi_master` (4096×512) | **44.8%** | 76,523 | **60,460** |

Two distinct symptoms, both per batch:

- `snowpack`: identical coverage, only **color** differs → shading/
  interpolation hypothesis on nearly coplanar surfaces.
- `tvi_master`: the GPU **draws ~16k fewer pixels** → geometry being clipped
  or discarded (suspected far/near plane clipping, since software
  draws the distant floor).
- `tti_master`, `trashpile`, `prp_pot01` match exactly → not a draw
  limit, descriptors or texture size; the synthetic test (64 draws, 256²)
  also passes with 0.

Far plane tested and **ruled out** as the cause of `tvi_master`: with
`DAO_FAR=20000` and `DAO_FAR=1000000` the result is identical (diff 44.8%, lit
76,523 vs 60,460 in both cases).

The old hypothesis (z-fighting) was tested and **ruled out**: two coplanar quads
pick the same winner in both backends (`coplanar` test in
`vulkan_render_tests.cpp`). — the difference looks like
z-fighting/depth order between backends (software and GPU tie at z and
pick different pixels). It needs a test with two coplanar quads to
confirm.

Measured later: 34 batches → **21.5%**, 40 → **54.6%** — identical. That is, the defect
is not allocation churn nor the cursor: `vkAllocateDescriptorSets` does not fail
(`DAO_VK_DIAG=1` shows the 34 allocations ok) and each draw gets its texture.
Next step to really attack it: a synthetic reproduction in
`native/tests/vulkan_render_tests.cpp` (N meshes with distinct textures, comparing
against software), where the case is isolable outside the area scene.

That is: the GPU path in the area viewer has a problem (software remains
the reference and is what is committed as correct). `tint` was already
known to be ignored in Vulkan; 54.6% differing pixels is more than that —
probably texture/ordering per item. It stays open as a known defect, with
the measurement recorded so as not to claim a parity that does not exist.

## No floor in the courtyard (verified, not our bug)

Genitivi point `(0.53, −11.0, −3.83)`:

- **42 models** from all the `.rml` have bounds containing the point — and **all**
  come from `lak401d_0.rml`, which has only **76 models**: `prp_snow*`, `prp_icicle*`,
  `TVI_Smstair_01_0`, `blk_05_0`, `fxe_swampcloud_p`.
- `lak401d_0_ll` (the level "shell") **has no mesh**: GFF4 with `6000` name,
  `6005` empty, `6306` empty child list, scales 0. That is, the shell is an empty
  marker, not geometry.
- With the interior filter off the view fills with **snow** (the courtyard ground is
  made of `prp_snow*`), and even so it does not form a continuous surface.

Conclusion: the courtyard floor **is not in the `rml`** (nor in a large model from another
room — the bounds sweep covers all 30). What exists there is snow/ice and
props. Either the terrain comes from another system (heightmap/terrain not yet
decoded), or room 0 is just decoration over a floor the game assembles by
another path. Recorded as a **data gap**, not as a loading defect — and that is why
`--interior` makes exactly that view worse.

## Camera: final convention (three real bugs fixed)

1. **`m[15]` of the perspective**: the identity matrix leaves `m[15] = 1`, so the
   `w` row became `(0,0,-1,1)` and `w = -z + 1`. Now `m[15] = 0`.
2. **Product order**: `project()` reads `m[3]/m[7]/m[11]/m[15]` for `w`, that is, the
   rasterizer uses **column-vector** (`M * p`). The correct combined matrix is
   `projection * view`; I had swapped it to `view * projection`, and then `w` came
   straight from the perspective row (`w = -z_world`), discarding almost everything:
   `triangles 16, fragments 0`. After the fix: `w = 20.5` for a vertex at
   20 units ✓.
3. **"Up" axis**: it is **+Y**, not +Z. With `up = +Z` the character came out **lying down**;
   with `up = +Y` it stands and the area stays coherent seen from above.
   `DAO_UP_Z=1` keeps the old mode to reproduce the defect.

Verified state: character standing and textured at 5 units
(`--tag urn110cr_genitivi --distance 5`), whole area rendering from above, and
`--at (-16, 44, 1.5) --yaw 1.57` showing the snow/terrain meshes that
exist there. What does **not** exist at that point are walls/structures — it is isolated
terrain in `lak401d`, which matches the data analysis (room 8 has 323 models,
almost all snow/ice props and terrain, and the floor search found the nearest
at 27 m).

## First readable temple frame (recipe)

With the camera fixed, the largest room (`lak401d_15030`, 304 models, box
`[-103.3,-36.6,-99.9]..[109.3,196,112.7]`) shows real architecture:

```
dao-area-view "<root>" --area urn200ar_ruined_temple --rooms --room-radius 120 \
  --limit 1 --at 3 79.7 6.4 --distance 70 --pitch 0.5 --yaw 0.6 \
  --offscreen hall.bmp --width 1000 --height 700
```

Observed result: slab floor with a central medallion (concentric rings,
repeated motifs), rectangular platforms with edges, columns/capitals,
arches and friezes with rosettes — the temple ruin. `models 463`, `unique 73`,
`cache 390`.

### There is no "interior" flag in the data (verified)

Fields checked, so as not to repeat the doubt:

- **RML, per model** (`3050` → struct): `4` position, `5` orientation, `3059`
  scale, `3061` model id, `3062`/`3063` file names, `3109` flag,
  `3320` alternate name, `3321`/`3322` bounds center/radius, `3326`, `3504`,
  `3505`, `3506`. **No interior/exterior field.**
- **Flag `3109`**: values only `0` (2,704 models) and `2` (93). The 93 with value `2`
  are `prp_wallhang_01/03/04` (43), `fxe_moonbm_*` (22), `PRP_Snow02` (12),
  `prp_snowp01/03` (10), `fxe_tree_beam_blur` (4), `prp_icicle07` (2) — that is,
  FX, snow and tapestry: looks like an effect/shadow flag, **not** an interior one.
- **ARL, per room** (`3016` → struct): only `3031` id, `3033` file, `3140`/`3141`
  bounds.
- **ARE** (GFF3): 20 keys (`Name`, `Tag`, `Layout`, `Map`, object lists…),
  none for interior.
- **RML top**: `3047`/`3099`/`3164` are lists of room ids (visibility/
  neighborhood), `3165`-`3167` are fog color/range, `3168`/`3169` = 0.

Conclusion: the `--interior` filter **is a heuristic by name**, because the data does not
carry that distinction. The closest signal (`3109 == 2`) selects effects and
decoration, not "exterior".

### Filter by flag (data-driven): `--exclude-flag 2`

Field `3109` is now exposed as `RoomModel.flag` (Python and C++), and the viewer
gained `--exclude-flag <n>`. Measured use in the hall view:

```
--interior --exclude-flag 2   ->  models 255, unique 67
```

Visual result: architecture (slab, medallion, ruined walls, arches, columns,
buttresses) stays readable and **without structural loss** — what goes away are
snow/FX/tapestry overlays. Since the data explicitly says what goes away
(`flag == 2`), this is preferable to the name filter when you want
justification in the data; `--interior` remains as a convenience.

### Interior filter (heuristic): `--interior` adds exclusions
(`snow`, `icicle`, `treeline`, `fxe_`, `snowpack`) because the same `.rml` places
exterior props inside the rooms. Measured in the same view: `models 463 → 266`,
`unique 73 → 67`; the floor medallion, the column bases and the capitals/arches
become unobstructed. It is a heuristic by name, **not** a rule of the data.

What still clutters the frame: white masses of **snow/ice** (exterior props) cover
parts of the floor and architecture; they are geometry placed by the `.rml`, not a
render failure. For a clean interior view it would be necessary to
filter props by type/use (e.g. exclude `prp_snow*`/`snowpack`) or use the room's
"interior/exterior" object list.

## Earlier record

`--at` received coordinates in the same order as the area (`.are`/`.rml`/nav grid:
X, Y, Z), but the renderer works in the space swapped by `y_up_to_z_up`
(``(x, y, z) -> (x, -z, y)``). Result: target and culling landed in different
places (it got to `models 0` with `room-radius`). Now the conversion is done
once, at the input, and applies to both: `center = (x, -z, y)`.

Verification: the whole-area view keeps rendering
(`triangles 1,141,914, fragments 1,480,518`, 800×600 screen covered), and with
`--at -16 44 2` culling keeps geometry again (44 models). Even so the
close-up frame stays black — the close camera remains unreliable, and that is
the real pending issue, not the coordinate space.

## Pending

- Textures and materials of the room models (the material path already exists in
  `dao-area-view`, it just needs wiring here).
- Frustum/occlusion clipping: today everything goes into the same buffer.
- Integrate with `dao-area-view` (actors + props + scenery in the same frame),
  choosing the right environment per area instead of a manual `--env`.
- Find out the temple's environment (item above).


## Who the trigger calls (speaker chain)

Genitivi's trigger stores `TRIG_TALK_SPEAKER = urn110cr_genitivi` in a local
variable, so the next question is answerable from the data: **who this speaker is and
what he says.**

* `urn110cr_genitivi.utc` → `DialogResRef = urn110_genitivi`, `Plot = 1`,
  `IsPlotGiver = 1`, `TeamId = 1`.
* `urn110_genitivi.dlg` → **624 nodes**, 9 roots, each node with a `strref` and links.

Two factual corrections appeared along the way, and both cost time:

1. **DAO's speech tables are GFF4 `TLK `**, not TLK V3 — the file starts with
   `GFF V4.0` and the V3 reader returned garbage (ids like 274524, 18,060 entries
   `0xFFFFFFFF`). Read as GFF4 (field **19001** = list of `STRN`; **19002** = id;
   **19003** = text), `core_en-us.tlk` has **69,126 entries** with real text
   ("Between the Tevinter Imperium, Rivain, and the Free Marches sits the nation of
   Antiva…").
2. **The tables are loose files** in `packages/<package>/data/talktables/` — the
   resource index lists **zero** `.tlk`, the same pattern as `.bik`/`.fsb`.

**Resolved**: the `strref` was right; the table was wrong. The `.dlg` node stores the pair
`{'strref': 62240, 'text': ''}` (field 12201), and those ids index the **module
table** — `modules/single player/data/talktables/singleplayer_en-us.tlk`, with
**146,066 ids** and 194,753 declared entries (above the generic 100k limit of the
GFF4 reader; the speech table raises that limit). The `core_en-us.tlk` (51,846 ids)
carries codex and UI — 62240 is simply not there.

What Genitivi's trigger says, measured:

```
[0]  urn110cr_genitivi  "My own expedition! My own team... I can't wait to get going!"
[9]  urn110cr_genitivi  "If it isn't the champion who succeeded in the quest for the Sacred Urn!"
[21] urn110cr_genitivi  "I didn't expect to see you so soon, my friend. Do you bring good news?"
```

`OWNER` and `PLAYER` in the node are **roles**, not tags: `OWNER` resolves to the tag of the
creature that owns the conversation. The tables are loose files and the strings come with a
terminating NUL, so the reader strips it.


## The dialogue graph, walked

Each `.dlg` node stores its outgoing links in field **12400**; a node with more than one
link is where the player chooses. `walk_conversation` traverses in depth from
a root, with a visited set (a graph with a loop terminates) and translates the node's role:
`OWNER` → creature tag, `PLAYER` → "player".

Measured excerpt, Genitivi from node 0 (which offers **4** replies):

```
[0]   urn110cr_genitivi  My own expedition! My own team... I can't wait to get going!
  [267]  player         Why are you still here then?
    [1]  urn110cr_genitivi  Oh, so much preparation! I have to gather the right team...
      [268] player         (empty)
        [2] urn110cr_genitivi  And with this Blight and the trouble in Denerim...
  [270]  player         Have you learned anything more about the Urn?
    [4]  urn110cr_genitivi  No, I haven't been able to go back. I am re-reading all the books...
```

The empty replies (168847, 168848, 168850) **exist** in the table with empty text:
they are the editor's "continue" nodes, not a read failure — worth recording so as not to
chase a defect where there is none.

Not yet evaluated in the walk: the **conditions and scripts** attached to the nodes. That
needs the VM in the loop, and it is what decides which replies the player really sees.


## The trigger runs to the end

What was missing was not decoding: it was **state the runtime needs to own**.
`GameState` carries the hero, followers, active modal abilities and the module, and with
that four calls stop crashing the script:

| id | signature (`script.ldf`) | answer |
|----|---------------------------|----------|
| 129 | `int IsFollower(object)` | 1 if the creature is in `followers` |
| 502 | `object GetHero()` | the state's hero, or an invalid object |
| 224 | `object GetModule()` | the state's module |
| 726 | `int IsModalAbilityActive(object, int)` | 1 if the ability is active for that creature |

Result measured on `gen00tr_talk.ncs`: **`halted retn`, 168 instructions, 1 decision
(`8 == 8` → true), 0 writes** — and the same with or without a hero in the state. Before,
the script died at instruction 140.

The semantics here are honest and must be read as such: **this runtime has no party
or modal ability enabled**, so `IsFollower` is false and `IsModalAbilityActive` is
zero because nothing was enabled — not because the game says so. When the runtime gains
real abilities and party, those answers will come from the simulation.


## The NCS walker in C++, with exact parity

The Python oracle already walked the scripts; the project rule requires the runtime to
do the same, byte for byte. `native/src/content/ncs.cpp` repeats the walker with the table
of **51 opcodes** and the same operand widths, and `script_digest` reproduces the
Python `mix` (each value becomes eight little-endian bytes of FNV-1a 64; strings
enter as length + byte by byte).

Sweep measured on `packages/core/data/designerscripts.rim`:

```
scripts 253  compared 253  failed 0  mismatched 0
gen00tr_talk.ncs  length 9106  instructions 1363  strings 88  digest bbbcd842c51c2b03
```

The native test (`dao-ncs-tests`) pins a synthetic script with the same digest as the
oracle (`0c8af765a972e9c1`) and rejects a wrong signature, a declared length beyond
the payload and an unknown opcode. The C++ VM does not exist yet; the walker is its first
piece.


## `script.ldf` in C++, and the 11 declarations the scanner was missing

The action table now exists in the runtime: `native/src/content/script_ldf.cpp` reads
`<type> <name>( <params> ) = <id>;`, with "the last declaration wins" and a merge that
preserves the primary.

Measured parity:

```
script.ldf    653 actions  digest 7f69b6c4edc6b8e4
cscript.ldf   160 actions  digest b1c7b52809757e9a
```

The first C++ scanner returned **642** actions against the oracle's 653. The cause: 11
declarations in the BioWare file put **a space between the name and the parenthesis**
(`int Foo (int a)`), and the scanner required `'('` immediately after the name. The Python
regex accepted `\s*\(`. It was not a semantic difference, it was sensitivity to
formatting — the same kind of silent loss that already appeared in the VM stack. Fixed
with `skip_spaces` before the parenthesis test; now both sides give the same
set and the same digest.


## The VM in C++ and the behavioral sweep

The runtime now executes scripts: `native/src/content/script_vm.cpp` repeats the oracle's
stack model (pre-allocated slots, `sp`/`bp`, `cpdownsp` writing without freeing,
`movsp` freeing, `jsr`/`retn`), the arithmetic/comparison/logic/bitwise and the engine
routines over `GameState`.

The verification is not "run a script and it looks right": both sides run **all** the
scripts of `designerscripts.rim` with the same (empty) table and no event, and compare
instructions executed, stop reason, decisions (offset, operands, operator, branch) and
local variable writes.

```
scripts 253  mismatched 1
gen00tr_talk.ncs  168 instructions  retn  1 decision (8 == 8)  0 writes
```

The sweep flagged **one** divergence (`ai_enable.ncs`) and it led to a real defect,
present on **both** sides: the argument order. `arguments` is built by popping,
which returns the parameters **in order** — the first parameter comes out first. So:

* `GetLocalInt(oObject, sVarName)` → the name is the **last** argument;
* `SetLocalInt(oObject, sVarName, nValue)` → the name comes **before the value**.

Measured in the code itself: in `gen00tr_talk` offset 320 the compiler pushes the name
`TRIG_TALK_REPEAT` and **then** the object (const 0), and at 8605 it pushes value, name and
object; in `ai_enable` offset 53, `GetModule` (224) enters as the first parameter of
`SetLocalInt` (64, argc 3). Both VMs read `arguments[0]` as the name — that is, the
object — and **got it right by accident** because the value read fell to the default 0.

After the fix: **253 / 253 identical scripts**, and Genitivi's trigger stays
at 168 instructions, `retn`, one decision and zero writes.

Besides the sweep — which depends on the installation — the VM has a **hermetic** test
(`native/tests/script_vm_tests.cpp`, ctest `script-vm`): six payloads assembled byte by
byte, with the same values the oracle produces. It pins what the sweep only
finds by accident: which argument is the name in a local read, which local write
records and returns the value, that `add` of two strings concatenates, that `cpdownsp`
outside the live stack fails, and that the event guard records the decision `8 == 8` with the branch
taken.

A real defect appeared in the sweep and was fixed on both sides: a game script
applies `neg` to a string, and the oracle died with `TypeError`. Now both stop at the
same offset with `ScriptVmError` — arithmetic on non-numeric is a script failure, not a
silent zero.


## The trigger running in the runtime, without the oracle

The last link was joining the data on the C++ side: `native/src/world/trigger_state.cpp` reads the
ARE line (which places the trigger and can override variables), the `.utt` template
(defaults plus `EventScript`) and the compiled script, and hands it to the runtime `Machine`.
`AreaObject` now carries the object's own `VarTable`, because the same `.utt`
serves triggers configured in different ways.

### Area transition is script, not data (phase 41.14)

No waypoint, placeable or `.utt` in Castle Cousland carries `LinkedTo`,
`Transition` or `Target`: the area transition is the action
`int DoAreaTransition(string sArea, string sWaypointTag)`, **745** in `script.ldf`.
The VM records the request (`ExecutionResult::transitions`) and returns 1; loading the area
is the host's decision. `dao-trigger-run` prints the `transitions` list.

Trigger state measured with event 8 (`EVENT_TYPE_ENTER`):

| trigger | script | stops at |
|---|---|---|
| `bhn100tr_start` | `bhn100tr_start` | `retn` (54 instructions) |
| `bhn100tr_night_transition` | `bhn100tr_night_transition` | `GetPlotEntryName` (665) |
| `bhn100tr_fergus_init` | `gen00tr_talk` | `retn` (168 instructions) |

`HandleEvent` (121) is recognized and **not** forwarded — the runtime has no per-object
script registry, so what the handler would do still does not happen.

Measured with `dao-trigger-run <root> urn200ar_ruined_temple urn200tr_genitivi_intro`:

```
template urn200tr_genitivi_intro   script gen00tr_talk
variables 17                       instructions 168   retn
decision    8 == 8, taken          writes 0
```

The same numbers the oracle gives for the same trigger — but now the whole chain is
the runtime's: `ARE` → `.utt` → `.ncs` → VM → `GameState`, with no Python in the path.

Still outside the runtime, so as not to give the impression that it is ready: the dialogue (`.dlg`
plus the module speech table) is read only in the oracle, and the conditions inside the dialogue
nodes are not evaluated anywhere.


## Dialogue in the runtime

`native/src/content/dialog.cpp` reads the `.dlg` (GFF4) and `walk_dialog` traverses the graph from
a root, resolving each line through the **module** speech table (with
`core` as the base, the module winning). Labels measured: roots **0x2EE0**, nodes
**0x2EE2**, speech **0x2FA9**, speaker **0x2FAA**, listener **0x2FAB**, links **0x3070**.

A read correction cost three attempts and is worth recording: the speech field
**is not** a generic struct with `strref`/`text` — it is a **talk reference**
(`ValueKind::tlk`), which carries only the id; the text lives in the module table. The oracle
exposes the same field as `{"strref": n, "text": ""}`, which suggested a struct and made me
look for named fields that do not exist.

Measured with `dao-dialog-walk <root> urn110_genitivi --start 0 --owner urn110cr_genitivi`:

```
624 nodes, 9 roots        node 0: 4 replies
[0]   urn110cr_genitivi  "My own expedition! My own team... I can't wait to get going!"
[267] player            "Why are you still here then?"
[1]   urn110cr_genitivi  "Oh, so much preparation! I have to gather the right team..."
[268] player            (empty — continuation node)
```

The same lines, in the same order, that the oracle produces. What remains outside: the
node **conditions** are not evaluated on either side, so the walk
shows all reachable replies, not the ones a specific save would see.


## Where the dialogue conditions are (measurement over 1,835 `.dlg`)

Before inventing a condition system, I scanned **all 1,835 `.dlg`** in the game
looking for any reference to a script or condition in the nodes:

```
markers b'SCRP' / b'cond'     0 files
non-GUID strings in the nodes 12100 (line label, 15,667)
                              12202/12203 (speaker/listener, 4,853 / 1,023)
                              12218 (portrait .dds, 40)
```

No `.dlg` carries a condition or script. What exists is: line label, role or
**tag** of the speaker, listener, speech (talk reference), links, VO and a portrait. The
conditions that decide which replies appear **are not in the payload** — they live in
module logic (plot flags and the scripts that talk to `SendGameEventRunDatabase`),
outside the `.dlg`.

Practical consequence, and it is the reason to record this instead of implementing: the walk
the runtime does today is **as complete as the data allows**. No field is missing
decoding; there is no field. Implementing "dialogue conditions" would require the plot
and event model of the module, which is other work — and that is where the next step really is.


## What the script needs from the engine (measured, not assumed)

With the trigger running, the question became: **how many of the 253 scripts can the VM
execute?** The answer changed by implementing only what the data determines:

| routine | signature (`script.ldf`) | what the VM does |
|--------|---------------------------|----------------|
| 102 | `string SubString(string, int, int)` | slices the string |
| 103 | `int FindSubString(string, string, int)` | returns the index or −1 |
| 117 | `object GetEventObject(event, int)` | event object, or invalid |
| 175 | `void SendGameEventRunDatabase(int, object, object, int, int, string, string, string)` | **records** the event in `result.dispatched` |
| 211 | `object GetObjectByTag(string, int)` | registered object, or invalid |

Plus `nop2`/`op2e` (0x2D/0x2E), whose width the byte sweep had already measured as
zero.

Result measured on `designerscripts.rim`, with event context
(`trigger_enter`, type 8, creator filled in):

```
complete (retn)        57 of 253      (5 with no event at all)
tail: 104 (28)  399 (28)  96 (16)   …
```

A real defect appeared in that measurement and was worth fixing: `IsObjectValid` of a
reference **without a tag** (`OBJECT_INVALID`) gave **1** in the oracle and **0** in C++ — the
oracle created a fallback `ObjectState` for any `ObjectRef`, even the
empty one. That made `showstats.ncs` take different branches in the two VMs. Now both
say 0: a reference without a tag is not valid.

The remaining tail is AI, effects, music and timers — state the runtime does not
have, and implementing by guess would be worse than stopping here.


## String routines, and two divergences worth a finding

Second batch, all determined by `script.ldf`: `GetStringLength` (96),
`StringToInt` (51), `IsStringEmpty` (104), `GetEventInteger` (113),
`GetEventString` (119) and `SetMusicIntensity` (486, recorded as a `music_intensity`
event for the audio layer).

Two defects appeared in the sweep and were fixed:

1. **`GetStringLength` counts bytes, not characters.** The oracle used `len(str)` and the
   runtime, bytes; on any accented line the result diverged and the script took
   another branch. Now the oracle measures `len(text.encode("utf-8"))`, like the engine.
2. **The unknown-opcode message printed decimal with a hex prefix** —
   `0x32` (50) came out as `"0x50"`, which made me chase a nonexistent instruction for several
   measurements. Formatted in hexadecimal on both sides.

With event context: **63 of 253** scripts complete.

**Open, with evidence**: `astest.ncs`. The write `SetLocalString(oObject,
"RUNSCRIPT_VAR", <value>)` happens on both sides, but the read at 504 returns `"1"`
in the oracle and `""` in the runtime — that is, the stored value differs. I did not close this; it stays
recorded instead of hidden behind a rounded number.
