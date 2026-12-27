# Phase 90 — Template health, module hostility source and queued script talks

## What changed

- Creature templates now expose template-derived health:
  - `AreaTemplate.health` / `AreaTemplate.max_health` are derived for UTC
    templates from `PropertyList` index 7 using the shipped `properties.gda`
    defaults (Health base 1) and `Formula_Health` (Constitution above 10 * 5).
    Explicit template `Base` / `Modifier` / `Current` rows override the defaults.
  - `apply_area_template_script_metadata` copies template health onto placed
    creatures; loaded saves still overlay saved CRS1 health when the saved row
    carries non-zero health/max health (zero rows leave the template default).
- New-game group hostility source:
  - `apply_module_group_hostility` reads a module IFO's GFF3 root
    `GroupMasterlist` (`GroupID` + `GroupList` entries with `GroupHostile`),
    trying `<module>.ifo`, `campaign.ifo` and `module.ifo`, matching
    `GroupHostility::LoadMasterlist`.
  - The viewer applies it before a save's `GroupMasterlist` (save wins, matching
    `LoadMasterlist` then `ReadFromSave`). Retail installs do not expose a
    module IFO resource through the resource manager, so the call is a no-op
    there; synthetic/retail IFOs with the field are supported.
- Script conversation requests are centralized and queued:
  - `run_named_script` converts VM `command_start_conversation` dispatches into
    `ConversationRequest`s alongside `BeginConversation` requests, so area,
    module-start, cut-end, plot-flag and dialogue-action scripts all expose
    them.
  - Dialogue line/end action requests are stored on the dialogue and appended
    to the viewer's pending-talk queue when the conversation closes; the queue
    now carries the optional dialog override (pair of tag + dialog) and
    `session_start_next_opening_talk` uses it.
  - Area-load, module-start and cut-end scripts also queue their requested
    target talks; trigger and placeable execution keep their direct path.

## Verification

- Build clean; `ctest --test-dir native/build --output-on-failure`: 50/50.
- `.venv/bin/pytest -q`: 513 passed, 17 skipped (~6.3 s); ruff clean.
- `tests/test_area_templates.py` now checks default template health (1/1),
  explicit `Base`/`Current` health (20/20), and template group/team ids;
  `native/tests/area_templates_tests.cpp` checks the default UTC health pair.
- Real-install viewer smoke on `bhn100ar_castle_cousland` (no save): template
  metadata applied to 135 objects, area event 38's BeginConversation still
  opens `bhn100cr_father`; loaded `QuickSave_1` smoke still applies 56/56
  creatures and 43/43 triggers and 135 metadata objects with no errors.
- Saved group hostility parsing/writing/patch parity and the phase-89
  `compare_savegame.py` result remain unchanged.

## Limits

- Shipped UTC templates almost all list only `PropertyList` index rows; only
  `aluviandarkstar.utc` carries an explicit health Base/Current (20/20), so the
  derived default is 1 for ordinary templates. Rank/level-based stat scaling
  for fresh creatures is not modelled; saved creature health still wins when
  present.
- Retail installs have no module IFO resource in the scanned resource index
  (`singleplayer.cif` contains the campaign tree/script variables, not
  `GroupMasterlist`), so the new-game module hostility table remains empty on
  the real install unless a save or an IFO resource supplies it.
- The pending-talk queue executes one conversation request at a time after the
  current dialogue/cut closes; plot-flag script requests are exposed in the VM
  result but not yet queued by the plot hook in `startup.cpp`.
