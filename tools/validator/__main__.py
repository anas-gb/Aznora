"""CLI entry point for Aznora Engine validator."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from .registry import check_all_schemas
from .semantic import validate_project


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="aznora-validate", description="Aznora Engine zero-trust schema & semantic validator")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("check-schemas", help="Validate all JSON Schemas against Draft 2020-12 meta-schema")

    p_val = sub.add_parser("validate", help="Validate an Aznora project directory")
    p_val.add_argument("project_dir", type=Path, help="Path to project folder containing project.json")
    p_val.add_argument("--report", action="store_true", help="Print engineering metrics & AI provenance summary")
    p_val.add_argument("--json", dest="as_json", action="store_true", help="Emit JSON output for CI tooling")

    args = parser.parse_args(argv)

    if args.command == "check-schemas":
        errs = check_all_schemas()
        if errs:
            for e in errs:
                print(f"[ERROR] META_SCHEMA: {e}", file=sys.stderr)
            return 1
        print("OK: All schemas valid against JSON Schema Draft 2020-12.")
        return 0

    report = validate_project(args.project_dir)

    if args.as_json:
        payload = {
            "ok": report.ok,
            "project_dir": report.project_dir,
            "error_count": len(report.errors),
            "warning_count": len(report.warnings),
            "diagnostics": [d.to_dict() for d in report.diagnostics],
            "metrics": report.metrics,
        }
        print(json.dumps(payload, indent=2))
        return 0 if report.ok else 1

    for d in report.diagnostics:
        stream = sys.stderr if d.severity == "error" else sys.stdout
        print(d.format_line(), file=stream)

    if args.report and report.metrics:
        print("\n--- Aznora Engineering Report ---")
        print(f"Entities: {json.dumps(report.metrics['counts'])}")
        print(f"World Partition VRAM Baseline: {report.metrics['world_partition_vram_baseline_mb']} MB")
        print(f"Playtime Estimate (hrs): {json.dumps(report.metrics['playtime_estimate_hours'])}")
        print(f"AI Provenance Summary: {json.dumps(report.metrics['ai_provenance'])}")

    status = "PASS" if report.ok else "FAIL"
    print(f"\n[{status}] {len(report.errors)} error(s), {len(report.warnings)} warning(s)")
    return 0 if report.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
