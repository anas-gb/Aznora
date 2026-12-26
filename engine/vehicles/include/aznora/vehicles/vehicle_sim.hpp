#pragma once

#include "aznora/core/lwc.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace aznora::vehicles {

struct SeatDef {
    int slot_index = 0;
    std::string role;
    std::string entry_socket;
    bool allow_drive_by = false;
    std::string occupant_id;
};

struct DamageZoneState {
    std::string zone;
    double hp = 100.0;
    double max_hp = 100.0;
    bool deformable = false;
    bool critical_on_zero = false;
};

struct VehicleInput {
    double throttle = 0.0;     // [0..1]
    double brake = 0.0;        // [0..1]
    double steer = 0.0;        // [-1..1]
    bool handbrake = false;
    bool boost = false;
};

/// Modular vehicle dynamics, wet/dry grip, EMP disable, seating, and damage zone simulator.
class VehicleSim {
public:
    static VehicleSim load_from_json(const std::filesystem::path& path);

    void tick(double dt_seconds, const VehicleInput& input, double weather_grip_multiplier = 1.0) noexcept;
    bool enter_seat(int slot_index, const std::string& character_id);
    void exit_seat(int slot_index);
    void apply_zone_damage(const std::string& zone, double amount);
    void set_emp_disabled(double seconds) noexcept;

    [[nodiscard]] const std::string& id() const noexcept { return id_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const core::LwcTransform& transform() const noexcept { return transform_; }
    [[nodiscard]] double speed_mps() const noexcept { return speed_mps_; }
    [[nodiscard]] double speed_kmh() const noexcept { return speed_mps_ * 3.6; }
    [[nodiscard]] bool is_destroyed() const noexcept { return destroyed_; }
    [[nodiscard]] bool is_emp_disabled() const noexcept { return emp_disabled_s_ > 0.0; }
    [[nodiscard]] bool is_drifting() const noexcept { return drifting_; }
    [[nodiscard]] const std::vector<SeatDef>& seats() const noexcept { return seats_; }
    [[nodiscard]] double zone_hp(const std::string& zone) const;

private:
    std::string id_;
    std::string name_;
    double mass_kg_ = 1500.0;
    double top_speed_mps_ = 80.0;
    double peak_torque_nm_ = 500.0;
    double boost_multiplier_ = 1.25;
    double handbrake_drift_factor_ = 1.0;
    double tire_grip_asphalt_ = 1.5;
    double tire_grip_wet_ = 1.1;

    core::LwcTransform transform_{};
    double speed_mps_ = 0.0;
    double emp_disabled_s_ = 0.0;
    bool drifting_ = false;
    bool destroyed_ = false;
    std::vector<SeatDef> seats_;
    std::unordered_map<std::string, DamageZoneState> damage_zones_;
};

}  // namespace aznora::vehicles
