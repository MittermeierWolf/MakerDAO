# Phase 87 — Script VM team membership, nearest filters and dialogue state

## Problem

The phase-86 next move called out three gaps in the script VM (Python oracle and
C++ runtime):

- `GetTeam` returned an empty array because no runtime object carried team
  membership; `SetTeamId` / `GetTeamId` were no-ops or returned 0.
- `GetNearestObjectsByTag` ignored the `living` and `perceived` arguments, and
  the other `GetNearestObjects*` variants were not implemented.
- A set of dialogue/ambient engine routines (`DialogIsAmbient`,
  `GetPCSpeaker`, `HasConversation`, `GetConversationEntryParameter`,
  `ClearAmbientDialogs`, `CommandStartConversation`) returned placeholder 0s or
  raised `UnimplementedRoutine`.

## Behaviour modelled (game data / decomp)

- Every `ObjectState` now carries `team_id` (default `-1`), `alive` (default
  true), `conversation` (template resRef placeholder) and `perceived` (set of
  perceived creature tags). `GameState` carries `conversation_ambient`,
  `conversation_parameter` and a normalised set of hostile group pairs.
- `GetTeam(teamId[, typeMask])`: returns the objects in area order whose
  `team_id` matches and whose object type matches the team map key. With no
  second argument the key is the creature ordinal (`6`); with a script type
  mask the engine computes `int(log(mask)/log(2.0)) + 1` (implemented as
  `floor(log2(mask)) + 1` via bit length). Team `-1` returns an empty array.
- `SetTeamId` updates the object state (map entry and first matching list row)
  and `GetTeamId` reads it, defaulting to `-1` for an unknown object.
- `GetGroupId` now defaults to `-1` (matching `g_invalidTeamId` /
  `CCObject::groupId` defaults) and `SetGroupId` updates the state.
  `GetGroupHostility` / `SetGroupHostility` read/write the normalised group
  pair set; `IsObjectHostile` uses it for two registered creatures.
- `IsPerceiving(source, target)` checks the source creature's `perceived` tags;
  `IsPerceivingHostiles` checks whether any perceived creature has a hostile
  group relation; `IsPartyPerceivingHostiles` checks the hero and followers.
  `IsDead` reads `alive` (explicit stand-in for `GetHealth() <= 0` until
  creature/placeable health is attached to runtime object states).
- Nearest search is now shared by `GetNearestObjects` (433),
  `GetNearestObjectsByTag` (435), `GetNearestObjectsByGroup` (436) and
  `GetNearestObjectsByHostility` (127). Filters follow the decomp command
  handler:
  - tag match is case-insensitive; an empty tag requires the candidate active;
  - `typeMask` filters `object.type_id() & typeMask` when not `-1`;
  - group filter matches `group_id`; hostility filter requires source and
    candidate creatures hostile by group;
  - `living` drops `alive == false`; `perceived` requires a creature source
    whose `perceived` set contains the candidate tag;
  - result excludes the source unless `includeSource` is set, is sorted by
    squared distance (area order breaks ties), and is capped by `count`.
  Existing `UT_GetNearestObjectByTag` (360) keeps its single-nearest tag search.
- Dialogue/ambient:
  - `DialogIsAmbient` returns the conversation ambient flag.
  - `GetPCSpeaker` returns the controlled creature (`hero_tag`) or invalid.
  - `HasConversation` returns whether the target's `conversation` is non-empty.
  - `GetConversationEntryParameter` returns `conversation_parameter`.
  - `ClearAmbientDialogs` returns 1 and records a `clear_ambient_dialogs`
    `DispatchedEvent` (`object_tag` = target, `param1` = 1 when the target is
    invalid/omitted, `param2` = 1), matching the host-request convention used
    for music/event pseudo-events.
  - `CommandStartConversation` returns integer 0 (the command structure is not
    modelled) and records a `command_start_conversation` event with the target
    tag and dialog resRef; the viewer host does not execute commands from this
    VM yet.
- Runtime object list check: `build_area_script_objects` already fills
  `group_id` from the ARE `Group` field; `trigger_state` now also carries the
  running object's `group_id` from its area row.

## Verification

- Build: `cmake --build native/build -j 8` clean.
- Native tests: `ctest --test-dir native/build --output-on-failure` 48/48.
  Added `test_team_group_perception_and_living_state` and
  `test_nearest_filters_and_dialogue_state` to `dao-script-vm-tests`.
- Python: `.venv/bin/pytest -q` 510 passed, 17 skipped (~6.2 s); added
  `test_team_membership_group_hostility_and_perception_state`,
  `test_nearest_filters_use_living_and_perceived_object_state`,
  `test_dialogue_ambient_state_and_requests` to `tests/test_script_vm.py`.
- Parity: `PYTHONPATH=src .venv/bin/python native/tools/compare_script_run.py
  "$DAO_ROOT"` → `TOTAL script_run oracle=253 native=253 matched=253
  mismatched=0 only_oracle=0 only_native=0 oracle_errors=0 native_errors=0`
  (`scripts 253 mismatched 0`).
- `.venv/bin/ruff check .` and `git diff --check` clean. Touched C++ files
  formatted with `/usr/bin/clang-format -i`.

## Limits

- AI perception is not simulated: `perceived` is empty unless a host/test
  populates it; `IsPerceiving*` and the nearest perceived filter reflect that
  set. Group hostility covers script-set pairs; reaction overrides are not
  modelled.
- `alive` is an explicit VM state field. The decomp base `CCObject::GetHealth`
  returns -1, `CCPlaceable` returns its health field and `CCCreature` reads the
  depletable health property; wiring real health into runtime creature objects
  remains open (viewer creatures start at 0/0 until template stats are read).
- `conversation` is not yet populated from `.utp`/`.utc` `Conversation` /
  `DialogResRef` templates in the area-load path, and ambient dialogue audio is
  still not played by the viewer.
- `CommandStartConversation` and `ClearAmbientDialogs` record host-visible
  requests; actual command queue structures and an ambient-dialog manager are
  not modelled.
- Team IDs in area objects remain default `-1` until team data is read into
  the runtime object list; saved `TeamId` is still written from the save
  snapshot defaults.
