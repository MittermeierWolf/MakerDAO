# Phase 92 — Active party character switching

## What changed

- Viewer interactive selection follows `CCParty`'s active-member selection:
  - `F1..F4` select active-party members 0..3 (index 0 is the hero; keymap.gda
    `SelectPartyMember1..4`); `PageUp`/`PageDown` cycle through the party.
  - `--controlled <tag|slot>` starts on a chosen member; without `--party`,
    members 1..N are the sorted plot followers.
  - Selecting a companion drives that area creature with the walking capsule
    and camera, shows its character body at the controlled position, and
    queues its idle/walk/run follower clips. The previously controlled hero
    (or companion) is released back into formation; while a companion is
    controlled, the former hero moves toward its formation slot around the new
    leader.
  - The selection is guarded by the conversation/cut lock and logs
    `control: member=<i> tag=<tag> controlled pos=(x,y,z) yaw=<r>`.
- Added `f1..f4`, `pageup`/`pagedown` names to `DAO_SIM_INPUT` parsing so
  switching can be tested deterministically in headless runs.

## Verification

- Build clean; `ctest --test-dir native/build --output-on-failure`: 50/50.
- Headless `follower_save.das` checks:
  - `--controlled 1` selected `bhn100cr_gilmore` at its placed position and
    moved it 0.30 m with simulated W input;
  - `DAO_SIM_INPUT=2:f2:1,2:f2:0,3:w:1,10:w:0,12:f1:1,12:f1:0` switched to
    Gilmore, moved him, then returned to the hero at the hero's followed
    position (not the original spawn), with the expected `control:` lines;
  - `PageDown` cycled hero -> `bhn100cr_gilmore` -> `bhn100cr_cook` with their
    respective placed positions.
- Python suite unchanged; ruff clean.

## Limits

- Script/object state still uses `player_template` as the hero tag for
  `GetHero`/dialogue speaker ownership while a companion is controlled; the
  controlled-member id is not yet threaded into script VM queries or the save
  snapshot (`SavegameSelectedCharacter`).
- The former hero's follow motion is a direct formation-slot step on the nav
  grid (no capsule collision against props), and generated companions outside
  `--party` are limited to the sorted plot-follower list. F1..F4 beyond the
  available count log `control: no party member index ...`.
- Automatic `FlipFormationSide` on click-move remains pending from phase 91.
