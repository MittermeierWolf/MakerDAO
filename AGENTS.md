# Dragon Age: Origins Port — Agent Instructions

Native, cross-platform reimplementation of *Dragon Age: Origins Ultimate Edition*.
The runtime is **C++20**; **Python** (`src/dao_port/`) is the reverse-engineering and
validation *oracle* only — it is never embedded in the runtime.

The authoritative project state is `PROJECT_STATE.md`. Read it at the start of every
session and keep it updated as you complete work. `README.md` documents the format
readers and their CLIs. Project docs (README, PROJECT_STATE, `docs/`) are written in
English; code and commit messages are English.

## Hard rules (inviolable)

- The original install at
  `/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition`
  is **read-only**. Never create, modify, rename, delete, or replace anything inside it.
  Every tool must open it read-only and write outputs elsewhere.
- Never commit or distribute the original executable, DLLs, assets, saves, or memory dumps.
- Never attempt to decrypt V2.2 DLC payloads or break the Steam CEG DRM wrapper; protected
  payloads stay opaque.
- Never run DLC installers.
- Never run `git push` or attempt remote authentication — pushing is done manually by the user.
- Keep **binary-derived reference material** strictly out of the product tree. Independently
  written, license-compatible code belongs in the normal tree.
- Record reverse-engineering facts with hash, address, and evidence. Clearly separate
  observed facts, inferences, and unknowns.

## Third-party code policy

Classify the **specific file**, not the repository. A single repository can contain both
independent code and binary-derived artifacts.

### A. Binary-derived code — do not copy

Examples: DAODecomp, fnv_decomp, Ghidra/IDA output, leaked source, binary patches.

This is a derivative work of the commercial binary. Its GPL/CC0 license covers only the
contributors' work and **cannot grant rights over the game**.

- Do not copy, paste, translate, refactor, or adapt function bodies, headers, layouts,
  pseudocode, comments, or tables.
- Reading it to extract facts is allowed (see “Facts vs expression” below).
- If you need a behavior, record the fact and write the implementation independently.

### B. Independent reimplementation code — allowed under license

Examples: xoreos, OpenMW, nwnxee. These are original codebases that target the same
game/engine; they are **not** BioWare code and **not** decompilations of the binary.

- Allowed if the license is compatible with ours and all obligations are met.
- xoreos, OpenMW and nwnxee are currently GPL-3.0: copying them makes the combined work
  GPL-3.0. “Credits” alone is not enough; comply with the license.
- If our project is not GPL-3.0-compatible, do not copy GPL-3.0 code.
- Verify the specific file's provenance. If a file is binary-derived, category A applies.

### C. Permissive libraries — allowed

MIT/BSD/Apache/ISC: allowed with attribution preserved and a row in `THIRD_PARTY.md`.

### Facts vs expression

- **Allowed facts:** addresses, sizes, field offsets, numeric IDs, enum values, file
  signatures, opcodes, calling conventions, and observed behavior.
- **Not allowed:** expressive code or text copied from a decompilation, including function
  bodies, pseudocode, reconstructed headers, comments, and wholesale tables.
- Field offsets are facts. A reconstructed header copied verbatim is expression.
- Record facts in your own words and implement the behavior independently.

### License compatibility

- Check the project's own license before importing category B.
- GPL-3.0 code makes the combined work GPL-3.0.
- Permissive code requires attribution and license notices.
- `THIRD_PARTY.md` is the source of truth for what is in use and under which license:
  project, file, commit/version, license, what was used, and whether it is independent
  code or an extracted fact.

### Instructions for AI agents

- Do not refuse a task solely because the game is commercial.
- Refuse only when the specific file is category A or license-incompatible.
- If provenance is unclear, ask; default to category A.
- Do not paste category A code into the coding session. Provide the fact sheet instead.
- xoreos, OpenMW and nwnxee are independent reimplementations, not BioWare code.

### Media

Media (video/audio) uses a library, not engine code: FFmpeg (LGPL) decodes Bink video/audio
and demuxes FSB, covering `.bik` and `.fsb` without bringing copyleft into the runtime.
`.fev` is event metadata; parse and validate it with our own reader/oracle.

All categories: never version game data; never remove attribution; `THIRD_PARTY.md` is the
source of truth for what is in use and under which license.

## Build & test (the validation loop)

Every change must pass **both** suites before it is considered done.

Native (C++20, Ninja, already configured):

```bash
cmake --build native/build
ctest --test-dir native/build --output-on-failure
Python oracle (188 tests):
.venv/bin/pytest
Cross-validation against the real install (when you touch a format): run the matching
native/tools/compare_*.py script with the install root as <root>. The invariant is that
C++ output must match the Python oracle byte-for-byte (FNV-1a digests, counts, ordering).
Conventions
- C++ runtime: native/. Python oracle: src/dao_port/. Tests: native/tests/ and tests/.
- C++ must reproduce the Python oracle's output exactly (digests, counts, order).
- Commit messages in English — one concise message per verified change.
-Whenever you create a git commit, always include the following trailer at the end of the commit message after a blank line:
Co-authored-by: DeepSeek <noreply@deepseek.com>, or whatever is the AI working on this.
- After a completed and validated change: commit it, then update PROJECT_STATE.md
(Completed / Active / Next Move).
- RE findings go in docs/reverse-engineering/; native port phases in docs/native/.
- Resource resolution is case-insensitive per path component.
- Never read whole ARL/NAVI lists into memory — use selective reads (skip, locate_list).
Working autonomously
- Make one cohesive change at a time, then validate it. Do not stop to ask for confirmation
on implementation choices.
- If a build or test fails, fix it and re-run until green before moving on.
- When a task is done, take the next step from PROJECT_STATE.md → "Next Move" and continue
without waiting for a prompt.
- Keep the Python oracle and the C++ runtime in lockstep: whenever you change a format reader,
update both and re-validate the digest.
- Ask only when a third-party file's provenance or license is unclear.
Current focus
See PROJECT_STATE.md → "Next Move" for the live plan. As of this writing: the mesh reader
(.msh) is done and validated; CURV lives in .cut, not .msh. Next is the first
rendered scene — pick a model, build vertices/indices, load material and .dds texture, and
draw with a backend (SDL/Vulkan), keeping the runtime headless as reference. After that:
.mmh (hierarchy/skinning) and .cut/CURV (cutscenes).
