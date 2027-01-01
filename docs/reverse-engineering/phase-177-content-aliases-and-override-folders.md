# Phase 177 — Content aliases and override folders (facts for the mod stack)

## Sources

Read-only inspection of DAODecomp (GOG 1.05.13263.0, VC8):

- Repository commit: `125c6ec0973a1116e72145748bb5d4660ace4280`
- `src/App/EclipseGame_Main.cpp` sha256
  `1cceb3f94229b4e88592f43cf54751e2e4073dd5fb34cb9fb2831f44032886dd`
- `src/Resources/AddInsManager.cpp` sha256
  `9638dace37086ab2b1ba400a67b9e187379186231eb5b6b1797dd1cc038edf0c`

Reproduction commands:

```bash
cd /home/mittermeier/development/dragonagedecomp/DAODecomp
git rev-parse HEAD
sha256sum src/App/EclipseGame_Main.cpp src/Resources/AddInsManager.cpp
sed -n '1930,1970p' src/App/EclipseGame_Main.cpp
sed -n '1556,1582p' src/App/EclipseGame_Main.cpp
```

## Observed facts

- `EclipseGame::SetUpFileAliases` (`0x0040F000`, EclipseGame_Main.cpp
  lines 1802, 1934–1967) creates the user content folders
  `packages\core\override`, `packages\core\data`, `AddIns` and `Offers` under
  the user Documents directory.
- Aliases registered there (lines 1939–1967):
  - `OPTIONS` = `<userDir>Settings\` (the `AddIns.xml` state file lives at
    `OPTIONS + "AddIns.xml"`, lines 395, 726, 1658, and
    `AddInsManager::LoadAddIns` `0x005FA760`, AddInsManager.cpp line 1791).
  - `WRITE_OVERRIDE` = `<userDir>packages\core\override\` (line 1950)
  - `OVERRIDE` = `<installDirectory>packages\core\override\` (line 1956)
  - `ADDINS` = `<userDir>AddIns\` (line 1947)
  - `BUILD_ADDINS` = `<installDirectory>AddIns\` (line 1946)
  - `OFFERS` = `<userDir>Offers\` and `BUILD_OFFERS` =
    `<installDirectory>Offers\` (lines 1948–1949)
  - `CAMP_OVERRIDE` = `\override\` relative to a module folder (line 1967).
- `ECResMan::SetUpSources` (`0x0040DFF0`, lines 1556, 1566–1581) registers
  folder-tree sources through `AddNamedSource(name, key, priority, skip,
  flags)`. Observed calls include `OVERRIDE` at priority `1`,
  `WRITE_OVERRIDE` at `0`, `PATCH` at `100000`, `WRITE_PATCH` at `0x4e25`,
  `DATA` at `0x186a5`, `WRITE_DATA` at `0x4e27`.

## Inferences

- The port's existing precedence rule (`override` 400 > `Addins` 300 >
  module patch > module > package patch > package) is consistent with the two
  override aliases existing as separate user and install folder-tree sources.
- Loosely packed override mods are files under an `override` directory path
  (install, user or module `CAMP_OVERRIDE`), which is why the overlay treats
  any non-container file with an `override` directory segment as a loose
  override resource.

## Unknowns

- The numeric `priority` comparison direction in `ECResMan` was not
  confirmed from the registration numbers alone, so the port keeps its own
  explicit layer precedence as a heuristic.
- The exact case-folding and search order between `WRITE_OVERRIDE` and
  `OVERRIDE` for bare resource names is not confirmed; the overlay folds path
  components ASCII-insensitively and resolves by priority.
- How `AddIns.xml` user state interacts with each addin's manifest `Enabled`
  attribute beyond the observed save/load paths is not established yet.

## External reference (MO2 behavior, not game RE)

Mod Organizer 2 v2.5.2 `src/profile.cpp` was consulted as public
documentation for the profile format (`Profile::doWriteModlist`,
`Profile::refreshModStatus`): the first regular `modlist.txt` row has the
highest priority, priorities are inverted on load, `overwrite` always has the
highest priority, `+`/`-`/`*` are enabled/disabled/foreign, and automatic
separator rows are not written. No MO2 code was copied.
