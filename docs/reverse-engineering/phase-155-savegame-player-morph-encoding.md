# Reverse-engineering — SavegamePlayerMorph field encoding (phase 155)

- Field `16950` (`SavegamePlayerMorph`, player character struct 16208, template
  CRP1) is a **uint8 list**: GFF4 field type 0 with `kFlagList`, stored as a
  4-byte pointer to a block containing a uint32 count followed by packed
  1-byte elements (not 4-byte slots).
- The sampled retail Aedan save carries 53,270 bytes beginning
  `GFF V4.0PC  MORPV0.1`, preserving a generated inline `MORP V0.1` appearance
  document (phase 150 recorded its top fields 2/23000/23001/23002).
- Our save model preserves this blob verbatim (`SavedPlayer::morph_blob`),
  hashes it in canonical output as `PLAYERMORPH\t<len>:<fnv1a64>` when non-empty,
  and round-trips it through fresh writer + parser (fresh writer adds the 16950
  declaration and value only when the blob is non-empty).
- Port chargen persistence uses the same field for an ASCII envelope
  `DMORPH1|<preset resref>|<--hero-morph spec>`; the reader treats any blob not
  starting with `DMORPH1|` as opaque and logs the size of a retail MORP blob
  without decoding it yet.
- `savegame.cpp` generic scalar-list writer previously wrote 4-byte values at
  every element for types 0..3 despite allocating 1/2-byte widths; fixed to
  write 1-byte and 2-byte elements at their real widths so packed uint8/uint16
  lists encode correctly.
