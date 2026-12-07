from __future__ import annotations

from dao_port.cutscene import (
    CutActor,
    CutScene,
    CutTrack,
    canonical_bytes,
    digest,
    fnv1a64,
)
from dao_port.gff4 import FieldValue, Struct


def _track(
    type_id: int = 17,
    start: float = 0.0,
    end: float = 1.0,
    keys: int = 3,
    name: str = "",
) -> CutTrack:
    return CutTrack(type_id=type_id, start=start, end=end, keys=keys, name=name)


def _default_actors() -> tuple[CutActor, ...]:
    return (CutActor(tag="MASTER", template="tools_null", index=0, tracks=(_track(),)),)


def _scene(
    tag: str = "stage",
    cub: str = "012.cub",
    duration: float = 2.5,
    flag: int = 30,
    curve_count: int = 1,
    actors: tuple[CutActor, ...] | None = None,
) -> CutScene:
    return CutScene(
        tag=tag,
        cub=cub,
        duration=duration,
        flag=flag,
        curve_count=curve_count,
        actors=_default_actors() if actors is None else actors,
    )


def test_canonical_is_little_endian() -> None:
    scene = _scene(tag="A", cub="", duration=0.0, flag=0, curve_count=0, actors=())
    data = canonical_bytes(scene)
    # first field is tag "A": u32 length then the byte.
    assert data[:4] == (1).to_bytes(4, "little")
    assert data[4:5] == b"A"


def test_digest_is_deterministic() -> None:
    scene = _scene()
    assert digest(scene) == digest(_scene())
    assert digest(scene) == fnv1a64(canonical_bytes(scene))


def test_digest_tracks_structure() -> None:
    base = _scene()
    other_duration = _scene(duration=9.0)
    other_track = _scene(
        actors=(CutActor(tag="MASTER", template="tools_null", index=0,
                         tracks=(_track(type_id=99),)),)
    )
    assert digest(base) != digest(other_duration)
    assert digest(base) != digest(other_track)


def test_digest_distinguishes_actor_order() -> None:
    a = CutActor(tag="A", template="t", index=0, tracks=())
    b = CutActor(tag="B", template="t", index=1, tracks=())
    assert digest(_scene(actors=(a, b))) != digest(_scene(actors=(b, a)))


def test_field_helpers() -> None:
    from dao_port.cutscene import _elements, _float, _int, _text

    text = FieldValue(label=0x1389, label_tag=None, type=14, type_name="string",
                      is_list=False, value="gen00\x00")
    assert _text(text) == "gen00"
    number = FieldValue(label=0x1388, label_tag=None, type=8, type_name="float32",
                        is_list=False, value=2.5)
    assert abs(_float(number) - 2.5) < 1e-9
    integer = FieldValue(label=0x1398, label_tag=None, type=4, type_name="uint32",
                         is_list=False, value=30)
    assert _int(integer) == 30
    assert _elements(None) == []
    empty_struct = FieldValue(label=0x1450, label_tag=None, type=0xFFFF, type_name="generic",
                              is_list=True,
                              value=Struct(template_index=0, label=0x1450, label_tag=None, fields=()))
    assert _elements(empty_struct) == []
