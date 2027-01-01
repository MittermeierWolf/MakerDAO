# Reverse-engineering — chargen camera presets, portrait bust, slider row (phase 169)

From DAODecomp (HEAD `594ba3be1a8c93af7f4a84696b7559d992bb3d23`):

- `GUI/GUIPaperdollScene.cpp` camera presets:
  - constants: `kCameraAnglePitch = -10°`, `kCameraAngleYaw = 180°`,
    `kCameraFovChargen = 45°`, `kCameraSubjectHeight = 1.9`,
    `kCameraFitMargin = 1.1`, `kCameraHeadDistance = 0.65`,
    `kCameraHeadHeightOffset = -0.05`, `kCameraHeadSideOffset = -0.19`,
    `kCameraBodyShiftScale = -0.7`.
  - `SetCameraPreset(0)`: full-body chargen model view; camera distance computed
    from subject height/fit margin and body-shift offset.
  - `SetCameraPreset(1)`: head/bust preset; target follows `HeadTransform`
    pivot with head distance 0.65, height offset -0.05, side offset -0.19 (when
    `paperdollMode == 1`), FOV 45°, pitch -10°, yaw 180°.
  - camera blends between presets (`cameraBlendActive`), `UpdateCamera` uses
    `FromYawPitchRoll(yaw, pitch, 0)` orientation and places the eye along the
    character orientation axis.
- `__Packages/AppearanceSoundSetScene.as` (extracted SWF/AS source):
  - `StartScene` (entering Appearance and Voice scene): sends
    `SetCameraPreset 1` -> zoomed bust/face camera.
  - `SkipScene` / `Previous` path sends `SetCameraPreset 0` -> full-body camera.
  - Therefore the live 3D preview zooms to face/shoulders on all Appearance
    slider groups and restores full-body on Race/Gender.
- Slider row visual (retail `character_creation_original1.jpeg`):
  - small outward triangle arrows at both track ends, thin unfilled track,
    cream/gold diamond handle, attribute name to the right of the right arrow,
    no numeric readout and no filled bar.
- Chargen portrait (retail `character_creation_original1.jpeg`): circular
  medallion shows the character's head plus neck/shoulders/upper-body armor
  against a flat grey background (a bust, not a head-only crop); our
  `render_head_portrait` now draws the full body with expression palette and
  frames ~0.8 m around the head for chargen only.
- Stage (retail `character_creation_original2.jpeg`): full-body character
  stands right-of-center foreground, large (~90-95% stage height), with a
  dark fluted column + rectangular plinth/step in the left third, stone-block
  wall and horizontal ledge behind, flagstone floor receding toward the ledge.
  Our backdrop uses the shipped `char_stage`/`oth999d` `hro_partypkr_arch` and
  `hro_partypkr_floor`; aiming 0.78 m right of the `char_player` waypoint puts
  the column/plinth left third while the preview character is offset 0.17 frame
  width to the right and fits 1.02.
