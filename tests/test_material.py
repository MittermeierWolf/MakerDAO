import pytest

from dao_port.material import MaterialError, read_mao_bytes

SAMPLE = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<!-- Exported by Material Editor --><MaterialObject Name="PLC_DwarfCrown">
\t<Material Name="Prop.mat"></Material>
\t<DefaultSemantic Name="Default"></DefaultSemantic>
\t<Texture Name="mml_tDiffuse" ResName="pn_crown_01d.dds"></Texture>
\t<Texture Name="mml_tNormalMap" ResName="pn_crown_01n.dds"></Texture>
\t<Float Name="mml_fSpecularReflectionMult" value="0.50"></Float>
</MaterialObject>
"""


def test_reads_material_object() -> None:
    material = read_mao_bytes(SAMPLE.encode("utf-8"))
    assert material.name == "PLC_DwarfCrown"
    assert material.materials == ("Prop.mat",)
    assert material.semantics == ("Default",)
    assert [(t.name, t.resname) for t in material.textures] == [
        ("mml_tDiffuse", "pn_crown_01d.dds"),
        ("mml_tNormalMap", "pn_crown_01n.dds"),
    ]
    assert [(p.tag, p.name, p.value) for p in material.params] == [
        ("Float", "mml_fSpecularReflectionMult", "0.50"),
    ]
    assert material.diffuse_resname() == "pn_crown_01d.dds"
    assert material.texture("mml_tNormalMap") == "pn_crown_01n.dds"
    assert material.texture("missing") is None
    assert isinstance(material.digest, int)


def test_digest_is_deterministic() -> None:
    first = read_mao_bytes(SAMPLE.encode("utf-8"))
    second = read_mao_bytes(SAMPLE.encode("utf-8"))
    assert first.digest == second.digest


def test_rejects_non_material() -> None:
    with pytest.raises(MaterialError, match="not a MAO payload"):
        read_mao_bytes(b"<NotAMaterial Name='x'></NotAMaterial>")


def test_rejects_malformed_xml() -> None:
    with pytest.raises(MaterialError, match="not a readable MAO payload"):
        read_mao_bytes(b"<MaterialObject Name='x'><unclosed></MaterialObject>")
