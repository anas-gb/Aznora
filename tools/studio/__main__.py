"""Command line authoring workbench for Aznora projects."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from .authoring import ProjectAuthoring
from tools.validator.semantic import validate_project


def main() -> int:
    parser = argparse.ArgumentParser(prog="aznora-studio")
    parser.add_argument("project_dir", type=Path)
    subparsers = parser.add_subparsers(dest="command", required=True)
    subparsers.add_parser("list", help="List schema-known project documents")
    subparsers.add_parser("validate", help="Run schema and semantic validation")
    edit_parser = subparsers.add_parser("set", help="Set a JSON Pointer value after schema validation")
    edit_parser.add_argument("file")
    edit_parser.add_argument("pointer")
    edit_parser.add_argument("value", help="Value encoded as JSON")
    args = parser.parse_args()

    project = ProjectAuthoring(args.project_dir)
    if args.command == "list":
        for name in project.list_documents():
            print(name)
        return 0
    if args.command == "validate":
        report = validate_project(args.project_dir)
        for diagnostic in report.diagnostics:
            print(diagnostic.format_line())
        return 0 if report.ok else 1

    value = json.loads(args.value)
    project.set_value(args.file, args.pointer, value)
    print(f"Updated {args.file}{args.pointer} after schema validation.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
