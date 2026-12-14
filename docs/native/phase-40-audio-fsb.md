# Phase 40 — Audio: loose files and FSB banks

First slice of port audio: finding and reading the game's sound banks. There is no
playback yet — what exists is the **sample table** decoded and validated
byte by byte on both sides.

## Why this was necessary

The game media is **not inside containers**. Measured on the install:

| Extension | On disk | In the container index |
|---|---|---|
| `.fsb` | 2,449 | 0 |
| `.fev` | 2,417 | 0 |
| `.bik` | 57 | 0 |

The resolver only indexed ERF/RIM, so any tool that requested `x.fsb`
got "not found" even with the file right there. `src/dao_port/loose_files.py`
solves this: lazy index, read-only traversal, case-insensitive
comparison per path component, and resolution by base name with a warning
when there is ambiguity (the engine has its own layer order, which this index
does not model). Integrated into `ResourceManager` as `loose`, `read_loose()`,
`find_loose()`, and `list_loose_extension()`.

## FSB4 format

```
'FSB4'                     tag (big-endian literal)
u32 le sampleCount
u32 le sampleInfoSize      table size
u32 le sampleDataSize
u32 le version             (0x00040000 in the game banks)
u32 le headerFlags         bit 1 = "simple info"
24 bytes                   unknown
--- offset 0x30 ---
sample records, then the data
```

Full record = 80 bytes: `u16 recordSize`, 30-byte ASCII name, `u32 length`,
`u32 size`, `u32 loopStart`, `u32 loopEnd`, `u32 flags`, `i32 frequency`, `u16 volume`,
`i16 pan`, `u16 priority`, `u16 channels`, `f32 minDistance`, `f32 maxDistance`,
`i32 varianceFrequency`, `u16 varianceVolume`, `i16 variancePan`.

Two traps that each cost one round:

- **`recordSize` counts the entire record**, including its own 2 size bytes.
  Advancing `2 + recordSize` misaligns the table and the next record reads garbage (the symptom
  was "sample 42 declares a 0-byte record"; the cursor was already in the middle of an audio
  blob).
- **`channels` is at `+60`, not `+58`**: the order after frequency is
  volume, pan, priority, channels. Reading at `+58` returns `priority`, and the field enters
  wrong in the digest without breaking the count — only C++×Python parity caught it.

Sample codes: `0x200` = MP3, `0x400000` = IMA ADPCM. In the 2,449 banks only those
two appear.

## Validation

`src/dao_port/fsb.py` (oracle) and `native/src/audio/fsb.cpp` + `native/tools/dao-fsb-scan.cpp`
(runtime) decode the table and project the same canonical bytes (count, version,
header flags and, per sample: name, length, size, flags, offset, frequency, channels,
loop) under FNV-1a 64.

Full scan of the install:

```
banks 2449   samples 103439   failed 0
codecs {'mp3': 86600, 'ima_adpcm': 16839}
digest ec84b140fbdc2fd7
```

`native/tools/compare_fsb_scan.py` emits exactly the same lines;
`diff` between the two outputs: **0 lines**.

## Origin of the knowledge

The layout came from xoreos `src/sound/fmodsamplebank.cpp` (GPLv3, commit `6774724`),
reimplemented here; the project is GPLv3 and the component is recorded in
`THIRD_PARTY.md`. The text above is our reading, confirmed against the files.

## Events (`.fev`)

A `.fev` says which wave banks a module uses and groups the events. Decoded and
validated down to the category tree:

```
'FEV1' (big-endian) + 12 bytes + string bankName + u32 numWaveBanks
  per bank: u32 maxStreams, u32 streamingType, string name
category tree: string name, f32 volume, f32 pitch, 8 bytes, u32 subcategories
```

Full scan: `files 2417 categories 13859 failed 0`, digest
`97985aba486a4dab`, Python×C++ `diff` = **0 lines**. Of the 2,461 wave banks cited,
2,450 resolve to an install `.fsb`; the remaining 11 are logical buses
(`master_reverb`, `audio_categories`, `conv_TEMPLATE_SOUND_BANK_NAME`) and one bank
that does not come in this edition (`pre440cs_ogre_bank01`) — they are not parsing
errors.

**Events: object structure not decoded** (apart from the table below). Applying the
FEV1 layout (xoreos) to what comes after the category tree makes the cursor
pass 2–6 bytes past the end of *all* files, and the first event diverges with
`mode == 0`. The tail of a voice `.fev` shows wave-name ↔ event-name pairs
(`416700_m.wav` ↔ `kcc000_dog`), so the link exists and is recoverable — but it requires
its own derivation, not an inherited layout. `unparsed_bytes` exposes how much was left unread
in each file, and the digest projection does **not** include unverified bytes.

## Sample → bank (derived from the files, verified against the bank)

**Fix**: the `.fev` final table does not link a sample to an event; the second field is
the **wave bank name** of that sample. Confirmed in a `.fev` with two banks
(`glo_prc_kcc.fev`: banks `glo_prc_kcc` and `glo_prc_kcc_strm`, and the table carries
`glo_prc_kcc_strm` in the records). The event→sample link lives in the events section,
which remains undecoded.

The `.fev` keeps a final table linking each sample to its bank.
Structure, measured in the files:

```
u32 0
u32 count
u32 0
u32 default volume (100)
per record: string wave, string event, u32 sample index,
            u32 duration in ms, u32 0, u32 volume
```

Since there is no stable header across files, the table is **located by content and
validated against the `.fsb`**: it is accepted only when each wave name matches the
declared bank **and** the record index points exactly to the sample of the same
name. A coincidence hit does not satisfy both conditions at the same time.

Verification on the 2,417 install `.fev` files:

```
tables verified 2314 (95.7%)   entries 45054
no sample bank 12              not verified 69 (2.9%)
```

The remaining 69 are almost all VO language variants (`pl-pl`, `ru-ru`) whose
bank has names divergent from what the `.fev` cites — they stay without a table instead of
being guessed.

**C++×Python parity corrected the acceptance rule.** In the first version the
oracle accepted a **partially** parsed table (it stopped at the first invalid record
and validated what it had): 2,336 tables, 22 more, with counts
divergent from the runtime's (`glo_fly_bf.fev`: 5 versus 8 records). Requiring that the
parse consume exactly `count` records brought it down to 2,314 on both sides and
left `diff` at **0 lines** — a partial parse is a wrong candidate, not a short
table. Final numbers:

```
banks 2314 (95.7%)   entries 45054   diff python×C++ 0 lines
``` On a hand-checked sample (`kcc000_dog.fev`), the 10 records
use indices 0–9 in a complete permutation and `duration_ms` matches
`length / frequency` within the MP3 encoder delay (e.g. 4,231 ms measured against
4,272 ms of 102,528 samples at 24 kHz), which is why the duration is marked as
**inferred**, not proven.

## IMA ADPCM decoding

16,839 of the ~103 thousand samples use IMA ADPCM (the rest is MP3). The payload is raw
MS-IMA: 36-byte blocks per channel — a 4-byte header (int16 predictor, step
index, 1 reserved byte) and 64 nibbles per block, low nibble first; data
interleaved in groups of 4 bytes per channel.

Implemented in `src/dao_port/adpcm.py` (oracle) and `native/src/audio/adpcm.cpp`
(runtime), with unit tests on both sides using blocks with hand-derivable
output (`native/tests/adpcm_tests.cpp`, `tests/test_adpcm.py`).

**The bank's `length` counts FRAMES, not interleaved samples.** In a 72-byte stereo
block, 128 samples come out = 64 frames; the field declares 64 per block. Comparing
`len(pcm)` directly with `length` flags an error on every stereo sample — the correct
form is `len(pcm) // channels == length`.

Three defects found, all by verification and not by reading:

1. **The oracle did not write the predictor back** (`predictors[channel] = predictor`
   missing): each nibble started from the block seed and the output stayed constant
   (`0x11` repeated gave `1,1,1,1…` instead of `1,2,3,4…`).
2. **Samples per block were divided by the channel count**, cutting half of the stereo
   audio (528,000 samples instead of 1,056,000).
3. **`length` comparison without dividing by channels**, which flagged every stereo
   sample as invalid.

Full verification (C++ side, fast):

```
samples 16839   pcm 1461655104   mismatched 0
```

`mismatched 0` here means the decoded frames match the declared
`length` in **all** 16,839 samples. Python×C++ parity runs on samples **stratified by bank**
(`--stride`): 484 samples from 98 banks, 26,009,600 PCM samples, 12 s in the oracle,
`diff` = **0 lines**. The per-nibble loop was rewritten with the tables in locals and
two nibbles unrolled (same result, ~3× faster), because the first
version was too slow to scan the corpus.

Listening: `dao_port.adpcm --export <bank.fsb> <index|name> <output.wav>` writes s16
WAV. Checked with `ffprobe`/`volumedetect`: mono 8 kHz 1.584 s (mean −23.6 dB,
peak −10.8 dB) and stereo 32 kHz 16.5 s (mean −16.2 dB, peak −0.2 dB) — real audio,
not silence.

## `ARE` sound objects → sample families

The `ARE` `SoundList` does not carry a resource name: it carries a logical event path
(``global_amb_glo/sea_lakeside/3d_placeables/3d_areaeffect/amb_wallcrk_sgl``). The
engine matches that path in the `.fev` event tree; the samples behind it
are the `.fsb` entries with the same base name, in **numbered variants**
(`amb_wallcrk1_sgl` … `amb_wallcrk4_sgl`).

`src/dao_port/sounds.py` resolves what is verifiable today: it normalizes the name
by removing only the **variant numbers** (digits attached to a letter and followed by
`_` or end — `amb_wallcrk1_sgl` → `amb_wallcrk_sgl`), preserving the digits that
are part of the name (voice lines are `416698_m`).

Corpus (303 areas, index of 70,052 families in 2,449 banks):

```
sound objects 5442   active 5313   resolved 4713 (86.6%)   unresolved 729
variants 310967      codecs {'ima_adpcm': 310961, 'mp3': 6}
```

The remaining 729 are not parsing errors: the event name does not match the sample's
(`amb_medfire_wnd_lp` vs `amb_ext_medfire1_lp`), so the link depends on the
`.fev` events section. The most frequent: `amb_medfire_wnd_lp` (99),
`amb_ext_treemv_sgl` (53), `sfx_flies` (48), `amb_vent_lp` (47).

## Why the event → sample link stops at 86.6 %

The engine **does not read the `.fev`**: DAODecomp's
`src/Audio/CContent_FMOD.cpp` hands the file to `FMOD::EventSystem`
(`g_fmodEventSystem`), and the event tree is FMOD Ex's compiled format, not a
BioWare format. That is: decoding the events section amounts to reimplementing the
FMOD project compiler, not a game format reader.

Attempts measured before concluding this:

- xoreos FEV1 layout: passes 2–6 bytes past the end of all files and the first
  event reads `mode == 0`;
- variant with a **16-byte GUID** after the event name (the hypothesis that
  looked right from the bytes): it gets further, but misaligns at ~457–498 in both
  tested files, always when reading an absurd string length;
- adding the waves declared in the `.fev` tables (37,337 paths) to the family
  index: **does not change the coverage** (4,713/729 before and after) — the event names
  simply are not the wave names (`amb_medfire_wnd_lp` vs
  `amb_ext_medfire1_lp` / `area_load_sound/…`).

Honest conclusion: the 4,713 resolved objects are the ceiling of what the name allows; the
remaining 729 would require FMOD's internal mapping. It is recorded with numbers instead of
becoming an open search.

## Limits and next step

- Decodes **only the table**: no sample is decoded or played.
- `.fev`: header/banks/categories yes; events not yet (see above).
- `.bik` (video) not yet.
- The playback path needs a decoder (MP3 and IMA ADPCM) and mixing;
  system `ffmpeg` already decodes both, and xoreos has the implementations.
