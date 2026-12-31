# Phase 143 — Voice preview button and sound-set FSB playback

## What changed

- Appearance Voice group now has a **Test Voice** button below the voice list
  (stage rect 580,286 190x34; `AppearanceTestVoice` hit; hover highlight; label).
  Clicking sets a pending preview request exposed as
  `ChargenMenu::consume_voice_preview()`; no work happens on hover.
- `dao-game` polls the pending request once per event pass while on the chargen
  screen, prints `dao-game: voice preview <soundset>`, decodes the selected sound
  set bank via the new `dao::viewer::decode_soundset_preview(root, soundset, 48000)`
  and plays it through the new `VoiceAudioOutput::play_ui_preview(pcm)` UI-channel
  one-shot (replaces any previous preview on that channel).
- `decode_soundset_preview` uses `find_voice_bank_path` (which now also searches
  `packages/core/audio/vo/en-us/vo` and `packages/core/audio/vo/vo` before its tree
  fallback), reads the FSB with `dao::audio::read_fsb`, and decodes the first
  decodable sample in bank order (mp3 via FFmpeg, IMA ADPCM linear resample as in
  `decode_voice_sample`).
- `dao-chargen-shot` clicks Test Voice in its Voice sequence, prints the pending
  request and decodes the selected bank to report PCM frames/peak for real-install
  verification.
- `chargen-menu` `appearance-voices` test now clicks Test Voice and checks
  `consume_voice_preview()` returns exactly once.

## Verification

- Clean build; `ctest` 55/55 passed; `pytest` 526 passed / 20 skipped.
- Real-install `dao-chargen-shot` output:
  `voice group=9 count=6 index=0 name=Wise sound_set=ss_pc_mhuman_wise`,
  `voice after click: index=1 name=Cocky sound_set=ss_pc_mhuman_cocky`,
  `voice test requested=1 sound_set=ss_pc_mhuman_cocky`,
  `voice preview pcm frames=57600 peak=20350` (1.2 s decoded MP3 at 48 kHz stereo).
- Vision check on `05_appearance_voice2.png`: Wise..Violent list, Cocky highlighted,
  Test Voice button beneath the list, portrait/Name/Quick Play unoccluded.

## Facts / notes

- Character voice banks live at
  `packages/core/audio/vo/en-us/vo/ss_pc_<gender><race>_<voice>.fsb/.fev`.
  Their FEV carries one event `/VOambient_ss` listing the voice lines (e.g.
  ss_pc_mhuman_cocky: 160 waves, sample 0 `342743_m.wav` 1160 ms); the FSB holds
  160 single-channel 24 kHz MP3 samples. The port previews the first decodable
  sample in bank order (the retail TestSoundSet message plays a sound-set entry,
  not yet mapped by id).
- `GUISystem` handles `GUI::TestSoundSetMessage` by calling
  `creature->PlaySoundSet(message.soundSetId, ...)`; no per-id map is decoded yet.

## Still open

- Preview picks the first bank sample rather than a specific TestSoundSet entry id.
- Left-side full-body 3D preview, non-Preset appearance sliders, difficulty runtime
  state, and fresh-save nested ability-list layout remain open.
