# Native core — Phase 11: area objects (`ARE`)

## Scope

This phase ports `area_objects.py`: it reads the `ARE V3.2` of an area and extracts the
lists of placed objects (creatures, placeables, triggers, waypoints, sounds and
stages), the `VarTable` and the area metadata. The templates (`.utc`/`.utp`/...)
are not resolved yet; the object only stores `TemplateResRef`.

Everything is read into memory. The installation is never written.

## Extraction

- `native/include/dao/world/area_objects.hpp` +
  `native/src/world/area_objects.cpp`.
- The order of the lists is fixed and equal to the oracle: `CreatureList`,
  `PlaceableList`, `TriggerList`, `WaypointList`, `SoundList`, `StageList`.
  An absent list counts as zero; a present list that is not `LIST` is an error.
- Fields per object:
  - `kind` derived from the list;
  - `TemplateResRef`, `Tag`, `Sound` (only when the value is `CEXOSTRING`);
  - `XPosition`/`YPosition`/`ZPosition` and the four orientation components,
    with an absent field counting as `0.0`;
  - `Active` converted to boolean;
  - `RoomID1` and `Group` truncated to integer like `int(...)` in Python.
- The oracle writes `_number(...) or 0.0`; therefore every zero, including
  `-0.0`, becomes `+0.0` before the digest. The native reader normalizes the same way,
  which was confirmed in two areas of `designerareas.erf` that contain `-0.0`.
- `VarTable`: entries without `Name` are ignored; `Type` is truncated to integer;
  `Value` stores the raw GFF3 value (integer, real, string, locstring, struct,
  list or absent).
- `NoTeleport` becomes boolean and `North` integer; `Tag`, `Layout`,
  `MusicPreset` and `ReverbPreset` are optional strings.
- A payload whose `file_type` is not `ARE` is rejected with `AreaObjectsError`.

## Container reads

`read_area_objects_from_rim` uses `read_entry_payload`, that is, it inflates zlib entries
marked by the table before interpreting the GFF3. This is necessary for
18 compressed `.are` files in the installation. The Python layer now offers the same
reusable `read_entry_payload` and `area_objects.py` also uses it; the comparator
continues to verify the runtime read against the independent GFF3 tree.
The 52 encrypted V2.2 DLC entries remain unreadable and are
counted as errors on both sides.

## Tool and comparator

```bash
native/build/dao-area-objects "<root>" > /tmp/objects_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_objects.py \
    "<root>" > /tmp/objects_python.tsv
diff /tmp/objects_native.tsv /tmp/objects_python.tsv
```

Each line carries container and entry, area metadata, the six counts,
total objects, total variables and an FNV-1a digest. The digest covers:

- optional metadata (with a presence marker);
- each object in the oracle order: kind, template, tag, `f64` position,
  `f64` orientation, `Active`, `RoomID1`, `Sound` and `Group`;
- each variable: name, type and GFF3 value through the same canonical encoding used
  in `compare_gff3_hash.py` (integer, real, Latin string, locstring, void,
  struct and list, with recursion detection).

## Validation

```text
containers   10,506
files           680
objects      81,220
variables    31,280
errors           52   (encrypted DLC V2.2)
time          0.39 s
```

The 680 lines, including all digests, are **identical** to the Python comparator.
Of the 680, 662 are uncompressed entries and 18 are zlib-inflated by the
reader. The 52 encrypted entries fail on both sides with the same kind of
error and do not enter the comparison.

## Native tests

`native/tests/area_objects_tests.cpp` covers:

- metadata (`Tag`, `Layout`, music, reverb, `NoTeleport`, `North`);
- counts and order of the six lists;
- position, orientation, `Active`, `RoomID1`, `Group` and `Sound`;
- `TemplateResRef` absent in a waypoint;
- `VarTable` with an integer value;
- absent lists and nonexistent file;
- normalization of `-0.0`;
- payload that is not `ARE` and a list with the wrong type.

Native suite: 11 executables (container, GFF3, GFF4, GFF4 values, physics, room
layout, content/index, area layout/navigation, collision, area
scene/resource manager and area objects), plus the 160 Python tests.

## Next

1. Port `module_config.py` (`CIF` campaign, RIM tree and case-insensitive area
   path resolution) and the native runtime shell.
2. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the talk
   table of the locstrings.
3. Confirm in the PC files the mesh/model labels and the `CURV` curves of the
   Xbox 360 recompile before porting those readers.
