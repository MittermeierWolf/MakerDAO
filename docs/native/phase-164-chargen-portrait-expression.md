# Phase 164 — Portrait Expression slider drives real FaceFX/ANI expression clip

## What changed

- Added `load_portrait_expression_clip(manager, female, Animation&)` and
  `clip_skin_palette(skeleton, animation, time)` in
  `viewer/player.hpp/.cpp`:
  - male loads `default.hm_exp.ani`, female loads `default.hf_exp.ani` (the
    `anim_base.gda` rows 0x2a5/0x2a6 -> `portrait_exp_m`/`portrait_exp_f` ->
    `humanoid.anb` clip chain used by retail `PortraitRenderer`).
  - `clip_skin_palette` binds channels to the body skeleton, samples local poses
    at the requested time, computes world node poses and converts the skin
    matrices to the `Mat4` palette layout used by the software rasteriser.
- `render_head_portrait` gained an optional `const std::vector<Mat4>* palette`
  argument:
  - when supplied, head bounds and the face/eye forward vector are computed
    from linearly skinned (posed) vertices instead of bind-pose vertices;
  - each head DrawItem carries the palette so `SoftwareBackend` skins the
    face/eyes/brows/lashes/hair into the expression pose before projection.
  - callers without a palette (HUD portraits) keep the existing bind-pose path.
- `dao-game` and `dao-chargen-shot` portrait updates now load the gender's
  expression clip, build a palette at `portrait_settings.expression`, and pass
  it to `render_head_portrait`. Portrait slider changes already invalidated the
  128px portrait key, so scrubbing Expression re-renders the circular portrait
  with the posed face; body/preview animation is unaffected because the portrait
  key is separate from the body key.
- `dao-chargen-shot` Portrait sequence now also drags the Expression slider to
  maximum and captures `appearance_portrait_expression` after
  `appearance_portrait_turned`.

## Verification

- Real-install `dao-chargen-shot` logged
  `portrait settings: ... expr=0.133`; the portrait crop at expression 0 vs
  0.1333 differs in 6,202 pixels (max channel delta 159).
- Vision checks: both endpoints show an intact, recognizable human male head;
  at 0.133 the head/brow/eye pose shifts to a different, slightly stern/focused
  expression with no mesh distortion, confirming the clip is applied (not just
  the camera/re-render).
- Clean build; `ctest --test-dir native/build` 56/56; `.venv/bin/pytest -q` 529
  passed / 20 skipped. Existing `appearance-portrait-sliders` test still covers
  the Expression 0..0.1333 range/step and value setting.

## Notes / still open

- The expression clip is only 0.1333 s long (as in retail `GetPortraitExpressionMax`),
  so changes are subtle; this matches the shipped slider range.
- Only the circular portrait uses the expression palette; the live full-body
  preview continues to animate the standing idle clip. HUD/cutscene facial
  expressions are separate systems (cutscenes already apply FaceFX cue sets).
