# Phase 91 — Party formation side and arrival/tight tables

## What changed

- `party_formation` now carries all five engine formation tables:
  `s_walkFormation`, `s_arrivalFormation`, `s_formationTight1`,
  `s_formationTight2`, `s_formationTight3` (`PartyFormationTable`).
- Added `formation_side_slot(side, slot)`: side 0 swaps rows 0/1 and swaps
  adjacent odd/even rows above 2; side 1 (default) keeps the row.
  `formation_slot_position` takes the table and formation side and remaps the
  row before rotating by the leader yaw.
- Viewer options: `--formation-side 0|1` (default 1) and `--formation-style
  walk|arrival|tight1|tight2|tight3` (default walk). Follower slot targeting
  now uses the selected table and side; debug traces keep the canonical slot
  number while the target reflects the selected/remapped row.

## Verification

- `./native/build/dao-party-formation-tests`: new assertions cover arrival row
  0 (-1.0, -0.5), tight1 row 3 (-1.63, -3.25), tight2 row 10 (3.25, -1.5),
  tight3 row 2 (0, -1.38), side-0 row remapping (0↔1, 3↔4, 10→9), and
  side-0/tight-table target positions.
- Build clean; `ctest --test-dir native/build --output-on-failure`: 50/50.
- Real-install follower smoke with `follower_save.das`,
  `--party-slot bhn100cr_gilmore=0 --formation-side 0 --formation-style tight2`:
  `formation slot=0` and `follower bhn100cr_gilmore ... target=(-51.40,11.45)`
  (instead of the walk-row-0 target).
- Python suite unchanged (513 passed, 17 skipped); ruff clean.

## Limits

- The viewer exposes the side/table switches but does not yet implement
  `CCParty::MoveToLocation`'s automatic `FlipFormationSide` on a click-move
  target behind the leader, nor the engine's `WouldBeLocation` direct path /
  `NearestFree` direction-aware fallback; target snapping still uses the
  nearest walkable nav cell.
- Active-party companion switching remains unimplemented; `--party` and
  `--party-slot` are the selection inputs.
