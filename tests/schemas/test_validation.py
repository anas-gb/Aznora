"""Positive & negative conformance suite for Aznora Engine Phase 1 schemas and validator."""

from __future__ import annotations

import json
import shutil
from pathlib import Path
from typing import Any

import pytest

from tools.validator.registry import check_all_schemas, load_schema_registry
from tools.validator.semantic import validate_project

REPO_ROOT = Path(__file__).resolve().parents[2]
SAMPLE_PROJECT = REPO_ROOT / "samples" / "horizon_slice"


def _clone_sample(tmp_path: Path) -> Path:
    dest = tmp_path / "slice"
    shutil.copytree(SAMPLE_PROJECT, dest)
    return dest


def _mutate_json(path: Path, fn: Any) -> None:
    data = json.loads(path.read_text(encoding="utf-8"))
    fn(data)
    path.write_text(json.dumps(data, indent=2), encoding="utf-8")


def _error_codes(project_dir: Path) -> set[str]:
    return {d.code for d in validate_project(project_dir).errors}


def test_all_schemas_valid_draft_2020_12() -> None:
    errs = check_all_schemas()
    assert errs == [], f"Schema meta-validation errors: {errs}"
    _, schemas = load_schema_registry()
    assert len(schemas) == 19


def test_horizon_slice_passes_zero_errors() -> None:
    report = validate_project(SAMPLE_PROJECT)
    assert report.ok, "\n".join(d.format_line() for d in report.errors)
    assert report.metrics["counts"]["characters"] == 5
    assert report.metrics["counts"]["vehicles"] == 2
    assert report.metrics["counts"]["quests"] == 2
    assert report.metrics["playtime_estimate_hours"]["total_hours"] > 0
    assert report.metrics["ai_provenance"]["unreviewed_ai_files"] == []


def test_rejects_hallucinated_unknown_field(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)
    _mutate_json(p / "project.json", lambda d: d.__setitem__("ai_hallucinated_flag", True))
    assert "SCHEMA_INVALID" in _error_codes(p)


@pytest.mark.parametrize(
    ("entry_key", "entry_path"),
    [
        ("world_partition", "world/../../outside.json"),
        ("characters_dir", "../../outside"),
    ],
)
def test_rejects_project_entry_paths_escaping_project_root(
    tmp_path: Path, entry_key: str, entry_path: str
) -> None:
    p = _clone_sample(tmp_path)
    outside = tmp_path / "outside.json"
    outside.write_text('{"outside": true}', encoding="utf-8")
    if entry_key == "characters_dir":
        outside_directory = tmp_path / "outside"
        outside_directory.mkdir()
        try:
            (p / "linked_characters").symlink_to(outside_directory, target_is_directory=True)
        except OSError:
            pytest.skip("symbolic links are unavailable")
        entry_path = "linked_characters"
    _mutate_json(
        p / "project.json",
        lambda d: d["entry_paths"].__setitem__(entry_key, entry_path),
    )

    report = validate_project(p)

    assert "PATH_INVALID" in {diagnostic.code for diagnostic in report.errors}
    assert str(outside) not in "\n".join(diagnostic.message for diagnostic in report.diagnostics)


def test_rejects_bad_world_partition_grid_and_hysteresis(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def break_wp(d: dict[str, Any]) -> None:
        d["grid"]["cell_size_m"] = 100  # 1024 % 100 != 0 and 100 % 32 != 0
        d["streaming_rings_m"]["sector"]["prefetch_radius_m"] = 50  # <= active 96

    _mutate_json(p / "world" / "world_partition.json", break_wp)
    codes = _error_codes(p)
    assert "GRID_DIVISIBILITY" in codes
    assert "STREAM_HYSTERESIS" in codes


def test_rejects_canon_dead_npc_in_later_quest(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def resurrect_vane(d: dict[str, Any]) -> None:
        # Quest index 1 is timeline_order 35; Marcus Vane permanently dies at order 30.
        d["quests"][1]["required_alive_character_ids"].append("chr_marcus_vane")

    _mutate_json(p / "quests" / "quest_graph.json", resurrect_vane)
    assert "CANON_DEAD_NPC" in _error_codes(p)


def test_rejects_quest_graph_cycle(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def make_cycle(d: dict[str, Any]) -> None:
        d["quests"][0]["prerequisite_quest_ids"].append("qst_harbor_heat_escape")

    _mutate_json(p / "quests" / "quest_graph.json", make_cycle)
    assert "QUEST_CYCLE" in _error_codes(p)


def test_rejects_bad_banner_rates_pity_and_overlap(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def break_banner(d: dict[str, Any]) -> None:
        d["rates"]["rarity_3_base"] = 0.5  # sum != 1.0
        d["pity"]["soft_pity_start"] = 95  # > hard_pity 90
        d["pools"]["standard_5_star_ids"].append("chr_kaito_ren")

    _mutate_json(p / "gacha" / "banner_volt_ronin.json", break_banner)
    codes = _error_codes(p)
    assert "BANNER_RATE_SUM" in codes
    assert "BANNER_PITY_BOUNDS" in codes
    assert "BANNER_POOL_OVERLAP" in codes


def test_rejects_weapon_missing_ballistics_and_bad_frames(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def break_gun(d: dict[str, Any]) -> None:
        d.pop("ballistics", None)
        d["attacks"][0]["parry_window_frames"] = 50  # > total 11 frames

    _mutate_json(p / "weapons" / "pulse_carbine.json", break_gun)
    codes = _error_codes(p)
    assert "MISSING_BALLISTICS" in codes
    assert "FRAME_BOUNDS" in codes


def test_rejects_vehicle_missing_driver_and_bad_wheels(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)

    def break_car(d: dict[str, Any]) -> None:
        d["suspension"]["wheel_count"] = 1
        d["seats"] = [{"slot_index": 0, "role": "passenger", "entry_socket": "door_fr", "allow_drive_by": True}]

    _mutate_json(p / "vehicles" / "vortex_gt.json", break_car)
    codes = _error_codes(p)
    assert "WHEEL_COUNT" in codes
    assert "NO_DRIVER_SEAT" in codes


def test_rejects_unresolved_cross_reference(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)
    _mutate_json(p / "config" / "squad_combat.json", lambda d: d["default_roster_character_ids"].append("chr_ghost_missing"))
    assert "UNRESOLVED_REF" in _error_codes(p)


def test_rejects_non_monotonic_sim_tiers(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)
    _mutate_json(p / "world" / "traffic_crowd.json", lambda d: d["sim_tier_radii_m"].__setitem__("tier1_near_max", 120))
    assert "SIM_TIER_RADII" in _error_codes(p)


def test_rejects_skill_tree_cycle(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)
    _mutate_json(p / "config" / "progression.json", lambda d: d["skill_trees"][0]["nodes"][0]["requires_node_ids"].append("nod_kaito_parry_emp"))
    assert "SKILL_TREE_CYCLE" in _error_codes(p)


def test_rejects_non_monotonic_quality_tier_vram(tmp_path: Path) -> None:
    p = _clone_sample(tmp_path)
    _mutate_json(p / "config" / "quality_tiers.json", lambda d: d["tiers"][4].__setitem__("vram_budget_mb", 2048))
    assert "TIER_ORDER" in _error_codes(p)
