# Reverse-engineering — new-game group masterlist, door state and servant walk clips (phase 97)

- QuickSave_1 `GroupMasterlist` rows: group 1 hostile list `[0]`, group 2 hostile
  list `[1]` (3 rows). `modules/single player/singleplayer.cif` has no
  GroupMasterlist top-level field and the retail install has no `*.ifo`
  resource, so a new-game/no-save run previously had an empty hostility map and
  `group_hostile(2, 1)` returned false. Viewer now seeds the observed retail
  rows (1 -> 0, 2 -> 1) only when neither module IFO nor save supplied pairs.
- Pantry door: `bhn000ip_door_pantry` appearance uses model
  `plc_smferdrb_01_0.mmh`, 1 leaf, `open yes close yes len 0.7`; saved state 0
  is closed/unlocked. Pressing E logs `door bhn000ip_door_pantry opened` and
  `bhn000ip_door_pantry.ncs` reaches `retn`. Dog sniff auto-start now requires
  `door.open && !door.moving` and proximity <= 6.5 m to `gen00fl_dog`.
- Servants: `bhn100cr_kitchen_servant_f/m` moved to `bhn100wp_servantf/m`;
  body animation uses `mov.walkf.ani` (same walk clip pool as followers) while
  moving and restores the original idle clip at arrival.
