# Phase 146 — Persist portrait settings into saves and restore into HUD portraits

## What changed

- Save model (`native/include/dao/content/savegame.hpp` + `savegame.cpp`, Python
  `src/dao_port/savegame.py`):
  - new `SavedPortrait { pitch=-7.5, yaw=23.5, background=1.0, expression=0.0,
    distance=0.675, horizontal=0.007, vertical=0.038 }` (float32 defaults match
    the shipped portraits.gda default row);
  - `SavedPlayer::portrait` parsed from player-character fields 16332..16338
    (pitch, yaw, tint/background, expression, distance, positionH, positionV),
    with fallback to defaults when a save omits them;
  - fresh-save writer emits those seven float32 fields on the player-character
    struct (player template raw schema extended), and `patch_save_bytes` updates
    them in existing saves via `put_float`;
  - canonical line `PLAYERPORTRAIT` `<pitch> <yaw> <background> <expression>
    <distance> <positionH> <positionV>` is added when the portrait differs from
    the shipped defaults (so default saves and the sampled retail Aedan save keep
    their existing canonical output).
- `ChargenSelection::portrait` now carries the Appearance Portrait settings
  (mirrors `ChargenMenu::portrait_settings()`); `dao-game` formats them as
  `--hero-portrait pitch,yaw,distance,horizontal,vertical,background,expression`
  on the viewer launch line and clears that state on non-chargen launches.
- `ViewerOptions` parses `--hero-portrait` into `options.hero_portrait`
  (`SavedPortrait` defaults when absent).
- `dao-area-view` builds a local `hero_portrait` from options, overrides it with
  `loaded_save->player.portrait` when loading, passes it via
  `SaveSnapshotInput::hero_portrait` (fresh save + patch), and exposes it through
  the interactive context (`X(202, hero_portrait)`). A non-default portrait logs:
  `hud: hero portrait pitch=... yaw=... distance=... h=... v=... background=...
  expression=...`.
- `interactive_loop` HUD party portrait now passes `HeadPortraitOptions` built from
  `ctx.hero_portrait` into `render_head_portrait`; the circular backdrop is enabled
  only when the background index differs from 1 so default HUD portraits keep
  their previous look.
- Tests:
  - Python `test_player_portrait_round_trip` and native
    `test_player_portrait_round_trip` verify fresh-save/parse equality, canonical
    `PLAYERPORTRAIT` text, byte-identical self-patch, and a patched portrait change
    updating an existing save;
  - save golden sizes/digests updated for the seven new player float fields
    (+112 bytes per save including template metadata: fresh 2548, journal-patch
    3570, follower 2738, group 2522->2634).

## Verification

- `cmake --build native/build` clean; `ctest --test-dir native/build` 55/55 passed;
  `.venv/bin/pytest -q` 527 passed / 20 skipped.
- `compare_savegame.py` on the sampled Aedan save: `oracle=1239 native=1239
  matched=1239 mismatched=0`, canonical lines + byte-identical patch; default
  portrait values match the shipped defaults so no extra line is emitted.
- `parity.py --only script_run`: 253/253 PASS.
- Headless `dao-area-view --area bhn100ar_castle_cousland --player
  player_placeholder_human_f --hero-portrait 10,-20,0.6,-0.01,0.07,18,0.05` logs
  `hud: hero portrait pitch=10.00 yaw=-20.00 distance=0.600 h=-0.010 v=0.070
  background=18 expression=0.050`.
- Headless load of the sampled retail Aedan save logs `script: hero profile 25
  properties, 9 abilities` and parses the portrait fields (default values, no
  portrait log because they match defaults).

## Facts (DAODecomp `594ba3be1a8c93af7f4a84696b7559d992bb3d23`)

- `include/Gff4/FieldIds.h` labels:
  - 16332 SavegamePlayerPortraitPitch
  - 16333 SavegamePlayerPortraitYaw
  - 16334 SavegamePlayerPortraitTint (appearance backdrop/background index)
  - 16335 SavegamePlayerPortraitExpression
  - 16336 SavegamePlayerPortraitDistance
  - 16337 SavegamePlayerPortraitPositionH
  - 16338 SavegamePlayerPortraitPositionV
- The sampled save (`Slot_2/savegame.das`, Aedan) stores these as float32 on the
  player-character struct with values exactly -7.5, 23.5, 1.0, 0.0, 0.675, 0.007,
  0.038 (the shipped default row).
- `GUIPaperdoll` reads/writes those fields to/from `PortraitProperties`
  (`CCCreature.cpp` 6991–7043 reader, 8282–8286 writer; `GUIPaperdoll.cpp` 926–960).

## Still open

- Background colour palette remains provisional (tint-index -> colour mapping).
- Expression value round-trips but facial expressions are not animated.
- Fresh-save ability-list nesting inside `SavegameCreatureStats` and patch updates
  for stats/ability lists remain follow-ups; difficulty runtime state and the
  non-Preset face/body morph sliders remain later phases.
