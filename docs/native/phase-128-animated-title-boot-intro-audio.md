# Phase 128 — animated title screen, boot intro and menu audio

The native game shell now runs the real `startmenu2.gfx` title screen as an
animated layer stack instead of a single baked frame, plays the EA/BioWare
startup movies before it, and plays the shipped main theme plus GUI roll-over /
click sounds through the viewer's SDL audio mixer.

## Retail comparison (ground truth)

Reference: `native/build/menu/title_original.jpeg` (retail 16:9 capture) and
`native/build/menu/title_enabled.jpeg` (old static port frame). All geometry is
read from the shipped movie `packages/core/patch/patch003.erf` →
`startmenu2.gfx` (stage 1024×768, 274 root frames, 192 sprites, 7 morph shapes,
44 imported images). Nothing is hand-authored.

* **Background fit**: `BackgroundImageContainer_mc` uses
  `Behaviour.ScaleToScreen` with `PreserveAspectRatio = true`. For 16:9 the
  wider branch scales width and crops height uniformly (no stretch): at
  1920×1080 a 1.875× uniform scale with a −180 px vertical offset. The old
  stretched 1024×768 fill is gone.
* **Logo**: the logo clip is `Logo_mc` (child of `LogoContainer_mc`) with
  `ScaleToScreen`, `PreserveAspectRatio = true`, `DisableAlignment = true`,
  `MaxScale = 1.3` and `AlignedLayout` top/right. At ≥1920×1080 the cap clamps
  it to 1.3× the 540×135 native logo and right-aligns it at the screen edge
  (retail bright-pixel bbox at 1920×1080 is ~x1220–1917,y54–235; native probe
  with `dao-title-shot` matches the 1.3× cap and right margin).
* **Menu rows**: nine logged-in rows are present: Resume (269932), New Game
  (169420), Load Game (169422), Other Campaigns (269933), Downloadable Content
  (325636), Player Profile (378170), Options (169423), Credits (169424), Quit
  (169426), plus copyright (413236), all from `core_en-us.tlk`. The retail
  capture's bottom-left Log In widget/server prompt is intentionally omitted
  (the online server is abandoned; requested by the user). Row hit bounds follow
  the movie's button clips; measured retail row text bands at 1920×1080 (e.g.
  Resume y672–684, New Game y707–718) match the native rows within 1–4 px, and
  the retail right margin is ~5 px (native refactor shift
  `kMenuRightShift = 29` auth px from the raw text-bounds edge).
* **Resume / Load Game state**: `StartMenu.UpdateLoadButtons` hides
  `ResumeButton` and disables/dims `LoadGameButton` when no saves exist; with
  discovered saves both are visible/enabled (the retail screenshot has saves).

## Animation layers driven by the movie

`bake_title.py` renders the movie's own sprites, textures, timelines and
gradients with the Python oracle into `title_anim/title.meta`, raw RGBA
textures and float32 curve files; `dao::ui::TitleScreen` (`title_screen.cpp`)
rebuilds a per-frame textured quad list for the Vulkan/software backends.

* **Clouds**: Cloud1 panorama (4 panels, 10000×1200 art) scrolls at
  `-7498/900` art px/s, wrapping at −7498; Cloud2 shadow panels scroll at
  `-3150/200` px/s from x865 (white-matte multiply map folded with the 0.699
  placement alpha into a Multiply factor texture).
* **Background art**: 2 parallax ID7 layers (sprite 228/1487-frame loop), ID4,
  IDA, IDD/IDE/IDF base, ID1 glow (alpha 0.801), radial vignette (shape 226
  Multiply, alpha from the 1487-frame child curve), fog IE5 drift (sprite
  232/10463 frames), embers IF6 alpha flicker (sprite 249/1155 frames),
  sword IF3/IF4, smoke IFA, static ID7.
* **Blood drop**: sprite 242 (1124-frame loop, scale 0.444 at art 751,734,
  alpha 0.699) animates the seven `DefineMorphShape` blobs 233–239 (end bounds
  21.4–192.8 px), then morph-free falling drop frames 344–392. Frames 0–392
  are baked into a 20×20 `blood_atlas`; the runtime picks the frame from
  `bg_time*60 mod 1124`.
* **Logo shine**: sprite 182 frames 0–149; the 70×70 spark image is sampled
  through the inverse placement curve and composited inside the 52-polygon
  logo mask into a small dynamic texture (alpha = spark·mask·curve); it follows
  the logo's 1.3× transform.
* **Hover roll-over**: rows use the movie's `RollOver_mc` frame-0..13 highlight
  slide (`a_hover` texture 721×62 at tx 113.65→−43, alpha 0→1) and the
  sprite-139 particle curves (frames 99–178, two spark textures 15×15/70×70).
* **Intro fade**: root curves drive BlackContainer alpha 1→0 (0.5 s), logo
  slide x460.05→423.05 and alpha 0→1 (frames 0–65), EdgeShadow alpha, and the
  9-column button cascade (sprite 147 frames 0–42). The settled state uses
  root frames ≤239 (the movie hides the menu after frame 240).

### Renderer

* GPU: `VulkanOverlay::present_quads` builds one NDC quad per layer and draws
  through the shared Vulkan backend; textures are uploaded once (mutable sweep
  texture uses its revision counter). `display_multiply.frag` (new scene
  pipeline, `Blend::Multiply`, `dst=DST_COLOR,src=ZERO`) implements the baked
  Multiply factors for Cloud2/Overlay/vignette; the software renderer has a
  matching Multiply branch. `dao-title-shot` renders the same layer list
  through the CPU compositor for offline checks.
* Oracle support added in `src/dao_port/gfx.py`: straight-alpha `_blend_over_pixel`
  compositing (needed for transparent UI patch baking), gradient fill metadata
  (`FillStyle.gradient_kind/gradient_stops`), and the previously unsupported
  tag 46 `DefineMorphShape` parser (`MorphShape`, quadratic subdivision,
  start/end bounds, interpolated colour/path drawing).
* UI is baked at 2× authored size (`ui_logo`, `ui_logo_mask`, `ui_copyright`,
  each row label, dimmed Load Game variant); runtime anchors remain
  bottom-right (menu), top-right (logo, MaxScale 1.3) and center-bottom
  (copyright) so 16:9 and ultrawide displays stay consistent.

## Boot intro and sound

* Startup chain: `dragon_age_ea_logo.bik` then `dragon_age_main.bik`
  (`CClientOptions.startupMovies`, `PlayStartupMoviesOrReturnToStartMenu`).
  `BikMovie` decodes the video frames; `bake_title.py` extracts the DCT movie
  audio tracks to 48 kHz stereo S16 (`intro_ea.pcm`, `intro_main.pcm`) with
  FFmpeg and the SDL mixer plays them alongside the frames. Esc/close during a
  startup movie exits cleanly. After both movies the title resets to intro
  frame 0 (black → logo/rows cascade) while the theme fades in.
* Menu theme: `SoundManager.cpp` sets theme `music/_menu`; the shipped event
  is `music.fev` `/main_theme` → `music_bank_strm_new.fsb` `gui/Main_Theme.wav`.
  New `VoiceAudioOutput::play_menu_theme` resolves the event, decodes the MP3
  clip and loops it at Music category gain with a 1.5 s fade-in; leaving the
  title fades it out (`stop_menu_theme`).
* GUI sounds: `glo_gui.fev` resolves `glo_gui/gui_rollover` (row hover/keyboard
  navigation, −4 dB), `glo_gui/gui_button1` (Enter/click, −3 dB) and
  `glo_gui/gui_start_show` (−4 dB on title entry/return). Verified with
  `DAO_AUDIO_DEBUG=1` logs and a dummy-device dump (`menu_audio.raw`, peak
  21101, 1.86 M non-zero samples over 120 frames).
* Headless/deterministic runs (`--frames/--shot/--dry-run/--activate/--pick/
  --load-menu/--focus`, dummy driver, `DAO_TITLE_INTRO=0`) skip startup movies
  and settle the title immediately; `DAO_BOOT_MOVIES=1` forces movies, and
  `DAO_MENU_AUDIO=0` mutes menu audio.

## Validation

* `cmake --build native/build -j 8`: clean (`dao-title-shot`, `dao-game`).
* `ctest --test-dir native/build --output-on-failure`: 53/53; new
  `title-screen` unit test covers pack loading, row sorting, Resume/Load Game
  save-state visibility, Multiply quads, logo MaxScale/right placement and hit
  testing.
* `.venv/bin/pytest -q`: 519 passed, 20 skipped; new straight-alpha and
  Multiply pixel tests in `tests/test_gfx_render.py`.
* `native/build/dao-title-shot native/build/menu/title_anim <out.bmp> 1920 1080`
  settles the native layer list; CPU composite at 1920×1080 compared against
  the retail screenshot matches framing, logo 1.3× placement and all nine menu
  rows (RMSE 0.087 vs the retail JPEG, mostly JPEG/grade differences).
* Oracle parity: the same settled frame rendered by `menu_shell.py`
  (`--mode start`) and by the C++ `TitleScreen` CPU compositor agree closely
  (pixel at (300,480) identical `[113,82,34]`; RMSE 0.024 between oracle frame
  100 and native settled 1024×768), confirming the layer stack/transforms.
* Real-time probe: `dao-title-shot` with `--hover` settles hover on New Game
  and shows the highlight brush + glint; intro frame 30 shows partial cascade
  and dark fade; `dao-game` dummy-driver run renders a 3840×2160 settled title
  from live layers and writes a BMP shot.

## Follow-up fixes

* **Esc during startup movies**: Escape now sets a `skipped` flag instead of the
  window-quit flag; it breaks both the EA and BioWare movie loops, stops the
  movie audio, calls `TitleScreen::settle_intro()` and drops straight into the
  main menu with the theme starting. Only SDL_QUIT (window close) exits.
* **Options/tab freeze**: the Options screen used to recomposite the animated
  title backdrop at the output resolution (2.47 s at 3840×2160) on every
  `render_options_screen`, so opening Options and each tab click stalled.
  The settled backdrop is now rendered once at 1920×1080 on a background
  thread while the menu runs and cached (`menu_backdrop_ready`); Options
  stretches that cached backdrop behind its 20% black veil and tab changes
  reuse it, leaving only the normal Options redraw cost.

## Files

* New: `native/include/dao/ui/title_screen.hpp`,
  `native/src/ui/title_screen.cpp`, `native/tools/bake_title.py`,
  `native/tools/dao-title-shot.cpp`, `native/shaders/display_multiply.frag`,
  `native/tests/title_screen_tests.cpp`.
* Modified: `native/tools/dao-game.cpp` (title layer presentation through
  Vulkan/CPU, input/hit testing, boot movies, menu audio wiring),
  `native/src/viewer/audio.hpp/.cpp` (menu theme/UI event API),
  `native/src/render/{render.cpp,vulkan.cpp}`, `native/include/dao/render/render.hpp`
  (Multiply blend + pipeline), `native/CMakeLists.txt`, `native/tools/embed_spirv.py`,
  `native/tools/menu_shell.py`, `native/tools/bake_menu.py`, `src/dao_port/gfx.py`,
  `tests/test_gfx_render.py`.
