# Reverse-engineering — Portrait Expression animation (phase 164)

- DAODecomp `GUI/GUIPaperdoll.cpp`:
  - `GetPortraitExpressionMax` returns `0.13333334f`;
  - slider entry id 57 calls `SetPortraitExpression` / `GetPortraitExpression`,
    reading/writing `PortraitProperties::expressionTime` (float +0x7C);
  - saved at `SavegamePlayerPortraitExpression` (16335).
- `GUI/PortraitRenderer.cpp` `RefreshClone`/`Render` plays animation id `0x2a5`
  for male / `0x2a6` for female, looping; `SetAnimationTimeById(animId,
  expressionTime)` scrubs that animation time. Portrait camera is separately
  controlled by pitch/yaw/distance/offset/background sliders.
- `anim_base.gda` rows:
  - id 677 (`0x2a5`) = "Portrait Expression - Male", anim tree
    `portrait_exp_m`;
  - id 678 (`0x2a6`) = "Portrait Expression - Female", anim tree
    `portrait_exp_f`.
- `humanoid.anb` node mapping: `portrait_exp_m -> default.hm_exp.ani`,
  `portrait_exp_f -> default.hf_exp.ani` (only these two expression nodes exist;
  all races use the gender clip).
- `default.hm_exp.ani`: 16330 bytes, length 0.1333329975605011 s, 151 channels
  (brow/cheek/eye/eyelid/lip/head/chest rotations and translations, etc.);
  `default.hf_exp.ani`: 16382 bytes, length 0.1333329975605011 s, 148 channels.
  Sampled with the normal skeleton clip pipeline (bind_channel_nodes ->
  sample_poses_into -> node_world_poses_into -> skin_matrices_into) into the
  software rasteriser palette.
