"""Deterministic, checksummed binary project pack format."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import struct
import tempfile
from typing import Any
import zlib

from tools.validator.semantic import validate_project

MAGIC = b"AZNPAK\x00\x01"
FORMAT_VERSION = 1
HEADER = struct.Struct(">8sIQQ")
MAX_FILES = 100_000
MAX_FILE_BYTES = 256 * 1024 * 1024
MAX_TOTAL_BYTES = 1024 * 1024 * 1024
MAX_MANIFEST_BYTES = 32 * 1024 * 1024
IGNORED_DIRECTORIES = {".git", ".venv", "__pycache__"}


class PackError(ValueError):
    """Raised when project content or an archive is invalid."""


def _canonical_json(value: Any) -> bytes:
    return json.dumps(
        value,
        ensure_ascii=False,
        allow_nan=False,
        sort_keys=True,
        separators=(",", ":"),
    ).encode("utf-8")


def _valid_pack_path(value: Any) -> bool:
    if not isinstance(value, str) or not value or "\\" in value:
        return False
    raw_parts = value.split("/")
    if any(part in ("", ".", "..") or ":" in part for part in raw_parts):
        return False
    path = PurePosixPath(value)
    return not path.is_absolute() and all(part not in ("", ".", "..") for part in path.parts)


def cook_project(project_dir: Path, output_path: Path) -> dict[str, Any]:
    """Cook a directory into an atomically-written, deterministic binary package."""
    root = project_dir.resolve(strict=True)
    if not root.is_dir():
        raise PackError("project path must be a directory")
    if (root / "project.json").is_file():
        validation = validate_project(root)
        if not validation.ok:
            details = "; ".join(
                diagnostic.format_line() for diagnostic in validation.errors[:10]
            )
            raise PackError(f"project validation failed before cooking: {details}")
    output = Path(os.path.abspath(output_path))
    if output.is_symlink():
        raise PackError("output path must not be a symbolic link")
    output.parent.mkdir(parents=True, exist_ok=True)
    output_parent = output.parent.resolve(strict=True)
    output = output_parent / output.name
    output_rel = None
    try:
        output_rel = output.relative_to(root).as_posix()
    except ValueError:
        pass

    source_entries: list[tuple[str, str, bytes, int]] = []
    total_source_bytes = 0
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root)
        if any(part in IGNORED_DIRECTORIES for part in relative.parts):
            continue
        if path.is_symlink():
            raise PackError(f"symbolic links are not supported: {relative.as_posix()}")
        if not path.is_file() or relative.as_posix() == output_rel:
            continue
        try:
            resolved = path.resolve(strict=True)
            resolved.relative_to(root)
        except (OSError, ValueError) as exc:
            raise PackError(f"project file escapes project root: {relative.as_posix()}") from exc
        raw = path.read_bytes()
        if len(raw) > MAX_FILE_BYTES:
            raise PackError(f"project file exceeds size limit: {relative.as_posix()}")
        total_source_bytes += len(raw)
        if total_source_bytes > MAX_TOTAL_BYTES:
            raise PackError("project exceeds total source size limit")

        relative_name = relative.as_posix()
        if path.suffix.lower() == ".json":
            try:
                cooked = zlib.compress(_canonical_json(json.loads(raw.decode("utf-8"))), level=9)
            except (UnicodeDecodeError, json.JSONDecodeError, ValueError) as exc:
                raise PackError(f"invalid JSON authoring file: {relative_name}") from exc
            packaged_name = str(PurePosixPath(relative_name).with_suffix(".aznobj"))
            encoding = "canonical-json+zlib"
        else:
            cooked = raw
            packaged_name = relative_name
            encoding = "raw"
        source_entries.append((packaged_name, relative_name, cooked, len(raw)))
        if len(source_entries) > MAX_FILES:
            raise PackError("project exceeds file count limit")

    if not source_entries:
        raise PackError("project contains no files to package")
    source_entries.sort(key=lambda entry: entry[0])
    canonical_names = [entry[0].casefold() for entry in source_entries]
    if len(set(canonical_names)) != len(source_entries):
        raise PackError("multiple source files map to the same portable cooked path")

    payload = bytearray()
    entries: list[dict[str, Any]] = []
    for packaged_name, source_name, data, source_size in source_entries:
        entries.append(
            {
                "path": packaged_name,
                "source_path": source_name,
                "offset": len(payload),
                "size": len(data),
                "source_size": source_size,
                "sha256": hashlib.sha256(data).hexdigest(),
                "encoding": "canonical-json+zlib" if source_name.lower().endswith(".json") else "raw",
            }
        )
        payload.extend(data)
        if len(payload) > MAX_TOTAL_BYTES:
            raise PackError("cooked project exceeds total package size limit")

    manifest = {"format_version": FORMAT_VERSION, "project": root.name, "entries": entries}
    manifest_bytes = _canonical_json(manifest)
    if len(manifest_bytes) > MAX_MANIFEST_BYTES:
        raise PackError("package manifest exceeds size limit")
    header = HEADER.pack(MAGIC, FORMAT_VERSION, len(manifest_bytes), len(payload))

    temporary_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb", dir=output.parent, prefix=f".{output.name}.", suffix=".tmp", delete=False
        ) as temporary:
            temporary_name = temporary.name
            temporary.write(header)
            temporary.write(manifest_bytes)
            temporary.write(payload)
            temporary.flush()
            os.fsync(temporary.fileno())
        os.replace(temporary_name, output)
    finally:
        if temporary_name and os.path.exists(temporary_name):
            os.unlink(temporary_name)
    return manifest


def verify_pack(pack_path: Path) -> dict[str, Any]:
    """Verify archive structure, canonical paths, payload bounds, and SHA-256 checksums."""
    with pack_path.open("rb") as stream:
        header_bytes = stream.read(HEADER.size)
        if len(header_bytes) != HEADER.size:
            raise PackError("truncated package header")
        magic, version, manifest_size, payload_size = HEADER.unpack(header_bytes)
        if magic != MAGIC or version != FORMAT_VERSION:
            raise PackError("unsupported or invalid package header")
        if manifest_size > MAX_MANIFEST_BYTES or payload_size > MAX_TOTAL_BYTES:
            raise PackError("package declares an oversized manifest or payload")
        manifest_bytes = stream.read(manifest_size)
        if len(manifest_bytes) != manifest_size:
            raise PackError("truncated package manifest")
        try:
            manifest = json.loads(manifest_bytes.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise PackError("invalid package manifest JSON") from exc
        if not isinstance(manifest, dict) or manifest.get("format_version") != FORMAT_VERSION:
            raise PackError("invalid package manifest")
        entries = manifest.get("entries")
        if not isinstance(entries, list) or not entries or len(entries) > MAX_FILES:
            raise PackError("invalid package entry list")
        if stream.seek(0, os.SEEK_END) != HEADER.size + manifest_size + payload_size:
            raise PackError("package size does not match its header")

        seen: set[str] = set()
        expected_offset = 0
        stream.seek(HEADER.size + manifest_size)
        for entry in entries:
            if not isinstance(entry, dict) or not _valid_pack_path(entry.get("path")):
                raise PackError("package contains an invalid path")
            path = entry["path"]
            if path in seen:
                raise PackError(f"duplicate package path: {path}")
            seen.add(path)
            offset = entry.get("offset")
            size = entry.get("size")
            digest = entry.get("sha256")
            if (
                not isinstance(offset, int)
                or isinstance(offset, bool)
                or not isinstance(size, int)
                or isinstance(size, bool)
                or offset != expected_offset
                or size < 0
                or size > MAX_FILE_BYTES
                or not isinstance(digest, str)
                or len(digest) != 64
            ):
                raise PackError(f"invalid package entry metadata: {path}")
            data = stream.read(size)
            if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
                raise PackError(f"package entry checksum mismatch: {path}")
            expected_offset += size
        if expected_offset != payload_size:
            raise PackError("package payload has unreferenced or missing bytes")
    return manifest
