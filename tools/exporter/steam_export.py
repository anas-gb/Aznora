"""Generate reviewable SteamPipe and AI disclosure artifacts without network access."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
from typing import Any

from tools.cooker.pak import verify_pack
from tools.validator.semantic import validate_project


class ExportDraftError(ValueError):
    """Raised when an export draft cannot be generated safely."""


def _vdf_quote(value: str) -> str:
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"').replace("\r", " ").replace("\n", " ") + '"'


def _provenance_summary(project_dir: Path) -> dict[str, Any]:
    summary: dict[str, Any] = {
        "documents_checked": 0,
        "by_author_type": {},
        "disclosure_categories": {},
    }
    for path in sorted(project_dir.rglob("*.json")):
        if any(part in {".git", ".venv", "__pycache__"} for part in path.relative_to(project_dir).parts):
            continue
        if path.is_symlink():
            raise ExportDraftError(f"symbolic links are not allowed in provenance scan: {path}")
        try:
            document = json.loads(path.read_text(encoding="utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise ExportDraftError(f"invalid JSON in provenance scan: {path}") from exc
        if not isinstance(document, dict) or not isinstance(document.get("provenance"), dict):
            continue
        provenance = document["provenance"]
        summary["documents_checked"] += 1
        author = provenance.get("author_type", "unknown")
        category = provenance.get("ai_disclosure_category", "none")
        summary["by_author_type"][author] = summary["by_author_type"].get(author, 0) + 1
        if category != "none":
            summary["disclosure_categories"][category] = (
                summary["disclosure_categories"].get(category, 0) + 1
            )
    return summary


def _atomic_write(path: Path, content: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=path.parent, prefix=f".{path.name}.", suffix=".tmp", delete=False
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(content)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, path)
    finally:
        if temporary_name and os.path.exists(temporary_name):
            os.unlink(temporary_name)


def _atomic_copy(source: Path, destination: Path) -> None:
    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=destination.parent, prefix=f".{destination.name}.", suffix=".tmp", delete=False
        ) as temporary:
            temporary_name = temporary.name
        shutil.copyfile(source, temporary_name)
        os.replace(temporary_name, destination)
    finally:
        if temporary_name and os.path.exists(temporary_name):
            os.unlink(temporary_name)


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def export_project(project_dir: Path, package_path: Path, output_dir: Path) -> dict[str, Any]:
    """Validate and stage a local package plus review-required disclosure/export drafts."""
    root = project_dir.resolve(strict=True)
    if not root.is_dir():
        raise ExportDraftError("project path must be a directory")
    validation = validate_project(root)
    if not validation.ok:
        errors = "; ".join(diagnostic.format_line() for diagnostic in validation.errors[:10])
        raise ExportDraftError(f"project validation failed: {errors}")

    project = json.loads((root / "project.json").read_text(encoding="utf-8"))
    entry_paths = project["entry_paths"]
    config_path = root / entry_paths["steam_export"]
    config = json.loads(config_path.read_text(encoding="utf-8"))
    pack = package_path.resolve(strict=True)
    if not pack.is_file():
        raise ExportDraftError("package path must identify a .aznpak file")
    package_manifest = verify_pack(pack)
    if config["steampipe"]["exclude_raw_authoring_json"] and any(
        entry["path"].lower().endswith(".json") for entry in package_manifest["entries"]
    ):
        raise ExportDraftError("package contains raw JSON authoring paths but export policy excludes them")

    output = Path(os.path.abspath(output_dir))
    if output.is_symlink():
        raise ExportDraftError("export output directory must not be a symbolic link")
    output.mkdir(parents=True, exist_ok=True)
    output = output.resolve(strict=True)
    content_dir = output / "content"
    if content_dir.is_symlink():
        raise ExportDraftError("content staging directory must not be a symbolic link")
    content_dir.mkdir(exist_ok=True)
    staged_package = content_dir / pack.name
    if staged_package.is_symlink():
        raise ExportDraftError("staged package path must not be a symbolic link")
    if pack != staged_package.resolve():
        _atomic_copy(pack, staged_package)

    steam_pipe = config["steampipe"]
    app_id = config["app_id"]
    windows_depot = steam_pipe["depot_windows_id"]
    linux_depot = steam_pipe["depot_linux_deck_id"]
    publish_ready = (
        app_id > 0
        and windows_depot > 0
        and linux_depot > 0
        and windows_depot != linux_depot
    )
    app_vdf = "\n".join(
        [
            '"AppBuild"',
            "{",
            f'    "AppID" {_vdf_quote(str(app_id))}',
            f'    "Desc" {_vdf_quote("Aznora generated export draft; review before upload")}',
            f'    "ContentRoot" {_vdf_quote(str(content_dir))}',
            f'    "BuildOutput" {_vdf_quote(str(output / "build_output"))}',
            '    "Depots"',
            "    {",
            f'        {_vdf_quote(str(windows_depot))} "depot_{windows_depot}.vdf"',
            f'        {_vdf_quote(str(linux_depot))} "depot_{linux_depot}.vdf"',
            "    }",
            "}",
            "",
        ]
    )
    depot_vdf = "\n".join(
        [
            '"DepotBuildConfig"',
            "{",
            f'    "DepotID" {_vdf_quote(str(windows_depot))}',
            f'    "ContentRoot" {_vdf_quote(str(content_dir))}',
            '    "FileMapping" { "LocalPath" "*" "DepotPath" "." "recursive" "1" }',
            "}",
            "",
        ]
    )
    _atomic_write(output / f"app_build_{app_id}.vdf", app_vdf.encode("utf-8"))
    _atomic_write(output / f"depot_{windows_depot}.vdf", depot_vdf.encode("utf-8"))
    _atomic_write(output / f"depot_{linux_depot}.vdf", depot_vdf.replace(
        f'"DepotID" "{windows_depot}"', f'"DepotID" "{linux_depot}"'
    ).encode("utf-8"))

    summary = _provenance_summary(root)
    ai_config = config["ai_disclosure"]
    draft_lines = [
        f"# AI Content Disclosure Draft — {config['product_title']}",
        "",
        "This is an automatically assembled draft, not a completed store disclosure.",
        "Human review is required before publication. Confirm every statement against the shipped build.",
        "",
        f"- Project: `{project['id']}`",
        f"- Provenance documents scanned: {summary['documents_checked']}",
        f"- Author types: `{json.dumps(summary['by_author_type'], sort_keys=True)}`",
        f"- Recorded disclosure categories: `{json.dumps(summary['disclosure_categories'], sort_keys=True)}`",
        f"- Includes pre-generated content (configured): `{ai_config['includes_pre_generated_content']}`",
        f"- Includes live-generated content (configured): `{ai_config['includes_live_generated_content']}`",
        "",
        "## Required human review",
        "",
        "- Verify actual AI-generated content in the shipped application and store materials.",
        "- Distinguish pre-generated assets from content generated during gameplay.",
        "- Confirm all required disclosures and platform policies for the release build.",
        "- This tool does not contact Steamworks or submit/store any disclosure.",
        "",
    ]
    _atomic_write(output / "ai_disclosure_draft.md", "\n".join(draft_lines).encode("utf-8"))

    manifest = {
        "project_id": project["id"],
        "product_title": config["product_title"],
        "app_id": app_id,
        "branch": steam_pipe["branch"],
        "publish_ready": publish_ready,
        "human_review_required": True,
        "steamworks_sdk_integrated": False,
        "hub_service_integrated": False,
        "package": str(staged_package.relative_to(output).as_posix()),
        "package_sha256": _sha256_file(staged_package),
        "package_entries": len(package_manifest["entries"]),
        "store_capture_cameras": config["store_capture_cameras"],
        "compliance_policy": config["compliance_policy"],
        "provenance_summary": summary,
    }
    _atomic_write(
        output / "steam_export_draft.json",
        (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode("utf-8"),
    )
    return manifest
