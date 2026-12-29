# Phase 123 — Weapon sheathing/drawing and hand sockets

## What changed

- `bitm_base.gda` row parsing (native `ItemDefRow` and Python `ItemDefRow`)
  now exposes the weapon attachment columns: `10012` mainSheathed, `10013`
  offSheathed, `10014` mainDrawn, `10015` offDrawn and `10017` attach offset.
  `weaponparts.gda` is parsed by the new `dao_port.item_defs.WeaponParts`
  reader; rows map attachment id -> skeleton node name and an offset flag.
- `resolve_combat_loadout` resolves each equipped weapon's drawn/sheathed node
  names from the base-item row for its slot (main vs offhand). `WeaponItem`
  carries both, and `spawn_equipped_weapons` initialises weapon actors with
  the sheathed node and logs `sheath=<node> drawn=<node>`.
- `CombatAnimSet` loads the weapon tree's `enter`/`exit` clips (or
  `unarmed_enter`/`unarmed_exit` for `combat_humanoid.anb`) and resolves their
  `.evt` equip/unequip event times:
  - `Equip Right` (id 3) / `Equip Left` (id 4) on draw;
  - `Unequip Right` (id 5) / `Unequip Left` (id 6) on sheathe.
- A per-owner draw state machine in the combat tick plays `enter` when combat
  stance starts and `exit` when it ends. The weapon actor stays attached to its
  sheathed back/hip node until the slot's equip event time, then switches to
  its drawn hand/arm node; on sheathe it switches back at the unequip event.
  Immediate attack/hit actions that begin while still sheathed put the weapon
  in the hand without interrupting the action, and missing `enter`/`exit`
  clips degrade to immediate node switching.
- Works for the player body and equipped `ActorBody` owners (followers and
  humanoid hostiles); ambient humanoids with weapons now start sheathed.
- The hand-grip pose comes from the weapon tree's `ready`/attack clips (which
  drive the humanoid finger bones and `Prop01`/`Prop02` channels); after the
  draw clip finishes the right hand is closed around the hilt rather than
  floating beside an open bind-pose hand.

## Verification

- Draw timeline (`stance_hold.das`, rat 14 active at 7.6 m,
  `DAO_COMBAT_DEBUG=1`): `equip: bhn100cr_gilmore draws weapon clip=
  mh_c.ow_ent.ani`, `equip: player_placeholder_human_m draws weapon clip=
  mh_c.ow_ent.ani`, then `main weapon drawn t=0.65` for both (event id 3 at
  0.63 s), then draw action end.
- Exploration vs drawn render:
  - `equip_explore.png` (no hostile): sword lies vertically on the back
    (Prop10) and both hands are empty.
  - `equip_ready2.png` / close-up: after `mh_c.ow_ent.ani` ends (frame 42,
    stance_far save) the sword is in the right hand, the gauntlet hand is
    closed around the hilt, no floating gap.
  - `equip_draw_start.png` (frame 4): sword still on the back during the
    reach/equip animation.
- Sheathe after kill (`combat_open_save.das --attack
  bhn100cr_rat_giant_07`, 110 frames, debug): `party stance=1`, rat dies,
  `party stance=0`, `equip: player_placeholder_human_m sheathes weapon clip=
  mh_c.ow_ext.ani`, `main weapon sheathed t=0.50` (event id 5 at 0.47 s),
  sheathe action completes; post-fight render shows the sword back on the
  back.
- Python: `tests/test_item_defs.py` asserts the longsword/dagger/shield/bow/
  staff attachment rows and `weaponparts.gda` mappings (4 -> Prop05 left hip,
  5 -> Prop10 upper right back with offset flag, 7 -> Prop12 right hip,
  14 -> Prop01 right hand, 15 -> Prop02 left hand, 16 -> Prop03 left lower
  arm). All 3 pass with the retail install; default pytest 515 passed,
  19 skipped; ctest 51/51.

## Still open

- Back/sheath `use_offset` displacement from `AnimBaseWield::AttachWeaponToNode`
  is not applied yet (weapon sits directly on the back socket; the data offset
  is only 0.02-0.04 m).
- `quick_enter`/`quick_exit` clips are loaded in the tree but normal
  `enter`/`exit` are used; the engine's 1-3 s post-combat sheathe delay
  (`g_weaponSheatheDelayMinMs/MaxMs`) is not modelled.
- Bow/offhand/shield socket choices now follow bitm_base rows (shortbow drawn
  in left hand Prop02, shield drawn on Prop03 left lower arm and sheathed on
  Prop11 mid right back), but these non-melee socket placements have only
  been verified by table values, not separate close-up renders yet.
