"""Tests for deterministic project cooking and package verification."""

from __future__ import annotations

import json
from pathlib import Path
import shutil

import pytest

from tools.cooker.pak import PackError, cook_project, verify_pack
from tools.cooker.pak import FORMAT_VERSION, HEADER, MAGIC, _canonical_json

REPO_ROOT = Path(__file__).resolve().parents[2]


def test_cooker_is_deterministic_and_compiles_json_to_binary_entries(tmp_path: Path) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "metadata.json").write_text('{"z": 2, "a": [true, 1]}', encoding="utf-8")
    (source / "readme.txt").write_text("data", encoding="utf-8")
    first = tmp_path / "one.aznpak"
    second = tmp_path / "two.aznpak"

    manifest = cook_project(source, first)
    cook_project(source, second)

    assert first.read_bytes() == second.read_bytes()
    assert {entry["path"] for entry in manifest["entries"]} == {
        "metadata.aznobj",
        "readme.txt",
    }
    assert verify_pack(first) == manifest


def test_cooker_rejects_invalid_json_and_symbolic_links(tmp_path: Path) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "bad.json").write_text('{"unterminated":', encoding="utf-8")
    with pytest.raises(PackError, match="invalid JSON"):
        cook_project(source, tmp_path / "bad.aznpak")

    (source / "bad.json").unlink()
    outside = tmp_path / "outside.txt"
    outside.write_text("not part of project", encoding="utf-8")
    try:
        (source / "linked.txt").symlink_to(outside)
    except OSError:
        pytest.skip("symbolic links are unavailable")
    with pytest.raises(PackError, match="symbolic links"):
        cook_project(source, tmp_path / "linked.aznpak")


def test_verifier_rejects_payload_corruption(tmp_path: Path) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "data.txt").write_text("integrity", encoding="utf-8")
    pack = tmp_path / "game.aznpak"
    manifest = cook_project(source, pack)
    raw = bytearray(pack.read_bytes())
    entry_offset = 28 + len(
        json.dumps(manifest, ensure_ascii=False, allow_nan=False, sort_keys=True, separators=(",", ":")).encode("utf-8")
    ) + manifest["entries"][0]["offset"]
    raw[entry_offset] ^= 0x01
    pack.write_bytes(raw)

    with pytest.raises(PackError, match="checksum mismatch"):
        verify_pack(pack)


@pytest.mark.parametrize(
    "unsafe_path",
    ["/absolute/file", "../escape", "a/../escape", "a//b", "C:/windows/file"],
)
def test_verifier_rejects_cross_platform_unsafe_entry_paths(tmp_path: Path, unsafe_path: str) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "data.txt").write_text("content", encoding="utf-8")
    pack = tmp_path / "safe.aznpak"
    manifest = cook_project(source, pack)
    manifest["entries"][0]["path"] = unsafe_path
    payload = b"content"
    manifest_bytes = _canonical_json(manifest)
    pack.write_bytes(
        HEADER.pack(MAGIC, FORMAT_VERSION, len(manifest_bytes), len(payload))
        + manifest_bytes
        + payload
    )
    with pytest.raises(PackError, match="invalid path"):
        verify_pack(pack)


def test_cooker_rejects_invalid_complete_project_before_packaging(tmp_path: Path) -> None:
    project = REPO_ROOT / "samples/horizon_slice"
    invalid_project = tmp_path / "invalid"
    shutil.copytree(project, invalid_project)
    project_manifest = json.loads((invalid_project / "project.json").read_text(encoding="utf-8"))
    project_manifest["name"] = ""
    (invalid_project / "project.json").write_text(json.dumps(project_manifest), encoding="utf-8")

    with pytest.raises(PackError, match="project validation failed"):
        cook_project(invalid_project, tmp_path / "invalid.aznpak")


def test_cooker_rejects_non_portable_source_names(tmp_path: Path) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "bad:name.txt").write_text("content", encoding="utf-8")

    with pytest.raises(PackError, match="non-portable package path"):
        cook_project(source, tmp_path / "invalid.aznpak")
