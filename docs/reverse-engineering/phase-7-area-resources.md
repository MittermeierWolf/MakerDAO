# Phase 7 — Area and environment resources

## Objective

After mapping the `CIF` area tree, this phase links each area to the files the
engine actually loads: the module's layout RIM, the environment's main RIM, the
per-room variants, the `gpu.rim` files, the `.arl` and the `.opf`. Everything
was read in a limited, read-only way.

## Aggregate summary of the 238 areas

The `dao-area-resources` command walks all the areas of the `CIF`, resolves the
paths with case-insensitive comparison and reads only the entry tables of the
containers:

```text
areas                                238
unique environments                  152
unique layouts                       191
unique resources (environment+layout) 23.758
environment entries               16.513
layout entries                    17.758
missing environments                   0
missing layouts                        1  (al_char_stage, debug)
environment directories              152
room RIMs                          1.991
gpu.rim variants                   2.338
gpu.rim without room RIM             212
```

Most common suffixes:

```text
environment  rml 6.001  mmh 2.592  phy 2.587  mao 2.061  msh 2.061
             spt   552  gda   341  gff   144  wnd   91  mtx 62
layout       ncs 4.825  utc 4.196  utp 2.787  dlg 2.185  stg 1.256
             utt 1.248  cut   549  are   334  uti  312  utm 62
```

The local execution time was under one second, because only headers and
72-byte entry tables are read.

### Area, environment and layout

An area of the `CIF` points to an environment and to a layout RIM. The
relationship is not one-to-one: `lak100d` is used by four areas.

```text
arl100ar_redcliffe_village    lak100d  al_arl01al_redcliffe_villag
zz_redcliffe_day_cutscene     lak100d  al_arl01al_redcliffe_villag
cli100ar_redcliffe_village    lak100d  al_cli100ar_redcliffe_villa
epi200ar_players_funeral      lak100d  al_epi200ar_players_funeral
```

The layout RIM has no `.rml`: it holds game content (`.are`, `.utc`, `.utp`,
`.ncs`, `.dlg`, `.stg`, `.utt`). The 95 rooms of `lak100d` and all model
instances come from the environment RIM. That is why the runtime resolves
`area -> environment` for geometry, rooms and collision; the actors specific to
each area will come from the layout `.are`, which is not read yet.

## `ARL` — environment metadata

Each environment has an `<environment>.arl` in `packages/core/env/`, for example
`lak100d.arl` (7.039.372 bytes). The header is:

```text
GFF V4.0
PC
ARL V4.0
13 templates
```

The 13 templates are `AREA`, `SPT `, `WIND`, `ATMO`, `CLDS`, `ROOM`, `FBEP`,
`FBE `, `SECT`, `SPHY`, `NAVI`, `ARPA` and `LSUB`. Relevant fields of the
`AREA` template:

| Label | Name | Use |
| --- | --- | --- |
| 3011 | `EnvAreaID` | area identifier |
| 3012 | `EnvAreaName` | readable name (`RedCliffe`) |
| 3016 | `EnvAreaRoomList` | list of `ROOM` |
| 3020 | `EnvAreaPathfindExport` | `ARPA`, which contains the `NAVI` grid |
| 3024 | `EnvAreaCenter` | area center |
| 3025 | `EnvAreaSkydomeModel` | sky model |
| 3027 | `EnvAreaGlobalwindResRef` | global wind resource |
| 3122–3126 | `EnvAreaChunk*` | chunk grid (rows, columns, size) |
| 3127 | `EnvAreaLayoutName` | layout name (`Lak100d`) |
| 3128 | `EnvAreaStartPointName` | start point |
| 3129 / 3134 | `EnvAreaCutoff*` | cutoff height and activation |
| 3138–3139 | `EnvMinimap*` | minimap bounds |
| 3148–3152 | `EnvAreaSunlight*` | sunlight |
| 3802 | `LvlLightSubsetTotalEntries` | light entries |

Each `ROOM` contains:

| Label | Name | Use |
| --- | --- | --- |
| 3031 | `EnvRoomID` | room identifier |
| 3033 | `EnvRoomFile` | room resref (`lak100d_2_3`) |
| 3140 | `EnvRoomLowerLeftPoint` | lower-left corner |
| 3141 | `EnvRoomUpperRightPoint` | upper-right corner |

The `AREA` points to `ARPA`, and `ARPA` points to `NAVI`. The `NAVI` grid holds
lists that grow with the area:

| Label | Name | Observed size |
| --- | --- | --- |
| 3086 | `AreaGridNbColumns` | 1.012 columns in `lak100d` |
| 3087 | `AreaGridNbRows` | 1.062 rows in `lak100d` |
| 3088 | `AreaGridCellSize` | 0,5 |
| 3092 | `AreaGridData` | one entry per cell |
| 3093 | `AreaGridHeight` | one height per cell |
| 3095 | `AreaGridAbstractSectors` | abstract sectors |
| 3114 | `AreaGridRoomID` | room per cell |
| 3117 / 3118 | `AreaGridLink*` | connections between rooms |
| 3744 / 3745 | `EnvStatPhys*` | static physics per cell |

In `lak100d`, the 1.012 × 1.062 grid has 1.074.744 cells and one of the lists
reaches 1.633.930 elements. The `read_gff4_selected` reader accepts a set of
labels to skip at any depth, so the metadata is read without decoding those
lists.

### Reading the `NAVI` grid

`src/dao_port/navigation.py` locates the raw blocks of the lists with
`gff4.locate_list` and reads them in bulk with `array.array`, without creating
a Python object per cell. For `lak100d`, the `AreaGridData`, `AreaGridHeight`
and `AreaGridRoomID` lists have exactly 1.074.744 elements, one per cell.

All 158 `.arl` files were read:

```text
with NAVI grid              157
without pathfind export       1  (den510c)
total cells          28.423.059
largest grid     1.654.782 cells (ost000c)
lists with count != cells  0
```

The observed lists have these ranges:

```text
AreaGridData      uint8    1..10
AreaGridHeight    sint16   -1.188..2.881
AreaGridRoomID    sint8    -1..70
AreaGridLink      uint8    0..1
AreaGridLinkID    uint16   empty in all ARLs
```

The `AreaGridLinkID` field did not appear populated in any environment. The
exact meaning of `AreaGridData` and `AreaGridLink` still needs confirmation in
the binary.

### Height scale and grid flags

`AreaGridHeight / 16` corresponds to Z in world units. The comparison with the
`.opf` bounds confirms the scale: in the 116 environments with triangle
geometry, the `.opf` Z bounds stay within a few meters of
`min(AreaGridHeight)/16` and `max(AreaGridHeight)/16`. In 48 environments the
difference is less than 1 m at both extremes; the mean difference is +0,5 m at
the minimum and −2,0 m at the maximum. The largest differences appear in
environments where part of the collision is in the models' `.phy` files, not in
the static `.opf`.

`AreaGridData` takes only the values 1, 9 and 10 across the whole installation:

```text
value   cells (global)   observation in lak100d
1            3.749.582   flat patches (median gradient 0,06 m/cell)
9            2.676.532   narrow, sloped strips (p50 0,25, p90 1,38)
10          21.996.945   dominant flat floor (median gradient 0,00)
```

The values 9 and 1 appear in wall, slope and stair strips, but the exact
semantics (floor/wall flags or surface type) has not yet been confirmed in the
binary.

### Actual coverage

All 158 `.arl` files of the installation were read:

```text
ARLs                         158
rooms                      3.431
with NAVI grid               157
largest grid      1.654.782 cells (ost000c, 1.158 × 1.429)
```

## `RML` — room layout

The environment's main RIM contains `.rml` files, one per room and per chunk.
An `.rml` is GFF V4.0 type `RML V4.0` with 6 templates:

```text
ROOM  UPAR  LMAT  MDL   SCAT  SPT
```

The `MDL ` template describes each model instance:

| Label | Name | Use |
| --- | --- | --- |
| 4 / 5 | `Position` / `Orientation` | transform |
| 3059 | `EnvModelScale` | scale |
| 3061 | `EnvModelID` | identifier |
| 3062 | `EnvModelName` | instance name |
| 3063 | `EnvModelFile` | model resref |
| 3321 / 3322 | `EnvModelBounds*` | bounds |
| 3326 | `EnvModelLightmapAtlasList` | lightmap atlas |
| 3506 | `EnvModelUserParamList` | parameters |

Example of `lak100d_2_3_0.rml`:

```text
FHEc_BGCliffA_0
FHEc_BGCliffC_0
prp_stage
prp_watchtower_01_0
```

None of these models is exclusive to the room, so there is no
`lak100d_2_3_0.rim`. By contrast, `lak100d_0_1_0.rml` references `lak100d_13_0`,
which is exactly the model provided by `lak100d_0_1_0.rim`. The absence of a
room RIM does not mean content is missing: the `.rml` may point to models
shared in the main RIM or in other packages.

Of the 3.431 rooms, 608 have no room RIM in the environment directory. The
analysis of the corresponding `.rml` files separates three cases:

```text
608 rooms without their own RIM
  222  RML exists, but instantiates no models
  299  all models resolve in the global index
   87  reference only `_ll` (low LOD) models with no resource of their own
```

The remaining 87 cases are concentrated in `hrt201d` (38), `hrt201n` (18) and
other DLC environments. No base model (`<room>.msh`) is missing in those cases;
the `.rml` points to an `_ll` variant that the engine can treat as optional.
There is no evidence of missing base content.

### Model coverage

The `.rml` files of the 158 main RIMs were read:

```text
RMLs                         6.027
model references           129.499
unique models                8.906
empty references             9.600
models without resource       113 unique / 201 references
affected environments           29
```

The 113 references without a resource are mostly `_ll` suffixes and props from
DLC environments (`prp_cai*`, `fci_castcorr_door01`). They must be confirmed as
optional or as content that is not installed before the renderer decides how to
treat them.

## Room RIMs

Each `<environment>_<x>_<y>_<z>.rim` normally contains four resources:

```text
<model>.mao   material
<model>.mmh   mesh hierarchy
<model>.msh   mesh
<model>.phy   physics
```

Example: `lak100d_0_1_0.rim` contains `lak100d_13_0.{mao,mmh,msh,phy}`. The
room is loaded on demand; the corresponding `gpu.rim` provides only textures.

## `gpu.rim`

The `*.gpu.rim` files are ordinary ERF V2.0 containers whose entries are DDS
textures:

```text
lak100d_0_1_0.gpu.rim   4 DDS   ~1,1 MB
  lak100d_0_1_000.dds   1.048.704 bytes
  lak100d_13_0_a.dds       32.896 bytes
  lak100d_13_0_a2.dds      32.896 bytes
  lak100d_13_0_v.dds       32.896 bytes

lak100d.gpu.rim        80 DDS  ~30,9 MB
  lak100d_0_1_100.dds     262.272 bytes
  lak100d_10_lowlod.dds   174.904 bytes
  ...
```

There is no geometry in the `gpu.rim` files: they are lightmaps, `_a`/`_a2`/`_v`
variations and LODs. That is why there are more `gpu.rim` files than room RIMs:
a room can have a texture even when all of its models are shared.

## `ARE` — area objects

The module's layout RIM stores one `.are` per area. It is **GFF V3.2**, not
V4.0: the header starts with `ARE ` + `V3.2` and the label table stores names
(`Tag`, `CreatureList`, `PlaceableList`, ...), unlike the numeric labels of
`ARL`/`RML`/`PHY`.

GFF3 strings use a length prefix and have no NUL:

```text
CEXOSTRING    (type 10)  u32 bytes + text
RESREF        (type 11)  u8  bytes + text
CEXOLOCSTRING (type 12)  total_size u32, string_ref u32, count u32,
                         then (language u32, length u32, bytes)
```

Many locstrings have only a `string_ref` (index into the talk table) and no
inline text. The reader preserves the index, but does not resolve it yet.

The `.are` of `arl100ar_redcliffe_village` contains 54 creatures, 156
placeables, 34 triggers, 42 waypoints, 30 sounds and 30 stages, plus
`Layout=lak100d`, `MusicPreset=music\ARL_Eamon_village_day`, `NoTeleport=1` and
46 area variables. Every object carries position, orientation as a quaternion,
`TemplateResRef`, `Tag` and specific fields (`RoomID1` in placeables, `Sound` in
sounds, `Group` in waypoints).

Reading of all `.are` files under `modules/` (605 files in 194 containers):

```text
areas                     605
distinct layouts          151
creatures              17.869
placeables             16.004
triggers                9.910
waypoints              12.988
sounds                 11.912
stages                  3.023
total objects          71.706
errors                      0
time                    12,5 s
```

The `.are` lives in the layout RIM (`modules/<module>/data/al_*.rim`), not in
the environment RIM. Since several areas share the same environment (`lak100d`
serves four), it is the `.are` objects that distinguish one area from another.

### Runtime loading sample

Twelve areas spread across `singleplayer.cif`, with no collision, all with
`NAVI` and objects:

```text
area                                environment  rooms  instances  objects
arl100ar_redcliffe_village          lak100d      95        1.684      346
bdc130ar_tapsters_tavern            orz101d       1          156       52
bhm100ar_tower_level_1              lak303d       9        1.201      145
cir300ar_fade                       oth001d     295          559      118
cli220ar_fort_roof_1                den502d       7          834      174
den310ar_cityelf_pc_house           den201d       1          125       11
den950ar_alley_justice_1            den900d      17          777       38
lot100ar_lothering                  hrt000d     293        1.975      444
orz310ar_shaperate                  orz304d       1          565       40
pre410ar_tower_level_1              ost001d       9          569       99
ran240ar_forest_ds_2                brc501d      61          102       55
ran920ar_sp_supermetal              lgt605d      19          437       21
```

Three areas with collision:

```text
bhm100ar_tower_level_1   lak303d    9 rooms    1.882 triangles    7,5 s
ran240ar_forest_ds_2     brc501d   61 rooms   55.932 triangles    0,5 s
lot100ar_lothering       hrt000d  293 rooms  119.028 triangles   11,1 s
```

`brc501d` and `hrt000d` have no `.opf`; the collision comes only from the
models' `.phy` files. The runtime logs the warning and continues, instead of
failing the area.

## `.opf` — static physics

The `.opf` starts with two `uint32` values (total size and XML size) followed by
a PhysX `NxuStream2` document and a "cooked" binary block at the end:

```text
<NXUSTREAM2>
  <NxuPhysicsCollection id="Static Physics" sdkVersion="272" nxuVersion="103">
    <NxPhysicsSDKDesc ...>
    <NxTriangleMeshDesc id="TriangleMesh_0" ...>
      <NxSimpleTriangleMesh>
        <points>...</points>
        <triangles>...</triangles>
      </NxSimpleTriangleMesh>
    </NxTriangleMeshDesc>
    <NxActorDesc id="Actor_0" name="prp_rowboat01_0.GOB" hasBody="false">
      <globalPose>...</globalPose>
      <NxTriangleMeshShapeDesc meshData="TriangleMesh_1">
        <NxShapeDesc>...</NxShapeDesc>
      </NxTriangleMeshShapeDesc>
      <NxCapsuleShapeDesc ...>
      <NxBoxShapeDesc ...>
    </NxActorDesc>
  </NxuPhysicsCollection>
</NXUSTREAM2>
```

The XML ends at `</NXUSTREAM2>`; the following bytes are PhysX cooked data and
are not part of the XML document. `src/dao_port/physics_scene.py` reads only the
XML and the mesh statistics, without converting the geometry.

In `lak100d.opf`:

```text
triangle meshes            32
vertices               41.455
triangles              67.333
actors                    748
shapes                  1.000   (32 triangle, 170 capsule, 798 box)
actors with body            0
```

Coverage of the 132 `.opf` files in the installation:

```text
files                     132
errors                      0
meshes                  9.176
vertices            1.464.248
triangles           2.506.410
actors                 65.896
shapes                 98.996
  box                  62.784
  capsule              24.751
  mesh                  9.176
  sphere                2.285
actors with body            0
```

All actors are static (`hasBody=false`). The largest file is `lak405d.opf`
(12.202.605 bytes) with 566 meshes, 1.760 actors and 2.627 shapes. Reading the
132 files takes about 7 s.

### Collision in world space

`src/dao_port/collision_scene.py` reads the XML, converts the mesh points to
`array('f')`, composes the `globalPose × localPose` poses and produces a
`TriangleSoup` with vertices, triangles and the group of each triangle in world
space. Boxes, capsules and spheres remain as primitives with a world pose.

Coverage of the 132 `.opf` files:

```text
instantiated meshes            9.176
instantiated triangles     2.506.410
missing mesh references               0
groups                    0: 978   5: 98.018
```

Each mesh is instantiated exactly once. In `lak100d`, the collision box is
x 23,22..528,14, y −0,95..528,66, z −12,47..103,38. The `NAVI` grid of the same
environment starts at (22,72, −1,45) with 1.012 × 1.062 cells of 0,5, that is,
x 22,72..528,72 and y −1,45..529,55. The collision bounds stay contained in the
grid extent with a margin of 1 unit in 116 of the 132 environments; the other
16 have only primitives and no triangle mesh.

## `.phy` — model collision

Every model referenced by an `.rml` has a `.phy` in the same room RIM (or in the
environment's main RIM, for shared models). The payload is GFF V4.0 type
`PHY V0.1`. The generic tree contains shapes (`shap`) of four types:

```text
6058  type            1 sphere, 2 box, 3 capsule, 5 mesh
6059  name
6060  quaternion      (x, y, z, w)
6061  position
6071  box dimensions
6072  capsule radius
6073  capsule height
6076  PhysX build scale (0,001), not applied to the vertices
6077  `NXS` blob (meshes only)
6240  scalar parameter per shape (see below)
6241  alternate name
```

The mesh blob starts at `NXS\x01` followed by `MESH`. The version is at +8, the
flags at +12 (8, 10 and 18 in the installation), the scale at +16, the vertex
count at +28, the triangle count at +32, the vertices at +36 (12 bytes each) and
the indices follow. The index width is `u8` with up to 0x100 vertices, `u16` up
to 0x10000 and `u32` above that. After the indices there are `OPC\x01` and
`HBM\x01` chunks that are not interpreted. `src/dao_port/phy_scene.py` reads the
payload in memory and keeps the model's local coordinates.

Coverage of the 10.838 `.phy` files:

```text
files                    10.838
with geometry             4.532
`NXS`/`MESH` blobs        6.774
blob bytes          169.788.434
shapes                    7.839
  mesh                    6.774
  capsule                   958
  box                       106
  sphere                      1
triangles             8.510.158
vertices              4.942.697
```

The `6240` field **is not a geometric scale**: it is 0,0 in all 6.774 mesh
shapes and lies between 0,0017 and 0,02 in boxes, capsules and spheres. It is
preserved as metadata (`SHAPE_PARAMETER`) and is never applied to the vertices.
The `6076` field is also not applied: it is the PhysX build scale.

### Placement in world space

`src/dao_port/model_collision.py` composes the room pose, the model pose and the
shape pose:

```text
world = T(room.position) . R(room.orientation)
      . T(model.position) . R(model.orientation) . S(model.scale)
      . T(shape.position) . R(shape.orientation)
```

Quaternions are `(x, y, z, w)`. The model scale is applied by hypothesis; all
584 model actors compared have scale 1,0, so the installation does not allow
validating a scale other than 1.

The composition was validated against the game's own static `.opf`:

```text
model actors compared                     584
translation/rotation error                0,0
meshes compared                           954
identical vertices                        954
maximum vertex error                3,05e-05
raw `.phy` points = `.opf`         byte for byte
```

That is, the `.phy` is self-contained: the `shape.position` already includes the
bake compensation, and composing `.phy` + `.rml` is equivalent to the
`globalPose ∘ localPose` of the `.opf`. In `lak100d_2_2_1.rml`, the model
`lak100d_18_1` is placed at (197,90, 197,89, 0,00) with 3.715 vertices and 6.518
triangles, within the extent of the `NAVI` grid.

### Full-area collision

`src/dao_port/area_collision.py` joins the two collision sources of an
environment: the static one from the `.opf` and the `.phy` files of all models
instantiated by the main RIM's `.rml` files. The result is a single
`TriangleSoup` in world space; the `.opf` triangles keep their original group
and the model triangles receive `MODEL_GROUP = -2`.

Shared models (props, stairs, vegetation) are not in the environment directory:
they are in `packages/core/data/modelhierarchies.erf`. That is why resolution
has two steps:

1. local index of the environment RIMs, which has priority and contains the
   room-specific versions;
2. global resource index (`resource_index`), used as a fallback for shared
   models.

On the installation, the local-first precedence does not change any result: the
6.195 `.phy` candidates from `packages/core/env` do not share a name with any
`modelhierarchies.erf`. The 1.688 `.phy` name collisions occur between
`modelhierarchies.erf` of different modules/DLCs (for example
`Addins/dao_prc_cp_2` and `packages/core`), not between an environment RIM and
the core modelhierarchies.

In `lak100d`:

```text
room layouts                           95
model entries                       1.684
  without file                        383
  placed instances                  1.301
  distinct models                     218
.opf triangles                     67.333
model triangles                   130.738
total triangles                   198.071
model primitives                    1.588
instances with empty .phy             147
models without .phy                     0
```

In `den510c` (area without `NAVI` and without `.opf`): 2.009 instances, 610
models, 159.310 triangles and 2.183 primitives, with no error. This confirms
that the absence of `.opf` or pathfind does not prevent model collision.

Validation over all 158 environments of `packages/core/env`:

```text
environments                           158
failures                                 0
model instances                    129.292
instances with empty .phy            32.919
triangles (sum of the areas)       8.701.512
primitives                           145.082
model names without .phy               124
total time (with index)              847,4 s
```

The 124 names without `.phy` are almost all `_ll` low LOD variants, plus
isolated cases such as `af_tev_wall_24`, `ost000a_water_10325` and
`fci_castcorr_door01`. No area failed.

The empty `.phy` is common and valid: 4.532 of the 10.838 files have geometry.
The aggregate reader does not emit a warning per empty file; it counts the
instances without collision and reports only the total. Model scales other than
1,0 (e.g. `fxe_fire_large_p` with 1,2 and 1,5) continue to be applied by
hypothesis and generate a warning.

### Area loader

`src/dao_port/area_scene.py` is the first runtime-oriented view: it joins the
`ARL` metadata, the `NAVI` grid, the room `.rml` files and the area collision
into a single `AreaScene` object. Collision and navigation can be omitted for a
quick inspection.

```text
lak100d: 95 rooms, 1.684 instances, 1.012 × 1.062 cells,
         198.071 collision triangles, 1.588 primitives, 0 models without .phy
den510c: 513 rooms, 2.116 instances, no NAVI (accepted), no .opf
```

The loader accepts an environment name, directory, `.arl` or `.opf`. With
`--root`, it resolves the name in `packages/core/env` and uses the global index
for the shared `.phy` files; without `--root`, only the environment RIMs are
consulted.

## Tools

```bash
PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --pretty

PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --area arl100ar_redcliffe_village --pretty

PYTHONPATH=src python3 -m dao_port.area_layout \
  "<root>/packages/core/env/lak100d.arl" --summary --pretty
```

`area_resources` summarizes all containers of an area; `area_layout` reads the
`ARL` metadata without decoding the navigation grid. Both are read-only and do
not extract payloads.

The `.rml` files are read directly from the main RIM, in memory:

```bash
PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" --list

PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_3_0.rml --summary --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --rooms --sample 16 --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --meshes --actors --limit 5 --pretty

PYTHONPATH=src python3 -m dao_port.collision_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" --list

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_18_1.phy --shapes --limits --pretty

PYTHONPATH=src python3 -m dao_port.model_collision \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_2_1.rml --model lak100d_18_1 --pretty

PYTHONPATH=src python3 -m dao_port.area_collision \
  "<root>/packages/core/env/lak100d" --root "<root>" --no-model-list --pretty

PYTHONPATH=src python3 -m dao_port.area_scene \
  lak100d --root "<root>" --no-collision --pretty

PYTHONPATH=src python3 -m dao_port.area_scene \
  lak100d --root "<root>" --rooms --pretty

PYTHONPATH=src python3 -m dao_port.area_objects \
  "<root>/modules/single player/data/al_arl01al_redcliffe_villag.rim" \
  --entry arl100ar_redcliffe_village.are --pretty

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --objects --no-collision -v
```

`phy_scene` reads a `.phy` and, with `-v`, logs each decoded blob and warns when
a mesh shape has no blob. `model_collision` looks for the `.phy` in the `.rml`
container and in sibling RIMs, composes the world pose and, with `-v`, logs the
resolved container, the room/model pose and the counts. `area_collision` joins
the `.opf` static data with all the models of the area; without `--root` it uses
only the environment RIMs and leaves the shared models unresolved.

`resource_container.read_entry` locates an entry by name and returns only the
stored bytes, without writing files or decrypting V2.2.

## Room lightmaps (`RML` `EnvModelLightmapAtlasList`)

Each `RML` model row carries field `3326` (`EnvModelLightmapAtlasList`), a list of
`LMAT` entries:

- `3235` — sub-mesh material suffix (`_5e`, `_5f`, `_6p`, ...), matching the
  `mshh` sub-mesh suffix in the `.mmh` hierarchy;
- `3323` — atlas resource name (e.g. `hrt201d_Room400.dds`);
- `3324` — rectangle `[u0, v0, du, dv]` inside that 1024x1024 DXT5 atlas.

Model vertex declarations carry a second `usage 5` texcoord (element index 1)
next to the diffuse UV. The atlas coordinate is
`(u0 + u2*du, v0 + v2*dv)`; sampling its RGB and multiplying the surface gives
the baked room lighting (warm firelight and cool ambient) seen in the original.
Atlas textures live in the environment `*.gpu.rim` containers but resolve by
name through the normal resource index; every atlas referenced by the sampled
environments (`hrt201d`, `lak303d`, `den200d`, `orz100d`, `brc300d`, `lak300d`)
was found. The atlas is baked irradiance only (the diffuse texture is still
required); its alpha channel is an island/padding mask, not opacity.

## FX emitter records (`fxe_*` `nemt`) and sky/sunbeams

`fxe_*` effect `.mmh` files are generic GFF4 hierarchies (`GOB` -> effect group
-> `nemt` emitters). The nested generic `6999` list gives each emitter's local
`trsl` (`6047`), `rota` (`6048`), spawn shape (`6285`/`6286` radius/`6287`
height/`6288` axis), and `amap` (`6039` count plus `amel` keys `6040` time,
`6041` Y scale, `6042` X scale, `6043` RGBA colour/alpha). Direct emitter fields:
`6011` particle count, `6013` lifetime, `6279` colour/alpha, `6280`/`6281` base
sprite width/height, `6180` sheet fps, `6181` rows, `6182` columns. Particle
sprites are **centred** on their emitter positions for effects whose emitters
sit above the root (bonfire, larger fires, sun-beam cards). Mounted lamp flames
(`fxe_fire_small_p`) are **bottom-anchored** on the emitter because their
`prp_ferlamp` fixture geometry starts at the placement origin; centring them
drops the flame below the lamp. V is unflipped (lower quad row = image bottom /
flame base); fog cards sit on the ground.

Materials use the original contact sheets: `fx_fireflamefb03_add` (8x4),
`fx_firetorchfb_add` (8x4), `fx_fireringfb_add` (4x4), `dotblur_add` (1x1,
white RGB + alpha mask to premultiply for additive), `fxe_day_sunshine` (2x2),
`fxe_day_beam` (1x1, 6x1 oriented streak cards), `fxe_day_dust_shine` (2x2).

`VolTexBlend` (`fx_smoke_vol_blend`, used by `fxe_swampcloud_p`) is the
volumetric fog card family: `fx_smoke_vol.dds` is one continuous white-RGB
cloud with its shape in alpha (not a 4-frame contact sheet; emitter 6181/6182
is volume slicing). Its `NewEmitter_2`/`_3` curves produce 5 m and 4 m
grey-green cards (alpha 0.34 / 0.15) and should be alpha blended source-over
with depth test on and depth write off. Spawning the cards over a low disc
(5 m radius, small height, flattened vertically) gives the subtle layered
ground mist of the original instead of a single puffed billboard.

Ambient NPC idles: `ambient_anim_patterns.gda` rows name patterns and list
`anim_base.gda` ids (e.g. `arms_crossed` 802 = Arms Crossed Loop; `hands_behind_back`
844/848; `ambient_relaxed` 624). Castle `.utc` VarTables leave
`AMBIENT_ANIM_PATTERN` at 0, so the engine picks a standing pattern per actor.
Verified standalone clips: `cs_crowd.idle01` = hands behind back,
`cs_crowd.crbck01` = arms crossed, `cs_crowd.cridl01` = relaxed arms at sides.

The ARL `EnvAreaSkydomeModel` (`3025`) is `sb_day` for `hrt201d`; `sb_day.msh`
has SkyDay (`Sky.mat`, procedural) and Clouds02 (`CloudMaterial`) sub-meshes.
Its dome is radius 30 around the origin, so it is camera-centred and drawn first
with depth test off; `EnvAreaSunlightDirection` (`3150`) and `SunlightColor`
(`3152`) plus the atmosphere colour drive the sky/sun glow. `fxe_sunbeam_s_p`
places `sun` (10), `beam` (15) and `beam_15` (8) particles plus dust emitters at
z ~7–11; with the emitter quaternion (`6048`) the tall 6x1 streak cards form the
broad diagonal shafts seen in the original hall.

## Limitations

- The meaning of `AreaGridData`, `AreaGridLink` and `AreaGridLinkID` has not yet
  been confirmed in the binary; the `AreaGridHeight` scale (`/16`) was
  confirmed only empirically against the `.opf`.
- `den510c` has no pathfind export; the loader must accept areas without
  navigation.
- The rule for choosing among `_m`/`_f`, `_a`/`_a2`/`_v` and texture LODs has
  not yet been confirmed in the binary.
- The 113 model references without a resource (mostly `_ll`) still need
  confirmation as optional or as content that is not installed.
- The `.opf` is converted into triangles and primitives in memory, but the
  "cooked" binary block is not interpreted. The models' `.phy` files are already
  read and integrated into the area collision in `area_collision`.
- The `.phy` fields `6240` and `6076` as build scale remain without confirmed
  semantics; both are ignored in the geometry.
- A model scale other than 1,0 could not be validated against the `.opf` (all
  584 model actors have scale 1,0); it is applied by hypothesis.
- The priority between `modelhierarchies.erf` files of modules/DLCs with the same
  `.phy` name still needs confirmation in the binary; in the core, environment
  and modelhierarchies do not collide.
- The search for `ARL`/`NAVI` literals in the binary does not find the type
  tags; the GFF4 loader compares numeric IDs. Confirming `AreaGridData` requires
  following labels 3086–3120 in the code, not a string search.
- Trigger geometry: each placed trigger row's `Geometry` list holds `Struct3`
  points (`XPoint`/`YPoint`/`ZPoint`) relative to the row's position; local XY is
  the trigger polygon and each vertex Z is its terrain height (containment ignores
  Z, treating the volume as a vertical prism). Rows with no tag or `.utt`
  template are editor polygons without a script and are skipped (42 of 60 in
  `urn200ar_ruined_temple`). Templates (`.utc`/`.utp`/`.utt`) and the locstring
  talk table are resolved by the runtime/CLI tools.
- The original installation remained read-only.

## Next target

1. Confirm in the binary the semantics of `AreaGridData` and of the navigation
   links.
2. Confirm in the binary the priority between modules/DLCs with the same `.phy`
   name and evolve `area_scene` into the runtime loader.
3. Confirm in the binary the handling of `_ll`, `_a`/`_a2`/`_v` and LODs.
4. Correlate `.rml`, `gpu.rim`, `.arl`, `.opf` and `.phy` with the binary's
   Resource Manager.
5. Resolve the area object templates (`.utc`, `.utp`, `.utt`, `.utm`) and the
   locstring talk table.
