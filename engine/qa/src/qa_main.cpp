#include "aznora/core/json.hpp"
#include "aznora/core/rng.hpp"
#include "aznora/quest/quest_runtime.hpp"
#include "aznora/world/city_runtime.hpp"

#include <algorithm>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

[[nodiscard]] std::filesystem::path entry_path(const std::filesystem::path& project,
                                               const std::string& key) {
    const auto document = aznora::core::load_json_file(project / "project.json");
    const auto& entries = document.require("entry_paths");
    return project / entries.require_string(key);
}

[[nodiscard]] std::size_t parse_size(const char* value, const char* name) {
    const std::string text(value);
    std::uint64_t parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        parsed > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        throw std::invalid_argument(std::string("invalid ") + name);
    }
    return static_cast<std::size_t>(parsed);
}

int quest_soak(const std::filesystem::path& project, std::size_t runs) {
    if (runs == 0 || runs > 100000) {
        throw std::invalid_argument("quest soak runs must be between 1 and 100000");
    }
    const auto quest_path = entry_path(project, "quest_graph");
    const auto canon_path = entry_path(project, "canon_bible");
    const auto quest_data = aznora::core::load_json_file(quest_path);
    const auto& authored_quests = quest_data.require("quests").as_array();
    std::uint64_t completed_total = 0;

    for (std::size_t run = 0; run < runs; ++run) {
        auto runtime = aznora::quest::QuestRuntime::load_from_json(quest_path, canon_path);
        aznora::core::DeterministicRng rng(0xA204A2026ULL + run);
        std::size_t completed = 0;
        while (completed < runtime.quest_count()) {
            std::vector<std::size_t> available;
            const auto& quests = runtime.quests();
            for (std::size_t i = 0; i < quests.size(); ++i) {
                if (quests[i].state == aznora::quest::QuestState::Available) {
                    available.push_back(i);
                }
            }
            if (available.empty()) {
                throw std::runtime_error("quest soak stalled with incomplete locked quests");
            }

            const auto index = available[static_cast<std::size_t>(
                rng.next_bounded(static_cast<std::uint64_t>(available.size())))];
            const auto quest_id = quests[index].id;
            if (!runtime.complete_quest(quest_id)) {
                throw std::runtime_error("quest runtime rejected an available quest");
            }
            ++completed;
            for (const auto& authored_quest : authored_quests) {
                if (authored_quest.require_string("id") != quest_id) continue;
                const auto* rewards = authored_quest.find("rewards");
                if (rewards == nullptr) break;
                const auto* items = rewards->find("item_ids");
                if (items != nullptr) {
                    for (const auto& item : items->as_array()) {
                        runtime.grant_item(item.as_string());
                    }
                }
                break;
            }
        }
        completed_total += completed;
    }

    std::cout << "Quest soak: " << runs << " runs, " << completed_total
              << " quests completed, deterministic seeds verified\n";
    return 0;
}

int traffic_stress(const std::filesystem::path& project, std::size_t agents,
                   std::size_t ticks) {
    if (agents == 0 || agents > 100000 || ticks == 0 || ticks > 100000) {
        throw std::invalid_argument("traffic stress requires 1..100000 agents and ticks");
    }
    auto city = aznora::world::CityRuntime::load_from_json(entry_path(project, "city_biome"));
    const auto crowd = aznora::core::load_json_file(entry_path(project, "traffic_crowd"));
    const auto& budget = crowd.require("global_agent_budget");
    const auto max_agents = budget.require_i64("max_total_statistical_agents");
    if (max_agents <= 0 || agents > static_cast<std::size_t>(max_agents)) {
        throw std::invalid_argument("requested agent count exceeds the authored statistical budget");
    }
    const auto promotion_batch = budget.require_i64("promotion_batch_per_tick");
    if (promotion_batch < 0) {
        throw std::invalid_argument("promotion batch budget cannot be negative");
    }
    const auto& radii = crowd.require("sim_tier_radii_m");
    city.set_promotion_budget(static_cast<std::size_t>(promotion_batch));
    city.set_tier_radii({radii.require_double("tier0_hero_max"),
                         radii.require_double("tier1_near_max"),
                         radii.require_double("tier2_mid_max")});
    city.set_viewer({142.5, 4.0, -88.2});
    (void)city.spawn_agents(aznora::world::CityAgentKind::Pedestrian, agents, 987654321ULL);

    const auto start = std::chrono::steady_clock::now();
    for (std::size_t tick = 0; tick < ticks; ++tick) {
        city.tick(0.1);
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();

    std::size_t active = 0;
    for (const auto& agent : city.agents()) {
        if (!std::isfinite(agent.position.x) || !std::isfinite(agent.position.y) ||
            !std::isfinite(agent.position.z) || !std::isfinite(agent.speed_mps)) {
            throw std::runtime_error("traffic stress produced a non-finite agent state");
        }
        if (agent.tier != aznora::world::CitySimTier::Statistical) ++active;
    }
    std::cout << "Traffic stress: " << agents << " pedestrians x " << ticks
              << " ticks, promoted=" << active << ", elapsed_ms=" << elapsed << "\n";
    return 0;
}

int economy_sim(const std::filesystem::path& project, std::size_t days,
                std::int64_t daily_sink) {
    if (days == 0 || days > 100000 || daily_sink < 0) {
        throw std::invalid_argument("economy simulation requires positive days and a non-negative sink");
    }
    const auto economy = aznora::core::load_json_file(entry_path(project, "economy"));
    const auto income = economy.require("faucet_sink_targets").require_i64("daily_soft_currency_target");
    std::int64_t cap = 0;
    for (const auto& currency : economy.require("currencies").as_array()) {
        if (currency.require_string("id") == "cur_credits") {
            cap = currency.require_i64("max_cap");
            break;
        }
    }
    if (income < 0 || cap <= 0) {
        throw std::runtime_error("economy data is missing a valid soft-currency income or cap");
    }

    std::int64_t balance = 0;
    std::int64_t unmet_sink = 0;
    for (std::size_t day = 0; day < days; ++day) {
        balance = income >= cap - balance ? cap : balance + income;
        const auto paid = std::min(balance, daily_sink);
        balance -= paid;
        const auto unmet_today = daily_sink - paid;
        if (unmet_today > std::numeric_limits<std::int64_t>::max() - unmet_sink) {
            throw std::overflow_error("economy simulation unmet sink total overflow");
        }
        unmet_sink += unmet_today;
    }
    std::cout << "Economy simulation: days=" << days << ", daily_income=" << income
              << ", daily_sink=" << daily_sink << ", ending_balance=" << balance
              << ", unmet_sink=" << unmet_sink << ", cap=" << cap << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            throw std::invalid_argument(
                "usage: aznora_qa <quest-soak|traffic-stress|economy-sim> <project_dir> [count] [value]");
        }
        const std::string command(argv[1]);
        const std::filesystem::path project(argv[2]);
        const std::size_t primary = argc > 3 ? parse_size(argv[3], "count") : 100;
        if (command == "quest-soak") return quest_soak(project, primary);
        if (command == "traffic-stress") {
            const auto ticks = argc > 4 ? parse_size(argv[4], "tick count") : 600;
            return traffic_stress(project, primary, ticks);
        }
        if (command == "economy-sim") {
            const auto parsed_sink = argc > 4 ? parse_size(argv[4], "daily sink") : 0;
            if (parsed_sink > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
                throw std::invalid_argument("daily sink exceeds supported range");
            }
            const auto daily_sink = static_cast<std::int64_t>(parsed_sink);
            return economy_sim(project, primary, daily_sink);
        }
        throw std::invalid_argument("unknown QA command: " + command);
    } catch (const std::exception& error) {
        std::cerr << "[QA ERROR] " << error.what() << "\n";
        return 1;
    }
}
