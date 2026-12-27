# Reverse-engineering — StateCnt_Door and dialogue-cut dead actor visibility (phase 99)

- `placeable_types.gda` row 1: name `Door, Ferelden, Small`, model
  `PLC_SmFerDrB_01_0`, anb `PRB_door.anb`, state table `StateCnt_Door`
  (column 10013), sounds `glo_fly_plc/da_doors/door_open/small_open` and
  `door_close/small_close`.
- `prb_door.anb` nodes: `door_closetoopen` -> `ip_door.closetoopen.ani`,
  `door_opentoclose` -> `ip_door.opentoclose.ani`, `door_open` ->
  `ip_door.open.ani`, `door_close` -> `ip_door.closed.ani`; length 0.7 s.
- `ip_door.closetoopen.ani` has one channel `doorlow_rotation`, keys from
  identity at t=0 through ~-90 deg at 0.466 s to the open quaternion
  `(0, -0.00138, 0.7057, -0.7085)` at 0.7 s. `plc_smferdrb_01_0.mmh` has one
  submesh `DoorLow` at translation 0 (bounds x 0..1.63, y ±0.15, z 0..2.41).
- DAODecomp `CCPlaceable.cpp:1813` `ForScript_SetPlaceableState` calls
  `stateTable->GetTransitionAnimation(state, requestedState)`, `Play(...)`,
  sets `doorMoving=1` for `PLACEABLE_TYPE_DOOR`, updates state, door collision
  and walks patches. `PlaceableStateTable.cpp:54` returns
  `rows[fromState].animations[toState]`.
- Viewer bug evidence: with `DAO_DOOR_DEBUG` before fix, after E every frame
  logged `open=1 moving=1 t=0 q=0 0.999999` (closed pose) — `door.advance(dt)`
  was never reached in walk mode and `interact_requested` re-toggled every
  frame. After fix logs progress `t 0.05..0.7`, then `open=1 moving=0 q 0.705719
  -0.708491`.
- `dialogue_cut.cpp` lines 138/413 reset all actor bodies:
  `cut_actor_visible = source_tag != "PLAYER" && preloaded_role_tags.count(...) == 0`;
  this made killed rats visible again after any dialogue cut. Persistent
  `ActorBody::dead` set at kill and checked in `ActorBody::draw` prevents that.
