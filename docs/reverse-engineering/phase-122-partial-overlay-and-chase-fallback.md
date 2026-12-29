# Reverse-engineering — partial-channel overlay clips (phase 122)

Observed from the retail install (read-only):

| Resource | Container/entry | Size | SHA-256 |
|---|---|---|---|
| `mh_o.rct_odmg_v1.ani` | `packages/core/data/anims.erf` / `mh_o.rct_odmg_v1.ani` | 19898 | `981bbf92cab3f1ba9c2868d7278552952f72667854e56f98e1a0cda2a1bddac7` |

- The hit reaction clip is from the appearance overlay tree (`bdmg`) and has
  45 channels, but only for head/face bones and `chest1`/`chest2` rotations
  (brow, cheek, eyeblink, eyelid, jaw, lips, head, headbase, neck, neck1,
  mouth, sneer, undereye, chest1, chest2). It has no leg/arm/finger/spine
  channels and is not flagged additive.
- The engine treats this as an overlay on the current locomotion pose
  (DAODecomp `CCreature::PlayMissEvadeReaction` / animation tree overlay
  records use separate `*Overlay.anb` layers), so unanimated bones must keep
  the locomotion pose rather than bind pose.
- Viewer implementation: `sample_overlay_poses_into` copies a sampled base
  pose and applies only the overlay's mapped channels (rotation replaces,
  translation offsets add); `PlayerBody` and `ActorBody` advance the base
  locomotion clip alongside the overlay while it is active.

Chase fallback facts:

- `HostileChaseState` now tracks `stuck_timer` and `direct_fallback`; when the
  nav path is absent or movement is blocked for 0.75 s it toggles direct
  steering with the physics-ray obstruction check, then retries nav planning.
  This is viewer-side robustness because the shipped nav grid can leave a
  player standing in a non-walkable/off-grid pocket or route waypoint stuck.
