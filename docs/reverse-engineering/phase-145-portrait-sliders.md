# Reverse-engineering — Portrait sliders and defaults (phase 145)

Facts extracted from DAODecomp (`594ba3be1a8c93af7f4a84696b7559d992bb3d23`),
`src/GUI/GUICharGen.cpp` (slider group strrefs, lines 1594–1690 / 1903–1912),
`src/GUI/GUIPaperdoll.cpp` (BuildSliderEntries 3273–3395, Portrait getters/setters),
and the shipped `portraits.gda` parsed from `packages/core/data/2da.erf`
(5126 stored bytes; row "Default" = row 1: label 10008=-7.5, 10009=23.5,
10010=0.675, 10011=0.038, 10012=0.007, 10013=1, 10014=0.0).

- TLK strrefs 0x5b7a3..0x5b7e6 are the 10 appearance group names and their slider
  labels (Preset, Skin, Skin Complexion, Skin Tone, ..., Neck / Ears,
  Portrait: Look Up / Down, Turn Left / Right, Camera Distance, Move Left / Right,
  Move Up / Down, Background, Expression; Voice).
- Portrait sliders (ids 50–57):
  - 50 pitch: -30..30 deg floats (stored `PortraitProperties.pitch`)
  - 51 yaw: -45..45 deg floats (`yaw`)
  - 52 camera distance: 0.5..0.72 (`distance`)
  - 53 move left/right: -0.036..0.036 (`horizontalOffset`)
  - 54 move up/down: -0.02..0.1 (`verticalOffset`)
  - 56 background: 1..20 integer (`portraitTint`)
  - 57 expression: 0..0.13333334 (`expressionTime`)
- `GetPortraitExpressionMax()` returns 0.13333334f.
- `GUICharGen::HandleMessage(CharGenStartAppearanceSceneMessage)` initializes
  `PortraitProperties` from the table row named `default` (row 1 in the shipped
  2DA; pitch/yaw/distance/vertical/horizontal/tint/expressionTime as above).
- `GUIPaperdoll` writes/reads pitch/yaw/distance/offsets/tint/expression to
  `SavegamePlayerPortrait*` save fields (labels were observed in the decomp
  setter/reader code; not yet mapped in our port save model).
- Unknown: how `PortraitScene`'s `Tint` attribute (1..20) maps to an actual
  backdrop colour/texture; the port uses a provisional muted palette and
  documents the gap.
