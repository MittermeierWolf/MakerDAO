# Reverse-engineering — trigger active state in saves (phase 86)

DAODecomp reference: `/home/mittermeier/development/dragonagedecomp/DAODecomp`
commit `594ba3be1a8c93af7f4a84696b7559d992bb3d23`.

## Facts

- `script.ldf` (patch003.erf): `void SetObjectActive(object oObject, int
  nActive, int nAnimation = 0, int nVFX = 0) = 140;`.
- `bhn100tr_cook_init.utt` (in `al_bhn01al_castle_cousland.rim`):
  `event_script = gen00tr_talk`, `TRIG_TALK_SPEAKER = bhn100cr_cook`,
  `TRIG_TALK_REPEAT = 0`, `TRIG_TALK_DIALOG_OVERRIDE = NONE`,
  `TRIG_TALK_SET_PLOT = NONE`, `TRIG_TALK_SET_FLAG = -1`; no plot flag is
  written by the trigger script.
- `gen00tr_talk.ncs` with the Python VM (`script_vm`):
  - `TRIG_TALK_REPEAT = 0`: `BeginConversation(type 1, bhn100cr_cook,
    player)` at offset 6976 and one `SET_OBJECT_ACTIVE` call at offset 5358 on
    `bhn100tr_cook_init` with arguments `(0, 0, 0)`.
  - `TRIG_TALK_REPEAT = 1`: same conversation request, no
    `SET_OBJECT_ACTIVE` call.
- `bhn100cr_cook.dlg`: root line 70 (`bhn100cr_cook:line70`, strref 25340,
  cut `25340_m`, stage `bhn100st_cook.stg`, dialogue bundle
  `bhn100cr_cook.dlb`) has condition plot GUID
  `64F06DB1ED4B49F18DF326A0B1C2D06C` flag `260` true; root 69 (strref 25338)
  has condition plot GUID `A56E106980F44CBDA8E24F9696EDB6B8` flag `3` true and
  links to reply 197, which leads to line 70/81. Line 70 is therefore a
  post-first-talk line selected by the dialogue, not a trigger-enter event.
- Persist schema (`DAODecomp`):
  - `CCObject::SaveSchema_IdTagPosition` saves ObjectID, Tag (`16222`),
    Position (`4`), Orientation (`5`) and TemplateResRef (`3`);
    `CCObject::SaveSchema_Active` saves `SavegameObjectActive` (`16201`);
    `AddObjectEventScriptField` saves `SavegameObjectEventScript` (`16221`);
    `CCTrigger::SaveSchema` adds TriggerType (`16112`), TriggerGeometry
    (`16101`) and the object/command/action/variable fields, and is listed in
    `CCArea` as `SavegameAreaTriggers` (`16012`).
  - `include/Gff4/FieldIds.h`: `SavegameObjectActive = 16201`,
    `SavegameObjectTag = 16222`, `SavegameObjectEventScript = 16221`,
    `SavegameAreaTriggers = 16012`, `SavegameTriggerType = 16112`.
- Shipped-save evidence (read only):
  - `.../Characters/Aedan/Saves/QuickSave_1/savegame.das`, SHA-256
    `154b68b4f96dc7fc82cd78997ddf9c08cd159896cc7aa7a6b0b26dbdb45f60c9`:
    area `bhn100ar_castle_cousland` has 43 trigger rows; tags are empty in the
    retail data. `bhn100tr_cook_init` at pos `(-65.82, 32.17, 3.18)` is
    `Active = false`; `bhn100tr_cook_after_dog` at `(-66.51, 36.24, 3.02)` is
    `Active = false`.
  - `AutoSave_1/savegame.das`, SHA-256
    `8306af62b45a3754a1290e28fd6365951e4848243b0aa500ce4aa0cd8c33ff91`:
    46 trigger rows; both cook triggers are `Active = true`.
  - Trigger `Tag` is empty in retail rows, so restore matches by template
    resref and nearest saved position when no tag is present.

## Reproducible checks

- `PYTHONPATH=src .venv/bin/python` with `parse_save_bytes` on the two saves
  above prints the trigger counts (`43` / `46`) and the cook active flags
  (`false` / `true`).
- Native save tests: `./native/build/dao-savegame-tests`; Python save tests:
  `.venv/bin/pytest -q tests/test_savegame.py`.
- Viewer reproduction: load `QuickSave_1/savegame.das` with
  `--at -60.5 33.0 3.0 --yaw -1.5707963 --interactive --walk --frames 1500`
  and hold `w`; expect `save: applied 43/43 saved triggers to area rows` and
  no `trigger talk: bhn100tr_cook_init`. The pre-fix save
  `follower_save.das` (no trigger rows) still fires once if walked into from
  outside the volume.
