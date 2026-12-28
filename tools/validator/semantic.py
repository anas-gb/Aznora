"""Zero-trust semantic, canon-consistency, DAG, probability, and budget validator."""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path
from pathlib import PurePosixPath
from typing import Any

from jsonschema import Draft202012Validator

from .diagnostics import Diagnostic
from .registry import DEFAULT_SCHEMAS_DIR, load_schema_registry

RANGED_WEAPON_CLASSES = {"pistol", "rifle", "shotgun", "smg", "launcher", "drone_rig"}
WHEELED_VEHICLE_CLASSES = {"car", "motorcycle", "truck", "suv"}
TIER_ORDER = ["low", "steam_deck", "medium", "high", "ultra"]


@dataclass
class ValidationReport:
    project_dir: str
    diagnostics: list[Diagnostic] = field(default_factory=list)
    metrics: dict[str, Any] = field(default_factory=dict)

    @property
    def errors(self) -> list[Diagnostic]:
        return [d for d in self.diagnostics if d.severity == "error"]

    @property
    def warnings(self) -> list[Diagnostic]:
        return [d for d in self.diagnostics if d.severity == "warning"]

    @property
    def ok(self) -> bool:
        return len(self.errors) == 0


def _fmt_json_path(parts: list[Any] | tuple[Any, ...] | Any) -> str:
    tokens = ["$"]
    for p in parts:
        if isinstance(p, int):
            tokens.append(f"[{p}]")
        else:
            tokens.append(f".{p}")
    return "".join(tokens)


def _load_json(path: Path, report: ValidationReport) -> dict[str, Any] | None:
    if not path.is_file():
        report.diagnostics.append(
            Diagnostic("error", "FILE_MISSING", str(path.name), "", f"Required file not found: {path}")
        )
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        report.diagnostics.append(
            Diagnostic("error", "JSON_PARSE", path.name, "", f"Invalid JSON: {exc}")
        )
        return None
    if not isinstance(data, dict):
        report.diagnostics.append(
            Diagnostic("error", "JSON_ROOT", path.name, "$", "Root JSON value must be an object.")
        )
        return None
    return data


def _safe_project_path(project_dir: Path, relative_path: str, report: ValidationReport) -> Path | None:
    parts = relative_path.split("/")
    if (
        not relative_path
        or "\\" in relative_path
        or ":" in relative_path
        or any(part in ("", ".", "..") for part in parts)
        or PurePosixPath(relative_path).is_absolute()
    ):
        report.diagnostics.append(
            Diagnostic(
                "error",
                "PATH_INVALID",
                relative_path,
                "",
                "Configured project paths must be normalized relative paths.",
            )
        )
        return None

    candidate = project_dir.joinpath(*PurePosixPath(relative_path).parts)
    try:
        candidate.resolve(strict=False).relative_to(project_dir)
    except (OSError, ValueError):
        report.diagnostics.append(
            Diagnostic(
                "error",
                "PATH_INVALID",
                relative_path,
                "",
                "Configured project path resolves outside the project root.",
            )
        )
        return None
    return candidate


def _validate_schema(
    validator: Draft202012Validator,
    data: dict[str, Any],
    rel_file: str,
    report: ValidationReport,
) -> bool:
    schema_errors = sorted(validator.iter_errors(data), key=lambda e: list(e.absolute_path))
    for err in schema_errors:
        report.diagnostics.append(
            Diagnostic("error", "SCHEMA_INVALID", rel_file, _fmt_json_path(err.absolute_path), err.message)
        )
    return len(schema_errors) == 0


def _detect_cycles(graph: dict[str, list[str]]) -> list[list[str]]:
    """Standard 3-color DFS cycle detection returning discovered cycle paths."""
    color: dict[str, int] = {}  # 0 unvisited, 1 visiting, 2 done
    stack: list[str] = []
    cycles: list[list[str]] = []

    def dfs(node: str) -> None:
        color[node] = 1
        stack.append(node)
        for nxt in graph.get(node, []):
            if nxt not in graph:
                continue
            state = color.get(nxt, 0)
            if state == 1:
                idx = stack.index(nxt)
                cycles.append(stack[idx:] + [nxt])
            elif state == 0:
                dfs(nxt)
        stack.pop()
        color[node] = 2

    for n in sorted(graph.keys()):
        if color.get(n, 0) == 0:
            dfs(n)
    return cycles


def _collect_provenance(doc: dict[str, Any], rel_file: str, summary: dict[str, Any]) -> None:
    prov = doc.get("provenance")
    if not isinstance(prov, dict):
        return
    summary["documents_checked"] += 1
    author = prov.get("author_type", "unknown")
    summary["by_author_type"][author] = summary["by_author_type"].get(author, 0) + 1
    cat = prov.get("ai_disclosure_category", "none")
    if cat and cat != "none":
        summary["disclosure_categories"][cat] = summary["disclosure_categories"].get(cat, 0) + 1
    if author != "human" and not prov.get("reviewed", False):
        summary["unreviewed_ai_files"].append(rel_file)


def validate_project(project_dir: Path, schemas_dir: Path = DEFAULT_SCHEMAS_DIR) -> ValidationReport:
    project_dir = project_dir.resolve()
    report = ValidationReport(project_dir=str(project_dir))
    registry, schemas = load_schema_registry(schemas_dir)

    def make_val(name: str) -> Draft202012Validator:
        return Draft202012Validator(schemas[name], registry=registry)

    prov_summary: dict[str, Any] = {
        "documents_checked": 0,
        "by_author_type": {},
        "disclosure_categories": {},
        "unreviewed_ai_files": [],
    }

    # 1. Load & validate project.json
    project_path = _safe_project_path(project_dir, "project.json", report)
    if project_path is None:
        return report
    project = _load_json(project_path, report)
    if project is None:
        return report

    if not _validate_schema(make_val("project.schema.json"), project, "project.json", report):
        return report

    _collect_provenance(project, "project.json", prov_summary)
    entry_paths: dict[str, str] = project["entry_paths"]

    # 2. Load singleton documents
    singleton_map = {
        "world_partition": "world_partition.schema.json",
        "city_biome": "city_biome.schema.json",
        "canon_bible": "canon_bible.schema.json",
        "quality_tiers": "quality_tiers.schema.json",
        "quest_graph": "quest_graph.schema.json",
        "progression": "progression.schema.json",
        "economy": "economy.schema.json",
        "faction_law": "faction_law.schema.json",
        "traffic_crowd": "traffic_crowd.schema.json",
        "squad_combat": "squad_combat.schema.json",
        "audio_loc": "audio_loc.schema.json",
        "expansion_pack": "expansion_pack.schema.json",
        "steam_export": "steam_export.schema.json",
    }
    docs: dict[str, dict[str, Any]] = {}
    doc_files: dict[str, str] = {}

    for key, schema_file in singleton_map.items():
        rel = entry_paths.get(key)
        if not rel:
            continue
        doc_path = _safe_project_path(project_dir, rel, report)
        if doc_path is None:
            continue
        doc = _load_json(doc_path, report)
        if doc is None:
            continue
        if _validate_schema(make_val(schema_file), doc, rel, report):
            docs[key] = doc
            doc_files[key] = rel
            _collect_provenance(doc, rel, prov_summary)

    # 3. Load directory collections
    dir_map = {
        "characters": ("characters_dir", "character.schema.json"),
        "weapons": ("weapons_dir", "weapon.schema.json"),
        "vehicles": ("vehicles_dir", "vehicle.schema.json"),
        "banners": ("banners_dir", "banner.schema.json"),
    }
    collections: dict[str, dict[str, tuple[str, dict[str, Any]]]] = {k: {} for k in dir_map}

    for coll_key, (entry_key, schema_file) in dir_map.items():
        rel_dir = entry_paths.get(entry_key)
        if not rel_dir:
            continue
        target_dir = _safe_project_path(project_dir, rel_dir, report)
        if target_dir is None:
            continue
        if not target_dir.is_dir():
            report.diagnostics.append(
                Diagnostic("error", "DIR_MISSING", rel_dir, "", f"Configured directory missing: {rel_dir}")
            )
            continue
        validator = make_val(schema_file)
        files = sorted(target_dir.glob("*.json"))
        if not files:
            report.diagnostics.append(
                Diagnostic("warning", "DIR_EMPTY", rel_dir, "", f"No JSON definitions found in {rel_dir}")
            )
        for path in files:
            try:
                path.resolve(strict=False).relative_to(project_dir)
            except (OSError, ValueError):
                report.diagnostics.append(
                    Diagnostic(
                        "error",
                        "PATH_INVALID",
                        str(path),
                        "",
                        "Configured project file resolves outside the project root.",
                    )
                )
                continue
            rel_file = str(path.relative_to(project_dir))
            doc = _load_json(path, report)
            if doc is None:
                continue
            if not _validate_schema(validator, doc, rel_file, report):
                continue
            _collect_provenance(doc, rel_file, prov_summary)
            doc_id = doc["id"]
            if doc_id in collections[coll_key]:
                prev_file = collections[coll_key][doc_id][0]
                report.diagnostics.append(
                    Diagnostic("error", "DUPLICATE_ID", rel_file, "$.id", f"Duplicate ID '{doc_id}' (also in {prev_file})")
                )
            else:
                collections[coll_key][doc_id] = (rel_file, doc)

    # 4. Build global symbol tables
    characters = {k: v[1] for k, v in collections["characters"].items()}
    weapons = {k: v[1] for k, v in collections["weapons"].items()}
    vehicles = {k: v[1] for k, v in collections["vehicles"].items()}
    banners = {k: v[1] for k, v in collections["banners"].items()}

    regions: dict[str, dict[str, Any]] = {}
    biomes: dict[str, dict[str, Any]] = {}
    districts: dict[str, dict[str, Any]] = {}
    factions: dict[str, dict[str, Any]] = {}
    locations: dict[str, dict[str, Any]] = {}
    canon_events: dict[str, dict[str, Any]] = {}
    currencies: dict[str, dict[str, Any]] = {}
    items: dict[str, dict[str, Any]] = {}
    radio_stations: dict[str, dict[str, Any]] = {}
    string_keys: set[str] = set()

    if "world_partition" in docs:
        wp = docs["world_partition"]
        f_wp = doc_files["world_partition"]
        for i, r in enumerate(wp["regions"]):
            if r["id"] in regions:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_wp, f"$.regions[{i}].id", f"Duplicate region '{r['id']}'"))
            regions[r["id"]] = r

    if "city_biome" in docs:
        cb = docs["city_biome"]
        f_cb = doc_files["city_biome"]
        for i, b in enumerate(cb["biomes"]):
            if b["id"] in biomes:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_cb, f"$.biomes[{i}].id", f"Duplicate biome '{b['id']}'"))
            biomes[b["id"]] = b
        for i, d in enumerate(cb["districts"]):
            if d["id"] in districts:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_cb, f"$.districts[{i}].id", f"Duplicate district '{d['id']}'"))
            districts[d["id"]] = d

    if "faction_law" in docs:
        fl = docs["faction_law"]
        f_fl = doc_files["faction_law"]
        for i, f in enumerate(fl["factions"]):
            if f["id"] in factions:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_fl, f"$.factions[{i}].id", f"Duplicate faction '{f['id']}'"))
            factions[f["id"]] = f

    if "canon_bible" in docs:
        cbib = docs["canon_bible"]
        f_cbib = doc_files["canon_bible"]
        for i, loc in enumerate(cbib["locations"]):
            if loc["id"] in locations:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_cbib, f"$.locations[{i}].id", f"Duplicate location '{loc['id']}'"))
            locations[loc["id"]] = loc
        for i, ev in enumerate(cbib["timeline_events"]):
            if ev["id"] in canon_events:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_cbib, f"$.timeline_events[{i}].id", f"Duplicate timeline event '{ev['id']}'"))
            canon_events[ev["id"]] = ev

    if "economy" in docs:
        eco = docs["economy"]
        f_eco = doc_files["economy"]
        for i, c in enumerate(eco["currencies"]):
            if c["id"] in currencies:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_eco, f"$.currencies[{i}].id", f"Duplicate currency '{c['id']}'"))
            currencies[c["id"]] = c
        for i, it in enumerate(eco["items"]):
            if it["id"] in items:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_eco, f"$.items[{i}].id", f"Duplicate item '{it['id']}'"))
            items[it["id"]] = it

    if "audio_loc" in docs:
        al = docs["audio_loc"]
        f_al = doc_files["audio_loc"]
        for i, s in enumerate(al["strings"]):
            if s["key"] in string_keys:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_KEY", f_al, f"$.strings[{i}].key", f"Duplicate string key '{s['key']}'"))
            string_keys.add(s["key"])
        for i, st in enumerate(al["radio_stations"]):
            if st["id"] in radio_stations:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_al, f"$.radio_stations[{i}].id", f"Duplicate radio station '{st['id']}'"))
            radio_stations[st["id"]] = st

    # Helper to verify ref membership
    def check_ref(ref_id: str | None, table: dict[str, Any] | set[str], rel_file: str, path: str, kind: str) -> None:
        if ref_id is None:
            return
        if ref_id not in table:
            report.diagnostics.append(
                Diagnostic("error", "UNRESOLVED_REF", rel_file, path, f"Unknown {kind} reference '{ref_id}'")
            )

    # 5. Domain checks: World Partition
    wp_vram_sum = 0
    if "world_partition" in docs:
        wp = docs["world_partition"]
        f_wp = doc_files["world_partition"]
        grid = wp["grid"]
        r_sz, c_sz, s_sz = grid["region_size_m"], grid["cell_size_m"], grid["sector_size_m"]
        if not (s_sz < c_sz < r_sz):
            report.diagnostics.append(
                Diagnostic("error", "GRID_ORDER", f_wp, "$.grid", f"Expected sector < cell < region, got {s_sz}, {c_sz}, {r_sz}")
            )
        if r_sz % c_sz != 0 or c_sz % s_sz != 0:
            report.diagnostics.append(
                Diagnostic("error", "GRID_DIVISIBILITY", f_wp, "$.grid", "region_size_m must divide by cell_size_m and cell_size_m by sector_size_m")
            )
        rings = wp["streaming_rings_m"]
        for ring_name in ("sector", "cell", "region_hlod"):
            ring = rings[ring_name]
            if ring["prefetch_radius_m"] <= ring["active_radius_m"]:
                report.diagnostics.append(
                    Diagnostic("error", "STREAM_HYSTERESIS", f_wp, f"$.streaming_rings_m.{ring_name}", "prefetch_radius_m must exceed active_radius_m")
                )
        hlods = sorted(wp["hlod_levels"], key=lambda h: h["level"])
        for i in range(1, len(hlods)):
            if hlods[i]["min_distance_m"] <= hlods[i - 1]["min_distance_m"]:
                report.diagnostics.append(
                    Diagnostic("error", "HLOD_ORDER", f_wp, "$.hlod_levels", "HLOD min_distance_m must strictly increase with level")
                )
        b = wp["residency_budgets_mb"]
        wp_vram_sum = b["static_geometry_vram"] + b["textures_vram"] + b["hlod_vram"]

        for i, reg in enumerate(wp["regions"]):
            mn, mx = reg["bounds"]["min"], reg["bounds"]["max"]
            if mn["x"] >= mx["x"] or mn["y"] >= mx["y"] or mn["z"] >= mx["z"]:
                report.diagnostics.append(Diagnostic("error", "BOUNDS_INVALID", f_wp, f"$.regions[{i}].bounds", "bounds.min must be strictly less than bounds.max on all axes"))
            check_ref(reg["biome_id"], biomes, f_wp, f"$.regions[{i}].biome_id", "biome")
            check_ref(reg.get("controlling_faction_id"), factions, f_wp, f"$.regions[{i}].controlling_faction_id", "faction")

        for i, portal in enumerate(wp.get("interior_portals", [])):
            check_ref(portal["region_id"], regions, f_wp, f"$.interior_portals[{i}].region_id", "region")
            check_ref(portal["location_id"], locations, f_wp, f"$.interior_portals[{i}].location_id", "location")

    # 6. Domain checks: City & Biome
    if "city_biome" in docs:
        cb = docs["city_biome"]
        f_cb = doc_files["city_biome"]
        for i, b in enumerate(cb["biomes"]):
            if b["elevation_range_m"][0] > b["elevation_range_m"][1]:
                report.diagnostics.append(Diagnostic("error", "RANGE_INVALID", f_cb, f"$.biomes[{i}].elevation_range_m", "min elevation exceeds max"))
        for i, d in enumerate(cb["districts"]):
            check_ref(d["region_id"], regions, f_cb, f"$.districts[{i}].region_id", "region")
            check_ref(d.get("controlling_faction_id"), factions, f_cb, f"$.districts[{i}].controlling_faction_id", "faction")
            if d["building_height_range_m"][0] > d["building_height_range_m"][1]:
                report.diagnostics.append(Diagnostic("error", "RANGE_INVALID", f_cb, f"$.districts[{i}].building_height_range_m", "min height exceeds max"))
        weather_weight_sum = sum(w["weight"] for w in cb["atmosphere"]["weather_states"])
        if weather_weight_sum <= 0:
            report.diagnostics.append(Diagnostic("error", "WEATHER_WEIGHTS", f_cb, "$.atmosphere.weather_states", "Total weather weight must be > 0"))
        for i, lock in enumerate(cb["override_locks"]):
            check_ref(lock["district_id"], districts, f_cb, f"$.override_locks[{i}].district_id", "district")

    # 7. Domain checks: Quality Tiers vs World Partition VRAM Budget
    if "quality_tiers" in docs:
        qt = docs["quality_tiers"]
        f_qt = doc_files["quality_tiers"]
        seen_tiers: dict[str, dict[str, Any]] = {}
        for i, t in enumerate(qt["tiers"]):
            tid = t["tier_id"]
            if tid in seen_tiers:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_TIER", f_qt, f"$.tiers[{i}].tier_id", f"Duplicate tier '{tid}'"))
            seen_tiers[tid] = t
            if wp_vram_sum and t["vram_budget_mb"] < wp_vram_sum * 0.5:
                report.diagnostics.append(
                    Diagnostic("error", "VRAM_OVER_BUDGET", f_qt, f"$.tiers[{i}].vram_budget_mb", f"Tier '{tid}' VRAM ({t['vram_budget_mb']} MB) cannot fit >50% of world_partition baseline ({wp_vram_sum} MB)")
                )
        ordered = [seen_tiers[k] for k in TIER_ORDER if k in seen_tiers]
        for i in range(1, len(ordered)):
            if ordered[i]["vram_budget_mb"] < ordered[i - 1]["vram_budget_mb"]:
                report.diagnostics.append(
                    Diagnostic("error", "TIER_ORDER", f_qt, "$.tiers", f"VRAM budget decreases from '{ordered[i-1]['tier_id']}' to '{ordered[i]['tier_id']}'")
                )

    # 8. Domain checks: Characters, Weapons, Vehicles
    for cid, (rel_file, ch) in collections["characters"].items():
        check_ref(ch["faction_id"], factions, rel_file, "$.faction_id", "faction")
        check_ref(ch.get("default_weapon_id"), weapons, rel_file, "$.default_weapon_id", "weapon")
        check_ref(ch.get("home_location_id"), locations, rel_file, "$.home_location_id", "location")
        if ch["base_stats"]["sprint_speed_mps"] < ch["base_stats"]["move_speed_mps"]:
            report.diagnostics.append(Diagnostic("error", "STAT_INVALID", rel_file, "$.base_stats", "sprint_speed_mps must be >= move_speed_mps"))
        for i, sch in enumerate(ch.get("schedule", [])):
            check_ref(sch["location_id"], locations, rel_file, f"$.schedule[{i}].location_id", "location")

    for wid, (rel_file, wp_doc) in collections["weapons"].items():
        if wp_doc["weapon_class"] in RANGED_WEAPON_CLASSES and "ballistics" not in wp_doc:
            report.diagnostics.append(Diagnostic("error", "MISSING_BALLISTICS", rel_file, "$.ballistics", f"Ranged weapon class '{wp_doc['weapon_class']}' requires ballistics"))
        for i, atk in enumerate(wp_doc["attacks"]):
            total = atk["startup_frames"] + atk["active_frames"] + atk["recovery_frames"]
            if atk["parry_window_frames"] > total:
                report.diagnostics.append(Diagnostic("error", "FRAME_BOUNDS", rel_file, f"$.attacks[{i}].parry_window_frames", f"parry_window_frames ({atk['parry_window_frames']}) exceeds total frames ({total})"))
            if atk["cancel_start_frame"] > total:
                report.diagnostics.append(Diagnostic("error", "FRAME_BOUNDS", rel_file, f"$.attacks[{i}].cancel_start_frame", f"cancel_start_frame ({atk['cancel_start_frame']}) exceeds total frames ({total})"))

    for vid, (rel_file, veh) in collections["vehicles"].items():
        check_ref(veh.get("faction_id"), factions, rel_file, "$.faction_id", "faction")
        check_ref(veh.get("default_radio_station_id"), radio_stations, rel_file, "$.default_radio_station_id", "radio_station")
        if veh["vehicle_class"] in WHEELED_VEHICLE_CLASSES and veh["suspension"]["wheel_count"] < 2:
            report.diagnostics.append(Diagnostic("error", "WHEEL_COUNT", rel_file, "$.suspension.wheel_count", f"Wheeled class '{veh['vehicle_class']}' requires >= 2 wheels"))
        if veh["suspension"]["tire_grip_wet"] > veh["suspension"]["tire_grip_asphalt"] * 1.1:
            report.diagnostics.append(Diagnostic("warning", "GRIP_PHYSICS", rel_file, "$.suspension", "tire_grip_wet exceeds tire_grip_asphalt by >10%"))
        slot_indices = [s["slot_index"] for s in veh["seats"]]
        if len(slot_indices) != len(set(slot_indices)):
            report.diagnostics.append(Diagnostic("error", "DUPLICATE_SEAT", rel_file, "$.seats", "Duplicate seat slot_index"))
        if not any(s["role"] in ("driver", "pilot") for s in veh["seats"]):
            report.diagnostics.append(Diagnostic("error", "NO_DRIVER_SEAT", rel_file, "$.seats", "Vehicle must define at least one driver or pilot seat"))

    # 9. Squad Combat
    if "squad_combat" in docs:
        sq = docs["squad_combat"]
        f_sq = doc_files["squad_combat"]
        if len(sq["default_roster_character_ids"]) > sq["max_active_roster"]:
            report.diagnostics.append(Diagnostic("error", "ROSTER_OVERFLOW", f_sq, "$.default_roster_character_ids", "Default roster exceeds max_active_roster"))
        for i, cid in enumerate(sq["default_roster_character_ids"]):
            check_ref(cid, characters, f_sq, f"$.default_roster_character_ids[{i}]", "character")

    # 10. Traffic & Crowd
    if "traffic_crowd" in docs:
        tc = docs["traffic_crowd"]
        f_tc = doc_files["traffic_crowd"]
        rad = tc["sim_tier_radii_m"]
        if not (rad["tier0_hero_max"] < rad["tier1_near_max"] < rad["tier2_mid_max"] < rad["tier3_statistical_max"]):
            report.diagnostics.append(Diagnostic("error", "SIM_TIER_RADII", f_tc, "$.sim_tier_radii_m", "Sim tier radii must strictly increase from tier0 to tier3"))
        for i, prof in enumerate(tc["district_profiles"]):
            check_ref(prof["district_id"], districts, f_tc, f"$.district_profiles[{i}].district_id", "district")
            for j, ped in enumerate(prof["pedestrian_pool"]):
                check_ref(ped["character_id"], characters, f_tc, f"$.district_profiles[{i}].pedestrian_pool[{j}].character_id", "character")
            for j, vp in enumerate(prof["vehicle_pool"]):
                check_ref(vp["vehicle_id"], vehicles, f_tc, f"$.district_profiles[{i}].vehicle_pool[{j}].vehicle_id", "vehicle")

    # 11. Faction & Law
    if "faction_law" in docs:
        fl = docs["faction_law"]
        f_fl = doc_files["faction_law"]
        for i, fac in enumerate(fl["factions"]):
            check_ref(fac.get("home_district_id"), districts, f_fl, f"$.factions[{i}].home_district_id", "district")
        for i, rel in enumerate(fl["relations"]):
            check_ref(rel["faction_a"], factions, f_fl, f"$.relations[{i}].faction_a", "faction")
            check_ref(rel["faction_b"], factions, f_fl, f"$.relations[{i}].faction_b", "faction")
        prev_heat = 0
        for i, ht in enumerate(sorted(fl["heat_tiers"], key=lambda x: x["tier"])):
            if ht["min_heat_score"] <= prev_heat:
                report.diagnostics.append(Diagnostic("error", "HEAT_ORDER", f_fl, f"$.heat_tiers[{i}].min_heat_score", "Heat tier thresholds must strictly increase"))
            prev_heat = ht["min_heat_score"]
            check_ref(ht["dispatch_faction_id"], factions, f_fl, f"$.heat_tiers[{i}].dispatch_faction_id", "faction")
            for j, cid in enumerate(ht["unit_character_ids"]):
                check_ref(cid, characters, f_fl, f"$.heat_tiers[{i}].unit_character_ids[{j}]", "character")
            for j, vid in enumerate(ht["unit_vehicle_ids"]):
                check_ref(vid, vehicles, f_fl, f"$.heat_tiers[{i}].unit_vehicle_ids[{j}]", "vehicle")

    # 12. Canon Bible consistency + permanent death map
    permanent_death_order: dict[str, tuple[int, str]] = {}
    if "canon_bible" in docs:
        cbib = docs["canon_bible"]
        f_cbib = doc_files["canon_bible"]
        for i, loc in enumerate(cbib["locations"]):
            check_ref(loc["district_id"], districts, f_cbib, f"$.locations[{i}].district_id", "district")
        for i, ev in enumerate(cbib["timeline_events"]):
            check_ref(ev.get("location_id"), locations, f_cbib, f"$.timeline_events[{i}].location_id", "location")
            for j, fid in enumerate(ev["involved_factions"]):
                check_ref(fid, factions, f_cbib, f"$.timeline_events[{i}].involved_factions[{j}]", "faction")
            for j, cid in enumerate(ev["involved_characters"]):
                check_ref(cid, characters, f_cbib, f"$.timeline_events[{i}].involved_characters[{j}]", "character")
            for mut in ev["state_mutations"]:
                if mut["new_status"] == "dead" and mut["permanent"]:
                    prev = permanent_death_order.get(mut["entity_id"])
                    if prev is None or ev["order_index"] < prev[0]:
                        permanent_death_order[mut["entity_id"]] = (ev["order_index"], ev["id"])
        for i, ent in enumerate(cbib["entity_registry"]):
            check_ref(ent["character_id"], characters, f_cbib, f"$.entity_registry[{i}].character_id", "character")
            check_ref(ent.get("last_known_location_id"), locations, f_cbib, f"$.entity_registry[{i}].last_known_location_id", "location")
            if ent["current_status"] == "dead":
                if not ent.get("death_event_id"):
                    report.diagnostics.append(Diagnostic("error", "CANON_MISSING_DEATH_EVENT", f_cbib, f"$.entity_registry[{i}]", f"Dead character '{ent['character_id']}' must specify death_event_id"))
                else:
                    check_ref(ent["death_event_id"], canon_events, f_cbib, f"$.entity_registry[{i}].death_event_id", "timeline_event")
        for i, conf in enumerate(cbib["faction_conflicts"]):
            check_ref(conf["faction_a"], factions, f_cbib, f"$.faction_conflicts[{i}].faction_a", "faction")
            check_ref(conf["faction_b"], factions, f_cbib, f"$.faction_conflicts[{i}].faction_b", "faction")

    # 13. Quest Graph DAG + Canon Anti-Hallucination + Playtime Estimator
    playtime_breakdown = {"main_hours": 0.0, "side_hours": 0.0, "other_hours": 0.0, "total_hours": 0.0}
    if "quest_graph" in docs:
        qg = docs["quest_graph"]
        f_qg = doc_files["quest_graph"]
        act_ids = {a["id"] for a in qg["acts"]}
        chapter_ids = {c["id"] for a in qg["acts"] for c in a["chapters"]}
        arc_ids = {arc for a in qg["acts"] for c in a["chapters"] for arc in c["arc_ids"]}

        quest_map: dict[str, dict[str, Any]] = {}
        dag: dict[str, list[str]] = {}
        for i, q in enumerate(qg["quests"]):
            qid = q["id"]
            if qid in quest_map:
                report.diagnostics.append(Diagnostic("error", "DUPLICATE_ID", f_qg, f"$.quests[{i}].id", f"Duplicate quest '{qid}'"))
            quest_map[qid] = q
            dag[qid] = list(q["prerequisite_quest_ids"])

        for i, q in enumerate(qg["quests"]):
            check_ref(q["act_id"], act_ids, f_qg, f"$.quests[{i}].act_id", "act")
            check_ref(q["chapter_id"], chapter_ids, f_qg, f"$.quests[{i}].chapter_id", "chapter")
            check_ref(q["arc_id"], arc_ids, f_qg, f"$.quests[{i}].arc_id", "arc")
            check_ref(q["location_id"], locations, f_qg, f"$.quests[{i}].location_id", "location")
            check_ref(q.get("sets_canon_event_id"), canon_events, f_qg, f"$.quests[{i}].sets_canon_event_id", "timeline_event")
            for j, prereq in enumerate(q["prerequisite_quest_ids"]):
                check_ref(prereq, quest_map, f_qg, f"$.quests[{i}].prerequisite_quest_ids[{j}]", "quest")
            for j, cid in enumerate(q["required_alive_character_ids"]):
                check_ref(cid, characters, f_qg, f"$.quests[{i}].required_alive_character_ids[{j}]", "character")
                if cid in permanent_death_order:
                    death_order, death_ev_id = permanent_death_order[cid]
                    if q["timeline_order"] > death_order:
                        report.diagnostics.append(
                            Diagnostic(
                                "error",
                                "CANON_DEAD_NPC",
                                f_qg,
                                f"$.quests[{i}].required_alive_character_ids[{j}]",
                                f"Quest '{q['id']}' (timeline_order={q['timeline_order']}) requires '{cid}' alive, but canon event '{death_ev_id}' permanently killed them at order {death_order}",
                            )
                        )
            for j, iid in enumerate(q["required_item_ids"]):
                check_ref(iid, items, f_qg, f"$.quests[{i}].required_item_ids[{j}]", "item")
            for j, vid in enumerate(q.get("required_vehicle_ids", [])):
                check_ref(vid, vehicles, f_qg, f"$.quests[{i}].required_vehicle_ids[{j}]", "vehicle")
            for j, obj in enumerate(q["objectives"]):
                check_ref(obj["target_location_id"], locations, f_qg, f"$.quests[{i}].objectives[{j}].target_location_id", "location")
                check_ref(obj.get("target_character_id"), characters, f_qg, f"$.quests[{i}].objectives[{j}].target_character_id", "character")
                check_ref(obj.get("target_vehicle_id"), vehicles, f_qg, f"$.quests[{i}].objectives[{j}].target_vehicle_id", "vehicle")
                if obj.get("dialogue_key"):
                    check_ref(obj["dialogue_key"], string_keys, f_qg, f"$.quests[{i}].objectives[{j}].dialogue_key", "string_key")
            for j, cur in enumerate(q["rewards"]["currencies"]):
                check_ref(cur["currency_id"], currencies, f_qg, f"$.quests[{i}].rewards.currencies[{j}].currency_id", "currency")
            for j, iid in enumerate(q["rewards"]["item_ids"]):
                check_ref(iid, items, f_qg, f"$.quests[{i}].rewards.item_ids[{j}]", "item")
            check_ref(q["rewards"].get("unlock_banner_id"), banners, f_qg, f"$.quests[{i}].rewards.unlock_banner_id", "banner")
            for j, delta in enumerate(q["rewards"].get("faction_standing_deltas", [])):
                check_ref(delta["faction_id"], factions, f_qg, f"$.quests[{i}].rewards.faction_standing_deltas[{j}].faction_id", "faction")

            # Playtime estimation: 130 wpm dialogue, 8 m/s avg effective traversal, + combat + cutscenes
            pm = q["playtime_metrics"]
            secs = (
                (pm["dialogue_word_count"] / 130.0) * 60.0
                + (pm["traversal_distance_m"] / 8.0)
                + pm["combat_seconds"]
                + pm["cutscene_seconds"]
            )
            hrs = secs / 3600.0
            if q["category"] == "main":
                playtime_breakdown["main_hours"] += hrs
            elif q["category"] == "side":
                playtime_breakdown["side_hours"] += hrs
            else:
                playtime_breakdown["other_hours"] += hrs
            playtime_breakdown["total_hours"] += hrs

        for cycle in _detect_cycles(dag):
            report.diagnostics.append(
                Diagnostic("error", "QUEST_CYCLE", f_qg, "$.quests", f"Cycle detected in quest prerequisites: {' -> '.join(cycle)}")
            )

    # 14. Progression DAG
    if "progression" in docs:
        prog = docs["progression"]
        f_prog = doc_files["progression"]
        check_ref(prog["awakening_config"]["duplicate_item_converts_to_currency"], currencies, f_prog, "$.awakening_config.duplicate_item_converts_to_currency", "currency")
        for i, tree in enumerate(prog["skill_trees"]):
            check_ref(tree["character_id"], characters, f_prog, f"$.skill_trees[{i}].character_id", "character")
            nodes = {n["id"]: n for n in tree["nodes"]}
            node_dag: dict[str, list[str]] = {}
            for j, n in enumerate(tree["nodes"]):
                node_dag[n["id"]] = list(n["requires_node_ids"])
                check_ref(n["cost_currency_id"], currencies, f_prog, f"$.skill_trees[{i}].nodes[{j}].cost_currency_id", "currency")
                for k, iid in enumerate(n["cost_item_ids"]):
                    check_ref(iid, items, f_prog, f"$.skill_trees[{i}].nodes[{j}].cost_item_ids[{k}]", "item")
                for k, req in enumerate(n["requires_node_ids"]):
                    check_ref(req, nodes, f_prog, f"$.skill_trees[{i}].nodes[{j}].requires_node_ids[{k}]", "skill_node")
            for cycle in _detect_cycles(node_dag):
                report.diagnostics.append(
                    Diagnostic("error", "SKILL_TREE_CYCLE", f_prog, f"$.skill_trees[{i}].nodes", f"Cycle in skill tree: {' -> '.join(cycle)}")
                )

    # 15. Banner probability & pool checks
    all_pullable_entities = set(characters) | set(weapons) | set(vehicles) | set(items)
    for bid, (rel_file, bnr) in collections["banners"].items():
        check_ref(bnr["pull_currency_id"], currencies, rel_file, "$.pull_currency_id", "currency")
        rates = bnr["rates"]
        rate_sum = rates["rarity_5_base"] + rates["rarity_4_base"] + rates["rarity_3_base"]
        if not math.isclose(rate_sum, 1.0, abs_tol=1e-6):
            report.diagnostics.append(
                Diagnostic("error", "BANNER_RATE_SUM", rel_file, "$.rates", f"Base rates must sum to 1.0, got {rate_sum:.8f}")
            )
        pity = bnr["pity"]
        if pity["soft_pity_start"] > pity["hard_pity_5_star"]:
            report.diagnostics.append(
                Diagnostic("error", "BANNER_PITY_BOUNDS", rel_file, "$.pity", "soft_pity_start must be <= hard_pity_5_star")
            )
        pools = bnr["pools"]
        overlap = set(pools["featured_5_star_ids"]) & set(pools["standard_5_star_ids"])
        if overlap:
            report.diagnostics.append(
                Diagnostic("error", "BANNER_POOL_OVERLAP", rel_file, "$.pools", f"Featured and standard 5-star pools overlap: {sorted(overlap)}")
            )
        for pool_name in ("featured_5_star_ids", "standard_5_star_ids", "featured_4_star_ids"):
            for i, ref in enumerate(pools[pool_name]):
                check_ref(ref, all_pullable_entities, rel_file, f"$.pools.{pool_name}[{i}]", "entity")
        for i, ref in enumerate(pools["standard_3_star_item_ids"]):
            check_ref(ref, items, rel_file, f"$.pools.standard_3_star_item_ids[{i}]", "item")

    # 16. Audio/Loc speaker refs
    if "audio_loc" in docs:
        al = docs["audio_loc"]
        f_al = doc_files["audio_loc"]
        for i, s in enumerate(al["strings"]):
            check_ref(s.get("speaker_character_id"), characters, f_al, f"$.strings[{i}].speaker_character_id", "character")

    # 17. Expansion pack migrations
    if "expansion_pack" in docs:
        ep = docs["expansion_pack"]
        f_ep = doc_files["expansion_pack"]
        for i, mig in enumerate(ep["migrations"]):
            if mig["to_version"] <= mig["from_version"]:
                report.diagnostics.append(Diagnostic("error", "MIGRATION_ORDER", f_ep, f"$.migrations[{i}]", "to_version must exceed from_version"))
            if mig["to_version"] > ep["save_schema_version"]:
                report.diagnostics.append(Diagnostic("error", "MIGRATION_TARGET", f_ep, f"$.migrations[{i}]", "to_version exceeds pack save_schema_version"))

    # 18. Steam export cameras
    if "steam_export" in docs:
        se = docs["steam_export"]
        f_se = doc_files["steam_export"]
        for i, cam in enumerate(se["store_capture_cameras"]):
            check_ref(cam["location_id"], locations, f_se, f"$.store_capture_cameras[{i}].location_id", "location")

    # 19. Populate engineering metrics report
    report.metrics = {
        "counts": {
            "regions": len(regions),
            "districts": len(districts),
            "biomes": len(biomes),
            "locations": len(locations),
            "factions": len(factions),
            "characters": len(characters),
            "weapons": len(weapons),
            "vehicles": len(vehicles),
            "banners": len(banners),
            "items": len(items),
            "currencies": len(currencies),
            "quests": len(docs["quest_graph"]["quests"]) if "quest_graph" in docs else 0,
            "canon_events": len(canon_events),
        },
        "world_partition_vram_baseline_mb": wp_vram_sum,
        "playtime_estimate_hours": {k: round(v, 3) for k, v in playtime_breakdown.items()},
        "ai_provenance": prov_summary,
    }
    return report
