# Reverse-engineering — chargen `char_stage` backdrop (phase 167)

- DAODecomp `GUI/SharedCharacterStage.cpp`: `s_defaultCharStageName =
  "char_stage"`, loaded via `SharedCharacterStage(name) : CCArea(name + L".are", ...)`.
- `GUI/GUIPaperdollScene.cpp`: `module->overrideArea` (the `char_stage` area) is
  activated and its `scene` is used as the paper-doll scene; `Setup()` adds
  `el_lr_new_day2` (`paperdoll_lightrig`) and `el_lp_outside_day`
  (`paperdoll_lightprobe`) to the offscreen scene. So the retail chargen
  background is the real area `char_stage.are` room, not a 2D plate.
- `char_stage.are` (`packages/core/data/designerareas.erf`):
  - `Layout = oth999d`
  - `WaypointList` contains `char_player` at area `(-2.62828, -3.13277,
    0.900991)` yaw 0.488692 rad.
  - `PlaceableList`/`CreatureList` empty (hence headless area render initially
    reported nothing to render).
- `oth999d_0.rml` (`packages/core/env/oth999d/oth999d.rim`):
  - room position `(-0.0108, -0.7669, 6.0188)`, identity orientation.
  - models: `oth999d_0_lc` (light hierarchy, no mesh), `oth999d_0_ll` (light
    hierarchy, no mesh), `hro_partypkr_arch` x3 at x -7.98 / 0.01 / 7.998,
    y -4.457, z -5.149, and `hro_partypkr_floor` at (0.01, 0.7669, -6.0188).
  - arch mesh `hro_partypkr_arch.msh` 880 verts / 1320 indices, bounds x ±4,
    y ±0.485, z 0.06..6.18; floor mesh `hro_partypkr_floor.msh` 468 verts /
    864 indices, bounds x ±12, y -8.76..7.23, z -0.89..12.13.
  - both use material `hro_party_pkr_master` (`static.mat`; diffuse
    `hro_party_pkr_d.dds` 512x1024, normal `hro_party_pkr_n.dds`, specular
    `hro_party_pkr_s.dds`), with baked lightmap atlases
    `oth999d_Room000.dds` (floor, suffix `_dm`), `oth999d_Room001.dds` /
    `oth999d_Room002.dds` (arches, suffix `_e3`) and room char lights
    `oth999d_0_lc` (3 static lights + no ambient) / `oth999d_0_ll` (2 level
    lights + nalt ambient 0.026,0.028,0.027).
- `el_lr_new_day2.mmh`: 6 `nplt` point lights with reach ~195–200:
  - domain 1 (character): `KEY_C` (1.25,1.10,1.0), `RIM_C` (0.52,0.54,0.84),
    `FILL_C` (0.60,0.40,0.30)
  - domain 2 (level): `KEY_L` (1.15,1.0,0.9), `RIM_L` (0.52,0.54,0.74),
    `FILL_L` (0.50,0.30,0.20)
- The software room renderer uses Static1's
  `lightmap_rgb + lightmap_alpha * realtime_lighting` formula; with the
  `char_stage` lightmaps + low ambient this sits near black for the preview
  plate, so the backdrop helper uses the room geometry/materials without the
  lightmap attenuation and applies the `el_lr_new_day2` domain-2 lights
  (scaled), a warm overhead sun key on horizontal surfaces, low ambient, then a
  1.35x/0.90-gamma exposure lift and soft radial vignette to reach the retail
  low-key look (wall mean ~25/18/15, floor ~27/21/14 in the 340x700 plate).
- Render-space conversion: area Z-up `(x,y,z)` -> render Y-up `(x,z,-y)`;
  `camera_build_projection(y_up=true, target=(waypoint.x, waypoint.z,
  -waypoint.y), yaw=pi, pitch=0.22, distance=5.4, world_up=(0,0,1),
  aspect=340/700, auto_far=60)` frames the column/wall behind the character and
  the flagstone floor under the feet.
