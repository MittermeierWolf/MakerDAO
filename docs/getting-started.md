# Getting started

This guide takes a clean checkout to a built, running viewer. The port reads
your own *Dragon Age: Origins Ultimate Edition* installation; it never modifies
or redistributes the game.

## 1. Requirements

- Linux (primary; Windows/MSVC builds are also supported by the CMake project).
- CMake 3.24+, Ninja and a C++20 compiler.
- zlib development files.
- Optional: SDL2 (windows and input), Vulkan loader + `glslc` (GPU backend),
  FreeType (real HUD font), Python 3.10+ (menu baking, shader embedding and the
  Python validation oracle). The build falls back to the software renderer and
  bitmap font when the optional pieces are missing.
- Jolt Physics is vendored under `native/third_party/JoltPhysics`.

## 2. Point the tools at your installation

Set `DAO_ROOT` to your Dragon Age: Origins Ultimate Edition directory, or
symlink it as `./game-install` (already ignored by git):

```bash
# bash / zsh
export DAO_ROOT="/path/to/Dragon Age Ultimate Edition"

# fish
set -gx DAO_ROOT "/path/to/Dragon Age Ultimate Edition"
```

```bash
# alternative: a git-ignored local symlink
ln -s "/path/to/Dragon Age Ultimate Edition" game-install
```

Every native tool and example below uses `"$DAO_ROOT"` as its first/root
argument and only opens the installation read-only.

## 3. Build the native core

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

`native/build` is ignored by git. The optional Vulkan backend is enabled
automatically when a Vulkan loader, `glslc` and Python are available; the
software renderer always builds.

## 4. Python oracle and tests

Python is the reverse-engineering oracle and validator; it is not embedded in
the runtime.

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -e ".[test]"
DAO_ROOT="$DAO_ROOT" .venv/bin/pytest -q
```

Tests that need the retail installation skip automatically when `DAO_ROOT`
does not point at a copy of the game. Native and Python suites must both pass
before a change is ready.

## 5. Run the game shell

```bash
# bake the menu/loading plates once (repeat after changing resolution/assets)
PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py \
  "$DAO_ROOT" native/build/menu/title --mode start

# open the game window
./native/build/dao-game "$DAO_ROOT" --menu native/build/menu/title
```

`dao-game` shows the real start menu, then the selected origin's loading screen
(threaded CPU loading while the plate animates) and finally hands the same
window to the area viewer with the Vulkan backend. Keys: arrows/`W`/`S` move the
menu focus, `Enter` activates, `Esc` exits. New Game offers the six origins:

```
1 Human Noble      bhn100ar_castle_cousland
2 Dalish Elf       bed100ar_forest_clearing
3 City Elf         bec110ar_players_house
4 Magi             bhm500ar_tower_harrowing
5 Dwarf Noble      bdn120ar_royal_palace
6 Dwarf Commoner   bdc200ar_slums
```

The labels and areas come from the shipped `background_names.gda` /
`background_defaults.gda` tables (matching `singleplayer.cif`), not from a
hand-maintained list in the shell.

Useful flags: `--area <name>` skips the origin list, `--dry-run` prints the
equivalent standalone viewer command, `--fullscreen` and `--width/--height`
size the window, `--software` forces the CPU renderer, and `--dry-run --activate`
/`--pick N` inject menu keys for headless tests.

## 6. Explore an area with `dao-area-view`

```bash
# still image (software renderer)
./native/build/dao-area-view "$DAO_ROOT" \
  --area bhn100ar_castle_cousland --rooms --props \
  --at -48.5 -5.93 1.2 --distance 9.75 --yaw -1.343 --pitch 0.165 \
  --width 1280 --height 720 --offscreen native/build/scratch/area.bmp

# live interactive window (Vulkan)
./native/build/dao-area-view "$DAO_ROOT" \
  --area bhn100ar_castle_cousland --rooms --props \
  --at -48.5 -5.93 1.2 --distance 9.75 --yaw -1.343 --pitch 0.165 \
  --backend vulkan --present --interactive --width 1280 --height 720
```

Useful options:

- `--rooms --props` draws room geometry and placeable props; `--creatures-only`
  loads only actors.
- `--interactive` (walk mode) enables `WASD` movement, `E` use, `T` talk,
  `F` toggle fly/walk, `KP+/KP-` walk/jog, mouse wheel zoom and mouse look.
  Walk mode keeps the camera out of floors, walls and ceilings with a Jolt ray.
- `--fly` starts in free camera; `--player <utc>` adds a visible player body.
- `--idle` applies per-actor ambient idles in a still frame; `--anim <clip.ani>`
  and `--time <seconds>` preview one clip on all actors.
- `--no-hud` hides the debug text overlay (also `DAO_NO_HUD=1`), useful for
  screenshots.
- `--backend software|vulkan`, `--offscreen <file.bmp>` and `--present` choose
  the renderer and output path. `--offscreen` is not combined with interactive
  presentation.
- Without arguments the viewer prints the full option list.

Headless debugging helpers include `DAO_FRAME_STATS=1` (frame timings),
`DAO_DRAW_PROFILE=1` (per-stage draw/animation/cut/HUD host milliseconds),
`DAO_AREA_DEBUG=1`, `DAO_WALK_DEBUG=1`, `DAO_COLLISION_DEBUG=1`,
`DAO_FX_FILTER=<resref>`, `DAO_NO_FX=1`, `DAO_NO_SKY=1`, `DAO_CAM_DEBUG=1`,
`DAO_HUD_DEBUG=1`, `DAO_KEY_DEBUG=1` and `DAO_PIXEL_DEBUG=x,y`. Use
`SDL_VIDEODRIVER=dummy` with `--frames N` for SDL runs without a display.

## 7. Current runtime features

- Containers, resource index/manager, GFF3/GFF4 readers, `.are`/`.rml`/`.arl`
  area data, `.phy`/`.opf` collision, `NAVI` pathfinding, dialogue graphs,
  cutscene/blend-tree clips and humanoid skinning.
- A software rasteriser and Vulkan backend sharing the same scene data, with
  lightmapped rooms, textured materials, alpha-tested/skinned characters,
  animated doors, sky dome, sun-beam/fire/fog emitters and a textured HUD.
- Jolt Physics capsule movement, door/trigger interaction, conversation UI and
  the start-menu/loading-screen flow.

The live task list is in [`../PROJECT_STATE.md`](../PROJECT_STATE.md); the
extended tool and validation reference is in [`development.md`](development.md).
