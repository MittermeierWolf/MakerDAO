# Native core — Phase 1: ERF/RIM containers

## Why C++ now

Until now the code was Python because the work was to **discover and validate
formats**, not to run the game. Python made it possible to open 18,448 files,
compare candidates, test offset hypotheses and fix parsers in minutes,
with the real installation as read-only input. That code is the
reverse-engineering **oracle**: it remains the reference for validating the port
and the tool for investigating new formats.

The port itself cannot be Python: the target is a native runtime, with a game
loop, renderer, physics, streaming and integration with the game's libraries. The
chosen language is **C++20**, not C, because the runtime will need
`std::span`, containers, RAII, error handling and, later, integration
with SDL/Vulkan/PhysX and with the formats already mapped. C would remain possible,
but it would require manually reimplementing structures that C++ offers with
type safety.

The switch happens layer by layer, not all at once. The criterion is: **the format
is stable and validated against the installation**. The first layer is containers,
because everything else (resource index, area, collision) depends on it.

Python will not be embedded in the runtime. It remains:

- a reverse-engineering and inspection tool;
- an oracle for comparing bytes, counts and names;
- a generator of synthetic fixtures for the native tests.

## Scope of this phase

`native/src/content/container.cpp` reads only the header and the entry table:

- `ERF V2.0` signature in ASCII or UTF-16LE (the real installation uses UTF-16LE);
- V2.0: start `0x20`, 72-byte entry, 64-byte UTF-16LE name;
- V2.1: start `0x20`, 44-byte entry, 32-byte ASCII name;
- V2.2: start `0x38`, 76-byte entry, 64-byte UTF-16LE name,
  `flags`, `module_id` and 16-byte digest;
- entry count at `0x10`, configurable limit of 100,000;
- names decoded to UTF-8, cut at the NUL and trimmed;
- no payload is read, extracted or decrypted.

The reader rejects a table that exceeds the file size, a count above the
limit and a header shorter than 32 bytes. An `ERF` signature with an unknown
version is marked as recognized but unsupported, instead of failing.

## API

```cpp
namespace dao::content {

struct ContainerEntry {
  std::string name;
  std::uint32_t offset;
  std::uint32_t stored_bytes;
  std::optional<std::uint32_t> unpacked_bytes;
};

struct Container {
  std::string source;
  std::uint64_t file_size;
  std::string signature;
  ContainerVersion version;
  bool recognized;
  bool supported;
  std::uint32_t entry_count;
  std::uint16_t entry_size;
  std::uint64_t table_end;
  std::vector<ContainerEntry> entries;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> module_id;
  std::string password_digest_hex;
};

Container parse_container(std::span<const std::byte> data, ...);
Container read_container(const std::filesystem::path& path, ...);

}
```

`parse_container` works on bytes in memory and is what the tests use.
`read_container` reads only the necessary prefix of the file and never loads the
payload.

## Build and tests

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

The native tests assemble synthetic containers in memory for V2.0, V2.1 and
V2.2 and cover UTF-16LE signature, ASCII signature, trimmed names, entry
limit, table beyond the file and reading from disk.

## Validation against the installation

The native scanner walks the installation and reads only headers and tables:

```bash
native/build/dao-container-scan "<root>" --json
```

Result on the reference installation, identical to Python's:

```text
files                    10,506
recognized               10,506
supported                10,506
V2.0                     10,142 files      263,011 entries
V2.1                         18 files          730 entries
V2.2                        346 files       45,926 entries
total entries           309,667
errors                        0
time                      0.65 s
```

Beyond the counts, the names, offsets, stored sizes and unpacked sizes were
compared line by line with Python on samples of the three versions (V2.0, V2.1
and V2.2), with no differences.

## Next

1. Port the GFF V3.2 (`ARE`) reader to C++, comparing with `gff3.py` and with
   the 71,706 objects already read.
2. Port the GFF V4.0 (`ARL`/`RML`/`PHY`) reader and the `.opf`/`.phy`.
3. Implement the resource index and resolution by layer/`Priority`/language
   in C++.
4. Only then assemble the native area loader and, after that, the renderer.
