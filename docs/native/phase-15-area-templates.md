# Native core — Phase 15: area object templates

## Scope

This phase reads the GFF3 templates referenced by area objects:
`.utc` (creature), `.utp` (placeable), `.utt` (trigger) and `.utm` (merchant).
The reader keeps the complete GFF3 tree and projects the common fields used for
identity, name, conversation and script. No resource is extracted to disk.

The resolution uses the existing `ResourceManager`, whose precedence is still a
heuristic. The tool follows the provisional winner of that policy, not the
proven engine order in all conflicts. Protected V2.2 entries are
counted and ignored; they are not decrypted.

## Observed fields

All readable resources in this scan are GFF V3.2 and the `file_type` matches
the extension. In the sampled/scanned set:

- `UTC`: `TemplateResRef`, `Tag`, `EventScript`, `LocName` and usually
  `Description`; the conversation uses `DialogResRef`.
- `UTP`: `TemplateResRef`, `Tag`, `EventScript`, `LocName` and `Conversation`.
- `UTT`: `TemplateResRef`, `Tag` and `EventScript`; there is no `LocName` in the 850
  readable templates.
- `UTM`: `Tag`, `EventScript` and `LocName`; there is no `TemplateResRef` in the 66
  readable templates.

`LocName` and `Description` are `CEXOLOCSTRING`: the reader preserves `string_ref`
and the inline strings. Most of the observed locstrings use only the numeric
reference and have no inline text. Conversion to text via TLK is still a separate
operation; this reader does not choose a language or replace a missing value.
`Conversation` and `DialogResRef` stay distinct. `EventScript` is exposed as
RESREF, without inferring script execution.

`TemplateResRef` is preserved literally. In two readable `.utc` it does not
match the resource name (an empty value and a value `dog`); the reader does not
force the file name as a fallback. Fields specific to each type remain
accessible through the complete `root` tree, without discarding fields not yet
projected.

## Opt-in bindings in the runtime

The runtime now accepts `--templates` along with `--campaign`/`--cif`. The option
also includes the existing `objects` summary and adds `object_templates`:

- one binding per object, preserving the index and `kind` from the `.are`;
- `creature` looks for `.utc`, `placeable` looks for `.utp` and `trigger` looks for
  `.utt`; waypoint/sound/stage get `unsupported_kind`;
- `missing_resref`, `not_found`, `protected_v22`, `invalid` and `resolved` are
  explicit states, not object defaults;
- `ambiguous` and `tied` remain visible in each binding; the resolved template
  appears once in the catalog and the bindings point by
  `template_index`;
- the catalog contains `LocName.string_ref`, but does not yet query the TLK.

In the `arl100ar_redcliffe_village` area test, the JSON contains 346 bindings:
222 resolved, 22 triggers without `TemplateResRef` and 102 objects not covered
by the three direct types. There are 102 unique templates; 76 have collisions tied
by the layer/`Priority` heuristic. These values describe the output of the
provisional resolver, they do not prove that the engine chooses the same containers.

## GFF3: struct with one field

The survey revealed that the `DataOrDataOffset` field of a GFF3 struct has
two encodings: with `FieldCount == 1`, it is the direct index in the field table;
with more than one field, it is a byte offset in the field-indices table (BioWare
GFF format, table 3.3). The Python and C++ parsers and the fixture generator were
fixed in phase 2; `docs/native/phase-2-gff3-core.md` records the evidence and
the tests. This fix is necessary for many nested structs of the
templates.

## Local coverage

The provisional index lists 7,267 names in the four suffixes. The scan found:

```text
readable winning templates         6,399
opaque V2.2 winning templates        868  (420 UTC, 347 UTP, 95 UTT, 6 UTM)
errors in readable winners             0
inflated zlib payloads                99
native time                        ~0.9 s
```

The 868 V2.2 were skipped by the container version identifier, before
reading the payload. The count is not a claim that the engine would use
exactly the same winner: collisions still depend on the heuristic index
policy.

## API and tools

- Python: `src/dao_port/area_templates.py` defines `AreaTemplate`,
  `read_area_template_bytes`, `read_area_template_resource`, `summary` and an
  FNV-1a digest of the entire GFF3 tree. `resource_container.read_entry_payload`
  inflates recognized zlib in memory; `ResourceManager.read()` still
  returns stored bytes.
- C++: `native/include/dao/world/area_templates.hpp` and
  `native/src/world/area_templates.cpp` provide the same projection and digest.
- CLIs: `dao-area-templates <root>` scans the four types; `--template
  abomination_a.utc --pretty` shows the projection of a resource without dumping the
  whole tree. The scan output is TSV of container/entry/type/count and
  digest; the list does not include the game text.

```bash
native/build/dao-area-templates "<root>" > /tmp/templates-native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_templates.py "<root>"
native/build/dao-area-templates "<root>" --template abomination_a.utc --pretty
PYTHONPATH=src .venv/bin/python -m dao_port.area_templates "<root>" \
    --template abomination_a.utc --pretty
```

## Comparison and tests

The comparator reads the same winning resources in both readers and compares
count, `file_type`, number of structs and digest of each complete tree.
It also compares the JSON projection of a sample of each type:

```text
resources in scope             7,267
compared trees                 6,399
protected V2.2 skipped           868
JSON projections                   4
failures                           0
```

`tests/test_area_templates.py` covers field extraction, locstrings, digest,
type/suffix, tree preservation and file reading. The native tests
cover the same projection, fixed digest and rejections. `test_resource_container.py`
checks zlib inflation and preservation of an unrecognized payload. The runtime
also compares `--templates` between Python and C++ as the sixth scenario: **6
scenarios, 0 failures**. The suite after this integration: 178 Python tests and 15
native executables.

## Next

1. Resolve `LocName` against the talk tables of the module and enabled Addins,
   after fixing the table set and the language/`_f` variant policy.
   Done in `docs/native/phase-16-talk-table-set.md`: exact language, separate `_f`
   and explicit conflicts.
2. Connect conversations/scripts to the corresponding resources without asserting
   unobserved execution semantics. Final conflict resolution is still
   pending engine observation.
