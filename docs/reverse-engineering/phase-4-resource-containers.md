# Phase 4 — Resource containers

## Initial inventory

A scan of the installation that looked only at names, extensions, sizes and the
first 32 bytes found approximately:

| Extension | Count |
|---|---:|
| `.erf` | 503 |
| `.rim` | 10.003 |

There are also `.gpu.rim` files, which belong to the RIM family despite the
compound extension.

The main distribution areas are:

```text
packages/core/
packages/core_ep1/
modules/single player/
Addins/*/
```

## Observed signature

The first 16 bytes of the analyzed samples decode as UTF-16LE in two observed
versions:

```text
ERF V2.0
ERF V2.2
ERF V2.1
```

This appears both in files with the `.erf` extension and in `.rim` and
`.gpu.rim` files. Therefore the extension must not be used as the sole
discriminator for the parser.

In the first scan, 10.506 candidate containers were found. The observed
versions were:

| Signature | Count |
|---|---:|
| `ERF V2.0` UTF-16LE | 10.142 |
| `ERF V2.2` UTF-16LE | 346 |
| `ERF V2.1` ASCII | 18 |

All of them belong to the `ERF V2.x` family, but the version and the encoding
of the signature must be preserved because they may indicate different layouts.

The rest of the initial header contains little-endian words that appear to
describe count, offsets or container version, but their meanings have not yet
been confirmed. The project must not name them as definitive fields before
comparing several files and validating the internal indexes.

## Tool created

`src/dao_port/resource_inventory.py` was created. It:

- walks only `.erf`, `.rim` and `.gpu.rim` files;
- reads at most 32 bytes per file;
- records the signature and little-endian header words;
- does not extract payloads;
- does not interpret scripts or resources;
- generates JSON for future use by the Resource Manager.

Usage:

```bash
.venv/bin/dao-content-resource-inventory \
  "/path/to/Dragon Age Ultimate Edition" --pretty
```

The entry point can still be called directly while the console command is not
registered:

```bash
.venv/bin/python -m dao_port.resource_inventory \
  "/path/to/Dragon Age Ultimate Edition" --pretty
```

## Next target

The next step is to compare the headers and indexes of several containers to
determine:

1. entry count;
2. resource table;
3. internal names;
4. offsets and sizes;
5. compression;
6. differences between `.erf`, `.rim` and `.gpu.rim`;
7. override order among `packages`, `modules` and `Addins`.

The table parser has already been implemented for the confirmed V2.0 and V2.1
layouts and for the V2.2 structural table. It reads entry names, offsets and
sizes without reading the payloads. The V2.2 payload protection layer remains
uninterpreted.

There is also a validation mode that checks names, duplicates, table bounds and
whether `offset + stored_bytes` stays inside the file. It does not read the
payload contents.

```bash
.venv/bin/dao-content-resource-inventory \
  "/path/to/Dragon Age Ultimate Edition" \
  --validate --pretty
```

## V2.2 — observed structure

V2.2 samples have additional data after the common header:

- an additional counter/field at `0x20`;
- an additional value at `0x24`;
- a 16-byte block that appears to be a hash/identifier;
- UTF-16LE names in a later region;
- size fields and additional hashes next to the entries;
- payloads that do not show the same signature or plaintext as the V2.0/V2.1
  containers.

The Toolset Wiki describes these fields as flags, module ID and password digest.
The local samples are consistent with that structure: the table starts at
`0x38`, each entry occupies 76 bytes and the first payload starts at the end of
the table. The parser records this metadata, but does not interpret protection
flags and does not attempt to decrypt/decompress the content.

To inspect a specific table:

```bash
.venv/bin/dao-content-resource-inventory \
  "/path/to/container.erf" \
  --entries "/path/to/container.erf" --pretty
```

No payload will be extracted into the repository. The parser implementation
must remain original code that reads the installation supplied by the user.
