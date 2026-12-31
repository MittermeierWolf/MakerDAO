# Reverse-engineering — save player stats/abilities (phase 141)

From a shipped/imported save (`native/build/scratch/portable_test/Characters/Aedan/
Saves/Slot_2/savegame.das`, Aedan human warrior):

Player section `SavegamePlayer` 16002 -> `SavegamePlayerChar` 16208 contains:
- `SavegameCreatureStats` 16209 (generic struct), whose fields include:
  - `SavegameStatList` 16350 -> list of `DPLT` property structs with index 16353,
    base 16300, modifier 16301, current 16302, regen 16303, comregen 16304.
    Sampled values: 1 Strength 20, 2 Dexterity 14, 3 Willpower 10, 4 Magic 11,
    5 Cunning 11, 6 Constitution 13, 7 Health base 100/modifier 25/current 140,
    8 Mana_Stamina 100/current 100, 9 Attack 60+2, 10 Defense 45+2.5, ...
    (25 properties present; attributes carry base with modifier 0 and no current
    field in the retail save; health/stamina carry current).
  - `SavegameSpellList` 16305 (int list), `SavegameTalentList` 16306,
    `SavegameSkillList` 16307.
- Sample Aedan lists: spells [], talents [4022, 617, 14, 19],
  skills [4001, 4002, 100100, 100101, 100102].
- `abi_base.gda` AbilityType values confirm the split: 4001/4002/100100 skill(3),
  4022/603/* talents(1), 4023 wizard spells(2); hidden roots are still included in
  the list for their AbilityType (4001/4002 skill, 4022 talent).

The native/Python reader parses these fields; the port writer emits the same stats
property list and ability lists (with the current caveat that ability lists are
written on the player root and parsed from either location).
