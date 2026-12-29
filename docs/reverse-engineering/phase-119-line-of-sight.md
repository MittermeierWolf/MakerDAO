# Reverse-engineering — line-of-sight and perception gating (phase 119)

DAODecomp facts (commit `594ba3be`):

- `Combat::LineOfSight(CCObject* source, CCObject* target, unsigned int
  ignoreId, const Math::Vector4f* from)` exists at `0x0067C750` and
  `Combat::LineOfSightToPoint` at `0x0067C700` (`include/Combat.h`). The engine
  uses it for combat targeting; the viewer approximates it with Jolt physics
  raycasts through the area/placeable collision world rather than the
  engine's graphics/occlusion query code.
- `apr_base.gda` height columns `10038`/`10039` (male/female) feed
  `CAppearance::SizeFromAprBase`; the viewer already parsed them into
  `Appearance::height_male`/`height_female` and now uses them for hostile and
  follower eye heights.

Viewer choices (provisional):

- Eye point = feet + `clamp(height * 0.75, 0.25, 1.5)`; the controlled target
  point uses `player_z + 0.9`. A ray of length `distance - 0.25` must avoid all
  collision hits to count as clear.
- Line of sight gates aggro acquisition (not continued chase), hostile melee
  attacks, party stance acquisition, controlled swings and follower target
  selection. There is no room/portal graph, stealth check, hearing, or
  last-known-position navigation yet.
- Git history and docs have no direct evidence for the exact engine eye
  heights or aggro LOS call order in the decompiled subset, so these values
  are explicitly viewer-side approximations.
