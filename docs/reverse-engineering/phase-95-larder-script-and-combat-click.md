# Reverse-engineering — GetCurrentScriptName / larder unblocking (phase 95)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `CVirtualMachineCommands::GETCURRENTSCRIPTNAME` (0x00654D40, routine 145)
  pushes `scripts[nestingLevel].name`; `GETCURRENTSCRIPTRESOURCE` (0x00654D70,
  routine 308) appends `.ncs`. The viewer's `bhn000ip_door_pantry.ncs` call
  at offset 5767 now returns `bhn000ip_door_pantry` and the script reaches
  `retn`.
- `bhn100pt_cook.ncs` references waypoints `bhn100wp_servantf`,
  `bhn100wp_servantm`, `bhn100wp_cook_post`, servant templates
  `bhn100cr_kitchen_servant_f/m` and `bhn000ip_door_pantry`; flag 2 stopped at
  `SetCreatureGoreLevel` (720), flag 3 at `SetPlotGiver` (751), flag 5 in
  `gen00pt_party`/`genpt_dog_main` at `GetPartyPoolList` (395) and `ShowPopup`
  (323). Flag 4 is the cook agreement line action (`bhn100cr_cook.dlg` line 208,
  action plot `bhn100pt_cook` flag 4); its plot script completed before the
  host hook could move servants, so the viewer now applies that flag directly.
- Existing hughever waypoint data: `bhn100wp_servantf (-69.56,30.56,3.00)`,
  `bhn100wp_servantm (-70.98,27.07,3.01)`, `bhn100wp_cook_post
  (-65.81,34.02,3.02)`; dog placement `gen00fl_dog (-71.60,43.65,3.00)`;
  Cook dialogue line 208 (`strref 25446`) action plot flag 4, line 227 flag 3,
  line 162 flag 0, line 187 flag 2.
- QuickSave_1 has dog already present in `party_followers` (the dog follower is
  `gen00fl_dog`), so auto-start of the sniff conversation is guarded on the dog
  not being a follower.

## Host behaviour (viewer modelling)

- Left-click on a hostile creature issues an attack order; outside 1.8 m the
  walking capsule approaches the target directly (static collision only).
- On cook flag 4, servants path via `find_path` to their waypoints at 1.2 m/s;
  arrival/animation completion and command queue semantics remain simplified.
- Dog sniff auto-start uses a 7.5 m proximity to the placed dog while flag 4 is
  set, because the original `bhn100tr_dog_init.utt` trigger is not present in
  the base ARE trigger rows (area script fetches it by tag at load).

## Verifiable checks

- Door use log has no routine 145 error; `ctest` 50/50; script VM pytest
  27 passed/3 skipped; flags 2, 3, 4 and 5 plot runs reach `retn` for
  `bhn100pt_cook`.
