# Phase 42 — Port state and decision on the physics engine

This document closes two questions at once: **where the port stands today** (with
numbers measured on this machine) and **what to do about physics** — rewrite it, as is
being done, or use a ready-made engine (Jolt/PhysX).

A project rule that still holds: every statement below is a measured fact or a
marked inference. No "should be".

---

## 1. Where the port stands

### What already works end to end

```
dao-game  →  real menu (startmenu2.gfx) → choose origin → area loaded
          →  free and on-foot camera (nav + collision) → talk (T) → choose reply (1-9)
          →  use doors/placeables (E) or enter triggers → DoAreaTransition reloads destination at waypoint
```

| Step | State | How it was verified |
| --- | --- | --- |
| Initial menu | real, six rows from the `.gfx`, keyboard focus, `Load Game` grayed out without a save | `native/build/menu/title.png` + `dao-game --shot` |
| Choose origin | six origins, each with its area | `dao-game --activate --pick N --dry-run` |
| Load area | 57 creatures in `bhn100ar_castle_cousland` (56 with geometry, 1 protected payload skipped) | `dao-area-view` output |
| Bodies/actors | body assembled from parts of the right race/gender, 399,404 vertices / 511,273 triangles in the whole area | render + per-part z measurements |
| Walk | nav decides what is walkable; the Jolt `CharacterVirtual` capsule resolves each step (walls, ramps, floor); `--walk`/`F` toggles | `--interactive` (`DAO_WALK_DEBUG=1` prints the physics world), `BLOCKED` counter |
| Doors / walls | `E` or left click uses a door within 3.5 m (open removes its collider); walls get visible-mesh colliders in addition to `.phy`; Jolt slides along obstacles and keeps facing the requested direction | `DAO_SIM_INPUT`, `DAO_WALK_DEBUG=1`, `DAO_COLLISION_DEBUG=1` (phases 42.22/42.23) |
| Door animation | real `ip_door.*.ani` / `ip_dbldoor.*.ani` clips selected through the template's `PRB_door.anb` / `PRB_door_dbl.anb` blend tree, sampled per leaf around its hinge | mid-open/fully-open renders + `DAO_AREA_DEBUG=1` |
| Door geometry / rules / hover | `.mmh` per-submesh `trsl`/`rota` applied to props/rooms (fixes V-instead-of-inverse-U and the courtyard static double door); `Useable` + ARE `InitialState` (0 closed unlocked, 1 closed locked, 2 open) distinguish openable/locked/open/non-interactive; textured blue-violet hover glow limited by a Jolt mouse-ray occlusion test | renders, `DAO_SIM_INPUT`, `DAO_MOUSE`, `physics_world_tests` raycast (phases 42.24/42.25) |
| Lighting / fire | second UV channel + RML `LMAT` `EnvModelLightmapAtlasList` (`3326`) sampled into per-vertex lightmap colours (`Vertex::lr/lg/lb`), applied in software and Vulkan; `fxe_*` `nemt` emitters parsed with count/lifetime/size/spawn/sheet/rotation/curves and drawn as bottom-anchored additive particles using the original flipbook textures | software + Vulkan offscreen renders, lightmap coverage scan, `ctest` 39/39, `pytest` 432, `compare_model.py` 0 failures (phase 42.26/42.27) |
| Sky / sunbeams | ARL `EnvAreaSkydomeModel` `sb_day` dome drawn first with depth test off from ARL sky/sun colours; `fxe_sunbeam_s_p` sun/beam/dust emitters drawn as luminance-tinted additive oriented beam cards | software + Vulkan upward-hall renders, `DAO_NO_SKY`/`DAO_FX_FILTER` diagnostics (phase 42.27) |
| Fog / alpha sprites | `VolTexBlend` (`fx_smoke_vol_blend`, `fxe_swampcloud_p`) drawn as one-cloud alpha cards with depth-tested source-over blending in software and Vulkan (new depth-on alpha pipeline; shader outputs texel alpha x colour alpha) | software + Vulkan courtyard renders with `DAO_FX_FILTER=fxe_swampcloud_p`, `ctest` 39/39, `pytest` 432 (phase 42.28) |
| NPC ambient idles | `ambient_anim_patterns.gda` patterns and `anim_base.gda` ids mapped; deterministic per-tag selection among `cs_crowd.idle01` (hands behind back), `crbck01` (arms crossed), `cridl01` (arms at sides) | clip pose renders, compile/tests (phase 42.28) |
| Light anchoring | emitter cards are bottom-anchored (not centred) and use unflipped V so hanging-lamp flames sit in their fixtures instead of below them | render at eye `-33.8 3.5 0.9`, `ctest` 39/39, `pytest` 432 (phase 42.28) |
| Camera collision | walk eye ray-casts from the player's head to the desired orbit eye in Jolt and pulls in before walls/floor/roof, with floor-height cap; fly camera unchanged | `DAO_CAM_DEBUG=1` wall/yaw probes, pitch -1.2 floor probe, `ctest` 39/39, `pytest` 432 (phase 42.27) |
| Talk | `T` opens, `Space` advances, `1`-`9` choose a reply, `Esc` closes | `dao: bhn100cr_guard_guard4: …` in the terminal |
| Area transition | placeable/door USE (`E`) runs its `EventScript` (event 14, creator hero, self object), triggers fire on polygon entry; a `DoAreaTransition` result reloads the destination area at the named waypoint in both `dao-area-view` (one reused SDL/Vulkan window) and `dao-game` (loading screen per area). `--waypoint <tag>` spawns at the ARE waypoint; `--use <tag>` runs a USE script headlessly | `den360ip_to_alienage` (`placeable_core`, 366 instructions) → `den300ar_elven_alienage @ den300wp_from_compound` `(9.717, 71.702)`; `den360ip_to_map` (world-map exit) → `wmw_den_alienage_ne` `(98.314, 117.022)`, 308 instructions; hashes in `docs/reverse-engineering/phase-43-area-transitions.md` (phases 42.30/42.33) |
| Debug noclip | `--debug` unlocks `N`: character flies through objects along the look vector (W/S + pitch, A/D strafe, Space/Q up/down), ignores Jolt/nav/camera collision, `E` still uses; `--debug-noclip` starts active. Normal play has no noclip key or HUD hint | dummy interactive runs: `--debug-noclip` moves (`travelled 0.40 m blocked 0`), simulated `N` toggles `debug noclip: on/off`; `ctest` 39/39 (phase 42.31) |
| Window / door physics stability | standalone `dao-area-view` creates one SDL window per process and reuses it across areas; Vulkan backend is destroyed before SDL teardown; rebuilding the Jolt walk world clears `door.collision_bodies` before reattaching colliders | real Wayland Vulkan + MangoHud transition exits 0; noclip-off-then-door-open crash reproduction (exit 139) now exits 0; `den350ar_slaver_apartments` door at `(16.6, 24.2)` and `den360ar_slaver_compound` door at `(2.5, 12.9)` (phases 42.32/42.34/42.35) |
| HUD | geometry in screen space, blending, TTF font via FreeType | 1920×1080 checked by image |
| GPU render | Vulkan headless (`--backend vulkan --offscreen`) and window (`--present`) | captured frame + `--present` |

### Measured costs (not estimated)

- Software, 1920×1080, 40 creatures: **19.6 ms/frame** = `draw` 2.8 ms + `resolve`
  15.9 ms. The software backend's `resolve` **is** the rasterization; that is what explains
  "5% with an empty camera, 70% with a model in front".
- `--present` (Vulkan): vsync sets the pace, no readback, low utilization.
  1920×1080 full castle after phase 42.20 (geometry in `DEVICE_LOCAL` memory):
  frame 8.40 ms / ~119 fps on the 120 Hz display, `submit+wait` 0.87 ms
  (previously 21.18 ms / 47 fps with ~15 ms GPU wait).
- Menu: 1024×768 surface scaled by SDL to the window (the movie is 4:3).

### Tests (current state)

- `ctest --test-dir native/build` → **39/39**.
- `.venv/bin/pytest` → **438**.
- Python↔C++ parity of the script VM: 253/253 scripts.

### Known gaps (order of importance)

1. **Area transitions load, but world-map travel and plot-gated triggers are not yet
   complete.** `DoAreaTransition` now switches the loaded area at the requested
   waypoint (phase 42.30; placeable USE scripts carry `PLC_AT_DEST_AREA_TAG` /
   `PLC_AT_DEST_TAG`, and the VM has the self/stack fixes to run them).
   `den360ip_to_alienage` reaches `placeable_core`'s exit waypoint
   `den300wp_from_compound` (phase 42.33). `den360ip_to_map` is a world-map exit
   (`SetLoadHint("world_map")`, `PLC_AT_WORLD_MAP_ACTIVE_1 = wml_den_warehouse`)
   and currently falls back to loading `den300ar_elven_alienage @ wmw_den_alienage_ne`
   directly. Still open: `"world_map"` destination travel, plot-table gating
   (`GetPlotEntryName`, 665), persistent world state across areas, and normal door
   `EventScript`s that stop at unimplemented `GetCurrentScriptName` (145) even though
   the door opens.
2. **The VM does not forward events** (`HandleEvent`, 121): without per-object
   script registration, what the handler would do does not happen.
3. **The player has a body but is not yet a full party member.** Phase 42.12
   spawns the origin's `player_placeholder_*` creature as the walking capsule's
   visible mesh (standing idle clip, no locomotion clip; no chargen, inventory
   or multi-member party state).
4. **Physics is Jolt behind `dao::physics::World`** (see §4): the area's static
   collision, the walking `CharacterVirtual` and the creatures' compound bodies
   read from `.phy` are live; the shell walks on the capsule since phase 42.8.
   Still missing: gameplay/script reaction to physics.
5. Hair (`.mop`), pale hands, full material semantics.
6. **Render headroom (noted for later).** Full castle interactive at 1920×1080 reaches
   ~90–100 fps while reporting ~40% GPU / ~15% CPU on the RTX 4060; the frame still
   submits ~5.8M static triangles and hundreds of batches with no frame-level
   room/prop culling. Treat culling/batching as a later optimization, not a
   correctness issue.

---

## 2. What the game's physics really is (facts already recorded)

None of this is our choice — it is the game's format:

| Data | Where | Format | Doc |
| --- | --- | --- | --- |
| Model/hierarchy collision shapes | `.phy` | GFF4 `PHY V0.1`, with **`NXS`/`MESH`** chunks (PhysX cooked mesh) | phase 38 + `dao_port/phy_scene.py` |
| Per-object physics scene | `.opf` | shapes/actors/scene (spheres, boxes, capsules, convex hulls) | phase 38 + `dao_port/opf_scene.py` |
| Area static physics | `.arl` field `3745` | **`NXUSTREAM`** blob — PhysX 2.x serialization (`Ageia/PhysX 2.8`) | phase 38 |
| Walkable | `.arl` navigation grid | our own reader | phase 34 |

Hard consequence: **no modern PhysX reads this.** PhysX 3 already changed the
serialization format, and PhysX 5 does not open NxuStream 2.8. So:

> Reading the game's cooked data is our job, with whatever engine is chosen.
> What a ready-made engine solves is the **solver and the broadphase**, not the loading.

That changes the question: it is not "rewrite or use", it is "use a ready-made engine **and**
keep our readers".

---

## 3. Decision: use a ready-made engine, and which one

Comparison considering what the project needs (rigid bodies, convex hulls, static
mesh, character controller, multithreading, Linux, GPLv3-compatible, no mandatory
CUDA):

| Criterion | Our current code | **Jolt Physics** | NVIDIA PhysX 5 |
| --- | --- | --- | --- |
| License | ours (GPLv3) | **MIT** (compatible) | **BSD-3** (compatible) |
| Language/integration | already our C++20 | C++, CMake, no dependencies | C++, heavy CMake, more layers |
| GPU | no | no (CPU, multithreaded) | yes, via **CUDA** (out of scope: the user wants the GPU for rendering, not for NVIDIA-only simulation) |
| Character controller | per-step collision, ours | ready `CharacterVirtual` | ready `PxController` |
| Use in a shipped game | — | Horizon Forbidden West, Death Stranding 2 | many, Omniverse ecosystem |
| Adoption cost | — | low: 3 shape types + 1 controller | medium: initialization, PVD, world scale |
| Adherence to original DAO | — | does not need to match a version | **same**: matching PhysX 2.8 brings nothing, because we do not load its cooked scene |

**Decision: Jolt Physics**, with our `.phy`/`.opf`/`.arl` readers feeding the
scene. Reasons, in order:

1. What the game cooks is geometry (convex hulls and triangle mesh); Jolt eats both
   directly, without conversion to a proprietary format.
2. MIT eliminates any license doubt in a GPLv3 project and brings neither CUDA nor
   NVIDIA binaries into the product.
3. `CharacterVirtual` covers exactly what DAO did with the PhysX 2.8 controller
   (capsule, step offset, slope limit) — it is the "walking" that today is done by hand.
4. Multithreaded by design, which fits the project's requirement to explore
   modern hardware instead of imitating 2009's limits.

**PhysX 5 stays as a documented alternative**, not as a plan: it only becomes
meaningful if a need for GPU simulation or deformables appears. Its real
advantage (GPU) is not an advantage here — the measured bottleneck is rasterization, not physics.

Record: `THIRD_PARTY.md` only gains the Jolt row **when the code enters**, with
commit and version. A decision without code is not a dependency.

---

## 4. Integration plan (verifiable steps)

Each step is a commit with a test; none of them rewrites what already works before the
previous one is green.

1. **`dao-physics-probe` (read-only).** Loads the area's `.phy`/`.opf` and dumps the
   shapes to JSON (kind, dimensions, vertices) — comparison with the existing Python
   oracle. No engine. It serves to prove that the data comes out complete.
   **Done (phase 42.1):** `native/tools/dao-physics-probe.cpp` +
   `native/tools/compare_physics_probe.py`; digest parity in the 4 scenarios
   (`lak401d` full/`--no-static`/`--no-models` and `den510c` without `.opf`).
2. **Jolt behind one of our interfaces** (`dao::physics::World`), with a
   "null" backend and a Jolt backend. The game stays on the null backend; the build starts linking
   Jolt (row in `THIRD_PARTY.md` in this commit).
   **Done (phase 42.2):** Jolt vendored in `native/third_party/JoltPhysics/`
   (MIT, `188b780e`), backends `make_null_world()`/`make_jolt_world()`, hermetic
   test `dao-physics-world-tests` (box falling onto a box/mesh floor).
3. **Area static in Jolt.** ARL `NxuStream` (phase 38 already decodes the object
   table) → triangle mesh/convex hulls in Jolt; test: drop a box in
   `lak401d` and check that it rests on the **visual** floor (3.83 m), not the nav's 1.256 —
   that is the already recorded defect.
   **Done (phase 42.3):** the real static comes from the already validated `.opf` + `.phy`
   (not from `NxuStream`, redundant and not decoded) via `world_builder.cpp`;
   `dao-physics-drop` drops the box and it sleeps on the collision floor within <1 cm of the
   oracle's `height_at`. The "1.256 vs 3.83" was a ramp + two coordinate
   systems (consistent since phase 39.2).
4. **Character controller.** Replace the current per-step veto with
   `CharacterVirtual`, keeping the nav as the source of "is walkable"; test: climb a ramp,
   stop at a wall, do not cross an edge.
   **Engine done (phase 42.4):** `dao::physics::Character` (Z-up capsule) in the
   null/Jolt backends, ramp/wall/edge tests, and `dao-physics-walk` on the
   real static. **Navigation done (phase 42.5):** `dao-physics-walk --to`
   follows the `find_path` route with `CharacterVirtual`.
   **Shell done (phase 42.8):** `dao-area-view` dropped `WalkGate` for a
   `WalkBody` (`CharacterVirtual` over `read_area_collision`): interactive `--walk`
   builds the 5,190-body world lazily on the first step, `--walk-test` fans the
   capsule out over 16 headings (`nav`/`wall`/`fall`/`open`), and `--path` walks
   the nav route physically and reproduces `travelled 6.20 m refused 0 end 0.42 8.92`
   at the temple spawn. Falls back to the null backend when an area has no
   environment.
5. **Dynamic bodies per actor** (capsule + push), then props. Only then talk about
   "game physics".
   **Mechanism done (phase 42.6):** `CharacterVirtual` pushes dynamic bodies
   (`MOVING` layer); hermetic test + `dao-physics-walk --push` (standing capsule
   pushed 4.9 m in `lak401d`).
   **Real actors done (phase 42.7):** the creatures of an area are read from its
   body parts' `.phy` and added as dynamic **compound** bodies (`BodyShape::compound`,
   `add_actor_collision`): the `.phy` mirrors the model skeleton (`node` structs),
   shapes hang from bone nodes and their stored pose is relative to that bone's
   bind pose. Capsule convention measured against the meshes: long axis is the
   shape's local **+Z**, the position is one cap centre and `height` is the
   distance between the cap centres (not the PhysX Y-up/centred guess the plan
   started from). `dao-physics-actors` loads the 79 creatures of
   `urn200ar_ruined_temple` (`lak401d`): 1,437 shapes, 79 bodies, and the walking
   character pushes an ash wraith 0.83 m. Digest parity C++ × Python
   (`native/tools/compare_physics_actors.py`). `dao_core` builds with
   `-ffp-contract=off` so Jolt's `-mfma` cannot break that parity.
   **Props done (phase 42.9):** every ARE placeable (`.utp` → `Appearance` →
   `placeable_types.gda` → `.mmh`/`.phy`) resolves to boxes/spheres/capsules on
   its `GOB` node. `add_placeable_collision` adds them as static bodies by
   default (the game's placeables are immovable) or as dynamic compound bodies
   with `--dynamic`; `dao-physics-props` reports 64 placeables / 128 shapes in
   `urn200ar_ruined_temple` (digest `9d21c1e41e625345`, parity with
   `compare_physics_props.py`), and the low-friction 57.6 kg crate is pushed
   0.23 m by the character. `dao-area-view` now includes the 128 placeable
   colliders in its walking world (5,318 bodies), so the sealed temple door
   blocks the walk test instead of being walked through. Measuring the props
   also fixed the `.phy` box convention: **box `dimensions` are half extents**
   (a cabinet's Box10 is 0.611 × 0.285 × 1.381 against mesh half extents
   0.606 × 0.285 × 1.381); the old halving made every `.phy` box half size.
   **skinWidth reconciled (phase 42.10):** every `.opf` shape carries
   `<skinWidth>0.050000001</skinWidth>` (float32 0.05; one value across 28
   sampled `.opf` files, 18,888 shapes), the same number as Jolt's
   `cDefaultConvexRadius = 0.05f`. Jolt's convex radius rounds box corners
   inward while box faces still reach the half extent — measured with a box
   drop at `(0, 235)`: bottom `17.993414` against the floor `17.993` (no gap).
   `OpfShape`/`CollisionPrimitive` now expose `skin_width` (C++ and Python) and
   `BodyDesc::convex_radius` passes it to Jolt's `BoxShapeSettings`; `.phy`
   shapes carry no skin field and keep the 0.05 default.
6. **Gameplay reacts to the player's position (triggers).**
   **Done (phase 42.11):** the ARE trigger polygon (`Geometry` list, local XY
   relative to the placed trigger, Z = terrain height) is read in C++ and Python
   and hashed in the area-objects digest; `dao::world::read_trigger_volumes` /
   `trigger_contains` test the walking capsule against it (inverse quaternion,
   even-odd crossing) and `run_trigger_event` joins the ARE row to its `.utt`
   template and runs its `EventScript` in the VM with `trigger_enter` (event 8,
   recording `DoAreaTransition` requests). `dao-area-view --path 0.42 2.72 0 27`
   in `urn200ar_ruined_temple` crosses `gen00tr_talk` (168 instructions, halted
   retn) and `gentr_party_trigger` (72 instructions, halted retn); interactive
   walking fires and prints `trigger entered` on polygon entry. Tagless rows
   without a template (42/60 in the temple) are editor polygons with no script
   and are skipped. Python mirror: `src/dao_port/trigger_volume.py`,
   `tests/test_trigger_volume.py`; C++ `native/tests/trigger_volume_tests.cpp`.
   **ctest 39/39**, `pytest` 431.
7. **The player's creature body walks (phase 42.12).**
   **Done:** the origin's `player_placeholder_<race>_<gender>.utc` from
   `designercreatures.erf` is assembled with `assemble_body` (6 meshes, ~11.1k
   vertices) and posed with the standing `cs_crowd.idle01` clip, then drawn at
   the walking capsule's feet and turned toward movement. `dao-area-view
   --player <utc>` selects it and `dao-game` passes the origin's template
   (`human_m` for Human Noble/Mage, `elf_m` for Dalish/City Elf, `dwarf_m` for
   Dwarf Noble/Commoner). The mesh stays in model space and is uploaded once;
   the placement lives in the draw transform (no per-frame dynamic buffers).
   Interactive without `--at` now starts at the first placed creature (party
   spawn) instead of the swapped render-space centre. Still no chargen/
   locomotion clip or multi-member party state; `default_player.utc` is a
   protected Addin payload and stays opaque.
8. **The playable area renders and collides properly (phase 42.13).**
   **Done:** `dao-game` passes `--rooms --props` and interactive `dao-area-view`
   defaults to rooms + props (`--creatures-only` opts out); without this the walls
   and props were invisible. Placed NPCs are added to the walking world as static
   compound colliders (`add_actor_collision(..., false)`), 79 in the temple
   (5,397 bodies total), with a hermetic blocking test. The player body animates
   through a skeleton palette: standing `cs_crowd.idle01`, moving `cmov.walkf`
   (133 nodes / 104 bones), with the mesh uploaded once. Fixed the interactive
   follow camera using the still-frame scene-extent distance (kilometres away
   with rooms on). Render startup with the temple rooms is ~9 s.
9. **Vulkan texture pool and close third-person camera (phase 42.14).**
   **Done:** raised `VulkanBackend`'s texture descriptor pool from 64 to 2048
   sets (the 195 room/prop materials plus HUD atlas overflowed 64, leaving every
   late texture flat grey and HUD glyphs as blocks). Interactive camera now uses
   a fixed 4 m distance instead of room-polluted actor framing, with mouse-wheel
   zoom (1.5..60 m) and a HUD hint. Blockout **submeshes** (`BLK_Master`/`black`)
   are hidden (`DAO_SHOW_BLOCKOUT=1` shows them); phase 42.21 corrected this from a
   whole-model filter to a per-submesh filter, restoring the walls/roofs/arches.
   Missing room files are 38 `_ll` names whose hierarchy has no mesh.
10. **Player animation grounding and out-of-combat locomotion (phase 42.15).**
    **Done:** translation channels in `.ani` are offsets added to the bind
    translation (replacing the humanoid `Root` height of 1.027 m sank the body
    ~1.04 m into the floor); Python sampling keeps rotation and translation
    channels separate. Player clips are now out-of-combat `mh_m.p.ani` idle
    (9.97 s, seam 0.0°) and `mov.walkf.ani` walk (1.167 s, seam 1.1°), with
    `blend_poses` slerp crossfades (0.22 s on clip changes, 0.2 s loop-seam fade).
    Verified visually at the castle rug spawn: boots planted while idle, relaxed
    normal stride while walking. The "missing walls" deferred here were fixed in
    phase 42.21 (blockout submeshes had been dropping whole wall meshes; model TRS
    order was also wrong). The 38 `_ll` references remain absent non-visual mesh
    names.
11. **Default jog and Keypad / walk-jog toggle (phase 42.16).**
    **Done:** default out-of-combat movement is jogging with `mov.runf.ani`;
    Keypad `/` (and main `/`) toggles to `mov.walkf.ani` with a pose crossfade.
    Shift no longer changes walking speed (free-fly boost only); `effective_key`
    maps the Keypad `/` scancode; HUD legend shows `KP/ WALK-JOG`. Speeds and
    animation rates are now data-driven (item 12).
12. **Movement and animation speeds from `apr_base.gda` (phase 42.17).**
    **Done:** the Human/Elf/Dwarf row carries `Anim_WalkSpeed` 1.54,
    `Anim_RunSpeed` 3.62, `Game_WalkSpeed` 1.54 and `Game_RunSpeed` 6.0 (also
    combat speeds 2.0/3.62 vs 3.5/4.66). Movement uses `Game_*Speed` in m/s and
    clip playback advances at `Game_speed / Anim_speed`: walk 1.0×, jog 6.0/3.62
    = 1.657×; both stop the feet sliding. The Python and native `Appearance`
    readers carry the eight speed columns (fields 10030–10037) and
    `dao-area-view` prints `speed 1.54/6 rate 1/1.65746`. Verified 5.71 m in
    20 headless jog frames and 1.69 m after toggling to walk.
13. **Player hair/scalp and live NPC idle animation (phase 42.18).**
    **Done:** templates with an empty `HeadMorph` (the player placeholders) now
    get the game's default head preset (`hm_gen_player.mor` for human men,
    `<race><gender>1.mop` otherwise, then `*_zz_armorydefault.mor`), which adds
    the missing hair/scalp mesh and fixes the missing top/back skull. Placed
    NPCs in interactive mode are live `ActorBody` skeletons with per-tag phase,
    a shared material texture cache and a 0.2 s loop-seam fade; 40 actors in
    the castle, Vulkan offscreen verified. ctest 39/39, pytest 432.
14. **Vulkan palette arena overflow (phase 42.19).** **Fixed:** 16 palette
    slots (4,096 bones) overflowed once the NPC cast animated, hiding the later
    player draw on Vulkan; raised to 512 slots, reuse the last palette for
    consecutive batches, and clamp overflow to slab 0. Regression test in
    `vulkan_render_tests` puts 40 133-bone palettes before a final skinned
    quad.
15. **Vulkan geometry in device-local memory (phase 42.20).** **Fixed:** every
    static mesh was created with `HOST_VISIBLE | HOST_COHERENT` memory, so the
    GPU streamed the whole level's vertex/index buffers from system RAM over
    PCIe every frame. On the 4060 that was ~15 ms of `submit+wait` independent
    of resolution (640×480 and 1920×1080 both ~15 ms), which vsync on the 120 Hz
    display quantized to ~40 fps. `create_device_buffer` now uploads static
    meshes once through a staging buffer into `DEVICE_LOCAL` memory; only the
    tiny per-frame HUD meshes stay host-visible. Full castle (`--present`, 1920×1080):
    `submit+wait` 14.5–15.4 ms → **0.87 ms**, frame 21.18 ms / 47 fps → **8.40 ms /
    119 fps** (vsync-limited on the 120 Hz display). ctest 39/39, pytest 432.
16. **Level placement from the data, not guesses (phase 42.21).** **Fixed three
    map-state bugs; no placement guessing remains.**
    - **TRS order:** `room_model_matrix` did `R(model) * T(model)` (rotation left-
      multiplied the scale+translation), so every rotated wall, pillar, prop,
      banner and arch was rotated around the room origin and displaced. Correct
      order is `T(room) * R(room) * T(model) * R(model) * S(model)`. The collision
      path (`compose_pose`) already used the right order; the renderer and physics
      had disagreed. In `bhn100ar_castle_cousland` main hall at player
      `(-34.2, -6.0)` / camera `(-40.4, 2.95, 7.1)`, the scene now shows the
      enclosed stone hall: green runner, side tables/benches, banners, doors,
      arches, pillars, statues and NPCs in place.
    - **Blockout per submesh:** `BLK_Master`/`black` are submeshes, not whole
      models; dropping the whole model erased walls/arches/roofs that also carry
      visible `fca_master` submeshes (see phase 36 correction). Drop only the
      blockout submesh.
    - **Culling bounds:** `model.bounds_center` in the `.rml` is already world
      space (room + model transform baked in); `--room-radius` added
      `layout.position` a second time. Verified against `hrt201d_4.rml`:
      `FCA_LrgWall06_0` local bounds centre `(4.01, 0.06, 10)` rotated +90° Z,
      plus model `(26.34, -20.52, -9.08)` plus room `(-56.84, 4.52, 9.08)` equals
      the stored world `bounds_center (-30.56, -11.99, 9.96)`.
    - **Where positions come from (facts):** `.rml` per-model fields `4` position,
      `5` orientation quaternion, `3059` scale, `3062`/`3063` mesh file, `3321`/
      `3322` world bounds centre/radius, `3109` flag; `.are` placeable fields
      `X/Y/ZPosition`, `X/Y/Z/WOrientation`, `TemplateResRef`, `Tag`, `Active`,
      `RoomID1`. All are explicit in the files; no positions are guessed.
      Remaining heuristics are only z-fight workarounds (`stacked_offset` -1 mm,
      optional `--tile-shrink`) and the optional `--interior` name filter.
      `MshFade_*` submeshes (upper wall/pillar/corridor-top geometry) are still
      drawn opaque; the engine likely fades them near the camera (name), which is
      not implemented yet. `_ll`/`_lc` room entries have empty `mesh_name`
      (non-visual metadata) and are skipped; scripts/room portals (`RoomID1`,
      `Active`) are not applied yet.
    - **Verified:** castle stats `models 2146 → 2640`, `missing 844 → 350`,
      `unique 260 → 298`; exact-camera render matches the original main-hall
      composition (walls, arches, pillars, runner, tables/benches, banners, doors,
      statues, NPCs); ctest 39/39, pytest 432.

Out of the plan until proven otherwise: ragdoll, vehicles, deformables, GPU physics.

---

## 5. What NOT to do

- **Do not try to match the game's PhysX version.** The cooked scene is 2.8; no current engine
  opens it. Reimplementing 2.8 would be rewriting physics — exactly what this
  decision avoids.
- **Do not convert data to an engine-proprietary format**: the game's `.phy` is already
  geometry; converting only adds a step that can lie.
- **Do not put CUDA in the product** (project rule: GPU for rendering, not
  a vendor dependency).
- **Do not let the nav and the solver diverge**: the nav decides "is walkable" (game data),
  Jolt resolves the contact. If they ever disagree, the phase 34 document is the
  reference for who is in charge of what.
