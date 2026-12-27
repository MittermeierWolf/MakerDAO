# Reverse-engineering — rat idle clip and larder flags (phase 96)

- `apr_base.gda` row 37 (`Rat, Large`) model `c_rata`; `c_rat.anb`/animation
  files exist with `c_rat.pause.ani` as the ambient pause clip. Fallback
  `mh_m.p.ani` retargeted onto rat skeleton root nodes produced the vertical
  pose; model-derived pause lookup fixes it.
- Current `QuickSave_1` (19:23): `bhn100pt_cook` (`A56E106980F44CBDA8E24F9696EDB6B8`)
  stored words `(128, 0, 0, 0)` = plot flag 7; saved rats (`bhn100cr_rat_giant_*`)
  have `group 1`, `team 1/25`, `health 0`, `max_health 0`, `active False`,
  while the template supplies `GroupId 1`, `TeamId 1`, health 1/1. Saved
  creature active=False is not "dead"; health is the liveness source.
- `bhn000ip_door_pantry` current saved placeable state 0 (Closed_Unlocked);
  E opens it, removes collision, and `bhn000ip_door_pantry.ncs` runs 729
  instructions to `retn` with no routine-145 error.
