#include "aznora/combat/combat_engine.hpp"
#include "aznora/core/json.hpp"

#include <algorithm>

namespace aznora::combat {

WeaponDef WeaponDef::load_from_json(const std::filesystem::path& path) {
    const auto doc = core::load_json_file(path);
    WeaponDef w;
    w.id = doc.require_string("id");
    w.name = doc.require_string("name");
    w.weapon_class = doc.require_string("weapon_class");
    w.element = doc.require_string("element");
    w.base_atk = doc.require_double("base_atk");
    if (const auto* pm = doc.find("poise_damage_multiplier")) w.poise_damage_multiplier = pm->as_double();
    if (const auto* nr = doc.find("noise_radius_m")) w.noise_radius_m = nr->as_double();

    if (const auto* b = doc.find("ballistics")) {
        w.ballistics.present = true;
        w.ballistics.magazine_size = static_cast<int>(b->require_i64("magazine_size"));
        w.ballistics.rpm = b->require_double("rpm");
        w.ballistics.muzzle_velocity_mps = b->require_double("muzzle_velocity_mps");
        w.ballistics.effective_range_m = b->require_double("effective_range_m");
        w.ballistics.reload_seconds = b->require_double("reload_seconds");
    }

    for (const auto& a : doc.require("attacks").as_array()) {
        AttackFrameDef def;
        def.id = a.require_string("id");
        def.input_type = a.require_string("input_type");
        def.startup_frames = static_cast<int>(a.require_i64("startup_frames"));
        def.active_frames = static_cast<int>(a.require_i64("active_frames"));
        def.recovery_frames = static_cast<int>(a.require_i64("recovery_frames"));
        def.parry_window_frames = static_cast<int>(a.require_i64("parry_window_frames"));
        def.cancel_start_frame = static_cast<int>(a.require_i64("cancel_start_frame"));
        def.damage_multiplier = a.require_double("damage_multiplier");
        def.poise_damage = a.require_double("poise_damage");
        def.hitstop_frames = static_cast<int>(a.require_i64("hitstop_frames"));
        def.knockback_mps = a.require_double("knockback_mps");
        def.camera_shake = a.require_double("camera_shake");
        def.stamina_cost = a.require_double("stamina_cost");
        w.attacks.push_back(std::move(def));
    }
    return w;
}

const AttackFrameDef* WeaponDef::find_attack(const std::string& attack_id) const noexcept {
    for (const auto& a : attacks) {
        if (a.id == attack_id) return &a;
    }
    return nullptr;
}

SquadConfig SquadConfig::load_from_json(const std::filesystem::path& path) {
    const auto doc = core::load_json_file(path);
    SquadConfig cfg;
    cfg.id = doc.require_string("id");
    cfg.max_active_roster = static_cast<int>(doc.require_i64("max_active_roster"));
    cfg.swap_cooldown_seconds = doc.require_double("swap_cooldown_seconds");
    if (const auto* inv = doc.find("swap_invulnerability_frames")) {
        cfg.swap_invulnerability_frames = static_cast<int>(inv->as_i64());
    }
    for (const auto& cid : doc.require("default_roster_character_ids").as_array()) {
        cfg.roster_ids.push_back(cid.as_string());
    }
    for (const auto& r : doc.require("reactions").as_array()) {
        ReactionDef def;
        def.name = r.require_string("name");
        def.element_a = r.require_string("element_a");
        def.element_b = r.require_string("element_b");
        def.bonus_damage_multiplier = r.require_double("bonus_damage_multiplier");
        def.effect = r.require_string("effect");
        cfg.reactions.push_back(std::move(def));
    }
    return cfg;
}

const ReactionDef* SquadConfig::match_reaction(const std::string& a, const std::string& b) const noexcept {
    for (const auto& r : reactions) {
        if ((r.element_a == a && r.element_b == b) || (r.element_a == b && r.element_b == a)) {
            return &r;
        }
    }
    return nullptr;
}

bool CombatEngine::start_attack(CombatantState& c, const AttackFrameDef& atk, bool allow_cancel) noexcept {
    if (c.staggered) return false;
    if (c.stamina < atk.stamina_cost) return false;
    if (c.active_attack != nullptr) {
        if (!allow_cancel || c.current_frame < c.active_attack->cancel_start_frame) {
            return false;
        }
    }
    c.stamina -= atk.stamina_cost;
    c.active_attack = &atk;
    c.current_frame = 0;
    c.phase = atk.startup_frames > 0 ? ActionPhase::Startup : ActionPhase::Active;
    return true;
}

void CombatEngine::tick_60hz(CombatantState& c, double dt_seconds) noexcept {
    if (c.invuln_frames > 0) --c.invuln_frames;
    if (c.reload_remaining_s > 0.0) {
        c.reload_remaining_s = std::max(0.0, c.reload_remaining_s - dt_seconds);
    }
    if (c.hitstop_remaining > 0) {
        --c.hitstop_remaining;
        return;
    }
    if (!c.active_attack) {
        c.phase = ActionPhase::Idle;
        return;
    }

    ++c.current_frame;
    const int active_end = c.active_attack->startup_frames + c.active_attack->active_frames;
    const int total = c.active_attack->total_frames();
    if (c.current_frame < c.active_attack->startup_frames) {
        c.phase = ActionPhase::Startup;
    } else if (c.current_frame < active_end) {
        c.phase = ActionPhase::Active;
    } else if (c.current_frame < total) {
        c.phase = ActionPhase::Recovery;
    } else {
        c.active_attack = nullptr;
        c.current_frame = 0;
        c.phase = ActionPhase::Idle;
    }
}

HitOutcome CombatEngine::resolve_hit(const CombatantState& attacker,
                                     const WeaponDef& weapon,
                                     const AttackFrameDef& atk,
                                     CombatantState& defender,
                                     const std::string& defender_element,
                                     const SquadConfig& squad,
                                     int parry_bonus_frames) {
    HitOutcome out;
    if (attacker.phase != ActionPhase::Active) return out;
    if (defender.invuln_frames > 0) return out;

    // Check active parry window (including accessibility forgiveness bonus frames)
    if (defender.active_attack && defender.active_attack->input_type == "parry") {
        const int win_end = defender.active_attack->startup_frames +
                            defender.active_attack->parry_window_frames +
                            std::max(0, parry_bonus_frames);
        if (defender.current_frame >= defender.active_attack->startup_frames &&
            defender.current_frame <= win_end) {
            out.connected = true;
            out.parried = true;
            out.hitstop_applied = std::max(atk.hitstop_frames, defender.active_attack->hitstop_frames);
            return out;
        }
    }

    double dmg = weapon.base_atk * atk.damage_multiplier;
    const ReactionDef* rx = squad.match_reaction(weapon.element, defender_element);
    if (rx) {
        dmg *= rx->bonus_damage_multiplier;
        out.reaction_name = rx->name;
        out.emp_vehicle_disable = (rx->effect == "emp_disable_vehicle");
    }

    const double poise_dmg = atk.poise_damage * weapon.poise_damage_multiplier;
    defender.hp = std::max(0.0, defender.hp - dmg);
    defender.poise = std::max(0.0, defender.poise - poise_dmg);
    if (defender.poise <= 0.0) {
        defender.staggered = true;
        out.stagger_broken = true;
    }

    out.connected = true;
    out.damage_dealt = dmg;
    out.hitstop_applied = atk.hitstop_frames;
    return out;
}

bool CombatEngine::try_swap_squad_member(std::size_t target_slot,
                                         std::size_t& active_slot,
                                         double& swap_cooldown_remaining_s,
                                         CombatantState& incoming,
                                         const SquadConfig& squad) noexcept {
    if (target_slot >= squad.roster_ids.size() || target_slot == active_slot) return false;
    if (swap_cooldown_remaining_s > 0.0) return false;
    active_slot = target_slot;
    swap_cooldown_remaining_s = squad.swap_cooldown_seconds;
    incoming.invuln_frames = std::max(incoming.invuln_frames, squad.swap_invulnerability_frames);
    return true;
}

}  // namespace aznora::combat
