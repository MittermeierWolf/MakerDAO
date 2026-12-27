# Reverse-engineering — runtime script state (phase 89)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- **Creature health (`CCCreature::GetHealth`, `CCObject::ForScript_IsDead`)**:
  `GetHealth()` returns the creature's current health; `ForScript_IsDead` treats
  `GetHealth() <= 0` as dead. Save-game creature health lives in the creature
  stats block (field 16209; property list 16350, health property index 7 with
  base 16300, modifier 16301, current 16302); `savegame.py`/`savegame.cpp`
  already read this as `SavedCreature.health/max_health`. The `.utc` template
  has no direct health field; `GroupId`/`TeamId` and `DialogResRef` are top-level
  GFF3 fields.
- **Template metadata** (`AreaTemplate`): shipped templates carry
  `GroupId` (e.g. `bhn100cr_cook.utc` GroupId=3, `bhn100cr_gilmore.utc` GroupId=0,
  TeamId=-1 for both) and `DialogResRef` for creatures / `Conversation` for
  placeables.
- **Perception** (`CCCreature::CanPerceive`, decomp `src/Game/CCCreature.cpp`):
  a creature perceives another living active creature in the same area when the
  XY distance is below 60 m (plus room/visibility checks not modelled here).
  `TriggerPerception` queues perceived creatures; `IsPerceiving`,
  `IsPerceivingHostiles`, `IsPartyPerceivingHostiles` read the perceived set.
- **Group hostility** (`src/AI/GroupHostility.cpp`, `src/World/CCModule.cpp`):
  `GroupHostility::LoadMasterlist` reads the GFF3 list `GroupMasterlist` from
  the module source: each `GroupID` row has a sorted `GroupList` of hostile
  `GroupHostile` ids. `IsCreatureHostile` normalises the pair by the higher
  group id and tests membership in that row's hostile list (symmetric).
  `GroupHostility::Save` emits save field `SavegameGroupList` = 16450 with
  `SavegameGroupID` 16451 and `SavegameGroupHostiles` 16452
  (`include/Gff4/FieldIds.h`). `CCModule::LoadMasterlist` also calls
  `GroupHostility::Load(saveReader)` when restoring a save.
- **CommandStartConversation** (`ScriptCommand.cpp`): `COMMANDSTARTCONVERSATION`
  (579) pops the target object and optional resource dialog, builds a
  `COMMAND_TYPE_START_CONVERSATION` command with object slot 0 and string slot 0
  and pushes it as a command; the VM records the request for the host.
- **Shipped evidence**: retail `QuickSave_1/savegame.das`
  (sha256 `154b68b4f96dc7fc82cd78997ddf9c08cd159896cc7aa7a6b0b26dbdb45f60c9`)
  campaign field 16450 contains rows `{group 0: []}`, `{group 1: [0]}`,
  `{group 2: [1]}`; `follower_save.das` has no rows. The castle rim
  (`al_bhn01al_castle_cousland.rim`, sha256
  `287f85244e85dafa684b3c51c13f6ae44fbc8d3f27e4a07e63bee82d6245ae40`)
  resolves 135 placed objects with template metadata.

## Modelling choices (not engine facts)

- Template `GroupId`/`TeamId`/conversation are applied once at area prepare time
  into runtime-only `AreaObject` fields; the ARE parser is unchanged. Group id
  falls back to the ARE `Group` field when the template lacks one.
- Saved creature health is trusted only when `max_health > 0`; `health <= 0`
  then marks the VM object dead, while unknown/zero-max rows remain alive.
- Perception is recomputed geometrically before each trigger/placeable script
  from the current area positions: living active creatures within 60 m XY
  perceive each other; room/line-of-sight/stealth/AI queue timing are omitted.
- The viewer's persistent `GameState` carries group hostility and
  conversation flags across trigger, placeable, plot-flag, module-start,
  area-load, cut-end and dialogue-action scripts; placed-object state is
  refreshed only for positions/active flags and perception, preserving
  script-mutated team/group/variables.
- `CommandStartConversation` results are converted into host
  `ConversationRequest` entries (target tag, dialog override) and executed as
  `start_talk_with` when no conversation/cut is active. Combat AI command
  queueing is not modelled.

## Reproducible checks

- `./native/build/dao-script-runner-tests` (ctest `script-runner`) verifies
  runtime metadata, alive/health, 60 m perception/refresh and save hostility
  seeding.
- `./native/build/dao-savegame-tests` and `tests/test_savegame.py` verify
  `HOSTILITY` canonical lines, from-scratch size/hash parity and patch
  round-trips for group hostility.
- `PYTHONPATH=src .venv/bin/python native/tools/compare_savegame.py <retail
  QuickSave_1/savegame.das>` reports 2633 matched canonical rows, 0 mismatches.
