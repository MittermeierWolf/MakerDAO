# Phase 79 — Retail UI font Unicode coverage facts

- Extracted from `packages/core/data/gui.erf` (read-only via
  `ResourceManager.read_resolution`):
  - `nogard.ttf`: 172,132 bytes, SHA-256
    `bfe793c8aa303c4567771498a7e0b130acbd2863206b65f553c7f66eb3d7c06c`,
    family `Nogard`.
  - `nogard_text.ttf`: 144,720 bytes, SHA-256
    `1815d48861b3971cac8542e5e766a91346af83d63681df2d54c2f306ba262cb0`,
    family `Dragon Text`.
- `fc-query --format '%{family} %{charset}'` on those extracted files reports
  coverage of ASCII 0x20..0x7e, Latin-1 0xa0..0xff, Latin Extended 0x100..0x17f
  and 0x192, Greek/Cyrillic 0x401/0x410..0x451, common punctuation 0x2013..0x2014,
  0x2018..0x201a, 0x201c..0x201e, 0x2020..0x2022, 0x2026, Euro 0x20ac and a few
  other symbols. There is no CJK coverage.
- The runtime's system fallback candidates (DejaVuSans, NotoSans,
  LiberationSans) provide a wider Latin/Greek/Cyrillic set; the FontFace atlas
  therefore rasterises only the selected ranges (ASCII, Latin-1, Latin
  Extended-A/B, Greek/Cyrillic, typographic punctuation and Euro) and tests
  use `load_default(14)` to assert U+0418 is rasterised and CJK falls back to
  `?`.
- Existing journal TTF load path remains `ResourceManager.resolve` ->
  `read_resolution` -> `FontFace::load_bytes`; the five journal faces use the
  shipped fonts (`nogard.ttf` titles, `nogard_text.ttf` body).
