# Native core — Phase 6: room layout (`RML`)

## Scope

Each environment stores one `.rml` per room inside the main RIM. An `RML` is
GFF V4.0 type `RML V4.0` and describes the room's position/orientation, the
instanced models, the fog and the scatter prototypes. This phase ports
`room_layout.py` to the native core, without decoding scatter instances or
tree placements.

The reader reads the payload into memory and never writes to the installation.

## Format

### Room (`ROOM`)

- `4` position (`vector3f`), `5` orientation (`quaternionf`).
- `3050` list of `MDL` structs with the models.
- `3165` fog color (`vector3f`), `3166` maximum distance, `3167` maximum
  intensity, `3168` enabled (`sint8`), `3169` minimum distance.
- `3373` `scatter_prototype` and `3374` `scatter_msi_data` (strings).

### Model (`MDL`)

- `4` position, `5` orientation, `3059` scale.
- `3061` id, `3062` name, `3063` file.
- `3320` `instance_id`, `3321` bounds center, `3322` bounds radius.
- `3504` default animation, `3505` blend tree.

Strings are always indirect (the field stores a `u32` relative to a UTF-16
string with a length prefix) and the reader strips trailing `\0`, like the
oracle. `include` limits only the top-level fields, so the models keep
all their fields.

## API

```cpp
namespace dao::world {

struct RoomModel {
  std::optional<std::int64_t> model_id;
  std::string name;
  std::string file;
  std::optional<double> scale;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  std::optional<std::array<double, 3>> bounds_center;
  std::optional<double> bounds_radius;
  std::string instance_id;
  std::string default_animation;
  std::string blend_tree;
};

struct FogInfo {
  std::optional<bool> enabled;
  std::optional<std::array<double, 3>> color;
  std::optional<double> min_distance;
  std::optional<double> max_distance;
  std::optional<double> max_intensity;
};

struct RoomLayout {
  std::string container;
  std::string entry;
  std::optional<std::array<double, 3>> position;
  std::optional<std::array<double, 4>> orientation;
  std::vector<RoomModel> models;
  FogInfo fog;
  std::string scatter_prototype;
  std::string scatter_msi_data;
};

std::vector<std::string> list_room_layouts(const std::filesystem::path& container);
RoomLayout parse_room_layout(std::span<const std::byte> data, std::string entry = {});
RoomLayout read_room_layout(const std::filesystem::path& container,
                            std::string_view entry);

}
```

## Tools

```bash
native/build/dao-rml-scan "<root>" > rml_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_rml_scan.py "<root>" > rml_python.tsv
diff rml_native.tsv rml_python.tsv
```

Each line carries container path + entry, number of models, fog state,
room position/orientation and an FNV-1a 64 digest of the entire layout,
including fog, scatter and every field of every model.

## Validation against the installation

```text
containers                  216
.rml files                9,870
models                  226,710
errors                        0
time                      1.4 s
```

All `.rml` files come from V2.0 containers; there is no loose `.rml` in the
installation. The C++ and Python oracle output was compared line by line on the
9,870 layouts and is **identical**.

## Native tests

`native/tests/room_layout_tests.cpp` assembles a synthetic `RML V4.0` and covers:

- room position/orientation, fog and scatter strings;
- a model in an inline list of structs with id, name, file, scale, position,
  orientation, bounds, instance, animation and blend tree;
- empty model list;
- rejection of a payload that is not `RML `.

Full suite: **160 Python tests + native suite** (6 executables: container,
GFF3, GFF4, GFF4 values, physics and room layout).

## Next

1. Port the area loader, wiring `ARL`/`RML` to `.phy`/`.opf`.
2. Implement the resource index and resolution in C++.
3. Assemble the native area loader on top of containers, GFF3, GFF4, physics and
   room layout.
