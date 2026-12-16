# Native core — Phase 22: animation (`.ani`, GFF4 `ANI V0.1`)

## Scope

Reads `.ani` animation clips, decodes the per-bone curves, and samples poses over
time, feeding the same skinning deformation as phase 20. 32-bit (animals) and
64-bit (humanoids) quaternions are decoded and validated.

## Resolved — 32-bit quaternion (source: ThedasIO)

Algorithm confirmed in the ThedasIO source (`src/thedas_io/ani/description.py`,
`decode_quat32`) and already implemented in `animation.py` / `animation.cpp`:

- three 10-bit fields read **from top to bottom** — bits 22, 12, and 2;
- scale `(field - 512) / (sqrt2 * 511)`;
- the two low bits are the index of the **omitted** component, reconstructed as
  `+sqrt(1 - sum of squares)`;
- renormalizes when `|length - 1| > 1e-6` (field saturation).

The previous error was reading the fields bottom to top (2/12/22), which scrambled
every large rotation and produced the ~180° jumps in `root`/`neck01`. Confirmed:
`root` at t=0 and t=1/30 is now `q` and `-q` (same rotation, ~3.6° apart);
`c_chicken.wkf` renders an intact chicken with the leg swinging; `p.ani`
remains exact; `compare_animation.py` keeps Python/C++ parity (0 failures). The
41–68° jumps that remain appear only in feet/shins and are real movement
(24 fps). Regression: `tests/test_animation.py::test_decode_field_order_high_to_low`.

The **64-bit** quaternion (`kind=4`, 21/21/20 bits, same scheme) is still
pending validation with a humanoid clip.

## Format

`.ani` is a GFF4 (`GFF V4.0PC  ANI V0.1`) with *fourcc* labels. Structure:

- `anim` struct: `0xfa5` channel list, `0xfa6` clip name, `0xfa9`
  duration in seconds (`float64`).
- channel (`node` struct): `0xfa0` name (`<bone>_rotation`/`<bone>_translation`),
  `0xfa1` type, `0xfa4` track.
- track: generic struct → `list` struct → `0xfa4` = frame list.
- frame: `0xfc3` time (`uint16`, fraction 0..65535 of the duration) and
  `0xfc4` value.

The type (`0xfa1`) is the size/encoding of the value:

| type | meaning |
|------|-------------|
| 2 | rotation, quaternion compressed to **32 bits** (`uint32`) |
| 4 | rotation, quaternion compressed to **64 bits** (`uint64`) — humanoid rigs |
| 6 | translation, 3 × `float32` |

The channel name matches a skeleton node by name, case-insensitively
(`left_calf_rotation` → node `Left_calf`). Nodes without a channel keep the bind pose.

## 32-bit quaternion (validated)

"Smallest three": stores the three components other than the largest; the omitted one is
reconstructed from the unit-norm constraint.

```
idx  = value & 3                        # omitted component (0..3 = x,y,z,w)
g[i] = (value >> (2 + 10*i)) & 0x3FF    # i = 0,1,2
f(k) = (k - 512) * (sqrt(0.5)/512)      # 10 bits -> ~[-0.7071, +0.7071]
```

The three components fill `x,y,z,w` in order, skipping `idx`; that position
receives `sqrt(1 - Σf²)`. The sum is done naively (sum and then subtract),
the same on both sides. Sign: `q` and `-q` are the same rotation, so the
reconstructed component is always positive and the comparison accepts the global negative.

Confirmed on the still curves: `Spine01`, `tail`, `Throat`, `GOD`, and `Root` of
`c_chicken.p.ani` decode exactly to the bind rotation (`|Δ| ≤ 0.004`).

## Sampling

`t_seconds = raw_time / 65535 * length`. `sample_channel` clamps `t` to the range,
finds the surrounding frames, and interpolates: **lerp** for translation, **nlerp**
(normalized lerp, with sign correction by `dot`) for rotation. All in
`double`.

Channels apply locally as: **rotation replaces** the node's bind rotation;
**translation is an offset added to** the node's bind translation. The humanoid
`Root` bone is ~1.027 m above the feet in bind while idle/walk clips store
`root_translation.z ≈ -0.01..-0.09`; treating the translation as absolute drops
the whole body through the floor (found in phase 42.15). A node may have both a
`_rotation` and a `_translation` channel, so the readers keep separate maps per
kind.

### Movement and playback speeds

The per-character speeds live in `apr_base.gda` (GDA columns are CRC32 of the
lower-case UTF-16LE name): columns 25–32 are `Anim_WalkSpeed`, `Anim_RunSpeed`,
`Anim_CbtStrFSpeed`, `Anim_CbtSpeed`, `Game_WalkSpeed`, `Game_RunSpeed`,
`Game_CbtStrFSpeed`, `Game_CbtSpeed`. For Human/Elf/Dwarf (Human row 15):
`Anim_WalkSpeed` 1.54, `Anim_RunSpeed` 3.62, `Anim_CbtStrFSpeed` 2.0,
`Anim_CbtSpeed` 3.62, `Game_WalkSpeed` 1.54, `Game_RunSpeed` 6.0,
`Game_CbtStrFSpeed` 3.5, `Game_CbtSpeed` 4.66. `Game_*Speed` is the movement
speed in m/s and `Anim_*Speed` the speed the clip was authored for; the
playback rate is `Game_speed / Anim_speed` (walk 1.0, run/jog 6.0/3.62 =
1.657459). `.gad` label `0xFAA` is a 0/1 flag (2,803 clips 1, 1,698 clips 0,
1,288 protected/unreadable), not a playback multiplier.

## Validation

- `tests/test_animation.py` (8 tests) and `native/tests/animation_tests.cpp`:
  identity decoding (`0x80200803` → `(0,0,0,1)`) and half-turn around Z
  (`0x80200802` → `(0,0,1,0)`), sampling extremes/midpoint, applying the pose
  to the right node, nodes without a channel keeping the bind, additive
  translation offsets (with both channels on one node), and pose blending.
- `native/tools/compare_animation.py` (FNV-1a64 digest of name, duration, channels,
  time, and value of each frame): **400 clips, 0 failures** — this is *byte* parity
  between Python and C++, not proof that the pose is right.

## Open item: pose continuity (blocks animated rendering)

The visual check showed that the quaternion reconstruction picks the wrong branch
on some frames: in `neck01_rotation` two adjacent keyframes decode to rotations
~180° apart (impossible in one step), and the axis "flips". The skinned result
comes out garbled (neck/body collapse at some times). That is, the byte
comparator passed but the animated deformation is **not** correct.

Suspicion: the reconstructed component (`sqrt`) is forced positive; where the encoder
did not fold the quaternion so that the largest component is positive, the sign/branch comes out
wrong. It remains to determine how the sign of the omitted component is encoded (or whether
`idx` carries a sign bit). A "Rosetta stone" attempt was discarded:
no `.ani` with a single keyframe (pose = bind) among the first 1200 scanned, so there are no
(`raw` → known quaternion) pairs ready that way; decoding will have to come from another source
(Toolset `.ani.xml` export, runtime observation, or a pose clip with few static channels).
Meanwhile, `dao-view --anim` exists but the
result must not be treated as a valid pose; bind and static poses
remain correct.

Visual pending items already fixed in this round and retained: `dao-view` now
**composes** the local poses into world poses before deforming and **deforms the normals**
along with the vertices (without that, the lighting stayed tied to the bind normals and the
deformed mesh appeared dark).

## Additional experiments (evidence of the ambiguity)

Probing `c_chicken.wkf.ani` (walk) and `c_chicken.p.ani` (pose), comparing
against the `.mmh` bind rotations:

- The current decoder (3×10 bits + `idx` in the 2 low bits, filling the three
  smaller components in natural order and reconstructing the omitted one with `+sqrt`) is
  **exact** for bind and for `p.ani` (jumps ≤ 2.5°). Only the large rotation fails.
- `left_calf` is pure X rotation (groups 1 and 2 fixed at 512). The component jumps
  0.26→0.58 between frames (≈30°→71° in ~1/24 s): real fast movement, not an error.
- `root` alternates between two families of stored values: `g≈(145,154,156)` with
  `idx=3` and `g≈(145,868,868)` with `idx=1/2`. The stored y,z components flip
  sign (±356 around 512) and the rotation jumps ~180°, periodically — not
  movement.
- The 2 low bits are **not** the omitted-component index: they agree with the
  choice of a continuity DP only 1.5% of the time. Always reconstructing `w` (x,y,z
  stored) improves the legs (137°→41°) but does not fix `root`: the sign flip
  is in the stored data itself.
- A DP over 8 candidates per frame (which component is omitted × sign),
  minimizing angular variation, **eliminates** the 180° flips of `root`/`neck01`
  and leaves only 41–56° jumps in feet/shins, symmetric L/R (probably
  real movement). It is a continuity heuristic, not the encoder's rule.

Conclusion: the **sign bit / index rule** is missing (the 2 unexplained
bits). Ways to close it: dump a bone's rotation at runtime at a known
time, or a Toolset `.ani.xml` export for dozens of frames and match it
against the integers. Until then, `dao-view --anim` warns and must not be taken
as a correct pose.

## Resolved — 64-bit quaternion (humanoids)

Humanoid rigs (e.g. `c_ash.*.ani`) use `kind=4`, `uint64` value, with the same
scheme as the 32-bit one at higher precision: **21/21/20-bit** fields from top to
bottom (bits 43/22/2), scale `(field - center) / (sqrt2 * (center - 1))` with
`center = 2^(bits-1)`, index in the 2 low bits, and the omitted component
reconstructed positive + renormalization. There is also the 48-bit variant
(`kind=3`, three 16-bit parts, position omitted in the low bits of the first
two). Implemented in `animation.py` (`decode_quat64`/`decode_quat48`) and
`animation.cpp`.

Validation: `0x80000400001FFFFF` (identity pattern) decodes to `(0,0,0,1)`;
`c_ash.p.ani` and `c_ash.rdy.ani` (64-bit) have a maximum jump of ~3°/2° between
keyframes; `compare_animation.py` now compares the 64-bit clips
(`unsupported_64` = 0, 0 failures). Absolute cross-check against a Blender dump of
`c_ash.p` (88 bones, 259 frames, 22,704 relative-rotation comparisons between
consecutive frames): mean error 0.07°, worst 1.18°. Regression in
`tests/test_animation.py::test_decode_quat64_identity`. The large jumps that
remain in `c_ash.abilities.ani` are from 32-bit channels and are real movement
(ability pose).

## Files

- `src/dao_port/animation.py`, `tests/test_animation.py`
- `native/include/dao/world/animation.hpp`, `native/src/world/animation.cpp`,
  `native/tests/animation_tests.cpp`
- `native/tools/dao-anim.cpp`, `native/tools/compare_animation.py`
- `native/tools/dao-view.cpp` (`--anim`/`--time`)
