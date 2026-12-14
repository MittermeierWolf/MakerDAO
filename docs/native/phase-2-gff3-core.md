# Native core — Phase 2: GFF V3.2 (`ARE`)

## Scope

After the containers, the next layer is GFF V3.2, the format of area files
(`ARE`), of object templates (`UTC`, `UTP`, `UTT`, `UTM`) and of other
gameplay resources. Unlike GFF V4.0 (`ARL`/`RML`/`PHY`), it uses labels
by name and is read entirely into memory.

`native/src/gff3/gff3.cpp` implements:

- 56-byte header (`type`, `version`, 12 counts/offsets);
- struct, field and label tables, with the size derived from the intervals
  between them — the same decision as the Python oracle, because the
  field-index and list-index counts in the header are bytes, not entries;
- all field types: 8/16/32/64-bit integers, `float`, `double`,
  `CEXOSTRING` (`u32` prefix), `RESREF` (`u8` prefix), `CEXOLOCSTRING`,
  `void`, nested struct and list;
- a struct's `DataOrDataOffset` is overloaded: for one field it is the direct
  index into the fields table; for two or more fields it is a byte offset into
  the field-indices table. The list offset is in bytes;
- dictionary semantics for repeated labels (the last value wins, but the
  position of the first is kept), like Python's `Struct3`;
- protection against excessive nesting and references outside the table.

The reader does not interpret the meaning of the fields: what decides whether
something is `CreatureList` or `XPosition` is the area layer, as in Python.

## Payload in memory

The game keeps some Addin `.are` files inside V2.1 RIMs compressed with zlib
(`stored_bytes` smaller than `unpacked_bytes`). `dao::content::read_entry_payload`
reads the entry and inflates the payload when the header is zlib. Nothing is
written to disk; the bytes stay in memory.

V2.2 entries of `designerareas.erf` remain opaque: the payload is not zlib and
is protected. They are counted as an error and are left for the
protection/decoding layer.

## Tools

- `dao-gff3-dump <file>` prints the tree as JSON; `--summary` shows only the
  counts.
- `dao-area-scan <root>` walks every ERF/RIM, reads each `.are`, counts the
  objects per list and prints an FNV-1a 64 digest of the entire tree.
- `native/tools/compare_gff3_hash.py` generates the same digest with the Python
  oracle.

Usage:

```bash
native/build/dao-gff3-dump "<area.are>" --summary
native/build/dao-area-scan "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff3_hash.py "<root>" > python.tsv
diff native.tsv python.tsv
```

## Validation against the installation

On the reference installation, `dao-area-scan` finds:

```text
containers               10,506
.are files                   680
structs                  259,100
creatures                20,720
placeables               17,937
triggers                 11,149
waypoints                15,057
sounds                   13,109
stages                    3,248
objects                  81,220
errors                       52   (protected V2.2)
time                      2.74 s
```

The `modules/` subset has **605 files and 71,706 objects**, exactly the numbers
from the previous Python validation. Beyond the counts, the per-file digest was
compared with the oracle on all 680 files, including nested structs, lists,
locstrings and all scalar types: **identical output, no differences**.

## Fix for the single-field struct case

The initial scan of the templates found `abomination_a.utc` with single-field
structs whose `DataOrDataOffset` values are `36`, `37` and `328`–`336`. These
values are not aligned offsets into the field-indices table; they are valid
indices of the fields table. The BioWare GFF format, table 3.3 of
`Struct.DataOrDataOffset` ([archived copy of the official PDF](https://nwn.wiki/download/attachments/327727/Bioware_Aurora_GFF_Format.pdf?api=v2)),
specifies this encoding: when `FieldCount == 1`, the value is a direct index
into the fields table; with more than one field, it is a byte offset to a
sequence of indices. The Python parser, the native parser and the fixture
builder now apply this distinction. The rule was exercised on synthetic
fixtures and will be validated when reading the real templates before advancing
the template reader.

## Native tests

`native/tests/gff3_tests.cpp` assembles synthetic payloads in memory and covers:

- inline string, resref and integer;
- locstring with multiple languages;
- list with nested struct;
- repeated label (last value wins);
- unsupported version;
- inconsistent struct count;
- truncated string.

## Next

1. Read the object templates (`.utc`, `.utp`, `.utt`, `.utm`) and the talk table
   of the locstrings.
2. Port GFF V4.0 (`ARL`/`RML`/`PHY`) and `.opf`/`.phy`.
3. Implement the resource index and resolution by layer/`Priority`/language
   in C++.
