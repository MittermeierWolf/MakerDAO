# Phase 49 — Sanitizer and libFuzzer configurations

## CMake options

`native/CMakeLists.txt` now defines two opt-in configuration switches:

- `-DDAO_SANITIZERS=ON` — compiles and links every native target with
  `-fsanitize=address,undefined -fno-omit-frame-pointer` (GCC or Clang; rejected on
  MSVC). Jolt's CMake option `CPP_RTTI_ENABLED` is forced on for sanitizer builds:
  Jolt otherwise compiles with `-fno-rtti`, which leaves UBSan's `vptr` check with
  undefined `typeinfo` symbols for polymorphic `JPH::` classes at link time.
  The `vulkan_render` test runs with `ASAN_OPTIONS=detect_leaks=0` because the
  Vulkan loader/ICD and DBus libraries hold process-lifetime allocations; all
  other tests keep LeakSanitizer enabled.
- `-DDAO_FUZZERS=ON` — requires Clang (libFuzzer) and also enables ASan/UBSan.
  It builds `dao_fuzz_core`, a coverage-instrumented static library containing
  only the byte-reader sources and their direct dependencies (no Jolt, SDL,
  Vulkan or game install), and eight libFuzzer executables with
  `-fsanitize=fuzzer-no-link` at compile time and `-fsanitize=fuzzer` at link
  time. When `DAO_BUILD_TESTS=ON`, each fuzzer is also registered as a 100-run
  ctest smoke case (`fuzz_<name>`).

## Fuzz targets

| Target | Reader entry point(s) | Expected parse exception |
|---|---|---|
| `fuzz_container` | `dao::content::parse_container` | `ContainerError` |
| `fuzz_gff3` | `dao::gff3::parse_gff3` | `GFF3Error` |
| `fuzz_gff4` | `parse_gff4_structure` then full `parse_gff4` (includes the 64-level depth guard) | `GFF4Error` |
| `fuzz_mesh` | `dao::world::parse_msh` | `MeshError` |
| `fuzz_phy` | `dao::physics::parse_phy` and `parse_mesh_blob` (`NXS`/`MESH` chunk) | `PhySceneError` |
| `fuzz_opf` | `parse_opf_document`, `parse_physics_scene`, `parse_collision_scene` (`.opf` XML/geometry) | `OpfSceneError` |
| `fuzz_dds` | `dao::render::parse_dds` (header + top-mip decode/digest) | `DDSError` |
| `fuzz_ncs` | `dao::content::read_ncs_bytes` | `NcsError` |

Each entry catches only its parser's own exception class; unexpected exceptions,
ASan/UBSan reports and libFuzzer crashes fail the run. No game data or binary
assets are required to build or run the targets.

## Commands

```bash
# ASan + UBSan build (GCC or Clang)
cmake -S native -B native/build-san -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DDAO_SANITIZERS=ON
cmake --build native/build-san --parallel
ctest --test-dir native/build-san --output-on-failure

# Clang + libFuzzer build (also enables ASan/UBSan)
CC=clang CXX=clang++ cmake -S native -B native/build-fuzz -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DDAO_SANITIZERS=ON -DDAO_FUZZERS=ON
cmake --build native/build-fuzz --parallel
ctest --test-dir native/build-fuzz --output-on-failure

# Longer fuzz run with a user-supplied corpus directory
native/build-fuzz/fuzz_gff4 -max_total_time=60 native/build/scratch/corpus/gff4
```

CI runs both configurations in the `sanitizers` job on Ubuntu with Clang and
`libclang-rt-dev`.

## Validation (2026-12-25)

- `-DDAO_SANITIZERS=ON` with GCC 16 + Release: clean build, `ctest` **44/44**
  passed (1.37 s); only the known external Vulkan/DBus leak was excluded for
  `vulkan_render`.
- Clang 23 + `-DDAO_SANITIZERS=ON -DDAO_FUZZERS=ON` + Release: clean full build
  (all 8 fuzzers linked), `ctest` **52/52** passed (1.23 s), including all eight
  `fuzz_*` ctest smoke cases.
- Direct smoke: each fuzzer ran `-runs=1000` under ASan/UBSan without a crash or
  sanitizer report; `fuzz_opf` reached dictionary discovery and added seeds.
- Normal default build unchanged: `ctest` 44/44 (0.50 s).
