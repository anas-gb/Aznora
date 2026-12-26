#include "aznora/sandbox/faction_law.hpp"
#include "aznora/core/json.hpp"

#include <algorithm>
#include <cmath>

namespace aznora::sandbox {

std::string FactionLawEngine::pair_key(const std::string& a, const std::string& b) {
    return a < b ? (a + "|" + b) : (b + "|" + a);
}

FactionLawEngine FactionLawEngine::load_from_json(const std::filesystem::path& faction_law_path) {
    const auto doc = core::load_json_file(faction_law_path);
    FactionLawEngine eng;

    for (const auto& f : doc.require("factions").as_array()) {
        FactionDef def;
        def.id = f.require_string("id");
        def.name = f.require_string("name");
        def.archetype = f.require_string("archetype");
        def.is_law_authority = f.require_bool("is_law_authority");
        eng.factions_.emplace(def.id, std::move(def));
    }

    for (const auto& r : doc.require("relations").as_array()) {
        const std::string a = r.require_string("faction_a");
        const std::string b = r.require_string("faction_b");
        const int score = static_cast<int>(r.require_i64("standing_score"));
        eng.standings_[pair_key(a, b)] = std::clamp(score, -100, 100);
    }

    for (const auto& c : doc.require("crime_rules").as_array()) {
        CrimeRule rule;
        rule.event_type = c.require_string("event_type");
        rule.heat_gain = c.require_i64("heat_gain");
        rule.witness_required = c.require_bool("witness_required");
        rule.report_delay_seconds = c.require_double("report_delay_seconds");
        rule.detection_radius_m = c.require_double("detection_radius_m");
        eng.crime_rules_.emplace(rule.event_type, std::move(rule));
    }

    for (const auto& h : doc.require("heat_tiers").as_array()) {
        HeatTierDef def;
        def.tier = static_cast<int>(h.require_i64("tier"));
        def.label = h.require_string("label");
        def.min_heat_score = h.require_i64("min_heat_score");
        def.evasion_cooldown_seconds = h.require_double("evasion_cooldown_seconds");
        def.dispatch_faction_id = h.require_string("dispatch_faction_id");
        for (const auto& cid : h.require("unit_character_ids").as_array()) {
            def.unit_character_ids.push_back(cid.as_string());
        }
        for (const auto& vid : h.require("unit_vehicle_ids").as_array()) {
            def.unit_vehicle_ids.push_back(vid.as_string());
        }
        def.max_concurrent_units = static_cast<int>(h.require_i64("max_concurrent_units"));
        def.lethal_force_authorized = h.require_bool("lethal_force_authorized");
        eng.heat_tiers_.push_back(std::move(def));
    }

    std::sort(eng.heat_tiers_.begin(), eng.heat_tiers_.end(),
              [](const HeatTierDef& a, const HeatTierDef& b) { return a.min_heat_score < b.min_heat_score; });

    return eng;
}

void FactionLawEngine::process_event(const SystemicEvent& ev) {
    auto it = crime_rules_.find(ev.event_type);
    if (it == crime_rules_.end()) return;
    const CrimeRule& rule = it->second;
    if (rule.witness_required && !ev.has_witness) return;

    const double gain = static_cast<double>(rule.heat_gain) * std::max(0.0, ev.response_multiplier);
    heat_.heat_score = std::min(1000.0, heat_.heat_score + gain);
    heat_.time_out_of_sight_s = 0.0;
    heat_.has_line_of_sight = true;
    recompute_tier();
}

void FactionLawEngine::tick(double dt_seconds, bool player_spotted_by_law) {
    if (heat_.active_tier == 0 && heat_.heat_score <= 0.0) {
        heat_.has_line_of_sight = player_spotted_by_law;
        return;
    }

    heat_.has_line_of_sight = player_spotted_by_law;
    if (player_spotted_by_law) {
        heat_.time_out_of_sight_s = 0.0;
        return;
    }

    heat_.time_out_of_sight_s += dt_seconds;
    const HeatTierDef* def = current_heat_tier_def();
    if (def && heat_.time_out_of_sight_s >= def->evasion_cooldown_seconds) {
        clear_heat();
    }
}

void FactionLawEngine::clear_heat() noexcept {
    heat_ = HeatState{};
}

void FactionLawEngine::recompute_tier() noexcept {
    int new_tier = 0;
    int max_units = 0;
    bool lethal = false;
    for (const auto& def : heat_tiers_) {
        if (heat_.heat_score >= static_cast<double>(def.min_heat_score)) {
            new_tier = def.tier;
            max_units = def.max_concurrent_units;
            lethal = def.lethal_force_authorized;
        }
    }
    heat_.active_tier = new_tier;
    heat_.dispatched_units = max_units;
    heat_.lethal_authorized = lethal;
}

const HeatTierDef* FactionLawEngine::current_heat_tier_def() const noexcept {
    for (const auto& def : heat_tiers_) {
        if (def.tier == heat_.active_tier) return &def;
    }
    return nullptr;
}

void FactionLawEngine::apply_standing_delta(const std::string& faction_a, const std::string& faction_b, int delta) {
    const std::string key = pair_key(faction_a, faction_b);
    const int cur = standings_.contains(key) ? standings_.at(key) : 0;
    standings_[key] = std::clamp(cur + delta, -100, 100);
}

int FactionLawEngine::get_standing(const std::string& faction_a, const std::string& faction_b) const {
    auto it = standings_.find(pair_key(faction_a, faction_b));
    return it == standings_.end() ? 0 : it->second;
}

}  // namespace aznora::sandbox
