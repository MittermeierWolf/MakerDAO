# Native core — Phase 3: GFF V4.0 structure

## Scope

GFF V4.0 is the format of `CIF` (campaign configuration), `ARL` (area
layout), `RML` (room layout) and `PHY` (physical collision), among others. Unlike
GFF V3.2, it uses numeric labels, struct templates and per-field flags;
some files have lists with hundreds of thousands of cells, so the reader
was split into two layers:

1. **structure** — header, template table and field declarations;
2. **values** — decoding of instances, references, lists and generics.

This phase delivers layer 1. It describes the schema of any file without
decoding values, which already allows inspecting large `ARL`/`RML` files and
prepares the decoder for the next phase.

## Implemented format

- `GFF ` signature followed by `V4.0` (or `V4.1`, explicitly rejected
  because it needs the shared string table);
- `0x1C`-byte header: platform, file type, type version,
  template count (`0x14`) and data offset (`0x18`);
- 16-byte struct template: label in **big-endian**, count and offset
  of the field declarations, struct size;
- 12-byte field declaration: label, `typeAndFlags` and offset;
- `typeAndFlags`: type in the low 16 bits, flags in the high 16 bits —
  `0x8000` list, `0x4000` struct, `0x2000` reference;
- `label_tag`: the four label bytes in big-endian, when all of them are
  printable ASCII (for example `CIF `, `ARL `, `RML `).

The reader rejects a short header, a missing signature, a zero template
count, a data offset outside the file and a field table that exceeds the
buffer.

## API

```cpp
namespace dao::gff4 {

struct FieldDeclaration {
  std::uint32_t label;
  std::uint16_t type;
  std::uint16_t flags;
  std::uint32_t offset;
  bool is_list() const;
  bool is_struct() const;
  bool is_reference() const;
};

struct StructTemplate {
  std::uint32_t index;
  std::uint32_t label;
  std::uint32_t size;
  std::vector<FieldDeclaration> fields;
};

struct GFF4Structure {
  std::string source;
  GFF4Header header;
  std::vector<StructTemplate> templates;
};

GFF4Structure parse_gff4_structure(std::span<const std::byte> data, ...);
GFF4Structure read_gff4_structure(const std::filesystem::path& path);

}
```

There are also `type_name_string`, `label_tag` and `known_field_label` for the
CIF/area labels already mapped.

## Tools

```bash
native/build/dao-gff4-scan "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_structure.py "<root>" > python.tsv
diff native.tsv python.tsv
```

The scanner walks `.arl`/`.cif` files on disk and `.rml`/`.gff`/`.phy` entries
inside ERF/RIM (inflating zlib when necessary). Each line carries the type, the
version, the template count, the total number of fields and an FNV-1a digest of
the structure. Entries with these extensions that do not start with the GFF4
signature are counted as ignored, not as errors.

## Validation against the installation

```text
GFF4 files               29,767
templates               451,275
fields                3,040,932
ignored                   2,359
errors                        0
time                     20.0 s
```

The per-file digest was compared with the Python oracle on all 29,767 files,
including header, big-endian labels, flags, offsets and field order:
**identical output, no differences**. The subset includes `CIF`, `ARL`, `RML` and
`PHY`.

## Native tests

`native/tests/gff4_tests.cpp` assembles synthetic headers and tables and covers:

- reading of header, template and fields;
- big-endian label with printable tag and label without tag;
- list, struct and reference flags;
- rejection of `V4.1`;
- missing signature;
- file without templates;
- field table beyond the buffer.

## Next

1. Decode values: scalars, UTF-16/ASCII strings, `tlkstring`,
   vectors, matrices, references, lists and `generic` fields.
2. Port `.opf`/`.phy` and wire `ARL`/`RML` to the area loader.
3. Implement the resource index and layer resolution in C++.
