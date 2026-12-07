from __future__ import annotations

from dao_port.cub import CubNode, CubTree, canonical_bytes, digest, fnv1a64


def _node(
    name: str = "transition_0_0",
    clip: str = "mh.walk.ani",
    weight: float = 1.0,
    links: tuple[int, int, int, int] = (-1, -1, -1, -1),
) -> CubNode:
    return CubNode(name=name, clip=clip, weight=weight, links=links)


def _default_nodes() -> tuple[CubNode, ...]:
    return (_node(),)


def _tree(name: str = "012", nodes: tuple[CubNode, ...] | None = None) -> CubTree:
    return CubTree(name=name, nodes=_default_nodes() if nodes is None else nodes)


def test_canonical_is_little_endian() -> None:
    tree = _tree(name="A", nodes=())
    data = canonical_bytes(tree)
    assert data[:4] == (1).to_bytes(4, "little")
    assert data[4:5] == b"A"


def test_digest_is_deterministic() -> None:
    assert digest(_tree()) == digest(_tree())
    assert digest(_tree()) == fnv1a64(canonical_bytes(_tree()))


def test_digest_tracks_structure() -> None:
    base = _tree()
    assert digest(base) != digest(_tree(nodes=(_node(clip="mh.run.ani"),)))
    assert digest(base) != digest(_tree(nodes=(_node(links=(0, 1, 2, 3)),)))
    assert digest(base) != digest(_tree(name="other"))


def test_digest_distinguishes_node_order() -> None:
    a = _node(name="a")
    b = _node(name="b")
    assert digest(_tree(nodes=(a, b))) != digest(_tree(nodes=(b, a)))


def test_field_helpers() -> None:
    from dao_port.cub import _float, _int, _text
    from dao_port.gff4 import FieldValue

    text = FieldValue(label=0xFB8, label_tag=None, type=14, type_name="string",
                      is_list=False, value="transition_9_8\x00")
    assert _text(text) == "transition_9_8"
    number = FieldValue(label=0xFBA, label_tag=None, type=8, type_name="float32",
                        is_list=False, value=1.0)
    assert abs(_float(number) - 1.0) < 1e-9
    integer = FieldValue(label=0xFBE, label_tag=None, type=5, type_name="sint32",
                         is_list=False, value=-1)
    assert _int(integer, -1) == -1
