# Native core — Phase 14: talk table (`TLK`)

## Scope

This phase ports the reading of talk tables (`TLK V0.2`) and the resolution of
string references, which feed dialogues, object names and locstrings.
Everything is read-only; the installation is never written. No text is extracted to a
file: the strings stay in memory, indexed by numeric id.

The installation has 811 `.tlk` under `talktables/`, 29.1 MB in total and 557,037
entries. All files use the same GFF4 schema and are read without error.

## Schema

A `.tlk` is GFF V4.0 with `file_type` `TLK ` and `type_version` `V0.2`. The
top-level struct has a single field:

- `19001`: list of structs of the `STRN` template (flags `0xc000`); the field stores
  a relative `u32` to the block, which starts with the count and continues with inline
  structs of 8 bytes.

Each `STRN` has:

- `19002`: `uint32` with the string id;
- `19003`: `string`, always indirect, with a relative `u32` to a UTF-16LE string
  prefixed by length in 16-bit units.

The reader validates `file_type` and `type_version` and rejects payloads that do not have
the string list.

## Semantics

- The entries preserve the file order. The text is stored exactly as it is in
  the file, including embedded and trailing NULs; there is no `strip`.
- `0xFFFFFFFF` is the "no string" reference. It appears 139,131 times in the
  installation, always with empty text, and is treated as normal data. In
  `singleplayer_en-us.tlk` it accounts for 48,687 of the 117,318 empty entries.
- Duplicates use the **last** value: `text_map()` and `lookup()` traverse the
  entries backwards. In the installation the only duplicate is the sentinel
  `0xFFFFFFFF`, with no divergent texts, but the rule is made explicit.
- Strings stay in UTF-8 after `utf16le_to_utf8`; isolated surrogate pairs
  become `U+FFFD`, like the oracle's `decode("utf-16-le", "replace")`.
  Therefore the digest uses UTF-8, not Latin-1: there is Russian and Polish text.

## Element limit

The `singleplayer_en-us.tlk` has 194,753 strings, above the generic limit of
100,000 of the GFF4 reader. The Python oracle `gff4.read_gff4`/`read_gff4_bytes`
gained the `max_elements` parameter (default `MAX_ELEMENTS = 100_000`) and
`talk_table` passes 10,000,000. In native, `parse_gff4` and
`parse_gff4_selected` also accept `max_elements`, keeping 100,000 as
default; `kTalkMaxElements = 10'000'000` raises the limit only for talk tables.
This avoids loosening the protection of the other formats.

## Digest

The per-file digest is FNV-1a 64 over, for each entry in file order:

```text
u32le id
u32le size in bytes of the UTF-8 text
bytes UTF-8
```

An empty file produces the offset basis (`cbf29ce484222325`). The same encoding
is in `src/dao_port/talk_table.py` and in `native/src/content/talk_table.cpp`.

## API and tool

- `src/dao_port/talk_table.py`: `TalkEntry`, `TalkTable`, `read_talk_table`,
  `read_talk_table_bytes`, `text_map`, `lookup`, `summary`, `to_dict`,
  `table_digest`.
- `native/include/dao/content/talk_table.hpp` +
  `native/src/content/talk_table.cpp`: `TalkEntry`, `TalkTable`,
  `read_talk_table`, `read_talk_table_bytes`, `text_map`, `lookup`,
  `unique_ids`, `duplicate_ids` and `digest`.

```bash
native/build/dao-talk-table "<root>"            # TSV per file
native/build/dao-talk-table "<file>" --summary
native/build/dao-talk-table "<file>" --id 71419
native/build/dao-talk-table "<file>" --entries --pretty
```

In directory mode, the CLI walks `*.tlk` and prints
`relative path`, number of entries, unique ids and digest. In file mode,
it prints the summary as JSON, a query by id or all entries. The summary
includes `path`, `entry_count`, `unique_ids`, `duplicate_ids`,
`empty_text_entries` and `digest`.

## Comparator and validation

```bash
PYTHONPATH=src .venv/bin/python native/tools/compare_talk_table.py "<root>"
```

The comparator:

1. reads the 811 files with the oracle and builds the expected TSV line of each;
2. runs the native binary once and compares the lines (count, unique ids and
   digest);
3. compares the `--summary` JSON of the first, middle and last file;
4. compares `--id` for the first entry, the last and the sentinel when
   present.

```text
files         811
entries   557,037
checks        820
failures        0
native     0.33 s
Python     ~6.7 s (includes reading and digest of all entries)
```

The largest file, `singleplayer_en-us.tlk`, has 194,753 entries, 146,066 unique
ids, 117,318 empty texts and digest `e5278de08f6ccc98`; the text of entry
71419 and the sentinel also match between native and Python.

## Tests

`tests/test_talk_table.py` covers entry order, trailing NUL preserved,
digest, `lookup`/last wins, `text_map`, duplicate ids, sentinel, summary,
`to_dict` with and without entries, type/version rejection and CLI
`--summary`/`--id`.

`native/tests/talk_table_tests.cpp` covers the same reading of a synthetic
payload, the known digest, last wins, duplicate ids, type/version rejection
and reading from disk.

Suite: 168 Python tests + 14 native executables.

## Next

1. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) to
   link creatures and placeables to the locstrings and models.
2. Expose the talk table in the runtime and combine the tables of the active module with
   those of the Addins.
3. Confirm in the PC files the mesh/model labels and the `CURV` curves of the
   Xbox 360 recompile before porting those readers.
