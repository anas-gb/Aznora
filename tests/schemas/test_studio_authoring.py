"""Tests for schema-gated Studio authoring operations."""

from __future__ import annotations

import json
from pathlib import Path
import shutil

import pytest

from tools.studio.authoring import AuthoringError, ProjectAuthoring
from tools.validator.semantic import validate_project

REPO_ROOT = Path(__file__).resolve().parents[2]


def _project_copy(tmp_path: Path) -> Path:
    destination = tmp_path / "project"
    shutil.copytree(REPO_ROOT / "samples/horizon_slice", destination)
    return destination


def test_studio_lists_documents_and_saves_valid_edits(tmp_path: Path) -> None:
    project_dir = _project_copy(tmp_path)
    authoring = ProjectAuthoring(project_dir)

    documents = authoring.list_documents()
    assert "project.json" in documents
    assert "characters/kaito_ren.json" in documents

    authoring.set_value("project.json", "/name", "Horizon Studio Test")

    updated = json.loads((project_dir / "project.json").read_text(encoding="utf-8"))
    assert updated["name"] == "Horizon Studio Test"
    assert validate_project(project_dir).ok


def test_studio_rejects_schema_invalid_and_escaping_edits_atomically(tmp_path: Path) -> None:
    project_dir = _project_copy(tmp_path)
    authoring = ProjectAuthoring(project_dir)
    target = project_dir / "project.json"
    original = target.read_bytes()

    with pytest.raises(AuthoringError, match="violates"):
        authoring.set_value("project.json", "/style_mode", "imaginary")
    assert target.read_bytes() == original

    with pytest.raises(AuthoringError, match="normalized relative"):
        authoring.set_value("../outside.json", "/name", "unsafe")
    assert target.read_bytes() == original


def test_studio_rejects_unregistered_documents(tmp_path: Path) -> None:
    project_dir = _project_copy(tmp_path)
    (project_dir / "unknown.json").write_text("{}", encoding="utf-8")
    with pytest.raises(AuthoringError, match="no project schema"):
        ProjectAuthoring(project_dir).set_value("unknown.json", "/name", "unsafe")


def test_studio_rejects_malformed_json_pointer_escape(tmp_path: Path) -> None:
    project_dir = _project_copy(tmp_path)
    with pytest.raises(AuthoringError, match="invalid JSON Pointer escape"):
        ProjectAuthoring(project_dir).set_value("project.json", "/name~2", "unsafe")
