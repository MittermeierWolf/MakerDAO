# Phase 118 — Attack impact timing from `.evt` animation events

## What changed

- Added a ``.evt`` animation-event reader (GFF4 field ``4020`` list of
  ``{4016 time, 4017 event id, 4018 target, 4019 string}``) in both the native
  `dao::world` animation module and the Python oracle:
  - `dao::world::parse_evt` / `attack_impact_time` and
    `dao_port.animation.read_evt_bytes` / `attack_impact_time` compute the same
    FNV-1a 64 digest over the event count and each event's time/id/target/string.
  - `dao-anim` gained `--scan-evt`; a new parity check `anim_events`
    (`native/tools/compare_anim_events.py`) is registered in
    `native/parity_manifest.json` and compares the native and Python digests
    keyed by `(container, entry)`.
- `CombatAnimSet` now resolves each attack clip's matching `.evt` file and
  stores its attack-impact event time (event id 1, the engine's
  `OnAnimEventAttackImpact` event). The attack log prints
  `attack clip <ani> len=<clip length> impact=<seconds>`.
- Melee exchanges (player attack order, follower auto-attacks, hostile melee)
  no longer apply damage at swing start. Each swing pushes a `PendingAttack`
  whose delay is the clip's impact time; the combat tick decrements pending
  delays and resolves the hit when it reaches zero:
  - player/follower hits resolve against the original target (skipped if the
    target is dead/inactive/not hostile), using the same damage/death/hit
    reaction path;
  - hostile hits resolve against the controlled character, skipped if the
    attacker died before its impact;
  - clips without an `.evt` event id 1 fall back to delay 0 (previous
    immediate behavior).
- Cooldowns still start at swing start and use `max(1.2, clip length)` for the
  controlled side / `max(1.5, clip length)` for hostiles.

## Verification

- Real install (`Slot_2` scratch saves, `--interactive --walk --no-hud`):
  - `mh_c.sw_atk_v4.evt` has attack-impact event id 1 at `0.93` s; player
    log: `attack clip mh_c.sw_atk_v4.ani len=2.00 impact=0.93`.
  - `c_rat.attk_v1.evt` has event id 1 at `0.40` s; hostile log:
    `attack clip c_rat.attk_v1.ani len=0.63 impact=0.40`.
  - Hero-vs-rat run: the rat lands its hit at its impact time (health
    99/100) before the player's 0.93 s impact kills it (`health 0/1 dead`,
    then `c_rat.die.ani` and the death script events), matching the swing
    timing; stance enters/exits around the fight as before.
- `compare_anim_events.py --limit 300`: 300/300 matched, 0 mismatches,
  0 errors; `ctest`: 51/51; pytest: 515 passed, 18 skipped.

## Still open

- Pending attacks freeze while dialogue/cut playback is active; an interrupted
  swing keeps its scheduled hit for the original target until impact.
- Attack rolls, miss/evade/block/critical results, the `evt` event id 2
  (`OnAttackImpactReactionEvent`) and weapon/defense damage formulas remain
  unimplemented; damage is still the provisional 1-point contact value.
