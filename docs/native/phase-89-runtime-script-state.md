# Phase 89 — Runtime script state: health, conversation, perception and group hostility

## What changed

- Area-object runtime metadata now carries the state the script VM needs beyond the ARE row:
  - `AreaObject` gained runtime-only fields `health`, `max_health`, `conversation`
    and `team_id` (not parsed from the ARE).
  - `apply_area_template_script_metadata(manager, area)` resolves each object's
    `.utc`/`.utp`/`.utt` template once and applies template `Conversation` (or
    `DialogResRef` for creatures), `GroupId` and `TeamId` to the placed object.
    `prepare_area_objects` calls it after reading the ARE and before area-load
    scripts.
  - Loading a save now copies the matched saved creature's `health`/`max_health`
    and, when absent from the template, `group_id`/`team_id` onto the runtime
    object row.
- `build_area_script_objects` now populates `ObjectState.alive` (`max_health > 0`
  and `health <= 0` means dead; unknown health stays alive), `team_id`,
  `conversation`, and the geometric creature perception set: living active
  creatures within 60 m on the XY plane perceive each other (the `CanPerceive`
  distance rule). `refresh_area_script_objects` updates positions/active flags
  from current area rows and recomputes perception while keeping script-mutated
  fields.
- Save-game campaign `GroupMasterlist` rows (field 16450, struct entries with
  group id 16451 and hostile group list 16452) are now part of the save model:
  - Python and C++ parse, canonical `HOSTILITY` lines, from-scratch writing and
    patch writing support added; byte output remains cross-language identical.
  - `apply_save_group_hostility` seeds the shared VM `GameState.group_hostility`
    with the saved pairs (normalized symmetric pairs).
- The interactive viewer now owns one persistent `GameState` and one persistent
  placed-object list (`script_objects`) for trigger, placeable, area-load,
  module-start, cut-end, plot-flag and dialogue action scripts. Module locals and
  group hostility/conversation fields survive between script calls; area rows
  refresh positions/active/perception before each trigger/placeable execution.
- `CommandStartConversation(oTarget, rDialogFile)` requests from trigger and
  placeable scripts now become host conversation requests: the viewer locates
  the target creature, starts `start_talk_with(target, dialog_override)` (unless
  a conversation/cut is already active) and logs the request. `BeginConversation`
  requests from placeables are handled the same way. Placeable scripts now also
  receive the placed-object list, so `HasConversation`/perception/team queries see
  the area.

## Verification

- Build clean; `ctest --test-dir native/build --output-on-failure`: 50/50 passed
  (new `script-runner` test plus existing suites).
- `.venv/bin/pytest -q`: 512 passed, 17 skipped (~6.2 s); ruff clean.
- New tests:
  - `native/tests/script_runner_tests.cpp`: dead/alive from health, template
    conversation/team/group carried to `ObjectState`, 60 m living/active
    perception, `refresh_area_script_objects` position/active update, saved
    `GroupHostility` seeding.
  - `tests/test_savegame.py` / `native/tests/savegame_tests.cpp`: group
    hostility parse/write/patch and canonical lines, with matching cross-language
    payload sizes and FNV hashes.
  - `tests/test_area_templates.py`: template `GroupId`/`TeamId` extraction.
- Real-install checks:
  - `native/tools/compare_savegame.py` on retail `QuickSave_1/savegame.das`
    (sha256 `154b68b4f96dc7fc82cd78997ddf9c08cd159896cc7aa7a6b0b26dbdb45f60c9`)
    and a port follower save: `TOTAL savegame oracle=2633 native=2633
    matched=2633 mismatched=0`; both unchanged patches byte-identical.
  - `DAO_TRACE_VIEWER=1 dao-area-view ... --load-save QuickSave_1/savegame.das
    --interactive --walk --frames 2`: template script metadata applied to 135
    objects; 56/56 saved creatures and 43/43 saved triggers applied; no errors.
- Existing follower-formation/path checks unchanged; no gameplay data files were
  modified.

## Limits

- Creature health for objects not present in a loaded save is still unknown:
  the shipped UTC has no direct health field (runtime stats derive from class /
  rank tables not yet wired), so such creatures stay alive by default. Loaded
  saves use the serialized CRS1 health/max health when max health is present.
- Perception is geometric only (60 m XY, alive/active); room visibility/line of
  sight, stealth and the AI's gradual perception queue are not modelled.
- Group hostility is seeded from a loaded save's `GroupMasterlist`; a brand-new
  no-save session has no module IFO masterlist source wired yet, so its
  hostility table is empty until a script changes it (or a save is loaded).
- Dialogue-action scripts now receive the shared state and objects, but a
  `CommandStartConversation` dispatched from a line/end script is not yet turned
  into a queued follow-up talk; triggers and placeables execute it directly.
- Patch writing cannot add a missing `GroupMasterlist` field descriptor to a
  base save that lacks field 16450 (the from-scratch writer and saves that carry
  the descriptor do support the list).
