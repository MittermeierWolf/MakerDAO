# Divergence Ledger

Short, live list of known oracle/native mismatches or coverage gaps. Keep it
current; add an entry here instead of burying it in phase history. Each entry
names the status, the concrete evidence, what the parity harness currently
covers, and the next check. By-design exclusions stay under "Not divergences".

## DIV-1 — `astest.ncs` script-VM execution

- **Status:** OPEN (needs re-triage against the current VM).
- **Evidence:** `docs/native/phase-36-level-geometry.md` ("Open, with evidence")
  and `docs/history/project-state-archive-2026-12-25.md` around `astest.ncs`:
  `SetLocalString(oObject, "RUNSCRIPT_VAR", <value>)` at offset 500/504 read
  back `"1"` in the Python oracle vs `""` in the native runtime; the `neq` at
  504 and `jz` at 506 then took different branches, and the script data has no
  origin for the `"1"`.
- **Current check (2026-12-25):**
  `.venv/bin/python native/tools/parity.py --root "$ROOT" --only script_run`
  reports `TOTAL script_run oracle=253 native=253 matched=253 mismatched=0`.
  `compare_script_run.py` checks default execution digests (instructions, halt
  reason, decisions, writes, dispatched); it does not replay the phase-36
  event-context scenario. Do not close this entry until that scenario is
  replayed and the stored `RUNSCRIPT_VAR` matches.
- **Next:** replay `astest.ncs` with the same event context, compare the
  `SetLocalString` store/read, then add the case to `compare_script_run.py` (or
  a tracked harness) before removing this entry.

## DIV-2 — Python oracle has no `.mor` head-morph reader

- **Status:** OPEN (oracle coverage gap; native viewer implements the merge).
- **Evidence:** `docs/native/phase-34-area-actor-scene.md` ("Known
  divergence"): `src/dao_port/actor_binding.py` has the same body-model branch
  but no `.mor` reader, so actors with a body model keep no head on the Python
  side; the native viewer merges `HeadMorph` `.mor` presets (face, eyes,
  eyelashes, hair, beard). The entry also notes `bind_actor` digest parity does
  not cover morphology heads. Related facts:
  `docs/reverse-engineering/phase-30-humanoid-body-parts.md` and
  `docs/native/phase-42-physics-and-state.md` (preset fallback chain).
- **Current check:** `native/parity_manifest.json` entry `actors` compares cut
  actor bindings (`.cut -> .utc -> apr_base`), not `.mor` morph geometry;
  `compare_actors.py` passes 80/80 sampled cuts without exercising `.mor`.
- **Next:** implement `.mor` preset parsing in the Python oracle, add a head
  geometry/material digest comparable to the native merge, and add the corpus
  to the manifest.

## DIV-3 — FEV event decoding not implemented

- **Status:** PARTIALLY RESOLVED (phase 127). The event → wave table at the tail
  of every FEV1 file is now decoded and validated against the declared wave
  banks (`10,511` events / `90,168` waves over 2,417 files; `fev_events` parity
  2418 rows, 0 mismatches). 5,229 / 5,313 active placed sounds resolve to events
  (98.4 %); 84 remain unresolved (`amb_podsquish_em` 41, `amb_rootcreak` 34,
  `sfx_wtrfall_lrgmd1_lp` 5, four singles). The FMOD event tree/routing above
  the tail, music-state machine (`#music:`/`#duck:`/`SetMusicIntensity`), and
  sound-set GDA entry semantics are still not decoded; ambient/music/creature
  playback uses the event table with name/directory/bank matching.
- **Evidence:** `docs/native/phase-127-audio-playback.md`,
  `docs/reverse-engineering/phase-127-fev-events-and-audio.md`.
- **Current check:** `fev_events` via `compare_fev_events.py` ↔
  `dao-fev-scan --events`; existing `fev_scan` still compares headers/banks/
  categories (TOTAL 2418). No oracle/native check yet exists for the viewer-only
  sound resolver or mixer output.
- **Next:** decode the FEV event graph/state machine and sound-set GDAs, add a
  resolver parity check, and resolve the remaining 84 placements.

## Not divergences (by design)

- Protected V2.2 payloads (346 containers, 52 opaque `.are`, 868 protected
  templates) are intentionally skipped and never decrypted. Paired checks
  treat a scanner's nonzero exit from those counted skips as a note when the
  row stream and counts match the oracle exactly; any count or content
  difference fails.
- `_ll` / `_lowlod` are not LOD twins; the data shows zero name pairs.
- Feet/floor and static physics details are checked by the physics harnesses
  (`.phy` digest, placed props, collision probe), not by the viewer render path.
