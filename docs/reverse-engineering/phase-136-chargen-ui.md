# Reverse-engineering — Character Generation UI (phase 136)

Source install: GOG `Dragon Age: Origins Ultimate Edition` at `$DAO_ROOT` (read-only).
DAODecomp commit consulted: `594ba3be1a8c93af7f4a84696b7559d992bb3d23`
(`src/GUI/GUICharGen.cpp`, `src/GameModes/GameModeCharGen.cpp`,
`src/Game/CreatureAbilities.cpp` — facts only, no code copied).

## Extracted resource facts

Commands (reproducible, read-only):

```sh
java -jar native/build/scratch/tools/ffdec/ffdec.jar \
  -export script native/build/scratch/chargen_extract/scripts \
  native/build/scratch/chargen_extract/chargen.swf
PYTHONPATH=src .venv/bin/python - <<'PY'
from dao_port.resource_manager import ResourceManager
rm=ResourceManager('/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition')
for n in ['chargen.gfx','gender.gda','race_base.gda','raceicons.gda','cla_data.gda','backgrounds.gda',
          'background_names.gda','background_desc.gda','background_icons.gda','properties.gda',
          'difficulty.gda','guitypes.gda','abi_base.gda','background_defaults.gda','m2da_base.gda']:
    import hashlib
    data=rm.read_resolution(rm.resolve(n))
    print(n, len(data), hashlib.sha256(data).hexdigest())
PY
```

Hashes (SHA-256 of the resolved payload):

| Resource | Bytes | SHA-256 |
|---|---:|---|
| chargen.gfx | 185108 | 98ca74111859f0233810e5e1af71d21c162414ccc85c432ccee4d166593b9d14 |
| gender.gda | 756 | 87f9998e7a069bc147945aef073206ffcef1bc5270bd611195773a9d18273f03 |
| race_base.gda | 2232 | 1b75ae4517366c70078755e7b64631700187bf9e4bd0e379f0e1bd44b9747848 |
| raceicons.gda | 748 | b84af2f9a24921cdba4de6ad1c4bf603e3bf6d0660f2fe40b18c4c284c24dea0 |
| cla_data.gda | 7212 | f61cce1e501e09e52a3e418bdb5f90cd84ee94b6335b42713e989626534601ed |
| backgrounds.gda | 868 | 6bf1f49a6eec927d8a3a102121b1ad5b5e25ee68c7e3d46521206941545b1e8b |
| background_names.gda | 472 | 98c6cd8a88d340477f551f0e399bc473661e8e9b269355085fcecc8f63bb149e |
| background_desc.gda | 472 | 5966cc9da5944da3b56b5f882a43e6a2c2adc6f6862382a7ce2e8371923e6b18 |
| background_icons.gda | 796 | 0b78fa772053a2f4635e957dd7fcb23844396ca5ecb33903783cf7dce41990ab |
| properties.gda | 6962 | d71ebd47c4545bcae8b2070b74b783065646f1a284d1deb5fb81ee99ef669324 |
| difficulty.gda | 1016 | f303597c5b51a9ed3fea00d2f5adc92101d5d84d5eb69b2418df0e40123e547d |
| guitypes.gda | 3150 | 5e924661bf12a952cbdffcdee34fe82f3d8a098e545d5f277fcfc67c878c9734 |
| abi_base.gda | 157666 | bb93a54286f0fb077ad7a477caad986f0a2517e3bb4234e86a891130c7a19043 |
| background_defaults.gda | 2288 | 162a60f00b41d91dce31db7abc1b2b4156a594e3ffea2fe03c9872ab1009ab9e |
| m2da_base.gda | 28648 | 1591f75e917275179ec2faf772fef83c41d736a724931fa68d7d75751038cd3e |

Resource resolution reports container ties for `chargen.gfx` (6 ties) and several GDAs
(3 ties); the oracle picks `packages/core/patch/patch003.erf` (chargen.gfx, gender,
difficulty, backgrounds/m2da) and `packages/core/patch/patch002.erf` for `abi_base.gda`.
The loader uses the same `ResourceManager` resolution.

## `chargen.gfx` root timeline and layout facts

`m2da_base.gda` table IDs recovered: 3 Classes, 5 Races, 92 Genders, 97 Backgrounds,
98 Properties, 111 GUI types (guititypes.gda resolved by scanning index names),
174 Creature Ranks, 208 Background Descriptions, 209 character background icons,
210 character background names, 211 Game Difficulty, 212 player sound sets, 213 Race Icons.
`attributes.gda` exists separately but `AttributesScene.as` reads TABLE_PROPERTIES (98),
i.e. `properties.gda`.

Root scene settling frames (root plays its fade-in and stops):
- RaceGender root frame 32 (content_race 684 at 508,337; rows 683/682/681/680 at row bases
  724 / y 80,183,286,389; icons 56x56 at x 525 + 79*i, y 113,216,319,422; description
  panel 675 at 468,475, header title text 661/344 right-aligned ending x~939, baseline
  around y 47).
- Appearance root frame 52 (content 730 at 316,73; portrait 652 at 560,437; name label
  579 at 654,621; name field 575 at 574,642 and surname 577 at 734,642; SliderGroupNames
  567 at 477,86 with 34 px row pitch (hit shape 5 208x32 placement -110,-4, spacing 2);
  play 660 at 600,680; nav 703 at 484,713).
- Attributes root frame 72 (description container 565 at 468,444, overriding to frame 14
  places 561 at +47,+66; AttributeList 566 at 605,154; points bar 553 at 309.1,72 with
  label at 316,88 and count at 773,88; row layout from AttributeAdjuster 302: label
  x -232.8, minus x 136, points x 163, plus x 188, row pitch ~36 incl. spacing 2).
- Skills root frame 92 (content 552 at 334,130; ScrollingSkills 551 at 419,162; viewport
  524 shape 4 208x32 scaled 1.221x15.531 * 1.027x0.944 → ~261x469 px; viewport placed
  and clipped at (419,162); ability description 550 at 714,163; points 541 at 309.1,72).
- SpellsTalents root frame 112 (content 532 at 334,130; ScrollingAbilities 525 at 419,162;
  ability description 550 and points 541 as above; header text 330703/330704 TLK).

Baked placeholder text positions measured in the unmodified renders (pixel scans):
- Nav bar art: Quick Play/PLAY bar begins x~540, y~685..710, centered label ~x 734;
  Previous button spans ~x490..730 with a right-aligned label ending ~727, baseline ~740;
  Next button begins ~x733, left-aligned label starts ~740, baseline ~740. This matches
  ButtonText_MC placement: sprite 688/698 have ButtonText_MC offsets 50.5/-15.3 and
  right/left HTML alignment, so labels hug the centre divider.
- Clear button art sits at content local (82,500) -> root (416,630), centered label ~471;
  viewport bottom ~631 so it must not overlap the grid (kViewH 466 chosen; icon rows 62 px
  pitch).

`CharGenButton.as` facts: `ICON_SIZE = 56`; non-race icons come from `oTarget.sIcon` +
`MovieUtils.LoadImageFixedSize(...,56,56)`; race icons use `_2DA.TABLE_GENDER` column
`HASH_GENDERNAME` and `ExternalCommands.Get2DAValueByColumnName(_2DA.TABLE_RACE_ICONS,
oTarget.nID, genderName)`. `RaceGenderScene.as` sets the description box via
`description_header_mc.SetText`, `scrolling_description_mc.Scrollable_mc.SetText` and
resets scroll to 0. Race rows are walked in reverse (human, elf, dwarf); class/background
buttons are hidden when invalid for the race/class pair (`HideClassButton` /
`HideBackgroundButton` exist in the AS; the exact eligibility comes from backgrounds.gda
race/class flags). Description prompt/heading strings are TLK 330699..330710 etc.

GDA facts used by the UI:
- gender.gda columns ID, Name(strref), GenderName, Playable, Icon: Male(id 1),
  Female(id 2), playable; icons `cg_ico_gender_male` / `cg_ico_gender_female`.
- race_base.gda: Dwarf(1, Appearance3, StrAdjust1,Dex1,Con2, PlayerRace, Ability1 3080),
  Elf(2, Appearance2, Will2,Mag2), Human(3, Appearance15, Str1,Dex1,Int1,Mag1) — race
  adjustments add to the base 10 (verified against the retail Attributes screenshot:
  human warrior Str 15, Dex 14, Will 10, Magic 11, Cunning 11, Con 13).
- raceicons.gda columns ID, Male, Female (column names are the gender labels).
- cla_data.gda PlayerClass=1 & BaseClass=0 rows: Warrior(1), Wizard(2, display label
  "Mage"), Rogue(3); Warrior Str+4 Dex+3 Con+3 starting 4022; Wizard Will+4 Mag+5 Int+1
  starting 4023 bUsesMana=1; Rogue Dex+4 Will+2 Int+4 starting 4020/603. `CharGenLabel`
  gives Warrior/Mage/Rogue; `Icon` gives `classico_warrior` etc.
- backgrounds.gda race/class flags: Dalish(1) elf+warrior/rogue; Commoner(2)
  dwarf+warrior/rogue; City(3) elf+warrior/rogue; Magi(4) elf/human+mage;
  Noble(5) human/dwarf+warrior/rogue. Per-race names/descriptions/icons live in
  background_names/desc/icons.gda columns Dwarf/Elf/Human (Magi icon `cg_ico_origin_mage`).
- properties.gda attributes 1..6: Strength, Dexterity, Willpower, Magic, Cunning,
  Constitution; NameStrRef column hash 2972972793 (e.g. 238932 Strength) and DescStrRef
  hash 898872317 (e.g. 238938); toolset-name hash 2951384827 (e.g. 398697 strength).
  Attribute modifier in `AttributeAdjuster.as`: `n >= 10 ? n - 10 : 0`.
- difficulty.gda rows 0..3: labels Casual/Normal/Hardcore/Nightmare; display names via
  strref 10007: 371126 Easy, 371127 Normal, 371128 Hard, 397737 Nightmare; descriptions
  strref 10008: 398111..398114.
- guitypes.gda columns ID, Label, StringId (TLK name: 371180 Archery, 371181 Dual Weapon,
  371182 Weapon and Shield, 371183 Two Handed, 371184 Hidden, 371185 Skill, 371188 Racial
  Ability, 371191 Class: Warrior, 371192 Class: Wizard, 371193 Class: Rogue, ...),
  Ability (required root ability: 4022/4023/4020 for base classes, 0 for weapon trees and
  Skill/Racial), ProgressBar, Orphanage (guiType 16 racial has 1). Skill row 13 has
  Label Skill, no required ability.
- abi_base.gda columns mapped by name hash: NameStrRef, DescStrRef(0x50a903b6),
  TooltipStrRef, Icon, AbilityType (1 talent, 2 spell, 3 skill), Cost, CostUpkeep,
  PrereqAbility, PrereqLevel, PrereqAttribute, PrereqAttributeValue(0x7cfe85d1),
  GUIType, UseType, Cooldown, ShowInCharGen (bit 0 = chargen display mask 1; values like
  7 = 1+2+4; hidden roots 4001/4002/4020/4022/4023 have ShowInCharGen 0 but descendants
  are shown). All rows with AbilityType>0, GUIType!=0, UseType!=0 form the chain graph
  (547 rows in this install).
- background_defaults.gda extra fields 10010 default male given-name strref, 10011
  default female given-name strref, 10012 surname strref. Row 3105 Human Noble Warrior:
  male 245272 "Aedan", female 245273 "Elissa", surname 363652 "Cousland" (matches the
  retail screenshot name "Aedan Cousland").

## Ability chain algorithm (facts from DAODecomp)

`GameModeCharGen.cpp` responds to `FindAbilityChainsMessage` with
`creature->GetStats()->FindAbilityChains(abilityKind, message.showInCharGenMask)`;
the Scaleform `SharedLibrary.Ability.Load` sets the chargen mask to 1. The
`GuiAbilityRecords::Find` builder creates the ability tree from `abi_base.gda` in row
order (root = PrereqAbility id 0), and `AbilityTreeNode::Walk` emits the visible entries
depth-first with `gui.row`/`gui.col` placement. Visibility checks per child:
`ShowInCharGen & mask`, the GUI type's required root `Ability` (guiType 101
requires 4022, so only the chosen class tree is shown), and orphanage GUIs only when
the ability is already had. `AlmightyContainer.LoadNextAbility` buckets entries by
`guitypes.Label` and `AbilityChainContainer.AddAbility` groups consecutive entries
whose `PrereqAbility` equals the previous id into a chain of up to four icons. Class
GUI types (required Ability != 0) get list order 0 and other trees order 1.
`AttributesScene.as` and `SkillsScene.as`/`SpellsTalentsScene.as` read point pools from
`CharGenCreature.Attributes.34` (attribute = 5), `.35` (skill = 1), `.36` (talent/spell =
2), confirmed in `sys_chargen.ncs` `SetCreatureProperty` calls: property 34=5, 35=1,
36=2, and `AddAbility` 4001 HIDDEN_PLAYER for heroes, 4002 TRAIT_HUMANOID for
humanoids, race ability 3080 for dwarves, and class StartingAbility1/2.
