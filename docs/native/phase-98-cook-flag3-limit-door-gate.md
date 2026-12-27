# Phase 98 — Correct cook agreement flag, interactive creature limit and dog/door ordering

## Fixes

- **Servants moving before talking to the cook / returning when the scene starts:**
  the larder hook was using cook plot flag 4 or 7. `plt_bhn100pt_cook.plo`
  names flag 3 as `BHN_COOK_DOG_PLOT_GIVEN` (the agreement response),
  flag 4 `BHN_COOK_COWED` and flag 7 `BHN_COOK_DESTINATION_COOK`. The hook now
  uses only flag 3; loading a save with flag 7 alone leaves the servants in
  place. Because the hook runs outside active dialogue, both servants move only
  after the cook conversation has closed and remain at their waypoints.
- **Invisible rats attacking / only one visible:** interactive play inherited
  the loading-screen creature budget (`--limit 40`). In
  `bhn100ar_castle_cousland.are` 58 creatures are placed (18 giant rats plus
  companions/servants); the first 40 were bound/rendered, while the remaining
  rats still existed in `ctx.area.objects`, were hostile and attacked while
  invisible. Interactive mode now sets the unlimited budget unless `--limit`
  is given explicitly: log shows `creatures 57, tried 58, bound 58`.
- **Dog cutscene starts before the pantry door opens:** the dog sniff auto-start
  remains gated on `door.open && !door.moving` for
  `bhn000ip_door_pantry`, and now only on cook agreement flag 3. With plot
  flag 3 set and the door closed, loading the door save logs both servant moves
  but does not start the sniff scene; pressing E logs
  `door bhn000ip_door_pantry opened`, and the cutscene starts only after the
  open clip settles.

## Verification

- Current save near pantry (flag 7 only): `creatures 57, tried 58, bound 58`,
  no `servant:` lines, E logs `door bhn000ip_door_pantry opened`.
- Plot flag 3 set with door closed: servants log two waypoint moves, no
  `storage: dog sniff` line.
- Build clean; all interactive creatures bound.

## Still open

- Post-sniff dog naming popup, follower insertion and scripted rat-combat
  start; `ShowPopup` (323) / `GetEffects` (712) in `bhn100pt_dog` chains;
  combat hit/death animations and damage formulas.
