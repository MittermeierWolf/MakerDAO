# Phase 96 — Rat idle orientation, inactive rat targeting, door and larder fixes

## Fixes

- **Vertical rats:** the ambient idle fallback always used humanoid
  `mh_m.p.ani`; retargeting its root rotation onto the `c_rata` skeleton tipped
  rats upright (confirmed with `--idle` and `rats_vertical.jpeg`). The fallback
  now tries a model-derived `<model>.pause.ani` / prefix variant before the
  humanoid clip, selecting `c_rat.pause.ani`; idle renders show rats horizontal
  on four legs again.
- **Rats not attackable (talk fallback):** saved rats in the current QuickSave
  have `active = False` while alive and rendered; `is_hostile_object` and the
  combat target validity check rejected inactive creatures, so clicks fell
  through to the talk path (`creature has no dialog resref`). The active flag
  no longer gates hostility/dead-target checks; dead is health <= 0.
- **Servants:** the cook agreement state observed in the current save is plot
  flag 7 (word bit 7) rather than flag 4; the larder hook now accepts flag 4 or
  7, and loading the current QuickSave logs both servants pathing to their
  waypoints.
- **Door/cutscene:** dog sniff auto-start threshold is 5.0 m (not 7.5 m, which
  covered the pantry doorway from outside). Doors without an open clip now hide
  the closed leaf when opened so the visual matches the removed collision.
  Pressing E at the pantry door on the current save logs
  `door bhn000ip_door_pantry opened` and the placeable-use script reaches
  `retn` (729 instructions).

## Verification

- `--idle` offscreen render of the current QuickSave rats is horizontal.
- `--attack bhn100cr_rat_giant_16` on the current QuickSave issues an attack
  order at 2.82 m (no talk fallback) and auto-approaches; adjacent rats attack.
- Current save load logs servant waypoint movement; pantry E logs door opened
  and script retn.
- Build clean; ctest 50/50.

## Still open

- Post-sniff dog naming popup, follower insertion and scripted rat-combat
  start; script command execution (`AddCommand`/`CommandPlayAnimation`) for
  servant chore animations; `ShowPopup` (323)/`GetEffects` (712) in dog flag-5
  plot chains.
