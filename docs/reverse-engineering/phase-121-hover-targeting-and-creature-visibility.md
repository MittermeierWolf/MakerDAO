# Reverse-engineering — creature picking space and ARE active visibility (phase 121)

Viewer-side facts and coordinate conventions used by the fix (no new decomp
function bodies):

- Area objects store placement in Z-up area coordinates `(x, y, z)`; the
  renderer uses `(x_render, y_render, z_render) = (x_area, z_area, -y_area)`.
  The hover ray origin/direction in `interactive_loop.hpp` are converted to
  area coordinates before AABB tests, so geometric pick boxes must be area
  space too.
- `ActorBody` keeps the bind-pose local AABB in
  `geometry.actor_bounds.back()` (model space, Y-up mesh coordinates). The
  body's `world` matrix maps mesh to render space; a corner `(wx, wy, wz)`
  converts back to area space as `(wx, wy, -wz)` before growing the pick
  AABB.
- `apr_base` 10038/10039 heights (parsed earlier as `Appearance::height_male/
  female`) supply the fallback pick height for creatures without a live body.
- ARE/save creature rows carry an `Active` flag; the larder rats are placed
  `Active=0` and activated by script `SetObjectActive`. Initial binding now
  mirrors that flag into `ActorBody::actor_active` for non-cut actors.
- Dead/inactive creatures are excluded from hover picking by the same active
  and health checks used by `is_hostile_object`, so hostile glow/hover names
  only ever describe the live, hostile creature actually being attacked or
  attacked by.
