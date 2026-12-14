# Phase 33 — Area object placement

## The data

Each placed object in an `.are` carries `XPosition`/`YPosition`/`ZPosition`
(`float32` × 3) and `XOrientation`/`YOrientation`/`ZOrientation`/`WOrientation`
(`float32` × 4) — the quaternion `(x, y, z, w)`. Confirmed in the real data:
most creatures in `urn200ar_ruined_temple.are` have identity
orientation `(0, 0, 0, 1)`, and `urn200cr_cultist_archer` has
`(0, 0, -0.984808, 0.173648)`, that is, `w = cos(80°)`, a ~160° rotation in Z.

## The transform

`placement_matrix(position, orientation)` (C++ `dao::render`, Python oracle
`dao_port.placement`) builds the column-by-column `Mat4`: rotation from the
quaternion (normalized; a null quaternion degrades to pure translation) followed
by the translation. The world is Z-up, so the rotation goes in without axis swap; whoever
renders a Y-up mesh composes the swap outside.

The order of operations is verified by test: `P · translate(1,0,0)` with a 90°
rotation in Z places the point at `(10, 1, 0)`, not at `(11, 0, 0)`.

## Parity

The area object digest (`dao-area-objects` × `compare_area_objects.py`)
now includes the **16 floats** of the placement matrix. Full sweep:
**680 areas, identical files** (no differing line). That is, the matrix is the
same on both sides for each placed object in the installation.

## In the viewer

`dao-view --area <name> --object <n>` selects the n-th placed creature/placeable,
applies the matrix as the instance transform and centers the camera on the
object position.

- object with identity orientation: render **pixel-identical** to the model without
  placement (mean difference 0,000) — the translation really cancels with the
  camera;
- object with a ~160° rotation: mean difference 9,131 and the character appears from
  the back/three-quarter view, consistent with the quaternion.

## What does not exist yet

- Placing **all** actors in an area at once (today it is one object per
  run).
- The body remains assembled in bind pose, without per-bone transforms: the
  fit (and cloth clipping) has been open since phase 30.
- No LOD/streaming by distance; see the phase 28 correction (`_ll` is not
  LOD).
