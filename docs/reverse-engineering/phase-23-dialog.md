# Phase 23 — Dialogs (`.dlg`)

Status: **Python oracle** reader validated against the installation; native port
pending (next step). It does not decode staging curves or the script conditions
(`IMAP`).

## Container and header

`.dlg` is a **GFF V4.0** with `file_type` = `DLG`. Read without writing through the same
`gff4` layer as the other formats (`read_gff4_bytes`). 1,835 files in the installation.

## Structure (labels observed in `alistair_main.dlg` and `aoa100_alarmed_man.dlg`)

Top:

| label | type | meaning |
|-------|------|-------------|
| `0x2ee4` | `str` | conversation name (e.g. `alistair_main`) |
| `0x2ee0` | `list` | indices of the starting lines (graph roots) |
| `0x2ee2` | `list` | lines (one `struct` per node) |
| `0x2ee3` | `struct` | shared speaker-reference template |

Each node of `0x2ee2`:

| label | type | meaning |
|-------|------|-------------|
| `0x2faa` | `str` | speaker (`OWNER`, `PLAYER`, object name) |
| `0x2fab` | `str` | listener |
| `0x2fa9` | talk string | `{strref, text}` — `text` usually empty (comes from the talk table) |
| `0x3070` | `list` | indices of the target lines (edges) |
| `0x2fad` `0x2fae` `0x2fb7` `0x2fb8` `0x2fb9` | `int` | flags (semantics unconfirmed) |
| `0x2fb3` | `struct` | optional staging (see below) |
| `0x2fb5` | `int` | `0xFFFFFFFF` (no target / sentinel) |
| `0x2fb6` | `int` | flag |
| `0x2fba` | `str` | comment |

Staging (`0x2fb3.0x0`), when present:

| label | type | meaning |
|-------|------|-------------|
| `0x138f` | `str` | `*.dlb` (speech/audio bank) |
| `0x1399` | `str` | `*.stg` (stage) |
| `0x1393` | `list` | `CURV` — camera curves (not decoded) |
| `0x1450` | `list` | `ACTR` — actors in the scene |
| `0x1388` | `float` | time/delay |

`0x30d4` (`IMAP`) is a per-line script map: conditions/actions (not interpreted).

## Reader (`src/dao_port/dialog.py`)

Exposes `DialogFile{name, roots, lines}` and `DialogLine{speaker, listener, strref,
text, links, flags(5), has_stage, sound, stage, actor_count, imap_count}`. The canonical
serialization (`canonical`) is the byte-for-byte contract with the native port; the
free-form body of the text stays **outside** the digest (only the `strref` enters) so as
not to depend on encoding.

## Scan (`native/tools/scan_dialog.py`)

    files 1754  errors 0  skipped_v22 81  lines 124925
    staged_files 707  staged_lines 35253  imap_lines 36850
    name_mismatch 0  root_out_of_range 0  link_out_of_range 0

83 V2.2 (encrypted DLC payloads) are skipped by rule; no readable `.dlg` failed and all
`roots`/`links` index real lines.

## Native reader (`dao-dialog`)

`native/include/dao/world/dialog.hpp` + `native/src/world/dialog.cpp` mirror the oracle
with the same `canonical`/FNV-1a64 `digest`:

- `canonical_dialog`/`digest_dialog` produce the same string (`\x1f` between parts, `|`
  between fields); the free text stays outside the digest.
- The line list (`0x2ee2`) comes as a **generic list** (`0xffff`, flags `list|ref`): the
  C++ reader exposes it as a struct indexed by element, and `parse_dlg` walks both forms
  (flat list or struct-shim), like the oracle's `_elements`.
- Tool: `native/build/dao-dialog "<root>" --dlg alistair_main.dlg --verbose` and
  `--scan`; `compare_dialog.py` runs the scan.
- Native test: `native/tests/dialog_tests.cpp` (canonical token, free text excluded,
  reference FNV vectors).

Validation: `compare_dialog.py` → **1,754 checks / 0 divergences**, 81 V2.2 skipped,
0 Python errors. Example: `alistair_main.dlg` → 3,327 lines,
`digest=bd52c223f03c15c4` (Python = native).

## Side finding: `zlib` entries were not inflated

42 `.dlg` from **V2.1** containers (`0x78 0xda`) arrived at the reader compressed: the
oracle's `ResourceManager.read_resolution` used `read_entry` (raw) instead of
`read_entry_payload` (inflates when there is a zlib header and the unpacked size is
larger). The native tools already used `read_entry_payload`, so Python was the wrong
side. Fixed: `read_resolution` now inflates, matching the native side. Revalidated:
`pytest` 220, model/dds/material/skinning/animation comparators 0 failures and the
reference render `plc_dwarfcrown` remains identical.

## Open

- Porting the reader to native (`native/src/dialog`) with an identical digest.
- Semantics of each flag (`0x2fad`…`0x2fb9`, `0x2fb6`) and of `0x2f44`/`0x2f48`.
- Encoding of the `IMAP` conditions and decoding of `CURV` (the same stalled quaternion
  problem as in phase 22).
- Resolve `text` through the talk table from the `strref`.
