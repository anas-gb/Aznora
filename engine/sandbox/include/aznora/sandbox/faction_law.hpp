#pragma once

#include "aznora/sandbox/event_bus.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace aznora::sandbox {

struct FactionDef {
    std::string id;
    std::string name;
    std::string archetype;
    bool is_law_authority = false;
};

struct CrimeRule {
    std::string event_type;
    std::int64_t heat_gain = 0;
    bool witness_required = true;
    double report_delay_seconds = 0.0;
    double detection_radius_m = 0.0;
};

struct HeatTierDef {
    int tier = 0;
    std::string label;
    std::int64_t min_heat_score = 0;
    double evasion_cooldown_seconds = 0.0;
    std::string dispatch_faction_id;
    std::vector<std::string> unit_character_ids;
    std::vector<std::string> unit_vehicle_ids;
    int max_concurrent_units = 0;
    bool lethal_force_authorized = false;
};

struct HeatState {
    double heat_score = 0.0;
    int active_tier = 0;
    double time_out_of_sight_s = 0.0;
    bool has_line_of_sight = false;
    int dispatched_units = 0;
    bool lethal_authorized = false;
};

/// Systemic faction diplomacy, crime reporting, and GTA-style wanted/heat escalation engine.
class FactionLawEngine {
public:
    static FactionLawEngine load_from_json(const std::filesystem::path& faction_law_path);

    /// Handles a systemic world event and escalates wanted heat if crime rules match.
    void process_event(const SystemicEvent& ev);

    /// Advances evasion cooldown & heat decay at fixed timestep.
    void tick(double dt_seconds, bool player_spotted_by_law);

    void clear_heat() noexcept;
    void apply_standing_delta(const std::string& faction_a, const std::string& faction_b, int delta);

    [[nodiscard]] int get_standing(const std::string& faction_a, const std::string& faction_b) const;
    [[nodiscard]] const HeatState& heat_state() const noexcept { return heat_; }
    [[nodiscard]] const HeatTierDef* current_heat_tier_def() const noexcept;
    [[nodiscard]] std::size_t faction_count() const noexcept { return factions_.size(); }
    [[nodiscard]] const std::vector<HeatTierDef>& heat_tiers() const noexcept { return heat_tiers_; }

private:
    static std::string pair_key(const std::string& a, const std::string& b);
    void recompute_tier() noexcept;

    std::unordered_map<std::string, FactionDef> factions_;
    std::unordered_map<std::string, int> standings_;
    std::unordered_map<std::string, CrimeRule> crime_rules_;
    std::vector<HeatTierDef> heat_tiers_;
    HeatState heat_{};
};

}  // namespace aznora::sandbox
