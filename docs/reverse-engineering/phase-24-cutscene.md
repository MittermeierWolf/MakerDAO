# Phase 24 — Cutscenes (`.cut`, GFF4 `CUT V1.0`)

Status: reader (Python + native, identical digest) for the *stage*, actors, tracks and
curves (`CURV`: `VERT` points + `TRAN` tangents). Curve evaluation, the action field
names and the `.stg` stage/playback sampler are documented in phase 44;
`phase-24` keeps the original container notes. The `.cub` blend tree has its own doc (phase 25).

## Container and top

`.cut` is a **GFF V4.0** (`file_type` `CUT `, `type_version` `V1.0`). The top struct is
the same *stage* structure that `.dlg` embeds per dialog line: a reference to a `.cub`,
duration, camera curves and the actor list. 3,698 files in the installation.

| label | type | meaning |
|-------|------|-------------|
| `0x1389` | `str` | end script name (e.g. `gen00cs_cutscene_end`) |
| `0x138f` | `str` | `.cub` reference (blend tree) — always present |
| `0x1388` | `float` | duration, in seconds |
| `0x1398` | `int` | FPS (30/100) — confirmed in phase 44 |
| `0x1393` | `list` | camera-LOD curves (`CURV`) — decoded (not the shot camera) |
| `0x1450` | `list` | actors |

Each element of `0x1393` is a `CurveKey` (see below). In most `.cut` files this list comes
empty; the real curve data appears in the actors' tracks.

## Actor (`0x1450`)

| label | type | meaning |
|-------|------|-------------|
| `0x2` | `str` | actor tag (e.g. `MASTER`, `fxa_...`) |
| `0x1451` | `int` | index |
| `0x1452` | `str` | template resname (`tools_null`, `plc_small_dagger_0`, ...) |
| `0x1456` | `struct` | tracks (fields `0x0`…`0x3`) |

## Track (`0x1456.0xN`)

| label | type | meaning |
|-------|------|-------------|
| `0x14b4` | `int` | track type id (4, 11, 13, 17, 18, 19, 20, 23, 24, 25, ...) |
| `0x14b5` | `float` | start (s) |
| `0x14b6` | `float` | end (s) |
| `0x14b7` | `list` | `CurveKey`s (splines) |
| `0x1591` | `str` | optional track name (e.g. `da_colorfade`) |
| `0x1592` | `list` | named parameters (`0x1593` name, `0x1594` float, ...) |

## Curves (`CURV`)

Each curve (element of `0x14b7` or `0x1393`) has:

| label | type | meaning |
|-------|------|-------------|
| `0x14e6` | `float` | curve scalar |
| `0x14e7` | `list` | `VERT` control points (`5370`, `5371` f32) |
| `0x14e8` | `list` | `TRAN` tangents (`5380` `uint8` type, `5381` input `VERT`, `5382` output `VERT`) |

Interpretation inferred (not proven): each `VERT` is a `(time, value)` point of a 2D spline
and `TRAN` the per-point tangent handles. The floats are exposed raw
(`CurvePoint{a,b}`, `CurveTangent{kind, in_a…out_b}`); interpolation is left for later.

## Reader

`src/dao_port/cutscene.py` (`CutScene`/`CutActor`/`CutTrack`/`CurveKey`/`CurvePoint`/
`CurveTangent`) and `native/include/dao/world/cutscene.hpp` + `native/src/world/cutscene.cpp`,
with the same `canonical_bytes` (little-endian binary) and FNV-1a64 digest. It exposes
tag, `cub`, duration, flag, camera curves and, per actor, tag/template/index and the
tracks with their complete curves.

## Validation

- 120 files: **9,437/9,437** tracks with `start <= end`; `0x138f` always `.cub`;
  templates `tools_null` (1,348) and real resnames; typical `0x1388` durations 2–3.7 s;
  track types in a stable set.
- `scan_cutscene.py` scan (200 files): 2,435 actors, 15,444 tracks, 0 errors, 0 invariant
  violations.
- `compare_cutscene.py` (Python ↔ `dao-cut`): identical digests, 0 divergences, now
  including points and tangents of each curve.
- Tests: `tests/test_cutscene.py` (includes `VERT`/`TRAN` decoding).

## Open

- See phase 44 for the resolved curve semantics, action ids, area/stage fields
  and playback sampler. Still open there: action layering/GAD/FX not applied in a
  renderer, `JumpToPlace` look-at/snap details, script events.
