# Phase 54 — Shared native test support

Date: 2026-12-25. Scope: remove per-file `CHECK` macros, failure counters and
`main` wrappers from the native tests and standardize their failure output.

## `native/tests/test_support.hpp`

Header-only `dao::test` harness, included by all 45 `native/tests/*_tests.cpp`
files (the previous 35 files with private `CHECK`/`CHECK_NEAR` macros plus the
10 files with custom `check`/`expect` helpers and failure counters).

Assertions:

- `CHECK(condition)` — throws `dao::test::Failure` with
  `file:line: check failed: CHECK(condition)`.
- `CHECK_MSG(condition, message)` — same plus a descriptive message; useful for
  the table/text/key tests that used custom helpers.
- `CHECK_TEXT(actual, expected, message)` — string comparison that reports both
  the actual and expected values.
- `CHECK_NEAR(actual, expected, tolerance)` and
  `CHECK_NEAR_MSG(actual, expected, tolerance, message)` — numeric tolerance
  check reporting got/expected/tolerance. Arguments are evaluated once.
- `dao::test::fail_message(message, file, line)` for test-specific helpers;
  `dao::test::skip(reason)` throws `Skip` for a clean skip path (Vulkan with no
  device).

Runners / exit protocol:

- `run(suite, body)` for a suite body; catches `Skip` (prints
  `SKIP <suite>: reason`, returns 0), `Failure`, `std::exception` and unknown
  exceptions and prints `FAIL <suite>: <message>` to stderr, returning 1 on
  failure.
- `run(suite, {{"case name", test_fn}, ...})` for named case lists (container,
  dds, gff3, gff4, gff4_values, material, mesh, model); a failed case prints
  `FAIL <suite>/<case>: <message>` and the remaining cases still run.
- Success prints `<suite> tests passed` (or `<suite>: all N tests passed` for
  case lists) and returns 0.

All 45 tests now end in a single `return dao::test::run("<suite>", ...)` call;
no test defines its own `CHECK` macro, failure counter or try/catch `main`.
The only remaining per-test helper is `input_tests.cpp`'s `expect_key`, which
formats SDL keycodes and delegates the failure through `CHECK_MSG`.

## Cleanups surfaced while recompiling every test

- `skinning_tests.cpp`: the last two-argument `CHECK_NEAR` call got the file's
  `1e-4` tolerance explicitly.
- `mesh_tests.cpp`: `parse_msh` result is `[[nodiscard]]`; cast to `void` in the
  intentional rejection tests.
- `actor_binding_tests.cpp`: `Appearance` aggregate initializers now set the
  `head` field.

## Validation

- `cmake --build native/build -j 8`: clean, 0 warnings.
- `ctest --test-dir native/build`: 45/45 passed.
- `.venv/bin/pytest -q`: 485 passed, 17 skipped.
- A scratch probe confirmed the standardized failure lines:
  `FAIL probe: <file>:<line>: check failed: CHECK(1 == 2)`,
  `... CHECK(false): plain message`, and
  `... CHECK_NEAR(1.0, 1.5, 0.1) (got 1, expected 1.5, tolerance 0.1)`, all with
  exit status 1.
