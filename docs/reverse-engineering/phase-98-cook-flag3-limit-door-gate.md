# Reverse-engineering — cook plot flag semantics and interactive creature budget (phase 98)

- `plt_bhn100pt_cook.plo` flag table:
  0 `BHN_COOK_STORY_TOLD`, 1 `BHN_COOK_INCREMENT_IMPATIENCE_1`,
  2 `BHN_COOK_DOG_PLOT_DONE` (ends plot), 3 `BHN_COOK_DOG_PLOT_GIVEN`,
  4 `BHN_COOK_COWED`, 5 `BHN_COOK_RAT_FIGHT_BEGINS`,
  6 `BHN_COOK_RATS_KILLED`, 7 `BHN_COOK_DESTINATION_COOK`.
  `bhn100cr_cook.dlg` agreement response line 227 sets flag 3; line 208 sets
  flag 4; root line 68 is conditioned on flag 4. QuickSave_1 stored words
  `(128,0,0,0)` is flag 7 only, unrelated to agreement.
- `bhn100ar_castle_cousland.are`: 18 `bhn100cr_rat_giant_*` creatures among 58
  total placed creatures. `options.limit` defaults to 40 and was applied in
  interactive mode, binding only the first 40 bodies while all 58 remained in
  `ctx.area.objects` (hence invisible but hostile rats). Interactive mode now
  uses unlimited binding unless `--limit` is explicit.
- Pantry door: ARE initial_state 0 (closed), saved state 0, clips open/close
  length 0.7 s. Dog auto-start requires cook flag 3 and the pantry door
  `open && !moving`; E opens the door before the cutscene gate can pass.
