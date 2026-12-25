# Phase 51 — platform layer (self path, paths, process)

Date: 2026-12-25. Scope: stop Linux-only path/process assumptions from spreading
before the Windows x86_64 (MSVC) target is worked on. The port keeps a small
OS boundary instead of scattering `_WIN32` branches through callers.

## Module

- `native/include/dao/platform/platform.hpp` — public API in
  `dao::platform`, no platform headers in callers.
- `native/src/platform/platform.cpp` — Linux uses `/proc/self/exe`, POSIX
  `getenv`/`setenv`/`unsetenv`, `localtime_r`, `fopen`, `getpid`; Windows uses
  `GetModuleFileNameW`, `GetEnvironmentVariableW`, `_putenv_s`, `localtime_s`,
  `_wfopen`, `GetCurrentProcessId`. `WIN32_LEAN_AND_MEAN`/`NOMINMAX` isolate
  `<windows.h>`.
- Added to `dao_core` in `native/CMakeLists.txt`.

API:

| Area | Functions |
|---|---|
| self path | `executable_path`, `executable_path_from(argv0)`, `executable_directory`, `sibling_executable(argv0, name)` (tries `.exe` on Windows) |
| paths | `home_directory` (`USERPROFILE`/`HOMEDRIVE`+`HOMEPATH`/`HOME`), `expand_user_path` (`~`, `~/`, `~\`), `open_file(path, mode)` using `_wfopen` on Windows |
| process | `process_id`, `environment_variable`, `set_environment_variable`, `unset_environment_variable`, `local_time` |

## Call sites migrated

- `native/tools/dao-game.cpp` — removed the unconditional `/proc/self/exe`
  `sibling_binary`; sibling viewer is resolved through
  `dao::platform::sibling_executable` (so `dao-area-view.exe` works on Windows).
- `native/tools/dao-area-view.cpp` — menu artwork directory resolves the
  executable through `dao::platform::executable_path()`.
- `native/src/content/savegame.cpp` — portable Documents root resolves the
  executable through `dao::platform::executable_path()`.
- `native/src/runtime/runtime.cpp`, `src/world/area_scene.cpp`,
  `src/content/resource_manager.cpp` — duplicate `HOME`-only `~` expansion
  replaced with `dao::platform::expand_user_path`.
- `native/src/ui/save_menu.cpp` — `localtime_r` replaced with
  `dao::platform::local_time` (`localtime_s` on MSVC).
- `native/src/viewer/hud.cpp`, `native/tools/dao-room-view.cpp` — path-based
  BMP writes go through `dao::platform::open_file` instead of `fopen(path.c_str())`
  (which would not compile with `std::filesystem::path` on Windows).
- `native/tests/save_menu_tests.cpp` — `getpid`/`unistd.h` replaced with
  `dao::platform::process_id`.
- `native/tests/vulkan_render_tests.cpp` — `setenv` replaced with
  `dao::platform::set_environment_variable`.

## Validation

- `cmake --build native/build -j 8` clean.
- `ctest --test-dir native/build`: **45/45** including the new `platform` test
  (`tests/platform_tests.cpp`: executable path/sibling resolution, home
  expansion, env set/read/unset, `open_file` round trip, process id, local
  `tm`).
- `.venv/bin/pytest -q`: 485 passed, 17 skipped.
- `dao-saves --print-root` still resolves `<repo>/saves`.

## Remaining Windows follow-ups

- Windows branches in `platform.cpp` are source-reviewed but not compiled in
  this Linux-only session (no MSVC/MinGW toolchain here); an MSVC CI job is
  the next check when the Windows target starts.
- Some CMake optional dependencies still rely on `pkg_check_modules` for
  FFmpeg (POSIX pkg-config); Windows packaging will need its own dependency
  discovery.
- Command-line arguments are still narrow `char**`; non-ASCII Windows install
  paths will need UTF-8 argv/path conversion (`wmain`/wide argv or `MultiByteToWideChar`).
- Debug-trace environment flags still call `std::getenv` directly (the C
  runtime supports narrow variables on both targets); use
  `dao::platform::environment_variable`/`set_environment_variable` for new code
  that changes process state or needs a portable guarantee.
