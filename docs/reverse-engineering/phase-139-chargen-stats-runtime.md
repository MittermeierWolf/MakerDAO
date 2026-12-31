# Reverse-engineering — chargen attributes/abilities in the script VM (phase 139)

## Script signatures and constants (from shipped `script.ldf`)

Resolved via `ResourceManager` (`packages/core/patch/patch003.erf`, 4-way tie):

```
float GetCreatureProperty(object oCreature, int nProperty, int nValueType = PROPERTY_VALUE_TOTAL) = 738;
void  SetCreatureProperty(object oCreature, int nProperty, float fNewValue, int nValueType = PROPERTY_VALUE_BASE) = 740;
int   HasAbility(object oCreature, int nAbility) = 252;
void  AddAbility(object oObject, int nAbility, int bSendNotification = FALSE) = 253;
void  RemoveAbility(object oObject, int nAbility) = 254;
int   GetCreatureAttribute(object oCreature, int nAttribute, int nValueType = PROPERTY_VALUE_TOTAL) = 248;
```

`PROPERTY_VALUE_TOTAL = 1`, `PROPERTY_VALUE_BASE = 2`, `PROPERTY_VALUE_CURRENT = 3`,
`PROPERTY_VALUE_MODIFIER = 4`. `properties.gda` ids 1..6 are Strength, Dexterity,
Willpower, Magic, Cunning, Constitution; ids 34/35/36 are Attribute_points (5),
Skill_points (1), talent_spell_points (2); id 37 Background; id 27 CurrentClass.
These match the `sys_chargen.ncs` SetCreatureProperty calls and the chargen UI's
point pools.

## VM behaviour implemented

The hero is identified by `GameState::hero_tag` (the active player template tag,
`GetHero()` returns that tag). `hero_properties` stores `properties.gda` id ->
total for the hero; `hero_abilities` stores known ability ids. `GetCreatureProperty`
reads totals (default argument = TOTAL); `SetCreatureProperty` replaces the map
entry; `HasAbility` checks the set; `AddAbility`/`RemoveAbility` mutate the set only
for the hero. Non-hero targets read 0/false and ignore writes. The Python oracle
mirrors the same state/behaviour so `compare_script_run.py` stays 253/253.
