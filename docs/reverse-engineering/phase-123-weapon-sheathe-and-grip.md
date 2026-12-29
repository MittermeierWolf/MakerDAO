# Reverse-engineering — weapon attachment sockets, draw/sheath events (phase 123)

Facts from retail GDA tables and DAODecomp `594ba3be` (no decomp code copied).

## `bitm_base.gda` attachment columns

Header order (GFF4 field `10002` hashed column names -> row fields
`10005 + column_index`) maps the engine rule-table-6 columns used by
`CCCreature::HandleEquipAnimationEvent` / `EquipWeaponModel`:

| Row field | Column hash | Meaning |
|---|---|---|
| `10012` | `0x7083f7d4` | mainSheathed (`weaponparts.gda` row) |
| `10013` | `0xa4c2c80b` | offSheathed |
| `10014` | `0x48859b70` | mainDrawn |
| `10015` | `0x9cc4a4af` | offDrawn |
| `10017` | `0x15a045b8` | attach offset float (used only when weaponparts `use_offset` is set) |

Observed rows: longsword 5/10/14/15; greatsword 5/5/14/0; shield 6
(offhand-only) 0/8/0/16; shortbow 3/0/15/0 (offset -0.01); staff 11/0/14/0
(offset -0.02); dagger offset +0.01.

`weaponparts.gda` (`g_rules` table 0x5b; 4 columns: id `0x66fbc936`, label
`0xb49ca166`, node name `0x90028895`, use-offset flag `0x15a045b8`):

| id | label | node | use_offset |
|---|---|---|---|
| 3 | mid upper left back | Prop17 | 1 |
| 4 | left hip | Prop05 | 0 |
| 5 | upper right back | Prop10 | 1 |
| 6 | mid upper right back | Prop09 | 1 |
| 7 | right hip | Prop12 | 0 |
| 8 | mid right back | Prop11 | 1 |
| 9 | lower right back | Prop06 | 1 |
| 10 | upper left back | Prop07 | 1 |
| 11 | lower left back | Prop08 | 1 |
| 14 | right hand | Prop01 | 0 |
| 15 | left hand | Prop02 | 0 |
| 16 | left lower arm | Prop03 | 0 |

## Engine behavior

- `AnimBaseWield::AttachWeaponToNode` attaches the weapon model at the target
  skeleton node with identity local translation unless the weaponparts row's
  `use_offset` flag is set; then it offsets along the node's local axis by
  `0.02 + apr_base offset (0.2x for female) + bitm_base[10017]`. Hand/arm/hip
  sockets have `use_offset = 0`, so drawn weapons attach directly at
  `Prop01`/`Prop02`/`Prop03` with no translation.
- `CCCreature::HandleEquipAnimationEvent(eventId)` maps event type through
  `events.gda`: id 3 = Equip Right (`draw=1, mainHand=1`), id 4 = Equip Left
  (`draw=1, mainHand=0`), id 5 = Unequip Right (`draw=0, mainHand=1`), id 6 =
  Unequip Left (`draw=0, mainHand=0`). It selects mainDrawn/offDrawn or
  mainSheathed/offSheathed and reattaches that slot.
- Weapon-tree clips (`OW.anb`, `WS.anb`, `TW.anb`, `DW.anb`, `Bow.anb`,
  `Staff.anb`; `combat_humanoid.anb` uses `unarmed_enter`/`unarmed_exit`)
  carry those event ids in their `.evt` files:
  - OW enter event 3 at 0.63 s, exit event 5 at 0.47 s;
  - WS enter events 4 @ 0.30 / 3 @ 0.63, exit 5 @ 0.47 / 6 @ 0.83;
  - TW enter 3 @ 0.63, exit 5 @ 0.43;
  - DW enter 4 @ 0.30 / 3 @ 0.63, exit 5 @ 0.50 / 6 @ 0.80;
  - Bow enter 3 @ 0.33, exit 5 @ 0.63;
  - Staff enter 3 @ 0.27, exit 5 @ 0.53.
- `CCCreature::HandleEquipAnimationEvent` emits `SetCombatTrees` updates too;
  the viewer instead drives the weapon node from the event times and plays
  the tree's `enter`/`exit` clips as full-body action clips.
- Weapon meshes (`w_lsw_ls02a_0.mmh` etc.) have a single `GOB` node at origin;
  their hilt spans the mesh origin region, and the ready/attack clips include
  lowercased finger-bone channels that curl around the hilt.

Viewer notes: hand/arm sockets attach with identity local transform; the
`use_offset` displacement is not implemented yet (small 2-4 cm back spacing
difference). Reference hashes: `weaponparts.gda` parsed rows as above.
