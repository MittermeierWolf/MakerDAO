# Phase 97 — New-game group hostility, servant walk clips and pantry door gate

## Fixes

- **Rats not attackable in new-game/area runs:** without a loaded save or module
  IFO, `GameState.group_hostility` was empty, so the rats' group 1 was not
  hostile to the party group 2 and mouse clicks fell through to the talk path
  (`talk: bhn100cr_rat_giant_* (creature has no dialog resref)`). The viewer
  now seeds the shipped retail default masterlist rows when both module IFO
  and save supply no hostile pairs: group 1 hostile to group 0, group 2
  hostile to group 1. Verified with `--area ... --attack bhn100cr_rat_giant_01`
  (previously talk/no attack): now logs `combat: attack order ... distance=8.57`.
- **Servants sliding:** while walking to `bhn100wp_servantf/m` the servants
  now load and play `mov.walkf.ani` through `switch_animation_clip`, restore
  their original idle clip on reaching the waypoint, and keep their body world
  synchronized with the moved object.
- **Dog cutscene / pantry door:** the auto-start guard now requires the pantry
  door to be **open and finished animating** (`door.open && !door.moving`)
  before starting the dog sniff conversation. Pressing E opens the pantry door
  (with the normal 0.7 s clip); only after it settles and the player is near
  the dog does the cutscene begin, so characters no longer walk through a
  closed-looking doorway.

## Files

- `native/tools/dao-area-view.cpp` (default group masterlist seeding),
- `native/src/viewer/interactive_loop.hpp` (servant walk clips, door-gated dog
  auto-start),
- doc `docs/reverse-engineering/phase-97-new-game-hostility-door-walk.md`.

## Verification

- Build clean; `dao-area-view` new-game attack logs attack order for rat_01
  without any `talk:` fallback.
- Current save door load logs both servant waypoint moves; pantry E logs
  `door bhn000ip_door_pantry opened` and script retn; dog auto-start waits for
  door open/settled.
- ctest 50/50.

## Still open

- Post-sniff dog naming popup, follower insertion and scripted rat-combat
  start; `ShowPopup` (323) / `GetEffects` (712) in `bhn100pt_dog` flag-5
  chains; script command execution for chore animation.
