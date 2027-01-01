# Reverse-engineering — save portrait fields (phase 146)

Facts from DAODecomp (`594ba3be1a8c93af7f4a84696b7559d992bb3d23`) and the shipped
portable sample save `native/build/scratch/portable_test/Characters/Aedan/Saves/
Slot_2/savegame.das`:

- `include/Gff4/FieldIds.h`:
  - 16332 `SavegamePlayerPortraitPitch`
  - 16333 `SavegamePlayerPortraitYaw`
  - 16334 `SavegamePlayerPortraitTint`
  - 16335 `SavegamePlayerPortraitExpression`
  - 16336 `SavegamePlayerPortraitDistance`
  - 16337 `SavegamePlayerPortraitPositionH`
  - 16338 `SavegamePlayerPortraitPositionV`
- The sampled save's `SavegamePlayerChar` (16208) carries 16332..16338 as float32
  fields with values -7.5, 23.5, 1.0, 0.0, 0.675000011920929,
  0.007000000216066837, 0.03799999877810478 (the shipped `portraits.gda` default
  row; pitch/yaw/tint/expression/distance/h/v order).
- DAODecomp uses: `GUIPaperdoll.cpp` lines 926–960 (copy portrait props into the
  player-character struct), `Game/CCCreature.cpp` lines 6991–7043 and 8282–8286
  (read/write the same labels around `PortraitProperties`).
- Our writer stores the same seven float32 fields on the player-character struct
  in fresh saves; `SavedPortrait::is_default()` matches the shipped values and
  suppresses a `PLAYERPORTRAIT` canonical line for unchanged defaults.
