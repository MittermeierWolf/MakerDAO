# Reverse-engineering — active party character switching (phase 92)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp` commit
`594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `keymap.gda` binds `SelectPartyMember1..4` (rows 0..3) to keys 0..3; the
  `inputmap.gda`/`keymap.gda` dump showed `SelectPartyMember1..4` and
  `HighlightObjects` (key 188 = Tab), not a default next-character key.
- `CCParty::HandleMessage(const SelectPartyMemberIndexMessage&)` (src/Game/CCParty.cpp
  0x00639FB0) takes `partyMemberIndex` (uint16) and `toggleSelection` (bool),
  indexes `members`, then calls `Select((*array)[index], toggleSelection)`.
- `CCParty::SetSelection` (0x006368F0) clears the previous selection, resets
  the previous creature's `playerSteering` and look-at offset, selects the new
  creature, fires trigger enter/exit events, calls
  `partyFollow->ResetCatchUp(this)`, and refreshes selected creatures.
- `CCParty::OnSelectionChanged` (0x00637220) sets the controlled creature to
  the **first selected creature** via `SetControlled(controlledId)`; that calls
  `CCPlayer::SetControlled` and sends `FocusCameraOnObject` to the game-mode
  controller. The hero (`leader`) is distinct from the controlled creature:
  `GetFollowerSlot` maps active-party follower index 0 to `leaderIndex - 1` and
  other indices to `index - 1` (recorded phase 88).
- `CCParty` saves the selected/controlled character id as
  `SavegameSelectedCharacter` (field lookup around src/Game/CCParty.cpp:1915-1920)
  and restores it through `controlledIdAcrossLoad`/`SetSelection` at load
  (around 3083-3085). Default selection falls back to the first controllable
  active-party member (`SelectFirstControllable`).
- Viewer implementation choices (not engine facts): index 0 is treated as
  the hero; F1..F4 map to selection indices 0..3; releasing a controlled
  companion writes its current player position back to the placed creature and
  resyncs its follower capsule before resuming follow.

## Modelling choices

- Selection is runtime-only; `SavegameSelectedCharacter` persistence is not
  wired yet.
- Hero-follow movement is a direct nav-grid step, not a second Jolt capsule,
  so it avoids props only through nav walkability.
- `player_template` remains the hero identity for scripts/dialogue while a
  companion is controlled.

## Verifiable checks

- `DAO_SIM_INPUT=2:f2:1,2:f2:0,3:w:1,10:w:0,12:f1:1,12:f1:0` headless run:
  `control: member=1 tag=bhn100cr_gilmore ...`, movement, then
  `control: member=0 ...` at the hero's followed position.
- `PageDown` run cycles `bhn100cr_gilmore` and `bhn100cr_cook` at their placed
  positions; `--controlled 1` starts directly on Gilmore.
- ctest 50/50 after the change.
