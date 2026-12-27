# Phase 95 — Dog/larder script unblocking and combat click-to-attack

## What changed

- Script VM parity (Python + native):
  - implemented `GetCurrentScriptName` (145) and `GetCurrentScriptResource` (308),
    returning the running NCS basename (and `.ncs` for the resource form), so
    `bhn000ip_door_pantry` and other area scripts no longer stop at
    `unimplemented engine function routine 145`;
  - added benign handlers for `SetCreatureGoreLevel` (720),
    `SetPlaceableState` (287), `CommandMoveToObject` (560), `SetPlotGiver`
    (751) and `GetPartyPoolList` (395, same party array as `GetPartyList`).
  - `bhn100pt_cook` now completes for plot flags 2, 3, 4 and 5 (flag 2 was
    previously stopping at 720; flag 5 now reaches `bhn100pt_dog`, `cod_*`
    and `genpt_dog_main`; remaining unimplemented routines are recorded in
    `PROJECT_STATE`).
- Combat usability:
  - left mouse button on a hostile creature issues the same attack order as
    right-click (hostile check precedes placeable interaction);
  - an attack order now auto-walks the controlled character toward the target
    using the walking capsule when the target is outside the 1.8 m contact
    reach, then attacks when in range.
- Larder story hooks:
  - after `bhn100pt_cook` flag 4 is set, the two kitchen servants path to
    `bhn100wp_servantf` / `bhn100wp_servantm` and their bodies follow the
    moved object positions;
  - entering within 7.5 m of the still-in-storage dog with flag 4 set
    auto-starts the `gen00fl_dog` sniff conversation (no manual dog click).

## Verification

- `bhn000ip_door_pantry` use: script reaches `retn` (305 instructions,
  23 decisions) with no routine 145 error.
- Plot-script flag probes: flag 2/3/4/5 complete for `bhn100pt_cook`;
  flag 4 logs both servant moves; the QuickSave already has the dog in the
  party pool, so the auto-start guard correctly does not open another talk.
- `ctest`: 50/50; `pytest -q tests/test_script_vm.py`: 27 passed, 3 skipped;
  build clean.

## Remaining gaps from the reported larder bug

- `genpt_dog_main` still stops at routine 323 (`ShowPopup` / name popup path
  area) and `gen00pt_party` at routine 712 (`GetEffects`) during flag-5 plot
  runs; the post-sniff dog naming UI, dog follower insertion and scripted rat
  combat start are not implemented yet.
- Servants move to their waypoints but chore animations and script command
  execution (`AddCommand`/`CommandPlayAnimation`) are still no-ops.
- Rats render horizontal in offscreen/QuickSave tests; the "vertical rat"
  report still needs a fresh in-game frame/save to reproduce. Attack from
  distance and left-click targeting are now wired.
