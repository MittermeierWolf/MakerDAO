# Phase 25 — Cutscene blend trees (`.cub`, GFF4 `ANBT V1.0`)

Status: complete reader (Python + native, identical digest). Decoding the camera curves
(`CURV`) of the `.cut` remains open.

## Container

`.cub` is a **GFF V4.0** with `file_type` `ANBT` and `type_version` `V1.0`. It is the
blend tree that the `.cut` references (`0x138f`) to chain several `.ani` clips in a
cutscene.

| label | type | meaning |
|-------|------|-------------|
| `0xfb6` | `str` | tree name (= file stem) |
| `0xfb5` | `list` | tree nodes (flat list) |

## Node (`0xfb5` element)

| label | type | meaning |
|-------|------|-------------|
| `0xfb8` | `str` | node name (e.g. `transition_9_8`) |
| `0xfb9` | `str` | clip file (`*.ani`); empty in the root node |
| `0xfba` | `float` | weight (0.0 or 1.0 observed) |
| `0xfbb` | `int` | link (node index, `-1` = none) |
| `0xfbc` | `int` | link |
| `0xfbd` | `int` | link |
| `0xfbe` | `int` | link |

The four integers are indices within the node list itself; in the observed files `0xfbe`
usually points to the next node and `-1` marks absence.

## Reader

`src/dao_port/cub.py` (`CubTree`/`CubNode`) and `native/include/dao/world/cub.hpp` +
`native/src/world/cub.cpp`, with identical little-endian `canonical_bytes` and FNV-1a64
digest. Tools: `dao-cub` (`--cub <name>`/`--scan`) and `compare_cub.py`.

## Validation

- 150 files: **103,338 nodes**; `0xfb6` matches the file stem (0 divergences); `0xfb9`
  always empty (root node, 150 = 1 per file) or `*.ani` (10,188, no other extension); all
  links in `[-1, num_nodes)` (0 out).
- `compare_cub.py` (Python ↔ `dao-cub`): identical digests, 0 divergences.
- Tests: `tests/test_cub.py`.

## Open

- Exact semantics of the four links (children × siblings × time) and of the playback
  order.
- Decode `CURV` of the `.cut` (splines: `VERT` `5370`/`5371` are control points; `TRAN`
  `5380`/`5381`/`5382` are tangents) to position the camera.
- Assemble the scene: `.cut` → `.cub` → `.ani` + actors → playback.
