# Phase 113 — Combat equipment, attack and death animations

## What changed

- Visible equipped weapons (main hand and offhand) on the hero, followers and
  all area creatures:
  - `Equip_ItemList` slots 0/1 (primary weapon set, `SetNumber` absent/0) are
    resolved through the item `.uti` (`BaseItem`, `ModelVariation`) and the
    shared `*_variation.gda` weapon mesh builder
    (`w_<slot>_<code><suffix>_<variant>.mmh`).
  - The mesh is attached to the owner skeleton's `Prop01` (main hand) or
    `Prop02` (offhand) node each frame (`ActorBody::equip_weapon_model` for
    area creatures, `PlayerBody::node_world()` for the hero), and follows the
    owner's visibility/death state.
  - Cutscene weapon spawning now calls the same `build_equipped_weapon_body`
    helper, so cut and gameplay weapons share one mesh pipeline.
  - `bitm_base.gda` (`dao::world::ItemDefs`) supplies the item equippable slot
    mask, combat category and per-weapon animation tree (`Bow.anb`,
    `Cbow.anb`, `Staff.anb`).
- Combat animation sets from the shipped `.anb` blend trees
  (`OW/WS/TW/DW.anb`, `Bow/Cbow/Staff.anb`, the appearance combat tree
  `combat_humanoid.anb` / `c_RODENTa_cbt.anb`, with the appearance exploration
  tree as `die` fallback):
  - humanoid weapon sets follow the engine rule: two-handed main-hand item ->
    `TW`, sword+shield -> `WS`, dual wield -> `DW`, otherwise one-handed `OW`;
    bows/crossbows/staff use the item's own tree; unarmed/non-humanoids keep
    the appearance combat tree.
  - `CombatAnimSet` loads `pause` (ready), `attk_v1`..`attk_v6` (attack
    variants, cycled per attacker) and `die`/`dieloop` (falling back to the
    exploration tree when the combat tree has no death nodes).
  - `ActorBody` and `PlayerBody` gained a one-shot `action_clip` layer over
    locomotion with the existing 0.22 s crossfade: attack swings resume
    idle/walk when done; death clips play once and then hide the body (the
    existing fallback hides immediately when no clip resolves).
  - Hit cooldowns now take the attack clip length into account
    (`max(1.2, clip)` for the controlled attacker, `max(1.5, clip)` for
    hostiles), so a 2.0 s longsword swing is not restarted mid-swing.
  - Combat logs add `combat: <name> attack clip <ani> len=<s>` and
    `combat: <tag> death clip <ani> len=<s>`; `DAO_COMBAT_DEBUG=1` logs the
    resolved set (`combat anim set tree=... fallback=... attacks=... die=...`).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build`: 51/51;
  `.venv/bin/pytest -q`: 514 passed, 18 skipped; `compare_actors --limit 20`:
  20/20 matched.
- Real `bhn100ar_castle_cousland` (`Slot_2` save): `equip weapon owner=...`
  lines resolve `gen_im_wep_mel_lsw_oth` -> `w_lsw_ls02a_0.mmh` for the player
  and `gen_im_wep_mel_lsw_lsw` / shields for guards (main and offhand).
- A scratch copy of `Slot_2` with the larder rats active
  (`native/build/scratch/combat_open_save.das`) + `--walk --attack
  bhn100cr_rat_giant_07`:
  - `combat anim set tree=OW.anb fallback=humanoid.anb attacks=6 die=1 ready=1`
  - `combat: player_placeholder_human_m attack clip mh_c.sw_atk_v4.ani len=2.00`
  - `combat anim set tree=c_RODENTa_cbt.anb fallback=c_RODENTa_exp.anb attacks=2 die=1 ready=1`
  - `combat: bhn100cr_rat_giant_07 death clip c_rat.die.ani len=0.97`
  - Frame 10 capture: hero mid-swing with the longsword out to the side and
    the rat collapsed on the floor; frame 55 capture: rat gone after the
    death clip and hero back in the idle stance.

## Still open

- Weapon socket placement in the unarmed/idle clip places the weapon at the
  hip/back; a drawn/sheathed weapon state, combat-ready idle stance
  (`pause` clip) and enter/exit transitions are not wired yet.
- Attack impact timing is still tied to the existing contact tick; damage is
  still the provisional 1-point melee exchange.
- Hostile AI chase/target selection, follower auto-attack, engine
  weapon/defense formulas, saved player stats, hit reactions and combat HUD
  bars remain open.
