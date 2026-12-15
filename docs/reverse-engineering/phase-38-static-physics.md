# Phase 38 — ARL static physics is PhysX *NxuStream*

The `.arl` stores, inside the navigation grid (`3020 -> 3110 -> 3744`), a block
of **static physics** (`3745`). Measured in `lak401d`: 1.062.929 bytes with values
0..255 (it is a blob, not a list of triangles).

## Observed header

```
00000000  11 38 10 00  89 49 0f 00  4e 58 55 53 54 52 45 41 4d 00 00 10 01 00 00 67 00 00 00 ef cd ab 00 00
```

| offset | read | value | interpretation |
| --- | --- | --- | --- |
| 0 | `u32` | 1.062.929 | total blob size (== list size) |
| 4 | `u32` | 1.001.865 | remaining size / payload (`total - 61064`? not settled yet) |
| 8 | ASCII | `NXUSTREAM\0` | **PhysX NxuStream magic** |
| 18 | `u32` | `0x00011001`? (bytes `00 10 01 00`) | stream version / flags |
| 22 | `u32` | 103 | object/section count |
| 26 | — | `ef cd ab 00` | marker (`0xABCDEF`) before the data |

The `NXUSTREAM` magic is the serialization format of **Ageia/PhysX 2.x**
(`NxuStream` / `NxStream`). That is: DAO's static collision is a serialized PhysX
scene, not one of our `.phy`/`.opf` files nor a list of triangles.

## Consequences

- There is no shortcut: to have collision (and possibly the solid floor missing in
  `lak401d`) it is necessary to read the NxuStream: header, section table, and the
  *shape* descriptors (heightfield? triangle mesh? boxes?).
- The `3094` (abstract sector size 12), `3095` (2.125 sectors) and `3096`
  (6.524 ints) fields in the same grid indicate the sector structure used by physics and
  by navigation — natural candidates to be read before the blob.
- None of this has been interpreted yet: here only **what** the blob is is recorded,
  with evidence (magic, sizes, byte sample). Without that, any
  statement about "floor" would be a guess.

## Object table (decoded)

The blob is a sequence of records with a marker. The pattern that matches in **2.367
records** is:

```
ef cd ab 00           record marker
u32  type             (9 = TriangleMesh, 38 = ?, 41 = Actor, 95 = Scene, 99 = Physics)
u32  payload size in bytes
67 45 23 01           header marker (0x01234567)
u32  name length
name (ASCII, terminated with \0)
payload (size from the field above)
```

Count measured in `lak401d`:

| type | records | names |
| --- | --- | --- |
| 41 | 1.873 | `Actor_#` |
| 9 | 246 | `TriangleMesh_#` |
| 38 | 246 | `Box#`/`Capsule#` — per-object colliders |
| 99 | 1 | `Physics` (1.001.814 bytes) |
| 95 | 1 | `Scene_0` (787.422 bytes) |

Collision names also appear per level object: `ColNWBox_TVI_smwall_01_0_#`
(181), `ColWBox_tvi_smdoorw_02_0_#` (180), `tvi_pil_09_0.GOB` (239),
`ColNWCapsule_Tvi_pil_09_0_#` (239). That is, physics is indexed by the room
mesh name itself — which explains why the scenery and the collision match.

`TriangleMesh` payload header: first `u32`s identical between meshes
(`0, 0, 0xFF00, 0, 0, 0, 0, …`), with the size varying (667 to 4.677 bytes), which
indicates flags + counts before the vertices/indices. Extracting the geometry is the
next step; it has **not** been done yet.

## Python oracle

`src/dao_port/physics_stream.py`:

- `stream_header(blob)` → `total_size`, `payload_size`, `version` (`0x00011000`),
  `count` (**26.368** — meaning still unknown; it is not the record count,
  which is 2.367);
- `parse_objects(blob)` → list of `PhysicsObject(offset, type_id, size, name)`;
- `summarise(...)`.

Validation against the real blob from `lak401d`: **2.367 records**, `{'physics': 1,
'triangle-mesh': 246, 'scene': 1, 'actor': 1873, 'box/capsule': 246}`.

Pitfall found: the `ef cd ab 00` marker also appears by chance inside
the binary payloads; without validating the name (identifier ASCII) 23
false records appear with a "name" like `Ó¿,?ò}!?`. The parser now requires
`^[A-Za-z0-9_.:\- ]{1,64}$` on the name.

Tests: `tests/test_physics_stream.py` (8), including binary noise that imitates the
marker and a too-long name.

## Where the vertices are (partial)

The 246 `TriangleMesh_#` records **do not** contain raw floats: the 633-byte
payload (667 record minus header/name) is a descriptor — the first three
(`TriangleMesh_0/1/2`) start with the same bytes, and the longest sequence of
"coordinate" floats found in them is 3 values with absurd magnitudes
(`0.0233`, `4e-20`, `-9e-10`).

The **`Physics`** object (payload of 1.001.787 bytes) is another case: there are float
triples at a 12-byte stride, for example at offset 5.328:

```
(-4.04, 4.04, 0.15)  (-4.04, -4.04, 0.15)  (-3.02, -2.18, 0.15)
```

Values within the level range (meters), in the same plane (constant z) — it looks like a collision
mesh. Partial conclusion: **the geometry is in the `Physics` object, and the
`TriangleMesh_#` are descriptors**, possibly with quantized vertices
(PhysX *cooked mesh* uses quantized vertices + BVH pages), which also
explains why the float scan in the descriptors fails.

Not yet decoded: start/count of the vertex array, index
format, and the descriptor → offset mapping in `Physics`. That is the next step, and
I will not claim "collision solved" before that.

## Next steps

1. Read the complete NxuStream header (version, section count) and the section
   table.
2. Identify the terrain *shape* (probably heightfield or triangle mesh)
   and extract vertices/indices.
3. Compare with the room geometry (`RML`) to decide whether the "missing floor" in
   `lak401d` comes from here (collision) or from a model that was not loaded.
4. Only then think about using physics for actor movement.

## `.phy` primitive conventions (measured)

Facts established while putting the `.phy` shapes into Jolt (phases 42.7,
42.9), all in the model's local frame (skeletons and meshes are Z-up in model
space):

- **Shape pose** (`6060` quaternion, `6061` position) is relative to the
  enclosing skeleton `node` bind pose; the `.phy` tree mirrors the `.mmh`
  hierarchy. In the physics build, the model-space pose is
  `bone_bind_pose * shape_pose`.
- **Capsule**: long axis is the shape's local **+Z**; the position is one cap
  centre; `6073` (`height`) is the distance between the two cap centres. This
  was measured as the closest fit to the part meshes (0.010–0.015 m average
  signed distance over boots/armor/head/gloves) against Y/X axis and centred
  origin variants (0.03–0.10 m).
- **Box**: `6071` (`dimensions`) stores **half extents** and the position is
  the box centre. Measured on `plc_cabinetorn01_0`: Box10 dims
  `0.6108 × 0.2850 × 1.3810` at `(-0.0021, -0.0039, 1.3810)` against model
  mesh bounds half extents `0.606 × 0.2845 × 1.3805` and centre
  `(-0.002, -0.0045, 1.3945)`; on `plc_lrgwddrr_01_0`: Box21 dims
  `1.358 × 0.1255 × 1.970` at `(1.3855, 0, 1.9939)` against mesh half extents
  `1.389 × 0.270 × 1.947` and centre `(1.390, 0.0005, 1.981)`. With half
  extents the boxes sit on the floor and match the mesh; full extents float
  half a height above it. `world_builder.cpp` treats `.phy` box dims as half
  extents; `.opf` box semantics are still unmeasured.
- **`.opf` shapes carry PhysX `skinWidth`**: every `NxShapeDesc` in the shipped
  `.opf` scenes has `<skinWidth>0.050000001</skinWidth>` (float32 `0.05`;
  measured in 28 `.opf` files, 18,888 shapes, one value). Jolt's default
  convex radius is also 0.05 m (`cDefaultConvexRadius`), so the reader exposes
  `skin_width` and the box shape is built with that convex radius. `.phy`
  shapes have no skinWidth field.
