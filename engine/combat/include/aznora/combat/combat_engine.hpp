#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace aznora::combat {

struct AttackFrameDef {
    std::string id;
    std::string input_type;
    int startup_frames = 0;
    int active_frames = 1;
    int recovery_frames = 0;
    int parry_window_frames = 0;
    int cancel_start_frame = 0;
    double damage_multiplier = 1.0;
    double poise_damage = 0.0;
    int hitstop_frames = 0;
    double knockback_mps = 0.0;
    double camera_shake = 0.0;
    double stamina_cost = 0.0;

    [[nodiscard]] constexpr int total_frames() const noexcept {
        return startup_frames + active_frames + recovery_frames;
    }
};

struct BallisticsDef {
    bool present = false;
    int magazine_size = 0;
    double rpm = 0.0;
    double muzzle_velocity_mps = 0.0;
    double effective_range_m = 0.0;
    double reload_seconds = 0.0;
};

struct WeaponDef {
    std::string id;
    std::string name;
    std::string weapon_class;
    std::string element;
    double base_atk = 0.0;
    double poise_damage_multiplier = 1.0;
    double noise_radius_m = 0.0;
    BallisticsDef ballistics{};
    std::vector<AttackFrameDef> attacks;

    static WeaponDef load_from_json(const std::filesystem::path& path);
    [[nodiscard]] const AttackFrameDef* find_attack(const std::string& attack_id) const noexcept;
};

enum class ActionPhase : std::uint8_t {
    Idle = 0,
    Startup = 1,
    Active = 2,
    Recovery = 3
};

struct CombatantState {
    double hp = 1000.0;
    double poise = 100.0;
    double max_poise = 100.0;
    double stamina = 100.0;
    bool staggered = false;
    int hitstop_remaining = 0;
    int invuln_frames = 0;
    int current_frame = 0;
    const AttackFrameDef* active_attack = nullptr;
    ActionPhase phase = ActionPhase::Idle;
    int ammo_in_mag = 0;
    double reload_remaining_s = 0.0;
};

struct ReactionDef {
    std::string name;
    std::string element_a;
    std::string element_b;
    double bonus_damage_multiplier = 1.0;
    std::string effect;
};

struct SquadConfig {
    std::string id;
    int max_active_roster = 4;
    std::vector<std::string> roster_ids;
    double swap_cooldown_seconds = 1.0;
    int swap_invulnerability_frames = 12;
    std::vector<ReactionDef> reactions;

    static SquadConfig load_from_json(const std::filesystem::path& path);
    [[nodiscard]] const ReactionDef* match_reaction(const std::string& a, const std::string& b) const noexcept;
};

struct HitOutcome {
    bool connected = false;
    bool parried = false;
    bool stagger_broken = false;
    bool emp_vehicle_disable = false;
    double damage_dealt = 0.0;
    int hitstop_applied = 0;
    std::string reaction_name;
};

/// Deterministic 60 Hz combat frame machine + squad swap controller.
class CombatEngine {
public:
    static bool start_attack(CombatantState& c, const AttackFrameDef& atk, bool allow_cancel = true) noexcept;
    static void tick_60hz(CombatantState& c, double dt_seconds = 1.0 / 60.0) noexcept;
    static HitOutcome resolve_hit(const CombatantState& attacker,
                                  const WeaponDef& weapon,
                                  const AttackFrameDef& atk,
                                  CombatantState& defender,
                                  const std::string& defender_element,
                                  const SquadConfig& squad,
                                  int parry_bonus_frames = 0);
    static bool try_swap_squad_member(std::size_t target_slot,
                                      std::size_t& active_slot,
                                      double& swap_cooldown_remaining_s,
                                      CombatantState& incoming,
                                      const SquadConfig& squad) noexcept;
};

}  // namespace aznora::combat
