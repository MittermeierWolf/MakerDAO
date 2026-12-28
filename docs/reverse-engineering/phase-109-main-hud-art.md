# Reverse-engineering — Main HUD Scaleform movies (phase 109)

Facts extracted from the shipped `.gfx` movies with the Python oracle
(`src/dao_port/gfx.py`, `parse_movie`; `native/tools/render_gfx.py`,
`ImageLoader`) and the area ARL/ARE layout reader.  No original art is stored
in the repo; `native/tools/bake_hud.py` regenerates the runtime `.rgba` files
from the local install into the gitignored `native/build/menu` directory.

## Source files

Resolved with `ResourceManager.resolve/read_resolution` from the local install
(winning container `packages/core/patch/patch003.erf` in all three cases; three
containers tie):

| resource | bytes | sha256 |
|---|---|---|
| `portraits.gfx` | 72688 | `dc3fd36af02ce88a85bb41e34793f55373a8a725ccfed053a5dd8a0926b89e93` |
| `navbar.gfx` | 39144 | `746251838ba083f6c4dd7d478ceba409cf612f8c8a14b8a94fb2137d4113578d` |
| `minimap.gfx` | 43908 | `0150479339e817f02320a5b89c86e923104fc79311770a6940ab4b84cc8b30cc` |

Extraction command:

```bash
PYTHONPATH=src .venv/bin/python native/tools/bake_hud.py \
  "<DAO install root>" native/build/menu
```

`bake_hud.py` prints the resolved container/name/sha256/bytes for each movie
and writes straight-alpha RGBA + `.size` pairs:

- `hud_portrait_{dark,frame,selected,bg,placeholder}` — 114x113 / 114x113 /
  114x113 / 74x74 / 72x72 single layers.
- `hud_portrait_{health,mana,stamina}` — 1140x1130 sheets, 10x10 cells of
  114x113, frame index = row*10 + col, frames 0..99 of the progress widgets.
- `hud_party_buttons` — 114x76 (3 columns x 2 rows of 38x38): row 0 select-all,
  row 1 hold-position; columns normal/hover/down.
- `hud_navbar_bar` — 449x49 plaque; `hud_nav_icons` — 558x186 (9x3 62x62
  cells, rows normal/hover/down, button origin at cell pixel (6,6)).
- `hud_minimap_frame` — 204x230 crop of stage x=820..1024, y=0..230, frame 24;
  `hud_minimap_buttons` — 84x27 (3 cells 28x27); `hud_minimap_player` — 16x16.

## Observed movie geometry (1024x768 stage, positions in stage px)

`portraits.gfx` (root `Portraits_mc` at (3,8), 10 frames, frame content
identical):

- `Portrait1_mc` (206x214) at root-local (3,-6) -> stage (6,2);
  `Portrait2_mc` at (3,93) -> (6,101); `Portrait3_mc` at (3,193) -> (6,201);
  `Portrait4_mc` at (3,292) -> (6,300).  Spacing 99/100 px.
- Inside a portrait: `Picture_mc` at (1,1), image `Portraits_I65` 71x71 at
  picture-local (22,20) -> +23,+21; class backdrop sprite 118
  (`levelUp_I158`) 74x74 at +20,+20; base frame sprite 62 (`Portraits_I3C`);
  dark backdrop sprite 196 (`Portraits_IC2`); selected glow sprite 98
  (`Portraits_I60`, alpha-fade wrapper sprite 99/8 frames); `Summon_mc`
  overlays at +100,+47 inside each portrait widget.
- Progress widgets: health wrapper 71 contains `Progress_mc` sprite 70, 100
  frames; mana/stamina wrapper 95 contains `Progress_mc` sprite 94, 100
  frames with four parallel tracks (Mana/ManaBackground/Stamina/Stamina
  Background wrappers, hidden selectively when baking the two sheets).
  Rendered frames show red left arc (health, `Portraits_I41`), blue right arc
  (mana, `Portraits_I52`), gold right arc (stamina, `Portraits_I5B`), filling
  from 6 o'clock to 12 o'clock; frame 0 empty, frame 99 full.
- Behaviour buttons: `SelectAllToggle_mc` at root-local (27,397) -> stage
  (30,405) for 4 portraits; `HoldPositionToggle_mc` at (55,397) -> stage
  (58,405); 38x38 art with visible ~31px circles centred at (20,21) of the
  cell (stage centres (50,425)/(78,425) for 4 portraits, radius ~15).
  Wrappers 39/31 have RollOver/Down sub-sprites (state cross-fade frames).

`navbar.gfx`:

- `NavBar_mc` at (286,-7); `Background_mc` inside at (2,0) -> plaque
  (288,-7), 449x49 (`navbar.gfx` sprite 115).  `Buttons_mc` at (43.2,-2)
  inside Background -> base (331.2,-9); button local x offsets
  `{2, 38, 76, 112, 151, 188, 225, 266.5, 305}`, y offsets
  `{0,0,0,0,0,2,-1,0,0}`.  Each button wrapper has a 62x62 icon cell whose
  origin is cell pixel (6,6); hit area `HitArea_mc` 36x34 at button-local
  (7,8) (Tactics: scaled 0.9 at (8.9,9.8)).
- Nine icons in left-to-right order (visual identification, then matched to
  menu labels): Character Record (head), Spells & Talents (hand), Skills
  (hammer), Inventory (skull/mask-like face), Journal (book), Map (compass),
  Tactics (globe/grid), Party (three figures), Main Menu (gears).  State
  layers: normal dark bronze, rollover brightened gold, down pale gold; New
  badge hidden when baking.

`minimap.gfx` (root `MinimapContainer` at (841,-1); panel at (-10,-1); 25
frames):

- `m_minimap` sprite 81 has `MinimapHitArea_mc` 3410 twips (~170 px) at
  (10,16), a circular mask shape 63 centred in the crop at (104.5,98.4) with
  radius 87.5 stage px, frame pieces `Minimap_I43/I46/I49` 200x201, lens
  `Minimap_I4E`, label text `AreaName_mc` centred at stage x≈926 with top
  ≈195, and `MinimapToggleButton_mc` sprite 60 at stage (989,9), 28x27.
- Button frame 0 stacks ring `Minimap_I33` (normal) and four-way arrow
  `Minimap_I36` (rollover); Down sprite 59 is a 6-frame fade of the white
  glow cross `Minimap_I39` (frames 1..5 alpha 0,0.25,0.5,0.75,1.0).  The
  retail screenshot shows ring + arrow together, so the baked normal cell is
  the full frame-24 button composite; hover/down add half/full glow.
- Frame 24 also contains the map image/mask layer (runtime-drawn) and a black
  backing; baking hides `BlackBackground_mc`, `MapContainer_mc` and
  `AreaName_mc` so the circular interior stays transparent for the runtime
  map.
- Player marker sprite 15 (`PlayerIcon`) is 16x16; map notes/creature/plot
  icons (sprites 2,12,28,33,36,39,42) are present in the movie but not wired
  yet.

## Area minimap data

`bhn100ar_castle_cousland.are` -> Layout `hrt201d` (Castle Cousland Main
Floor): 59 rooms, nav 299x276 cells at 0.5 m, centre (86.35, 56.68, 544.48);
layout minimap lower-left (-366.49,-290.90,-500.0), upper-right
(539.18,404.26,500.0).  ARL navigation grid cells carry `flag==1 && region>=0`
for walkable space (some region cells use flag 10; they are not walkable for
the minimap texture).  The runtime map is built from the navigation grid
rather than the ARL minimap rectangle because the screenshot minimap clips to
the circular mask and does not draw the full room rectangle.

## Inferences / unknowns

- Inferred: menu button order above from navbar icon shapes and the existing
  Options keybind strrefs (Character Record 373296, Inventory 373298, Tactics
  373305, etc.); not confirmed by exported symbol names.
- Inferred: the stage is anchored 1:1 at 1920x1080 (portraits left/top, menu
  bar centred, minimap right/top, quickbar bottom-left).  The retail
  reference screenshot is 3579x2004 (~1.864x scale of 1920x1080) and its
  portrait ring diameter/menu icon spacing agree with 1:1 after downscaling.
- Unknown: exact rollover cross-fade timing over the button-state layers
  (runtime uses a 0.12 s alpha ramp), exact reticle/pan behaviour of the
  minimap zoom button, and whether the original uses room polygons or the
  nav grid for map wall outlines.  The current minimap draws walkable nav
  cells as parchment with a 1-pixel dark outline; it does not draw Room
  boundaries or POI icons yet.
- Personal-portrait snapshot framing (3D head render at 3/4 toward the
  viewer's right) is an implementation choice; the shipped movie only
  provides the 71x71 portrait well and placeholder, not a per-character head
  texture.
