# Phase 27 — GUI inventory (Scaleform `.gfx`)

Status: complete inventory and container/tag reader in Python
(`native/tools/scan_gfx.py`). Rendering (shapes, text, images) does not exist yet — it is
the next block.

## Installation inventory

Full index: **225,128 names**, 55 extensions. Resources relevant to the UI:

| extension | no. | what it is |
|----------|----|---------|
| `.gfx` | 68 | Scaleform movies of the interface (menu, HUD, dialog, maps) |
| `.ttf` | 2 | `nogard.ttf`, `nogard_text.ttf` (loose font in `gui.erf`) |
| `.xml` | 702 | material descriptors (`*.mat.xml`), states (`*.sta.xml`) and texture atlas (`atl_*_dat.xml`) |
| `.dds` | 39,839 | textures, including UI atlases |
| `.gda` | 3,488 | 2DA tables |
| `.fxo` / `.fxe` | 544 / 59,634 | effects (VFX), not UI |

There is no `.swf`, `.gui`, `.bik` or audio extension in the index. That is:

- the interface is **entirely Scaleform GFx** (68 movies), including `mainmenu.gfx`,
  `startmenu2.gfx`, `optionsmenu.gfx`, `credits.gfx`, `login*.gfx`;
- there is no indexed Bink video — the opening does not depend on a video decoder;
- there is no indexed audio bank (to be investigated separately).

## `.gfx` format

`mainmenu.gfx` starts with `CFX\x08` + `u32` (uncompressed size) and a zlib stream. The
decompressed payload is a **headerless SWF**: it starts directly at the frame RECT,
followed by the frame rate (8.8 fixed), the frame count and the list of standard SWF tags
+ GFx extensions (`>= 1000`).

Example (`mainmenu.gfx`): 60 fps, 10 frames, 147,456 B decompressed, 276 tags —
`DefineSprite=92`, `ExportAssets=65`, `DoInitAction=65`, `DefineShape=12` (+2/3),
`GfxExternalImage=11`, `DefineEditText=4`.

Exported symbols: `__Packages.MainMenu`, `__Packages.GUISystem`, `__Packages.SoundEvents`,
`Background`, `LoginWidget`, `PushButton*`, `Scrollbar*`, `TextField`. `startmenu2.gfx`
(274 frames) exports the module buttons and the `dxt1_cloud*.jpg/png` backgrounds — the
menu background is 2D (GFx images), not a 3D scene.

Fonts: `fonts_xx-xx.gfx` per language (they contain `DefineFont3`), plus `nogard.ttf`.
Atlas: `atl_startmenu2_dxt1_dat.xml` / `atl_startmenu2_dxt5_dat.xml` map
`startmenu2_*.dds`. UI materials: `guimaterial.mat.xml`, `guiquadmaterial`, `mixgui*`
(quad shaders).

## Reader (`native/tools/scan_gfx.py`)

- `decompress_cfx`: validates `CFX`, inflates the zlib.
- `read_header`: fps, frames, tag offset.
- `iter_tags`: short/long tags until `End`.
- `exports`: `ExportAssets` (id + name) and `SymbolClass`.
- `--gfx <name>`: details one movie; with no argument, scans all 68.

Scan: **68 files, 0 errors, 38,459 tags**;
`DefineSprite=8,683`, `PlaceObject2=6,374`, `ShowFrame=6,304`, `ExportAssets=5,256`,
`DoInitAction=5,045`, `DefineShape=2,427` (+106 `Shape3`), `GfxExternalImage=2,014`,
`DefineEditText=706`.

Tests: `tests/test_gfx.py`.

## Plan for the first screen

1. **Done**: `CFX` container, header and tags.
2. Shapes: `DefineShape/2/3/4` (edge lists) → triangles with fill/bitmap.
3. Sprites: `DefineSprite` + `PlaceObject2/3` (matrix, depth, ratio).
4. Text: `DefineEditText` + `DefineFont3`/`DefineFont2` (glyphs) or `nogard.ttf`.
5. External images: `GfxExternalImage` + `atl_*_dat.xml` + `.dds`.
6. Rasterize with the existing z-buffer (2D quad) → PNG of `mainmenu.gfx`.
7. Then: menu input/state, sound and the rest of the front-end.

## Frame reader (in progress)

`src/dao_port/gfx.py` implements the `CFX`→SWF→tags path, display lists
(`DefineSprite`/`PlaceObject2`), shapes with solid fill (partial), external images
(`GfxExternalImage`, id + width/height + name) and a software rasterizer (even-odd fill
with alpha and affine image sampling), with PNG output. `native/tools/render_gfx.py`
renders the first frame and `--contact` builds a sheet with the movie's images.

Successfully verified:

- `GfxExternalImage` read correctly (e.g. `MainMenu_I1C.dds`, 294×57);
- names resolved through the atlas `atl_shared_dxt5_dat.xml` → pages
  `atl_shared_dxt5_*.dds`, cropped and decoded;
- contact sheet of `mainmenu.gfx`: 10 images, 1413×1688, showing the real menu art
  (button bars, filigree, emblem) — `native/build/scratch/mainmenu_images.png`.

It still does **not** render the menu frame: shape decoding is partial. Diagnosis across
476 `DefineShape` of the 68 movies: 85 produce polygons, 391 come out empty, 1,220 overrun
the bitstream and ~300 hit unexpected fill codes (0x14, 0xd5, …). That is, the
alignment/reading of the shape records (and of the bitmap/gradient fills) is not yet
correct; without that, `mainmenu.gfx` yields only the background.

Next step: fix the parsing of the records (`SHAPERECORD`, `FILLSTYLEARRAY`) against the
specification, draw bitmap fills through the atlas and then text
(`DefineEditText`/`DefineFont3`).

Diagnosis of an isolated case (shape 10, 64×64 green square of the `mainmenu.gfx`): fills
and `NUMFILLBITS` match (1 fill RGB 0,204,0; fb=1, lb=0) and the `MoveTo` decodes exactly
(1280,1280), the bottom-right corner. The first edge should be δx = −1280 (0xB00 in
12 bits), and that pattern appears in the bitstream **exactly 2 bits after** where the edge
header (type 1 + straight 1 + `NumBits` 4) ends.

The 2-bit experiment: applied over the **2,424** shapes of the 68 movies. Skipping 2 bits
in the edge header makes the result worse (227 → 171 shapes with points; 40 → 46 closed)
and aligning the fill matrix or using RGBA in v1 changes nothing. Hypothesis rejected;
the deviation seen in shape 10 is local, not global.

Pragmatic pivot: the shape **headers** (bounds + `FILLSTYLEARRAY`) are reliable, and the
bitmap fill ids match the `GfxExternalImage` ids (e.g. shape 29 → bitmap 28, bounds
5880×1140 = 294×57 px). The reader now keeps bounds and fills even when the records
overrun and composites each bitmap over the bounds rectangle. The first frame of
`mainmenu.gfx` now shows the mirrored side ornaments and a bottom bar, but still without
the central panel, buttons and text — the edge records and the bitmap fill matrix still
need to be actually decoded. Artifact: `native/build/scratch/mainmenu.png`.

## Regression harness

`native/tools/check_gfx_shapes.py` scans the 68 movies and measures the shape decoder: how
many reach `End`, how many produce polygons, how many polygons close and the error
distribution.

Current state (after the edge fix):

    shapes 2461 · complete 2286 (92.9%) · with_polygons 551 · closed 550
    codes 2=2292 32=101 83=37 22=31
    errors overrun x72 | fill 0xb7 x17 | 0x1 x9 | 0xa0 x8 | 0x80 x5 ...

**Root cause found**: the SWF straight edge carries `GeneralLineFlag` and, if it is 0, a
`VertLineFlag`; the delta of the axis that does not change **is not stored**. The reader
always read two deltas, which misaligned the bitstream in almost all shapes. With the
correct rule, shape 10 (64×64 square) decodes exactly the four points of FFDec's SVG.

How it was found: reading the JPEXS/FFDec reference implementation
(`StraightEdgeRecord`/`StyleChangeRecord`, LGPL) **only as format fact**; the port's code
is its own. The harness and the exported SVGs serve as a regression test.

Previous negative results (kept so as not to repeat them): extended counts in
little-endian, `NEWSTYLES` alignment, fixed fill-index width and skipping 2 bits in the
edge — none improved the index.

Remaining (7%): shapes with v4 line styles (`DefineShape4`) and some non-solid fills still
hit unexpected codes (0xb7, 0xa0, 0x80).

## External oracle (FFDec) and what it revealed

The shape decoder was compared with FFDec/JPEXS 21.0.0 (Java), installed only in
`native/build/scratch/tools/` (outside git). Flow:

    # 1. rebuild SWFs from the CFX container
    native/tools/extract_gfx.py "<root>" mainmenu.gfx mainmenu.swf
    native/tools/extract_gfx.py "<root>" gfxfontlib.gfx gfxfontlib.swf   # font import

    # 2. export oracles
    java -jar ffdec.jar -export frame  out/frames  mainmenu.swf
    java -jar ffdec.jar -export shape  out/shapes  mainmenu.swf
    java -jar ffdec.jar -export script out/scripts mainmenu.swf

Findings:

- the `gfxfontlib.swf` import must be next to the file (otherwise FFDec asks for the
  file); rebuilding it solves this.
- **the static frames are placeholders**: FFDec renders frame 1 as red blocks, not as a
  menu. The menu is assembled in ActionScript 2 at runtime.
- `-export script` produces **92 AS2 scripts**, including `__Packages/MainMenu.as`
  (`class MainMenu extends Scene`), `__Packages/GUISystem.as` and the framework
  `GUI.FocusContainer.*`. `MainMenu.StartScene_Default` creates contexts, geometric
  containers and calls `ExternalCommands.*` (engine API).
- `-export shape` gives the exact geometry per shape (e.g. `10.svg` = 64×64 square
  `#00cc00`, deltas −1280,0 / 0,−1280 / +1280,0 / 0,+1280 in twips), which serves as an
  oracle to fix `SHAPERECORD`.

Scope consequence: the title screen depends on (a) rendering shapes/text and (b)
interpreting AS2 (or reimplementing the `GUI.FocusContainer` framework and the
`ExternalCommands` API). It is not only a format problem.

## Text (`DefineEditText` / `DefineFont3`)

- `parse_edit_text` is verified by test (id, bounds, 16-bit flags, fontId, height, RGBA
  color, layout, text). In `mainmenu.gfx` there are 4 fields, e.g.: `?LOGIN?` in
  `<p align="left"><font face="$TitleFont" …>` markup, font 6.
- Fonts come by import: `ImportAssets2` → `gfxfontlib.swf`; `link_imports` maps
  `$TitleFont` (id 1) and `$BodyFont` (id 2) from the library. Fixed the **little-endian
  UI32** offset defect (font id 1 was not parsing).
- `parse_font` extracts glyphs (shape records, no style arrays), the code table, advances
  and `ascent/descent`; the em unit is 20480 for `DefineFont3`.
- **Pending**: the glyph geometry is solved — the font offsets are relative to the **start
  of the offset table** (not the start of the tag) and the code table to the same base; the
  glyphs use `numFillBits=1/numLineBits=0` and **Y grows downward**. `L` = 268 points,
  `M` = 722; a drawing test produces 2,098 pixels on a test screen. In the static frame of
  `mainmenu` no text appears: the two reachable fields are markup (`?LOGIN?`) of the login
  widget, probably hidden in frame 0. Still missing: handling alignment/margins, kerning
  and `<font size/color>` from the markup.
- **Bug found along the way**: `DefineSprite` loses state between frames — fixed:
  `PlaceObject2`/`3` without a character (moves) now merge into the slot instead of
  replacing it (`has_character/has_matrix/has_ratio`), and `char 0` disappeared
  (mainmenu 0/407, load_town 0/4728, load_light 0/96).
- **UI from the timeline itself (toward 1:1)**: the positions are not invented — the clips
  are already in the movie (`ResumeGame_mc`, `SaveGame_mc`, …) and the AS2 only does
  `SetText(Localization.Strings.LOC_*)`. `Placement` now carries the **instance name**
  (PlaceObject2/3 `HasName`) and `_draw_display` accepts `labels` (replaces the text with
  the ancestor's name) and `frame_overrides` (chooses the sprite's frame, e.g. `Menu_mc`
  frame 12, where the menu has already slid in). Also fixed the unit error: matrices came
  in twips and the points already in pixels, which threw nested text/objects off-screen.
  Result verified in `mainmenu.gfx` (it is the pause menu, not the title screen): six
  buttons at the timeline positions, labels coming from the **talk table** (`Resume Game`,
  `Save Game`, `Load Game`, `Options`, `Player Profile`, `Exit Game`). Pending: black
  rectangle (bitmap fill without geometry) and the login widget in the corner.
- **Title screen** is `startmenu2.gfx`: New Game/Load Game/Options/DLC/Credits/Quit
  buttons (`StartMenu.as`). Verified by render: background (clouds + sword), logo and
  labels at the timeline positions. Along the way, fixed: GPEX image names (two strings
  with size — origin + atlas page), root frames (274; the loop was reusing the
  `DefineSprite`'s `frame_count`), and **color transform** (`CXFORMWITHALPHA`: per-placement
  alpha mult/add, inherited). Since the menu reveal is an AS2 tween, the static frame uses
  state overrides (`BlackContainer` 0, buttons/logo 1) documented in the profile.
- **Masks and blend**: implemented `ClipDepth` (PlaceObject2/3; the masked depth range is
  rendered into a buffer and composited by the mask shape's coverage) and `BlendMode`
  (`multiply`/`screen`/`add`) on images and in the bitmap fill. Even so the
  `startmenu2.gfx` logo comes out over a beige rectangle: it is shape 179 with a
  `startmenu2_IB2.dds` bitmap fill (no alpha in the atlas and no blend in the placement);
  forcing `multiply` did **not** solve it — it is an alpha mask at another level (probably
  the `LogoG_mc` sprite clipped by `182`/`181`, which is another animation). Pending.
- **Bitmap fills: geometry solved (97.9%)**. Root cause of the misalignment: the
  `LINESTYLEARRAY` starts at a **byte boundary**, so up to 4 padding bits remain after the
  last fill MATRIX (shape 207 gave `numFillBits=0`). Fixed `_read_styles_stream` (align
  before the line count and at the end) and `StateNewStyles` (align + `close_all()` before
  swapping the fill table). Harness: **2,410/2,461 complete (97.9%)**, **2,390 with
  polygons** (was 551), 2,389 closed; shape 207 now matches FFDec's SVG (four bands with
  bitmaps 2/3/4). Unit test covers the padding.
- **Per-bitmap compositing now uses MATRIX + stencil (and works)**. The final error was one
  of units: the fill MATRIX is in twips, so in pixel space it must be divided by 20 in
  **all** terms (a,b,c,d,tx,ty), not only in the translation. With that, the `startmenu2`
  background (four atlas bands scaled ≈24.4 to fit in 2,495 px) covers the stage again,
  and the scenery (clouds, cliff, sword) appears in the static frame. What remains is the
  white rectangle behind the logo (`startmenu2_IB2.dds`), which is art/blend specific to
  the logo, not to the compositing.
- **White layer behind the logo (cloud)**: `dxt1_cloud2.png` is not a uniform matte (mean
  125, 34% of pixels >235) and the placement is a `PlaceObject2` **without** blend or
  color transform, so drawing it opaque is what the SWF says. Forcing `multiply` removes
  the white band (2,656 → 143 light px at the top) but darkens the scene; no AS2 script
  mentions `blendMode`. Hypothesis: the layer is a cloud matte used by the
  runtime/shader, not by the display list. Current white band: bbox 246..1022 × 0..274,
  coinciding with the stretched cloud2 band.
- **Button states**: `RollOver_mc` is the normal-state art (it contains the
  `ButtonText_MC`); `Down_mc`/`Disable_mc` are overlays that the AS2 turns on by state. The
  render uses `hidden` for Down and `only_under` to draw `Disable_mc` only under
  `LoadGameButton` (no save), plus `dimmed` for the text. Also fixed: `align=1` (right) now
  positions the text (before, only `align=2` was handled) and the injected label uses the
  theme gold instead of the markup-template color (`#331a00`). Result verified: gold list,
  right-aligned inside the bars, with "Load Game" dimmed.
- **Focus/hover**: the gold glow is the **last frame** of the button art (sprite `140`,
  frame 13, where clip 139 comes in). Implemented `focus=(ancestor, {char: frame})` and the
  profile uses `NewGameButton` → frame 13, reproducing the highlight of the first entry.
- **Resolution/16:9**: `menu_shell --size 1920x1080` renders on the target stage with
  behaviors equivalent to `ScaleToScreen` (stretched background) and `AlignedLayout`
  (`StartButtons` bottom right, login bottom left), using the delta between the authored
  stage (1024×768) and the target. Without `--size` the movie stays native. `--stretch`
  does bilinear resampling (`resize_rgba`) when one only wants to scale.
- **Comparison with retail screenshot (16:9, 48×27 grid)**: mean difference per channel
  18/255 with `Cloud2_mc` hidden. The `multiply` alternative on the cloud layer lowers it
  to 14.7, but leaves a visible rectangular border in the sky (the texture does not cover
  the stage), so the choice was to hide it. Regions: left 41 vs 35, top-right 58 vs 27
  (lighter sky — probably console gamma/vignette), bottom 11 vs 7.
- **FFDec as oracle of the static frame**: the frame export of `mainmenu.gfx` comes out as
  flat red/gray rectangles — FFDec also does not resolve GFx external images (bitmap fills
  become placeholders). That is, the geometry (two mirrored blocks) matches our render, but
  neither reproduces the final art: the real content is assembled by AS2.

## Distance to the title screen

- The UI format is identified and the tag stream is readable; the shape/text/image renderer
  is missing (the largest block).
- There is no indexed video or audio: the visual "boot" does not depend on Bink; the menu
  sound is left for later.
- With the 2D renderer, a static frame of `mainmenu.gfx` is the first verifiable artifact
  of the title screen.

## Python renderer performance

Measurement of `menu_shell.py --mode start` (1024×768, `startmenu2` stage, 20 atlas pages):

| stage | time |
|---|---|
| resource index | 1.7 s |
| `startmenu2.gfx` parse | 0.5 s |
| drawing (rasterization) | ~5 s |
| **DDS decoding + digest** | **~60 s** |

The bottleneck was not the rasterizer: 60 s of 67 s were DDS. Two causes: `ImageLoader`
paged each atlas **twice** (`read_dds_bytes` already decodes for the digest and the caller
decoded it again) and the FNV-1a64 digest in Python walked every pixel (8 s).

Fixes: `read_dds_bytes(..., digest=False)` skips decoding+digest for those who decode on
their own, and `ImageLoader` keeps an on-disk cache of the pages already decoded
(`native/build/scratch/dds_cache`, ignored by git).

Result: **45 s → 24 s** (first run) and **9.4 s** with texture cache; the PNG output is
identical byte for byte.

Note: this is the oracle/validation tool, not the runtime. The execution path is C++; any
performance requirement belongs to it.

## 10. The first playable shell (`dao-game`)

The menu was already drawn correctly by `native/tools/menu_shell.py`, but only as a static
frame produced by a Python tool. To **play** it, an application is missing: a window that
shows the menu, accepts keyboard input and enters the world.

An explicit **bake** was adopted (recorded decision): the runtime still does not have a
Scaleform interpreter, so `native/tools/bake_menu.py` draws the frame with `menu_shell.py`
itself and writes three files that C++ loads without GFx:

```
<prefix>.png    readable frame, for human inspection
<prefix>.rgba   RGBA8 at stage size (1024x768)
<prefix>.rows   stage + one line per button: clip|text|x|y|w|h
<prefix>.json   the same, in JSON, for tools
```

The lines are **not** detected in the pixels: the first attempt did that and failed — the
logo and the battlefield are as light as the gold text, and `LoadGameButton` (dimmed) fell
below any threshold that preserved the others. The positions come from the movie itself: a
walk of the display list with matrix composition up to the profile's root frame, recording
the named clips.

Measured in `startmenu2.gfx` (root frame 40): the six buttons are at x = 604 and y = 388
(`NewGameButton`), 422 (`LoadGameButton`), 490 (`DownloadableContentButton`), 558
(`OptionsButton`), 592 (`CreditsButton`) and 626 (`QuitButton`, in twips/20).
`ResumeButton` (y = 354) does not appear because the profile hides it without a save.

The runtime is `native/tools/dao-game.cpp`:

```
dao-game <root> --menu native/build/menu/title [--area <name>] [--shot out.bmp] [--frames N]
```

- draws the menu frame into an SDL texture and composites the focus mark **on the CPU** (so
  that `--shot` records exactly what the window shows, including on the `dummy` driver);
- ↑/↓ (or W/S) move the focus, Enter activates, Esc exits;
- **Loading screen:** entering an origin first presents the game's loading screen
  baked from `load_town.gfx`: parchment-map plate (`load_town_I51.dds`), multiplied
  blood decals (`load_town_I29/I2C/I47.dds`), the interlaced knot emblem
  (`load_town_I5A/I57.dds` at the movie's own `(479,358)` origin), a gameplay hint
  from `vlowlevelloadhints.gda` + the talk table at top center (`<InventoryKey/>`
  → `(I)`, etc.), and `Loading...` at bottom center, set in a serif FreeType face.
  `native/tools/bake_loading.py` writes `loading.{png,rgba,base,emblem,stage,hints}`
  and `bake_menu.py --mode start` runs it automatically. The loading screen is
  threaded and animated: CPU scene loading runs on a worker thread inside a
  suspended `AreaViewTask` coroutine while the main thread pumps SDL events and
  redraws the loading screen (slowly rotating knot emblem + cycling `Loading...`
  dots) until the coroutine reaches its handoff point; the main thread then destroys
  the loading renderer and resumes the same coroutine for Vulkan and the interactive
  loop. The window title becomes `Dragon Age: Origins` and stays responsive.
  `--loading-shot out.bmp` previews the composed screen headlessly,
  `DAO_LOADING_HINT=0..4` selects a hint, and a dark placeholder is used when the
  baked files are absent. **Known gap:** the loading screen still needs work —
  the end-of-load transition is unpolished and the spinning circular emblem
  visibly expands when loading ends (recorded in `PROJECT_STATE.md`).
- **New Game** opens the area viewer **in the same process and SDL window**
  (`dao::runtime::run_area_view`, default area `bhn100ar_castle_cousland`, the Human
  Noble origin — the two measured origin areas load: 57 creatures in Castle Cousland,
  5 in the Harrowing `bhm500ar_tower_harrowing`); the menu renderer is destroyed first
  and the viewer reuses the existing `SDL_Window`, so closing the window exits the game
  with no second window or child process. `Quit` closes the window; `Load Game` warns
  that there is still no save; the others say they are not wired up.
- `--dry-run` prints the equivalent standalone command that New Game would run and
  `--activate` injects an Enter — so the menu → area path is verifiable without a
  window. `--viewer <path>` overrides only that printed path.
- `dao-area-view` remains the standalone CLI; it links the same `dao-area-view-lib`
  with a thin `main`. A GPU fallback retries the software renderer on the same window.

Verification: `SDL_VIDEODRIVER=dummy` + `--frames 2 --shot native/build/scratch/game_menu.bmp`
produces the title with the gold mark to the left of *New Game*; `--activate --dry-run`
prints `dao-area-view … --area bhn100ar_castle_cousland --interactive`. The real window
uses whatever driver SDL picks (here, `wayland`); the headless verification exists so as
not to depend on a graphical session.

## 11. Text in the runtime: own font (`dao/ui/font5x7.hpp`)

The game draws text with glyphs **inside** the Scaleform movies, which this port does not
execute. Until now the runtime had not written a single letter — the menu only showed text
because the frame came baked from `menu_shell.py`, and the origin choice communicated with
squares and a window title.

Now there is a 5x7 font of the project's own (`native/include/dao/ui/font5x7.hpp`): glyph
table, 6-column advance, opaque `draw_text` and `draw_text_blended` (alpha over the scene).
It covers `A-Z`, `0-9`, space and the punctuation the HUD uses; lowercase folds to
uppercase.

Use today:

- `dao-area-view`: HUD with area, mode (FLY/WALK), frame, eye position, player position,
  distance traveled and blockers, plus the controls line at the bottom. It goes out both
  in `--offscreen` (MODE STILL) and in the interactive window, and enters **before** the
  texture packing, so what is seen in the window is what comes out in the BMP.
- `dao-game`: the origin choice stopped being six squares and now lists
  `1 HUMAN NOBLE bhn100ar_castle_cousland` … with the choice in gold and the rest in gray.

A detail that cost one iteration: `Surface::rgba` is **top-down** (`write_bmp` flips it
when writing, because BMP is bottom-up); the first HUD came out with the gold line at the
bottom.

Test `dao-font-tests` (ctest) pins down the essentials of a hand-written font: the glyph
lights exactly the bits of the table, lowercase folds, the advance scales with the size,
clipped text does not write outside the image and an unknown character advances instead of
hanging.
