# Reverse engineering — phase 83 trigger conversation and Gilmore companion

Focus: why the Human Noble castle trigger did not start the Ser Gilmore
conversation and how the companion state is represented.

## Facts

- `bhn100tr_start` is a placed trigger in `bhn100ar_castle_cousland.are`
  position `(-51.3, 10.0, 2.9)`, template `bhn100tr_start.utt`.
- `bhn100tr_start.utt` has `EventScript=bhn100tr_start`, `CUT=` empty, and only
  the standard `TRIGGER_*` VarTable keys.
- `bhn100tr_start.ncs` (4,329 bytes, 648 instructions):
  - `GetCurrentEvent()` → `GetEventType() == 8` (trigger enter)
  - `GetEventCreator()` → `IsFollower(...)`
  - if follower: `UT_Talk(0, "bhn100cr_gilmore", 0)` which becomes
    `BeginConversation(creator, bhn100cr_gilmore, bhn100cr_gilmore.dlg)`
  - strings also mention follower dialog suppression and resurrection handling.
- `bhn100cr_gilmore.utc` is a knight template with dialog `bhn100cr_gilmore`,
  event script `creature_core`, soundset `ss_sergilmore`.
- `bhn100cr_fergus.utc` is a separate temple (Fergus, the hero's brother), with
  its own dialog `bhn100cr_fergus.dlg`; `epi200cr_fergus.utc` is the epilogue
  version. No template named `bhn200cr_cousland_follower.utc` exists.
- `bhn100pt_gilmore.ncs` contains `UT_HireFollower` and
  `UT_FireFollower` strings and plot GUID
  `10F6329C8E6F4072A1C94BF067D18035` in the same script family.
- The dialogue `bhn100cr_gilmore.dlg` reply node 180 (`STR 26515`) has plot
  action `ED8B362926664B6BA6594889B0E959E8` flag `0`.
- Trigger and plot event conventions (phase 45/58): trigger-enter uses event
  type 8 with creator = entering object; plot flag uses event type 27 with
  string[0]=plot GUID, string[1]=plot resref, integer[1]=flag id,
  integer[2]=new value, integer[3]=old value, integer[4]=high flag,
  integer[5]=entry type.

## C++ validation probe

`native/build/scratch/probe_plot.cpp` (temporary, gitignored) loaded the real
`bhn100ar_castle_cousland.are` objects and ran
`run_plot_flag_script(bhn100pt_gilmore, flag 0=true)` with hero
`player_placeholder_human_m`:

```
instructions=691 halted=retn error= routine=-1 writes=2 followers=2
  follower bhn100cr_gilmore
  follower player_placeholder_human_m
```

This proves the missing chain was not a missing cut or a missing `LoadCutscene`;
it was the host not delivering `BeginConversation` from trigger scripts and the
plot script not receiving area objects / follower state.

## Unknowns / follow-ups

- The exact `FOLLOWER_STATE_*` numeric enum values are inferred from the
  script command handler naming and the used values (1 active, 7 locked-active);
  only `FOLLOWER_STATE_UNAVAILABLE` was observed directly in the decompilation.
- Save-game party membership serialisation is mapped in phase 84
  (`SavegamePartyPoolMembers = 16204`, struct list of saved creatures; see
  `docs/reverse-engineering/phase-84-follower-save-and-transitions.md`).
