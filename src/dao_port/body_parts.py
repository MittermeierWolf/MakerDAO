"""Assemble humanoid bodies from equipped items.

Humanoid ``Appearance`` rows have no single model: the body is a base plus one
mesh per equipped armour piece. Each item template (``.uti``) names a
``ModelVariation`` integer; the fitting variation table (``clothing_variation``,
``boots_light_variation`` …) turns that integer into ``(slot, code, suffix)``,
and the part mesh is ``<gender>_<slot>_<code><suffix>_<n>.mmh``.

Observed on the retail install:

* clothing variation 14 = ``Robe, Chantry`` → ``rob``/``cha``/``a`` →
  ``hf_rob_chaa_{0,2,3}.mmh``;
* boots light variation 9 → ``boo``/``lgt``/``a`` → ``hf_boo_lgta_{0,2,3}.mmh``.

The table is chosen from the item tag (``gen_im_arm_bot_lgt_ltr`` → family
``boots``, quality ``lgt``); the quality word is tried first and the other
qualities of the same family after it, so one odd tag cannot sink the actor.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass
from typing import TYPE_CHECKING

from .gff3 import GFF3Error, GFF3File, read_gff3_bytes
from .gff4 import GFF4Error, Struct, read_gff4_bytes

if TYPE_CHECKING:  # pragma: no cover - typing only
    from .resource_manager import ResourceManager

logger = logging.getLogger(__name__)

ROW_LIST_FIELD = 10003
ROW_ID_FIELD = 10005
ROW_SLOT_FIELD = 10007
ROW_CODE_FIELD = 10008
ROW_SUFFIX_FIELD = 10009

PART_SLOTS = ("arm", "boo", "cth", "glv", "hed", "hlh", "hlf", "har", "rob", "hlm", "brd")
SLOT_FAMILY = {"bot": "boots", "glv": "gloves", "chs": "armor", "cht": "armor",
               "hlm": "helmet", "hel": "helmet"}
QUALITY_WORDS = {"lgt": "light", "med": "medium", "hvy": "heavy", "mas": "massive"}
QUALITY_ORDER = ("light", "medium", "heavy", "massive", "mage")
MESH_VARIANTS = (0, 2, 3)
# A worn piece hides the nude parts of the slots it covers: a robe wraps arms,
# gloves and boots, so drawing the nude arm underneath makes it clip through.
SLOT_COVERAGE = {"rob": {"arm", "glv", "boo"}, "arm": {"arm"}, "cth": {"arm", "glv"}}
GENDER_CODES = {1: "hm", 2: "hf", 0: "hm"}


class BodyPartsError(ValueError):
    """Raised when a variation table cannot be read."""


@dataclass(frozen=True)
class Variation:
    """One variation-table row: how a model variation is spelled on disk."""

    variation_id: int
    label: str
    slot: str
    code: str
    suffix: str

    def mesh_base(self, gender: str) -> str:
        return f"{gender}_{self.slot}_{self.code}{self.suffix}"

    def mesh_names(self, gender: str) -> tuple[str, ...]:
        base = self.mesh_base(gender)
        return tuple(f"{base}_{index}.mmh" for index in MESH_VARIANTS)


@dataclass(frozen=True)
class Part:
    """One resolved body part of an actor."""

    item: str
    table: str
    variation: Variation
    meshes: tuple[str, ...]

    @property
    def resolved(self) -> bool:
        return bool(self.meshes)


def _value(row: Struct, field_id: int) -> object:
    field = row.get(field_id)
    return getattr(field, "value", field)


def _clean(text: str) -> str:
    return text.rstrip("\x00").strip()


def read_variation_bytes(data: bytes) -> dict[int, Variation]:
    try:
        document = read_gff4_bytes(data)
    except GFF4Error as error:
        raise BodyPartsError(str(error)) from error
    rows = document.top_level.get(ROW_LIST_FIELD)
    if rows is None or not isinstance(rows.value, list):
        raise BodyPartsError("variation table has no row list")
    table: dict[int, Variation] = {}
    for row in rows.value:
        variation_id = _value(row, ROW_ID_FIELD)
        if not isinstance(variation_id, int):
            continue
        table[variation_id] = Variation(
            variation_id=variation_id,
            label=_clean(str(_value(row, 10006) or "")),
            slot=_clean(str(_value(row, ROW_SLOT_FIELD) or "")),
            code=_clean(str(_value(row, ROW_CODE_FIELD) or "")),
            suffix=_clean(str(_value(row, ROW_SUFFIX_FIELD) or "")),
        )
    return table


class VariationTables:
    """Lazy cache of ``*_variation.gda`` tables."""

    def __init__(self, manager: ResourceManager) -> None:
        self.manager = manager
        self._tables: dict[str, dict[int, Variation]] = {}

    def table(self, name: str) -> dict[int, Variation]:
        if name not in self._tables:
            resolution = self.manager.resolve(name)
            if resolution.winner is None:
                raise BodyPartsError(f"{name!r} was not found")
            self._tables[name] = read_variation_bytes(
                self.manager.read_resolution(resolution)
            )
        return self._tables[name]


def table_candidates(item_tag: str) -> tuple[str, ...]:
    """Variation tables to try for an item template tag, best guess first."""
    parts = item_tag.lower().split("_")
    if len(parts) < 4:
        return ()
    kind = parts[2]
    if kind == "cth":
        return ("clothing_variation.gda",)
    if kind != "arm":
        return ()
    family = SLOT_FAMILY.get(parts[3])
    if family is None:
        return ()
    quality = QUALITY_WORDS.get(parts[4]) if len(parts) > 4 else None
    ordered = [f"{family}_{quality}_variation.gda"] if quality else []
    for word in QUALITY_ORDER:
        candidate = f"{family}_{word}_variation.gda"
        if candidate not in ordered:
            ordered.append(candidate)
    return tuple(ordered)


def item_variation(document: GFF3File) -> tuple[int, int] | None:
    """``(base_item, model_variation)`` from an item template."""
    base_item = document.root.get("BaseItem")
    variation = document.root.get("ModelVariation")
    if not isinstance(base_item, int) or not isinstance(variation, int):
        return None
    return base_item, variation


def decapitation_head(appearance: object) -> Variation | None:
    """``HED_DCPa`` → ``hed``/``dcp``/``a``.

    This is the *decapitation stump* (mesh ``hf_hed_dcp_0.msh``, submesh
    ``HF_HED_DCP_NeckM1``, material ``uh_hed_dcp``), not a living head: the
    appearance row points at the gore model used when the character is
    beheaded. Living heads are morph-built (``uh_*`` parts + ``.mor``).
    """
    head = str(getattr(appearance, "head", "") or "")
    if head.upper().startswith("HED_"):
        head = head[4:]
    if len(head) < 4:
        return None
    return Variation(variation_id=0, label="Head", slot="hed",
                     code=head[:-1].lower(), suffix=head[-1].lower())


HEAD_PREFIXES = {"human": "h", "elf": "e", "dwarf": "d", "qunari": "q"}


def body_prefix(appearance: object, gender: str) -> str:
    """Race and gender letter for body-part mesh names, e.g. ``ef`` for an elf woman.

    The ``.utc`` gender field only says male/female; the race comes from the
    appearance row. Using the gender alone (``hf``) gave an elf woman **human**
    clothing: the human collar tops out at z 1.567 while the elf head ends at 1.612,
    which is what made heads look like they had no neck.
    """

    race = HEAD_PREFIXES.get(str(getattr(appearance, "name", "")).strip().lower(), "h")
    return f"{race}{gender[-1]}"


def assemble_body(document: GFF3File, appearance: object, gender: str,
                  manager: ResourceManager,
                  tables: VariationTables) -> tuple[Part, ...]:
    """Equipment parts, plus the head and nude parts for uncovered slots."""
    prefix = body_prefix(appearance, gender)
    parts = list(assemble_equipment(document, prefix, manager, tables))
    covered = {part.variation.slot for part in parts if part.meshes}

    # Living head = face + eyes + lashes. Every ``.mop`` preset references
    # ``<race><gender>_uhm_basa_0``, ``_uem_basa_0`` and ``_ulm_basa_0``; only
    # the hair varies, so these three are fixed. ``10050`` / ``*_hed_dcp_*`` is
    # the decapitation stump and must NOT be part of a living head.
    parts.extend(_head_parts(appearance, gender, manager))

    try:
        naked = tables.table("naked_variation.gda")
    except BodyPartsError:
        naked = {}
    skipped = set(covered)
    for slot in covered:
        skipped |= SLOT_COVERAGE.get(slot, set())
    for variation in naked.values():
        if variation.slot in skipped:
            continue
        meshes = tuple(
            mesh.winner.name for mesh in
            (manager.resolve_variant(name, lod="low")
             for name in variation.mesh_names(prefix))
            if mesh.winner is not None
        )
        if meshes:
            parts.append(Part(item=f"naked:{variation.slot}",
                              table="naked_variation.gda", variation=variation,
                              meshes=meshes))
    return tuple(parts)


def _head_parts(appearance: object, gender: str, manager: ResourceManager) -> list[Part]:
    """Head base + face + eyes + lashes, or a pre-baked ``cn_hed_*`` head."""

    prefix = body_prefix(appearance, gender)
    head = str(getattr(appearance, "head", "") or "").strip().rstrip("\x00")
    if head.upper().startswith("HED_") and not head.upper().startswith("HED_DCP"):
        prebaked = f"cn_hed_{head[4:].lower()}_0.mmh"
        resolution = manager.resolve(prebaked)
        if resolution.winner is not None:
            variation = Variation(variation_id=0, label="Head", slot="hed", code="", suffix="")
            return [Part(item="head:prebaked", table="head", variation=variation,
                         meshes=(resolution.winner.name,))]
    wanted = [
        (f"{prefix}_uhm_basa_0.mmh", "head:face"),
        (f"{prefix}_uem_basa_0.mmh", "head:eyes"),
        (f"{prefix}_ulm_basa_0.mmh", "head:lashes"),
    ]
    parts: list[Part] = []
    for name, item in wanted:
        resolution = manager.resolve(name)
        if resolution.winner is None:
            continue
        variation = Variation(variation_id=0, label=item, slot="hed", code="", suffix="")
        parts.append(Part(item=item, table="head", variation=variation,
                          meshes=(resolution.winner.name,)))
    return parts


def assemble_equipment(document: GFF3File, gender: str, manager: ResourceManager,
                       tables: VariationTables) -> tuple[Part, ...]:
    """Resolve every equipped item to its body part meshes (best effort)."""
    parts: list[Part] = []
    equipment = document.root.fields.get("Equip_ItemList")
    if equipment is None or not isinstance(equipment.value, list):
        return ()
    for slot in equipment.value:
        template = slot.fields.get("TemplateResRef")
        item = _clean(str(template.value)) if template is not None else ""
        if not item:
            continue
        resolution = manager.resolve_variant(f"{item.lower()}.uti")
        if resolution.winner is None:
            continue
        try:
            item_document = read_gff3_bytes(manager.read_resolution(resolution))
        except GFF3Error:
            continue
        parsed = item_variation(item_document)
        if parsed is None:
            continue
        _, variation_id = parsed
        part = _resolve_part(item, variation_id, gender, manager, tables)
        if part is not None:
            parts.append(part)
    return tuple(parts)


def _resolve_part(item: str, variation_id: int, gender: str,
                  manager: ResourceManager, tables: VariationTables) -> Part | None:
    for table_name in table_candidates(item):
        try:
            table = tables.table(table_name)
        except BodyPartsError:
            continue
        variation = table.get(variation_id)
        if variation is None or not variation.slot:
            continue
        meshes = tuple(
            mesh.winner.name for mesh in
            (manager.resolve_variant(name, lod="low")
             for name in variation.mesh_names(gender))
            if mesh.winner is not None
        )
        if meshes:
            return Part(item=item, table=table_name, variation=variation, meshes=meshes)
    return None
