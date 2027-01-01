# Dragon Age: Origins Port

A native, cross-platform C++20 reimplementation of *Dragon Age: Origins
Ultimate Edition*: our own readers for the game's containers, formats, areas,
actors and UI, driving a software and Vulkan renderer with Jolt Physics. The
Python package in `src/dao_port/` is the reverse-engineering oracle and
validation suite — it never runs in the game runtime.

It's a reimplementation, not a remake, so the first objective is to make the game look and feel 
1:1  to the original, then add OPTIONAL modules, make Duncan ultra muscular and immortal, Battlefield FPS controls, cars, etc.

The project ships **no game code or assets**. It reads your own installation of
Dragon Age: Origins Ultimate Edition (read-only). See
[`THIRD_PARTY.md`](THIRD_PARTY.md) and [`LICENSE`](LICENSE) (GPL-3.0-only).

## Showcase

| Great hall & hearth | Hanging lantern | Hearth close-up |
|---|---|---|
| ![Great hall](docs/images/hall.jpg) | ![Lantern](docs/images/lantern.jpg) | ![Hearth close-up](docs/images/castle-hearth.jpg) |

Screenshots are rendered by the native Vulkan backend from a local Castle
Cousland installation with `--no-hud`.

### Cutscenes

| Castle Cousland audience | Lloyd in the tavern | Chantry guards |
|---|---|---|
| [![Castle audience with hound](docs/images/cutscene-irving-hound.jpg)](docs/images/cutscene-irving-hound.jpg) | [![Lloyd in the tavern with subtitle](docs/images/cutscene-lloyd-tavern.jpg)](docs/images/cutscene-lloyd-tavern.jpg) | [![Chantry guards](docs/images/cutscene-chantry-guards.jpg)](docs/images/cutscene-chantry-guards.jpg) |

Cutscene frames rendered by `dao-area-view --cut ... --cut-subtitles --backend
vulkan`: authored camera tracks and FOV, sampled actor placement and GAD root
motion, pose animation clips, talk-table subtitles (center), and cut-only
creatures resolved from the `.cut` such as the mabari hound and the Chantry
guards. Role actors use creature placeholder templates supplied with
`--cut-role` (for example `--cut-role OWNER=... --cut-role PLAYER=...`); the
hound and guards are bound automatically.

### Character Creation
| Created character | CC UI | CC UI |
|---|---|---|
| ![Created character](docs/images/chargen.jpg) | ![CC UI](docs/images/char_screen1.jpg) | ![CC UI](docs/images/char_screen2.jpg) |

https://github.com/user-attachments/assets/224341da-cb3c-4b84-96cf-4c9932a94969

## What is implemented

- Native C++20 core for ERF/RIM containers, GFF3/GFF4, resource resolution,
  ARE/ARL/RML/PHY/OPF area data, NAVI pathfinding, NCS script VM, dialogue
  graphs, cutscenes, skeletons, skinning and animation clips.
- Script runtime for the early campaign: trigger/placeable/area/module-start
  and cut-end scripts, plot flags and story state, team and group hostility,
  character/party queries, conversation requests, queued post-dialogue talks,
  and script-driven cutscene playback from `LoadCutscene`.
- Cutscene playback from `.cut`/`.stg`: authored cameras and FOV, actor
  placement and GAD root motion, pose/animation clips, visibility events,
  talk-table subtitles, camera shake, and automatic cut-only creature
  resolution.
- Software and Vulkan renderers with baked room lightmaps, textured materials,
  skinned actors, ambient idles, doors with state-clip animation, sky dome,
  sun beams, fire and fog effects, and a textured HUD.
- Playable area viewer and game shell: start menu, loading screen, walk/fly
  camera, Jolt Physics collision, doors, triggers, conversations with reply
  UI and subtitles, the six origin starting areas, the Human Noble opening
  chain, followers with formation nav-path following, and party-member
  switching (`F1`-`F4`, `PageUp`/`PageDown`).
- In-game UI: pause menu with save/load/exit, save-select screen, journal
  (quest log, codex, conversation history, Content tab), inventory book
  (Equipment paper-doll/gear and Party Inventory list, sort picker, 7 category
  tabs), hover names and
  interactable highlights; the Highever kitchen larder scripts and combat
  equipment/attack/death animations, hostile AI chase, follower auto-attacks,
  the combat-ready drawn-weapon stance, hit reactions, `.evt` attack-impact
  timing and accurate per-model creature hover/click picking with hidden
  inactive / dead-name cleanup are playable in progress; partial-channel hit
  reactions layer over locomotion, stuck/no-route hostiles fall back to direct
  steering, equipped weapons sit sheathed on back/hip out of combat and
  draw into closed-hand sockets with the tree's enter/exit clips and equip
  events (the actor stays stationary during those full-body clips, combat
  movement uses apr_base combat speeds 4.66/3.5 m/s with matching clip
  rates, moving cancels an attack with a short blend while retaining target
  lock that strafes/circles the target with directional clips, and a
  controlled character hit by a hostile auto-retaliates against the attacker
  through the normal order/approach/swing path; engine damage formulas,
  line-of-sight/room perception and the post-sniff dog naming/follower steps
  remain open).
- Python format readers and digest validators that keep the C++ runtime in
  lockstep with the oracle.

The date-stamped development log and live task list live in
[`PROJECT_STATE.md`](PROJECT_STATE.md). Phase-by-phase design notes and
reverse-engineering evidence are under [`docs/`](docs/).

## Quick start

You need your own copy of *Dragon Age: Origins Ultimate Edition* and a C++20
toolchain. Full setup, Windows notes, controls, debugging variables and menu
baking are in [`docs/getting-started.md`](docs/getting-started.md).

```bash
# point at your game (bash/zsh; fish: set -gx DAO_ROOT ...)
export DAO_ROOT="/path/to/Dragon Age Ultimate Edition"
# or: ln -s "$DAO_ROOT" game-install

# build and test the native core
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure

# Python oracle + tests (installation-dependent tests skip without DAO_ROOT)
python3 -m venv .venv
.venv/bin/python -m pip install -e ".[test]"
DAO_ROOT="$DAO_ROOT" .venv/bin/pytest -q
```

Run the game shell:

```bash
PYTHONPATH=src .venv/bin/python native/tools/bake_menu.py \
  "$DAO_ROOT" native/build/menu/title --mode start
./native/build/dao-game "$DAO_ROOT" --menu native/build/menu/title
```

Or open any area directly:

```bash
./native/build/dao-area-view "$DAO_ROOT" \
  --area bhn100ar_castle_cousland --rooms --props \
  --at -48.5 -5.93 1.2 --distance 9.75 --yaw -1.343 --pitch 0.165 \
  --width 1280 --height 720 --backend vulkan --present --interactive
```

`--offscreen frame.bmp` renders a still; `--no-hud` hides the HUD/overlays;
`--area` accepts any area name from `singleplayer.cif`.

In `--interactive` walk mode: `WASD` moves, mouse looks/aims, `E` uses
doors/props, `T` talks, `F` toggles fly/walk, `KP+`/`KP-` walk/jog, `F1`-`F4`
select party members, `PageUp`/`PageDown` cycle them, left/right click
attacks a hostile creature or interacts/talks, `J` opens the journal, `I`
opens the inventory and `Esc` opens the pause menu. Clicking a party portrait
ring also switches the controlled member; the top bar's Inventory, Journal and
Main Menu icons open those screens, and the minimap zoom button cycles the map
window. `--controlled
<tag|slot>`, `--party a,b,c`, `--party-slot tag=slot`, `--formation-side
0|1`, `--formation-style walk|arrival|tight1|tight2|tight3` and `--attack
<tag>` are useful for scripted/headless checks.

## In-game main HUD

The gameplay HUD follows the shipped `portraits.gfx`, `navbar.gfx` and
`minimap.gfx` layouts: stacked party portraits with health (red, left) and
mana/stamina (blue/gold, right) arcs plus the selected glow, the nine-icon top
menu bar (Character Record, Spells & Talents, Skills, Inventory, Journal, Map,
Tactics, Party, Main Menu) and the circular top-right minimap generated from
the area navigation grid with player marker/facing cone and area label.
Portraits are rendered from each member's bound head meshes (72x72 circular
snapshot).
Bake the shipped art once per install:

```bash
PYTHONPATH=src .venv/bin/python native/tools/bake_hud.py \
  "$DAO_ROOT" native/build/menu
```

Without the baked files the viewer falls back to the debug text HUD.
Inventory, Journal and Main Menu buttons are wired; Character Record,
Spells & Talents, Skills, Map, Tactics and Party show a short "not available
yet" notice until those screens exist. Details:
`docs/native/phase-109-main-hud.md`, `docs/native/phase-135-inventory-ui.md`.

Render a cutscene frame from the authored `.cut` timeline (role slots use
placeholder creature templates until campaign roster data is wired in):

```bash
./native/build/dao-area-view "$DAO_ROOT" \
  --area arl220ar_castle_main_floor --cut 117920_irving_fade_in.cut \
  --cut-time 1.0 --cut-role OWNER=player_placeholder_human_m \
  --cut-role PLAYER=player_placeholder_human_f \
  --backend vulkan --offscreen cutscene.bmp --width 1280 --height 720
```

Add `--cut-subtitles` to draw the active `ActionSpeakLine` line from the talk
tables, or `--cut-frames N --cut-fps F` to write a numbered sequence.

## In-game pause menu

Pressing `Esc` in `dao-area-view` during normal play opens the in-game pause
menu instead of closing the viewer. The menu follows `mainmenu.gfx`'s settled
frame (Resume Game, Save Game, Load Game, Options, Player Profile, Exit Game)
and is drawn as a transparent overlay over the paused live scene through the
render backend, so it works with both the software renderer and Vulkan
`--present`.

- `Save Game` opens the Save-mode save list (`New Save` first, then the current
  character's existing saves). Choosing a row opens the save-name prompt
  (`Please name this saved game.`, pre-filled with the current location name).
  Confirming writes a patched save into the portable `saves/` root, briefly
  shows the centered `Saving game...` banner (the game stays paused), then
  resumes.
- `Load Game` opens the normal Load screen; choosing a slot relaunches the
  viewer at that save when hosted by `dao-game`.
- `Exit Game` shows the confirmation dialog (`Are you sure you want to quit
  the game in progress and return to the main menu?`); `Exit` ends the area
  and returns `dao-game` to the main menu in the same window.
- `Options`, `Player Profile` and `Delete Save` are present but not wired yet.
- `bake_menu.py --mode start` also runs `bake_pause_menu.py`, which bakes the
  pause chrome and focus plaque from `mainmenu.gfx`. Run `dao-area-view` with
  `--load-save <savegame.das>` to test the save flow end to end.

## Save-select menu

`Load Game` in `dao-game` opens the save-select layout extracted from
`saveload.gfx` (1024x768 layout centred at 1:1 on the 1920x1080 glass). It
lists discovered saves newest first, shows the selected slot's `screen.dds`
thumbnail, character name, location, time played, last played time and story
text, and draws Switch Character / Load Game / Delete Save / Cancel buttons.
Up/Down select, Left/Right/Tab cycles characters, Enter loads the selected
slot through `dao-area-view --load-save`, Esc returns to the main menu.
`bake_menu.py --mode start` bakes the backdrop and button/slot art through
`bake_save_menu.py`.

## Portable saves

By default the reimplementation keeps saves in a portable, gitignored `saves/`
directory next to the project/executable (Documents-shaped:
`Characters/<name>/<name>.xml` and `Saves/<slot>/savegame.das(.met)`). Override
the location with `DAO_SAVES=<dir>`; `dao-game` also accepts `--documents <dir>`
or `DAO_DOCUMENTS=<dir>`. List slots with `./native/build/dao-saves`; import an
existing save with `./native/build/dao-save <source.das> --portable-slot
<Character>/<Slot>`; save runtime state into a portable slot with
`./native/build/dao-area-view ... --load-save <base.das> --save-slot
<Character>/<Slot>`. Saves and `*.das` files are gitignored and must never be
committed.

## Repository layout

| Path | Purpose |
|---|---|
| `native/` | C++20 runtime, tools, shaders, tests and vendored Jolt Physics |
| `src/dao_port/` | Python readers, oracles and validation utilities |
| `tests/` | Python tests; image/format dependent tests skip cleanly without `DAO_ROOT` |
| `native/tests/` | Native unit and integration tests (`ctest`) |
| `native/tools/` | Format scanners, validators, renderers and test helpers |
| `docs/` | Getting started, development reference and phase documents |
| `docs/images/` | Area and cutscene showcase renders |

## Contributing

Contributions are welcome. Start with [`AGENTS.md`](AGENTS.md) (project rules),
[`docs/getting-started.md`](docs/getting-started.md) and
[`docs/development.md`](docs/development.md) (tools and validation commands).
Keep the native C++ output byte-compatible with the Python oracle digests, add
tests for format changes, and never commit game executables, assets, saves or
extracted dumps. If a third-party file is unclear, check the policy in
`AGENTS.md` and record it in `THIRD_PARTY.md`.

Dragon Age: Origins is a trademark of BioWare/Electronic Arts. This is an
independent compatibility project and is not affiliated with or endorsed by
them.
