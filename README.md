# Dragon Age Origins Port

Research project for a native, cross-platform reimplementation of
*Dragon Age: Origins Ultimate Edition* for Linux and Windows.

## Current state

The project is in the reverse-engineering phase of the Windows v1.05 executable and in
the incremental construction of the port. The format readers and validators are in
Python; the native core began in C++20 with the container layer. No code
derived from the original executable is in this repository.

The target analyzed locally is provided by the user and is not distributed by the
project. See [`docs/reverse-engineering/phase-1.md`](docs/reverse-engineering/phase-1.md)
for the artifact identity and the initial results.

The launcher and DLC installer flow is documented in
[`docs/reverse-engineering/phase-2-launch-and-dlc.md`](docs/reverse-engineering/phase-2-launch-and-dlc.md).

The findings on manifests, DLCs, and the resource manager are in
[`docs/reverse-engineering/phase-3-content-manager.md`](docs/reverse-engineering/phase-3-content-manager.md).

The logical resource index is documented in
[`docs/reverse-engineering/phase-5-resource-index.md`](docs/reverse-engineering/phase-5-resource-index.md).

The module configuration in GFF V4.0 (`CIF`) is documented in
[`docs/reverse-engineering/phase-6-gff-module-config.md`](docs/reverse-engineering/phase-6-gff-module-config.md).
The mapping of areas to environments, layouts, rooms, textures, and collision is
in [`docs/reverse-engineering/phase-7-area-resources.md`](docs/reverse-engineering/phase-7-area-resources.md).
The Steam executable protection (encrypted `.text`, stub in `.bind`) is in
[`docs/reverse-engineering/phase-8-executable-protection.md`](docs/reverse-engineering/phase-8-executable-protection.md).

The native core begins with the container layer, validated byte by byte against
the Python readers: see
[`docs/native/phase-1-container-core.md`](docs/native/phase-1-container-core.md).

Beyond containers and GFF, the port reads geometry and scene assets: meshes
(`.msh`), models/hierarchy (`.mmh`), materials (`.mao`), textures (`.dds`),
skeleton and skinning weights (`.mmh`), and animation clips (`.ani`). A
headless software renderer (`dao-view`, with an optional SDL2 window) loads
model + material + texture, writes BMP (`--offscreen`), composes several models into a
scene, and applies bind/demo poses. The 32-bit animation (animals) and 64-bit
animation (humanoids) is decoded and validated (Python/C++ parity and render)
([`docs/native/phase-22-animation.md`](docs/native/phase-22-animation.md)). The
conversation graphs (`.dlg`) have a validated native reader, with a digest identical to
the oracle
([`docs/reverse-engineering/phase-23-dialog.md`](docs/reverse-engineering/phase-23-dialog.md)).
The cutscenes (`.cut`, `CUT V1.0`) have a validated
native reader (stage, actors, tracks, and `CURV` curves; Python↔C++ digest)
([`docs/reverse-engineering/phase-24-cutscene.md`](docs/reverse-engineering/phase-24-cutscene.md)).
The cutscene blend trees (`.cub`, `ANBT V1.0`) also have a validated native reader
([`docs/reverse-engineering/phase-25-cub.md`](docs/reverse-engineering/phase-25-cub.md)).
The `.cut`→`.cub`→`.ani` assembly (playable plan + channel sampling) is in
[`docs/native/phase-26-cutscene-assembly.md`](docs/native/phase-26-cutscene-assembly.md).
The UI inventory is done: the UI is Scaleform GFx (68 `.gfx`, `CFX` container
+ headerless SWF), with no `.bik` or audio indexed
([`docs/reverse-engineering/phase-27-gui-inventory.md`](docs/reverse-engineering/phase-27-gui-inventory.md)).

The playable world is beginning to assemble itself: resource variants (`_m`/`_f`,
`_ll`, `_lowlod`) resolved with explicit preference
([`phase-28`](docs/reverse-engineering/phase-28-resource-variants.md)); cutscene actors
linked by `Tag → TemplateResRef → .utc → appearance`
([`phase-29`](docs/reverse-engineering/phase-29-cutscene-actor-binding.md));
human bodies assembled from equipment (`.uti` → variation table →
meshes, plus head and bare slots)
([`phase-30`](docs/reverse-engineering/phase-30-humanoid-body-parts.md));
placement of area objects with position + quaternion
([`phase-33`](docs/reverse-engineering/phase-33-area-placement.md)); and the first
rendered area scene — creatures resolved, assembled, textured by
material, and drawn at the area positions
([`phase-34`](docs/native/phase-34-area-actor-scene.md)).

Two premise corrections were recorded with evidence: `_ll`/`_lowlod`
are **not** LOD levels (there is not a single `X`/`X_ll` pair in the installation) and the
patch container order is by number (patch003 beats patch002). The live head
was also resolved: it is not `apr_base` `10050` (that is the decapitation
stump), but rather the **UHM (face) + UEM (eyes) + ULM (eyelashes)** composition plus
the chosen hair, described in the `.mop` presets listed by
`chargenmorphcfg.xml`.

## How to run

The game installation is never written; every path below only reads from it. The first
argument of every tool is the installation directory.

In **fish** (the shell of this session), define the variable before using it — an empty
`$ROOT` is the error `no install root given`:

```fish
set -gx ROOT "/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
```

In **bash/zsh**, the equivalent:

```bash
export ROOT="/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition"
```

Build (once, and then on every change):

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
```

### The game (`dao-game`)

The game shell: shows the real start menu, navigates by keyboard, and enters the world.

```bash
# 1. bake the menu frame and loading screen (once per resolution/mode change)
#    --mode start also writes native/build/menu/loading.{png,rgba,stage,hints}
PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py "$ROOT" native/build/menu/title --mode start

# 2. open the game window
./native/build/dao-game "$ROOT" --menu native/build/menu/title
```

Keys: `↑`/`↓` (or `W`/`S`) move the focus, `Enter` activates, `Esc` exits. `New Game`
opens the origin choice (the six, with the area where each story begins):

```
1 Human Noble      bhn100ar_castle_cousland
2 Dalish Elf       bed200ar_dalish_camp
3 City Elf         den300ar_elven_alienage
4 Mage             bhm500ar_tower_harrowing
5 Dwarf Noble      bdn120ar_royal_palace
6 Dwarf Commoner   bdc200ar_slums
```

`1`-`6` (or `↑`/`↓`) select, `Enter` opens the area, `Esc` returns to the menu. The origin
list is drawn with the runtime's 5x7 font
(`native/include/dao/ui/font5x7.hpp`), with the selection in gold; `Quit` closes,
`Load Game` reports that there is no save. `--area <name>` skips the choice and goes
straight there, `--dry-run` only prints the command, `--activate`/`--pick N` inject keys
to test without a window.

Entering an origin shows the game's loading screen first: `dao-game` draws a
1280×768 loading plate composed from the shipped `load_town.gfx` assets (parchment
map, multiplied blood decals, knot emblem), a gameplay hint from
`vlowlevelloadhints.gda` plus the talk table at the top, and an animated
`Loading...` status at the bottom. The plate and the cleaned hint list are baked by
`native/tools/bake_loading.py` (`bake_menu.py --mode start` runs it automatically
and writes the sibling `loading.*` files, including `.base` and `.emblem` layers).

The loading screen is **threaded and animated**: the area's CPU loading runs on a
worker thread (an `AreaViewTask` coroutine suspended at a handoff point) while the
main thread keeps pumping SDL events and redrawing the loading screen at ~60 fps —
the knot emblem rotates slowly and the `Loading...` ellipsis cycles. When the scene
is ready the worker hands the coroutine back; the main thread tears down the loading
renderer and resumes the same coroutine on the main thread for Vulkan presentation
and the interactive loop. The window title is `Dragon Age: Origins` and the window
stays responsive during loading. `--loading <prefix>` overrides the bake prefix,
`--loading-shot <out.bmp>` renders a preview headlessly (set
`DAO_LOADING_HINT=0..4` to pick a specific hint). If the baked files are missing,
the runtime shows a dark placeholder instead. Known gap: the loading screen still
needs work — the end-of-load transition is unpolished and the spinning circular
emblem visibly expands when loading ends (recorded in `PROJECT_STATE.md`).

The viewer then takes over the existing window in-process: the menu
renderer/texture are destroyed and `dao::runtime::run_area_view` uses that same
`SDL_Window` (`--player player_placeholder_{human,elf,dwarf}_m`, `--rooms --props`),
so the area's room geometry, props, NPCs and player body appear with no second
window or child process. Closing the window exits the game instead of respawning
anything. The player body stands idle when still and plays the humanoid walk clip
while moving.

`dao-area-view` remains the standalone viewer CLI; the launcher links the same code
in-process, and `--dry-run` prints the equivalent standalone command (looking up the
sibling `dao-area-view` path, overridable with `--viewer <path>`).

Keyboard: game keys are read by **scancode**, not by keysym
(`dao/input/keyboard.hpp`). On Wayland the compositor may deliver `keysym` 0 for
letters — arrows and modifiers still resolve —, which left WASD dead.
If some key still does not respond, run with `DAO_KEY_DEBUG=1`: each key
prints `sym`, `scancode`, and the effective key, which shows whether the event arrives and how
it was interpreted.

### Viewing an area (`dao-area-view`)

```bash
# still image (1920x1080) at native/build/scratch/area.bmp
./native/build/dao-area-view "$ROOT" --area urn200ar_ruined_temple \
  --rooms --room-radius 60 --interior --limit 1 \
  --at 3 79.7 6.4 --distance 20 --width 1920 --height 1080 \
  --offscreen native/build/scratch/area.bmp

# live window (Vulkan), with a free camera
./native/build/dao-area-view "$ROOT" --area urn200ar_ruined_temple \
  --rooms --room-radius 60 --interior --limit 1 \
  --at 3 79.7 6.4 --distance 20 --fly --present --width 1920 --height 1080
```

`--offscreen` writes the image; `--present` opens the Vulkan window. `--fly` and
`--interactive` enable the free camera (`F` toggles fly/walk, `WASD` moves, `Q`/`E`
descend/ascend, `Shift` accelerates) and are therefore exclusive with `--offscreen` — in
interactive mode the frame goes to the screen, not to the file. Interactive play renders
the room geometry and props by default; pass `--creatures-only` for the old actors-only
view. `--player <utc>` adds the origin's creature as the visible walking body (it plays
`cs_crowd.idle01` when still and `cmov.walkf` while moving). The walking capsule
collides with static room/prop geometry, placeable colliders and each placed creature's
`.phy` compound collider. In interactive play the mouse wheel zooms the camera
(1.5..60 m); the default follow distance is 4 m. Blockout roof/ceiling blockers
(`BLK_Master`/`black`) are intentionally not drawn. The full list of options is printed by `dao-area-view` with no arguments.

The HUD (area, mode, frame, eye and player position, distance traveled,
blockers, nearest target, and the controls line) is drawn as geometry in
screen space — glyph quads with blending and no depth test —, so it
appears the same in the window, in `--offscreen`, and in the `--present` path, where the pixels
never return to the CPU. The scale follows the frame height (1x every 480
lines), so 1080p comes out at 2x. `DAO_HUD_DEBUG=1` prints the viewport, scale, and the
first HUD vertex.

**Physics (decided, not yet integrated).** The solver will be **Jolt Physics** (MIT),
fed by our readers of the game's cooked data — `.phy` (GFF4 `PHY V0.1`
with `NXS`/`MESH` chunks), `.opf`, and the `NXUSTREAM` blob of the `.arl`. No current PhysX
opens this 2.8 serialization, so the reader is ours with any engine; what is avoided
is rewriting the solver. Rationale, alternatives, and a staged plan:
`docs/native/phase-42-physics-and-state.md`.

**Font.** The HUD text uses a system TTF via FreeType (optional in the build):
19 px at 1080p, no blocks. `--font <file.ttf>` chooses another file and `--no-font`
returns to the built-in 5x7 font. Without FreeType installed the build continues, with only the 5x7.

**Conversations.** `T` opens the dialogue of the nearest creature that has
one (`DialogResRef` in the `.utc`; `Conversation` is the placeable field), `Space` advances,
`1`–`9` select the reply when the node offers several, and `Esc` closes. The lines and the
options also go to the terminal; `--talk` / `--talk-advance N` open and advance a
conversation in the still frame (choosing the first reply when there is a branch), which is how
this is verified without a keyboard. Nodes without text are skipped.

**Cost per frame.** The software path rasterizes on the CPU and copies the whole frame
to the texture every frame; the `--present` path hands the frame to the
swapchain on the GPU, with no readback. Measured on this machine (20 creatures):

```
1280x720   draw 1.34 ms + resolve 1.01 ms   frame 3.2 ms   ~312 fps (no limit)
1920x1080  draw 2.88 ms + resolve 1.08 ms   frame 5.6 ms   ~179 fps (no limit)
```

To see this on your machine: `DAO_FRAME_STATS=1`. To limit it (and stop
heating up), `--fps N`; the default is **60** on the software path and **0** (vsync)
when `--present`. `--fps 0` removes the limit.

`dao-game` starts the viewer with `--present` (GPU) by default: the software
path rasterizes on the CPU, and that is what heats up the machine. `--software` forces the
CPU path; if the Vulkan window fails, `dao-game` retries in software on the same
window instead of leaving the player with nothing (failure due to an invalid argument is not
repeated). The menu and the world share that single window.

Known render headroom, noted for a later optimization: the full castle interactive
run at 1920×1080 reaches ~90–100 fps while reporting ~40% GPU and ~15% CPU on the
RTX 4060 (it still submits ~5.8M static triangles and hundreds of batches without
frame-level room/prop culling). This is a performance task, not a correctness issue.

The window opens at 1920x1080 and the same size is passed to the area viewer;
`--width`/`--height` change this and `--fullscreen` uses the monitor size. The menu
keeps its own film's coordinate space (1024x768) and is scaled by SDL,
because the line positions come from the composed matrices of the `.gfx`.

Without an installation root, `dao-game` refuses immediately, instead of opening the menu and failing
only upon entering the area. In fish, `"$ROOT"` with `ROOT` undefined becomes an empty
argument — use `set -x ROOT '/caminho/Dragon Age Ultimate Edition'`.

Do not force `SDL_VIDEODRIVER` in the graphical session: without the variable
SDL chooses on its own (on this machine, `wayland`). Use `SDL_VIDEODRIVER=dummy` only for
headless tests, together with `--frames N`.

## Native core

The port is C++20. Python does not go into the runtime: it remains a
reverse-engineering tool and validation oracle. The native core already reads
ERF/RIM V2.0, V2.1, and V2.2 containers, decompresses V2.1 payloads with zlib, interprets GFF
V3.2 (`ARE`), and reads the GFF V4.0 structure (`CIF`, `ARL`, `RML`, `PHY`).

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure

native/build/dao-container-scan "<root>" --json
native/build/dao-container-scan --list "<root>/packages/core/env/lak100d/lak100d.rim"
native/build/dao-gff3-dump "<area.are>" --summary
native/build/dao-area-scan "<root>"
native/build/dao-gff4-scan "<root>"
```

In the reference installation the scanner finds 10,506 containers, 309,667
entries, and 0 errors, with the same numbers as Python. The area reader reads 680
`.are` files, 81,220 objects, and reproduces the Python oracle's digest file by
file. The GFF4 reader validates the structure of 29,767 files (451,275 templates,
3,040,932 fields) with a digest identical to the oracle. The details are in
[`docs/native/phase-2-gff3-core.md`](docs/native/phase-2-gff3-core.md) and
[`docs/native/phase-3-gff4-structure.md`](docs/native/phase-3-gff4-structure.md).
The GFF4 reader and the campaign model live in `src/dao_port/gff4.py` and
`src/dao_port/module_config.py`:

```bash
PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" --summary --pretty

PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" \
  --validate --root "<root>" --pretty
```

The validation uses case-insensitive resolution and does not open the RIMs; it only checks
the paths derived from the area tree.

The resources of each area and the metadata of the `ARL` files are read by:

```bash
PYTHONPATH=src python3 -m dao_port.area_resources \
  "<root>/modules/single player/singleplayer.cif" \
  --root "<root>" --pretty

PYTHONPATH=src python3 -m dao_port.area_layout \
  "<root>/packages/core/env/lak100d.arl" --summary --pretty

PYTHONPATH=src python3 -m dao_port.room_layout \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_3_0.rml --summary --pretty

PYTHONPATH=src python3 -m dao_port.navigation \
  "<root>/packages/core/env/lak100d.arl" --pretty

PYTHONPATH=src python3 -m dao_port.physics_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.collision_scene \
  "<root>/packages/core/env/lak100d.opf" --pretty

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" --list

PYTHONPATH=src python3 -m dao_port.phy_scene \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_18_1.phy --shapes --limits --pretty

PYTHONPATH=src python3 -m dao_port.model_collision \
  "<root>/packages/core/env/lak100d/lak100d.rim" \
  --entry lak100d_2_2_1.rml --model lak100d_18_1 --pretty

PYTHONPATH=src python3 -m dao_port.area_collision \
  "<root>/packages/core/env/lak100d" --root "<root>" --no-model-list --pretty

PYTHONPATH=src python3 -m dao_port.area_scene \
  lak100d --root "<root>" --rooms --pretty

PYTHONPATH=src python3 -m dao_port.resource_manager \
  "<root>" --addin dao_prc_cp_1 --resolve ace_arch01_0.phy --read --pretty

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --area lak100d --area den510c -v

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision -v

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision --templates

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision \
  --templates --template-references

PYTHONPATH=src python3 -m dao_port.runtime \
  "<root>" --campaign --area arl100ar_redcliffe_village --no-collision \
  --templates --resolve-locstrings --language en-us

PYTHONPATH=src python3 -m dao_port.area_objects \
  "<root>/modules/single player/data/al_arl01al_redcliffe_villag.rim" \
  --entry arl100ar_redcliffe_village.are --pretty

PYTHONPATH=src python3 -m dao_port.area_templates \
  "<root>" --template abomination_a.utc --pretty
```

`runtime` is the runtime skeleton: it keeps the root, the resource manager, and
the area loader in the same object, builds the index once, and records the time
of each stage. The index is cached as gzip in `$DAO_PORT_CACHE`,
`$XDG_CACHE_HOME/dao-port`, or `~/.cache/dao-port` (never inside the installation) and
is invalidated by a fingerprint of the files; `--no-cache` forces the
rebuild. With `--campaign`, the `--area` values are area names from
`singleplayer.cif` (for example `arl100ar_redcliffe_village`) and the runtime
maps them to the corresponding environment; `--objects` adds the objects of the
`.are` from the layout RIM (creatures, placeables, triggers, waypoints, sounds, and
stages). `area_objects` reads that `.are` (GFF V3.2) directly from a file or
from a container entry. `area_templates` reads `.utc`, `.utp`, `.utt`, and `.utm`
resolved by the index; it keeps the complete GFF3 tree and exposes `LocName` as a
locstring. `talk_table_set` selects the module/packages/Addins tables with
exact language and keeps the `_f` variant separate; `--resolve-locstrings` links the
`LocName`/`Description` ids to that set and exposes sources and conflicts, with no
language fallback. `--template-references` resolves `Conversation`/`DialogResRef`
to `.dlg` and `EventScript` to `.ncs` only as existence, without reading or
executing the target. `phy_scene` reads the models' `.phy`,
`model_collision` places them in world space by the room and model pose,
`area_collision` joins the `.opf` static geometry with all the area's models, and
`area_scene` gathers `ARL`, `NAVI`, rooms, and collision into a single description of the
area. `resource_manager` is the
runtime-facing lookup: it applies layer, `Priority`, language, `Enabled`, and Addin
scope, and reads the winning payload into memory. Use `-v` to see each blob,
resolved container, and geometry count.

The graphics formats and the renderer have their own native tools, each
with a `compare_*.py` that checks the digest against the Python oracle:

```bash
# asset readers (single file or scan with --scan)
native/build/dao-mesh     "<root>" --scan --limit 200
native/build/dao-dds      "<root>" --scan --limit 200
native/build/dao-material "<root>" --scan --limit 300
native/build/dao-model    "<root>" --scan --limit 200
native/build/dao-skeleton "<root>" --scan
native/build/dao-skin     "<root>" --scan          # skeleton + weights + deformation
native/build/dao-anim     "<root>" --scan          # .ani clips (byte parity)
native/build/dao-anim     "<root>" --anim c_chicken.wkf.ani
native/build/dao-cut      "<root>" --cut 012.cut --verbose   # cutscene (.cut)
native/build/dao-cut      "<root>" --scan --limit 50
native/build/dao-cub      "<root>" --cub 117087.cub --verbose   # blend tree (.cub)
native/build/dao-cub      "<root>" --scan --limit 50
native/build/dao-assemble "<root>" --cut 100082_morrigan_enters.cut --verbose
native/build/dao-assemble "<root>" --scan --limit 20
native/build/dao-dialog  "<root>" --dlg alistair_main.dlg --verbose   # .dlg graph
native/build/dao-dialog  "<root>" --scan --limit 50
native/build/dao-actors  "<root>" --cut 100082_morrigan_enters.cut     # actor → .utc → appearance → mesh
native/build/dao-actors  "<root>" --cut 118140_isolde_stop.cut --area arl230ar_castle_upstairs.are
native/build/dao-actors  "<root>" --scan --verbose --limit 20
PYTHONPATH=src .venv/bin/python native/tools/compare_actors.py "<root>"   # C++ vs oracle digest

# headless renderer (software z-buffer) and scene composition
native/build/dao-view "<root>" --model plc_dwarfcrown --offscreen crown.bmp
# cutscene frame: clip chosen from the .cub, model comes from outside (actors are tools_null)
native/build/dao-view "<root>" --model c_doga_0 --cut 100082_morrigan_enters.cut --node 11 --time 0.4 --offscreen dog.bmp
native/build/dao-view "<root>" --model c_chickena_0 --model c_doga_0 \
  --model plc_dwarfcrown --offscreen scene.bmp
native/build/dao-view "<root>" --model c_chickena_0 --pose demo --offscreen pose.bmp
native/build/dao-view "<root>" --model c_chickena_0 --anim c_chicken.wkf.ani \
  --time 1.0 --offscreen anim.bmp   # 32-bit animation (animals)
# GPU skinning with the skeleton's real palette (software or Vulkan)
native/build/dao-view "<root>" --model c_chickena_0 --anim c_chicken.wkf.ani \
  --time 0.4 --gpu-skin --backend vulkan --offscreen anim_gpu.bmp
# placement by the area (object position + quaternion) and front view
native/build/dao-view "<root>" --assemble --model hf_rob_chaa_0 --model hf_boo_lgta_0 \
  --area urn200ar_ruined_temple --object 3 --offscreen placed.bmp
native/build/dao-view "<root>" --assemble --model hf_rob_chaa_0 \
  --morph hf_genfl_leliana.mor --yaw 3.74 --offscreen leliana.bmp
# ^ head from the .mor: meshes (face/eyes/eyelashes/hair) and hair tint
# area scene: creatures placed, assembled, and textured by material
native/build/dao-area-view "<root>" --area urn200ar_ruined_temple --limit 25 \
  --distance 6 --offscreen area.bmp
native/build/dao-area-view "<root>" --area urn200ar_ruined_temple --limit 6 \
  --idle --distance 9 --offscreen area_idle.bmp   # idle per actor (clip+phase)
```

Validators (exit non-zero on any divergence):

```bash
PYTHONPATH=src python3 native/tools/compare_model.py     "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_dds.py       "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_material.py  "<root>" --limit 300
PYTHONPATH=src python3 native/tools/compare_skinning.py  "<root>" --limit 300
PYTHONPATH=src python3 native/tools/compare_animation.py "<root>" --limit 400
PYTHONPATH=src python3 native/tools/compare_cutscene.py  "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_cub.py       "<root>" --limit 200
PYTHONPATH=src python3 native/tools/compare_assembly.py  "<root>" --limit 10
PYTHONPATH=src python3 native/tools/compare_dialog.py    "<root>"
PYTHONPATH=src python3 native/tools/render_scene.py      "<root>"
PYTHONPATH=src python3 native/tools/scan_dialog.py       "<root>"   # .dlg oracle
PYTHONPATH=src python3 native/tools/scan_gfx.py          "<root>"   # .gfx inventory (Scaleform)
PYTHONPATH=src python3 native/tools/render_gfx.py        "<root>" mainmenu.gfx menu.png   # first frame
PYTHONPATH=src python3 native/tools/menu_shell.py        "<root>" start.png  # assembled start screen
PYTHONPATH=src python3 native/tools/check_gfx_shapes.py  "<root>"   # shape harness
```

The first executable prototype is the content catalog in
`src/dao_port/content_catalog.py`. It reads local manifests without running the
game or installers:

```bash
PYTHONPATH=src python3 -m dao_port.content_catalog \
  "/caminho/para/Dragon Age Ultimate Edition" --pretty
```

Use `--enabled-only` to contain only items with `Enabled=1`. Without this option,
the catalog includes AddIns and Offers, including offers that do not have the `Enabled`
attribute.

In the analyzed installation, the catalog found 28 items, of which 19 are AddIns and 9
Offers, with 19 items explicitly marked as enabled.

## Repository principles

- Do not store the original executable, proprietary DLLs, assets, saves, or
  memory dumps.
- Use the user's local installation as the data source.
- Record observations with hash, address, and analysis evidence.
- Clearly distinguish observed facts, inferences, and points still
  unknown.
- Produce original code and our own interfaces for the port.

## Analysis tools

- REA 6.9.0
- Ghidra 12.2
- Eclipse Temurin JDK 25.0.5

The tools were installed outside this repository, in
`/home/mittermeier/.local/opt`.

## Next steps

1. Skinning per actor in the area scene: today each mesh is drawn in bind pose; what is missing
   is applying the skeleton and the pose palette per actor (the GPU skinning path already
   exists and is validated in `dao-view`).
2. Props (`placeable`): the `.utp` uses `Appearance = 225`, which does not exist in
   `apr_base.gda` (91 rows) — the placeable appearance table needs to be
   found before drawing them.
3. Hair color: the hair is drawn with `mml_tPackedTexture` + `mml_tTintMask`
   and comes out white without the tint from the `.mop` preset.
4. Playable cutscene: nodes↔actors, `CURV` camera, and continuous playback.
5. `.ncs` virtual machine and the event/quest system.
6. Physics/collision (`.phy`/`.opf` → Jolt/Bullet) and pathfinding over `NAVI`.
7. AI/combat, audio, save/load, and the rest of the UI.
