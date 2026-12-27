# Phase 86 — Persist trigger active state in saves

## Problem

After talking to the Highever kitchen cook and saving, walking near the cook
again auto-played `bhn100cr_cook:line70` (strref 25340, "Why are you talking to
me, young man? ..."). The cut should only be selected through the cook's
dialogue (clicking her) after the initial talk, and only while the
kitchen-storage rat quest is unresolved.

## Behaviour

- Trigger talk scripts generated from `gen00tr_talk.ncs` call
  `SetObjectActive(OBJECT_SELF, 0, 0, 0)` (routine 140) after `UT_Talk` when the
  template variable `TRIG_TALK_REPEAT` is `0`; when it is `1` they leave the
  trigger active. `bhn100tr_cook_init` has `TRIG_TALK_REPEAT = 0`.
- A disabled trigger therefore stays disabled in the area and in saves. The
  trigger loop now skips objects whose `active` flag is false, and a one-shot
  talk trigger is disabled after the conversation starts.
- `SavegameAreaTriggers` (16012) rows are parsed, written and patched. The port
  records every area trigger object (`tag`, template resref, position,
  orientation, object id, `SavegameObjectActive` 16201, event script, trigger
  type), restores saved `active` flags onto the area trigger objects on load,
  and updates the active byte of existing base-save trigger rows.
- When loading a save, triggers the hero already stands inside are part of the
  initial trigger set rather than a fresh enter (`loadingFromSave` suppresses
  area events); this also prevents an immediate re-fire when the save was made
  inside the trigger volume.
- The dialogue actor itself stays usable: RMB-clicking the cook still starts
  her dialogue, where the line conditions select line 70 only before the rat
  quest is resolved.

## Save-model changes

- New `SavedTrigger` in the Python oracle and `dao::content::SavedTrigger` in
  C++; `SavedArea.triggers` keeps the parsed rows in order.
- The area schema gained the trigger template (index 14; player templates shift
  by one) with fields: ObjectID 5, Tag 14, Position 10, Orientation 13,
  TemplateResRef 14, Active 0, EventScript 14, TriggerType 5.
- `write_save` rebuilds a from-scratch save when trigger state changed and the
  base save has no trigger rows or a different row count; otherwise it patches
  the active byte in place.
- Canonical lines gain `TRIGGER\t<tag>\t<template>\tpos\torient\tid\tactive\tevent\ttype`.
  Existing trigger-free fixtures only change because of the schema template
  addition; new digests were updated in both tests.

## Verification

- Python: `.venv/bin/pytest -q tests/test_savegame.py`: 17 passed, including
  `test_triggers_round_trip_and_patch` (round-trip, canonical line, active
  toggle patch, from-scratch fallback through `write_save`).
- Native: `./native/build/dao-savegame-tests`: `savegame tests passed`,
  including `test_triggers_round_trip_and_patch` with byte-identical Python/C++
  output.
- Real-save check: the user's post-conversation retail save
  (`QuickSave_1/savegame.das`, SHA-256 `154b68b4...60c9`) carries
  `bhn100tr_cook_init` with `Active = false`. Loading it in `dao-area-view` at
  `--at -60.5 33.0 --yaw -1.5707963 --interactive --walk` logs
  `save: applied 43/43 saved triggers to area rows` and walking west into the
  kitchen produces no trigger talk and no line-70 cut. `AutoSave_1` (before
  the conversation) has the trigger active and would fire.
- Reproduced the bug first on a crafted copy of `follower_save.das` with plot
  flag 3 set: walking into the kitchen fired
  `trigger talk: bhn100tr_cook_init ... line 70`, logged
  `trigger talk: bhn100tr_cook_init disabled (repeat 0)`, and `--save-out`
  wrote 46 triggers with `bhn100tr_cook_init active=false`. Reloading that
  save and walking the same route logged
  `save: applied 46/46 saved triggers to area rows` and did not fire the cut.
- Full suite: see `PROJECT_STATE.md`.

## Limits

- Port saves written before this phase may carry stale active bytes (if based
  on a retail save) or no trigger rows at all; re-save after the fix or use a
  save that already records the trigger state. Real retail saves already carry
  the flag correctly.
- The standalone script VM still treats routine 140 as void in the generic
  trigger path; the viewer trigger-talk host applies the same rule directly.
