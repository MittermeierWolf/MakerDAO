"""Bind cutscene actor slots to creature templates and models.

``.cut`` actors are slots, not assets: the shipped files declare
``MASTER``/``OWNER``/``PLAYER``/``HENCHMAN n``/``Primary Camera`` (resolved by
the runtime from the party and scene state) plus occasional *named* actors such
as ``HENCH:gen00fl_dog``, whose template is the object tag after the colon.

Binding a slot means:

1. role slots need nothing from disk (``template`` is the placeholder
   ``tools_null``);
2. named slots resolve ``<tag>.utc``, read ``Appearance Data.Appearance_Type``
   and look the type up in ``apr_base.gda``;
3. the row gives a model base (``C_DOGa``) whose meshes are
   ``<model>_<n>.mmh`` (``_ll`` low-LOD variants resolved through
   :meth:`ResourceManager.resolve_variant`).
"""

from __future__ import annotations

import argparse
import json
import logging
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .appearance import Appearance, AppearanceTable
from .body_parts import GENDER_CODES, VariationTables, assemble_body
from .cut_area import OBJECT_TAG
from .cutscene import CutActor
from .gff3 import GFF3File

if TYPE_CHECKING:  # pragma: no cover - typing only
    from .resource_manager import ResourceManager

logger = logging.getLogger(__name__)

ROLE_NAMES = frozenset(
    {
        "MASTER",
        "OWNER",
        "PLAYER",
        "PRIMARY CAMERA",
        "CAMERA",
        "MASTER CAMERA",
    }
)
ROLE_PREFIXES = frozenset({"HENCH", "HENCHMAN", "PARTY", "STORAGE", "SUMMON"})
APPEARANCE_DATA = "Appearance Data"
APPEARANCE_TYPE = "Appearance_Type"
MESH_INDICES = range(4)


@dataclass(frozen=True)
class ActorBinding:
    """How one actor slot resolves against the installation."""

    tag: str
    role: str | None
    target: str | None
    template: str
    template_found: bool
    appearance: Appearance | None
    meshes: tuple[str, ...]
    reason: str
    parts: tuple[object, ...] = ()

    @property
    def bound(self) -> bool:
        return self.appearance is not None and bool(self.meshes)


def classify_actor(tag: str, template: str) -> tuple[str | None, str | None]:
    """Return ``(role, target_tag)`` for an actor slot tag."""
    stripped = tag.strip()
    if ":" in stripped:
        prefix, _, target = stripped.partition(":")
        return prefix.strip().upper() or None, target.strip() or None
    upper = stripped.upper()
    if upper in ROLE_NAMES or (upper.startswith("HENCHMAN") and upper[8:].strip().isdigit()):
        return upper, None
    if upper in ROLE_PREFIXES:
        return upper, None
    return None, stripped or None


def _appearance_gender(document: GFF3File) -> int:
    fields = getattr(document.root, "fields", {})
    data = fields.get(APPEARANCE_DATA)
    if data is None:
        return 0
    entry = getattr(data.value, "fields", {}).get("Gender")
    value = entry.value if entry is not None else None
    return value if isinstance(value, int) else 0


def _appearance_type(document: object) -> int | None:
    root = getattr(document, "root", None)
    fields = getattr(root, "fields", {})
    data = fields.get(APPEARANCE_DATA)
    if data is None:
        return None
    struct = data.value
    entry = getattr(struct, "fields", {}).get(APPEARANCE_TYPE)
    if entry is None:
        return None
    value = entry.value
    return value if isinstance(value, int) else None


def bind_actor(actor: CutActor, manager: ResourceManager,
               table: AppearanceTable,
               area_templates: dict[str, str] | None = None,
               variations: VariationTables | None = None) -> ActorBinding:
    role, target = classify_actor(actor.tag, actor.template)
    if role is not None and target is None:
        return ActorBinding(tag=actor.tag, role=role, target=None,
                            template=actor.template, template_found=False,
                            appearance=None, meshes=(), reason="role")

    template = target or actor.template
    if not template or template == "tools_null":
        return ActorBinding(tag=actor.tag, role=role, target=target,
                            template=template, template_found=False,
                            appearance=None, meshes=(), reason="no-template")

    utc_name = template.lower()
    if not utc_name.endswith(".utc"):
        utc_name = f"{utc_name}.utc"
    resolution = manager.resolve_variant(utc_name)
    if resolution.winner is None and area_templates and target:
        mapped = area_templates.get(target.lower())
        if mapped:
            template = mapped
            utc_name = mapped.lower()
            if not utc_name.endswith(".utc"):
                utc_name = f"{utc_name}.utc"
            resolution = manager.resolve_variant(utc_name)
    if resolution.winner is None:
        object_like = bool(target and OBJECT_TAG.match(target.lower()))
        return ActorBinding(tag=actor.tag, role=role, target=target,
                            template=template, template_found=False,
                            appearance=None, meshes=(),
                            reason="needs-area" if object_like else "scene")

    from .gff3 import GFF3Error, read_gff3_bytes

    try:
        document = read_gff3_bytes(manager.read_resolution(resolution))
    except GFF3Error:
        return ActorBinding(tag=actor.tag, role=role, target=target,
                            template=template, template_found=True,
                            appearance=None, meshes=(), reason="protected-template")
    type_id = _appearance_type(document)
    appearance = table.lookup(type_id) if type_id is not None else None
    if appearance is None:
        return ActorBinding(tag=actor.tag, role=role, target=target,
                            template=template, template_found=True,
                            appearance=None, meshes=(),
                            reason="unknown-appearance")

    if not appearance.model:
        parts: tuple[object, ...] = ()
        if variations is not None:
            gender = GENDER_CODES.get(_appearance_gender(document), "hm")
            parts = assemble_body(document, appearance, gender, manager, variations)
        return ActorBinding(tag=actor.tag, role=role, target=target,
                            template=template, template_found=True,
                            appearance=appearance, meshes=(), reason="part-model",
                            parts=parts)

    meshes: list[str] = []
    for index in MESH_INDICES:
        candidate = f"{appearance.model.lower()}_{index}.mmh"
        mesh = manager.resolve_variant(candidate, lod="low")
        if mesh.winner is not None:
            meshes.append(mesh.winner.name)
    reason = "bound" if meshes else "no-mesh"
    return ActorBinding(tag=actor.tag, role=role, target=target,
                        template=template, template_found=True,
                        appearance=appearance, meshes=tuple(meshes), reason=reason)


def bind_actors(actors: tuple[CutActor, ...], manager: ResourceManager,
                table: AppearanceTable,
                area_templates: dict[str, str] | None = None,
                variations: VariationTables | None = None) -> tuple[ActorBinding, ...]:
    return tuple(bind_actor(actor, manager, table, area_templates, variations)
                 for actor in actors)


_FNV_OFFSET = 1469598103934665603
_FNV_PRIME = 1099511628211


def _mix(digest: int, text: str) -> int:
    for byte in text.encode("utf-8", "replace"):
        digest ^= byte
        digest = (digest * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    digest ^= 0xFF
    return (digest * _FNV_PRIME) & 0xFFFFFFFFFFFFFFFF


def binding_digest(bindings: tuple[ActorBinding, ...]) -> int:
    """FNV-1a64 over tag/reason/model/mesh fields, matching the native tool."""
    digest = _FNV_OFFSET
    for binding in bindings:
        digest = _mix(digest, binding.tag)
        digest = _mix(digest, binding.reason)
        digest = _mix(digest, binding.appearance.model if binding.appearance else "")
        digest = _mix(digest, str(len(binding.meshes)))
        for mesh in binding.meshes:
            digest = _mix(digest, mesh.lower())
        digest = _mix(digest, str(len(binding.parts)))
        for part in binding.parts:
            digest = _mix(digest, part.item)
            digest = _mix(digest, part.table)
            digest = _mix(digest, part.variation.slot)
            digest = _mix(digest, part.variation.code)
            digest = _mix(digest, part.variation.suffix)
            digest = _mix(digest, str(len(part.meshes)))
            for mesh in part.meshes:
                digest = _mix(digest, mesh.lower())
    return digest


def area_template_map(objects: object) -> dict[str, str]:
    """Map ``object tag -> template resref`` for creatures/placeables."""
    mapping: dict[str, str] = {}
    for item in getattr(objects, "objects", ()):  # AreaObjects.objects
        tag = getattr(item, "tag", None)
        template = getattr(item, "template_resref", None)
        if tag and template:
            mapping[tag.lower()] = template
    return mapping


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="install root")
    parser.add_argument("cut", help=".cut resource name")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    from .cutscene import read_cut_bytes
    from .resource_manager import ResourceManager

    manager = ResourceManager(args.root, use_cache=True)
    scene = read_cut_bytes(manager.read_resolution(manager.resolve(args.cut)))
    bindings = bind_actors(scene.actors, manager, AppearanceTable(manager))
    if args.json:
        print(json.dumps([binding.__dict__ for binding in bindings], default=str, indent=2))
        return 0
    for binding in bindings:
        model = binding.appearance.model if binding.appearance else "-"
        print(f"{binding.tag:28} {binding.reason:18} {model:12} {len(binding.meshes)} meshes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
