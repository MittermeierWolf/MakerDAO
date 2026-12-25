# Milestones and git tags

Local annotated tags mark the major documentable milestones of the port. Tags
are not pushed from this workspace; pushing them is left to the user. The
commit column is the tagged commit and the evidence column points to the phase
documentation.

| Tag | Commit | Date | Milestone |
|---|---|---|---|
| `milestone-first-scene` | `a132e58` | 2026-12-04 | First rendered model scene, validated against a locally generated headless reference (`docs/native/phase-19-first-scene.md`) |
| `milestone-game-shell` | `c13921b` | 2026-12-13 | Real start-menu shell that opens the selected origin's area (`docs/native/phase-42-physics-and-state.md`) |
| `milestone-playable-area` | `d71040d` | 2026-12-16 | Area geometry, placed props/NPCs, animated player body and Jolt walking (`docs/native/phase-42-physics-and-state.md`) |
| `milestone-cutscene-render` | `73c24ff` | 2026-12-18 | Cutscene frame playback with authored cameras and cut actor clips (`docs/native/phase-26-cutscene-assembly.md`, `docs/native/phase-44-cutscene-playback.md`) |
| `milestone-dialogue-ui` | `a322b59` | 2026-12-23 | Walk-mode dialogue, hover names, source talk-table text and conversation UI (`docs/reverse-engineering/phase-23-dialog.md`, phase 44) |
| `milestone-saves-and-pause` | `4dec952` | 2026-12-24 | Real GFF4 saves, portable save folder, save-select/pause menu and in-walk sessions (`docs/native/phase-46-pause-menu.md`, `docs/native/phase-45-persistent-state.md`) |
| `milestone-new-game-intro` | `767b4a3` | 2026-12-25 | New-game intro cuts and Human Noble opening chain (`docs/native/phase-47-new-game-intro.md`) |
| `milestone-quality-gates` | `c867b0a` | 2026-12-25 | CI, sanitizers/fuzzers, parity totals/runner/ledger, platform layer, CMake helpers, formatters, shared test harness, parallel sweeps (`docs/native/phase-49` … `phase-55`) |
| `milestone-origin-data` | this cleanup commit | 2026-12-25 | Origin table read from shipped GDA/XML, doc path fix, reference-frame policy and milestone tags (`docs/native/phase-56-cleanups.md`) |

Only reachable, verified work is tagged. Earlier feature work (before the first
rendered scene) is documented in `docs/history/project-state-archive-2026-12-25.md`
and `docs/reverse-engineering/phase-*.md` without separate tags.
