from __future__ import annotations

from dao_port.cutscene import (
    CurveKey,
    CurvePoint,
    CurveTangent,
    CutActor,
    CutScene,
    CutTrack,
    canonical_bytes,
    digest,
    fnv1a64,
)
from dao_port.gff4 import FieldValue, Struct


def _curve() -> CurveKey:
    return CurveKey(
        value=1.0,
        points=(CurvePoint(0.0, 2.0), CurvePoint(3.0, 4.0)),
        tangents=(CurveTangent(0, 1.0, 2.0, 3.0, 4.0),),
    )


def _track(
    type_id: int = 17,
    start: float = 0.0,
    end: float = 1.0,
    name: str = "",
    curves: tuple[CurveKey, ...] | None = None,
    movie: str = "",
) -> CutTrack:
    return CutTrack(
        type_id=type_id,
        start=start,
        end=end,
        name=name,
        movie=movie,
        curves=(_curve(),) if curves is None else curves,
    )


def _default_actors() -> tuple[CutActor, ...]:
    return (CutActor(tag="MASTER", template="tools_null", index=0, tracks=(_track(),)),)


def _scene(
    end_script: str = "stage",
    cub: str = "012.cub",
    duration: float = 2.5,
    fps: int = 30,
    curves: tuple[CurveKey, ...] = (),
    actors: tuple[CutActor, ...] | None = None,
) -> CutScene:
    return CutScene(
        end_script=end_script,
        cub=cub,
        duration=duration,
        fps=fps,
        curves=curves,
        actors=_default_actors() if actors is None else actors,
    )


def test_canonical_is_little_endian() -> None:
    scene = _scene(end_script="A", cub="", duration=0.0, fps=0, curves=(), actors=())
    data = canonical_bytes(scene)
    assert data[:4] == (1).to_bytes(4, "little")
    assert data[4:5] == b"A"


def test_digest_is_deterministic() -> None:
    assert digest(_scene()) == digest(_scene())
    assert digest(_scene()) == fnv1a64(canonical_bytes(_scene()))


def test_digest_tracks_structure() -> None:
    base = _scene()
    other_duration = _scene(duration=9.0)
    other_track = _scene(
        actors=(CutActor(tag="MASTER", template="tools_null", index=0,
                         tracks=(_track(type_id=99),)),)
    )
    other_curve = _scene(
        actors=(CutActor(tag="MASTER", template="tools_null", index=0,
                         tracks=(_track(curves=(CurveKey(2.0, (), ()),)),)),)
    )
    other_movie = _scene(
        actors=(CutActor(tag="MASTER", template="tools_null", index=0,
                         tracks=(_track(type_id=42, movie="game_introduction"),)),)
    )
    assert digest(base) != digest(other_duration)
    assert digest(base) != digest(other_track)
    assert digest(base) != digest(other_curve)
    assert digest(other_movie) != digest(
        _scene(actors=(CutActor(tag="MASTER", template="tools_null", index=0,
                                tracks=(_track(type_id=42, movie="game_intro_head"),)),))
    )
    assert b"game_introduction" in canonical_bytes(other_movie)


def test_digest_distinguishes_actor_order() -> None:
    a = CutActor(tag="A", template="t", index=0, tracks=())
    b = CutActor(tag="B", template="t", index=1, tracks=())
    assert digest(_scene(actors=(a, b))) != digest(_scene(actors=(b, a)))


def _vert(a: float, b: float) -> Struct:
    return Struct(
        template_index=1,
        label=0x56454E54,
        label_tag="VERT",
        fields=(
            FieldValue(5370, None, 8, "float32", False, a),
            FieldValue(5371, None, 8, "float32", False, b),
        ),
    )


def test_curve_point_and_tangent_decode() -> None:
    from dao_port.cutscene import _point, _tangent

    assert _point(_vert(1.5, 2.5)) == CurvePoint(1.5, 2.5)
    tangent = Struct(
        template_index=2,
        label=0x5452414E,
        label_tag="TRAN",
        fields=(
            FieldValue(5380, None, 0, "uint8", False, 2),
            FieldValue(5381, None, 1, "struct", False, _vert(1.0, 2.0)),
            FieldValue(5382, None, 1, "struct", False, _vert(3.0, 4.0)),
        ),
    )
    assert _tangent(tangent) == CurveTangent(2, 1.0, 2.0, 3.0, 4.0)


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
