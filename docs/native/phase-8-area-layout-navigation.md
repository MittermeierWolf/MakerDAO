# Native core — Phase 8: area layout and navigation

## Scope

This phase ports to the native core the reading of the `ARL V4.0` files in
`packages/core/env/<env>.arl`: area metadata, room list and the navigation
grid (`NAVI`) with the per-cell matrices. Everything is read into memory;
nothing is extracted or written to the installation.

## Area layout

- `native/include/dao/world/area_layout.hpp` +
  `native/src/world/area_layout.cpp`.
- `AreaLayout` stores `area_id`, `area_name`, `layout_name`,
  `start_point_name`, `skydome_model`, `global_wind`, `center`, minimap,
  `cutoff_height`, `cutoff_enabled`, `light_subset_entries`, rooms, navigation and
  chunk.
- `RoomInfo` reads `ROOM_ID` (3031), `ROOM_FILE` (3033), `ROOM_LOWER_LEFT` (3140)
  and `ROOM_UPPER_RIGHT` (3141).
- `NavigationInfo` reads only the scalar description of the grid: columns, rows,
  cell size, clearance, base position, normal, abstract sector,
  `link_room_id` and presence of static physics.
- `ChunkInfo` exists only when `AREA_CHUNK_IS_CHUNK` (3122) is present.
- Strings lose only the trailing `\0`; vectors require at least three
  components; integers accept integer or float fields, as in the oracle.
- `parse_area_layout` uses `parse_gff4_selected` with
  `include = AREA_METADATA_LABELS` and `skip = NAVI_BULK_LABELS`. `include`
  limits only the top-level struct; nested structs keep all fields. `skip`
  applies at any depth.
- A payload whose `file_type` is not `ARL ` is rejected with
  `AreaLayoutError`.

## Navigation

- `native/include/dao/world/navigation.hpp` +
  `native/src/world/navigation.cpp`.
- `parse_navigation` reads the `ARL`, locates `AREA_PATHFIND_EXPORT` (3020),
  enters `ARPA_AREA_GRID` (3110) and reads the `NAVI`.
- `TypedArray` stores the raw homogeneous block: GFF type, element size,
  count and little-endian bytes. The accepted types are the same as the Python
  oracle (`0`–`9`: `u8`, `i8`, `u16`, `i16`, `u32`, `i32`, `u64`, `i64`,
  `f32`, `f64`).
- `locate_list` locates `NAVI_GRID_DATA` (3092), `NAVI_GRID_HEIGHT` (3093),
  `NAVI_ROOM_ID` (3114), `NAVI_LINK` (3117) and `NAVI_LINK_ID` (3118) without
  decoding the lists as a GFF4 tree.
- Counts come from the raw block; absent arrays become `std::nullopt` and count
  as zero. `range_text` returns `min max` with integers or six decimal places,
  used by the scan tool.
- The default limit is 4,000,000 cells and the largest observed grid has
  1,074,744 cells.
- `HEIGHT_SCALE = 16.0`: `height / 16` corresponds to the world Z of the `.opf`
  static collision in 116 environments.

## Tool

```bash
native/build/dao-area-layout-scan "<root>" > /tmp/arl_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_layout_scan.py "<root>" \
    > /tmp/arl_python.tsv
diff /tmp/arl_native.tsv /tmp/arl_python.tsv
```

Each line carries the area metadata, the room count, the navigation
description, the chunk, counts and ranges of each matrix and an FNV-1a 64 digest
of the entire tree read. Absent values appear as `-`; numbers use six
decimal places; `NaN` is printed as `nan`.

## Validation against the installation

```text
files             216
read              216
rooms           5,465
cells      35,830,775
errors             0
time            1.3 s
```

The 216 lines — including all navigation matrices, ranges, counts and
digests — are **identical** to the Python oracle. The oracle takes about 18 s.

Observations confirmed in the real files:

- `data` is `u8`, `height` is `i16`, `room_id` is `i8` and `link` is `u8`.
- `link_id` does not appear in the sampled areas.
- `den510c` has no pathfinding export; navigation is absent and the line
  marks `navigation_present = 0`.
- `arena2` has a NaN `link_room_id`; the normalized format avoids the
  `-nan`/`nan` difference between C++ and Python.

## Native tests

`native/tests/area_layout_tests.cpp` assembles a synthetic `ARL` with:

- scalar metadata, vector, string with `\0`, chunk, cutoff and light
  subset;
- one room with id, file and bounds;
- `ARPA`/`NAVI` with static physics and four lists (`u8`, `i16`, `i8`, `u8`);
- metadata-only reading (`load_grid = false`);
- rejection of a payload that is not `ARL `;
- reading and range of a `TypedArray` of floats.

Full suite: **160 Python tests + native suite** (8 executables: container,
GFF3, GFF4, GFF4 values, physics, room layout, content/index and area
layout/navigation).

## Next

1. Port `model_collision.py` and `area_collision.py` on top of pose, `.phy`,
   `.opf`, `.rml` and the native index; join the static `.opf` to the models'
   `.phy` meshes with `MODEL_GROUP = -2`.
2. Port `area_scene.py` and `resource_manager.py` and compare a sample of
   areas (`arena`, `lak100d`, `brc000d`).
3. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the talk
   table of the locstrings.
