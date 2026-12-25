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

- **Status:** OPEN (not implemented; `.fev` metadata only).
- **Evidence:** `PROJECT_STATE.md` "Blocked": `.fev` event decoding is not
  implemented (FMOD event compiler metadata); `4,713/5,442` placed sounds
  resolve without it. `docs/native/phase-44-cutscene-playback.md`: `_f` event
  existence is currently approximated by FSB sample presence; FEV event
  existence remains open.
- **Current check:** `compare_fev_scan.py` / `dao-fev-scan` compare headers,
  bank/category tables and canonical bytes only (`fev_scan` TOTAL 2418); no
  event graph or placed-sound event resolution is compared.
- **Next:** parse the `.fev` event/category/routing graph in the oracle and
  native reader, resolve the remaining placed sounds and `_f` variants, and add
  an event-resolution check to the manifest.

## Not divergences (by design)

- Protected V2.2 payloads (346 containers, 52 opaque `.are`, 868 protected
  templates) are intentionally skipped and never decrypted. Paired checks
  treat a scanner's nonzero exit from those counted skips as a note when the
  row stream and counts match the oracle exactly; any count or content
  difference fails.
- `_ll` / `_lowlod` are not LOD twins; the data shows zero name pairs.
- Feet/floor and static physics details are checked by the physics harnesses
  (`.phy` digest, placed props, collision probe), not by the viewer render path.
