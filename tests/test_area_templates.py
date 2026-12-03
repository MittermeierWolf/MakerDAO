from pathlib import Path

import pytest

from dao_port.area_templates import (
    AreaTemplateError,
    read_area_template,
    read_area_template_bytes,
    summary,
    template_digest,
)
from gff3_builder import INT, LOCSTRING, RESREF, STRING, build_gff3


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
