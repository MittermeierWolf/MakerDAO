# Development, tools and validation

This is the extended contributor reference. For installation, build and first-run steps see
[`getting-started.md`](getting-started.md). For the live plan and completed phases see
[`../PROJECT_STATE.md`](../PROJECT_STATE.md).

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

# MO2-style profile: enabled mods + overwrite are merged over the read-only install.
PYTHONPATH=src python3 -m dao_port.resource_manager "<root>" \
  --mo2-instance /path/to/mo2 --profile Default \
  --resolve shared_override.utc --read --pretty

native/build/dao-resource-manager "<root>" \
  --mo2-instance /path/to/mo2 --profile Default \
  --resolve shared_override.utc --read

# Explicit mods/modlist/overwrite without ModOrganizer.ini
native/build/dao-resource-manager "<root>" \
  --mods /path/to/mods --modlist /path/to/profiles/Default/modlist.txt \
  --overwrite /path/to/overwrite --resolve modded_gui.gda --read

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
resolved container, and geometry count. `--mo2-instance <dir> [--profile <name>]`
or `--mods/--modlist/--overwrite` enable the MO2-style overlay: enabled mods by
`modlist.txt` priority and the overwrite folder shadow the base install at
case-insensitive relative paths, loose files under an `override` directory
resolve as layer `override`, and mod addin manifests supply `UID`/`Priority`
while the modlist row owns `Enabled`. The parity check `mod_stack` runs both
implementations against a synthetic MO2 fixture.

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
native/build/dao-cutplay "<root>" --cut 113900.cut --time 1.0 --verbose   # stage playback sample
# Combined new-game intro/gameplay pass: script LoadCutscene requests play once
# inside the loaded area (session state carries flags to later passes)
SDL_VIDEODRIVER=dummy native/build/dao-area-view "<root>" --area bhn100ar_castle_cousland \
  --play-cut-requests --opening-talk bhn100cr_father --frames 10 --interactive --width 160 --height 90
# --queue-cut <name.cut> appends an origin intro hint after script requests (deduped)
PYTHONPATH=src python3 native/tools/compare_cutplay.py "<root>" --limit 60
# headless cutscene frame with the authored camera and posed cut actors
SDL_VIDEODRIVER=dummy native/build/dao-area-view "<root>" --area arl150ar_tavern \
  --cut 113900.cut --cut-time 1.0 --offscreen native/build/scratch/cut.bmp --width 1280 --height 720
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
# interactive area (one reused SDL window; add --present for the Vulkan swapchain)
native/build/dao-area-view "<root>" --area den360ar_slaver_compound --interactive \
  --rooms --props --player player_placeholder_elf_m --waypoint den360wp_player --present
# headless placeable USE check: runs the door's EventScript and loads its destination
native/build/dao-area-view "<root>" --area den360ar_slaver_compound --use den360ip_to_alienage \
  --rooms --props --player player_placeholder_elf_m --offscreen transition.bmp --limit 1
# debug-only noclip: gated by --debug; N toggles flying through objects (--debug-noclip starts active)
native/build/dao-area-view "<root>" --area den360ar_slaver_compound --interactive \
  --rooms --props --player player_placeholder_elf_m --waypoint den360wp_player --debug
# live audio: debug mixer/triggers and optional raw 48 kHz stereo S16 dump
SDL_AUDIODRIVER=dummy DAO_AUDIO_DEBUG=1 \
  DAO_AUDIO_DUMP=native/build/scratch/audio.raw \
  native/build/dao-area-view "<root>" --area bhn100ar_castle_cousland \
  --interactive --rooms --props --player player_placeholder_elf_m \
  --waypoint bhn000mn_pantry --frames 250 --width 80 --height 45
ffmpeg -hide_banner -f s16le -ar 48000 -ac 2 \
  -i native/build/scratch/audio.raw -af volumedetect -f null -
```

Validators (exit non-zero on any divergence, including oracle/native row-count
mismatches): each self-comparing harness prints a `TOTAL` line with oracle and
native counts plus matched/mismatched/only/error counts, and returns non-zero
unless every field agrees. `docs/divergences.md` is the live ledger of known
open mismatches.

Run every manifest check through the single runner:

```bash
PYTHONPATH=src .venv/bin/python native/tools/parity.py --list
PYTHONPATH=src .venv/bin/python native/tools/parity.py --root "<root>" --skip-slow
PYTHONPATH=src .venv/bin/python native/tools/parity.py --root "<root>" --only gff3_hash
```

`native/parity_manifest.json` names each check's reader, sample, digest, count
and ordering invariants. `--saves` supplies the savegame check and
`--documents` the save-slot discovery check.


Slow full-installation emitter sweeps accept `--workers N` (default
`min(8, cpu)`; `1` runs the original sequential path) and produce the same
sorted rows either way:

```bash
PYTHONPATH=src .venv/bin/python native/tools/compare_area_collision_scan.py \
    "<root>" --workers 8 > /tmp/python.tsv
```

See `docs/native/phase-55-parallel-sweeps.md`.

Formatter/linter configuration lives in `.clang-format`, `pyproject.toml`
(`ruff` and incremental `mypy`) and `.pre-commit-config.yaml`:

```bash
.venv/bin/python -m pip install -e ".[dev]"
.venv/bin/ruff check .
.venv/bin/ruff format path/to/file.py
clang-format -i native/src/path/file.cpp
.venv/bin/mypy --config-file pyproject.toml
.venv/bin/pre-commit run --files <changed files>
```

Existing C++/Python files are not mass-reformatted; the hooks format touched
files. See `docs/native/phase-53-formatters.md`.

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
PYTHONPATH=src python3 native/tools/render_scene.py      "<root>" --write-reference  # first run captures the local baseline
PYTHONPATH=src python3 native/tools/render_scene.py      "<root>"
PYTHONPATH=src python3 native/tools/scan_dialog.py       "<root>"   # .dlg oracle
PYTHONPATH=src python3 native/tools/scan_gfx.py          "<root>"   # .gfx inventory (Scaleform)
PYTHONPATH=src python3 native/tools/render_gfx.py        "<root>" mainmenu.gfx menu.png   # first frame
PYTHONPATH=src python3 native/tools/menu_shell.py        "<root>" start.png  # assembled start screen
PYTHONPATH=src python3 native/tools/bake_menu.py        "<root>" native/build/menu/title  # title/pause/save/loading/journal/inventory art
PYTHONPATH=src python3 native/tools/bake_journal_menu.py "<root>" native/build/menu  # journal.gfx UI art only
PYTHONPATH=src python3 native/tools/bake_inventory_menu.py "<root>" native/build/menu  # inventory.gfx UI art only
PYTHONPATH=src python3 native/tools/bake_chargen_menu.py   "<root>" native/build/menu  # chargen.gfx chrome + 439 icons
PYTHONPATH=src python3 native/tools/bake_hud.py          "<root>" native/build/menu  # main HUD portraits/navbar/minimap art
PYTHONPATH=src python3 native/tools/check_gfx_shapes.py  "<root>"   # shape harness
```

In-game UI (`dao-game`/`dao-area-view --interactive`): Esc opens the pause
menu; J opens the journal (Esc/J closes it). Journal keys: Left/Right/A/D/Tab
switch tabs, Up/Down/W/S move rows, Enter toggles a group or makes the selected
current quest active, PageUp/PageDown scroll the list; mouse hover/click covers
tabs, rows, close, Make Active / Mark All as Read and the wheel scrolls the
list or the description under the cursor. `bake_menu.py --mode start` bakes the
journal assets alongside pause/save/loading (`native/tools/bake_journal_menu.py`
also runs standalone); details in `docs/native/phase-72-journal-ui.md`.
`I` (or the HUD Inventory button) opens the inventory book: Left/Right/A/D/Tab
switch the seven category tabs, Up/Down/W/S move the item selection, PageUp/
PageDown scroll, Enter cycles the sort picker, Esc/I or the red X closes;
mouse hover/click covers tabs, rows, char-select arrows, sort picker, equipment
slots, padlock and close. `bake_menu.py --mode start` also bakes
`inventory_*.rgba` via `native/tools/bake_inventory_menu.py`; details in
`docs/native/phase-135-inventory-ui.md`.
The main in-game HUD (party portraits with health/resource arcs, nine-icon top
menu bar, minimap built from the ARL navigation grid) uses art from
`native/tools/bake_hud.py`; without those baked files the viewer falls back to
the debug text HUD.  Click portrait rings to switch the controlled member
(F1–F4 also work), click Journal/Main Menu in the top bar to open those
screens, and click the minimap zoom button to cycle the map window; details in
`docs/native/phase-109-main-hud.md`.

Character Generation: New Game opens the native chargen screens (when
`chargen_base_*.rgba` / `chargen_icon_*` exist under `native/build/menu`; the old
origin picker remains as fallback). Mouse and keyboard drive Gender/Race/Class/
Background, Appearance shell/name edit, Attributes, Skills, Spells/Talents and the
difficulty dialog; Play starts the matching origin. Tables load from
`gender/race_base/raceicons/cla_data/backgrounds/background_names/background_desc/
background_icons/properties/difficulty/guitypes/abi_base/background_defaults.gda` via
`dao::content::load_chargen_data`. `native/build/dao-chargen-shot "<root>" <out_dir>
native/build/menu` renders every screen to BMP and prints the loaded table counts for
inspecting data without the shell. The Appearance Preset cycles the 9 shipped head
presets per race/gender from `chargenmorphcfg.xml`; Play passes the chosen morph as
`--player-morph` plus `--hero-gender/--hero-race/--hero-class/--hero-name`,
`--hero-background`, and the repeated `--hero-property id=total` /
`--hero-ability id` flags for the selected attribute totals and starting/purchased
abilities, so the new-game script runtime sees the character-creator choices.
The Appearance Voice group lists `playersoundsets.gda` voices filtered by race/gender
and forwards the selection as `--hero-sound-set` into the fresh save's player sound
set. The Appearance portrait circle renders the selected race/gender/preset head
snapshot and the left stage shows a full-body studio preview
(`viewer::render_paperdoll`); `dao-game` builds/renders both only when race/gender/
preset or a Portrait-group slider (pitch/yaw/distance/move LR/UD/background/
expression) changes. The Portrait group has seven working sliders backed by the
shipped `portraits.gda` default row and ranges; background colour uses a
provisional 20-entry palette. The Hair group now has working Hair/Beard/Hair Color/
Eyebrows/Stubble/Eyebrow Color sliders backed by `chargenmorphcfg.xml` catalogues,
driving the head preview via `HeadMorphOverrides`; the selected overrides also
travel on the viewer launch line as `--hero-morph` and apply to the in-game
gameplay body/HUD portrait. The Skin group now has working Skin Complexion, Skin
Tone, female makeup (Blush/Eye Shadow/Lip Color + Intensity), and Tattoo/Tattoo
Color/Tattoo Intensity sliders; `--hero-morph` accepts 6 hair tokens, 18 tokens
with the 12 extra skin fields, 25 adding the 7 eye shape/colour fields, or 35
adding the 10 nose shape/slider fields, 39
adding the 4 mouth slider fields, or 50
adding the 11 jaw/cheeks slider fields, or 53 adding the 3 neck/ears fields. Chargen appearance overrides persist in save field
16950 via the port `DMORPH1|<preset>|<spec>` envelope, and `--load-save` restores
them; embedded retail MORP GFF4 blobs are decoded with the shared morph parser
into the walking/cutscene player appearance. The Voice
group has a Test Voice button that decodes/plays the selected `ss_pc_*` FSB bank
sample via `decode_soundset_preview`/`VoiceAudioOutput::play_ui_preview`. The selected attribute totals and abilities (`--hero-property`,
`--hero-ability id:type`, plus `--hero-difficulty 0..3` for the
`GetGameDifficulty` script state) are also written into the fresh save's
`SavegameCreatureStats` property list and nested spell/talent/skill lists, and
restored into the script runtime when a save is loaded. Changed stats/lists are
rewritten by both C++ and Python `patch_save_bytes`. The Portrait-group settings travel as
`--hero-portrait pitch,yaw,distance,horizontal,vertical,background,expression`, are
saved in player-character fields 16332..16338, and drive the in-game HUD head
portrait on load (a `PLAYERPORTRAIT` canonical line appears only when non-default). Details and known gaps in
`docs/native/phase-136-chargen-ui.md` and
`docs/reverse-engineering/phase-136-chargen-ui.md`. `src/dao_port/gfx.py::_draw_display`
accepts an optional `hidden_chars` set of character ids for bake placeholder removal.

The first executable prototype is the content catalog in
`src/dao_port/content_catalog.py`. It reads local manifests without running the
game or installers:

```bash
PYTHONPATH=src python3 -m dao_port.content_catalog \
  "/path/to/Dragon Age Ultimate Edition" --pretty
```

Use `--enabled-only` to contain only items with `Enabled=1`. Without this option,
the catalog includes AddIns and Offers, including offers that do not have the `Enabled`
attribute.

In the analyzed installation, the catalog found 28 items, of which 19 are AddIns and 9
Offers, with 19 items explicitly marked as enabled.

## Repository principles

- Do not store the original executable, proprietary DLLs, assets, saves, or
  memory dumps.
- Do not commit reference frames, extracted textures/models or other
  binary-derived fixtures. A verification reference render is a local artifact:
  capture it from your own installation under `native/build/scratch/` (or pass
  `--reference <path>`) and leave it untracked.
- Documentation screenshots under `docs/images/` are allowed as explanatory
  renders produced by the native renderer; they are not assets, not a data
  source for the port, and should be regenerated when the renderer changes.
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
a directory of your choice outside the repository (for example `~/tools/opt`).

## Roadmap

Active work and the ordered next steps live in [`../PROJECT_STATE.md`](../PROJECT_STATE.md)
and the phase documents under [`docs/native/`](native/) and
[`docs/reverse-engineering/`](reverse-engineering/).

## Chargen live preview controls

The left-stage character in the character creator now idles in real time using
`mh_m.p.ani`; left-drag anywhere on the character stage rotates the turntable
around the vertical axis. Portrait settings still drive the circular 128px
portrait separately. `dao-chargen-shot` supports `DAO_CHARGEN_PREVIEW_YAW` and
`DAO_CHARGEN_PREVIEW_TIME` for deterministic rotated/posed captures, and
`DAO_CHARGEN_TIMING=1` logs preview render milliseconds.

`DAO_CHARGEN_FEMALE_PROBE=1` in `dao-chargen-shot` captures the female
human/elf/dwarf race-select previews before restoring the default male flow.

The Portrait Expression slider scrubs the retail `portrait_exp_m/f`
(`default.hm_exp.ani`/`default.hf_exp.ani`) clip into the circular 128px
portrait via `clip_skin_palette`; `dao-chargen-shot` now captures
`appearance_portrait_expression` at the slider maximum.

`DAO_CHARGEN_OUTFIT_DEBUG=1` logs the resolved chargen preview outfit
template; `DAO_CHARGEN_OUTFIT_PROBE=1` in `dao-chargen-shot` captures human mage,
human noble rogue and female rogue previews before restoring the default flow.

The chargen preview now attaches the origin/class primary weapon set
(sheathed socket via `PaperdollPart::model`); `DAO_CHARGEN_OUTFIT_DEBUG=1`
also prints `preview weapons: <count> socket0=<node>`. Dagger item tags
(`gen_im_wep_mel_dag_*`) resolve to `dagger_variation.gda`.

The chargen preview now renders the shipped `char_stage` room as a one-time
340x700 backdrop (`viewer/chargen_backdrop.cpp`); `DAO_CHARGEN_BACKDROP_DEBUG=1`
and `DAO_CHARGEN_BACKDROP_DUMP=<path>` in `dao-chargen-shot` expose the plate.

Chargen preview compositing (alpha over `char_stage` backdrop plus the
silhouette-derived contact/cast shadow) lives in
`viewer::composite_chargen_preview`.

Chargen UI: `render_head_portrait` has `bust` mode for the medallion;
`render_paperdoll` takes `bust` and `screen_offset_x` for the Appearance zoom /
Race-Gender right-shifted stage; slider styling lives in
`draw_appearance_slider_row` (track x 608..746, label x 772).

Chargen preview studio lighting (warm right/cool left key-fill) lives in
`render_paperdoll`; category list divider/selected ribbon is drawn in
`ChargenMenu::Impl::draw_appearance`.
