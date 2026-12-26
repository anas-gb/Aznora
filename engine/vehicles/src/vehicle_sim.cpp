#include "aznora/vehicles/vehicle_sim.hpp"
#include "aznora/core/json.hpp"

#include <algorithm>
#include <cmath>

namespace aznora::vehicles {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

VehicleSim VehicleSim::load_from_json(const std::filesystem::path& path) {
    const auto doc = core::load_json_file(path);
    VehicleSim v;
    v.id_ = doc.require_string("id");
    v.name_ = doc.require_string("name");
    v.mass_kg_ = doc.require_double("mass_kg");
    v.top_speed_mps_ = doc.require_double("top_speed_kmh") / 3.6;

    const auto& dt = doc.require("drivetrain");
    v.peak_torque_nm_ = dt.require_double("peak_torque_nm");
    v.boost_multiplier_ = dt.require_double("boost_multiplier");
    if (const auto* hd = dt.find("handbrake_drift_factor")) {
        v.handbrake_drift_factor_ = hd->as_double();
    }

    const auto& susp = doc.require("suspension");
    v.tire_grip_asphalt_ = susp.require_double("tire_grip_asphalt");
    v.tire_grip_wet_ = susp.require_double("tire_grip_wet");

    for (const auto& s : doc.require("seats").as_array()) {
        SeatDef seat;
        seat.slot_index = static_cast<int>(s.require_i64("slot_index"));
        seat.role = s.require_string("role");
        seat.entry_socket = s.require_string("entry_socket");
        seat.allow_drive_by = s.require_bool("allow_drive_by");
        v.seats_.push_back(std::move(seat));
    }

    for (const auto& z : doc.require("damage_zones").as_array()) {
        DamageZoneState dz;
        dz.zone = z.require_string("zone");
        dz.hp = z.require_double("hp");
        dz.max_hp = dz.hp;
        dz.deformable = z.require_bool("deformable");
        if (const auto* crit = z.find("critical_on_zero")) {
            dz.critical_on_zero = crit->as_bool();
        }
        v.damage_zones_.emplace(dz.zone, std::move(dz));
    }

    return v;
}

void VehicleSim::tick(double dt_seconds, const VehicleInput& input, double weather_grip_multiplier) noexcept {
    if (destroyed_) {
        speed_mps_ = 0.0;
        drifting_ = false;
        return;
    }

    if (emp_disabled_s_ > 0.0) {
        emp_disabled_s_ = std::max(0.0, emp_disabled_s_ - dt_seconds);
    }

    const double grip_blend = std::clamp(weather_grip_multiplier, 0.25, 1.2);
    const double effective_grip = std::max(0.3, std::lerp(tire_grip_wet_, tire_grip_asphalt_, std::min(1.0, grip_blend)));

    double throttle = emp_disabled_s_ > 0.0 ? 0.0 : std::clamp(input.throttle, 0.0, 1.0);
    double brake = std::clamp(input.brake, 0.0, 1.0);
    double steer = std::clamp(input.steer, -1.0, 1.0);

    // Combined gear + final-drive ratio so sports cars match realistic 0-100 km/h acceleration (~3.1s for Vortex GT-R)
    const double wheel_radius_m = 0.34;
    const double combined_ratio = 7.4;
    const double max_drive_force = (peak_torque_nm_ * combined_ratio) / wheel_radius_m;
    const double boost_factor = (input.boost && emp_disabled_s_ <= 0.0) ? boost_multiplier_ : 1.0;
    const double accel = ((max_drive_force * throttle * boost_factor) / mass_kg_) * std::min(1.2, effective_grip / 1.5);
    const double brake_decel = 11.5 * brake * std::min(1.2, effective_grip / 1.4);
    const double aero_drag = 0.00045 * speed_mps_ * speed_mps_ + 0.35;

    speed_mps_ += (accel - brake_decel - aero_drag) * dt_seconds;
    if (input.handbrake && speed_mps_ > 1.0) {
        speed_mps_ = std::max(0.0, speed_mps_ - 5.0 * dt_seconds);
        drifting_ = std::abs(steer) > 0.2 && handbrake_drift_factor_ > 0.5;
    } else {
        drifting_ = false;
    }

    const double max_allowed = top_speed_mps_ * boost_factor;
    speed_mps_ = std::clamp(speed_mps_, 0.0, max_allowed);

    const double yaw_rate_deg = steer * (drifting_ ? 95.0 : 58.0) * std::min(1.0, speed_mps_ / 12.0);
    transform_.rotation_deg.yaw += yaw_rate_deg * dt_seconds;

    const double yaw_rad = transform_.rotation_deg.yaw * (kPi / 180.0);
    transform_.position.x += std::sin(yaw_rad) * speed_mps_ * dt_seconds;
    transform_.position.z += std::cos(yaw_rad) * speed_mps_ * dt_seconds;
}

bool VehicleSim::enter_seat(int slot_index, const std::string& character_id) {
    for (auto& s : seats_) {
        if (s.slot_index == slot_index && s.occupant_id.empty()) {
            s.occupant_id = character_id;
            return true;
        }
    }
    return false;
}

void VehicleSim::exit_seat(int slot_index) {
    for (auto& s : seats_) {
        if (s.slot_index == slot_index) {
            s.occupant_id.clear();
            return;
        }
    }
}

void VehicleSim::apply_zone_damage(const std::string& zone, double amount) {
    auto it = damage_zones_.find(zone);
    if (it == damage_zones_.end()) return;
    it->second.hp = std::max(0.0, it->second.hp - std::max(0.0, amount));
    if (it->second.hp <= 0.0 && it->second.critical_on_zero) {
        destroyed_ = true;
        speed_mps_ = 0.0;
    }
}

void VehicleSim::set_emp_disabled(double seconds) noexcept {
    emp_disabled_s_ = std::max(emp_disabled_s_, seconds);
}

double VehicleSim::zone_hp(const std::string& zone) const {
    auto it = damage_zones_.find(zone);
    return it == damage_zones_.end() ? 0.0 : it->second.hp;
}

}  // namespace aznora::vehicles
