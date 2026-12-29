# Phase 112 — Gilmore start-gate cleanup and leave state

Follow-up after the larder dog quest was playable: after the rats died, returning
to the main hall replayed a Gilmore cutscene and his leave animation looped in
place.

## Findings

- `bhn100cr_gilmore.dlg` root 23 is the post-rats conversation (`bhn100pt_cook`
  flag 6, `BHN_COOK_RATS_KILLED`), lines 23–27. Its embedded stage is
  `zz2p_100_dog` (`2p_100_dog.stg`). The area's `zz2p_100_dog` stage placement
  is in the kitchen storage at `(-66.4, 42.04, 3.00)`.
- `bhn100tr_start.ncs` (EVENT_TYPE_ENTER 8) starts `BeginConversation` and then
  finds `bhn100tr_start` triggers and calls `DestroyObject` (214) through the
  `WR_DestroyObject` wrapper. It also forwards the event to `trigger_core.ncs`.
  The two `bhn100tr_start` ARE rows sit on the `2p_100` stages at
  `(-51.34, 10.00)` and `(-62.75, -21.83)`.
- The native VM treated `DestroyObject` as an acknowledged no-op and
  `fire_trigger_volume` discarded every script request except transitions and
  conversations. The start gates therefore stayed active after the first
  Gilmore meeting; re-entering the main-hall gate after the rats selected root
  23 and moved the actors to the kitchen `zz2p_100_dog` stage, producing the
  apparent teleport back to storage.
- `bhn100pt_gilmore` flag 1 (`BHN_GILMORE_LEAVES_PARTY`) removes Gilmore from
  the party (`SetFollowerState(..., 0)`), makes him interactive/immortal, and
  issues `SetObjectActive(bhn100cr_gilmore, 0)`. It also issues
  `SetPlaceableActionResult(bhn000ip_door_pantry, 1, 1, 0)` (StateCnt_Door
  Closed_Unlocked + action 1 -> Open).
- The viewer updated `AreaObject.active` and `script_objects` for
  `SetObjectActive`, but `ActorBody::draw` only checked `cut_actor_visible` and
  `dead`, so Gilmore stayed on screen. The follower loop also skipped a body
  as soon as it left `PlotState::followers`, leaving the last walk/run clip
  looping in place.

## Changes

- `DestroyObject` (214) now emits `DestroyObjectRequest`. Trigger scripts'
  script requests are appended to the interactive pending queue by
  `fire_trigger_volume`, so the trigger host drain applies them.
- The drain marks every matching ARE/script object inactive (all
  `bhn100tr_start` rows share the tag) and hides matching live bodies.
- `ActorBody` gained a persistent `actor_active` flag used by `draw`;
  `SetObjectActive` and `DestroyObject` drive it for matching bodies.
- A body that leaves the follower set while `follower_clips_initialized` is set
  now restores its idle clip and clears follower navigation instead of
  continuing to loop the walk/run clip.
- `SetPlaceableActionResult` now covers the StateCnt_Door transitions used by
  this script: action 3 Closed_Locked -> Closed_Unlocked, action 1
  Closed_Unlocked -> Open, action 2 Open -> Closed_Unlocked.

## Verification

- Trigger test at `bhn100tr_start` (save at `(-52.5, 9.8)`, strafing into the
  volume): `trigger entered: bhn100tr_start`, Gilmore conversation starts,
  `script: DestroyObject bhn100tr_start`, `trigger_core` receives type 8. Both
  same-tag gates are disabled, so the main hall cannot re-trigger root 23.
- Root-23 opening talk in kitchen storage (`--plot A56e... 6`,
  `--opening-talk bhn100cr_gilmore`): dialog lines 23–27 and cut `26464_m`,
  then `BHN_GILMORE_LEAVES_PARTY`, `door bhn000ip_door_pantry action=1
  state=2 open=1 locked=0`, `script: SetObjectActive bhn100cr_gilmore=0`.
- `ctest --test-dir native/build --output-on-failure`: 51/51 passing (queue test
  includes a destroy request).
