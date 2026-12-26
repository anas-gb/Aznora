#include "aznora/core/arena.hpp"
#include "aznora/core/fixed_timestep.hpp"
#include "aznora/core/hash.hpp"
#include "aznora/core/hot_reloader.hpp"
#include "aznora/core/job_system.hpp"
#include "aznora/core/json.hpp"
#include "aznora/core/lwc.hpp"
#include "aznora/core/rng.hpp"
#include "aznora/ecs/ecs.hpp"
#include "aznora/gacha/banner_engine.hpp"
#include "aznora/quest/quest_runtime.hpp"
#include "aznora/world/world_partition.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failed;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void run_test(const char* name, void (*fn)()) {
    const int before = g_failed;
    fn();
    if (g_failed == before) {
        std::cout << "[PASS] " << name << "\n";
        ++g_passed;
    } else {
        std::cout << "[FAIL] " << name << "\n";
    }
}

const std::filesystem::path kSliceDir = std::filesystem::path(AZNORA_SOURCE_DIR) / "samples" / "horizon_slice";

void test_lwc_floating_origin_and_fixed_point() {
    const aznora::core::Vec3d cam{50000.1234, 12.5, -48200.5678};
    const aznora::core::Vec3d obj{50001.1234, 14.5, -48199.5678};
    const auto rel = aznora::core::to_render_relative(obj, cam);
    CHECK(std::abs(rel.x - 1.0f) < 1e-5f);
    CHECK(std::abs(rel.y - 2.0f) < 1e-5f);
    CHECK(std::abs(rel.z - 1.0f) < 1e-5f);

    const auto fixed = aznora::core::to_fixed_0_1mm(obj);
    const auto back = aznora::core::from_fixed_0_1mm(fixed);
    CHECK(std::abs(back.x - obj.x) < 1e-4);
    CHECK(std::abs(back.z - obj.z) < 1e-4);
}

void test_deterministic_rng_reproducible() {
    aznora::core::DeterministicRng a(424242ULL);
    aznora::core::DeterministicRng b(424242ULL);
    for (int i = 0; i < 1000; ++i) {
        CHECK(a.next_u64() == b.next_u64());
    }
}

void test_frame_arena_and_fixed_clock() {
    aznora::core::FrameArena arena(1024);
    int* x = arena.emplace<int>(77);
    CHECK(*x == 77);
    CHECK(arena.used_bytes() >= sizeof(int));
    arena.reset();
    CHECK(arena.used_bytes() == 0);

    aznora::core::FixedTimestepClock clock(60.0);
    CHECK(clock.advance(1.0 / 60.0) == 1);
    CHECK(clock.advance(5.0) == 8);  // spiral-of-death clamped
}

void test_job_system_parallel_for() {
    aznora::core::JobSystem jobs(4);
    constexpr std::size_t kN = 10000;
    std::vector<int> vals(kN, 0);
    jobs.parallel_for(kN, 250, [&](std::size_t begin, std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
            vals[i] = static_cast<int>(i + 1);
        }
    });
    const long long sum = std::accumulate(vals.begin(), vals.end(), 0LL);
    CHECK(sum == static_cast<long long>(kN) * (kN + 1) / 2);
}

void test_soa_ecs_generational_safety() {
    aznora::ecs::Registry ecs;
    const auto e1 = ecs.create();
    ecs.emplace<int>(e1, 100);
    CHECK(ecs.is_alive(e1));
    CHECK(ecs.get<int>(e1) == 100);

    ecs.destroy(e1);
    CHECK(!ecs.is_alive(e1));

    const auto e2 = ecs.create();
    CHECK(e2.index == e1.index);
    CHECK(e2.generation != e1.generation);  // stale handle protected!
    CHECK(!ecs.is_alive(e1));
    CHECK(ecs.is_alive(e2));
    ecs.emplace<int>(e2, 200);
    ecs.emplace<double>(e2, 3.5);

    int visited = 0;
    ecs.each<int, double>([&](aznora::ecs::Entity, int v, double d) {
        CHECK(v == 200);
        CHECK(std::abs(d - 3.5) < 1e-9);
        ++visited;
    });
    CHECK(visited == 1);
}

void test_json_parser_and_hot_reloader() {
    const auto v = aznora::core::parse_json(R"({"name":"Aznora","ok":true,"arr":[1,2.5,-3],"u":"\u0041"})");
    CHECK(v.require_string("name") == "Aznora");
    CHECK(v.require_bool("ok") == true);
    CHECK(v.require("arr").as_array().size() == 3);
    CHECK(v.require_string("u") == "A");

    bool threw = false;
    try {
        (void)aznora::core::parse_json("{bad}");
    } catch (...) {
        threw = true;
    }
    CHECK(threw);

    const auto tmp = std::filesystem::temp_directory_path() / "aznora_hot_reload_test.json";
    {
        std::ofstream ofs(tmp);
        ofs << "{\"v\":1}";
    }
    int reloads = 0;
    aznora::core::HotReloader hr;
    hr.watch(tmp, [&](const std::filesystem::path&) { ++reloads; });
    CHECK(hr.poll() == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    {
        std::ofstream ofs(tmp);
        ofs << "{\"v\":2}";
    }
    CHECK(hr.poll() == 1);
    CHECK(reloads == 1);
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}

void test_world_partition_streaming_and_tiers() {
    const auto wp = aznora::world::WorldPartition::load_from_json(
        kSliceDir / "world" / "world_partition.json",
        kSliceDir / "world" / "traffic_crowd.json");
    CHECK(wp.cell_size_m() == 128);
    CHECK(wp.world_to_cell({130.0, 0.0, -10.0}) == (aznora::world::CellCoord{1, -1}));

    const auto s_active = wp.evaluate_cell_streaming({0, 0, 0}, {100, 0, 0}, aznora::world::StreamingState::Unloaded);
    CHECK(s_active == aznora::world::StreamingState::Active);

    // Hysteresis keeps cell Active within unload margin (384 + 64 = 448)
    const auto s_hyst = wp.evaluate_cell_streaming({0, 0, 0}, {420, 0, 0}, aznora::world::StreamingState::Active);
    CHECK(s_hyst == aznora::world::StreamingState::Active);

    const auto s_far = wp.evaluate_cell_streaming({0, 0, 0}, {2000, 0, 0}, aznora::world::StreamingState::Unloaded);
    CHECK(s_far == aznora::world::StreamingState::Unloaded);

    CHECK(wp.classify_sim_tier({0, 0, 0}, {50, 0, 0}) == aznora::world::SimTier::Tier0Hero);
    CHECK(wp.classify_sim_tier({0, 0, 0}, {300, 0, 0}) == aznora::world::SimTier::Tier1Near);
    CHECK(wp.classify_sim_tier({0, 0, 0}, {800, 0, 0}) == aznora::world::SimTier::Tier2Mid);
    CHECK(wp.classify_sim_tier({0, 0, 0}, {3000, 0, 0}) == aznora::world::SimTier::Tier3Statistical);
}

void test_gacha_engine_pity_and_determinism() {
    const auto banner = aznora::gacha::BannerEngine::load_from_json(kSliceDir / "gacha" / "banner_volt_ronin.json");
    const auto s1 = banner.simulate_pulls(10000, 123456ULL);
    const auto s2 = banner.simulate_pulls(10000, 123456ULL);
    CHECK(s1.count_5_star == s2.count_5_star);
    CHECK(s1.count_5_star_featured == s2.count_5_star_featured);
    CHECK(s1.max_pity_seen <= 90);
    CHECK(s1.count_5_star > 100);  // soft/hard pity ensures healthy 5-star rate (~1.6% effective)
    CHECK(std::abs(banner.effective_5_star_rate(89) - 1.0) < 1e-9);
}

void test_quest_runtime_progression_and_canon() {
    auto qr = aznora::quest::QuestRuntime::load_from_json(
        kSliceDir / "quests" / "quest_graph.json",
        kSliceDir / "canon" / "canon_bible.json");
    CHECK(qr.quest_count() == 2);
    CHECK(qr.state_of("qst_pier_rendezvous") == aznora::quest::QuestState::Available);
    CHECK(qr.state_of("qst_harbor_heat_escape") == aznora::quest::QuestState::Locked);
    CHECK(!qr.complete_quest("qst_harbor_heat_escape"));
    CHECK(qr.complete_quest("qst_pier_rendezvous"));
    // Still locked until cipher item is granted
    CHECK(qr.state_of("qst_harbor_heat_escape") == aznora::quest::QuestState::Locked);
    qr.grant_item("itm_cipher_key");
    CHECK(qr.state_of("qst_harbor_heat_escape") == aznora::quest::QuestState::Available);
    CHECK(qr.complete_quest("qst_harbor_heat_escape"));
    CHECK(qr.state_of("qst_harbor_heat_escape") == aznora::quest::QuestState::Completed);
    CHECK(std::abs(qr.total_estimated_hours() - 0.712) < 0.005);
}

}  // namespace

int main() {
    run_test("lwc_floating_origin_and_fixed_point", test_lwc_floating_origin_and_fixed_point);
    run_test("deterministic_rng_reproducible", test_deterministic_rng_reproducible);
    run_test("frame_arena_and_fixed_clock", test_frame_arena_and_fixed_clock);
    run_test("job_system_parallel_for", test_job_system_parallel_for);
    run_test("soa_ecs_generational_safety", test_soa_ecs_generational_safety);
    run_test("json_parser_and_hot_reloader", test_json_parser_and_hot_reloader);
    run_test("world_partition_streaming_and_tiers", test_world_partition_streaming_and_tiers);
    run_test("gacha_engine_pity_and_determinism", test_gacha_engine_pity_and_determinism);
    run_test("quest_runtime_progression_and_canon", test_quest_runtime_progression_and_canon);

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
