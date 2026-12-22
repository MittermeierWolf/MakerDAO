# Third-party code — registry and licenses

Source of truth for what is **in use** in the project and under which license.
Full rule in `AGENTS.md` → "Third-party code policy".

**Project license: GPL-3.0-only** (`LICENSE`). This allows using original code
from copyleft projects (xoreos, nwnxee) as long as it is registered here. **Decompilation**
code (DAODecomp, fnv_decomp) stays out: the license of those repositories
covers the contributors' work, not the game binary.

## In use

| Component | License | Use | Record |
|---|---|---|---|
| SDL2 | zlib | window, input, Vulkan surface | system |
| Vulkan loader + headers | Apache-2.0 | graphics backend | system |
| **xoreos `src/sound/fmodsamplebank.cpp`** (adapted) | GPLv3 | FSB4 layout in `src/dao_port/fsb.py` and `native/src/audio/fsb.cpp` | commit `6774724`; reimplemented in both languages, without copying the class structure; FNV-1a64 parity across 2,449 banks |
| **xoreos `src/sound/fmodeventfile.cpp`** (adapted, verified part) | GPLv3 | header, wave bank table, and category tree of the `.fev`, in `src/dao_port/fev.py` and `native/src/audio/fev.cpp` | commit `6774724`; the event section was measured and does **not** follow this layout (see phase 40) |
| FreeType | FreeType License (BSD-style) / GPLv2 dual | optional for HUD text: rasterizes a system TTF into an atlas; without it the runtime uses the built-in 5x7 font (`native/src/ui/font_face.cpp`, `DAO_HAVE_FREETYPE`) | system |
| FFmpeg (`libavcodec`/`libavformat`/`libswresample`) | LGPL-2.1+ | optional for `.bik`/`.fsb`: `binkvideo`, `binkaudio_dct`, `binkaudio_rdft` decoders; `bink`, `fsb` demuxers; raw MP3 voice payload decode and 48 kHz stereo resampling for `dao-area-view` cutscene VO (phase 44.4) — verified on the machine | system |
| **Jolt Physics** (`native/third_party/JoltPhysics/`) | MIT | rigid body solver behind `dao::physics::World` (`native/src/physics/world.cpp`): box/sphere/capsule/mesh shapes, `step`, pose query; `CharacterVirtual` planned | commit `188b780ec42eeb4f70464864e7f16dee7ea98968` (v5.7.0); `LICENSE` preserved; only the core is compiled (compute/hair/cloth, samples, tests, installation, LTO, and `-Werror` disabled) |

## Available under GPLv3 (eligible for incorporation)

Local source: `<dragonagedecomp-checkout>/<project>` (not versioned).
When incorporating, register below the **source file + adaptation**, and keep the
xoreos/nwnxee copyright notice at the top of the derived file.

| xoreos component | Commit | Why it is useful | Status |
|---|---|---|---|
| `src/video/bink.cpp` + `binkdata.h` | `6774724` | decode `.bik` (57 files, cutscenes) without depending on FFmpeg | candidate |
| `src/sound/fmodsamplebank.cpp` | `6774724` | `.fsb` (2,449 files: voice and SFX) | **in use** (adapted; see above) |
| `src/sound/fmodeventfile.cpp` | `6774724` | `.fev` (2,417 files: FMOD events) | **partially in use** (header/banks/categories; events not decoded) |
| `src/aurora/gff4file.cpp` | `6774724` | 2nd GFF4 implementation (ours is already validated) | reference |
| `src/engines/dragonage/script/function_tables.h` | `6774724` | 863 DAO function signatures | candidate |
| `src/aurora/erffile.cpp` | `6774724` | ERF V1–V3 with DAO/DA2 Blowfish | reference |

| nwnxee component | Commit | Why it is useful | Status |
|---|---|---|---|
| `NWNXLib/API/API/CVirtualMachine*.hpp` | — | VM contract (stack types, command table, limits) | design, not code |

### Extracted facts, no copied code

- **xoreos** (`6774724d5c05e09ce0d01e00b8b62f956ddcb74b`), GPLv3:
  `src/aurora/nwscript/ncsfile.cpp` and `ncsfile.h` were read for the NWScript
  opcode table, the instruction type codes (0 none, 1 direct, 3 int,
  4 float, 5 string, 6 object, 96 resource, 16–19 engine types), and the operand
  sizes per opcode. No line copied: `src/dao_port/ncs.py` is our own implementation
  guided by these facts.

## Evaluated and not incorporable

| Project | License | What is useful | Why it stays out |
|---|---|---|---|
| DAODecomp | GPLv3 | `.phy` schema, VM opcodes, material semantics | code derived from `DAOrigins.exe`; the license does not reach the binary |
| fnv_decomp | CC0 | verification and progress discipline | same (Fallout: New Vegas binary) |



