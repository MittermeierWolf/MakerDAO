# Native core — Phase 18: `.msh` meshes

## Scope

This phase adds the first geometry reader: `MESH V0.1` (`.msh`). The
reader exposes vertices, indices, the Direct3D 9 vertex declaration, *strides*,
counts, and *bounds* for each chunk. No texture, material, or shader is
loaded yet; the next phase (first rendered scene) will consume this
data.

The reader never writes to the payload and never decides the format by extension: it
validates `file_type == MESH` and `type_version == V0.1`.

## Fix in the GFF4 reader: lists by reference

Investigating the `.msh` files revealed an error in the shared GFF4 reader. Struct
lists with the `0x2000` flag (`FLAG_REFERENCE`) use **a single
indirection**: the field points directly to the block preceded by a count, and
each element of the block is a relative pointer to the struct.

The reader treated this case as if there were two indirections (field → pointer →
pointer), which made the `.msh` chunks decode as an empty list and
produced out-of-bounds reads in some variants (for example
`blk_01_0.msh`). The fix applies to:

- `src/dao_port/gff4.py`: `_Reader._struct_field` and `locate_list`;
- `native/src/gff4/gff4.cpp`: `struct_field`, the scalar-list path, and
  `locate_list`.

Final rule, identical in both readers:

- **inline** list (`0x8000 | 0x4000`): the field holds a relative pointer to
  the block; the elements live in the block itself;
- list by **reference** (`0x8000 | 0x4000 | 0x2000`): the field points to the
  block; each element of the block is a relative pointer to its struct.

Generic reference lists (`0xA000`) already used the single indirection and
did not change. `.phy` (field `6077`) and `.mmh` (field `6999`) remain correct.

## Observed layout of `MESH V0.1`

Top of the tree:

| Label | Field |
|---|---|
| `2` | mesh name |
| `8021` | chunk list (`chnk`), structs by reference |
| `8022` | vertex buffer (`uint8` list) |
| `8023` | index buffer (`uint8` list) |
| `8032` | `uint32` (0 in all samples) |
| `8033` | `uint8` (0 in all samples) |

Chunk (`chnk`):

| Label | Field |
|---|---|
| `2` | chunk name |
| `8000` | vertex *stride* in bytes |
| `8001` | vertex count |
| `8002` | index count |
| `8003`–`8005` | zero in all samples |
| `8006` | vertex offset in **bytes** (16-aligned) |
| `8007` | zero in all samples |
| `8008` | alternative vertex count (`== 8001` in all samples) |
| `8009` | index start in **elements** |
| `8011` | stream list (empty in the PC `.msh` files) |
| `8020` | `bnds`: minimum (`8017`), maximum (`8018`), sphere (`8019`) |
| `8025` | `decl`: inline list of vertex declarations |
| `8034` | index width (`1` = 16 bits) |

Declaration (`decl`):

| Label | Field |
|---|---|
| `8026` | stream |
| `8027` | offset within the vertex |
| `8028` | Direct3D type (`D3DDECLTYPE`) |
| `8029` | usage (`D3DDECLUSAGE`) |
| `8030` | method |
| `8031` | usage index |

The declaration terminator has `8028 == 0xFFFFFFFF` and is discarded.

## Multi-chunk

The `8022`/`8023` buffers are unique per mesh; each chunk slices the buffer:

- `vertex_offset` (`8006`) is an offset in **bytes**, 16-aligned;
- `index_start` (`8009`) is an offset in index **elements**;
- the indices are local to the chunk (they always start at 0).

Out of 1,500 meshes sampled, 132 have more than one chunk (up to 414). All slices
were decoded and validated. Single-chunk meshes have
`8006 == 8009 == 0`.

The buffers are padded up to the next multiple of 16 bytes, including a full 16
bytes when already aligned; that is why the buffer size is not equal to
`stride × vertices`. Use the counts, not the list length.

## Observed declaration types

All PC `.msh` files sampled use only three types:

| `8028` | Name | Components | Bytes |
|---|---|---|---|
| `2` | `float3` | 3 | 12 |
| `15` | `float16_2` | 2 | 4 |
| `16` | `float16_4` | 4 | 8 |

`(usage, type)` pairs observed in 400 meshes:

```text
(0, 2)   position float3
(0,16)   position float16_4
(3,16)   normal
(5,15)   texcoord float16_2
(6,16)   tangent
(7,16)   binormal
(10,16)  color
```

Observed strides: 40, 24, 28, and 8 bytes.

The decoder also understands the other Direct3D 9 types (`float1/2/4`,
`d3dcolor`, `ubyte4`, `short2/4`, normalized variants, `udec3`, `dec3n`),
but they do not appear in the PC content analyzed.

## `CURV` lives in `.cut`, not in `.msh`

The `CURV` animation curve is **not** part of a mesh or a model. Scanning
`.rml`, `.phy`, `.msh`, and `.mmh` found neither the labels `5370`, `5371`,
`5380` nor `5354`. They appear in `.cut` (`CUT V1.0`):

| Struct | Labels |
|---|---|
| `CURV` | `5350` constant `float32`, `5351` list of `VERT`, `5352` list of `TRAN` |
| `VERT` | `5370` time, `5371` value |
| `TRAN` | `5380` type `uint8`, `5381`/`5382` `VERT` control points |

`n_tran = n_vert − 1`. Observed tangent types: `0`, `1`, and `2`. The `5354`
field (console) does not appear on PC. Reading `.cut` is left to the
animation/cutscene phase; this phase only records the fact.

## Validation

- `tests/test_mesh.py` covers reading a synthetic chunk, rejection of a
  different `file_type`, and a truncated buffer.
- `native/tests/mesh_tests.cpp` covers the same three cases in the native core.
- `tests/test_gff4.py` and `native/tests/gff4_values_tests.cpp` gained a
  struct-list-by-reference case, which failed before the fix.
- `tests/test_phy_scene.py` was aligned with the real layout: `6077` is a `uint8`
  list **without** reference (`0x8000`), and the count block follows the same
  inline-list rule.
- Real scan: 800 readable meshes, 0 errors, 0 out-of-range indices, 0
  divergent *bounds*, 0 non-finite positions; 1,500 meshes with 132
  valid multi-chunk ones.
- Digest parity: `native/tools/compare_meshes.py` compares the canonical FNV-1a 64
  between Python and C++ per `(container, entry)`. Sample of 300: 300
  checks, 0 failures.

FNV-1a 64 digest (identical in both readers): mesh name, `flags`,
`flag_byte`, number of chunks; per chunk, name, `(stride, vc, ic, voff,
istart, index_width)`, declaration count and entries, bounds marker +
10 `float32`, length + bytes of the vertex slice, length + bytes of the
index slice.

## Tools

```bash
# a single mesh
native/build/dao-mesh "<file>.msh" --pretty

# resolve through the game index
native/build/dao-mesh "<root>" --resource amn100d_10_0.msh

# scan all readable meshes
native/build/dao-mesh "<root>" --scan -v
```

## Limits

- No texture, material, shader, or skinning is applied; only geometry and the
  vertex declaration.
- The semantics of `8032`/`8033` are unknown (0 in all samples).
- `8011` (streams) is empty in the PC meshes analyzed; whether a variant with
  multiple streams exists was not investigated.
- The *bounds* are read as metadata; they are neither recomputed nor used for
  culling.
- The chunk draw order was not confirmed in the binary.

## Next

1. First rendered scene: pick a model, build vertices/indices,
   load the material and `.dds` texture, and draw with a backend (SDL/Vulkan).
2. Read `.mmh` (model hierarchy) and `.mao`/`.ani` for *skinning* and
   animation, preserving the bone palette order.
3. Read `.cut`/`CURV` for cutscenes, keeping the headless runtime as
   reference.
