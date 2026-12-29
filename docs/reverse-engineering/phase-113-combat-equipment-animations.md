# Reverse-engineering — combat equipment and animation trees (phase 113)

Observed from the retail installation (read-only) and DAODecomp
`594ba3be` (facts only).

## Source tables (install)

| Resource | Container/entry | Size | SHA-256 |
|---|---|---|---|
| `bitm_base.gda` | `packages/core/data/2da.erf` / `bitm_base.gda` | 22274 | `27a46f1b33713d20538a45443ff6486c4290b8d37b97c20aa9358323f46fbce5` |
| `apr_base.gda` | `packages/core/patch/patch003.erf` / `apr_base.gda` | 54108 | `42dba9ba6256b7223dd60cdc287184b7c8e19ef97f295146777d8f95f079dad1` |
| `OW.anb` | `packages/core/data/anims.erf` / `ow.anb` | 2598 | `5d4d0404227a86b4c94f0895342fbda9f12714d6d477155c6c092954476181b9` |
| `WS.anb` | `anims.erf` / `ws.anb` | 3910 | `54f609e0bf75fed46c9cff887a49261a4311f496237cd265d4041bdb533fd8bc` |
| `TW.anb` | `anims.erf` / `tw.anb` | 3942 | `a1e2a64ea1faba9b4108b8228e859bacbb1e41230bdc442b382e6d2cf9fdf656` |
| `DW.anb` | `anims.erf` / `dw.anb` | 4310 | `7273c11c14d98d51b0c750d29093fb1ca0f190c936617eba967a231071a91cc4` |
| `combat_humanoid.anb` | `anims.erf` / `combat_humanoid.anb` | 7856 | `727d1713d0d9d8e4eb279a2ce0e33736519cc9730d1e787faf0abaf5d8b5134b` |
| `Bow.anb` | `anims.erf` / `bow.anb` | 1012 | `b1951fcf638df6e059b033f38c9b83056cee9b35d8fcd0a9f48849e20f659d49` |
| `Staff.anb` | `anims.erf` / `staff.anb` | 2524 | `f60b6afd94a98daae07dc1aed513c1d6bf8ed678c2b6f23ae51aa7f7f734b002` |
| `c_RODENTa_cbt.anb` | `packages/core/data/abilities/mouseform.rim` / `c_rodenta_cbt.anb` | 636 | `030cb87f47c681c6087e16372b7ed9de9a2d785b9114e28a3816e18054d8460f` |
| `c_RODENTa_exp.anb` | `mouseform.rim` / `c_rodenta_exp.anb` | 584 | `613b36e6c3a8cac4ad5e171355a548aab1dc96db45cf9dfd70706d56824211bd` |
| `weaponparts.gda` | `packages/core/data/2da.erf` / `weaponparts.gda` | 1178 | `f384f1926eee36ed5edce89aa26c9702da38be058074b432030f7c0c6253e951` |

## `bitm_base.gda` row fields (facts)

GFF4 row list ``10003``; row id ``10005`` (UTI ``BaseItem``); display name
``10006``; equippable slot bitmask ``10011``; animation tree ``10026``;
overlay tree ``10027``; combat category ``10034``.

Observed rows:

- 2 `Weapon - Longsword`: slots 3 (main|offhand), Melee, no anim tree.
- 5 `Weapon - Greatsword`: slots 1 (main only), Melee.
- 6 `Shield - Kite`: slots 2 (offhand only), Shield.
- 9 `Armor - Light`: slots 16 (chest), Armor.
- 16 `Mage Weapon - Staff`: slots 1, Wand, `Staff.anb` / `StaffOverlay.anb`.
- 19 `Weapon - Shortbow`: slots 1, Ranged, `Bow.anb` / `BowOverlay.anb`.
- 21 `Weapon - Crossbow`: slots 1, Ranged, `Cbow.anb` / `CbowOverlay.anb`.

The slot mask is `1 << INVENTORY_SLOT_*`: MAIN=0, OFFHAND=1, RANGEDAMMO=2,
CHEST=4, HEAD=5, BOOTS=6, GLOVES=7, ... (DAODecomp
`ScriptConst` enum, `include/Game/ScriptConstants.h:434`).

## `apr_base.gda` animation tree fields (facts)

The appearance table row also carries (fields added to `Appearance` and the
Python oracle in this phase):

- `10019` exploration tree (`humanoid.anb`, `c_RODENTa_exp.anb`)
- `10020` combat tree (`combat_humanoid.anb`, `c_RODENTa_cbt.anb`)
- `10021` exploration movement tree (`movement.anb`, `c_RODENTa_expmvt.anb`)
- `10022` combat movement tree (`combat_movement.anb`, `c_RODENTa_cbtmvt.anb`)
- `10023` overlay tree (`humanoid_overlay.anb`, `C_RODENTa_ovr.anb`)
- `10024` humanoid overlay override (empty for the row-15 human)
- `10076`/`10077` default creature weapon/armor UTI (e.g. rat
  `gen_im_cweapon_rat.uti`, dragon `gen_im_cweapon_dragon.uti`)

Row 15 `Human` uses `humanoid.anb` / `combat_humanoid.anb`; row 37 `Rat, Large`
(model `c_rata`) uses `c_RODENTa_exp.anb` / `c_RODENTa_cbt.anb`.

## `.anb` tree node facts

Node names and clips (`.cub` parser, `0xfb8` name / `0xfb9` clip):

- `OW.anb` / `WS.anb` / `TW.anb` / `DW.anb`: `pause` = ready loop
  (`mh_c.sw_rdy`, `mh_c.dw_rdy`, `mh_c.tw_rdy`), `attk_v1`..`attk_v6`
  (e.g. OW `mh_c.sw_atk_v4/5/6/7`, TW `mh_c.tw_atk_v1/2/3`,
  DW `mh_c.dw_atk_v1/2/3/4/5/6`, WS `mh_c.sw_atk_v5/6/7`), `die`/`dieloop`
  (e.g. `mh_c.sw_die_v1.ani` / `mh_c.sw_die_lp_v1.ani`).
- `combat_humanoid.anb`: unarmed `pause` = `mh_c.ua_rdy.ani`,
  `attk_v1`..`attk_v6` = `mh_c.ua_atk_v1.ani`/`v2`, no plain `die`
  (only deathblow variants).
- `Bow.anb`: `pause` `mh_c.bw_rdy.ani`, `aim`/`aimloop`/`fire`, no `attk_v*`.
- `Staff.anb`: `pause` `mh_c.stf_rdy.ani`, `attk_v1`..`v6`
  (`mh_c.tw_atk_v1/v2/v3`).
- `c_RODENTa_cbt.anb`: `pause` `c_rat.pause.ani`, `attk_v1`/`v2`
  `c_rat.attk_v1.ani` (0.633 s), no `die`; `c_RODENTa_exp.anb` has
  `die` `c_rat.die.ani` (0.967 s) and `dieloop` `c_rat.dieloop.ani`.
- The humanoid combat clip channels include `prop01_rotation`/
  `prop01_translation` (and `prop02`), so weapon meshes attached to those
  nodes swing with the attack clip; idle walk/run clips key only
  `prop01_rotation`, and the combat-ready clips key translation too.
- `.anb` playback flag bit 0 (`0xfbb`) is `NoLoop`: `pause`/`dieloop` loop,
  attack/death/enter/exit do not.

## DAODecomp facts

- `CCCombatData::s_weaponSetOW/WS/TW/DW` (`0x00AD2FC0..0x00AD31A0`) name
  `OW.anb`/`OWOverlay.anb`, `WS.anb`/`WSOverlay.anb`,
  `TW.anb`/`TWOverlay.anb`, `DW.anb`/`DWOverlay.anb`.
- `CCCombatData::ChooseWeaponSetRecord` (`0x007C3500`): main hand item base
  type 2 -> if `IsTwoHanded()` choose TW; otherwise inspect offhand item:
  base type 3 -> WS, base type 2 -> DW, else OW. `IsTwoHanded` is
  `CItem::IsTwoHanded` (`0x00A664C0`): equippable slots == `1 << MAIN`.
- `CItem::GetEquippableSlots` (`0x00A66440`) reads base-item-table field
  hash `0xd5b0ae22` (the `10011` mask); `CCItem::GetBaseItemType`
  (`0x00752C70`) reads hash `0x12a02374` from the base-item table.
- `CCCombatData::SetWeaponSetRecord` (`0x007C3600`): OW/WS -> weaponStyle 1,
  DW -> 2, TW -> 3, else 0.
