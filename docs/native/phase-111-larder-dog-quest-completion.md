# Phase 111 — Highever larder dog quest completes (dog-name popup, follower, rat fight)

Implements the phase-110 checklist: the dog sniff cutscene now flows into the
scripted dog-name prompt, `gen00fl_dog` joins the active party, the larder
door locks behind the hero, the giant rats activate for the scripted fight,
and the kitchen servants retreat and play their chore animations through the
script command queue.

## VM (script_vm.cpp / script_vm.hpp)

- `ShowPopup` (323) is captured as a `PopupRequest` (declared void, no stack
  value). The host renders the popup and answers with event 76.
- Declared-void fixes (`script.ldf`): 276 `SetName`, 287 `SetPlaceableState`,
  720, 751, 593/594/598, 599, 616, 842, 545 `SetCommandInt`, 534/535, 540.
  `SetCommandFloat`/`SetCommandInt` return the command value as the engine
  does; `AddCommand` (533) and `ClearAllCommands` (538) push an `int`.
- Command builders are values held in a command table: `CommandMoveToLocation`
  (559, type 20), `CommandMoveToObject` (560, type 21), `CommandPlayAnimation`
  (569, type 14), `CommandWait` (578, type 13), `CommandJumpToObject` (580,
  type 9). `Get/SetCommand{Type,Int,Float,Object}` read/write their slots.
  `AddCommand`/`ClearAllCommands` record requests on the `ExecutionResult`;
  `ScriptRequestQueue` carries them to the viewer.
- `HandleEvent` (121) is captured as a `HandleEventRequest` (SELF = running
  object) instead of acknowledged-and-dropped, so `creature_core -> rules_core`
  delegation executes.
- `GetEffects` (712) returns an empty array — the scripted effect-removal
  chains complete their full branch (errors table 1016, follower state, event
  script) without real effect objects.
- `IntToHexString` (57) formats `0x%08x` exactly as the engine does (ambient
  handshakes in `rules_core`).
- `IsPlot` (217), `IsImmortal` (219), `GetPackageAi` (318), `PlaySoundSet`
  (479), `LogStoryEvent` (837), `HasAbility` (252), `GetCreatureRank` (183),
  `ClearPerceptionList` (446), `ClearThreatTable` (202),
  `SpawnBodyBag`/`SetBodybagDecayDelay` (672/698), `GetCreatureBodyBag` (827)
  and `GetCanDiePermanently` (184) are answered (0 / acknowledged).
- `SetEventInteger` (114) and `SetEventString` (120) mutate the event value
  and return it (the 1019 area-wipe event relies on this); `GetLocalObject`
  (72) returns invalid when no object local exists, `SetLocalObject` (73) is
  acknowledged.
- `SetPartyPlotFlag` honours `bCallScript` (the script.ldf default is FALSE),
  which keeps the mutually-notifying `gen00pt_party` dog flags from recursing.
- `SetPlaceableActionResult` (151) is captured as a request
  (`PlaceableActionResultRequest` on `ExecutionResult`/`ScriptRequestQueue`).
- `Machine::updated_object_list()` exports script-mutated per-object state
  (VarTable, active, team/group, including SELF locals) so the host carries
  e.g. ambient pattern writes across script runs; `ScriptRunReport::objects`
  carries it out.
- `run_named_script` merges follower-set changes onto the shared
  `PlotState::followers` instead of overwriting nested plot-script changes
  with the caller's pre-run snapshot; this is what makes the dog stay in the
  party after `gen00pt_party[1]` runs inside `genpt_dog_main[24]`.

## Popup UI (game_menu)

New `ScriptPopup` screen: message text, optional input field with caret,
1–4 result labels from the `popups.gda` row (columns `0x335f4422`,
`0x187217e1`, `0x16926a0`, `0x4e28b067`). Mouse hover/click and keyboard
focus/Enter/Esc drive it; Esc and empty input are confirm-class results on the
engine's rules. The viewer drains queued popups when the game is idle (no
menu/conversation/cut active), starts text input for input popups, and on
confirm dispatches `EVENT_TYPE_POPUP_RESULT` (76) to `sp_module` — the module
script that owns the dog name (`SetName`, proven by trace: it calls routine
276 with the typed string when dialogId 2 / resultCode 1). The typed dog name
is also stored directly on the running `GameState` (`dog_name`,
`CCParty::dogName`).

## Dog name tokens

`GameState::dog_name` resolves `<DogName/>` in dialogue
(`DialogSession` token resolver, viewer side) and in the journal
(`resolve_journal_tokens`, now fed from `script_state`). Before naming the
dog the token falls back to "Dog", matching the engine default.

## Quest flow in the viewer (interactive_loop.hpp)

- Plot-script hook drains `ExecutionResult` into the request queue and
  applies event 27 (`EVENT_TYPE_SET_PLOT`) via `apply_plot_flag_event`
  (resref/GUID + flag-name match); a self-flag echo is suppressed (the outer
  `SetPlotFlag` stores the value itself), and an in-flight guard stops
  same-flag recursion.
- `SetPlaceableState` (287) drives the door bodies: states 2/4 open, 1 locks,
  transitions rebuild/remove collision. The pantry door ends up
  closed+locked (`state=1 open=0 locked=1` in the headless log).
- `SetPlaceableActionResult` (151) handles the rats-killed unlock:
  `StateCnt_Door` maps `Closed_Locked` (1) + action 3 to `Closed_Unlocked` (0);
  the area script's action-3 request clears `locked` and marks the pantry door
  usable again (the player can then open it with E).
- `AreaObjects` now preserves per-object `TeamId` from the ARE row instead of
  letting the shared `bhn100cr_rat_giant.utc` template override it. The larder
  has 6 team-1 rats (`_01`..`_06`) and 12 team-25 rats (`_07`..`_18`); the cook
  script only activates team 1, and each death event activates the next
  team-25 rat through `bhn100cr_rat_giant`'s event-4 handler. When team 25 is
  wiped, `creature_core` sends area event type 1019 with payload integer 0 =
  25; the area script sets `bhn100pt_cook[6]` (`BHN_COOK_RATS_KILLED`) and
  fires the action-3 door results.
- `SetObjectActive` (140) flips `AreaObject.active` in both the area rows and
  the script object mirror; `is_hostile_object` now honours `active`, so the
  larder rats only turn hostile once `bhn100pt_cook[5]` activates them.
- The sniff auto-start is gone: open pantry no longer auto-starts the
  post-sniff conversation — the bounce talk (root 160 / line 175) starts only
  from explicit player interaction, as in the engine.
- Script events (`SignalEvent`/`HandleEvent`) are delivered to the target's
  template `EventScript` (`creature_core`, `bhn100cr_rat_giant`, ...) through
  the shared `run_script_event` path, with SELF locals seeded from the
  object's VarTable and results appended back to the request queue. Area
  targets (`GetArea()`) are routed to the area script with area VarTable locals
  so event 1019 reaches `bhn100ar_castle_cousland`. Killing a creature now
  updates its script mirror (`alive=false`, health 0) and dispatches
  `EVENT_TYPE_DEATH` (4) to its event script with the controlled player as
  creator.
- Command queue: `AddCommand`/`ClearAllCommands` requests are ingested into
  per-creature queues. Type 21 walks the creature along the nav path to the
  target object (walk clip, yaw following), type 9 (`JumpToObject`) teleports
  it to the target's position/orientation, type 14 switches to the
  `anim_base.gda` clip (chained through `next`), type 13 waits. Completions
  dispatch event 36 to the creature's event script, which is how
  `rules_core`'s ambient system applies the chore patterns
  (`AMBIENT_ANIM_PATTERN` 63/15/19 -> `am_cleanfloor_lp` / `am_cust_lp` /
  `dg_armcr_lp`).
- The old hardcoded cook-flag-3 servant mover is retired; the servants now
  move only from the scripted `AddCommand` requests of `bhn100pt_cook[3]`,
  and ambient patterns apply whenever the script writes them and the creature
  is idle.

## Verification

- Native: `cmake --build native/build -j 8` clean; `ctest` 51/51. New tests
  in `script_vm_tests.cpp` (ShowPopup capture, placeable/name requests,
  active/signal/effects) and `script_runner_tests.cpp` (event 27 by resref
  and GUID), plus the `emit_retn` 2-byte fix.
- Headless full quest (`--walk`, sim input: cook talk -> door E -> dog talk ->
  reply 1s -> space -> Enter): servants `MoveToObject` to `bhn100wp_servantf/m`,
  complete with event 36 (`rules_core` halts `retn`, 4 writes), patterns
  63/15 applied; dog recruited (`gen00pt_party[1]`, `SetFollowerState`), now
  actually stays in the party and follows the player (`follower gen00fl_dog
  formation slot=1`, trace moves and settles); door `state=1 open=0 locked=1`;
  the cook script activates only the 6 team-1 rats; popup `row=2
  message=362390` shown with the shipped prompt text, typed name accepted,
  `sp_module` event 76 -> `SetName gen00fl_dog`, dog `creature_core` type
  1028, rats spawned via type 1058. Zero unimplemented-routine errors in the
  flow logs.
- Headless rat-fight verification (temporary auto-combat test hook, removed
  before commit): killing the 6 team-1 rats spawned the 12 team-25 rats via
  death event 4; killing all 12 sent area event 1019 / integer 25; the area
  script set `bhn100pt_cook[6]` (`BHN_COOK_RATS_KILLED`) and both doors
  received action 3; the pantry and upstairs doors logged `action=3 state=0
  open=0 locked=0` (unlocked, usable). No script errors in the fight log.
- New script-vm unit test covers `Event(1019)` + `SetEventInteger(ev, 0, 25)`
  payload mutation and `SetPlaceableActionResult(self, 3, 1, 0)` request
  capture.
- Python oracle: `tests/test_script_vm.py` 27 passed, 3 skipped. The oracle
  VM still lacks these host-side semantics (scratch-only VOID_ROUTINES patch);
  native is the reference here.

## Still open

- Real combat formulas/animations for the rat fight (phase 94 provisional
  contact combat remains).
- Scripted camera jumps from the party script are position-only (no facing
  snap beyond the target orientation).
- The ambient event types 1028/1058 observed on the dog/rats are delivered
  but their `rules_core` handlers are no-ops for these objects (no ambient
  state set), so nothing visible depends on them.
