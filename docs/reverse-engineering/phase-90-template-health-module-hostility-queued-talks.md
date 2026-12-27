# Reverse-engineering — template health, module hostility and script talks (phase 90)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- **Creature property defaults** (`src/Game/CreatureProperties.cpp`,
  `src/Game/CreaturePropertyAttribute.cpp`): `CreatureProperties::LoadDefinitions`
  loads `properties.gda` (table 0x62). Row 7 is `Health` (`DEPLETABLE`,
  minimum 1, maximum 9999, engineLink 6); row 6 is `Constitution` (attribute,
  default minimum 0). `ResetToDefaults` sets each property's base/current to
  its minimum (or maximum when minimum exceeds maximum). `DerivedFunctionality`
  engineLink 6 calls `Formula_Health`: `bonus = max(Constitution - 10, 0) * 5`.
  UTC templates store `PropertyList` rows with `Index` and optional `Base`,
  `Modifier`, `Current`; scanning 3,456 shipped `.utc` entries found 3,104 rows
  with only `Index` for health index 7 and one explicit row
  (`aluviandarkstar.utc`: Base 20, Current 20).
- **Module hostility load order** (`src/World/CCModule.cpp` ~1455-1483):
  `CCModule::Load` calls `LoadCampaignCif` or `LoadModuleIFO`, then
  `GroupHostility::LoadMasterlist(this)`, then `ReadFromSave()`.
  `GroupHostility::GroupHostility` initialises one row for group 0 with no
  hostile groups; `LoadMasterlist` reads GFF3 root list `GroupMasterlist`,
  rows with `GroupID` and inner list `GroupList` entries with `GroupHostile`
  dwords (`src/AI/GroupHostility.cpp` 527-570). `ReadFromSave` later replaces
  the rows with the save's `SavegameGroupList` (16450).
- **Module resources in retail**:  the installation's resource index exposes no
  `.ifo` resource; `modules/single player/singleplayer.cif` (sha256
  `aa28edd7c369c95d36cf786d52908045d4cb7346ddf1e7f9617fe65c0d5cd2f6`) contains
  the campaign tree (192 area rows) and script-variable table (field 17000), no
  `GroupMasterlist` field. Therefore the
  no-save module source is absent in this retail tree; the loader remains a
  generic IFO GFF3 path for installs/resources that provide one.
- **Script conversation command dispatch** (`script_vm.cpp`): `BeginConversation`
  records `ConversationRequest`; `CommandStartConversation` records a
  `DispatchedEvent` with `event_type = "command_start_conversation"`,
  `target_tag` and `string1` (dialog resref). Converting that dispatch to a
  host request after the script run matches the host command behavior; dialogue
  line/end actions execute after the active session closes and can therefore be
  queued with a dialog override.

## Modelling choices (not engine facts)

- Template health derivation uses the `properties.gda` minimum-1 default and the
  Constitution formula when a UTC `PropertyList` provides overrides; ranking and
  class level scaling are not modelled.
- The viewer tries `<module>.ifo`, `campaign.ifo`, `module.ifo` in that order;
  absence is silent and leaves the empty hostility table.
- Pending talks are `(target tag, optional dialog override)` pairs; dialogue
  action requests are appended when the session closes, and area/module/cut
  end script requests are appended immediately in report order with target
  de-duplication.

## Verifiable checks

- `tests/test_area_templates.py::test_creature_template_health_from_property_list`
  (default 1/1, explicit Base/Current 20/20) and
  `native/tests/area_templates_tests.cpp` default UTC health checks.
- `ctest` 50/50 and `pytest` 513 passed / 17 skipped after the changes.
- `DAO_TRACE_VIEWER=1 dao-area-view --area bhn100ar_castle_cousland` shows
  template metadata applied to 135 objects and the area-load conversation
  request for `bhn100cr_father`; loaded `QuickSave_1` smoke matches the prior
  phase counts.
