# Phase 52 — CMake tool/test helpers

Date: 2026-12-25. Scope: code health for `native/CMakeLists.txt`. The build file
was 729 lines, mostly repeated four-line `add_executable` /
`target_link_libraries` / `dao_enable_warnings` blocks for ~50 tools and 45
tests; several targets (notably `dao-placement-tests`, `dao-area-view`,
`dao-room-view`, `dao-nav-dump`, `dao-walk`, and `dao-area-view-lib`) had no
warning flags.

## Helpers

- `dao_add_tool(target [SOURCE ...] [LIBS ...] [DEFINITIONS ...])` — defaults the
  source to `tools/${target}.cpp`, adds the public include directory, links
  `dao_core` plus optional libraries, and always calls `dao_enable_warnings`.
- `dao_add_test(name [SOURCE ...] [TEST_NAME ...] [NO_CORE] [NO_TEST]
  [LIBS ...] [DEFINITIONS ...])` — creates `dao-${name}-tests`, derives the
  source as `tests/${name-with-underscores}_tests.cpp` unless overridden, links
  `dao_core` unless `NO_CORE`, registers ctest unless `NO_TEST`, and always
  applies warnings. Overrides preserve existing target/test names such as
  `dao-actor-tests` / `actor_binding`, `dao-anim-tests` / `animation`,
  `dao-vulkan-tests` / `vulkan_render`, `dao-body-tests` / `body_parts`, and
  `dao-runtime-tests` / `runtime-shell`.
- `dao_enable_warnings(dao-area-view-lib)` was added so the optional viewer
  library is covered too; the surfaced warnings were fixed (parenthesised
  `&&` in `look_at.cpp`, shadowed locals/parameters in the viewer code, unused
  loop/aliases/lambdas, and an unused `dao-walk` counter). The build is now
  warning-free with `-Wall -Wextra -Wpedantic -Wshadow` (MSVC `/W4 /permissive-`).
- The SDL2-only section now contains only the targets that link SDL2; the
  misplaced `dao-room-view`, `dao-nav-dump` and `dao-walk` entries were moved
  back out of `if(SDL2_FOUND)` as the section comment promised.

## Result

- `native/CMakeLists.txt`: 729 → 436 lines, same 45 ctest cases and same target
  names.
- `cmake --build native/build -j 8`: clean, 0 warnings.
- Fresh configure (`cmake -S native -B ... -G Ninja -DCMAKE_BUILD_TYPE=Release`):
  succeeds.
- `ctest --test-dir native/build`: 45/45; `.venv/bin/pytest -q`: 485 passed,
  17 skipped.
