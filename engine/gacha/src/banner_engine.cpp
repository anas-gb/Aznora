#include "aznora/gacha/banner_engine.hpp"
#include "aznora/core/json.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace aznora::gacha {

namespace {

std::vector<std::string> read_str_array(const core::JsonValue& v) {
    std::vector<std::string> out;
    for (const auto& el : v.as_array()) {
        out.push_back(el.as_string());
    }
    return out;
}

}  // namespace

BannerEngine BannerEngine::load_from_json(const std::filesystem::path& banner_path) {
    const auto doc = core::load_json_file(banner_path);
    BannerConfig cfg;
    cfg.id = doc.require_string("id");
    cfg.name = doc.require_string("name");
    cfg.pull_currency_id = doc.require_string("pull_currency_id");
    cfg.cost_per_pull = doc.require_i64("cost_per_pull");

    const auto& rates = doc.require("rates");
    cfg.rarity_5_base = rates.require_double("rarity_5_base");
    cfg.rarity_4_base = rates.require_double("rarity_4_base");
    cfg.rarity_3_base = rates.require_double("rarity_3_base");
    cfg.featured_share_on_5_star = rates.require_double("featured_share_on_5_star");

    const auto& pity = doc.require("pity");
    cfg.soft_pity_start = static_cast<int>(pity.require_i64("soft_pity_start"));
    cfg.soft_pity_step_rate = pity.require_double("soft_pity_step_rate");
    cfg.hard_pity_5_star = static_cast<int>(pity.require_i64("hard_pity_5_star"));
    cfg.hard_pity_4_star = static_cast<int>(pity.require_i64("hard_pity_4_star"));
    cfg.fifty_fifty_guarantee_enabled = pity.require_bool("fifty_fifty_guarantee_enabled");

    const auto& pools = doc.require("pools");
    cfg.featured_5_star_ids = read_str_array(pools.require("featured_5_star_ids"));
    cfg.standard_5_star_ids = read_str_array(pools.require("standard_5_star_ids"));
    cfg.featured_4_star_ids = read_str_array(pools.require("featured_4_star_ids"));
    cfg.standard_3_star_item_ids = read_str_array(pools.require("standard_3_star_item_ids"));

    return BannerEngine(std::move(cfg));
}

BannerEngine::BannerEngine(BannerConfig config) : cfg_(std::move(config)) {
    const double sum = cfg_.rarity_5_base + cfg_.rarity_4_base + cfg_.rarity_3_base;
    if (std::abs(sum - 1.0) > 1e-6) {
        throw std::runtime_error("Banner base rates must sum to 1.0");
    }
    if (cfg_.soft_pity_start > cfg_.hard_pity_5_star || cfg_.hard_pity_5_star < 1) {
        throw std::runtime_error("Invalid banner pity bounds");
    }
    if (cfg_.featured_5_star_ids.empty() || cfg_.standard_5_star_ids.empty() ||
        cfg_.featured_4_star_ids.empty() || cfg_.standard_3_star_item_ids.empty()) {
        throw std::runtime_error("Banner reward pools must be non-empty");
    }
}

double BannerEngine::effective_5_star_rate(int current_pity_before_pull) const noexcept {
    const int pull_index = current_pity_before_pull + 1;
    if (pull_index >= cfg_.hard_pity_5_star) {
        return 1.0;
    }
    if (pull_index >= cfg_.soft_pity_start) {
        const int steps = pull_index - cfg_.soft_pity_start + 1;
        return std::min(1.0, cfg_.rarity_5_base + cfg_.soft_pity_step_rate * static_cast<double>(steps));
    }
    return cfg_.rarity_5_base;
}

PullRecord BannerEngine::pull_once(core::DeterministicRng& rng, BannerState& state) const {
    const int pity5_next = state.pity_5_star + 1;
    const int pity4_next = state.pity_4_star + 1;
    const double rate5 = effective_5_star_rate(state.pity_5_star);
    const double roll = rng.next_unit_double();

    PullRecord rec;
    rec.pull_number = ++state.total_pulls;
    rec.pity_5_at_drop = pity5_next;

    if (pity5_next >= cfg_.hard_pity_5_star || roll < rate5) {
        rec.rarity = 5;
        rec.was_hard_pity = (pity5_next >= cfg_.hard_pity_5_star);
        bool win_featured = false;
        if (cfg_.fifty_fifty_guarantee_enabled && state.guaranteed_featured_5_star) {
            win_featured = true;
            state.guaranteed_featured_5_star = false;
        } else {
            win_featured = rng.next_unit_double() < cfg_.featured_share_on_5_star;
            if (cfg_.fifty_fifty_guarantee_enabled && !win_featured) {
                state.guaranteed_featured_5_star = true;
            }
        }
        rec.is_featured = win_featured;
        const auto& pool = win_featured ? cfg_.featured_5_star_ids : cfg_.standard_5_star_ids;
        rec.reward_id = pool[static_cast<std::size_t>(rng.next_bounded(pool.size()))];
        state.pity_5_star = 0;
        state.pity_4_star = 0;
        return rec;
    }

    if (pity4_next >= cfg_.hard_pity_4_star || roll < (rate5 + cfg_.rarity_4_base)) {
        rec.rarity = 4;
        rec.is_featured = true;
        rec.reward_id = cfg_.featured_4_star_ids[static_cast<std::size_t>(rng.next_bounded(cfg_.featured_4_star_ids.size()))];
        state.pity_5_star = pity5_next;
        state.pity_4_star = 0;
        return rec;
    }

    rec.rarity = 3;
    rec.reward_id = cfg_.standard_3_star_item_ids[static_cast<std::size_t>(rng.next_bounded(cfg_.standard_3_star_item_ids.size()))];
    state.pity_5_star = pity5_next;
    state.pity_4_star = pity4_next;
    return rec;
}

SimulationSummary BannerEngine::simulate_pulls(std::uint64_t count, std::uint64_t seed) const {
    core::DeterministicRng rng(seed);
    BannerState state;
    SimulationSummary summary;
    summary.total_pulls = count;
    summary.total_currency_spent = static_cast<std::int64_t>(count) * cfg_.cost_per_pull;

    for (std::uint64_t i = 0; i < count; ++i) {
        const auto rec = pull_once(rng, state);
        if (rec.rarity == 5) {
            ++summary.count_5_star;
            if (rec.is_featured) ++summary.count_5_star_featured;
            summary.max_pity_seen = std::max(summary.max_pity_seen, rec.pity_5_at_drop);
        } else if (rec.rarity == 4) {
            ++summary.count_4_star;
        } else {
            ++summary.count_3_star;
        }
    }

    if (summary.count_5_star > 0) {
        summary.avg_pulls_per_5_star = static_cast<double>(count) / static_cast<double>(summary.count_5_star);
    }
    return summary;
}

}  // namespace aznora::gacha
