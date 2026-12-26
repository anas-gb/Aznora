"""Tests for offline Steam export and AI disclosure draft generation."""

from __future__ import annotations

import json
from pathlib import Path

from tools.cooker.pak import cook_project
from tools.exporter.steam_export import export_project

REPO_ROOT = Path(__file__).resolve().parents[2]
SAMPLE_PROJECT = REPO_ROOT / "samples/horizon_slice"


def test_exporter_stages_verified_package_and_requires_human_review(tmp_path: Path) -> None:
    package = tmp_path / "game.aznpak"
    cook_project(SAMPLE_PROJECT, package)

    output = tmp_path / "steam-draft"
    manifest = export_project(SAMPLE_PROJECT, package, output)

    assert manifest["publish_ready"] is False
    assert manifest["human_review_required"] is True
    assert manifest["steamworks_sdk_integrated"] is False
    assert (output / manifest["package"]).is_file()
    assert (output / "app_build_0.vdf").is_file()
    assert "human review" in (output / "ai_disclosure_draft.md").read_text(encoding="utf-8").lower()
    assert manifest["provenance_summary"]["disclosure_categories"]["pre_generated_data"] > 0
    saved_manifest = json.loads((output / "steam_export_draft.json").read_text(encoding="utf-8"))
    assert saved_manifest == manifest
