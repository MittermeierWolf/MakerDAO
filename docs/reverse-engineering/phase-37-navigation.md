# Phase 37 — ARL navigation grid (walkability)

An environment's `.arl` does not store only the rooms (`3016`) and the environment name
(`3127`): it carries a **navigation grid** per area, inside
`3020` → `3110` (`ARPA_AREA_GRID`). This grid is the authoritative source for "can the
player stand here?".

## Measured structure (`lak401d`, temple of ashes)

| label | content | measured value |
| --- | --- | --- |
| `3086` / `3087` | columns / rows | **405 × 598** |
| `3088` | cell size | 0.5 (m) |
| `3089` | clearance | 2.1 (agent radius) |
| `3090` | base | `(-85.83, -41.33, 41.25)` |
| `3091` | normal | `(0, 0, 1)` |
| `3092` | per-cell flag | `10` = **178.220**, `1` = **43.567**, `9` = 20.403 |
| `3093` | per-cell height | integer values |
| `3114` | per-cell room id | `-1` = no room |
| `3117` | per-cell link | `255` predominant |
| `3744` → `3745` | static physics | list of 1.062.929 integers |

Total cells: `405 × 598 = 242.190`.

Relationship between the two sources of "walkable" (measured, not assumed):

| criterion | cells |
| --- | --- |
| `flag == 1` | 43.567 |
| `room >= 0` | 67.001 (27,7%) |
| `flag == 1` **and** `room >= 0` | **43.567** (every flag 1 has a room) |
| `room >= 0` with another flag | 23.434 (all flag `10`) |

That is, `flag == 1` is a **subset** of the cells with a room: there are 23.434
room cells marked with flag `10`, and the meaning of the difference (water?
stairs? AI-only area?) **is not proven**. The API uses `flag == 1 and room >= 0`
as a working hypothesis — the two sampled points below have flag 1.

## Samples

| point | walkable | cell (col,row,flag,room) |
| --- | --- | --- |
| genitivi `(0.53, -11.00)` | **yes** | `172, 60, 1, 5` |
| room 8 center `(0, 30)` | **yes** | `171, 142, 1, 0` |
| `(500, 500)` | no | outside the grid |

Practical conclusion: the genitivi position **is** in the navmesh — that point is
reachable by the player. What is missing there is not walkability, it is the **floor
mesh**: the RML of the corresponding room does not place a floor in that column (phase 36).

## The grid id is a **region**, not a room (solved)

The `3114` field **is not** a room id. Measured in `lak401d`: the grid uses only
`{0, 1, 5, 6, 11, 15}` while the RML set has 30 rooms
(`0, 8, 11994, 12065, 12236, …`), and **one region covers several rooms**. Spatial
join (cell → room whose bounds contain the cell center), top of the table:

| region | room | cells |
| --- | --- | --- |
| 5 | 13885 | 34.032 |
| 5 | 8 | 9.447 |
| 11 | 8 | 4.471 |
| 5 | 12236 | 4.123 |
| 0 | 13885 | 2.390 |
| 15 | 13885 | 2.260 |
| 5 | 12468 | 2.010 |
| 5 | 11994 | 1.657 |

Walkable cells outside any room: **0 of 67.001**. That is: the spatial
join works (1:1 by position), the join by id does not exist — and region 5 is
basically the exterior/terrain (room 13885 is the one with the giant `_lc`).

In the API, `NavCell.region` is the correct name (`NavCell.room` remains as an alias) and
`NavGrid.cell_center(col,row)` returns the cell center in world space.

## API (oracle)

`src/dao_port/nav_grid.py`:

- `parse_nav_grid(grid_struct) -> NavGrid` (dimensions, base, normal, flags,
  heights, rooms, links), with size validation.
- `NavGrid.cell_at(x, y)` and `NavGrid.is_walkable(x, y)` — row-major index
  from `base_position` with `cell_size`.
- `NavGrid.walkable_count()`.
- Walkable cell = `flag == 1` **and** `room >= 0`.

Tests: `tests/test_nav_grid.py` (9), including a grid with invalid dimensions,
a point outside the grid and a flag without a room id.

Measured with the real ARL: `grid 405 x 598 cell 0.5 clearance 2.1`,
`walkable 67001 of 242190`.

## Port to C++ and parity

`native/include/dao/world/nav_grid.hpp` + `native/src/world/nav_grid.cpp`:

- `NavGrid::parse(grid_struct)` and `NavGrid::parse_from_arl(bytes)` (reads
  `3020 -> 3110`, with a limit of 5 million elements per list),
- `index`, `cell_at`, `cell_center`, `is_walkable`, `walkable_count`,
- `digest()` FNV-1a 64 over `columns`, `rows`, `flags.size()`, `flags[]` and
  `regions[]` — same computation as the Python oracle (`NavGrid.digest`).

Tools: `dao-nav-dump <root> <arl>` (columns, rows, cell, clearance,
base, normal, flags, walkable, digest) and `native/tools/compare_nav.py`, which runs
both sides and compares field by field.

Result in `packages/core/env/lak401d.arl`: **ok**, `405 x 598`,
`walkable 67001`, digest `4c9fa44690b1b929` on both sides.

Sweep over the **158** loose `.arl` files in `packages/core/env`:

- **157** with a grid, all with identical digest between C++ and oracle;
- **1** without navigation (`den510c.arl`): the ARL has no `3020` — the two readers
  agree (C++ throws "ARL has no navigation wrapper (3020)" and Python
  returns absence); the comparator now marks this as *skipped*, not as an
  error.

Error found along the way: the FNV-1a 64 base in C++ had one digit
missing (`1469598103934665603` instead of `14695981039346656037`), which made the
digests diverge with the same data — fixed.

## Use: validate actor placement

`dao-area-view` now resolves the environment's `.arl` (via the `.are`'s `Layout`,
looking for `packages/core/env/<env>.arl` and `Addins/*/core/env/<env>.arl`) and
prints the walkability check for all creatures in the area:

```
area urn200ar_ruined_temple.are: creatures 79, tried 40, ...
nav 405x598 walkable 79/79 cells 67001
```

**79 of 79** creatures in the temple fall in walkable cells of the nav grid. This
closes the placement validation with game data, not with visual inspection: the
`.are` positions are consistent with the navmesh.

## Movement over the grid (`dao-walk`)

First step of the controllable character, without a window: `native/tools/dao-walk.cpp`
walks a point through the grid, accepting only walkable cells, with slide on one axis
when the diagonal is blocked.

```
dao-walk "<root>" --arl packages/core/env/lak401d.arl --from 0.53 -11.0 \
  --yaw 0 --steps 200 --speed 1.6
```

Measurements from the genitivi position:

| direction | accepted | rejected | distance | speed |
| --- | --- | --- | --- | --- |
| yaw 0 (north) | 200 | 0 | 32,00 m | 1,60 m/s |
| yaw ±π (south) | 183 | 17 | 29,28 m | 1,46 m/s |
| yaw −π/2 (west) | 17 | 183 | 2,72 m | 0,14 m/s |

That is: to the west there is a wall at ~2,7 m, north/south are free corridor — consistent with
the temple square.

**Recorded pitfall**: the "slide" test cannot use the current cell as
success. `cos(π/2)` leaves ~4e-6 of displacement, so the step "walked" 4e-6 m and
counted as accepted (200 accepted, 0 rejected, 2,7 m walked). The threshold is now
0,1% of a step (`1e-3 * speed * dt`).

The `3093` field (per-cell height) appears in the output (e.g. `height -58 … -6` over
9,6 m), but the **semantics are not proven** — that is why the movement
does not use height yet; it decides only by walkability.

## Open items

- Wire the navigation `room id` to the RML `room_id`.
- Use the grid to (a) validate actor positions, (b) choose a camera
  position without leaving the walkable area, (c) feed movement/collision.
- Port to C++ (`dao::world::NavGrid`) and compare by digest with Python.
