#include "aznora/combat/combat_engine.hpp"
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
#include "aznora/net/interest_manager.hpp"
#include "aznora/quest/quest_runtime.hpp"
#include "aznora/render/async_hlod_streamer.hpp"
#include "aznora/physics/physics_world.hpp"
#include "aznora/render/world_hlod_streamer.hpp"
#include "aznora/render/render_contract.hpp"
#include "aznora/sandbox/event_bus.hpp"
#include "aznora/sandbox/faction_law.hpp"
#include "aznora/vehicles/vehicle_sim.hpp"
#include "aznora/world/city_runtime.hpp"
#include "aznora/world/world_partition.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>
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

void test_physics_world_double_precision_and_contacts() {
    aznora::physics::PhysicsWorld world;
    const auto floor = world.create_body({{}, {}, 1.0, 0.0, 0.0});
    const auto falling = world.create_body({{0.0, 1.5, 0.0}, {0.0, -1.0, 0.0}, 1.0, 1.0, 0.0});
    CHECK(world.body_count() == 2);
    CHECK(world.body({}) == nullptr);
    CHECK(world.body(floor) != nullptr);

    world.step(1.0 / 60.0);
    const auto* body = world.body(falling);
    CHECK(body != nullptr);
    CHECK(body->position.y >= 1.89);
    CHECK(body->velocity.y >= 0.0);

    aznora::physics::PhysicsWorld first({0.0, 0.0, 0.0});
    aznora::physics::PhysicsWorld second({0.0, 0.0, 0.0});
    const aznora::physics::BodyDescription moving{{12000.25, 0.0, -8500.0}, {3.0, 0.0, -2.0}, 0.5, 2.0, 0.25};
    const auto first_id = first.create_body(moving);
    const auto second_id = second.create_body(moving);
    first.step(1.0 / 60.0);
    second.step(1.0 / 60.0);
    CHECK(first.body(first_id)->position.x == second.body(second_id)->position.x);
    CHECK(first.body(first_id)->position.z == second.body(second_id)->position.z);

    bool rejected_invalid_step = false;
    try {
        world.step(0.0);
    } catch (const std::invalid_argument&) {
        rejected_invalid_step = true;
    }
    CHECK(rejected_invalid_step);

    bool rejected_invalid_body = false;
    try {
        (void)world.create_body({{}, {}, -1.0, 1.0, 0.0});
    } catch (const std::invalid_argument&) {
        rejected_invalid_body = true;
    }
    CHECK(rejected_invalid_body);
}

void test_dual_aesthetic_render_contract() {
    const aznora::core::LwcTransform transform{
        {50001.125, 14.5, -48199.5},
        {10.0, 90.0, 0.0},
        {1.0, 2.0, 1.0}
    };
    const aznora::render::MaterialStyleOverrides material{0.25, 0.6, 2.0};
    const auto instance = aznora::render::make_render_instance(
        transform, {50000.125, 12.5, -48200.5}, aznora::render::StyleMode::Hybrid, material);
    CHECK(instance.position.x == 1.0f);
    CHECK(instance.position.y == 2.0f);
    CHECK(instance.position.z == 1.0f);
    CHECK(instance.rotation_degrees.y == 90.0f);
    CHECK(instance.scale.y == 2.0f);
    CHECK(instance.style == aznora::render::StyleMode::Hybrid);
    CHECK(instance.material.is_valid());
    CHECK((!aznora::render::MaterialStyleOverrides{1.1, 0.5, 1.0}.is_valid()));
    const auto hybrid = aznora::render::select_pipeline(instance.style, instance.material);
    CHECK(hybrid.pbr_pass && hybrid.anime_cel_pass);
    CHECK(hybrid.pbr_weight == 0.5f && hybrid.anime_cel_weight == 0.5f);
    CHECK(hybrid.outline_width_pixels == 2.0f);
    const auto realistic = aznora::render::select_pipeline(
        aznora::render::StyleMode::RealisticPbr, instance.material);
    CHECK(realistic.pbr_pass && !realistic.anime_cel_pass);
    CHECK(realistic.outline_width_pixels == 0.0f);
}

void test_spatial_interest_membership_and_limits() {
    aznora::net::InterestManager manager({5.0, 10.0, 2});
    manager.upsert_entity(7, {-1.0, 0.0, 0.0});
    manager.upsert_entity(2, {1.0, 0.0, 0.0});
    manager.upsert_entity(3, {4.0, 0.0, 0.0});
    manager.upsert_entity(4, {10.1, 0.0, 0.0});

    const auto entered = manager.update_client(1, {0.0, 0.0, 0.0});
    CHECK(entered.entered == (std::vector<std::uint64_t>{2, 7}));
    CHECK(entered.exited.empty());
    CHECK(manager.subscriptions(1).size() == 2);

    const auto unchanged = manager.update_client(1, {0.0, 0.0, 0.0});
    CHECK(unchanged.entered.empty() && unchanged.exited.empty());
    manager.upsert_entity(2, {50.0, 0.0, 0.0});
    manager.remove_entity(7);
    const auto exited = manager.update_client(1, {0.0, 0.0, 0.0});
    CHECK(exited.exited == (std::vector<std::uint64_t>{2, 7}));
    CHECK(manager.remove_client(1));
    CHECK(!manager.remove_client(1));

    bool rejected_infinite_position = false;
    try {
        manager.upsert_entity(9, {std::numeric_limits<double>::infinity(), 0.0, 0.0});
    } catch (const std::invalid_argument&) {
        rejected_infinite_position = true;
    }
    CHECK(rejected_infinite_position);
}

void test_async_hlod_priority_budget_and_lifecycle() {
    aznora::render::AsyncHlodStreamer streamer([](const std::string& cell_id) {
        return cell_id != "failed";
    });
    CHECK(streamer.request({"low", 1.0, 5}));
    CHECK(streamer.request({"middle", 5.0, 5}));
    CHECK(streamer.request({"high", 9.0, 5}));
    CHECK(streamer.dispatch(10, 2) == 2);
    CHECK(streamer.state("high") == aznora::render::HlodState::Loading);
    CHECK(streamer.state("middle") == aznora::render::HlodState::Loading);
    CHECK(streamer.state("low") == aznora::render::HlodState::Queued);

    for (int i = 0; i < 100 && streamer.loading_count() != 0; ++i) {
        (void)streamer.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)streamer.poll();
    CHECK(streamer.loading_count() == 0);
    CHECK(streamer.state("high") == aznora::render::HlodState::Resident);
    CHECK(streamer.state("middle") == aznora::render::HlodState::Resident);
    CHECK(streamer.dispatch(5, 1) == 1);
    for (int i = 0; i < 100 && streamer.loading_count() != 0; ++i) {
        (void)streamer.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)streamer.poll();
    CHECK(streamer.state("low") == aznora::render::HlodState::Resident);

    CHECK(streamer.request({"failed", 2.0, 1}));
    CHECK(streamer.dispatch(1, 1) == 1);
    for (int i = 0; i < 100 && streamer.loading_count() != 0; ++i) {
        (void)streamer.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)streamer.poll();
    CHECK(streamer.state("failed") == aznora::render::HlodState::Failed);
    CHECK(streamer.unload("failed"));
    CHECK(streamer.pending_count() == 0);
}

void test_hlod_memory_budget_and_world_partition_integration() {
    aznora::render::AsyncHlodStreamer budgeted([](const std::string&) { return true; }, 10);
    CHECK(budgeted.request({"large", 2.0, 8}));
    CHECK(budgeted.request({"small", 1.0, 5}));
    CHECK(budgeted.dispatch(20, 2) == 1);
    CHECK(budgeted.reserved_bytes() == 8);
    for (int i = 0; i < 100 && budgeted.loading_count() != 0; ++i) {
        (void)budgeted.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)budgeted.poll();
    CHECK(budgeted.resident_bytes() == 8);
    CHECK(budgeted.reserved_bytes() == 0);
    CHECK(budgeted.dispatch(20, 1) == 0);
    CHECK(budgeted.unload("large"));
    CHECK(budgeted.resident_bytes() == 0);
    CHECK(budgeted.dispatch(20, 1) == 1);
    for (int i = 0; i < 100 && budgeted.loading_count() != 0; ++i) {
        (void)budgeted.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)budgeted.poll();
    CHECK(budgeted.resident_bytes() == 5);

    const auto partition = aznora::world::WorldPartition::load_from_json(
        kSliceDir / "world" / "world_partition.json",
        kSliceDir / "world" / "traffic_crowd.json");
    aznora::render::WorldHlodStreamer world_streamer(
        partition, [](const std::string&) { return true; }, 1024);
    const std::vector<aznora::render::HlodCellInput> cells{
        {"near-cell", {100.0, 0.0, 0.0}, 512},
        {"far-cell", {2000.0, 0.0, 0.0}, 512}
    };
    world_streamer.update({0.0, 0.0, 0.0}, cells);
    CHECK(world_streamer.streaming_state("near-cell") == aznora::world::StreamingState::Active);
    CHECK(world_streamer.streaming_state("far-cell") == aznora::world::StreamingState::Unloaded);
    CHECK(world_streamer.dispatch(1024, 2) == 1);
    for (int i = 0; i < 100 && world_streamer.resident_bytes() == 0; ++i) {
        (void)world_streamer.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)world_streamer.poll();
    CHECK(world_streamer.hlod_state("near-cell") == aznora::render::HlodState::Resident);
    CHECK(world_streamer.resident_bytes() == 512);

    world_streamer.update({2000.0, 0.0, 0.0}, cells);
    CHECK(world_streamer.streaming_state("near-cell") == aznora::world::StreamingState::Unloaded);
    CHECK(world_streamer.resident_bytes() == 0);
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

void test_city_lane_simulation_and_override_aware_generation() {
    const auto biome = kSliceDir / "world" / "city_biome.json";
    auto first = aznora::world::CityRuntime::load_from_json(biome);
    auto second = aznora::world::CityRuntime::load_from_json(biome);
    CHECK(first.lanes().size() == 6);
    CHECK(first.manual_override_count() == 1);

    const auto blocks_a = first.generate_blocks(20261225ULL, 64.0);
    const auto blocks_b = first.generate_blocks(20261225ULL, 64.0);
    CHECK(!blocks_a.empty());
    CHECK(blocks_a.size() == blocks_b.size());
    for (std::size_t i = 0; i < blocks_a.size() && i < blocks_b.size(); ++i) {
        CHECK(blocks_a[i].id == blocks_b[i].id);
        CHECK(blocks_a[i].biome_id == blocks_b[i].biome_id);
        CHECK(blocks_a[i].height_m == blocks_b[i].height_m);
    }
    const aznora::core::Vec3d locked_landmark{142.5, 4.0, -88.2};
    for (const auto& block : blocks_a) {
        CHECK(block.center.horizontal_distance_sq(locked_landmark) > 64.0 * 64.0 * 0.75 * 0.75);
    }

    const auto roads = first.generate_roads(64.0);
    CHECK(!roads.empty());
    for (const auto& road : roads) {
        const double dx = road.end.x - road.start.x;
        const double dz = road.end.z - road.start.z;
        const double t = std::clamp(
            ((locked_landmark.x - road.start.x) * dx +
             (locked_landmark.z - road.start.z) * dz) / (dx * dx + dz * dz),
            0.0, 1.0);
        const double nearest_x = road.start.x + t * dx;
        const double nearest_z = road.start.z + t * dz;
        const double offset_x = locked_landmark.x - nearest_x;
        const double offset_z = locked_landmark.z - nearest_z;
        CHECK(offset_x * offset_x + offset_z * offset_z >= 8.0 * 8.0);
    }

    first.set_viewer({120.0, 4.0, -60.0});
    second.set_viewer({120.0, 4.0, -60.0});
    CHECK(first.spawn_agents(aznora::world::CityAgentKind::Pedestrian, 1000, 44) == 1);
    CHECK(second.spawn_agents(aznora::world::CityAgentKind::Pedestrian, 1000, 44) == 1);
    first.tick(1.0 / 60.0);
    second.tick(1.0 / 60.0);
    CHECK(first.agents().size() == second.agents().size());
    std::size_t promoted = 0;
    for (std::size_t i = 0; i < first.agents().size(); ++i) {
        CHECK(first.agents()[i].id == second.agents()[i].id);
        CHECK(first.agents()[i].position.x == second.agents()[i].position.x);
        CHECK(first.agents()[i].position.z == second.agents()[i].position.z);
        if (first.agents()[i].tier != aznora::world::CitySimTier::Statistical) {
            ++promoted;
        }
    }
    CHECK(promoted <= first.promotion_budget_per_tick());

    bool rejected_bad_radii = false;
    try {
        first.set_tier_radii({100.0, 50.0, 1200.0});
    } catch (const std::invalid_argument&) {
        rejected_bad_radii = true;
    }
    CHECK(rejected_bad_radii);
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

void test_sandbox_event_bus_and_wanted_heat() {
    auto law = aznora::sandbox::FactionLawEngine::load_from_json(kSliceDir / "factions" / "faction_law.json");
    aznora::sandbox::EventBus bus;
    bus.subscribe([&](const aznora::sandbox::SystemicEvent& ev) { law.process_event(ev); });

    // Unwitnessed vehicle theft should NOT raise heat
    bus.publish({"vehicle_theft", 0, "chr_kaito_ren", {0, 0, 0}, 65.0, false, 1.0, 1.0});
    CHECK(bus.flush() == 1);
    CHECK(law.heat_state().active_tier == 0);

    // Witnessed theft raises heat to Tier 1 (60 >= 50)
    bus.publish({"vehicle_theft", 0, "chr_kaito_ren", {0, 0, 0}, 65.0, true, 2.0, 1.0});
    bus.flush();
    CHECK(law.heat_state().active_tier == 1);
    CHECK(!law.heat_state().lethal_authorized);

    // Heist alarm escalates to Tier 2 (240 >= 160) with lethal force
    bus.publish({"heist_alarm", 0, "chr_kaito_ren", {0, 0, 0}, 250.0, false, 3.0, 1.0});
    bus.flush();
    CHECK(law.heat_state().active_tier == 2);
    CHECK(law.heat_state().lethal_authorized);

    // Breaking LoS for evasion cooldown (45s) clears heat
    law.tick(20.0, false);
    CHECK(law.heat_state().active_tier == 2);
    law.tick(26.0, false);
    CHECK(law.heat_state().active_tier == 0);
}

void test_combat_frames_parry_emp_and_squad_swap() {
    const auto squad = aznora::combat::SquadConfig::load_from_json(kSliceDir / "config" / "squad_combat.json");
    const auto greatsword = aznora::combat::WeaponDef::load_from_json(kSliceDir / "weapons" / "storm_greatsword.json");
    const auto* heavy = greatsword.find_attack("slash_heavy_1");
    const auto* parry = greatsword.find_attack("parry_arc");
    CHECK(heavy != nullptr && parry != nullptr);

    aznora::combat::CombatantState atk{1480, 140, 140, 120, false, 0, 0, 0, nullptr, aznora::combat::ActionPhase::Idle, 0, 0};
    aznora::combat::CombatantState def{2000, 100, 100, 120, false, 0, 0, 0, nullptr, aznora::combat::ActionPhase::Idle, 0, 0};
    CHECK(aznora::combat::CombatEngine::start_attack(atk, *heavy));
    for (int i = 0; i < heavy->startup_frames; ++i) aznora::combat::CombatEngine::tick_60hz(atk);
    CHECK(atk.phase == aznora::combat::ActionPhase::Active);

    // Unblocked hit triggers EMP Overload + stagger break
    const auto hit = aznora::combat::CombatEngine::resolve_hit(atk, greatsword, *heavy, def, "thermal", squad);
    CHECK(hit.connected && !hit.parried);
    CHECK(hit.emp_vehicle_disable);
    CHECK(hit.stagger_broken);
    CHECK(hit.damage_dealt > 2000.0);

    // Active parry negates damage cleanly
    def.staggered = false;
    CHECK(aznora::combat::CombatEngine::start_attack(def, *parry));
    for (int i = 0; i < parry->startup_frames; ++i) aznora::combat::CombatEngine::tick_60hz(def);
    const auto parried = aznora::combat::CombatEngine::resolve_hit(atk, greatsword, *heavy, def, "thermal", squad);
    CHECK(parried.parried);
    CHECK(parried.damage_dealt == 0.0);

    // Squad swap enforces cooldown and grants invuln frames
    std::size_t active_slot = 0;
    double cd = 0.0;
    aznora::combat::CombatantState nova{};
    CHECK(aznora::combat::CombatEngine::try_swap_squad_member(1, active_slot, cd, nova, squad));
    CHECK(active_slot == 1 && nova.invuln_frames == squad.swap_invulnerability_frames);
    CHECK(!aznora::combat::CombatEngine::try_swap_squad_member(0, active_slot, cd, atk, squad));
}

void test_vehicle_kinematics_emp_and_destruction() {
    auto car = aznora::vehicles::VehicleSim::load_from_json(kSliceDir / "vehicles" / "vortex_gt.json");
    CHECK(car.enter_seat(0, "chr_nova_vega"));
    CHECK(!car.enter_seat(0, "chr_kaito_ren"));

    for (int i = 0; i < 60; ++i) car.tick(1.0 / 30.0, {1.0, 0.0, 0.0, false, false}, 1.0);
    const double dry_speed = car.speed_kmh();
    CHECK(dry_speed > 50.0);

    // Drift detection under steer + handbrake
    car.tick(1.0 / 30.0, {0.5, 0.0, 0.8, true, false}, 1.0);
    CHECK(car.is_drifting());

    // EMP disables acceleration
    car.set_emp_disabled(2.0);
    CHECK(car.is_emp_disabled());
    const double before_emp = car.speed_kmh();
    for (int i = 0; i < 30; ++i) car.tick(1.0 / 30.0, {1.0, 0.0, 0.0, false, true}, 1.0);
    CHECK(car.speed_kmh() < before_emp);

    // Critical engine damage destroys vehicle
    car.apply_zone_damage("engine", 500.0);
    CHECK(car.is_destroyed());
    CHECK(car.speed_kmh() == 0.0);
}

}  // namespace

int main() {
    run_test("lwc_floating_origin_and_fixed_point", test_lwc_floating_origin_and_fixed_point);
    run_test("physics_world_double_precision_and_contacts", test_physics_world_double_precision_and_contacts);
    run_test("dual_aesthetic_render_contract", test_dual_aesthetic_render_contract);
    run_test("spatial_interest_membership_and_limits", test_spatial_interest_membership_and_limits);
    run_test("async_hlod_priority_budget_and_lifecycle", test_async_hlod_priority_budget_and_lifecycle);
    run_test("hlod_memory_budget_and_world_partition_integration", test_hlod_memory_budget_and_world_partition_integration);
    run_test("deterministic_rng_reproducible", test_deterministic_rng_reproducible);
    run_test("frame_arena_and_fixed_clock", test_frame_arena_and_fixed_clock);
    run_test("job_system_parallel_for", test_job_system_parallel_for);
    run_test("soa_ecs_generational_safety", test_soa_ecs_generational_safety);
    run_test("json_parser_and_hot_reloader", test_json_parser_and_hot_reloader);
    run_test("world_partition_streaming_and_tiers", test_world_partition_streaming_and_tiers);
    run_test("city_lane_simulation_and_override_aware_generation", test_city_lane_simulation_and_override_aware_generation);
    run_test("gacha_engine_pity_and_determinism", test_gacha_engine_pity_and_determinism);
    run_test("quest_runtime_progression_and_canon", test_quest_runtime_progression_and_canon);
    run_test("sandbox_event_bus_and_wanted_heat", test_sandbox_event_bus_and_wanted_heat);
    run_test("combat_frames_parry_emp_and_squad_swap", test_combat_frames_parry_emp_and_squad_swap);
    run_test("vehicle_kinematics_emp_and_destruction", test_vehicle_kinematics_emp_and_destruction);

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
