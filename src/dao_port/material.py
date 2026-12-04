"""Read Dragon Age: Origins material objects (``.mao``).

A ``.mao`` is an XML document produced by the Material Editor. It names the
shader (``<Material Name=...>``), a default semantic, texture bindings
(``<Texture Name=... ResName=...>``) and scalar/vector parameters. The reader
parses the document into a small projection and returns the texture ``ResName``
values unchanged, so the caller resolves them through the resource index.

The digest is an FNV-1a 64 over the material name, the shader names, the
default semantics, the texture bindings and the parameters, in document order,
so the Python oracle and the native core can be compared exactly.
"""

from __future__ import annotations

import argparse
import json
import struct
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

# Elements that carry a scalar/vector parameter value.
PARAM_TAGS = ("Float", "Int", "Vector2f", "Vector3f", "Vector4f", "Matrix4x4f",
              "Vector4fArray", "Bool")


class MaterialError(ValueError):
    """Raised when a ``.mao`` payload is not a readable material object."""


@dataclass(frozen=True)
class MaterialTexture:
    name: str
    resname: str

    def to_dict(self) -> dict[str, str]:
        return {"name": self.name, "resname": self.resname}


@dataclass(frozen=True)
class MaterialParam:
    tag: str
    name: str
    value: str

    def to_dict(self) -> dict[str, str]:
        return {"tag": self.tag, "name": self.name, "value": self.value}


@dataclass(frozen=True)
class Material:
    name: str
    materials: tuple[str, ...]  # <Material Name=...>
    semantics: tuple[str, ...]  # <DefaultSemantic Name=...>
    textures: tuple[MaterialTexture, ...]  # <Texture Name=... ResName=...>
    params: tuple[MaterialParam, ...]
    digest: int

    def texture(self, name: str) -> str | None:
        """ResName of the first texture binding with ``name`` (case-sensitive)."""
        for texture in self.textures:
            if texture.name == name:
                return texture.resname
        return None

    def diffuse_resname(self) -> str | None:
        return self.texture("mml_tDiffuse")

    def to_dict(self) -> dict[str, object]:
        return {
            "name": self.name,
            "materials": list(self.materials),
            "semantics": list(self.semantics),
            "textures": [texture.to_dict() for texture in self.textures],
            "params": [param.to_dict() for param in self.params],
            "digest": f"{self.digest:016x}",
        }


def _text_of(element: ET.Element, attribute: str) -> str:
    value = element.get(attribute)
    return value if value is not None else ""


def _fnv1a64_update(digest: int, payload: bytes) -> int:
    for byte in payload:
        digest ^= byte
        digest = (digest * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return digest


def _digest_text(digest: int, text: str) -> int:
    encoded = text.encode("utf-8")
    digest = _fnv1a64_update(digest, struct.pack("<I", len(encoded)))
    return _fnv1a64_update(digest, encoded)


def _compute_digest(material: Material) -> int:
    digest = 0xCBF29CE484222325
    digest = _digest_text(digest, material.name)
    digest = _fnv1a64_update(digest, struct.pack("<I", len(material.materials)))
    for name in material.materials:
        digest = _digest_text(digest, name)
    digest = _fnv1a64_update(digest, struct.pack("<I", len(material.semantics)))
    for name in material.semantics:
        digest = _digest_text(digest, name)
    digest = _fnv1a64_update(digest, struct.pack("<I", len(material.textures)))
    for texture in material.textures:
        digest = _digest_text(digest, texture.name)
        digest = _digest_text(digest, texture.resname)
    digest = _fnv1a64_update(digest, struct.pack("<I", len(material.params)))
    for param in material.params:
        digest = _digest_text(digest, param.tag)
        digest = _digest_text(digest, param.name)
        digest = _digest_text(digest, param.value)
    return digest


def read_mao_bytes(data: bytes) -> Material:
    """Read one in-memory ``.mao`` payload."""
    try:
        root = ET.fromstring(data)
    except ET.ParseError as error:
        raise MaterialError(f"not a readable MAO payload: {error}") from error
    if root.tag != "MaterialObject":
        raise MaterialError(f"not a MAO payload: root element is {root.tag!r}")

    name = root.get("Name", "")
    materials: list[str] = []
    semantics: list[str] = []
    textures: list[MaterialTexture] = []
    params: list[MaterialParam] = []
    for child in root:
        tag = child.tag
        if tag == "Material":
            materials.append(_text_of(child, "Name"))
        elif tag == "DefaultSemantic":
            semantics.append(_text_of(child, "Name"))
        elif tag == "Texture":
            textures.append(
                MaterialTexture(name=_text_of(child, "Name"), resname=_text_of(child, "ResName"))
            )
        elif tag in PARAM_TAGS:
            params.append(
                MaterialParam(tag=tag, name=_text_of(child, "Name"), value=_text_of(child, "value"))
            )

    material = Material(
        name=name,
        materials=tuple(materials),
        semantics=tuple(semantics),
        textures=tuple(textures),
        params=tuple(params),
        digest=0,
    )
    digest = _compute_digest(material)
    return Material(
        name=name,
        materials=tuple(materials),
        semantics=tuple(semantics),
        textures=tuple(textures),
        params=tuple(params),
        digest=digest,
    )


def read_mao(path: str | Path) -> Material:
    return read_mao_bytes(Path(path).read_bytes())


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Read a MAO material payload")
    parser.add_argument("path", type=Path, help="path to a .mao file")
    parser.add_argument("--pretty", action="store_true", help="indent JSON output")
    args = parser.parse_args(argv)
    material = read_mao(args.path)
    indent = 2 if args.pretty else None
    print(json.dumps(material.to_dict(), indent=indent, sort_keys=False))
    return 0


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())
