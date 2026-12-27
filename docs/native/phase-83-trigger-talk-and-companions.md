# Phase 83 — Trigger conversations and companion follower state

## Game-data facts (source of truth)

Read-only extraction from the retail install (`DAO_ROOT`); commands use the Python
resource manager (`ResourceManager(root, use_cache=False)`) against the same
containers, and SHA-256 hashes identify the bytes read.

| Resource | Size | SHA-256 | Container |
|---|---:|---|---|
| `bhn100tr_start.utt` | 1683 | `a0fe2a25fe0ca5f18b318214f087721e28cfb76bf81c7e50c2cc131e6cf51271` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100tr_start.ncs` | 4329 | `0a6f02f01444925cc0d8203bc94273058d8dac3f27f61ff91ae4ad6392c0d559` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100cr_gilmore.utc` | 10714 | `72c8c0b40d28f040c6a597bae9bf0e5e0fd6a422f36a54017ebca7157ced1d42` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100cr_gilmore.dlg` | 271324 | `3a6391bc97e2fb255595c49617de098e526af87a9a7efe8e25d51d5ab8d09d71` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100pt_gilmore.ncs` | 51635 | `655d00c234e41c751d4b516dc90de55b7d4fe2ba5f06a7a7d5da417d80ef95fd` | `modules/single player/patch/patch003.erf` |
| `bhn100cr_fergus.utc` | 10800 | `93bd14a9944100041c3314e1b0acad66c024929b166091f4e50651aba0d81281` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100cr_fergus.dlg` | 266484 | `b0ae4d6f8c99a1758a898fcf47cf279f36710431708c2146bdb9badd4f2d7a67` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100ar_castle_cousland.are` | 195557 | `61f685ec9401ae6329d3dc009d3384d90b722f80e3af71ad3c5cc6851dc14b94` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |
| `bhn100ar_castle_cousland.ncs` | 31925 | `e3eb031fb1c6dd4b91de12ebbda877b827e3c72e152415a730d6063031f317cf` | `modules/single player/data/al_bhn01al_castle_cousland.rim` |

Observed:

- `bhn100cr_fergus.utc` and `bhn100cr_gilmore.utc` are distinct creature
  templates. Fergus is the player's brother (`bhn100cr_fergus.dlg`,
  `hm_bhn100_fergus.mor`); Ser Roderick Gilmore is the Highever knight
  (`bhn100cr_gilmore.dlg`, soundset `ss_sergilmore`). They are **not** the same
  character.
- The trigger `bhn100tr_start` in `bhn100ar_castle_cousland.are` sits at
  `(-51.3, 10.0, 2.9)` and points at `bhn100tr_start.utt`, whose `EventScript`
  is `bhn100tr_start`. Its `VarTable` has `CUT=` empty: this is a dialogue
  trigger, not a `LoadCutscene` request.
- `bhn100tr_start.ncs` handler: on a trigger-enter event (`type 8`) it checks
  `IsFollower(GetEventCreator())`; when true it calls
  `UT_Talk(0, "bhn100cr_gilmore", 0)`, i.e. `BeginConversation` with the player
  and `bhn100cr_gilmore`. A non-follower path returns after 54 instructions;
  the follower path enters the conversation.
- The daytime intro dialogue is `bhn100cr_gilmore.dlg` root 59
  (`STR 26383`). Following the friendly branch reaches reply 26515
  (`node 180`) which sets plot `ED8B362926664B6BA6594889B0E959E8` flag
  `0` (`BHN_GILMORE_IN_PARTY`).
- Setting that flag runs `bhn100pt_gilmore.ncs` (plot flag event, type 27).
  The plot script puts Gilmore into the active party through the follower
  routines (`SetFollowerState` / `SetEventScript` / `SetGroupId` /
  `GetObjectByTag`) and changes his AI/heartbeat state.

## Implementation

- `dao::content::PlotState` (C++ `plot_table.hpp`) and its Python counterpart
  carry `followers: set` — active party ids known to the running game, with the
  hero kept in `GameState.hero_tag`. Script runners copy the set in and back
  out, so a plot script that hires a follower survives the script run.
- `script_vm.cpp` / `script_vm.py`:
  - `IsFollower` / `GetFollowerState` treat the hero and every id in
    `followers` as in-party.
  - `SetFollowerState(id, state)` inserts on active values (1/7) and erases
    otherwise.
  - `GetGroupId` / `SetGroupId` read/write the placed object's group id.
  - The follower/plot-support routines used by `bhn100pt_gilmore` (`SetEventScript`,
    `EndHeartbeat`, `InitHeartbeat`, `SetTeamId`, `SetCreatureRank`,
    `Engine_SetImmortal`, `SetPlot`, `IsPartyPerceivingHostiles`,
    `GetEffectType`, `Engine_ApplyEffectOnObject`, `AddCreatureMoney`,
    `CreateItemOnObject`, `GetBaseItemType`, `GetM2DAResource`,
    `GetFollowPartyLeader`, `SetFollowerSubState`, `SetFollowPartyLeader`,
    `SetAutoLevelUp`, `AdjustFollowerApproval`, `SetFollowerApprovalEnabled`,
    `SetFollowerApprovalDescription`) are handled; unimplemented engine routines
    still raise/are rejected rather than guessing.
- Area/trigger script runners publish the loaded area's placed objects
  (`build_area_script_objects`: tag/kind/active/position/group/VarTable) into
  the VM, so plot scripts such as `bhn100pt_gilmore.ncs` can resolve
  `bhn100cr_gilmore` and other area objects by tag.
- `fire_trigger_volume` now returns both area transitions and
  `BeginConversation` requests. The interactive loop starts the requested
  conversation with the placed speaker (the trigger path that was missing).
- Companions in `PlotState::followers` are kept near the hero in the area by the
  interactive loop (2 m follow distance; update of the placed object position and
  body placement matrix), face their movement direction, and switch between
  idle (ambient), `mov.walkf.ani` (near follow) and `mov.runf.ani` (chasing over
  4 m) with the player's appearance playback rates. `DAO_FOLLOWER_DEBUG=1` logs
  moving/stopped transitions with the active clip.

## Verified

- Native C++ probe against the real install: running `bhn100pt_gilmore` plot flag
  0 through `run_plot_flag_script` completes with `halted=retn` and
  `followers=2` (`bhn100cr_gilmore` + hero), no script error.
- Headless `dao-area-view --load-save ... --area bhn100ar_castle_cousland --at
  -51.3 10 2.9 --interactive --walk` reaches `bhn100tr_start`, logs
  `trigger conversation: speaker=bhn100cr_gilmore ...`, and starts the
  `bhn100cr_gilmore` conversation line cut automatically.
- `cmake --build native/build -j 8`, `ctest` 48/48, `pytest` 505 passed / 17
  skipped, `ruff check .` clean.

## Limits

- Active party is not yet persisted into savegame metadata; only the session's
  plot flags load, so reloading a save after hiring Gilmore reproduces the flag
  history but not the live `followers` set until discovered/restored.
- Follower movement is a simple straight-line follow; it does not yet use the
  nav grid or collision avoidance (the walk/run animation clips and facing
  direction are applied while moving).
- The follower script-support routines are minimal state/no-op implementations
  for the engine side effects not yet modelled; they are enough to reach
  `SetFollowerState` in `bhn100pt_gilmore`.
