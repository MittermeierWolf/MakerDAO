# Native core — Phase 5: physics (`.phy` and `.opf`)

## Scope

This phase brings the game's collision geometry into the native core: the `.phy`
files (GFF4 `PHY V0.1`) stored in model containers and the `.opf` files
(`NxuStream2`) that describe the static physics of environments. The result is
geometry in model/world space ready for the area loader, not a
renderer.

The installation remains read-only: payloads are read into memory, never
extracted, and no proprietary data is distributed.

## Components

- `native/include/dao/xml/xml.hpp` + `native/src/xml/xml.cpp`: minimal XML
  parser (elements, attributes, direct text, entities, comments, CDATA and
  declarations). Avoids an external dependency in the runtime.
- `native/include/dao/physics/pose.hpp` + `pose.cpp`: 3x4 row-major pose,
  `outer * inner` composition, point transformation (rounded through
  `float`), rotation matrix from a normalized quaternion `(x,y,z,w)` and
  `pose_from`.
- `native/include/dao/physics/phy_scene.hpp` + `phy_scene.cpp`: GFF4 traversal,
  `shap` shapes (`sphs`/`boxs`/`caps`/`mshs`), decoding of the PhysX
  `NXS`/`MESH` blob and list location via `gff4::locate_list`.
- `native/include/dao/physics/opf_scene.hpp` + `opf_scene.cpp`: reading of the
  two-`uint32` header, of the `<NXUSTREAM2>` document and of the following
  binary block; descriptive scene, collision per actor and world `TriangleSoup`.

## Format

### `.phy`

- It is GFF V4.0 type `PHY V0.1`; the model name comes from field `6000`.
- Shapes are structs with `label_tag == "shap"`:
  `6058` kind (1 sphere, 2 box, 3 capsule, 5 mesh), `6059` name,
  `6060` quaternion, `6061` position, `6240` parameter.
- `mshs` embeds an `NXS\x01` + `MESH` blob: flags at `+12`, scale at `+16`,
  counts at `+28`/`+32`, vertices at `+36` (12 bytes each) and indices right
  after. The index width is `u8` if `vertex_count <= 0x100`, `u16` if
  `<= 0x10000`, otherwise `u32`.
- `6076` is the PhysX build scale and `6240` is not a geometric scale; neither
  is applied to the vertices.
- Not every `.phy` has geometry: 4,532 of 10,838 have shapes; absence of
  shapes is a valid case.

### `.opf`

- Two LE `uint32` at the start: declared total size (must equal the file
  size) and XML size. The XML starts at `<NXUSTREAM2>` and ends at
  `</NXUSTREAM2>`; the following "cooked" binary block is not XML.
- `NxuPhysicsCollection` carries `id`, `sdkVersion` and `nxuVersion`.
- `NxTriangleMeshDesc` contains `NxSimpleTriangleMesh` with `points` and
  `triangles`; `NxActorDesc` carries `globalPose` and shapes
  (`NxBoxShapeDesc`, `NxCapsuleShapeDesc`, `NxSphereShapeDesc`,
  `NxTriangleMeshShapeDesc`, ...). `group` is a child element of
  `NxShapeDesc`, not an attribute.
- The world pose of each shape is `globalPose ∘ localPose`.
- Primitive dimensions go through `float` (the Python oracle uses
  `array('f')`), which is necessary to match the collision digest.

## API

```cpp
namespace dao::physics {

using Pose = std::array<double, 12>;
Pose compose(const Pose& outer, const Pose& inner);
std::vector<float> transform_points(std::span<const float> points, const Pose& pose);
std::array<double, 9> quaternion_matrix(const std::array<double, 4>* orientation);
Pose pose_from(const std::array<double, 3>* position,
               const std::array<double, 4>* orientation, double scale = 1.0);

struct PhyScene { std::string name; std::string entry; std::vector<PhyShape> shapes; };
PhyMesh parse_mesh_blob(std::span<const std::byte> blob);
PhyScene parse_phy(std::span<const std::byte> data, std::string entry = {});
PhyScene read_phy(const std::filesystem::path& path);
PhyScene read_phy_entry(const std::filesystem::path& container, std::string_view entry);

struct PhysicsScene { /* descriptive meshes and actors */ };
struct CollisionScene { /* meshes, actors, instances and primitives */ };
struct TriangleSoup { /* vertices, indices, groups and bounds */ };
xml::Node parse_opf_document(std::span<const std::byte> data);
PhysicsScene parse_physics_scene(std::span<const std::byte> data, std::string source = {});
CollisionScene parse_collision_scene(std::span<const std::byte> data, std::string source = {},
                                     std::size_t max_triangles = kDefaultMaxTriangles);
TriangleSoup build_triangle_soup(const CollisionScene& scene,
                                 std::size_t max_triangles = kDefaultMaxTriangles);

}
```

## Tools

```bash
native/build/dao-phy-scan "<root>" > phy_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_phy_scan.py "<root>" > phy_python.tsv
diff phy_native.tsv phy_python.tsv

native/build/dao-opf-scan "<root>" > opf_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_opf_scan.py "<root>" > opf_python.tsv
diff opf_native.tsv opf_python.tsv
```

Each `.phy` line carries path, name, shape count, meshes, vertices,
triangles, count per type and an FNV-1a 64 digest that includes vertices and
indices. Each `.opf` line carries collection, versions, meshes, actors, counts
per shape type, instanced triangles, soup bounds and digest.

## Validation against the installation

```text
readable .phy            19,451
ignored .phy (V2.2)       2,359
errors                        0
shapes                   34,838
meshes                    7,398
vertices              4,972,258
triangles             8,555,202
time                     20.8 s
```

```text
.opf                       132
errors                       0
meshes                   9,176
vertices             1,464,248
triangles            2,506,410
actors                  65,896
instanced triangles  2,506,410
time                     4.0 s
```

The C++ and Python oracle outputs were compared line by line and are
**identical** in both cases.

## Native tests

`native/tests/physics_tests.cpp` assembles synthetic data and covers:

- pose composition, 90° quaternion, point transformation and scale;
- `NXS`/`MESH` blobs with `u8`, `u16` and `u32` indices, index out of range and
  truncated blob;
- XML with attributes, entities, CDATA, empty elements and unbalanced tag;
- a synthetic `.phy` with struct, list of structs, UTF-16 string and mesh;
- a synthetic `.opf` with mesh, actor, box, `localPose`, `group` and world
  soup.

Full suite: **160 Python tests + native suite** (5 executables: container,
GFF3, GFF4, GFF4 values and physics).

## Next

1. Port `room_layout.py` (`RML`) and the area loader.
2. Implement the resource index and resolution in C++.
3. Assemble the native area loader on top of containers, GFF3, GFF4 and physics.
