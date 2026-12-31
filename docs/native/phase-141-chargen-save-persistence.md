# Phase 141 — Persist and restore chargen attributes/abilities in saves

## What changed

- Save model (`native/include/dao/content/savegame.hpp`, `savegame.cpp` +
  Python `src/dao_port/savegame.py`):
  - new `SavedStatProperty { index, base, modifier, has_current, current }` for
    `SavegameCreatureStats` (label 16209 -> property list 16350);
  - `SavedPlayer` now carries `stats`, plus the three ability lists `spells`
    (16305), `talents` (16306), `skills` (16307). The reader checks the retail
    location (inside the player's `SavegameCreatureStats` struct) and falls back
    to the player-character struct for saves written by the port writer;
  - the from-scratch writer serializes `player.stats` into the stats property list
    and the three ability lists (ability lists currently emitted on the
    player-character struct for fresh port saves; readers accept both locations;
    matching the retail nested-template layout in the patch schema is still open);
  - canonical lines gain `PLAYERSTAT` / `PLAYERABILITY` rows only when non-empty,
    keeping existing manual-save invariants and giving the savegame parity harness
    coverage of the new fields.
- `ChargenSelection` carries `ability_types` (from `abi_base.gda AbilityType`), and
  `dao-game` passes `--hero-ability <id>:<type>`. `ViewerOptions` parses the optional
  `:type` and seeds `GameState::hero_ability_types`.
- `SaveSnapshotInput`/`build_save_snapshot` populate a fresh save's player stats
  from `GameState::hero_properties` (index -> base=total) and split
  `hero_abilities` into spell/talent/skill lists using `hero_ability_types` (type 1
  talent, 2 spell, 3 skill; unknown defaults to skill).
- Loading a save (`dao-area-view`) now seeds `GameState::hero_properties` from
  `SavedPlayer::stats` (total = base + modifier) and `GameState::hero_abilities` /
  `hero_ability_types` from the spell/talent/skill lists. A loaded retail save now
  logs its restored profile (`script: hero profile 25 properties, 9 abilities` on
  the sampled Aedan save).
- Updated save golden sizes/digests in native/Python tests for the new player fields
  and added round-trip tests for player stats/abilities (both languages).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed,
  including `savegame` (golden fresh-save sizes/digests, patch byte-identity,
  player stats/abilities round trip).
- `.venv/bin/pytest -q`: 526 passed / 20 skipped.
- `PYTHONPATH=src .venv/bin/python native/tools/compare_savegame.py
  native/build/scratch/portable_test/Characters/Aedan/Saves/Slot_2/savegame.das`:
  `oracle=1239 native=1239 matched=1239 mismatched=0`, byte-identical patch.
- Headless `dao-area-view --load-save .../Slot_2/savegame.das` loads the sampled
  retail save and logs `script: hero profile 25 properties, 9 abilities`.
- `parity.py --only script_run`: 253/253 matched (no regression).

## Gaps / next

- Fresh port save writing puts ability lists at the player-character root rather
  than inside `SavegameCreatureStats`; the reader handles both, but byte-faithful
  retail nesting in the fresh template/patch schema remains a follow-up.
- `patch_save_bytes` does not yet update player stats/ability lists when gameplay
  mutates them after loading an existing save (fresh save creation and load
  restore are covered).
- `GetCreatureProperty` currently returns total (base+modifier) for any requested
  value type; quotient value types (BASE/CURRENT/MODIFIER distinctions) for
  non-attribute properties are not modelled separately.
- Difficulty runtime state, appearance sliders, voice preview button and 3D/portrait
  preview remain open.
