# Reverse-engineering — Highever larder dog quest script chain (phase 110)

Scope: the shipped scripts and engine data behind the Highever larder sequence,
from the dog sniff scene through dog naming, recruitment, and the scripted rat
fight. This phase records findings only; no runtime code was changed.

## Source data and hashes

All resources were read read-only through `dao_port.resource_manager.ResourceManager`
from the Steam Ultimate Edition install. `ResourceManager` reported tied
containers and resolved scripts and `script.ldf` from `patch003.erf` and
area/dialogue/template data from `al_bhn01al_castle_cousland.rim`; hashes are
over the resolved bytes returned by `read_resolution`.

Extraction command (equivalent to the scratch probe used):

```sh
.venv/bin/python - <<'PY'
import hashlib, sys
sys.path.insert(0, 'src')
from pathlib import Path
from dao_port.resource_manager import ResourceManager
rm = ResourceManager(Path('/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/'))
for name in ('genpt_dog_main.ncs', 'bhn100pt_cook.ncs', 'popups.gda'):
    res = rm.resolve(name)
    data = rm.read_resolution(res)
    print(name, len(data), hashlib.sha256(data).hexdigest())
PY
```

| Resource | Bytes | SHA-256 |
|---|---:|---|
| `genpt_dog_main.ncs` | 38635 | `fc6179023fca580bce6bed30a7021ee61f26f8e64e425ae417d78251e2174667` |
| `bhn100pt_cook.ncs` | 37796 | `d3df7d1bf113f292b6813d5a250a86dd20d9b10e4c7a6817961b5f536c5ccb07` |
| `bhn100pt_dog.ncs` | 30885 | `e32b3f3810b9205f0babe15a705179db74452b7eb619c93a525953b0407ac89b` |
| `gen00pt_party.ncs` | 49089 | `301d7c090e4989f74a9abf1051922637bb0ca6dff363b9859a7f8aae3c2013c7` |
| `module_core.ncs` | 43093 | `d928c00f0d690120710791920f3fbace774f051c2e2672e62eb6276968659e29` |
| `rules_core.ncs` | 251960 | `105eecfd69f024280ace8226ccb68e13bcea06b89955480ccce4741d3b95a11d` |
| `dog00cr_main.dlg` | 475224 | `dd81a034deea3434d1d5b75569f474ff95c53e9b82464de9a599abb1eba6f23b` |
| `bhn100ar_castle_cousland.are` | 195557 | `61f685ec9401ae6329d3dc009d3384d90b722f80e3af71ad3c5cc6851dc14b94` |
| `bhn100ar_castle_cousland.ncs` | 31925 | `e3eb031fb1c6dd4b91de12ebbda877b827e3c72e152415a730d6063031f317cf` |
| `popups.gda` | 604 | `935b9122b9e2633430dabcd6c62614c83d24e94ae74af377af2a9e58c082ec1f` |
| `ambient_anim_patterns.gda` | 14108 | `0eaac038fb7ff6ecf73023a8134b7924dc2a5eaaabeed773fd34d46973a28091` |
| `anim_base.gda` | 66024 | `2f8094bd41d99a9d9b7b8cf5b32e36735a69c9631493083c4b06116d0abcf822` |
| `script.ldf` | 306005 | `d402eed2c4b0f9726a7c5f81b3ee3e18f62eef3bfda030f4f5be9f204c96ce47` |
| `gen00fl_dog.utc` | 10451 | `7aa551f4683daec3b000db06bce22a1da5eb411d7624d4b839f7080fbec0b09c` |
| `bhn100cr_kitchen_servant_f.utc` | 10428 | `d84ba389ac4a619bc6dde882556994a5e8552edd7791d39404591090a4c589c2` |
| `bhn100cr_cook.utc` | 10392 | `f045e7b66346e129c11410c6f181f9cbd781771d68f5c88ec03a4b9a08d68ebf` |
| `bhn100cr_rat_giant.utc` | 10361 | `ee0e31724ba8692a163df9630b2273a654ad4f2df6c864727adde7134b933db2` |
| `bhn100cr_rat_giant.ncs` | 3108 | `b07d85d17bc8c0e084dc82e27ce2b982e5d85e40eed06b526456bb0f54302c5a` |

DAODecomp was read only as a source of engine facts. Line numbers below refer to
that reference tree; no decompiled body, header layout, or pseudocode is copied.

## Observed facts

### 1. Dialogue and the flag-5 trigger

- `dog00cr_main.dlg` has roots
  `(0, 1, 8, 15, 36, 60, 61, 62, 80, 159, 160, 200)` and 472 dialogue nodes.
- Root 200 has speaker `bhn100cr_gilmore`, OWNER strref 168755, one link to
  reply 461, cut resref `25693_m`, and stage `zz2p_100_dog`.
- Reply 461 links to line 201 (OWNER strref 168756, embedded cut), whose replies
  link to lines 202/204/206/207.
- Line 464 is an action-only reply with plot action `A56E106980F44CBDA8E24F9696EDB6B8`
  flag 5 and no links. Its event name is `BHN_COOK_RAT_FIGHT_BEGINS`.
- The bounce/pet conversation observed after the sniff scene uses line 175 with
  stage `dog_1.stg`, cub `dog00cr_main.dlb`, OWNER strref 227243,
  `<desc>He bounces around you, barking excitedly.</desc>`. Root 160 reaches the
  line 175 cut branch.
- Other plot actions in the file: line 6 action `20446318F0DE44DCA4202CD6E4ECC485`
  flag 39; line 8 condition/action on `6C3BF26236154969AF21F87C89944925`
  flags 15/7; lines 17–27 actions on the same GUID flags 5/6; line 201 action
  `B75EF95813DA48C5BFF9F623ACFEF5D9` flag 46.
- The task description called this the `bhn100pt_dog` flag-5 chain. Data shows
  flag 5 belongs to `bhn100pt_cook`; `bhn100pt_dog` handles flags 0 and 1.

### 2. `bhn100pt_cook` flag 3: servant chore commands

- A trace of `bhn100pt_cook` flag 3 (`A56E106980F44CBDA8E24F9696EDB6B8`) ran to
  `retn` at instruction 1318 and sent
  `SendGameEventRunDatabase(27, PLAYER, PLAYER, 1, 1, 'bhn100pt_cook',
  'BHN_COOK_DOG_PLOT_GIVEN', 'xE')`.
- The handler builds two command objects with routine 560
  (`CommandMoveToObject`) and enqueues them with `AddCommand` (533):

  - `bhn100cr_kitchen_servant_f` → waypoint `bhn100wp_servantf`.
  - `bhn100cr_kitchen_servant_m` → waypoint `bhn100wp_servantm`.

  Builder call offsets are 1313 and 1388; the `AddCommand` call offset is 23951.
  Stack form observed: `(creature, command, where=0, isStatic=0, mode=-1)`.
- Local variables written by the flag-3 path:
  - servant f: `AMBIENT_ANIM_PATTERN=63`, `AMBIENT_SYSTEM_STATE=1`,
    `AMBIENT_ANIM_STATE=-1`;
  - servant m: `AMBIENT_ANIM_PATTERN=15`, `AMBIENT_SYSTEM_STATE=1`,
    `AMBIENT_ANIM_STATE=-1`;
  - cook: `AMBIENT_ANIM_PATTERN=19`, `AMBIENT_SYSTEM_STATE=1`,
    `AMBIENT_ANIM_STATE=0`, `AMBIENT_ANIM_PATTERN_OVERRIDE=0`,
    `AMBIENT_ANIM_FREQ_OVERRIDE=0`.

  The numeric pattern IDs are observed; the descriptive names used in the
  preliminary report (`servant_loop`, `shopper`, `arms_crossed`) were not
  independently re-extracted in this pass and remain a mapping hypothesis.

### 3. `bhn100pt_cook` flag 5: dog naming and rat fight

`bhn100pt_cook` flag 5 was traced from a synthetic type-27 plot event. The
handler completed at instruction 879 and produced:

- An outgoing self event
  `(27, PLAYER, PLAYER, 1, 1, 'bhn100pt_cook', 'BHN_COOK_RAT_FIGHT_BEGINS', 'xE')`.
- `SetPlaceableState` (287) on `bhn000ip_door_pantry` with requested state 1,
  at script offset 1596. Per the phase-99 state table, state 1 is
  `Closed_Locked`; state 2 is `Open`. The current native VM returns the marker
  `'SETSTATE'` instead of applying state.
- Plot-flag writes and dispatched type-27 events:
  - `cod_crt_mabari` flag 0 = `COD_CRT_MABARI`;
  - `cod_hst_ferelden_dogs` flag 0 = `COD_HST_FERELDEN_DOGS_MAIN`;
  - `bhn100pt_dog` flag 1 = `BHN_DOG_IN_PARTY`;
  - `bhn100pt_dog` flag 0 = `BHN_DOG_JOINS_PARTY`;
  - `genpt_dog_main` flag 24 = `DOG_MAIN_GIVE_NAME`.
- Rat handling in the same handler:
  - routine 624 → `PLAYER`;
  - routine 808 with team 1 / creature mask 32 returned
    `bhn100cr_rat_giant_01`;
  - routine 141/207/237/150/667/140 inspections and appearance checks followed;
  - routine 106 built a script event with type 1058, and routine 105 sent it to
    `bhn100cr_rat_giant_01` (offsets 37613/37626).
- The trace ended with follower set `{'gen00fl_dog'}` because the synthetic
  plot-flag runner also followed the `bhn100pt_dog` events.

The `genpt_dog_main[24]` event is the naming-prompt producer; exact action
payload is below. The `bhn100pt_cook` flag-5 trace shows that prompt is reached
from the rat-fight chain rather than from the bounce conversation.

### 4. `genpt_dog_main` flag 24 and `ShowPopup`

- `genpt_dog_main` handles a type-27 event carrying GUID
  `6C3BF26236154969AF21F87C89944925` and event integer 1 = 24.
- At instruction offset 1686 (instruction index 260 in the dump) it executes
  routine 323 with five arguments, observed as:
  `ShowPopup(messageId=362390, rowId=2, objectId=gen00fl_dog,
  showInputBox=1, inputTextId=0)`.
- The message strref 362390 is `Please enter a name for the dog:`. Nearby
  strrefs: 362391 `Sloth Demon`, 362389/362392 empty, 374937 `Confirm`.
- Immediately after the `ShowPopup` call the script calls local routine 17044
  with:
  - `(1, 1, 1, 25BC6F5E8DA847938245071233433332)`;
  - `(0, 1, 2, 6D11714323824C32AFF426DA414DAE83)`;
  - `(0, 1, 0, 6D11714323824C32AFF426DA414DAE83)`;
  - `(1, 1, 26, 6C3BF26236154969AF21F87C89944925)`.
  The call pattern matches a plot-flag setter helper. The handler then calls
  local routines 31736 with float 5.0 and 31763. It does not itself read a
  popup-result event.
- A synthetic popup-result event (`kind='popup_result'`, type 76, object
  `gen00fl_dog`, integers `(0,2)` and `(1,1)`, string `Barky`) let a separate
  `genpt_dog_main` trace reach `retn` at instruction 405. The trace recorded
  `GetPartyPoolList` returning `(PLAYER, gen00fl_dog)`, `gen00fl_dog` being set
  as follower, and party-plot queries using the entered name `Barky`. This is
  oracle-harness evidence only, not an engine end-to-end confirmation.

### 5. `bhn100pt_dog` flags 0/1 and `gen00pt_party` flag 1

- `bhn100pt_dog` has plot GUID `29BD3472CB954182ABB5512DEC751708` and event
  names `BHN_DOG_JOINS_PARTY` (flag 0) and `BHN_DOG_IN_PARTY` (flag 1).
- A trace of `bhn100pt_dog` flag 0 ran to `retn` at instruction 400 and:
  - called routine 435 with tag queries for `gen00fl_dog`, `bhn100cr_gilmore`
    (both found), and `bhn200cr_warning_servant`,
    `bhn200cr_howe_pc_bedroom` (both empty);
  - called routine 211 for tag `bhn100cr_rat` → empty object;
  - called routine 360 with `bhn200ip_door_pc` → empty object;
  - called `SetPlot[bhn100pt_dog][BHN_DOG_JOINS_PARTY][0 → 1]` and dispatched
    type-27 `(27, PLAYER, PLAYER, 1, 1, 'bhn100pt_dog',
    'BHN_DOG_JOINS_PARTY', 'xE')`;
  - ended with `followers {'gen00fl_dog'}` in the harness scaffold.
- `gen00pt_party` GUID `25BC6F5E8DA847938245071233433332` flag 1 sets
  `GEN_DOG_RECRUITED`, dispatches `GEN_DOG_IN_PARTY`, checks
  `GetPartyPoolList` and the active party list, and calls `GetFollowerState`.
- The flag-1 call trace exposes the missing effects path:
  - routine 712 (`GetEffects`) with arguments
    `(gen00fl_dog, 0, 0, empty object, 0, -1)` at offset 26423;
  - routine 593 on `PLAYER` and `gen00fl_dog` with effect IDs `1016` and `0`
    at offsets 25026/25067 (the DAODecomp name is `RemoveEffectsByParameters`);
  - `SetEventScript(gen00fl_dog, 'creature_core.ncs')` then
    `SetFollowerState(gen00fl_dog, 2)` and later state 1;
  - `InitHeartbeat(gen00fl_dog, 1.0)` and local
    `AMBIENT_SYSTEM_STATE=1`;
  - the trace then aborts at unimplemented routine 219, offset 26154.
- The phase-99/watch chain defines the dog's default event script in
  `gen00fl_dog.utc` as `creature_core`, DialogResRef `dog00cr_main`; no
  `Conversation` field was present in the checked templates.

### 6. Popup data and engine handler

- `popups.gda` GFF4 top-level columns (`10002`) are
  `{10001 uint32 hash, 10999 uint8 type}`. Column hashes observed:
  1727777078, 3030163814, 861881378, 410130401, 23668384, 1311289447.
  Hex values for the last four are `0x335f4422`, `0x187217e1`, `0x016926a0`,
  `0x4e28b067`, corresponding to the four popup button-label columns.
- Row list (`10003`) fields are `{10005 sint32 id, 10006 string label,
  10007..10010 sint32}`. Rows:

  | id | label | int values |
  |---:|---|---|
  | 0 | `Invalid` | — |
  | 1 | `Area Transition` | 321168, 321169, 0, 0 |
  | 2 | `Dog Name Input` | 374937, 0, 0, 0 |
  | 3 | `Blocking Placeable` | 325483, 0, 0, 0 |
  | 4 | `Welcome to PRC` | 325483, 0, 0, 0 |
  | 5 | `Pre-chargen` | 325483, 0, 0, 0 |

- Row 2 therefore has one non-zero button string, strref 374937 (`Confirm`),
  and the naming call requests row 2 with `showInputBox=1`.
- DAODecomp command handler `SHOWPOPUP` (`src/Scripting/ScriptCommand.cpp:10484`)
  pops messageId, rowId, objectId, optional input flags and builds a popup
  request. It reads table hash `0xcf` and shows the prompt; it does not return a
  value. Its registration line records command ID `0x143` (323); routine 323 is
  declared void in `script.ldf`.
- `GUIPopupLayer.cpp` and `DragonAgeGUISystem.cpp` facts: result message field
  slots are dialogId/resultCode (`GUIPopupLayer.cpp:77–78`), the handler stores
  button results as event integers 0 and 1 (`:152–153`), and the GUI system
  exposes `ShowPopup(PopupData*)` at `DragonAgeGUISystem.cpp:793`. The slot
  name format observed is `"GUIPopupLayer.ScriptDialogResult %d %d %d"`
  (rowId, buttonIndex+1, objectId).

### 7. Popup-result event type 76

- A scan of all shipped `.ncs` scripts found literal event ID 76 only in
  `module_core.ncs` (constant at byte offset 727). Its switch matches
  `76 == 76` at bytecode offset 733.
- In a trace with a synthetic type-76 event, `module_core`:
  - read event object 0 (`gen00fl_dog`) at offset 7085;
  - read event integers 0 and 1 at offsets 7120/7155;
  - called routine 105 with `(dog, event, 0)` at offset 7232.
  The later decision `2 == 1` at offset 7196 tested event integer 0, showing
  that at least one field is compared, not merely forwarded.
- `player_core`, `creature_core`, and `rules_core` switch chains did not match
  76 in the same probe.

### 8. Command builders and ambient animation data

- DAODecomp facts (`src/Scripting/ScriptCommand.cpp` and
  `include/Game/ScriptConstants.h`):
  - `ADDCOMMAND` handler at `ScriptCommand.cpp:14911` pops object ID, command,
    where, isStatic, and optional mode when argc > 4; it calls
    `obj->AddCommand(command, where, mode)`.
  - `COMMANDMOVETOLOCATION` at 15331, `COMMANDMOVETOOBJECT` at 15379,
    `COMMANDPLAYANIMATION` at 15602, `COMMANDWAIT` at 15651 (float argument
    stored as milliseconds in command data slot 0).
  - registrations at 18006/18008/18021/18030 record action IDs `0x22f` (559),
    `0x230` (560), `0x239` (569), `0x242` (578); header constant
    `COMMAND_COMMANDPLAYANIMATION = 569` at line 932.
  - command type constants at `ScriptConstants.h:308–328` include
    `ATTACK=1`, `DO_FUNCTION=6`, `JUMP_TO_OBJECT=9`, `JUMP_TO_LOCATION=10`,
    `WAIT=13`, `PLAY_ANIMATION=14`, `START_CONVERSATION=18`,
    `MOVE_TO_LOCATION=20`, `MOVE_TO_OBJECT=21`, `MOVE_TO_POINTS=22`,
    `USE_ABILITY=25`, `EQUIP_ITEM=29`, `UNEQUIP_ITEM=30`, `USE_OBJECT=31`,
    `DRIVE=33`, `INTERACT=37`, `DEATHBLOW=38`, `SWITCH_WEAPON_SETS=40`,
    `FLY=42`.
- Command completion is driven back into scripts, not polling:
  - A synthetic event of type 36 (`EVENT_TYPE_COMMAND_COMPLETE` per the script
    constants; `EVENT_TYPE_TRAINING_BEGIN=1059` at `:308` is separate) sent to
    `rules_core` entered its type-36 path and reached routine 57 at offset
    223565 (`EXC UnimplementedRoutine` in the oracle).
  - Before that it had read `AMBIENT_SYSTEM_STATE` on the servants and set
    `AMBIENT_ANIM_PATTERN=63`/`15` and `AMBIENT_ANIM_STATE=-1` in the trace
    harness.
  - Routine 57 is `IntToHexString`; the ambient path uses M2DA table 170
    (`ambient_anim_patterns.gda`) and builds command 569
    (`CommandPlayAnimation`).
- `ambient_anim_patterns.gda` columns decoded with DAODecomp's `Crc32.cpp`
  algorithm (standard CRC-32 over UTF-16LE lowercase column names, init
  `0xFFFFFFFF`, final bitwise NOT):
  - columns 2–14 are `action0`..`action12`, hashes
    `0x52be3c5e`, `0x4ba50d1f`, `0x60885edc`, `0x79936f9d`, `0x36d2f95a`,
    `0x2fc9c81b`, `0x04e49bd8`, `0x1dffaa99`, `0x9a67b656`, `0x837c8717`,
    `0x2d741d8a`, `0x346f2ccb`, `0x1f427f08`;
  - columns `0x90f87706` and `0x6ca5f1c2` are still unidentified.
- `anim_base.gda` resolves the animation IDs encountered in the ambient path,
  e.g. 612 → `am_cleanfloor_lp`, 613 → `am_cleantable_lp`,
  637 → `ambcustomer_enter`, 991 → `am_browsing`.

### 9. Rat placement and activation

- `bhn100ar_castle_cousland.are` places the rats with initial `Active=0`;
  team 1 is the rat team (`bhn100cr_rat_giant_01`..`_06`). The creature
  template `bhn100cr_rat_giant.utc` has `EventScript='creature_core'` and
  script locals `AI_DISABLE_PATH_BLOCKED_ACTION=0`, `AI_CUSTOM_AI_VAR_INT=0`,
  `AI_CUSTOM_AI_VAR_FLOAT=0.0`, `AI_LAST_TACTIC=0`,
  `CREATURE_SPAWN_HEALTH_MOD=0.0`.
- `bhn100cr_rat_giant.ncs` contains the rat ambient/combat helper names
  (`bhn100cr_rat_giant_01`..`_18`) and signal handling. The larder handler uses
  routine 808 with mask 32 to select team-1 creatures and root routine 105 to
  deliver the type-1058 signal after activation.
- Event ID 1058 is not named in `script.ldf`; only
  `EVENT_TYPE_TRAINING_BEGIN=1059` was found. `rules_core`'s switch matches
  1058 and then reads `AMBIENT_SYSTEM_STATE` and `AMBIENT_COMMAND` on the
  target creature, so the ambient-tick identification is an inference.

### 10. VM declaration mismatches and missing routines (native)

Observed in `native/src/content/script_vm.cpp`:

- `routine_is_void()` incorrectly includes routines 533 (`AddCommand`),
  538 (`ClearAllCommands`), and 547 (`SetCommandFloat`) even though the script
  LDF declares them as returning values. They are also still present in the
  fallback return-value section, so whether a value is pushed depends on the
  path.
- The void-routine set currently omits, among others, routines 323
  (`ShowPopup`), 287 (`SetPlaceableState`), 720 (`SetCreatureGoreLevel`), 751
  (`SetPlotGiver`), 276 (dog-name/name candidate), 593
  (`RemoveEffectsByParameters`), 594 (`RemoveAllEffects`), 598
  (`RemoveEffect`), 599 (`TakeScreenshot`), 603 (`DeleteSavegame`), 616
  (`UnlockAchievementByID`), and 842 (`SetTrainingMode`), although the LDF
  declares them void.
- Currently missing or stubbed semantic handlers in the VM include 323, 712
  (`GetEffects`), 593, 594, 598, 599, 603, 616, 219, 276, 720, 751, 287, 57
  and the command builders/getters/setters around 533/559/560/569/578.
- `PlotState::set_flag`/`PlotState` storage limits flags to 0..127
  (`plot_table.cpp:360,381`, `plot_table.hpp:61-62`). None of the dog-chain
  flags observed above exceed 127, but the limit remains a general blocker for
  higher-bit script flags.

## Inferences and working hypotheses

- Event type 76 is the script-side `ScriptDialogResult` event. It is only
  handled by `module_core`; it carries the dog object in object slot 0, dialog
  ID and result code in integer slots 0/1, and possibly the entered name in
  string slot 0. Result code 1 is likely Confirm and 2 likely Cancel. These
  field assignments are supported by the synthetic trace but are not yet
  verified against the original executable's event dispatch.
- Routine 105 is a signal-event command (`SignalEvent`) that forwards the
  type-76 event to the target object. The exact `script.ldf` name was not
  captured.
- Routine 276 is a candidate for `SetName`/dog-name assignment because
  DAODecomp `ScriptCommand.cpp:13876` assigns `party->dogName = text`; the exact
  routine-to-handler mapping and the path that stores the entered name in
  `CCParty::dogName` still need confirmation.
- `genpt_dog_main` flag 24 queues the prompt and immediately sets companion/noble
  flags; the popup result is delivered back through `module_core` to a
  dog-script event rather than being read in the flag-24 handler. The exact
  dog-script handler for that result and its effect on `BHN_DOG_IN_PARTY` need
  an end-to-end trace.
- Routine 808 with `(team, mask=32)` acts as the team creature query used to
  find `bhn100cr_rat_giant_01`; routine 105 is the event delivery path. The
  exact names of routines 624/129/141/140/150/237/667/708 in this chain were
  not confirmed from the LDF.
- Ambient pattern 63/15/19 are the numeric patterns set by the servant chore
  path; descriptive labels are not yet independently extracted. Event 1058 is
  likely the ambient-system tick command that causes `rules_core` to execute
  the queued ambient command.

## Unknowns

- Exact `script.ldf` names for action 105, 106, 276, 342, 342/343 pair details
  where not captured, 712's parameters, and event 1058.
- Whether the original popup sends the entered text as an event string, a
  separate script call, or both; and which routine writes `CCParty::dogName`.
- Whether `bhn100pt_dog` flag 1 or 0 is fired first in the original runtime;
  the script data contains both event names and the native trace followed both.
- The two unidentified `ambient_anim_patterns.gda` columns and the mapping from
  each decoded `actionN` column to runtime animation commands.
- Real original-executable validation of the popup button/result convention and
  the event-76 payload. The oracle trace is a synthetic harness check only.

## Verification performed

- Resource hashes above were recomputed from the read-only install in this
  pass.
- Oracle traces used the gitignored scratch scripts in
  `native/build/scratch/` (`trace_quest.py`, `trace_one.py`, `trace_ev1058.py`,
  `trace_popup2.py`, `scan323.py`, `scan76.py`, and their `.dis`/`.txt` output).
- No native source was modified and `ctest` was not rerun for this documentation
  pass; the last recorded state is 51/51 ctest passing at `7b3e39b`.
