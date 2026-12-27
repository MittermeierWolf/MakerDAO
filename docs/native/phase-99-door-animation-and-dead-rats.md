# Phase 99 — Door state animation and dead-rat visibility

## Root causes found in game data and DAODecomp

- `placeable_types.gda` appearance 1 (`Door, Ferelden, Small`) has model
  `PLC_SmFerDrB_01_0`, blend tree `PRB_door.anb`, state table
  `StateCnt_Door`, and transition sound set. `PRB_door.anb` maps
  `door_closetoopen`/`door_opentoclose`/`door_open`/`door_close` to
  `ip_door.closetoopen.ani` / `ip_door.opentoclose.ani` / `ip_door.open.ani` /
  `ip_door.closed.ani`; the pantry mesh has one leaf `DoorLow` whose
  `doorlow_rotation` channel swings the door over 0.7 s.
- DAODecomp `CCPlaceable::ForScript_SetPlaceableState` (0x0074F9D0) and
  `PlaceableStateTable::GetTransitionAnimation` (0x00A3BA80) confirm door
  opening is a state-table transition animation, and `StateCnt_Door` states are
  0 Closed_Unlocked, 1 Closed_Locked, 2 Open, 3 Dead, 4 Open_1, 5 Dead_2.
  The ARE placement has `initial_state = 0`, saved state 0.
- Two viewer bugs prevented that animation from being seen:
  1. `interact_requested` was never cleared after the use action, so holding
     or pressing E re-entered the door handler every frame: `door.open` toggled
     and `door.clip_time` reset to 0 every frame. Cleared after consumption
     (and while a conversation is active).
  2. `door.advance(dt)` was only in an alternate frame branch not reached by
     normal walk-mode play, so the 0.7 s transition clip never advanced;
     `moving` stayed true at clip time 0 (closed pose) while collision was
     already removed. Door advance now runs on the common per-frame clock after
     `dt` is computed.
- Verified with frame-by-frame rendering: `open=1 moving=1` advances
  `cliptime 0.05..0.7`, quaternion moves to the open pose, then
  `open=1 moving=0` keeps the open pose; while closed it remains the closed
  pose. The door no longer visually stays closed when collision opens.

## Dead rats reappearing after talking to Gilmore

- `dialogue_cut.cpp` resets every actor body after a dialogue cut with
  `cut_actor_visible = source_tag != "PLAYER" && preloaded_role_tags.count(...) == 0`
  (and the dialogue-cut setup sets `cut_actor_visible = true` for bound actors).
  That reset overrode the phase-94 kill hide (`cut_actor_visible=false`), so
  killed rats became visible again after a Gilmore conversation cut.
- `ActorBody` now has a persistent `dead` flag set when a rat is killed; the
  actor draw path skips `dead` bodies, so conversation/cut visibility resets
  cannot unhide them. The target's health is already 0 and `is_hostile_object`
  rejects dead creatures, so they also no longer attack.

## Verification

- `--load-save current_door_save.das`, simulated E: one
  `door bhn000ip_door_pantry opened`, open clip reaches 0.7 s and holds open
  pose; `event placeable_use script bhn000ip_door_pantry` retn.
- Interactive mode binds all 58 placed creatures (no invisible hostile rats).
- Build clean; ctest 50/50.

## Still open

- Post-sniff dog naming popup, follower insertion, and scripted rat-combat
  start; placeable `SetPlaceableState` currently remains a no-op in the VM
  (host door state transition is applied directly); `ShowPopup` (323) /
  `GetEffects` (712).
