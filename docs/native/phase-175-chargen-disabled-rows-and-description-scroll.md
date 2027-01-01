# Phase 175 — Greyed-out RaceGender options and scrolling class descriptions

## Race/class/origin rows

Class icons (Warrior/Mage/Rogue) and Background/origin icons (Dalish, Commoner,
City, Magi, Noble) are now always drawn in their fixed slots on the
Character Generation (RaceGender) screen. Options invalid for the selected
race/class are still shown but greyed/disabled via `draw_option_button`'s
disabled alpha 0.4 + dark veil; their hit-test entries are omitted so hover and
click do nothing (and a disabled click cannot alter the description or
selection).

- `background_count()` now returns all `data.backgrounds` instead of only the
  currently valid filtered list; `draw_race_gender` iterates `data.backgrounds`
  with a stable column per origin and `background_button_enabled(index)` gates
  the disabled flag and hit test. Selection/auto-pick logic still uses
  `backgrounds_for(...)`.
- Removed the draw skip that hid invalid class buttons; `class_button_visible`
  still gates availability and hit testing.
- Public `ChargenMenu::class_choice_enabled(id)` /
  `background_choice_enabled(id)` helpers expose the enabled state for tests.
  Note: the retail AS `HideClassButton`/`HideBackgroundButton` hides invalid
  icons; showing them greyed-out is a deliberate port deviation requested by
  the user.

## Scrollable description box

The Mage class description (and other long RaceGender descriptions) used to
overflow past the footer into Previous/Next. The description is now laid out
into wrapped lines clipped to a viewport above the footer tray
(`kDescriptionViewportTop = 538`, `kDescriptionViewportBottom = 688`), with a
vertical scrollbar track on the right when the content overflows:

- `Draw::text` gained an optional clip rect; description lines are clipped to
  the viewport instead of spilling into the footer.
- A dark spindle track with diamond end caps and a beige/gold bordered thumb is
  drawn on the right of the text column, sized/positioned from the overflow
  fraction and scroll offset.
- Mouse wheel (`key_up`/`key_down`) scrolls by 3 lines on RaceGender; clicking
  the scrollbar track jumps proportionally (ends snap to top/bottom). Selecting
  any gender/race/class/background resets scroll to 0 (matches AS reset on
  `SetText`), as does resetting/returning to the screen.
- `race_gender_description_scroll()` / `race_gender_description_scroll_max()`
  expose the state for tests.

Verification: live Xvfb Vulkan screenshots: dwarf with no class shows all 3
class icons with Mage greyed and all 5 origins greyed; dwarf warrior shows Mage
and non-dwarf origins greyed while Commoner/Noble are active; human Mage shows
the full description clipped above the footer with scrollbar; clicking the
scrollbar bottom shows "Class benefits: +5 magic, +4 willpower, +1 cunning"
fully above Previous/Next with the thumb moved down and no overlap.
`ctest --test-dir native/build --output-on-failure` 56/56 (chargen-menu now 18
subtests including a new disabled-options + description-scroll subtest);
`.venv/bin/pytest -q` 529 passed, 20 skipped.
