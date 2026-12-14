# Native core — Phase 9: model and area collision

## Scope

This phase connects the readers already ported — `ARL`, `RML`, `.phy`, `.opf`,
pose and resource index — to reconstruct the world collision of an environment:

- `model_collision.py`: places each `PhyScene` in the world through the `RML`.
- `area_collision.py`: joins the static `.opf` with the models' `.phy` meshes and
  resolves the shared `.phy` files through the resource index.

Everything is done in memory; nothing is extracted or written to the installation.

## Model collision

- `native/include/dao/world/model_collision.hpp` +
  `native/src/world/model_collision.cpp`.
- `WorldMesh` stores already transformed `float` xyz vertices and `u32` indices.
- `WorldPrimitive` stores the type, pose, radius, height and dimensions of a
  primitive; the per-shape scalar (field 6240) is not a geometric scale and is
  ignored, as in the oracle.
- `room_model_pose` composes
  `T(room) · R(room) · T(model) · R(model) · S(model)`. The model scale
  multiplies the rotation block and not the translation.
- `place_scene` composes the model pose with the local pose of each shape
  (`T(shape) · R(shape)`), transforms the vertices with `transform_points`
  (rounding to `float`) and computes the bounds from the meshes.
- `find_phy_container` looks for `<model>.phy` first in the `RML` container and
  then in the sibling `.rim` files, excluding `.gpu.rim`, in path order; name
  comparison ignores case.
- `read_model_collision` locates the model in the layout (case-insensitive
  comparison), reads the `.phy` and returns the collision already in the world.

## Area collision

- `native/include/dao/world/area_collision.hpp` +
  `native/src/world/area_collision.cpp`.
- `kModelGroup = -2`: static triangles keep the `.opf` group; model
  triangles receive `-2`, which does not collide with the small, non-negative
  groups of the `.opf`.
- `build_phy_index` indexes all `.phy` files in the environment's containers
  (`<env>.rim` first, then the sorted sibling `.rim` files, excluding `.gpu.rim`);
  the first name wins.
- `read_area_collision` accepts an environment directory, `.arl` or `.opf`:
  - resolves the main `.rim`, the `.opf` and the `.arl`;
  - reads the static `.opf` and builds the `TriangleSoup`;
  - reads all `RML` files of the main `.rim`, resolving each model first in the
    local index and then in the global index (when `root` is provided);
  - models without a usable `.phy` go into `missing`, sorted and without
    duplicates;
  - the `.phy` is read once per `(container, entry)` and reused within the environment;
  - `merge_collision` reindexes the triangles of each mesh by the base vertex and
    recalculates the bounds.
- `AreaCollisionOptions` allows disabling static/models, limiting triangles,
  providing the root and reusing an index already built.

## Scan tool

```bash
native/build/dao-area-collision-scan "<root>" > /tmp/coll_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_collision_scan.py \
    "<root>" > /tmp/coll_python.tsv
diff /tmp/coll_native.tsv /tmp/coll_python.tsv
```

Each line carries the relative path of the `.arl`, environment, area name,
relative path of the `.opf`, static triangle count, instances, distinct
models, model triangles, vertices, triangles and primitives of the soup,
empty instances, bounds, number and list of missing models, and an FNV-1a 64 digest
of the soup and the instances.

Beyond the summary, the digest covers:

- the static soup and the final soup (`f32` vertices by bit pattern,
  `i32` triangles and groups, bounds);
- each instance in the oracle's order: room, model, entry, relative container,
  12-double pose, meshes (vertices, indices, flags), primitives (type, pose,
  radius, height, dimensions) and bounds.

The Python comparator uses `read_area_collision` with the global index built
once and reused by all areas.

## Validation

Full native scan:

```text
files             216
read              216
instances     176,574
triangles  12,469,031
errors              0
time             94.4 s
```

The sample `brc000d`, `lak100d` and `kcc000d` (an Addin environment without `.opf`) is
identical to the oracle, including all digests. `brc000d` also covers 448
instances, 248 distinct models and 38,970 static triangles; `lak100d`
covers 1,301 instances and 67,333 static triangles; `kcc000d` covers 2,898
instances and 5,513 primitives without `.opf`.

The full comparison of the 216 lines with the Python oracle was made with
`LC_ALL=C sort` on both sides and is **identical**, including all soup,
instance and container digests.

## Native tests

`native/tests/collision_tests.cpp` covers:

- room + model pose composition (translation and rotation with scale);
- `place_scene` with mesh and primitive, bounds, counts and propagation of
  name/entry;
- scene without meshes (absent bounds, primitives present);
- `merge_collision` with static and model, index displacement, `-2` group,
  bounds and triangle limit;
- merge without static and empty merge;
- nonexistent environment, absent `.phy` and absent layout.

Native suite: 9 executables (container, GFF3, GFF4, GFF4 values, physics, room
layout, content/index, area layout/navigation and collision).

## Next

1. Port `area_scene.py` and `resource_manager.py` on top of the native index and
   compare `arena`, `lak100d` and `brc000d`.
2. Reuse the lowercase index across areas in the future runtime loader,
   instead of rebuilding it per area.
3. Resolve area object templates (`.utc`/`.utp`/`.utt`/`.utm`) and the talk
   table of the locstrings.
