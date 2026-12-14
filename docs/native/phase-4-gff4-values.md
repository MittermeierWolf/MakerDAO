# Native core — Phase 4: GFF V4.0 values

## Scope

Phase 3 delivered the structure of a GFF V4.0 file: header, templates and
field declarations. This phase decodes the instances: scalars, strings,
talk strings, vectors, matrices, references, lists and `generic` fields.

The reader was kept split into two layers. The structure can be inspected
without touching the giant `ARL`/`NAVI` lists, and value decoding uses
selection by file type to read only the fields the runtime needs.

## Implemented format

- `Value4` is an explicit union:
  `none`, `integer`, `number`, `text`, `tlk`, `numbers`, `struct_value` and
  `list`; recursive structs use `std::shared_ptr`.
- Scalars: `u8`, `i8`, `u16`, `i16`, `u32`, `i32`, `u64`, `i64`, `f32`,
  `f64`, including type `18` (integer divided by 65536).
- Strings: `string` (type 14) is `u32` + UTF-16LE units; `ascii_string`
  (type 15) is `u32` + bytes. The replacement of invalid UTF-16 with `U+FFFD` is
  identical to Python's.
- Talk string: `(talk table id, string ref)`; `ref` `0` or `0xFFFFFFFF`
  means no inline string.
- Vectors and matrices: `vector3f`, `vector4f`, `quaternionf`, `color4f`,
  `matrix4x4f`.
- Structs: direct reference, list of structs and list of references. The list
  of references adds one `u32` indirection per element; the real list of structs
  uses `0xC000` without extra indirection.
- `generic`: element `(typeAndFlags, payload)`; the payload is relative to
  `data_offset` when the field is a reference, and inline otherwise. A
  non-list `generic` keeps the position of the field itself. Synthetic structs
  receive `position = 0`, like the Python oracle.
- `include` limits only the top-level fields; `skip` applies at any
  depth, mirroring `area_layout.py`, `room_layout.py` and `phy_scene.py`.
- `V4.1` remains rejected: it requires the shared string table.

## Depth limit

The limit was 32 levels, but 50 `.phy` files from
`packages/core/data/modelhierarchies.erf` and
`packages/core_ep1/data/modelhierarchies.erf` failed with
`generic nesting exceeds the depth limit`.

The Python oracle failed on exactly the same 50 files, so it was not a
difference in C++ semantics. The cause is the model hierarchy tree:
each node adds struct and `generic` levels. The greatest depth measured
in the installation is **37** (`c_mtenclea_0.phy`).

The limit was raised to **64** in both readers. It remains a
protection against cyclic references, not a format limit. With 64, the 50
files pass and the full scan of the installation ends with **0 errors**. The
GFF reader of the Xbox 360 recompile also uses 64 as the limit, which
corroborates the choice.

## API

```cpp
namespace dao::gff4 {

enum class ValueKind : std::uint8_t {
  none, integer, number, text, tlk, numbers, struct_value, list
};

struct Value4 {
  ValueKind kind;
  std::int64_t integer;
  double number;
  std::string text;
  std::uint32_t strref;          // talk-string table id
  std::vector<double> numbers;   // vectors and matrices
  Struct4Ptr structure;
  std::vector<Value4> list;
};

struct FieldValue4 {
  std::uint32_t label;
  std::uint16_t type;
  std::string type_name;
  bool is_list;
  Value4 value;
};

struct Struct4 {
  std::int32_t template_index;
  std::uint32_t label;
  std::uint32_t position;
  std::vector<FieldValue4> fields;
};

GFF4File parse_gff4(std::span<const std::byte> data, std::string source = {});
GFF4File parse_gff4_selected(std::span<const std::byte> data,
                             const LabelSet* include = nullptr,
                             const LabelSet& skip = {},
                             std::string source = {});
GFF4File read_gff4(const std::filesystem::path& path);
GFF4File read_gff4_selected(const std::filesystem::path& path,
                            const LabelSet* include = nullptr,
                            const LabelSet& skip = {});

}
```

## Tools

```bash
native/build/dao-gff4-values "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_values.py "<root>" > python.tsv
diff native.tsv python.tsv
```

Each line carries path, type, number of structs, number of fields and an FNV-1a 64
digest of the value tree. The canonical digest encoding is the same as
Python's: `S` + template/label/position/field_count, and per field
label/type/is_list/type_name/value, with `n`, `i`, `d`, `s`, `k`, `v`, `L`.

## Validation against the installation

```text
GFF4 files               29,767
structs               1,547,144
fields                6,784,384
ignored                   2,359
errors                        0
time                     20.5 s
```

The per-file digest was compared with the Python oracle on all 29,767 files:
**identical output, no differences**. This includes the 50 model-hierarchy `.phy`
files that previously failed on both sides.

## Native tests

`native/tests/gff4_values_tests.cpp` assembles synthetic files and covers:

- scalars, UTF-16 strings and talk strings;
- vectors and matrices;
- references and lists of structs;
- lists of scalars;
- `generic` inline, in a list and by reference;
- `include` and `skip`;
- replacement of invalid UTF-16 and ASCII fallback;
- null references;
- rejection of `V4.1`.

Full suite: **160 Python tests + 31 native tests**.

## Next

1. Port `.opf` and the collision fields of `.phy` used by `area_scene.py`.
2. Implement the resource index and resolution in C++.
3. Assemble the native area loader on top of containers, GFF3, GFF4 and collision.
