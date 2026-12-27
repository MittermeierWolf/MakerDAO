# Phase 94 — Combat contact: hostile targeting, hover glow and first exchange

## What changed

- Combat hostility is driven by the runtime `GameState.group_hostile` table
  (save `GroupMasterlist` / template `GroupId`) instead of a hard-coded friendly
  hover state:
  - controlled group = player template `GroupId` for the hero, or the selected
    companion's area object group when switching control;
  - living creatures whose group is hostile to the controlled group are
    combat targets.
- Hover glow now uses the decomp's hostile color (`{130,40,40}/255`) for a
  hostile creature and keeps the friendly `{120,100,50}/255` for others.
- Right-clicking a hostile creature issues an attack order instead of opening
  a conversation; `--attack <tag>` issues the same order at startup for
  headless runs. Output format:
  `combat: attack order <attacker> -> <target> distance=...`.
- First melee exchange tick:
  - within a 1.8 m contact reach, the controlled character hits the ordered
    target on a 1.2 s cooldown; a hit removes 1 health, logs
    `combat: <attacker> hits <target> for 1 damage (health X/Y[ dead])`, and
    kills/deactivates the target at 0 health (body hidden, area object
    inactive);
  - living hostile creatures within 1.8 m hit the controlled character on a
    1.5 s cooldown; the controlled character starts at 100 health and logs
    each hit plus a defeat line at zero.
- Saved-creature health overlay fix: a saved row with `health == 0` and
  `max_health > 0` (e.g. the QuickSave's giant rats, 0/1) no longer marks the
  creature dead; template health (1/1 for rats) is used instead. Only rows with
  both health and max health non-zero override the template.

## Verification

- Real `QuickSave_1` copied to `native/build/scratch/combat_save.das` with the
  player moved next to the kitchen-storage rats:
  - `--attack bhn100cr_rat_giant_01` logged attack order at distance 0.67,
    killed the rat (`health 0/1 dead`), and adjacent rats hit the hero
    (`98/100`, `97/100`, ...).
- `ctest --test-dir native/build --output-on-failure`: 50/50 passed after the
  change; build clean; Python/ruff unchanged.

## Provisional modelling choices (replace in the combat formula pass)

- Contact damage is fixed at 1 point for both sides and the controlled
  character's health is a 100-point placeholder; weapon/defense formulas,
  attack rolls, animations, AI movement/target selection, combat-mode UI
  health bars and script VM combat state are not yet wired.
- Attack orders only hit a target already within melee reach; there is no
  auto-walk to a distant target yet.
- Dead targets hide their actor body and clear `active`, without a death
  animation or loot/body bag.
