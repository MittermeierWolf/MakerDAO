from pathlib import Path

import pytest
from gff3_builder import INT, LIST, LOCSTRING, RESREF, STRING, build_gff3

from dao_port.area_objects import AreaObject, AreaObjects
from dao_port.area_templates import (
    AreaTemplateError,
    read_area_template,
    read_area_template_bytes,
    resolve_area_object_templates,
    resolve_template_references,
    summary,
    template_digest,
)
from dao_port.resource_index import ResourceCandidate
from dao_port.resource_manager import ResourceManager


def _utc_payload() -> bytes:
    return build_gff3(
        "UTC",
        "V3.2",
        {
            "type_id": 0xFFFFFFFF,
            "fields": [
                ("TemplateResRef", RESREF, "sample_creature"),
                ("Tag", STRING, "sample_tag"),
                ("LocName", LOCSTRING, {"string_ref": 1234, "strings": {}}),
                ("Description", LOCSTRING, {"string_ref": 5678, "strings": {0: "Inline"}}),
                ("DialogResRef", RESREF, "sample_dialog"),
                ("EventScript", RESREF, "creature_core"),
                ("Race", INT, 11),
            ],
        },
    )


def test_extracts_common_identity_and_locstrings() -> None:
    template = read_area_template_bytes(_utc_payload(), Path("sample.utc"), "sample.utc")

    assert template.file_type == "UTC"
    assert template.version == "V3.2"
    assert template.template_resref == "sample_creature"
    assert template.tag == "sample_tag"
    assert template.loc_name == {"total_size": 0, "string_ref": 1234, "strings": {}}
    assert template.description == {
        "total_size": 14,
        "string_ref": 5678,
        "strings": {0: "Inline"},
    }
    assert template.dialog_resref == "sample_dialog"
    assert template.event_script == "creature_core"
    assert template.conversation is None
    assert template.root.get("Race") == 11
    assert template.group_id is None
    assert template.team_id is None


def test_template_group_and_team_ids() -> None:
    payload = build_gff3(
        "UTC",
        "V3.2",
        {
            "type_id": 0xFFFFFFFF,
            "fields": [
                ("TemplateResRef", RESREF, "sample_creature"),
                ("GroupId", INT, 3),
                ("TeamId", INT, -1),
            ],
        },
    )
    template = read_area_template_bytes(payload, resource_name="grouped.utc")
    assert template.group_id == 3
    assert template.team_id == -1
    assert template.health == 1
    assert template.max_health == 1


def test_creature_template_health_from_property_list() -> None:
    default_payload = build_gff3(
        "UTC",
        "V3.2",
        {
            "type_id": 0xFFFFFFFF,
            "fields": [
                ("TemplateResRef", RESREF, "plain_creature"),
                (
                    "PropertyList",
                    LIST,
                    [
                        {
                            "fields": [
                                ("Index", INT, 7),
                            ]
                        }
                    ],
                ),
            ],
        },
    )
    default_template = read_area_template_bytes(default_payload, resource_name="plain.utc")
    assert default_template.health == 1
    assert default_template.max_health == 1

    explicit_payload = build_gff3(
        "UTC",
        "V3.2",
        {
            "type_id": 0xFFFFFFFF,
            "fields": [
                ("TemplateResRef", RESREF, "tough_creature"),
                (
                    "PropertyList",
                    LIST,
                    [
                        {
                            "fields": [
                                ("Index", INT, 7),
                                ("Base", INT, 20),
                                ("Current", INT, 20),
                            ]
                        }
                    ],
                ),
            ],
        },
    )
    explicit_template = read_area_template_bytes(explicit_payload, resource_name="tough.utc")
    assert explicit_template.health == 20
    assert explicit_template.max_health == 20


def test_template_digest_and_summary_cover_the_tree() -> None:
    template = read_area_template_bytes(_utc_payload(), resource_name="sample.utc")
    payload = summary(template)

    assert payload["resource_name"] == "sample.utc"
    assert payload["file_type"] == "UTC"
    assert payload["version"] == "V3.2"
    assert payload["struct_count"] == 1
    assert payload["top_level_fields"] == [
        "TemplateResRef",
        "Tag",
        "LocName",
        "Description",
        "DialogResRef",
        "EventScript",
        "Race",
    ]
    assert payload["digest"] == f"{template_digest(template):016x}"

    minimal = read_area_template_bytes(
        build_gff3(
            "UTC",
            "V3.2",
            {
                "type_id": 0xFFFFFFFF,
                "fields": [
                    ("TemplateResRef", RESREF, "sample_creature"),
                    ("Tag", STRING, "sample_tag"),
                    ("LocName", LOCSTRING, {"string_ref": 1234, "strings": {}}),
                ],
            },
        ),
        resource_name="sample.utc",
    )
    assert template_digest(minimal) == 0xBFCAF05AA82C2FF0


def test_rejects_mismatched_extension_and_gff_type() -> None:
    with pytest.raises(AreaTemplateError, match="type mismatch"):
        read_area_template_bytes(_utc_payload(), resource_name="wrong.utp")

    payload = build_gff3("ARE", "V3.2", {"type_id": 0xFFFFFFFF, "fields": []})
    with pytest.raises(AreaTemplateError, match="unsupported area template type"):
        read_area_template_bytes(payload)


def test_reads_loose_template(tmp_path: Path) -> None:
    path = tmp_path / "sample.utc"
    path.write_bytes(_utc_payload())

    template = read_area_template(path)

    assert template.source == path
    assert template.resource_name == "sample.utc"
    assert template.template_resref == "sample_creature"


def test_binds_supported_kinds_and_reports_unknown_or_missing_refs(tmp_path: Path) -> None:
    area = AreaObjects(
        path=None,
        tag=None,
        layout=None,
        music_preset=None,
        reverb_preset=None,
        no_teleport=None,
        north=None,
        objects=(
            AreaObject("creature", "not_installed", None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)),
            AreaObject("creature", "not_installed", None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)),
            AreaObject("trigger", None, None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)),
            AreaObject("waypoint", "not_a_template", None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 0.0)),
        ),
    )
    manager = ResourceManager(tmp_path, index={})

    result = resolve_area_object_templates(area, manager)
    payload = result.to_dict()

    assert [binding.status for binding in result.bindings] == [
        "not_found",
        "not_found",
        "missing_resref",
        "unsupported_kind",
    ]
    assert result.bindings[0].resource_name == "not_installed.utc"
    assert result.bindings[1].object_index == 1
    assert payload["counts"] == {
        "missing_resref": 1,
        "not_found": 2,
        "unsupported_kind": 1,
    }
    assert payload["templates"] == []


def _candidate(name: str, version: str = "V2.0") -> ResourceCandidate:
    return ResourceCandidate(
        name=name,
        container="packages/core/data/test.erf",
        version=version,
        offset=0,
        stored_bytes=1,
        unpacked_bytes=None,
        layer="packages",
        precedence=100,
        content_uid=None,
        manifest_priority=None,
        content_enabled=None,
        language=None,
        content_module=None,
        extends_module=None,
    )


def test_resolves_present_template_references(tmp_path: Path) -> None:
    template = read_area_template_bytes(_utc_payload(), resource_name="sample.utc")
    manager = ResourceManager(
        tmp_path,
        index={
            "sample_dialog.dlg": [_candidate("sample_dialog.dlg")],
            "creature_core.ncs": [_candidate("creature_core.ncs")],
        },
    )

    references = {
        reference.field: reference
        for reference in resolve_template_references(manager, template)
    }

    assert set(references) == {"dialog_resref", "event_script"}
    assert references["dialog_resref"].status == "resolved"
    assert references["dialog_resref"].resource_name == "sample_dialog.dlg"
    assert references["dialog_resref"].extension == ".dlg"
    assert references["event_script"].status == "resolved"
    assert references["event_script"].resource_name == "creature_core.ncs"
    assert references["event_script"].extension == ".ncs"


def test_reports_missing_and_protected_template_references(tmp_path: Path) -> None:
    template = read_area_template_bytes(_utc_payload(), resource_name="sample.utc")
    manager = ResourceManager(
        tmp_path,
        index={
            "sample_dialog.dlg": [_candidate("sample_dialog.dlg", "V2.2")],
        },
    )

    references = {
        reference.field: reference
        for reference in resolve_template_references(manager, template)
    }

    assert references["dialog_resref"].status == "protected_v22"
    assert references["event_script"].status == "not_found"
    assert references["event_script"].resource_name == "creature_core.ncs"
