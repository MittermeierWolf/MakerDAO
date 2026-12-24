from __future__ import annotations

from dao_port.dialog import (
    DialogFile,
    DialogLine,
    canonical,
    digest,
    fnv1a64,
)
from dao_port.gff4 import FieldValue, Struct


def _line(
    speaker: str = "OWNER",
    listener: str = "PLAYER",
    strref: int = 100,
    text: str = "",
    links: tuple[int, ...] = (1, 2),
    flags: tuple[int, int, int, int, int] = (0, 0, 0, 0, 0),
    has_stage: bool = False,
    sound: str = "",
    stage: str = "",
    actor_count: int = 0,
    imap_count: int = 0,
) -> DialogLine:
    return DialogLine(
        speaker=speaker,
        listener=listener,
        strref=strref,
        text=text,
        links=links,
        flags=flags,
        has_stage=has_stage,
        sound=sound,
        stage=stage,
        actor_count=actor_count,
        imap_count=imap_count,
    )


def test_canonical_format_is_stable() -> None:
    dialog = DialogFile(name="alistair_main", roots=(0,), lines=(_line(),))
    text = canonical(dialog)
    # name, roots joined, conversation-end action slots, then the single line token.
    assert text.startswith("alistair_main\x1f0\x1f\x1f-1\x1f1\x1f\x1f0\x1f")
    token = text.split("\x1f")[-1]
    assert token == (
        "OWNER|PLAYER|100|1,2|0,0,0,0,0|0|||0|0||||0||0|1|||-1|1||0|0|0|NTRY"
    )


def test_digest_excludes_free_text() -> None:
    a = DialogFile(name="x", roots=(0,), lines=(_line(text="hello"),))
    b = DialogFile(name="x", roots=(0,), lines=(_line(text="goodbye"),))
    assert digest(a) == digest(b)


def test_digest_tracks_strref_and_links() -> None:
    base = DialogFile(name="x", roots=(0,), lines=(_line(strref=1, links=(0,)),))
    other_ref = DialogFile(name="x", roots=(0,), lines=(_line(strref=2, links=(0,)),))
    other_link = DialogFile(name="x", roots=(0,), lines=(_line(strref=1, links=(1,)),))
    assert digest(base) != digest(other_ref)
    assert digest(base) != digest(other_link)


def test_fnv1a64_reference_values() -> None:
    # FNV-1a 64-bit of the empty string is the offset basis.
    assert fnv1a64(b"") == 0xCBF29CE484222325
    # And of "a" (well-known reference vector).
    assert fnv1a64(b"a") == 0xAF63DC4C8601EC8C


def test_text_and_int_extraction() -> None:
    from dao_port.dialog import _int, _text

    field = FieldValue(
        label=0x2FAA,
        label_tag=None,
        type=14,
        type_name="string",
        is_list=False,
        value="OWNER\x00",
    )
    assert _text(field) == "OWNER"
    number = FieldValue(
        label=0x2FAD,
        label_tag=None,
        type=4,
        type_name="uint32",
        is_list=False,
        value=7,
    )
    assert _int(number) == 7
    assert _int(None) == 0
    assert _text(None) == ""


def test_elements_collapses_both_shapes() -> None:
    from dao_port.dialog import _elements

    # A homogeneous list is modelled as a Struct keyed by element index.
    inner = Struct(template_index=0, label=0x3070, label_tag=None, fields=())
    struct_list = FieldValue(
        label=0x3070,
        label_tag=None,
        type=0xFFFF,
        type_name="generic",
        is_list=True,
        value=inner,
    )
    assert _elements(struct_list) == []
    assert _elements(None) == []


def test_condition_and_flags_are_parsed() -> None:
    from dao_port.dialog import _read_line

    condition = Struct(
        template_index=30,
        label=0x33465250,
        label_tag="PLOT",
        fields=(
            FieldValue(12300, None, 14, "string", False, "64F06DB1ED4B49F18DF326A0B1C2D06C\x00"),
            FieldValue(12301, None, 5, "sint32", False, 260),
            FieldValue(12302, None, 0, "uint8", False, 255),
            FieldValue(12303, None, 14, "string", False, "\x00"),
        ),
    )
    line = Struct(
        template_index=33,
        label=0x594C5052,
        label_tag="RPLY",
        fields=(
            FieldValue(12208, None, 30, "struct", False, condition),
            FieldValue(12214, None, 0, "uint8", False, 1),
            FieldValue(12216, None, 0, "uint8", False, 1),
        ),
    )
    parsed = _read_line(line)
    assert parsed.condition_plot_guid == "64F06DB1ED4B49F18DF326A0B1C2D06C"
    assert parsed.condition_plot_flag == 260
    assert parsed.condition_plot_test is True
    assert parsed.condition_script == ""
    assert parsed.no_vo_in_game is True
    assert parsed.skip is True
    assert parsed.kind == "RPLY"
