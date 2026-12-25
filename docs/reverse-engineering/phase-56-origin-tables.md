# Phase 56 — Origin tables from the shipped GDA/XML data

Date: 2026-12-25. Scope: remove the hand-maintained origin area/template/morph
values from `native/tools/dao-game.cpp` and read them from the installation,
keeping only origin identity and story wiring in source. Also fixes the
English-only doc path and settles the derived-reference-render policy.

## Sources and hashes

All extraction was read-only through the Python oracle
(`ResourceManager.resolve` + `read_gff4_bytes` / `read_resolution`).
Installation root is `<root>`; hashes are SHA-256 of the winning entry payload
unless noted.

| Resource / file | Winner | Version | Payload bytes | SHA-256 |
|---|---|---|---:|---|
| `background_defaults.gda` | `packages/core/data/2da.erf` | V2.0 | 2,288 | `162a60f00b41d91dce31db7abc1b2b4156a594e3ffea2fe03c9872ab1009ab9e` |
| `background_names.gda` | `packages/core/data/2da.erf` | V2.0 | 472 | `98c6cd8a88d340477f551f0e399bc473661e8e9b269355085fcecc8f63bb149e` |
| `backgrounds.gda` | `packages/core/data/2da.erf` | V2.0 | 868 | `6bf1f49a6eec927d8a3a102121b1ad5b5e25ee68c7e3d46521206941545b1e8b` |
| `chargen_preload.gda` | `packages/core/data/2da.erf` | V2.0 | 882 | `57328dbef4d61a5687e40a20a343e09e08b0b259250b0da1b51576923588be01` |
| `chargenmorphcfg.xml` | `packages/core/data/misc.erf` | V2.0 | 16,017 | `f8c97983502ee447a7c293e839fb22a418a0c63e8391bca9e711e0dd5482c541` |
| `singleplayer.cif` (file) | `modules/single player/` | — | 48,136 | `aa28edd7c369c95d36cf786d52908045d4cb7346ddf1e7f9617fe65c0d5cd2f6` |

Container file hashes for reproducibility: `2da.erf`
`bb6159a038fc79d63bb09720fc9448bc51f42ddd978ed9445a8c1a8bef641634`,
`misc.erf` `3e645e7d1c04c2ec6c243e2e14b4ed71b504882a1f0012cb1b6b91be3031fca5`.

Extraction command (shape):

```bash
PYTHONPATH=src .venv/bin/python - <<'PY'
from dao_port.resource_manager import ResourceManager
from dao_port.gff4 import read_gff4_bytes
m = ResourceManager(ROOT, use_cache=True)
d = read_gff4_bytes(m.read_resolution(m.resolve("background_defaults.gda")))
for row in d.top_level.get(10003).value:
    print({f.label: f.value for f in row.fields})
PY
```

## `background_defaults.gda` (13 rows: 1 invalid + 12 playable rows)

GFF4 V0.2 GDA: top-level `10002` columns, `10003` rows; rows have fields
`10005` id, `10006` label, `10007` StartArea, `10008` StartWaypoint,
`10009` TEMPLATE (plus `10010`/`10011` default male/female name strrefs,
`10012` surname strref, `10013` ability/plot value, not used by the picker).

Observed id encoding: `race = id / 1000` (1 dwarf, 2 elf, 3 human),
`class = (id / 100) % 10` (1 warrior, 2 mage, 3 rogue),
`background = id % 100` (1 Dalish, 2 Commoner, 3 City, 4 Magi, 5 Noble).
This is an inference from all 12 shipped rows (both id and label agree):
`1102 Dwarf, Commoner Warrior`; `1105 Dwarf, Noble Warrior`;
`2101 Elf, Dalish Warrior`; `2103 Elf, City Warrior`; `2204 Elf, Mage`;
`2301/2303/3204/3305` rogue/mage/human variants; `3105 Human, Noble Warrior`.

| Origin (menu) | race/bg | row id | StartArea | TEMPLATE | name strref |
|---|---:|---:|---|---|---:|
| Human Noble | 3/5 | 3105 | `bhn100ar_castle_cousland` | `default_hm_noble.utc` | 323988 |
| Dalish Elf | 2/1 | 2101 | `bed100ar_forest_clearing` | `default_elf_dal_w.utc` | 238906 |
| City Elf | 2/3 | 2103 | `bec110ar_players_house` | `default_elf_city_w.utc` | 238907 |
| Magi | 3/4 | 3204 | `bhm500ar_tower_harrowing` | `default_mage.utc` | 238912 |
| Dwarf Noble | 1/5 | 1105 | `bdn120ar_royal_palace` | `default_dw_noble_w.utc` | 238909 |
| Dwarf Commoner | 1/2 | 1102 | `bdc200ar_slums` | `default_dw_comm_w.utc` | 238908 |

All six StartAreas are present in `singleplayer.cif` (verified through
`dao::content::read_campaign`). The corrected Dalish/City areas match their
`bed100cs_intro.cut` / `beccs_intro.cut` resources; the previous hardcoded
`bed200ar_dalish_camp` / `den300ar_elven_alienage` were wrong.

## `background_names.gda` (6 rows: id 0 + 5 backgrounds)

Fields: `10005` id, `10006` label, `10007` Dwarf name strref,
`10008` Elf name strref, `10009` Human name strref. Core talk-table lookups:
238906 `Dalish Elf`, 238907 `City Elf`, 238908 `Dwarf Commoner`,
238909 `Dwarf Noble`, 238912 `Magi`, 323988 `Human Noble`.
The picker resolves the name through `core_en-us.tlk` using the strref for the
selected race/background pair; the seed name remains the fallback.

## Default body template note (observed, not used as the walking body)

`default_*.utc` from `background_defaults.gda` live in
`packages/core/data/chargen.rim` and all carry `Appearance_Type = 2`
(`Elf` in `apr_base.gda`) with tag `player`; they are chargen preload objects,
not per-origin visible bodies. The runtime therefore keeps the designer
placeholder templates for the walking body:
`player_placeholder_human_m.utc` (Appearance 15, Human),
`player_placeholder_elf_m.utc` (Appearance 2, Elf),
`player_placeholder_dwarf_m.utc` (Appearance 3, Dwarf). The loader derives
`player_placeholder_<race>_m` from the row's race and validates it against the
resource index; it still verifies the GDA `default_*.utc` template exists.

## `.mop` head preset source

`chargenmorphcfg.xml` (UTF-8 with BOM) has
`<morph_config><heads><human_male>`, `<elf_male>`, `<dwarf_male>`, ... each
with `<resource name="...mop"/>` in order. The first entry per male section is
`HM_CPS_P01.mop`, `EM_CPS_P01.mop`, `DM_CPS_P01.mop`; the loader reads the
section matching the origin race rather than hardcoding those names. The
native XML parser now skips a leading UTF-8 BOM.

## Unknowns / inferences

- **Observed:** the id encoding, StartArea/TEMPLATE values, name strref
  mapping, and first `.mop` entries listed above.
- **Inference:** the picker chooses the lowest-id row (warrior default, or the
  single human-mage row) for each race/background pair; the displayed menu
  order remains explicit because the table has no menu-order column.
- **Unknown:** whether any DLC overrides `background_defaults.gda` with a
  different row set; the base `2da.erf` winner is what the current loader uses.
- Story wiring (intro cut and opening talk tags) has no GDA/CIF row and stays
  in `dao-game.cpp`.
