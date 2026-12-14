# Phase 6 — Module configuration in GFF

## Discovery

Modules are not described by XML. The file:

```text
modules/single player/singleplayer.cif
```

has the header:

```text
GFF V4.0
PC
CIF V0.1
```

It is a GFF V4.0 of type `CIF` (module configuration), with 48.136 bytes in
this installation. The installation contains only the `single player` module;
the other contents live in `Addins/<uid>/module/...` and are selected by the
catalog.

## Confirmed structure

The GFF V4.0 layout was validated against the public description of the format
and against the public xoreos reader (`gff4file.cpp`, `gff4fields.h`,
`engines/dragonage/campaign.cpp`). The local header is:

```text
0x00  "GFF V4.0"
0x08  "PC  "
0x0C  "CIF V0.1"
0x14  3                      number of structs
0x18  0x1F0                  start of the data section
0x1C  "CMPN"  + 27 fields
0x2C  "VARS"  +  3 fields
0x3C  "RIM "  +  4 fields
0x1F0 data
```

Each template is 16 bytes. Each field declaration is 12 bytes: `label`,
`typeAndFlags` and `offset`. The type is in the low 16 bits and the flags in the
high 16 bits:

```text
0x8000 list
0x4000 struct
0x2000 reference
```

`struct` fields use the type as the template index. `generic` fields (type
`65535`) contain a sequence of 8-byte elements: `typeAndFlags` followed by a
relative pointer to the value. Lists use a `uint32` count followed by the
elements. Strings use a `uint32` length followed by UTF-16LE; the length
includes the NUL terminator, which is removed only in the port's model layer.

## `CIF` labels

The numeric labels match the public GFF4 field table:

| Label | Name | Use |
| --- | --- | --- |
| 3290 | `RimTreeRootNode` | root of the area tree |
| 3291 | `RimTreeRimList` | two strings: environment and layout RIM |
| 3292 | `RimTreeChildList` | list of child nodes |
| 3293 | `RimTreeNodeTag` | node tag |
| 3294 | `RimTreeNodeResRef` | area resref, when it is a leaf |
| 17000 | `ScriptVarTable` | list of variables |
| 17001 | `ScriptVarTableName` | variable name |
| 17002 | `ScriptVarTableType` | variable type |
| 17003 | `ScriptVarTableValue` | generic value |
| 17100–17105 | `CampaignCIFEntry*` | area, list, position, orientation and entry scripts |
| 17106–17114 | `CampaignCIFDisplayName*` | name per language |
| 17115–17123 | `CampaignCIFDescription*` | description per language |
| 17124 | `CampaignCIFPackagesList` | list of additional packages |

The languages follow the order `en-us`, `fr-fr`, `de-de`, `pl-pl`, `ru-ru`,
`it-it`, `es-es`, `hu-hu`, `cs-cz`.

## Observed content

Summary of the local `singleplayer.cif`:

```text
entry area             default_start_area
entry script           sp_module
variables               130
RIM tree nodes          431
areas                   238
unique environments     152
unique layout RIMs      191
additional packages     none
```

The root has the tag `Single Player` and 192 child groups. Intermediate nodes
group areas and have no resref. Leaves have `RimTreeNodeResRef` and a list of
two strings. Example:

```text
tag/area:      arl100ar_redcliffe_village
environment:   lak100d
layout:        al_arl01al_redcliffe_villag
```

Resrefs are truncated at 16 characters, as in the original format.

## Mapping to files

Each area points to two sets of RIMs:

```text
environment  packages/core/env/<environment>/<environment>.rim
layout       modules/<module>/data/<layout>.rim
```

For the `single player` module:

```text
packages/core/env/lak100d/lak100d.rim
modules/single player/data/al_arl01al_redcliffe_villag.rim
```

The environment directory also contains variants such as
`<environment>_0_1_0.rim`, `<environment>.gpu.rim` and `.arl`/`.opf` files. The
`CIF` names only the main RIM; the variants belong to the environment's internal
loading and are not listed as separate areas.

## Variables

The 130 variables use types `1` (int), `3`/`12` (string/resource) and `4`
(void). The values come from a `generic` field, whose element declares the real
type and points to the data. Examples:

```text
LOG_ACTIVE                   int     0
APP_RANGE_VALUE_CRISIS       int     0
PARTY_BANTER_DIALOG_FILE     string  party_ran_banter.dlg
RUNSCRIPT_VAR                string  (empty)
```

## Validation against the installation

The command `dao-module-config --validate --root <installation>` checks all 238
RIM pairs without opening the files:

```text
areas                    238
missing environments       0
missing layouts            1  (al_char_stage, debug area)
case divergence            1  (Den201d in the CIF, den201d on disk)
```

Two consequences for the port:

1. Path resolution must be case-insensitive per component, as on Windows. A
   naive Linux path would fail on `Den201d`.
2. `al_char_stage` is referenced by the test area `char_stage`, but does not
   exist on disk. The absence must be treated as optional content, not as
   corruption of the installation.

## Tools

```bash
PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" --summary --pretty

PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" \
  --validate --root "<root>" --pretty
```

The generic GFF4 reader is in `src/dao_port/gff4.py` and the campaign model in
`src/dao_port/module_config.py`. Both are read-only.

## Limitations

- no RIM/ERF payload was extracted or decrypted;
- the environment loading order and the semantics of `gpu.rim` have not yet been
  confirmed in the binary;
- the relationship between the `CIF` and the DLC/AddIn manifests (priority,
  extended module) remains the next target;
- the original installation remained read-only.

## Next target

1. Open a layout RIM and an environment RIM and map the resources each one
   provides.
2. Correlate the `CIF` with the binary's Resource Manager: how the list of
   `RimTreeNodeResRef` becomes effective loading.
3. Confirm the precedence rule among `packages/core`, `modules`, `Addins` and
   patches after the area tree is loaded.
