# Phase 44 — Cutscene playback sampler (`.cut` / `.stg` / `CURV`)

Status: data path complete in Python and C++ (identical digests); the sampler
is not yet wired into the area/game renderer.

## What was added

- `cutscene.py` / `cutscene.hpp|cpp`: complete action-track decoding —
  priority, named frame-buffer params, animation clip/speed/offset/flags,
  active-camera id, jump targets, locstring strref + lipsync/VO bank, sound,
  visibility, head tracking, link/draw-weapon/gore fields, actor origin/final
  transforms and mapping tag; top-level area, stage, FPS, resources, LOD origin.
  Top-level names corrected (`0x1389` = end script, `0x1398` = FPS).
- `stage.py` / `stage.hpp|cpp`: `.stg` (`STG V1.0`) reader — named placements
  and camera rigs, with canonical digest.
- `curve.py` / `curve.hpp|cpp`: `CURV` evaluation — base value, clamping, key
  epsilon, cubic Bezier (bisection, 20 iterations, epsilon 1e-5) in float32,
  linear and step kinds.
- `cutscene_playback.py` / `cutscene_playback.hpp|cpp`: samples at time `t`
  the active camera (events on `0x15ea`), its pose and FOV, every actor's world
  transform (origin + MoveSpline/Rotate, JumpToPlace override, stage transform)
  and active animation clips (clip name, clip time, weight).
- `native/tools/dao-cutplay.cpp`: CLI for one cut at one or more times.
- `native/tools/compare_cutplay.py`: Python ↔ native parity over cut digest,
  stage digest and playback digests at 5 times per cut.
- Native test `cutscene_playback_tests`; Python tests
  `tests/test_cutscene_playback.py`.

## Commands

```fish
set -x ROOT '/path/to/Dragon Age Ultimate Edition'
native/build/dao-cutplay "$ROOT" --cut 113900.cut --time 1.0 --verbose
PYTHONPATH=src .venv/bin/python native/tools/compare_cutplay.py "$ROOT" --limit 60
PYTHONPATH=src .venv/bin/python -m dao_port.cutscene_playback "$ROOT" 113900.cut --time 1.0
```

`dao-cutplay` prints `area`, `stage`, `stage_digest`, `digest` and one
`sample <t> <digest>` line per time; `--verbose` also prints the camera and
each actor's position, orientation and active clips.

## Validation

- `dao-cutplay` on `113900.cut`: area `arl150ar_tavern`, stage `lloyd_tavern.stg`,
  stage digest `4bc39c5c0a53398d`, cut digest `ca36e3aa96c382d1` (identical in
  Python), t=1 playback digest `6d348089bd4b731f`.
- `compare_cutscene.py --limit 120`: 120 checks, 0 mismatches.
- `compare_cutplay.py --limit 60`: 60 cuts × 5 sample times, 0 mismatches,
  cut digests and `.stg` digests also equal.
- `ctest`: 40/40 (includes the new `cutscene_playback` test);
  `pytest`: 431 passed, 17 skipped.

## Open

- Render a cutscene frame: feed `PlaybackSample` camera/forces and the active
  clip weights into `dao-area-view` / `dao-game` (model binding already exists
  through `dao::world::bind_actors`), then compare against the authored shot.
- Apply GAD root motion, pose animations, frame-buffer effects (DOF/fade),
  visibility, face/speak lines and head tracking as sampled actions.
- Settle action category ordering for overlapping actions and `JumpToPlace`
  look-at/snap-to-walkmesh.
