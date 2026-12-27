# Reverse-engineering — script team membership, search filters and dialogue state (phase 87)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `script.ldf` (the resolved patch file `packages/core/patch/patch003.erf`)
  defines:
  - `int GetGroupHostility(int nGroupA, int nGroupB) = 466;`
  - `void SetGroupHostility(int nGroupA, int nGroupB, int bHostile) = 467;`
  - `int IsObjectHostile(object oSource, object oTarget) = 468;`
  - `int IsPerceivingHostiles(object oCreature) = 164;`
  - `int IsPartyPerceivingHostiles(object oCreature) = 165;`
  - `int IsPerceiving(object oidA, object oidB) = 170;`
  - `int IsDead(object oObject = OBJECT_SELF) = 237;`
  - `int DialogIsAmbient() = 344;`
  - `object GetPCSpeaker() = 438;`
  - `int HasConversation(object oObject) = 444;`
  - `command CommandStartConversation(object oTarget, resource rDialogFile = R"") = 579;`
  - `int ClearAmbientDialogs(object oObject = OBJECT_INVALID) = 626;`
  - `void SetTeamId(object oObject, int nTeamId) = 806;`
  - `int GetTeamId(object oObject) = 807;`
  - Action names from the decomp command table: `COMMAND_GETCONVERSATIONENTRYPARAMETER =
    443` (`0x1bb`), `COMMAND_GETTEAM = 808` (`0x328`), `COMMAND_CLEARAMBIENTDIALOGS = 626`
    (`0x272`), `COMMAND_GETPCSPEAKER = 438` (`0x1b6`), `COMMAND_HASCONVERSATION = 444`
    (`0x1bc`), `COMMAND_DIALOGISAMBIENT = 344` (`0x158`), `COMMAND_GETGROUPHOSTILITY = 466`
    (`0x1d2`), `COMMAND_SETGROUPHOSTILITY = 467` (`0x1d3`),
    `COMMAND_COMMANDSTARTCONVERSATION = 579` (`0x243`).
- Team membership (`src/World/CCArea.cpp`, `src/Game/CCObject.cpp`,
  `include/CCObject.h`):
  - `CCArea::GetTeam(int teamId, int teamType)` (0x0066E3D0) returns
    `GetTeamMapForType(teamType)->FindValue(teamId)`. `GetTeamMapForType`
    (0x006863C0) lazily builds a team map keyed by the object's `objectType`;
    `AddObjectToTeam` / `RemoveObjectFromTeam` (0x00687A50) keep object IDs in
    an `AreaIdList` per team and ignore `team == -1`.
  - `CCObject` stores `groupId` at `+0x3C0` and `teamId` at `+0x3C4`; defaults
    are `groupId = -1`, `teamId = g_invalidTeamId = -1`, and
    `originalTeamId = teamId` (`src/Game/GameConstants.cpp:5`). Save restore
    reads `GroupId` and `TeamId` (`SavegameTeamID`).
- `CVirtualMachineCommands::GETTEAM` (0x0066E570): pops `team` (default
  `g_invalidTeamId`); with `argc > 1` pops the type mask and computes
  `teamType = static_cast<int>(log(mask) / log(2.0)) + 1`, else `teamType = 6`
  (`OBJECT_TYPE_CREATURE`); returns `ScriptArray::kObject` empty when `team ==
  g_invalidTeamId`, no module/current area, or no member list; otherwise wraps
  the area's member ID array in a `ScriptArray`.
- `SETTEAMID` pops object ID and team, gets the object's area, calls
  `RemoveObjectFromTeam(object, object->teamId)`,
  `AddObjectToTeam(object, team)`, then sets `object->teamId = team`.
  `GETTEAMID` returns `obj->teamId` or `g_invalidTeamId`; `GETGROUPID` returns
  `obj->groupId` or `-1`; `SETGROUPID` calls `ForScript_SetGroupId(id)`
  (0x00699FF0).
- Hostility:
  - `ISHOSTILE` (0x0065BA20) calls
    `GroupHostility::ForScript_IsObjectHostile(sourceId, targetId)`.
  - `GroupHostility::ForScript_GetGroupHostility(a, b)`: 0 when `a == b`;
    otherwise `key = max(a, b)`, `row = FindHostilityRow(key)`, return 0 when
    no row; if `!(a < b)` `a = b`; return `row->IsHostileTo(a)`.
    `IsCreatureHostileToGroup(group, creature)` returns 0 for null or equal
    groups, else finds the row for `max(group, creature->groupId)`.
    `ForScript_SetGroupHostility(a, b, hostile)` calls
    `RefreshPerceptionForGroupChange(a, b)` and `AddHostileGroup` /
    `RemoveHostileGroup`.
  - `GETGROUPHOSTILITY` / `SETGROUPHOSTILITY` delegate to those methods.
- Search filters: `CVirtualMachineCommands::FilterOrGetObjectsInShape` sorts
  nearest candidates by squared distance and calls
  `ObjectPassesSearchFilter(found, typeMask, tag, group, source, hostility,
  living, perceived)`; the debug comment notes "The executable reloads the
  lookup result after the filter call (0x00684C5C)". Candidate acceptance
  includes active requirement when tag is empty, type-mask test, group match,
  creature hostility, living check and creature perception check. Command
  variants: `GetNearestObjects` (433), `GetNearestObjectsByTag` (435),
  `GetNearestObjectsByGroup` (436), `GetNearestObjectsByHostility` (127).
- Dead / perception:
  - `CCObject::ForScript_IsDead()` (0x00695300) is `GetHealth() <= 0`; base
    `CCObject::GetHealth()` returns `-1`; `CCPlaceable::GetHealth()` (0x00750F50)
    returns its health field (`+0x66C`); `CCCreature::GetHealth()` (0x006AB4B0)
    returns the current `PROPERTY_DEPLETABLE_HEALTH` property when present, else
    0.
  - `CCCreature::IsPerceivingHostiles()` walks `perceivedIds` (DefaultSet) and
    returns true when `IsHostileTo(otherId) == 1`. `ISPERCEIVING` checks the
    source creature's perceived set for the target ID.
- Dialogue/ambient handlers (`src/Scripting/ScriptCommand.cpp`):
  - `CLEARAMBIENTDIALOGS` pops an object ID (`-1` default in decomp), calls
    `CAmbientDialogManager::Clear(obj, obj == -1, 1)` and pushes integer 1.
  - `DIALOGISAMBIENT` pushes `conversationAmbient != 0`;
    `GETCONVERSATIONENTRYPARAMETER` pushes `conversationParameter`.
  - `HASCONVERSATION` looks up the object and returns
    `go->resRef.IsNotEmpty() != 0`; `GETPCSPEAKER` pushes
    `GetControlledCreatureId()` when `selfValid == 1`, else `0xffffffff`.
  - `COMMANDSTARTCONVERSATION` pops target object and optional dialog resource,
    builds a `COMMAND_TYPE_START_CONVERSATION` command with object/string data
    when `selfValid == 1`, pushes the command structure and releases the command
    pool entry.

## Modelling choices (not engine facts)

- `ObjectState.team_id` defaults to `-1`; `ObjectState.alive` defaults true and
  is an explicit VM stand-in because runtime area objects do not yet carry
  creature/placeable health values.
- Hostility is stored as an unordered pair `(max(groupA, groupB),
  min(groupA, groupB))` in `GameState`; reaction overrides and AI perception
  refresh are not modelled.
- `ObjectState.perceived` stores creature tags (the port's object references
  are tag-based) rather than engine object IDs.
- `ObjectState.conversation` is a placeholder string for `HasConversation`; the
  area/template loader does not yet fill it from `.utp`/`.utc` templates.
- `ClearAmbientDialogs` and `CommandStartConversation` record host-visible
  `DispatchedEvent` requests because the port does not have an ambient-dialog
  manager or command queue structures in the VM yet.
- `group_id` is filled from the ARE `Group` field by
  `build_area_script_objects` and is now copied onto the running trigger/placeable
  object state.

## Reproducible checks

- Python VM tests: `.venv/bin/pytest -q tests/test_script_vm.py` (27 passed,
  3 skipped) covering team membership/type masks, `GetTeamId`/`SetTeamId`,
  group hostility, perception, `IsDead`, living/perceived nearest filters, and
  dialogue/ambient state and requests.
- Native VM tests: `./native/build/dao-script-vm-tests` includes
  `test_team_group_perception_and_living_state` and
  `test_nearest_filters_and_dialogue_state` with the same bytecode programs.
- Full VM sweep: `PYTHONPATH=src .venv/bin/python
  native/tools/compare_script_run.py "$DAO_ROOT"` → 253/253 scripts matched,
  0 mismatched, 0 errors.
