#pragma once

#include "aznora/core/rng.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace aznora::gacha {

struct BannerConfig {
    std::string id;
    std::string name;
    std::string pull_currency_id;
    std::int64_t cost_per_pull = 160;
    double rarity_5_base = 0.006;
    double rarity_4_base = 0.051;
    double rarity_3_base = 0.943;
    double featured_share_on_5_star = 0.5;
    int soft_pity_start = 74;
    double soft_pity_step_rate = 0.06;
    int hard_pity_5_star = 90;
    int hard_pity_4_star = 10;
    bool fifty_fifty_guarantee_enabled = true;
    std::vector<std::string> featured_5_star_ids;
    std::vector<std::string> standard_5_star_ids;
    std::vector<std::string> featured_4_star_ids;
    std::vector<std::string> standard_3_star_item_ids;
};

struct BannerState {
    int pity_5_star = 0;
    int pity_4_star = 0;
    bool guaranteed_featured_5_star = false;
    std::uint64_t total_pulls = 0;
};

struct PullRecord {
    std::uint64_t pull_number = 0;
    int rarity = 3;
    bool is_featured = false;
    bool was_hard_pity = false;
    int pity_5_at_drop = 0;
    std::string reward_id;
};

struct SimulationSummary {
    std::uint64_t total_pulls = 0;
    std::uint64_t count_5_star = 0;
    std::uint64_t count_5_star_featured = 0;
    std::uint64_t count_4_star = 0;
    std::uint64_t count_3_star = 0;
    int max_pity_seen = 0;
    double avg_pulls_per_5_star = 0.0;
    std::int64_t total_currency_spent = 0;
};

/// Deterministic auditable Gacha & Pity Engine matching banner.schema.json.
class BannerEngine {
public:
    static BannerEngine load_from_json(const std::filesystem::path& banner_path);
    explicit BannerEngine(BannerConfig config);

    [[nodiscard]] double effective_5_star_rate(int current_pity_before_pull) const noexcept;
    [[nodiscard]] PullRecord pull_once(core::DeterministicRng& rng, BannerState& state) const;
    [[nodiscard]] SimulationSummary simulate_pulls(std::uint64_t count, std::uint64_t seed) const;

    [[nodiscard]] const BannerConfig& config() const noexcept { return cfg_; }

private:
    BannerConfig cfg_;
};

}  // namespace aznora::gacha
