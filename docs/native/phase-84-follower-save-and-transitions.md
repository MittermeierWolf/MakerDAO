# Phase 84 — Follower save persistence and animation transitions

## Save persistence

- Save model: `SaveGame.party_followers` (Python `tuple[SavedCreature, ...]`,
  C++ `std::vector<SavedCreature>`) reads and writes the retail
  `SavegamePartyPoolMembers` field, label `16204` (struct list under the party
  list struct 16003; per DAODecomp `include/Gff4/FieldIds.h` and
  `CCParty::DefineSaveStruct` / `WriteToSave`).
- From-scratch writer: the party template now declares field 16204 with the same
  creature struct template used by area creature lists. The field is emitted
  even when empty so later patches can update it.
- Patch writer: when `party_followers` differs from the base save, the writer
  appends a new struct-list block for field 16204 (Python
  `write_structured_list`; C++ `PatchContext::write_creature_list`). If the base
  save lacks field 16204 (older port saves without the party pool member field),
  `write_save` / Python `write_save` falls back to a from-scratch save.
- Viewer snapshot: `sync_party_followers` fills `party_followers` from
  `PlotState.followers`, copying the matching area creature row's identity
  fields. Positions/health are normalized because the follower's live transform
  is already persisted on the area creature row and the follower controller
  recomputes position from the hero.
- Load: `setup_plot_state` restores `PlotState.followers` from
  `loaded_save.party_followers` (tag, falling back to template resref), so a
  loaded save resumes with Gilmore in the party and following the hero.
- Canonical save output gains a `FOLLOWER` line per saved follower (empty
  follows produce no lines; existing fixtures without followers keep their line
  counts). Python and C++ writers cross-check the same FNV-1a digest for a
  one-follower fixture:
  - 1-follower fixture: 2,438 bytes, FNV-1a 64 `0xEAD8435101662BBF`.
  - Updated from-scratch fixtures: 2,248 bytes / `0xB29673865778D3CF`, and the
    two-list journal fixture 2,606 bytes / `0xC6568635B818E4E1` (phase 86 later
    added the trigger template and area trigger-list field; see
    `phase-86-trigger-active-save.md`).

## Companion animation transitions

- `ActorBody` now keeps the previous sampled skeleton pose and a 0.22 s
  crossfade timer. `switch_animation_clip` starts a crossfade only when the
  clip actually changes; `advance_animation` blends from the previous local
  pose to the new clip with smoothstep.
- Follower state uses hysteresis so the controller does not chatter around the
  thresholds:
  - start following above 2.35 m, stop below 2.10 m (2.0 m desired gap);
  - run when distance exceeds 4.5 m, fall back to walk below 3.3 m;
  - clip, run/walk mode and playback rate change through the crossfade, giving
    smooth run <-> walk <-> idle transitions when the player is near.
- `DAO_FOLLOWER_DEBUG=1` remains the QA hook for moving/stopped clip
  transitions.

## Verified

- Python savegame tests: 16 passed; C++ `dao-savegame-tests` passed, including
  round-trip and patch-add tests for `party_followers`.
- End-to-end viewer run against the real install: recruit Gilmore through the
  trigger conversation, `--save-out` writes 123,892 bytes; `dao-save` and Python
  `read_save` both report one `FOLLOWER` (`bhn100cr_gilmore`) entry. Reloading
  that save starts with Gilmore in the party and `DAO_FOLLOWER_DEBUG` logs
  `follower bhn100cr_gilmore moving distance=5.90 clip=run` then
  `stopped distance=2.02 clip=idle`.
- `cmake --build native/build -j 8`, ctest 48/48, pytest 506 passed / 17
  skipped, ruff clean.

## Limits

- Follower movement follows the nav grid and Jolt collision capsule with
  raycast steering and blocked retry cooldown (phase 85); companions do not
  avoid each other's capsules or the hero capsule yet.
- Saves written before phase 84 have no `SavegamePartyPoolMembers` field; when
  loaded they keep their plot flags but cannot restore a live follower until
  re-saved after recruitment (or a new save is made).
