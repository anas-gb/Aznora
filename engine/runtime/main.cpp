#include "aznora/core/arena.hpp"
#include "aznora/core/fixed_timestep.hpp"
#include "aznora/core/hash.hpp"
#include "aznora/core/job_system.hpp"
#include "aznora/core/json.hpp"
#include "aznora/core/lwc.hpp"
#include "aznora/core/rng.hpp"
#include "aznora/ecs/ecs.hpp"
#include "aznora/gacha/banner_engine.hpp"
#include "aznora/quest/quest_runtime.hpp"
#include "aznora/world/world_partition.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>

namespace {

struct VelocityComp {
    double vx = 0.0;
    double vy = 0.0;
    double vz = 0.0;
};

struct AgentMetaComp {
    aznora::core::StringId archetype = 0;
    aznora::world::SimTier tier = aznora::world::SimTier::Tier3Statistical;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        std::filesystem::path project_dir = (argc > 1) ? argv[1] : "samples/horizon_slice";
        const auto project_json = aznora::core::load_json_file(project_dir / "project.json");
        const auto& entries = project_json.require("entry_paths");

        std::cout << "=== Aznora Engine Runtime v0.2.0 (Phase 2 Core) ===\n";
        std::cout << "Project: " << project_json.require_string("name")
                  << " (" << project_json.require_string("id") << ")\n";
        std::cout << "Genre:   " << project_json.require_string("genre_mode")
                  << " | Style: " << project_json.require_string("style_mode")
                  << " | Net: " << project_json.require_string("network_mode") << "\n\n";

        // 1. World Partition + 4-Tier Simulation LOD
        const auto wp = aznora::world::WorldPartition::load_from_json(
            project_dir / entries.require_string("world_partition"),
            project_dir / entries.require_string("traffic_crowd"));
        std::cout << "[World] " << wp.world_id()
                  << " | Grid " << wp.region_size_m() << "/" << wp.cell_size_m() << "/" << wp.sector_size_m() << "m"
                  << " | Regions: " << wp.regions().size() << "\n";

        // 2. QuestGraph + Canon Bible
        auto quests = aznora::quest::QuestRuntime::load_from_json(
            project_dir / entries.require_string("quest_graph"),
            project_dir / entries.require_string("canon_bible"));
        std::cout << "[Quest] " << quests.campaign_title()
                  << " | Quests: " << quests.quest_count()
                  << " | Est. Playtime: " << std::fixed << std::setprecision(3)
                  << quests.total_estimated_hours() << " hrs\n";

        // 3. Deterministic Gacha Simulation (10,000 pulls)
        const std::filesystem::path banners_dir = project_dir / entries.require_string("banners_dir");
        for (const auto& entry : std::filesystem::directory_iterator(banners_dir)) {
            if (entry.path().extension() != ".json") continue;
            const auto banner = aznora::gacha::BannerEngine::load_from_json(entry.path());
            const auto sim = banner.simulate_pulls(10000, 20261225ULL);
            std::cout << "[Gacha] " << banner.config().name << " (10,000 pulls): "
                      << "5*=" << sim.count_5_star
                      << " (featured=" << sim.count_5_star_featured << "), "
                      << "4*=" << sim.count_4_star
                      << ", max_pity=" << sim.max_pity_seen
                      << ", avg_pulls/5*=" << std::setprecision(2) << sim.avg_pulls_per_5_star << "\n";
        }

        // 4. 10,000-Agent Open-World SoA ECS + JobSystem Benchmark
        constexpr std::size_t kAgentCount = 10000;
        aznora::ecs::Registry ecs;
        ecs.reserve_entities(kAgentCount);
        aznora::core::DeterministicRng rng(987654321ULL);
        for (std::size_t i = 0; i < kAgentCount; ++i) {
            const auto e = ecs.create();
            ecs.emplace<aznora::core::LwcTransform>(
                e,
                aznora::core::LwcTransform{
                    {rng.next_unit_double() * 8000.0 - 4000.0, 0.0, rng.next_unit_double() * 8000.0 - 4000.0},
                    {},
                    {1.0, 1.0, 1.0}
                });
            ecs.emplace<VelocityComp>(e, VelocityComp{rng.next_unit_double() * 14.0 - 7.0, 0.0, rng.next_unit_double() * 14.0 - 7.0});
            ecs.emplace<AgentMetaComp>(e, AgentMetaComp{aznora::core::make_string_id("chr_commuter_a"), aznora::world::SimTier::Tier3Statistical});
        }

        aznora::core::JobSystem jobs;
        aznora::core::FrameArena arena(1024 * 64);
        aznora::core::FixedTimestepClock clock(60.0);
        const aznora::core::Vec3d viewer{142.5, 4.0, -88.2};
        std::size_t tier_counts[4]{0, 0, 0, 0};

        const auto t0 = std::chrono::steady_clock::now();
        constexpr int kTicks = 60;
        for (int tick = 0; tick < kTicks; ++tick) {
            arena.reset();
            (void)clock.advance(1.0 / 60.0);
            const double dt = clock.step_seconds();
            ecs.each<aznora::core::LwcTransform, VelocityComp, AgentMetaComp>(
                [&](aznora::ecs::Entity, aznora::core::LwcTransform& tr, const VelocityComp& v, AgentMetaComp& m) {
                    tr.position.x += v.vx * dt;
                    tr.position.z += v.vz * dt;
                    m.tier = wp.classify_sim_tier(viewer, tr.position);
                });
        }
        ecs.each<AgentMetaComp>([&](aznora::ecs::Entity, const AgentMetaComp& m) {
            ++tier_counts[static_cast<std::size_t>(m.tier)];
        });
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

        std::cout << "[ECS]   Simulated " << kAgentCount << " LWC agents x " << kTicks
                  << " ticks (60Hz) in " << std::setprecision(2) << ms << " ms"
                  << " (" << (ms / kTicks) << " ms/tick) | Workers: " << jobs.worker_count() << "\n";
        std::cout << "[LOD]   T0=" << tier_counts[0] << " T1=" << tier_counts[1]
                  << " T2=" << tier_counts[2] << " T3=" << tier_counts[3] << "\n";
        std::cout << "[OK]    Aznora Phase 2 deterministic core runtime completed cleanly.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[ERROR] " << ex.what() << "\n";
        return 1;
    }
}
