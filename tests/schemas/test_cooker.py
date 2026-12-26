"""Tests for deterministic project cooking and package verification."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from tools.cooker.pak import PackError, cook_project, verify_pack


def test_cooker_is_deterministic_and_compiles_json_to_binary_entries(tmp_path: Path) -> None:
    source = tmp_path / "project"
    source.mkdir()
    (source / "project.json").write_text('{"z": 2, "a": [true, 1]}', encoding="utf-8")
    (source / "readme.txt").write_text("data", encoding="utf-8")
    first = tmp_path / "one.aznpak"
    second = tmp_path / "two.aznpak"

    manifest = cook_project(source, first)
    cook_project(source, second)

    assert first.read_bytes() == second.read_bytes()
    assert {entry["path"] for entry in manifest["entries"]} == {
        "project.aznobj",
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
