# Reverse-engineering — combat contact / hostile glow (phase 94)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- Glow colors (`src/Game/CCCreature.cpp` 0x00C0220C / 0x00C02218, `SetGlow`
  around 2222): hostile `{130/255, 40/255, 40/255}`, friendly
  `{120/255, 100/255, 50/255}`. The viewer now selects the pair from group
  hostility; previously it always used the friendly triple.
- `CCCreature::IsHostileTo` and the group-hostility model are recorded in
  phase 89: `SavegameGroupList` field 16450 on the campaign struct, rows
  `{16451 group, 16452 hostile ids}`; `GameState::group_hostile` mirrors it.
- `CCCreature::GetWeaponBaseDamage` (0x006A86F0) reads the equipped item's
  base row and table-6 property `0x3f1a84f6`; `GetHandWeaponStrengthModifier`
  reads `0x1772174c`; `GetHandWeaponArmourPenetration` reads `0x16731bcd`.
  These formulas are **not** implemented yet; fixed 1-point contact damage is a
  provisional viewer value for this slice.
- `CCCreature::RaiseAttackImpact` / `SignalAttackPending` separate attack
  pending (`COMMAND_TYPE_ATTACK` event) and impact effects; the animation
  driver has `PlayAttackAnimationRow` and rat clips `c_rat.attk_v1.ani` /
  `c_rat.die.ani` exist, but attack/death clip playback is not wired in the
  gameplay loop yet.
- QuickSave_1 data: 20 `bhn100cr_rat_giant_*` area rows have template
  `GroupId 1`, `TeamId 1`, template health 1/1, saved `health 0, max_health 1`,
  active true; saved `GroupMasterlist` has rows `{0:[], 1:[0], 2:[1]}`.
  Treating saved `health == 0` as a dead override made living rats unselectable;
  the viewer now requires both saved health and max health > 0 to override the
  template.

## Verifiable checks

- `combat_save.das` run with `--attack bhn100cr_rat_giant_01`: target killed
  at 0/1 health and nearby rats damage the controlled hero; combat logs show
  the expected `combat:` lines.
- Hover glow color selection is compiled through `ActorBody::draw` with the
  hostile flag passed from `SceneDrawState::hover_glow_hostile`.
- ctest 50/50 after the changes; build clean.
