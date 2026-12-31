#include "windsim/sports/paragliding/paraglider_sport.hpp"

#include "windsim/core/math.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace windsim::paragliding {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHalfPi = 0.5 * kPi;
constexpr double kMaxGroundYawRateRadS = 1.2;

// Airborne steering and stability derivatives (all *estimate*, not validated against flight
// data). Riser couples are metres of lever arm on `load`. They saturate at kSteerSpeedMs so
// that a steepening spiral cannot feed its own steering moment.
constexpr double kSteerSpeedMs = 10.0;
constexpr double kShiftRollArm = 0.015;
constexpr double kShiftYawArm = 0.060;
constexpr double kBrakeRollArm = 0.073;
constexpr double kBrakeRollArmDeep = 0.074;
constexpr double kBrakeYawArm = 0.139;
constexpr double kBrakeYawArmDeep = 0.025;
// Weathercock yaw moment and side force of the arched canopy, per radian of sideslip.
constexpr double kSlipYawArm = 0.39;
constexpr double kSlipSideForce = 0.67;
// Height at which that side force acts, as a fraction of the canopy height. It banks a skidding
// wing into the turn and levels a slipping one, so the pilot hangs in line with the lines.
constexpr double kSlipForceHeight = 0.64;
constexpr double kCollapseYawArm = 0.30;  // Per unit of collapse_turn above that of the EN-B (m)
// Speed-proportional rate damping (times 0.5 * rho * V * S * b^2).
constexpr double kRollRateDamping = 0.040;
constexpr double kPitchRateDamping = 0.150;
constexpr double kYawRateDamping = 0.024;

// Descent manoeuvres (all *estimate*, tuned to published sink figures, see ADR-0015).
constexpr double kEarsAreaLoss = 0.25;   // Lifting area folded away with full big ears
constexpr double kEarsSpanLoss = 0.18;   // Inward shift of the centre of lift
constexpr double kOpenSideHelp = 0.25;   // rad of angle of attack for a fully folded other side
constexpr double kEarsDrag = 0.10;       // Drag of the hanging tips, on the half-wing area
constexpr double kEarsBrakeLoss = 0.75;  // Brake authority lost while holding the A lines
constexpr double kPostStallDrag = 1.2;   // Broadside drag of a fully separated wing
constexpr double kBStallDrag = 1.35;     // Parachutal drag coefficient on projected area
constexpr double kBStallPitchDamping = 1500.0;  // Pilot free to swing at the hang points (N m s)
// A rigid wing cannot dive ahead of its pilot, so the return to flight after a B-stall follows a
// relaxation towards trim speed and level attitude, blended out as the flow reattaches.
constexpr double kBStallExitSpeedMs = 10.0;
constexpr double kBStallExitSinkMs = 1.6;
constexpr double kBStallExitTauS = 0.65;
constexpr double kBStallExitStiffness = 900.0;  // N m per unit of tilt
constexpr double kBStallExitDamping = 800.0;    // N m s
constexpr double kBStallExitRate = 0.45;        // Reattachment rate after release (1/s)
constexpr double kBStallExitSurge = 1.1;    // Forward pitch rate when the B risers go up (rad/s)
constexpr double kSeaLevelDensity = 1.225;  // kg/m^3
// Brake stall. A half-wing separates when its brake is pulled past a limit that rises with speed,
// so full brake is safe at trim speed for a moment and a slow wing stalls or spins.
constexpr double kStallBrake = 0.88;        // Critical brake travel at kStallBrakeSpeedMs and 1 g
constexpr double kStallBrakeSpeedMs = 6.1;  // Near the minimum speed, sea-level equivalent
constexpr double kStallBrakeSlope = 0.14;   // Extra travel per m/s
constexpr double kStallSpeedTauS = 1.4;     // The flow follows the speed with this delay
constexpr double kStallHysteresis = 1.5;    // Travel lost per unit of separation already there
constexpr double kStallGrowth = 7.0;        // Separation rate per unit of excess brake (1/s)
constexpr double kStallLatch = 0.35;        // Beyond this the stall develops by itself
constexpr double kStallHoldBrake = 0.45;    // Brake below which a stalled side flies again
constexpr double kStallDevelopRate = 1.6;   // (1/s)
constexpr double kStallRecoverRate = 0.60;  // (1/s)
constexpr double kStallDrag = 1.10;         // Drag coefficient of the horseshoe on projected area
constexpr double kStallExitSurge = 2.2;     // Dive of the canopy on release (rad/s)
constexpr double kSpinYawArm = 0.10;        // Autorotation moment arm of a half-stalled wing (m)
constexpr double kSpinRollArm = 0.10;       // The flying half carries the load: arm removed (m)
constexpr double kSpinSlipLoss = 0.80;      // Weathercock stability lost in a spin
// Spiral dive. Steering no longer saturates and the damping of the steady rotation vanishes once
// the wing points at the ground.
constexpr double kSpiralEntryBrake = 0.68;  // Brake difference of a hard turn
constexpr double kSpiralEntryDrive = 1.0;   // Brake difference plus weight shift: enters at once
constexpr double kSpiralEntryTurnRad = 0.7 * kPi;  // Otherwise the hard turn is held this far
constexpr double kSpiralBuildBankRad = 0.45;       // Bank of a hard turn
constexpr double kSpiralHoldDrive = 0.95;          // Drive that keeps the spiral fully engaged
constexpr double kSpiralShiftDrive = 0.35;         // Share of weight shift in that drive
constexpr double kSpiralEntryBankRad = 0.66;
constexpr double kSpiralEntryTauS = 2.0;
constexpr double kSpiralExitTauS = 1.6;
constexpr double kSpiralSteerSpeedMs = 19.0;
constexpr double kSpiralDampingLoss = 0.68;
constexpr double kSpiralHandover = 3.0;   // Handling of the class gone at a third of the spiral
constexpr double kSpiralBodyShift = 0.9;  // The load throws the pilot to the inside
// End of the flight (estimates, ADR-0017).
constexpr double kCrashImpactMs = 4.5;    // Speed into the ground that legs cannot absorb
constexpr double kReserveImpactMs = 7.5;  // Same, sitting upright under the reserve
constexpr double kHardImpactMs = 2.8;
constexpr double kCrashGroundSpeedMs = 13.0;
constexpr double kHardGroundSpeedMs = 7.5;  // Faster than a pilot in a harness can run
constexpr double kCrashBankRad = 0.80;
constexpr double kCrashSlopeNz = 0.68;     // Ground steeper than about 47 degrees
constexpr double kRunDecelMs2 = 1.7;       // Running the speed out under a flying wing
constexpr double kRunDecelBrakeMs2 = 3.0;  // Extra with full brakes
constexpr double kSlideDecelMs2 = 7.0;     // Body sliding on the ground
constexpr double kWingDownS = 2.8;         // Overhead to the ground behind the pilot (estimate)
constexpr double kWingHoldMinS = 0.75;     // Keep wing overhead during initial touchdown flare
constexpr double kCrashWingDownS = 1.5;
constexpr double kCrashSettleS = 3.0;
constexpr double kReserveCda = 56.0;       // Drag area of the reserve (m^2)
constexpr double kReserveRiserM = 2.5;     // Effective bridle attachment above the pilot (m)
constexpr double kReserveSnatchS = 1.2;    // Throw to line stretch
constexpr double kReserveInflateS = 1.5;   // Line stretch to fully open
constexpr double kReserveWingLoss = 0.92;  // Main wing force lost once the reserve carries
constexpr double kReserveDamping = 260.0;  // Rotation damping of the two canopies (N m s)
constexpr double kHarnessSwingRadS = 4.5;  // Pilot swing natural frequency
constexpr double kHarnessSwingZeta = 0.35;
constexpr double kHarnessSwingGain = 0.6;  // Part of the free swing left by the chest strap
constexpr double kHarnessShiftRad = 0.14;  // Static harness tilt at full weight shift

// Take-off (all *estimate*, ADR-0037). The wing swings over the pilot like a pendulum driven by the
// air that enters it, whether the wind or the run makes that air.
constexpr double kWingDownRad = -kHalfPi;  // Lying on the ground
constexpr double kWingSwingPerMs = 0.31;   // Natural frequency per m/s of air (rad/s)
constexpr double kWingSwingMinRadS = 0.6;
constexpr double kWingSwingMaxRadS = 2.4;
constexpr double kWingFallRadS = 1.3;       // Same, for a wing that comes down
constexpr double kWingSwingDamping = 0.48;  // Overshoots a little: the pilot checks it
constexpr double kWingBrakeDamping = 0.60;  // Added by full brakes
constexpr double kWingFillMinMs = 1.3;      // Air below which the wing cannot stay up
constexpr double kWingFillMs = 2.8;         // Air that holds it up fully
constexpr double kRiserLeadRad = 0.12;      // Front risers pull the wing ahead of the pilot
constexpr double kRiserLeadMs = 4.5;        // Beyond this wind, more and more
constexpr double kBrakeLagRad = 0.45;       // Full brakes hold it back
constexpr double kWingOverheadRad = -0.10;  // Up: the run can start
constexpr double kWingHeldBackRad = -0.35;  // Also up, when the brakes hold it there
constexpr double kWingLostRad = -0.55;      // Fell back: raise it again
constexpr double kWingOvershootRad = 0.62;  // Too far ahead: the leading edge folds
constexpr double kFacingAheadRad = 1.05;    // Pilot turned less than this from the wing: runs
constexpr double kFacingWingRad = 2.09;     // More than this: faces the wing
constexpr double kLaunchTowRad = 0.05;      // The run tows the wing at a higher angle of attack
constexpr double kLaunchStallMarginRad = 0.05;
constexpr double kLiftoffNormalMs = 0.25;  // Last stride, away from the slope
constexpr double kRunOnS = 2.0;            // Feet that touch again run on by reflex this long
constexpr double kRunOnDownS = 1.1;        // and stay down for the first of it, to gain speed
constexpr double kLoadedLift = 1.15;       // Lift over weight that takes the pilot off at once
constexpr double kLoadedS = 0.5;     // Less than that, but more than the weight, for this long
constexpr double kLaunchHopM = 4.0;  // Below this height the feet may touch and run on

constexpr std::array<LayerId, 2> kRequiredLayers = {"terrain", "wind.mean"};
constexpr std::array<StartMode, 3> kStartModes = {"airborne", "ground_launch", "ground_ready"};

const SportDescriptor kDescriptor{
    ParagliderSport::kSportId,
    SemVer{0, 8, 0},
    SchemaVersions{0, kCommandSchemaVersion, kSnapshotSchemaVersion},
    kRequiredLayers,
    kStartModes,
};

double smooth_control(double current, double target, double tau_s, double rate_limit, double dt) {
    const double alpha = (tau_s > 1e-6) ? (1.0 - std::exp(-dt / tau_s)) : 1.0;
    double step = (target - current) * alpha;
    const double max_step = rate_limit * dt;
    step = clamp(step, -max_step, max_step);
    return current + step;
}

double wrap_angle_rad(double a) {
    while (a > kPi) {
        a -= 2.0 * kPi;
    }
    while (a < -kPi) {
        a += 2.0 * kPi;
    }
    return a;
}

// Smooth lift coefficient with post-stall roll-off (§7).
double compute_cl(double alpha_rad, double brake, const WingSheet& s, double alpha_stall_rad) {
    const double cl_linear = s.cl_0_estimate + s.cl_alpha_per_rad_estimate * alpha_rad +
                             s.brake_delta_cl_estimate * brake;
    if (alpha_rad <= alpha_stall_rad) {
        return clamp(cl_linear, -1.2, 2.0);
    }
    // Smooth sinusoidal roll-off past stall angle
    const double excess = alpha_rad - alpha_stall_rad;
    const double cl_peak = s.cl_0_estimate + s.cl_alpha_per_rad_estimate * alpha_stall_rad +
                           s.brake_delta_cl_estimate * brake;
    const double decay = std::exp(-3.0 * excess);
    return clamp(cl_peak * decay + 0.6 * std::sin(2.0 * alpha_rad) * (1.0 - decay), -1.2, 2.0);
}

bool is_ground_start_mode(std::string_view mode) {
    return mode == "ground_launch" || mode == "ground_ready";
}

}  // namespace

const SportDescriptor& ParagliderSport::describe() const {
    return kDescriptor;
}

ValidationResult ParagliderSport::validate(const Scenario& scenario,
                                           const WorldCapabilities& world_caps) const {
    if (scenario.sport_id != kSportId) {
        return ValidationResult::failure("Scenario sport_id '" + scenario.sport_id +
                                         "' does not match 'paragliding'");
    }

    std::vector<std::string> missing;
    for (const LayerId req : kRequiredLayers) {
        if (!world_caps.has_layer(req)) {
            missing.emplace_back(req);
        }
    }
    if (!missing.empty()) {
        std::string msg = "Missing required site layer(s): ";
        for (std::size_t i = 0; i < missing.size(); ++i) {
            if (i > 0) {
                msg += ", ";
            }
            msg += missing[i];
        }
        return ValidationResult::failure(std::move(msg), std::move(missing));
    }

    if (scenario.start_mode != "airborne" && !is_ground_start_mode(scenario.start_mode)) {
        return ValidationResult::failure("Unsupported start_mode '" + scenario.start_mode +
                                         "' for paragliding (supported: airborne, ground_launch)");
    }

    if (scenario.integrator != "rk4" && scenario.integrator != "semi_implicit_euler") {
        return ValidationResult::failure("Unsupported integrator '" + scenario.integrator +
                                         "' (supported: rk4, semi_implicit_euler)");
    }

    return ValidationResult::success();
}

void ParagliderSport::create(const Scenario& scenario, const WorldQuery& world,
                             const SeedSet& seeds) {
    (void)seeds;

    if (!scenario.equipment_json.empty()) {
        wing_sheet_ = WingSheet::from_json(scenario.equipment_json);
    } else {
        wing_sheet_ = WingSheet::generic_en_b_p0();
    }

    double pilot_mass = wing_sheet_.default_pilot_harness_mass_kg;
    if (const auto it = scenario.numeric_params.find("pilot_mass_kg");
        it != scenario.numeric_params.end()) {
        pilot_mass = it->second;
    }
    derived_ = DerivedWingModel::derive(wing_sheet_, pilot_mass);

    dt_s_ = 1.0 / static_cast<double>(scenario.tick_rate_hz > 0 ? scenario.tick_rate_hz : 1000U);
    integrator_ = (scenario.integrator == "semi_implicit_euler") ? IntegratorKind::SemiImplicitEuler
                                                                 : IntegratorKind::Rk4;

    aerodynamics_enabled_ = true;
    if (const auto it = scenario.numeric_params.find("aerodynamics_enabled");
        it != scenario.numeric_params.end()) {
        aerodynamics_enabled_ = (it->second != 0.0);
    }
    gravity_enabled_ = true;
    if (const auto it = scenario.numeric_params.find("gravity_enabled");
        it != scenario.numeric_params.end()) {
        gravity_enabled_ = (it->second != 0.0);
    }
    touchdown_enabled_ = true;
    if (const auto it = scenario.numeric_params.find("touchdown_enabled");
        it != scenario.numeric_params.end()) {
        touchdown_enabled_ = (it->second != 0.0);
    }

    initial_state_ = RigidState{};
    initial_state_.position = scenario.initial_position;
    initial_state_.velocity = scenario.initial_velocity;
    initial_state_.attitude = (quat_norm(scenario.initial_attitude) > 1e-9)
                                  ? quat_normalize(scenario.initial_attitude)
                                  : quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);
    initial_state_.omega_body = scenario.initial_angular_velocity;

    const Vec3 fwd_enu = quat_rotate(initial_state_.attitude, {1.0, 0.0, 0.0});
    initial_ground_heading_rad_ = std::atan2(fwd_enu.x, fwd_enu.y);
    initial_wing_heading_rad_ = initial_ground_heading_rad_;

    if (is_ground_start_mode(scenario.start_mode)) {
        const TerrainSample ts =
            world.terrain({initial_state_.position.x, initial_state_.position.y});
        if (ts.in_bounds) {
            initial_state_.position.z = ts.height_m;
        }
        initial_wing_heading_rad_ =
            laid_out_heading(world, initial_state_.position, initial_ground_heading_rad_, 0.0);
        initial_state_.velocity = Vec3{0.0, 0.0, 0.0};
        initial_state_.omega_body = Vec3{0.0, 0.0, 0.0};
        initial_state_.attitude =
            quat_from_heading_pitch_roll_enu(initial_ground_heading_rad_, 0.0, 0.0);
        initial_phase_ = FlightPhase::GroundReady;
        initial_ground_contact_ = true;
        initial_inflation_ = 0.0;
        initial_canopy_pitch_rad_ = -kHalfPi;
        initial_canopy_roll_rad_ = 0.0;
    } else {
        initial_phase_ = FlightPhase::Airborne;
        initial_ground_contact_ = false;
        initial_inflation_ = 1.0;
        initial_canopy_pitch_rad_ = 0.0;
        initial_canopy_roll_rad_ = 0.0;
    }

    reset();
}

void ParagliderSport::reset() {
    state_ = initial_state_;
    last_diag_ = Diagnostics{};
    touchdown_ = false;
    flight_phase_ = initial_phase_;
    ground_contact_ = initial_ground_contact_;
    inflation_progress_ = initial_inflation_;
    canopy_pitch_rad_ = initial_canopy_pitch_rad_;
    canopy_roll_rad_ = initial_canopy_roll_rad_;
    ground_heading_rad_ = initial_ground_heading_rad_;
    ground_speed_ms_ = 0.0;
    canopy_rate_rads_ = 0.0;
    wing_heading_rad_ = initial_wing_heading_rad_;
    ground_pitch_rad_ = launch_lift_ = 0.0;
    wing_folded_ = false;
    launch_hop_ = false;
    run_on_s_ = carried_s_ = 0.0;
    canopy_surge_rate_rads_ = 0.0;
    prev_canopy_wind_z_ = 0.0;
    has_prev_canopy_wind_ = false;
    was_left_collapsed_ = false;
    was_right_collapsed_ = false;
    last_turbulence_ = TurbulenceSample{};
    b_stall_held_ = false;
    stall_held_left_ = false;
    stall_held_right_ = false;
    stall_speed_ms_ = kSteerSpeedMs;
    incident_kind_ = 0;
    reserve_thrown_ = false;
    reserve_delay_s_ = 0.0;
    steep_turn_rad_ = 0.0;
    landing_outcome_ = LandingOutcome::None;
    crash_cause_ = CrashCause::None;
    impact_ms_ = 0.0;
    landing_time_s_ = 0.0;
    landing_course_rad_ = 0.0;
    landing_pitch_rad_ = 0.0;
    landing_roll_rad_ = 0.0;
    load_factor_ = 1.0;
    harness_roll_rad_ = 0.0;
    harness_roll_rate_rads_ = 0.0;
    rng_counter_ = 0;
}

void ParagliderSport::compute_mass_properties(double weight_shift, Vec3& cg_from_pilot_frd,
                                              Mat3& inertia_body) const noexcept {
    // Reference origin is pilot neutral harness point (0, 0, 0) in FRD.
    // Weight shift moves pilot laterally along +y (right).
    const double y_pilot = weight_shift * wing_sheet_.weight_shift_max_offset_m_estimate;
    const double m_p = derived_.pilot_mass_kg;
    const double m_w = derived_.wing_mass_kg;
    const double m_tot = derived_.total_mass_kg;

    // Wing center of mass is at (0, 0, -canopy_z_above_pilot_m) in FRD
    const double y_cg = (m_p * y_pilot) / m_tot;
    const double z_cg = -(m_w * derived_.canopy_z_above_pilot_m) / m_tot;
    cg_from_pilot_frd = Vec3{0.0, y_cg, z_cg};

    // Recompute inertia tensor about shifted CG (parallel axis theorem)
    const double dy_p = y_pilot - y_cg;
    const double dz_p = 0.0 - z_cg;
    const double dy_w = 0.0 - y_cg;
    const double dz_w = -derived_.canopy_z_above_pilot_m - z_cg;
    const double b = wing_sheet_.projected_span_m;
    const double c = wing_sheet_.mean_chord_m;

    const double ixx = m_p * (dy_p * dy_p + dz_p * dz_p) + 12.0 +
                       m_w * (dy_w * dy_w + dz_w * dz_w + (b * b) / 12.0);
    const double iyy = m_p * (dz_p * dz_p) + 14.0 + m_w * (dz_w * dz_w + (c * c) / 12.0);
    const double izz = m_p * (dy_p * dy_p) + 8.0 + m_w * (dy_w * dy_w + (b * b + c * c) / 12.0);

    // Off-diagonal Iyz = -sum(m * y * z)
    const double iyz = -(m_p * dy_p * dz_p + m_w * dy_w * dz_w);

    inertia_body = Mat3::diagonal(ixx, iyy, izz);
    inertia_body.at(1, 2) = iyz;
    inertia_body.at(2, 1) = iyz;
}

void ParagliderSport::compute_forces_and_moments(const RigidState& s, SimTime t,
                                                 const WorldQuery& world, Vec3& force_enu_out,
                                                 Vec3& moment_body_out, Mat3& inertia_body_out,
                                                 Diagnostics* diag_out) const {
    Vec3 cg_from_pilot{};
    compute_mass_properties(s.weight_shift, cg_from_pilot, inertia_body_out);

    Vec3 force_enu{0.0, 0.0, 0.0};
    Vec3 force_body{0.0, 0.0, 0.0};
    Vec3 moment_body{0.0, 0.0, 0.0};

    if (gravity_enabled_) {
        force_enu.z -= derived_.total_mass_kg * kGravity;
    }

    if (!aerodynamics_enabled_) {
        force_enu_out = force_enu;
        moment_body_out = moment_body;
        if (diag_out != nullptr) {
            const Vec3 wind_center = world.wind(s.position, t);
            const Vec3 v_rel_enu = s.velocity - wind_center;
            const Vec3 v_rel_body = quat_rotate_inv(s.attitude, v_rel_enu);
            diag_out->airspeed_ms = norm(v_rel_body);
            diag_out->alpha_rad = std::atan2(v_rel_body.z, std::max(1e-6, std::abs(v_rel_body.x)));
            diag_out->beta_rad =
                std::asin(clamp(v_rel_body.y / std::max(1e-6, norm(v_rel_body)), -1.0, 1.0));
            diag_out->local_wind_enu = wind_center;
        }
        return;
    }

    const AirState air = world.air(s.position, t);
    const double rho = air.density_kgm3;
    const Vec3 v_body = quat_rotate_inv(s.attitude, s.velocity);

    const double y_pilot = s.weight_shift * wing_sheet_.weight_shift_max_offset_m_estimate;
    const Vec3 r_pilot_cg = Vec3{0.0, y_pilot, 0.0} - cg_from_pilot;
    const Vec3 r_lines_cg =
        Vec3{0.0, 0.5 * y_pilot, -0.5 * derived_.canopy_z_above_pilot_m} - cg_from_pilot;

    // Two half-wing panels at +/- projected_span/4 on the canopy arc (§7)
    const double rigging_eff =
        derived_.rigging_angle_rad + s.speed_bar * derived_.speed_bar_rigging_shift_rad;
    const double cos_anh = std::cos(derived_.arc_anhedral_rad);
    const double sin_anh = std::sin(derived_.arc_anhedral_rad);

    Vec3 wind_sum{0.0, 0.0, 0.0};

    // Fractions of normal flight left by the descent manoeuvres.
    const double brake_authority = 1.0 - kEarsBrakeLoss * s.big_ears;
    const double wing_left = 1.0 - kReserveWingLoss * s.reserve;
    const double attached = (1.0 - s.b_stall) * wing_left;
    const double brake_l = s.brake_left * brake_authority;
    const double brake_r = s.brake_right * brake_authority;

    const bool has_incident_or_surge =
        (s.collapse_left > 0.0 || s.collapse_right > 0.0 || std::abs(s.canopy_surge_rad) >= 1e-6);

    for (int side = -1; side <= 1; side += 2) {
        const double sgn = static_cast<double>(side);  // -1 = left, +1 = right
        const double brake = (side < 0) ? brake_l : brake_r;
        const double collapse = (side < 0) ? s.collapse_left : s.collapse_right;

        // Panel center in FRD relative to CG (shifts slightly inward during a collapse)
        const double y_scale = (1.0 - 0.25 * collapse) * (1.0 - kEarsSpanLoss * s.big_ears);
        const Vec3 r_panel_pilot{0.0, sgn * derived_.panel_y_offset_m * y_scale,
                                 -derived_.canopy_z_above_pilot_m};
        const Vec3 r_panel_cg = r_panel_pilot - cg_from_pilot;
        const Vec3 panel_world = s.position + quat_rotate(s.attitude, r_panel_cg);
        const Vec3 wind_panel_enu = world.wind(panel_world, t);
        wind_sum += wind_panel_enu;
        const Vec3 wind_panel_body = quat_rotate_inv(s.attitude, wind_panel_enu);

        // Local relative airspeed of the panel in body FRD
        const Vec3 v_air = v_body + cross(s.omega_body, r_panel_cg) - wind_panel_body;
        const double speed = norm(v_air);
        if (speed < 1e-4) {
            continue;
        }

        // Panel normal (pointing "up" out of the tilted half-wing in FRD):
        // Left panel (-1) tilts inward (+y, -z); Right panel (+1) tilts inward (-y, -z)
        const Vec3 n_panel_up{0.0, -sgn * sin_anh, -cos_anh};
        const Vec3 e_drag = -v_air / speed;

        // Component of airspeed along chord (+x) and normal to panel (-n_panel_up is down)
        const double v_chord = v_air.x;
        const double v_down_panel = -dot(v_air, n_panel_up);
        const double alpha_geom = std::atan2(v_down_panel, std::max(0.2, std::abs(v_chord)));
        double alpha_local = alpha_geom + rigging_eff;
        if (has_incident_or_surge) {
            alpha_local -= 0.40 * s.canopy_surge_rad;
        }

        const double deep_brake = clamp((brake - 0.65) / 0.35, 0.0, 1.0);
        const double brake_lift_eff = (brake > 0.65) ? (0.65 + 0.35 * (brake - 0.65)) : brake;
        const double cl =
            compute_cl(alpha_local, brake_lift_eff, wing_sheet_, derived_.alpha_stall_rad);
        double cd = wing_sheet_.cd_0_profile_estimate +
                    wing_sheet_.induced_drag_k_estimate * cl * cl +
                    wing_sheet_.brake_delta_cd_estimate * brake +
                    (0.03 + 0.19 * clamp((std::min(brake_l, brake_r) - 0.1) / 0.55, 0.0, 1.0)) *
                        deep_brake * deep_brake;

        // A separated wing meets the air broadside, so a deep stall mushes down instead of
        // falling freely.
        if (alpha_local > derived_.alpha_stall_rad) {
            const double sep = std::sin(alpha_local - derived_.alpha_stall_rad);
            cd += kPostStallDrag * sep * sep;
        }
        cd += kEarsDrag * s.big_ears;

        const double q_dyn = 0.5 * rho * speed * speed;
        double lift_area = derived_.half_wing_area_m2;
        if (collapse > 0.0) {
            // Deflated cells lose lift and add crumpled-fabric drag, inducing roll + yaw
            // toward the collapsed side (estimate).
            lift_area *= (1.0 - 0.80 * collapse);
            cd += 0.28 * collapse;
        }
        lift_area *= 1.0 - kEarsAreaLoss * s.big_ears;
        const double lift_mag = q_dyn * lift_area * cl;
        const double drag_mag = q_dyn * derived_.half_wing_area_m2 * cd;

        // Lift direction is perpendicular to v_air in the plane of v_air and n_panel_up
        Vec3 lift_dir = n_panel_up - (dot(n_panel_up, v_air) / (speed * speed)) * v_air;
        const double lift_dir_n = norm(lift_dir);
        if (lift_dir_n > 1e-9) {
            lift_dir = lift_dir / lift_dir_n;
        } else {
            lift_dir = n_panel_up;
        }

        Vec3 f_panel = lift_dir * lift_mag + e_drag * drag_mag;
        if (s.b_stall > 0.0) {
            const Vec3 parachutal = e_drag * (q_dyn * derived_.half_wing_area_m2 * kBStallDrag);
            f_panel = f_panel * (1.0 - s.b_stall) + parachutal * s.b_stall;
        }
        const double sep = (side < 0) ? s.stall_left : s.stall_right;
        if (sep > 0.0) {
            const Vec3 mush = e_drag * (q_dyn * derived_.half_wing_area_m2 * kStallDrag);
            f_panel = f_panel * (1.0 - sep) + mush * sep;
        }
        f_panel = f_panel * wing_left;
        force_body += f_panel;
        // Weight shift acts through flexible risers (pendulum roll couple from CG offset
        // without the unphysical rigid-frame adverse yaw from wing drag * y_cg), plus a
        // small coordinated yaw couple toward the weighted side (estimate).
        const Vec3 m_panel = cross(r_panel_cg, f_panel);
        moment_body.x += m_panel.x;
        moment_body.y += m_panel.y;
        moment_body.z += r_panel_pilot.x * f_panel.y - r_panel_pilot.y * f_panel.x;

        // Airfoil pitching moment about panel quarter-chord
        const double cm =
            wing_sheet_.cm_0_estimate + wing_sheet_.cm_alpha_per_rad_estimate * alpha_local;
        moment_body.y += q_dyn * derived_.half_wing_area_m2 * wing_sheet_.mean_chord_m * cm *
                         attached * (1.0 - sep);
    }

    // Estimate riser couples from canopy-relative dynamic pressure. A tailwind must
    // not amplify steering relative to the same manoeuvre into wind.
    const Vec3 v_canopy = v_body - quat_rotate_inv(s.attitude, wind_sum * 0.5);
    const double forward = std::max(0.0, v_canopy.x);
    const double half_rho_area = 0.5 * rho * wing_sheet_.projected_area_m2;
    const double stalled = 0.5 * (s.stall_left + s.stall_right);
    const double both_stalled = std::min(s.stall_left, s.stall_right);
    const double most_stalled = std::max(s.stall_left, s.stall_right);
    const double spin = s.stall_right - s.stall_left;  // + rotates to the right
    const double engaged = std::abs(s.spiral);
    const double load = half_rho_area * forward * forward * attached * (1.0 - both_stalled);
    const double steer_speed =
        std::min(forward, kSteerSpeedMs + (kSpiralSteerSpeedMs - kSteerSpeedMs) * engaged);
    const double steer_load =
        half_rho_area * steer_speed * steer_speed * attached * (1.0 - stalled);
    // The handling of the class fades early into its spiral. There, yaw points the nose at the
    // ground, which gives the sink, and roll leans the wing over, which gives the load.
    const double handling = wing_sheet_.steering_authority;
    const double locked = std::min(1.0, kSpiralHandover * engaged);
    const double roll_load =
        steer_load * (handling + (wing_sheet_.spiral_load - handling) * locked);
    const double yaw_load = steer_load * (handling + (wing_sheet_.spiral_dive - handling) * locked);
    const double body_shift = s.weight_shift + kSpiralBodyShift * engaged *
                                                   ((s.spiral < 0.0 ? -1.0 : 1.0) - s.weight_shift);
    moment_body.x += body_shift * roll_load * kShiftRollArm;
    moment_body.z += body_shift * yaw_load * kShiftYawArm;

    // FRD: positive differential rolls and yaws right. Saturate at full travel
    // with 10% outside brake. Deep pulls progressively load the inside riser.
    const double diff = clamp(brake_r - brake_l, -0.9, 0.9);
    const double deep = clamp((std::abs(diff) - 0.5) / 0.4, 0.0, 1.0);
    moment_body.x += diff * roll_load * (kBrakeRollArm + kBrakeRollArmDeep * deep);
    moment_body.z += diff * yaw_load * (kBrakeYawArm + kBrakeYawArmDeep * deep);

    // The folded side also drags the nose of a long, thin wing around more than that of a short
    // one.
    moment_body.z += (wing_sheet_.collapse_turn - 1.0) * kCollapseYawArm * load *
                     (s.collapse_right - s.collapse_left);

    // Sideslip turns the nose into the relative wind and meets lateral resistance, which
    // keeps turns coordinated.
    const double slip = (forward > 0.5) ? clamp(std::atan2(v_canopy.y, forward), -0.8, 0.8) : 0.0;
    moment_body.z += kSlipYawArm * load * slip * (1.0 - kSpinSlipLoss * std::abs(spin));
    const double side_force = kSlipSideForce * load * slip;
    force_body.y -= side_force;
    moment_body.x -= kSlipForceHeight * derived_.canopy_z_above_pilot_m * side_force;

    // Rate damping grows with airspeed, so fast spirals stay bounded and release cleanly.
    const double rate_damping = half_rho_area * norm(v_canopy) * wing_sheet_.projected_span_m *
                                wing_sheet_.projected_span_m;
    // A steady banked turn needs a constant pitch rate; only the deviation from it is damped. An
    // engaged spiral also keeps part of its roll and yaw rate.
    const Vec3 turn_axis = quat_rotate_inv(s.attitude, {0.0, 0.0, 1.0});
    const Vec3 turn_rate = turn_axis * dot(s.omega_body, turn_axis);
    const double kept = kSpiralDampingLoss * engaged;
    moment_body.x -= kRollRateDamping * rate_damping * (s.omega_body.x - kept * turn_rate.x);
    moment_body.y -= kPitchRateDamping * rate_damping * (s.omega_body.y - turn_rate.y);
    moment_body.z -= kYawRateDamping * rate_damping * (s.omega_body.z - kept * turn_rate.z);
    if (spin != 0.0) {
        const double spin_load = half_rho_area * dot(v_canopy, v_canopy) * attached;
        moment_body.z += kSpinYawArm * spin_load * spin;
        moment_body.x -= kSpinRollArm * spin_load * spin;
    }

    // Lines drag at line midpoint
    {
        const Vec3 lines_world = s.position + quat_rotate(s.attitude, r_lines_cg);
        const Vec3 wind_lines_body = quat_rotate_inv(s.attitude, world.wind(lines_world, t));
        const Vec3 v_air = v_body + cross(s.omega_body, r_lines_cg) - wind_lines_body;
        const double speed = norm(v_air);
        if (speed > 1e-4) {
            const Vec3 f_lines = (-0.5 * rho * speed * wing_sheet_.lines_cda_m2_estimate) * v_air;
            force_body += f_lines;
            moment_body += cross(r_lines_cg, f_lines);
        }
    }

    // Pilot + harness drag at pilot point
    {
        const Vec3 pilot_world = s.position + quat_rotate(s.attitude, r_pilot_cg);
        const Vec3 wind_pilot_body = quat_rotate_inv(s.attitude, world.wind(pilot_world, t));
        const Vec3 v_air = v_body + cross(s.omega_body, r_pilot_cg) - wind_pilot_body;
        const double speed = norm(v_air);
        if (speed > 1e-4) {
            const Vec3 f_pilot = (-0.5 * rho * speed * wing_sheet_.pilot_cda_m2_estimate) * v_air;
            force_body += f_pilot;
            moment_body += cross(r_pilot_cg, f_pilot);
        }
    }

    // Reserve drag at the bridle, above the pilot
    if (s.reserve > 0.0) {
        const Vec3 r_reserve_cg = Vec3{0.0, 0.0, -kReserveRiserM} - cg_from_pilot;
        const Vec3 reserve_world = s.position + quat_rotate(s.attitude, r_reserve_cg);
        const Vec3 wind_reserve_body = quat_rotate_inv(s.attitude, world.wind(reserve_world, t));
        const Vec3 v_air = v_body + cross(s.omega_body, r_reserve_cg) - wind_reserve_body;
        const Vec3 f_reserve = (-0.5 * rho * norm(v_air) * kReserveCda * s.reserve) * v_air;
        force_body += f_reserve;
        moment_body += cross(r_reserve_cg, f_reserve);
        moment_body -= s.omega_body * (kReserveDamping * s.reserve);
    }

    // Rotational aerodynamic damping (estimate)
    moment_body.x -= wing_sheet_.roll_damping_nms_estimate * s.omega_body.x;
    moment_body.y -= (wing_sheet_.pitch_damping_nms_estimate +
                      kBStallPitchDamping * std::max(s.b_stall, most_stalled)) *
                     s.omega_body.y;
    moment_body.z -= wing_sheet_.yaw_damping_nms_estimate * s.omega_body.z;

    if (has_incident_or_surge) {
        // Canopy forward pitch surge ("abattée") pulls the harness nose-down
        moment_body.y -= 24.0 * s.canopy_surge_rad;
    }

    const double b_recovery = b_stall_held_ ? 0.0 : s.b_stall;
    const double stall_recovery = (stall_held_left_ || stall_held_right_) ? 0.0 : most_stalled;
    if (const double recovery = std::max(b_recovery, stall_recovery); recovery > 0.0) {
        const double blend =
            clamp((1.0 - recovery) / 0.25, 0.0, 1.0) * clamp(recovery / 0.35, 0.0, 1.0) * wing_left;
        const Vec3 fwd = quat_rotate(s.attitude, {1.0, 0.0, 0.0});
        const Vec3 right = quat_rotate(s.attitude, {0.0, 1.0, 0.0});
        const double level = std::max(0.2, std::hypot(fwd.x, fwd.y));
        const Vec3 v_target =
            wind_sum * 0.5 + Vec3{kBStallExitSpeedMs * fwd.x / level,
                                  kBStallExitSpeedMs * fwd.y / level, -kBStallExitSinkMs};
        const Vec3 fly_out = (Vec3{0.0, 0.0, gravity_enabled_ ? kGravity : 0.0} +
                              (v_target - s.velocity) / kBStallExitTauS) *
                             derived_.total_mass_kg;
        const Vec3 level_out =
            Vec3{right.z, -fwd.z, 0.0} * kBStallExitStiffness - s.omega_body * kBStallExitDamping;
        force_body = force_body * (1.0 - blend) + quat_rotate_inv(s.attitude, fly_out) * blend;
        moment_body = moment_body * (1.0 - blend) + level_out * blend;
    }

    force_enu += quat_rotate(s.attitude, force_body);
    force_enu_out = force_enu;
    moment_body_out = moment_body;

    if (diag_out != nullptr) {
        const Vec3 wind_canopy = wind_sum * 0.5;
        const Vec3 v_rel_body = v_body - quat_rotate_inv(s.attitude, wind_canopy);
        const double airspeed = norm(v_rel_body);
        diag_out->airspeed_ms = airspeed;
        diag_out->alpha_rad = std::atan2(v_rel_body.z, std::max(1e-6, std::abs(v_rel_body.x)));
        diag_out->beta_rad =
            (airspeed > 1e-6) ? std::asin(clamp(v_rel_body.y / airspeed, -1.0, 1.0)) : 0.0;
        diag_out->density_ratio = rho / kSeaLevelDensity;
        diag_out->local_wind_enu = wind_canopy;
    }
}

ParagliderSport::StateDerivative ParagliderSport::evaluate_derivative(const RigidState& s,
                                                                      SimTime t,
                                                                      const WorldQuery& world,
                                                                      Diagnostics* diag_out) const {
    Vec3 force_enu{};
    Vec3 moment_body{};
    Mat3 inertia_body{};
    compute_forces_and_moments(s, t, world, force_enu, moment_body, inertia_body, diag_out);

    const Vec3 accel_enu = force_enu / derived_.total_mass_kg;
    const Vec3 i_omega = mul(inertia_body, s.omega_body);
    const Vec3 rhs = moment_body - cross(s.omega_body, i_omega);
    const Vec3 d_omega = mul(inverse(inertia_body), rhs);

    StateDerivative deriv;
    deriv.d_position = s.velocity;
    deriv.d_velocity = accel_enu;
    deriv.d_attitude = quat_derivative(s.attitude, s.omega_body);
    deriv.d_omega_body = d_omega;
    return deriv;
}

void ParagliderSport::update_smoothed_controls(const ParaglidingCommand& target, double dt) {
    const double tau = wing_sheet_.control_tau_s_estimate;
    const double rate = wing_sheet_.control_rate_limit_per_s_estimate;
    state_.brake_left =
        clamp(smooth_control(state_.brake_left, target.brake_left(), tau, rate, dt), 0.0, 1.0);
    state_.brake_right =
        clamp(smooth_control(state_.brake_right, target.brake_right(), tau, rate, dt), 0.0, 1.0);
    state_.weight_shift =
        clamp(smooth_control(state_.weight_shift, target.weight_shift(), tau, rate, dt), -1.0, 1.0);
    state_.speed_bar =
        clamp(smooth_control(state_.speed_bar, target.speed_bar(), tau, rate, dt), 0.0, 1.0);
    state_.riser_a =
        clamp(smooth_control(state_.riser_a, target.riser_a(), tau, rate, dt), 0.0, 1.0);
    state_.run_throttle =
        clamp(smooth_control(state_.run_throttle, target.run_throttle(), tau, rate, dt), -1.0, 1.0);
    state_.ground_yaw_rate = clamp(
        smooth_control(state_.ground_yaw_rate, target.ground_yaw_rate(), tau, rate, dt), -1.0, 1.0);
}

void ParagliderSport::update_manoeuvres(const ParaglidingCommand& target, Tick tick,
                                        EventSink& events) {
    auto emit_ev = [&](const char* type, const char* msg) {
        Event ev;
        ev.tick = tick + 1;
        ev.time_s = static_cast<double>(tick + 1) * dt_s_;
        ev.type = type;
        ev.message = msg;
        ev.position = state_.position;
        ev.value = -state_.velocity.z;
        events.emit(std::move(ev));
    };
    auto approach = [this](double current, double goal, double pull_rate, double release_rate) {
        return (goal > current) ? std::min(goal, current + pull_rate * dt_s_)
                                : std::max(goal, current - release_rate * dt_s_);
    };

    // A reserve cannot be put back.
    if (target.reserve_thrown() && !reserve_thrown_) {
        reserve_thrown_ = true;
        emit_ev("reserve_thrown", "Reserve parachute thrown");
    }
    if (reserve_thrown_) {
        reserve_delay_s_ += dt_s_;
        if (reserve_delay_s_ > kReserveSnatchS) {
            state_.reserve = std::min(1.0, state_.reserve + dt_s_ / kReserveInflateS);
        }
    }

    const bool pull_b = target.b_stall() > 0.5 && !reserve_thrown_;
    state_.b_stall = approach(state_.b_stall, pull_b ? 1.0 : 0.0, 1.4, kBStallExitRate);
    if (pull_b && !b_stall_held_) {
        emit_ev("b_stall_entry", "B risers pulled");
    } else if (!pull_b && b_stall_held_ && !reserve_thrown_) {
        // The profile reopens and the canopy dives forward to fly again.
        canopy_surge_rate_rads_ += kBStallExitSurge * state_.b_stall;
        emit_ev("b_stall_exit", "B risers released");
    }
    b_stall_held_ = pull_b;

    // Folded tips reopen by themselves; a brake pump speeds them up.
    const double ears = (pull_b || reserve_thrown_) ? 0.0 : target.big_ears();
    const double brake_avg = 0.5 * (state_.brake_left + state_.brake_right);
    state_.big_ears = approach(state_.big_ears, ears, 1.3, 0.55 + 0.9 * brake_avg);
}

void ParagliderSport::update_stall_and_spiral(const ParaglidingCommand& target, Tick tick,
                                              EventSink& events) {
    const bool available = target.b_stall() <= 0.5 && state_.b_stall < 0.1 && !reserve_thrown_ &&
                           state_.big_ears < 0.3 && last_diag_.airspeed_ms > 0.1;

    // Recent chordwise speed: a sinking wing has little of it, and a loaded wing needs more. The
    // delay keeps a short flare or a quick reversal from stalling.
    const double load_scale = std::sqrt(last_diag_.density_ratio / clamp(load_factor_, 0.7, 4.0));
    const double chordwise = last_diag_.airspeed_ms * std::cos(last_diag_.alpha_rad) * load_scale;
    stall_speed_ms_ += (chordwise - stall_speed_ms_) * (1.0 - std::exp(-dt_s_ / kStallSpeedTauS));
    const double attached_limit =
        kStallBrake + kStallBrakeSlope * (stall_speed_ms_ - kStallBrakeSpeedMs);
    bool full_stall_released = false;
    const auto update_side = [&](double brake, double& sep, bool& held) {
        const double critical =
            clamp(attached_limit - kStallHysteresis * sep, kStallHoldBrake, 2.0);
        if (!available) {
            held = false;
        } else if (held && brake < kStallHoldBrake) {
            held = false;
            full_stall_released = true;
        }
        if (held) {
            sep = std::min(1.0, sep + kStallDevelopRate * dt_s_);
        } else if (available && brake > critical) {
            sep = std::min(1.0, sep + kStallGrowth * (brake - critical) * dt_s_);
            held = sep >= kStallLatch;
        } else {
            sep = std::max(0.0, sep - kStallRecoverRate * dt_s_);
        }
    };
    const double both_before = std::min(state_.stall_left, state_.stall_right);
    update_side(state_.brake_left, state_.stall_left, stall_held_left_);
    update_side(state_.brake_right, state_.stall_right, stall_held_right_);
    if (full_stall_released && !stall_held_left_ && !stall_held_right_) {
        // The canopy refills and dives ahead of the pilot. Brakes damp it.
        canopy_surge_rate_rads_ += kStallExitSurge * both_before;
    }

    // Spiral dive: a hard turn held on. Weight shift on the same side brings it on at once, brake
    // alone after most of a full turn.
    const double brake_turn = clamp(state_.brake_right - state_.brake_left, -0.9, 0.9);
    const double turn = brake_turn + kSpiralShiftDrive * state_.weight_shift;
    const double side = (state_.spiral != 0.0) ? state_.spiral : turn;
    const double sgn = (side >= 0.0) ? 1.0 : -1.0;
    const double drive = turn * sgn;
    const double bank =
        -std::asin(clamp(quat_rotate(state_.attitude, {0.0, 1.0, 0.0}).z, -1.0, 1.0)) * sgn;
    if (available && brake_turn * sgn > kSpiralEntryBrake && bank > kSpiralBuildBankRad) {
        steep_turn_rad_ += std::abs(quat_rotate(state_.attitude, state_.omega_body).z) * dt_s_;
    } else {
        steep_turn_rad_ = 0.0;
    }
    const double engaged = std::abs(state_.spiral);
    double goal = 0.0;
    if (available && state_.stall_left + state_.stall_right < 0.2) {
        if (engaged > 0.25) {
            const double let_go = wing_sheet_.spiral_let_go_drive;
            goal = clamp((drive - let_go) / (kSpiralHoldDrive - let_go), 0.0, 1.0);
        } else if ((drive > kSpiralEntryDrive && bank > kSpiralEntryBankRad) ||
                   steep_turn_rad_ > kSpiralEntryTurnRad * wing_sheet_.spiral_entry_time) {
            goal = 1.0;
        }
    }
    const double tau = (goal > engaged) ? kSpiralEntryTauS * wing_sheet_.spiral_entry_time
                                        : kSpiralExitTauS * wing_sheet_.spiral_exit_time;
    double next = engaged + (goal - engaged) * (1.0 - std::exp(-dt_s_ / tau));
    if (goal == 0.0 && next < 1e-4) {
        next = 0.0;
    }
    state_.spiral = sgn * next;

    // Report each incident once per occurrence.
    const double low = std::min(state_.stall_left, state_.stall_right);
    const double high = std::max(state_.stall_left, state_.stall_right);
    int kind = incident_kind_;
    if (low > 0.6) {
        kind = 1;
    } else if (high > 0.6 && low < 0.3) {
        kind = 2;
    } else if (next > 0.4) {
        kind = 3;
    } else if (high < 0.05 && next < 0.1) {
        kind = 0;
    }
    if (kind != incident_kind_) {
        constexpr std::array<std::array<const char*, 2>, 4> kText = {{
            {"flight_recovered", "Normal flight again"},
            {"full_stall", "Full stall: both brakes held too deep"},
            {"spin", "Spin: one half of the wing stalled"},
            {"spiral_dive", "Spiral dive engaged"},
        }};
        Event ev;
        ev.tick = tick + 1;
        ev.time_s = static_cast<double>(tick + 1) * dt_s_;
        ev.type = kText[static_cast<std::size_t>(kind)][0];
        ev.message = kText[static_cast<std::size_t>(kind)][1];
        ev.position = state_.position;
        ev.value = -state_.velocity.z;
        events.emit(std::move(ev));
        incident_kind_ = kind;
    }
}

void ParagliderSport::update_pilot_motion(const StateDerivative& k) {
    Vec3 cg_from_pilot{};
    Mat3 inertia{};
    compute_mass_properties(state_.weight_shift, cg_from_pilot, inertia);
    const double y_pilot = state_.weight_shift * wing_sheet_.weight_shift_max_offset_m_estimate;
    const Vec3 r = Vec3{0.0, y_pilot, 0.0} - cg_from_pilot;
    const Vec3 accel_free = k.d_velocity + Vec3{0.0, 0.0, gravity_enabled_ ? kGravity : 0.0};
    const Vec3 f = quat_rotate_inv(state_.attitude, accel_free) + cross(k.d_omega_body, r) +
                   cross(state_.omega_body, cross(state_.omega_body, r));
    load_factor_ = norm(f) / kGravity;

    // The pilot hangs along -f in the wing frame.
    const double free_swing = clamp(std::atan2(-f.y, std::max(0.3 * kGravity, -f.z)), -0.6, 0.6);
    const double rest = kHarnessSwingGain * free_swing + kHarnessShiftRad * state_.weight_shift;
    const double accel = kHarnessSwingRadS * kHarnessSwingRadS * (rest - harness_roll_rad_) -
                         2.0 * kHarnessSwingZeta * kHarnessSwingRadS * harness_roll_rate_rads_;
    harness_roll_rate_rads_ += accel * dt_s_;
    harness_roll_rad_ = clamp(harness_roll_rad_ + harness_roll_rate_rads_ * dt_s_, -0.5, 0.5);
}

// With the wind in the back, the pilot starts facing a wing laid out into the wind.
double ParagliderSport::laid_out_heading(const WorldQuery& world, Vec3 position,
                                         double pilot_heading_rad, SimTime t) {
    const Vec3 wind = world.wind(position + Vec3{0.0, 0.0, 2.0}, t);
    const double from_behind =
        wind.x * std::sin(pilot_heading_rad) + wind.y * std::cos(pilot_heading_rad);
    return (from_behind > 1.0) ? wrap_angle_rad(pilot_heading_rad + kPi) : pilot_heading_rad;
}

void ParagliderSport::update_wing_heading(double headwind_ms, double wing_airflow_ms,
                                          double yaw_rate_rads, const Vec3& wind_enu) {
    const double from_pilot = wrap_angle_rad(wing_heading_rad_ - ground_heading_rad_);
    const double apart = std::abs(from_pilot);
    double goal = wing_heading_rad_;
    double tau = 1.0;
    double max_rate = 1.5;
    if (flight_phase_ == FlightPhase::GroundReady) {
        // The pilot stands still: the wing is laid out again behind, or in front when the wind
        // comes from behind.
        if (std::abs(yaw_rate_rads) > 0.05 || std::abs(ground_speed_ms_) > 0.3) {
            return;
        }
        if (headwind_ms < -1.0) {
            goal = ground_heading_rad_ + kPi;
        } else if (apart < kFacingWingRad) {
            goal = ground_heading_rad_;
        }
    } else if (apart < kFacingAheadRad) {
        goal = ground_heading_rad_;  // Towed by the pilot
        tau = 0.5;
    } else if (apart > kFacingWingRad) {
        goal = ground_heading_rad_ + kPi;  // Steered from the front, more slowly
        tau = 3.0;
        max_rate = 0.4;
    }
    double rate = clamp(wrap_angle_rad(goal - wing_heading_rad_) / tau, -max_rate, max_rate);
    if (flight_phase_ != FlightPhase::GroundReady && std::hypot(wind_enu.x, wind_enu.y) > 0.5) {
        // A wing in the air turns into the wind.
        const double into_wind = std::atan2(-wind_enu.x, -wind_enu.y) - wing_heading_rad_;
        rate += 0.25 * std::sin(into_wind) * clamp(wing_airflow_ms / 4.0, 0.0, 1.5);
    }
    wing_heading_rad_ = wrap_angle_rad(wing_heading_rad_ + rate * dt_s_);
}

void ParagliderSport::step_ground(Tick tick, SimTime t, const WorldQuery& world,
                                  EventSink& events) {
    if (tick == 0) {
        // The host may have set another wind since the session was made.
        wing_heading_rad_ = laid_out_heading(world, state_.position, ground_heading_rad_, t);
    }
    const double brake_avg = 0.5 * (state_.brake_left + state_.brake_right);
    const double brake_diff = state_.brake_right - state_.brake_left;
    const double run = state_.run_throttle;
    const bool overhead = flight_phase_ == FlightPhase::GroundHandling;
    const double turned = std::abs(wrap_angle_rad(wing_heading_rad_ - ground_heading_rad_));
    const bool facing_ahead = turned < kFacingAheadRad;

    // The pilot turns on the spot. Overhead, a brake also pulls the pilot round with the wing.
    double yaw_rate_rads = state_.ground_yaw_rate * kMaxGroundYawRateRadS;
    if (overhead && facing_ahead) {
        yaw_rate_rads += 0.35 * brake_diff;
    }
    ground_heading_rad_ = wrap_angle_rad(ground_heading_rad_ + yaw_rate_rads * dt_s_);
    const Vec3 h_hat{std::sin(ground_heading_rad_), std::cos(ground_heading_rad_), 0.0};

    // Speed of the pilot along the ground. A wing overhead that already carries part of the weight
    // makes the strides longer; one that is still coming up holds the pilot back.
    const TerrainSample ts_cur = world.terrain({state_.position.x, state_.position.y});
    const double downslope_sin =
        clamp(h_hat.x * ts_cur.normal.x + h_hat.y * ts_cur.normal.y, -0.7, 0.7);
    const AirState air = world.air(state_.position, t);
    const double weight_n = derived_.total_mass_kg * kGravity;
    double target_speed_ms = (overhead ? 1.5 : 1.0) * run;
    if (run >= 0.0) {
        double top_ms = 3.8;
        if (!overhead && turned > kFacingWingRad) {
            top_ms = 1.0;  // Towards a wing on the ground: the pilot only walks
        } else if (flight_phase_ == FlightPhase::Inflating) {
            top_ms = 4.2;
        } else if (overhead) {
            top_ms = clamp(
                5.5 + 1.5 * std::max(0.0, downslope_sin) + 2.0 * launch_lift_ - 2.0 * brake_avg,
                0.0, 7.8);
        }
        target_speed_ms = top_ms * run;
        if (run_on_s_ > 0.0) {
            // The wing still flies and draws the pilot down the slope.
            const double drawn =
                0.7 * kGravity * std::max(0.0, downslope_sin) * std::min(1.0, launch_lift_);
            target_speed_ms =
                std::max(target_speed_ms, std::min(9.0, ground_speed_ms_ + 0.6 * drawn));
        }
    }
    ground_speed_ms_ += (target_speed_ms - ground_speed_ms_) * (1.0 - std::exp(-dt_s_ / 0.6));

    // Follow the terrain. The speed is along the slope, so a steep one is not run down faster.
    const double level = std::sqrt(1.0 - downslope_sin * downslope_sin);
    state_.position.x += h_hat.x * ground_speed_ms_ * level * dt_s_;
    state_.position.y += h_hat.y * ground_speed_ms_ * level * dt_s_;
    const TerrainSample ts = world.terrain({state_.position.x, state_.position.y});
    if (ts.in_bounds) {
        state_.position.z = ts.height_m;
    }
    ground_contact_ = true;
    const double vx = h_hat.x * ground_speed_ms_ * level;
    const double vy = h_hat.y * ground_speed_ms_ * level;
    const double nz = std::max(ts.normal.z, 0.2);
    // The legs smooth the edges of the terrain mesh.
    const double vz_ground = -(vx * ts.normal.x + vy * ts.normal.y) / nz;
    state_.velocity.z += (vz_ground - state_.velocity.z) * (1.0 - std::exp(-dt_s_ / 0.12));
    state_.velocity = Vec3{vx, vy, state_.velocity.z};

    // Air at the wing, which is about as high as it has come up. Only what enters the leading edge
    // counts: wind in the pilot's back fills a wing that the pilot faces.
    const Vec3 wind_pilot = world.wind(state_.position + Vec3{0.0, 0.0, 2.0}, t);
    const double height_m =
        1.0 + std::cos(canopy_pitch_rad_) * (derived_.canopy_z_above_pilot_m - 1.0);
    const Vec3 v_air = state_.velocity - world.wind(state_.position + Vec3{0.0, 0.0, height_m}, t);
    const Vec3 w_hat{std::sin(wing_heading_rad_), std::cos(wing_heading_rad_), 0.0};
    const Vec3 w_right{w_hat.y, -w_hat.x, 0.0};
    const double airflow = std::max(0.0, dot(v_air, w_hat));
    const double from_right = dot(v_air, w_right);
    const double headwind = -dot(wind_pilot, h_hat);
    update_wing_heading(headwind, airflow, yaw_rate_rads, wind_pilot);

    auto emit_event = [&](const char* type, const char* msg, double val) {
        Event ev;
        ev.tick = tick + 1;
        ev.time_s = static_cast<double>(tick + 1) * dt_s_;
        ev.type = type;
        ev.message = msg;
        ev.position = state_.position;
        ev.value = val;
        events.emit(std::move(ev));
    };

    // The front risers, or a decided run with the wing behind, open the leading edge.
    const double run_pull = (facing_ahead && run > 0.4) ? 0.9 * run : 0.0;
    const double pull = std::max(state_.riser_a, run_pull);
    if (flight_phase_ == FlightPhase::GroundReady) {
        canopy_pitch_rad_ = kWingDownRad;
        canopy_rate_rads_ = canopy_roll_rad_ = 0.0;
        wing_folded_ = false;
        if (state_.riser_a > 0.15 ||
            (run_pull > 0.0 && (airflow > 2.5 || ground_speed_ms_ > 2.0))) {
            flight_phase_ = FlightPhase::Inflating;
            emit_event("inflation_started", "Canopy inflation started", airflow);
        }
    } else {
        // Swing of the wing over the pilot. Low down it needs the risers, higher it flies by
        // itself, and it comes down without air or with deep brakes.
        const auto ease = [](double x, double lo, double hi) {
            const double u = clamp((x - lo) / (hi - lo), 0.0, 1.0);
            return u * u * (3.0 - 2.0 * u);
        };
        const double own = ease(canopy_pitch_rad_, -1.05, -0.45);
        const double deep = clamp((brake_avg - 0.70) / 0.2, 0.0, 1.0);
        const double up = wing_folded_ ? 0.0
                                       : ease(airflow, kWingFillMinMs, kWingFillMs) *
                                             (pull + (1.0 - pull) * own) * (1.0 - deep);
        // Held in a strong wind the risers pull it far ahead. A run does not: the pilot follows.
        const double wind_in = airflow - std::max(0.0, vx * w_hat.x + vy * w_hat.y);
        const double strong = std::max(1.0, wind_in / kRiserLeadMs);
        const double flying =
            kRiserLeadRad * state_.riser_a * strong * strong - kBrakeLagRad * brake_avg;
        const double goal = kWingDownRad - 0.18 + (flying - kWingDownRad + 0.18) * up;
        const double fall = kWingFallRadS + 1.2 * brake_avg;
        const double omega =
            fall +
            (clamp(kWingSwingPerMs * airflow, kWingSwingMinRadS, kWingSwingMaxRadS) - fall) * up;
        const double zeta = kWingSwingDamping + kWingBrakeDamping * brake_avg;
        canopy_rate_rads_ +=
            (omega * omega * (goal - canopy_pitch_rad_) - 2.0 * zeta * omega * canopy_rate_rads_) *
            dt_s_;
        canopy_pitch_rad_ += canopy_rate_rads_ * dt_s_;

        // To the side: brakes and body steer the wing, a cross wind pushes it over.
        const double target_roll =
            clamp(-0.04 * from_right + 0.35 * brake_diff + 0.20 * state_.weight_shift, -0.45, 0.45);
        canopy_roll_rad_ += (target_roll - canopy_roll_rad_) * (1.0 - std::exp(-dt_s_ / 0.35));

        if (canopy_pitch_rad_ > kWingOvershootRad) {
            canopy_pitch_rad_ = kWingOvershootRad;
            canopy_rate_rads_ = 0.0;
            wing_folded_ = true;
            flight_phase_ = FlightPhase::Inflating;
            emit_event("canopy_overshoot", "The wing shot ahead and folded: brake it as it rises",
                       airflow);
        } else if (canopy_pitch_rad_ <= kWingDownRad) {
            canopy_pitch_rad_ = kWingDownRad;
            canopy_rate_rads_ = std::max(0.0, canopy_rate_rads_);
            if (wing_folded_ || pull < 0.05) {
                flight_phase_ = FlightPhase::GroundReady;
                wing_folded_ = false;
                canopy_roll_rad_ = 0.0;
                emit_event("inflation_aborted", "Inflation aborted; canopy returned to ground",
                           0.0);
            }
        } else if (flight_phase_ == FlightPhase::Inflating && !wing_folded_ &&
                   (canopy_pitch_rad_ > kWingOverheadRad ||
                    (canopy_pitch_rad_ > kWingHeldBackRad && std::abs(canopy_rate_rads_) < 0.1))) {
            flight_phase_ = FlightPhase::GroundHandling;
            emit_event("canopy_overhead", "Canopy stabilized overhead", airflow);
        } else if (overhead && canopy_pitch_rad_ < kWingLostRad) {
            flight_phase_ = FlightPhase::Inflating;
        }
    }
    // Overhead counts as fully up; the last 20 degrees blend into it when the wing falls back.
    inflation_progress_ = clamp((flight_phase_ == FlightPhase::GroundHandling)
                                    ? 1.2 + canopy_pitch_rad_
                                    : 1.0 - canopy_pitch_rad_ / kWingDownRad,
                                0.0, 1.0);

    // Lift of a wing towed by the run. On a slope the air comes from below, so the same speed
    // carries more. The lines keep the wing short of its stall.
    const double sink = -v_air.z;
    const double flow = std::atan2(sink, std::max(airflow, 0.5));
    const double alpha = clamp(derived_.rigging_angle_rad + flow + kLaunchTowRad, -0.05,
                               derived_.alpha_stall_rad - kLaunchStallMarginRad);
    const double cl = compute_cl(alpha, brake_avg, wing_sheet_, derived_.alpha_stall_rad);
    const double lift_n = 0.5 * air.density_kgm3 * (airflow * airflow + sink * sink) *
                          wing_sheet_.projected_area_m2 * cl;
    const bool carrying = flight_phase_ == FlightPhase::GroundHandling && facing_ahead;
    launch_lift_ =
        carrying ? clamp(lift_n * std::cos(canopy_pitch_rad_) / (weight_n * nz), 0.0, 1.5) : 0.0;

    // The body leans into the angle it will fly at as the wing takes the weight.
    const double lean = std::min(1.0, launch_lift_) * (alpha - derived_.rigging_angle_rad - flow);
    ground_pitch_rad_ += (lean - ground_pitch_rad_) * (1.0 - std::exp(-dt_s_ / 0.15));
    state_.attitude = quat_from_heading_pitch_roll_enu(ground_heading_rad_, ground_pitch_rad_, 0.0);
    state_.omega_body = Vec3{0.0, 0.0, yaw_rate_rads};

    // Telemetry of the air felt by the pilot
    const Vec3 v_rel_body = quat_rotate_inv(state_.attitude, state_.velocity - wind_pilot);
    last_diag_.airspeed_ms = norm(v_rel_body);
    last_diag_.alpha_rad = std::atan2(v_rel_body.z, std::max(1e-6, std::abs(v_rel_body.x)));
    last_diag_.beta_rad = (last_diag_.airspeed_ms > 1e-6)
                              ? std::asin(clamp(v_rel_body.y / last_diag_.airspeed_ms, -1.0, 1.0))
                              : 0.0;
    last_diag_.local_wind_enu = wind_pilot;

    // The feet leave the ground once the wing carries the weight, after a stride or two. Speed
    // and attitude go on as they
    // are; only the last stride pushes away from the slope.
    run_on_s_ = std::max(0.0, run_on_s_ - dt_s_);
    carried_s_ = (launch_lift_ > 1.0) ? carried_s_ + dt_s_ : 0.0;
    if ((launch_lift_ > kLoadedLift || carried_s_ > kLoadedS) &&
        run_on_s_ < kRunOnS - kRunOnDownS && std::abs(canopy_roll_rad_) < 0.44 &&
        brake_avg < 0.70) {
        flight_phase_ = FlightPhase::Airborne;
        ground_contact_ = false;
        launch_hop_ = true;
        launch_lift_ = carried_s_ = run_on_s_ = 0.0;
        canopy_pitch_rad_ = canopy_rate_rads_ = canopy_roll_rad_ = 0.0;
        inflation_progress_ = 1.0;
        state_.position.z += 0.05;
        state_.velocity += ts.normal * kLiftoffNormalMs;
        state_.omega_body = Vec3{};
        ground_pitch_rad_ = 0.0;
        emit_event("liftoff", "Pilot lifted off from launch", norm(v_air));
    }
}

void ParagliderSport::check_ground_contact(Tick tick, const WorldQuery& world, EventSink& events) {
    const TerrainSample ts = world.terrain({state_.position.x, state_.position.y});
    if (!ts.in_bounds) {
        return;
    }
    const Vec3 right = quat_rotate(state_.attitude, {0.0, 1.0, 0.0});
    const double roll = -std::asin(clamp(right.z, -1.0, 1.0));
    const bool feet_down = state_.position.z <= ts.height_m;
    bool wing_down = false;
    if (!feet_down && state_.position.z < ts.height_m + wing_sheet_.projected_span_m) {
        for (const double side : {-0.5, 0.5}) {
            const Vec3 tip = state_.position +
                             quat_rotate(state_.attitude, {0.0, side * wing_sheet_.projected_span_m,
                                                           -derived_.canopy_z_above_pilot_m});
            const TerrainSample at_tip = world.terrain({tip.x, tip.y});
            wing_down = wing_down || (at_tip.in_bounds && tip.z < at_tip.height_m);
        }
    }
    if (!feet_down && !wing_down) {
        return;
    }

    impact_ms_ = std::max(0.0, -dot(state_.velocity, ts.normal));
    const double ground_speed = std::hypot(state_.velocity.x, state_.velocity.y);
    crash_cause_ = CrashCause::None;
    const char* message = "Pilot touchdown on terrain";
    if (impact_ms_ > (state_.reserve > 0.8 ? kReserveImpactMs : kCrashImpactMs)) {
        crash_cause_ = CrashCause::Impact;
        message = "Crash: hit the ground too hard";
    } else if (wing_down) {
        crash_cause_ = CrashCause::WingStrike;
        message = "Crash: the wing touched the ground in flight";
    } else if (state_.reserve < 0.8 && std::abs(roll) > kCrashBankRad) {
        crash_cause_ = CrashCause::Bank;
        message = "Crash: steep bank at ground contact";
    } else if (ground_speed > kCrashGroundSpeedMs) {
        crash_cause_ = CrashCause::Speed;
        message = "Crash: too fast over the ground";
    } else if (ts.normal.z < kCrashSlopeNz) {
        crash_cause_ = CrashCause::Slope;
        message = "Crash: ground too steep to land";
    }
    const bool crashed = crash_cause_ != CrashCause::None;
    // The first strides of a launch often touch again: the pilot runs on under the wing.
    const bool run_on = launch_hop_ && !crashed;
    if (run_on) {
        impact_ms_ = 0.0;
    } else if (crashed) {
        landing_outcome_ = LandingOutcome::Crash;
    } else if (impact_ms_ > kHardImpactMs || ground_speed > kHardGroundSpeedMs) {
        landing_outcome_ = LandingOutcome::Hard;
        message = "Hard landing";
    } else {
        landing_outcome_ = LandingOutcome::Soft;
    }

    const Vec3 fwd = quat_rotate(state_.attitude, {1.0, 0.0, 0.0});
    ground_heading_rad_ = std::atan2(fwd.x, fwd.y);
    landing_pitch_rad_ = std::asin(clamp(fwd.z, -1.0, 1.0));
    landing_roll_rad_ = roll;
    landing_course_rad_ = (ground_speed > 0.3) ? std::atan2(state_.velocity.x, state_.velocity.y)
                                               : ground_heading_rad_;
    landing_time_s_ = 0.0;
    // A slope turns the speed into it: only the part along the ground is left to run out.
    ground_speed_ms_ = std::hypot(state_.velocity.x + impact_ms_ * ts.normal.x,
                                  state_.velocity.y + impact_ms_ * ts.normal.y);
    state_.position.z = std::max(state_.position.z, ts.height_m);
    state_.omega_body = Vec3{};
    flight_phase_ = run_on    ? FlightPhase::GroundHandling
                    : crashed ? FlightPhase::Crashed
                              : FlightPhase::LandingRun;
    ground_contact_ = true;
    launch_hop_ = false;
    run_on_s_ = run_on ? kRunOnS : 0.0;
    carried_s_ = 0.0;
    canopy_rate_rads_ = 0.0;
    wing_folded_ = false;
    wing_heading_rad_ = ground_heading_rad_;
    ground_pitch_rad_ = run_on ? landing_pitch_rad_ : 0.0;
    inflation_progress_ = 1.0;
    canopy_pitch_rad_ = 0.0;
    canopy_roll_rad_ = 0.0;
    state_.collapse_left = state_.collapse_right = 0.0;
    state_.canopy_surge_rad = 0.0;
    canopy_surge_rate_rads_ = 0.0;
    state_.big_ears = 0.0;
    state_.b_stall = 0.0;
    b_stall_held_ = false;
    state_.stall_left = state_.stall_right = state_.spiral = 0.0;
    stall_held_left_ = stall_held_right_ = false;
    steep_turn_rad_ = 0.0;
    incident_kind_ = 0;
    last_turbulence_ = TurbulenceSample{};
    load_factor_ = 1.0;
    harness_roll_rad_ = 0.0;
    harness_roll_rate_rads_ = 0.0;

    Event ev;
    ev.tick = tick + 1;
    ev.time_s = static_cast<double>(tick + 1) * dt_s_;
    ev.type = run_on ? "launch_run_on" : crashed ? "crash" : "touchdown";
    ev.message = message;
    if (run_on) {
        ev.message = "Feet down again: keep running";
    }
    ev.position = state_.position;
    ev.value = impact_ms_;
    events.emit(std::move(ev));
}

void ParagliderSport::step_landing(Tick tick, SimTime t, const WorldQuery& world,
                                   EventSink& events) {
    const bool crashed = flight_phase_ == FlightPhase::Crashed;
    const double brake_avg = 0.5 * (state_.brake_left + state_.brake_right);
    landing_time_s_ += dt_s_;

    // Run the remaining speed out over the ground.
    const double decel = crashed
                             ? kSlideDecelMs2
                             : kRunDecelMs2 + kRunDecelBrakeMs2 * brake_avg * inflation_progress_;
    ground_speed_ms_ = std::max(0.0, ground_speed_ms_ - decel * dt_s_);
    const double vx = std::sin(landing_course_rad_) * ground_speed_ms_;
    const double vy = std::cos(landing_course_rad_) * ground_speed_ms_;
    state_.position.x += vx * dt_s_;
    state_.position.y += vy * dt_s_;
    const TerrainSample ts = world.terrain({state_.position.x, state_.position.y});
    double vz = 0.0;
    if (ts.in_bounds) {
        // A wing strike leaves the pilot above the ground: drop the rest.
        const double drop = std::max(0.0, state_.position.z - ts.height_m);
        state_.position.z = ts.height_m + std::max(0.0, drop - 6.0 * dt_s_);
        vz = -(vx * ts.normal.x + vy * ts.normal.y) / std::max(ts.normal.z, 0.2);
    }
    state_.velocity = Vec3{vx, vy, vz};

    const double fade = std::exp(-dt_s_ / 0.25);
    landing_pitch_rad_ *= fade;
    landing_roll_rad_ *= fade;
    state_.attitude = quat_from_heading_pitch_roll_enu(ground_heading_rad_, landing_pitch_rad_,
                                                       landing_roll_rad_);

    // The wing stays overhead while the pilot runs out the landing (even through the initial
    // touchdown flare), then stalls back and collapses onto the ground once speed drops or deep
    // brakes are held past the flare.
    if (crashed) {
        inflation_progress_ = std::max(0.0, inflation_progress_ - dt_s_ / kCrashWingDownS);
    } else if (inflation_progress_ < 1.0 || ground_speed_ms_ < 1.2 ||
               (brake_avg > 0.85 && landing_time_s_ > kWingHoldMinS)) {
        inflation_progress_ = std::max(0.0, inflation_progress_ - dt_s_ / kWingDownS);
    }
    const double wing_down = 1.0 - inflation_progress_;
    // Ease-in pitch so the wing pauses overhead as it loses airspeed, then accelerates down.
    canopy_pitch_rad_ = -kHalfPi * wing_down * wing_down;
    state_.reserve = std::max(0.0, state_.reserve - dt_s_ / 2.0);

    const Vec3 wind_enu = world.wind(state_.position + Vec3{0.0, 0.0, 2.0}, t);
    const Vec3 v_rel_body = quat_rotate_inv(state_.attitude, state_.velocity - wind_enu);
    last_diag_.airspeed_ms = norm(v_rel_body);
    last_diag_.alpha_rad = 0.0;
    last_diag_.beta_rad = 0.0;
    last_diag_.local_wind_enu = wind_enu;

    if (ground_speed_ms_ > 0.0 || inflation_progress_ > 0.0 ||
        (crashed && landing_time_s_ < kCrashSettleS)) {
        return;
    }
    touchdown_ = true;
    if (!crashed) {
        flight_phase_ = FlightPhase::Landed;
    }
    Event ev;
    ev.tick = tick + 1;
    ev.time_s = static_cast<double>(tick + 1) * dt_s_;
    ev.type = "flight_ended";
    ev.message = crashed ? "Flight ended by a crash" : "Landed, wing on the ground";
    ev.position = state_.position;
    ev.value = impact_ms_;
    events.emit(std::move(ev));
}

void ParagliderSport::update_turbulence_and_incidents(Tick tick, SimTime t, const WorldQuery& world,
                                                      EventSink& events) {
    if (!aerodynamics_enabled_) {
        last_turbulence_ = TurbulenceSample{};
        return;
    }

    const Vec3 r_canopy_frd{0.0, 0.0, -derived_.canopy_z_above_pilot_m};
    const Vec3 canopy_world = state_.position + quat_rotate(state_.attitude, r_canopy_frd);
    const TurbulenceSample turb = world.turbulence(canopy_world, t);
    last_turbulence_ = turb;

    // Zero-regression fast path: in smooth air with no active surge/collapse, leave P0/P1/P2
    // state untouched.
    if (turb.intensity < 1e-4 && state_.collapse_left == 0.0 && state_.collapse_right == 0.0 &&
        std::abs(state_.canopy_surge_rad) < 1e-5 && std::abs(canopy_surge_rate_rads_) < 1e-5) {
        has_prev_canopy_wind_ = false;
        return;
    }

    const Vec3 wind_center = world.wind(canopy_world, t);
    double dw_dt = 0.0;
    if (has_prev_canopy_wind_) {
        dw_dt = clamp((wind_center.z - prev_canopy_wind_z_) / dt_s_, -20.0, 20.0);
    }
    prev_canopy_wind_z_ = wind_center.z;
    has_prev_canopy_wind_ = true;

    const double brake_avg = 0.5 * (state_.brake_left + state_.brake_right);

    // 1. Pendular canopy pitch surge ("abattée") ODE (estimate):
    // Exiting lift into sink (dw_dt < 0) or rotor downdrafts pitch the canopy forward (+surge);
    // entering lift pitches it back (-surge). Pulling brakes damps and arrests the surge.
    constexpr double kOmegaN = 2.1;
    const double zeta = 0.42 * wing_sheet_.surge_damping + 0.55 * brake_avg;
    const double max_collapse = std::max(state_.collapse_left, state_.collapse_right);
    const double down_gust = std::max(0.0, -wind_center.z);
    const double surge_drive =
        wing_sheet_.surge_gain *
            (-0.28 * dw_dt + 1.35 * turb.intensity * down_gust + 2.40 * max_collapse) -
        2.60 * brake_avg;
    const double d_surge_rate = surge_drive - 2.0 * zeta * kOmegaN * canopy_surge_rate_rads_ -
                                (kOmegaN * kOmegaN) * state_.canopy_surge_rad;

    canopy_surge_rate_rads_ = clamp(canopy_surge_rate_rads_ + d_surge_rate * dt_s_, -4.5, 4.5);
    state_.canopy_surge_rad =
        clamp(state_.canopy_surge_rad + canopy_surge_rate_rads_ * dt_s_, -0.50, 0.75);

    // 2. Asymmetric & frontal collapses ("fermetures asymétriques / frontales") per wingtip:
    const Vec3 v_body = quat_rotate_inv(state_.attitude, state_.velocity);
    const double rigging_eff =
        derived_.rigging_angle_rad + state_.speed_bar * derived_.speed_bar_rigging_shift_rad;
    const double cos_anh = std::cos(derived_.arc_anhedral_rad);
    const double sin_anh = std::sin(derived_.arc_anhedral_rad);

    // Ordinary thermal edges still pitch the canopy. Only a developed shear layer
    // can unload it enough to fold. Terrain rotors can do so even close to the ground.
    const bool thermal =
        turb.zone == TurbulenceZone::ThermalShear || turb.zone == TurbulenceZone::ThermalLee;
    // In fast flow even a compact wake can have a large gust amplitude.
    double threshold =
        (turb.zone == TurbulenceZone::TerrainRotor && turb.shear_ms >= 1.0) ? 0.25 : 0.45;
    if (thermal) {
        const auto ground = world.terrain({canopy_world.x, canopy_world.y});
        const double agl = ground.in_bounds ? canopy_world.z - ground.height_m : 0.0;
        threshold = 0.55 + 0.50 * clamp((160.0 - agl) / 100.0, 0.0, 1.0);
    }

    // A half-wing that folds hangs back and unloads: the other half keeps its air (estimate). Most
    // collapses in a rotor are therefore asymmetric, and a frontal one needs the whole wing to
    // dive.
    const double open_side_help[2] = {kOpenSideHelp * state_.collapse_right,
                                      kOpenSideHelp * state_.collapse_left};

    for (int side = -1; side <= 1; side += 2) {
        const double sgn = static_cast<double>(side);
        const double brake_side = (side < 0) ? state_.brake_left : state_.brake_right;
        double& collapse_ref = (side < 0) ? state_.collapse_left : state_.collapse_right;

        // Probe outer wingtip airflow (+/- 42% projected span)
        const Vec3 r_tip_frd{0.0, sgn * 0.42 * wing_sheet_.projected_span_m,
                             -derived_.canopy_z_above_pilot_m};
        const Vec3 tip_world = state_.position + quat_rotate(state_.attitude, r_tip_frd);
        const Vec3 wind_tip_enu = world.wind(tip_world, t);
        const Vec3 wind_tip_body = quat_rotate_inv(state_.attitude, wind_tip_enu);
        const Vec3 v_air_tip = v_body + cross(state_.omega_body, r_tip_frd) - wind_tip_body;
        const double tip_speed = norm(v_air_tip);

        const Vec3 n_tip_up{0.0, -sgn * sin_anh, -cos_anh};
        const double v_down_tip = -dot(v_air_tip, n_tip_up);
        const double alpha_tip =
            std::atan2(v_down_tip, std::max(0.5, std::abs(v_air_tip.x))) + rigging_eff;

        // Effective pressurized AoA at the tip: forward surge & speed bar lower it;
        // active brake raises internal pressure and helps prevent collapses.
        const double alpha_eff = alpha_tip - 0.65 * std::max(0.0, state_.canopy_surge_rad) -
                                 0.065 * state_.speed_bar + 0.17 * brake_side +
                                 open_side_help[(side < 0) ? 0 : 1] +
                                 wing_sheet_.collapse_margin_rad;

        const double tip_down_gust =
            std::max(0.0, wind_center.z - wind_tip_enu.z) + std::max(0.0, -wind_tip_enu.z);

        const double trigger_alpha = 0.04 + 0.16 * turb.intensity;
        const double deficit = (trigger_alpha - alpha_eff) +
                               0.045 * std::max(0.0, tip_down_gust - 0.9) * turb.intensity;

        const bool unloading = tip_down_gust > 0.8 || dw_dt < -1.5;
        if (turb.intensity > threshold && (!thermal || unloading) && deficit > 0.0) {
            const double target_c =
                clamp(0.18 + 2.4 * wing_sheet_.collapse_size * deficit * turb.intensity, 0.0,
                      0.72 * wing_sheet_.collapse_size);
            if (target_c > collapse_ref) {
                collapse_ref =
                    std::min(target_c, collapse_ref + 2.8 * wing_sheet_.collapse_growth * dt_s_);
            } else {
                const double reopen_rate =
                    (0.22 * wing_sheet_.collapse_reopen_alone + 0.35 * brake_side) *
                    (1.0 - 0.50 * turb.intensity) * clamp(tip_speed / 8.0, 0.35, 1.3);
                collapse_ref = std::max(target_c, collapse_ref - reopen_rate * dt_s_);
            }
        } else if (collapse_ref > 0.0) {
            const double reopen_rate =
                (0.30 * wing_sheet_.collapse_reopen_alone + 0.42 * brake_side) *
                (1.0 - 0.45 * turb.intensity) * clamp(tip_speed / 8.0, 0.35, 1.3);
            collapse_ref = std::max(0.0, collapse_ref - reopen_rate * dt_s_);
        }
    }

    // Mirror surge & collapse roll into canopy visual channels
    canopy_pitch_rad_ = -state_.canopy_surge_rad;
    canopy_roll_rad_ = (state_.collapse_right - state_.collapse_left) * 0.55;

    // Emit incident lifecycle events on state transitions
    auto emit_ev = [&](const char* type, const char* msg, double val) {
        Event ev;
        ev.tick = tick + 1;
        ev.time_s = static_cast<double>(tick + 1) * dt_s_;
        ev.type = type;
        ev.message = msg;
        ev.position = state_.position;
        ev.value = val;
        events.emit(std::move(ev));
    };

    const bool left_now = (state_.collapse_left >= 0.20);
    const bool right_now = (state_.collapse_right >= 0.20);
    if (left_now && right_now && !(was_left_collapsed_ && was_right_collapsed_)) {
        emit_ev("frontal_collapse", "Frontal collapse in rotor/turbulence",
                0.5 * (state_.collapse_left + state_.collapse_right));
    } else {
        if (left_now && !was_left_collapsed_) {
            emit_ev("asymmetric_collapse_left", "Left asymmetric collapse in turbulence",
                    state_.collapse_left);
        }
        if (right_now && !was_right_collapsed_) {
            emit_ev("asymmetric_collapse_right", "Right asymmetric collapse in turbulence",
                    state_.collapse_right);
        }
    }
    if ((was_left_collapsed_ || was_right_collapsed_) && state_.collapse_left < 0.05 &&
        state_.collapse_right < 0.05) {
        emit_ev("collapse_reopened", "Canopy reopened", 0.0);
    }
    was_left_collapsed_ = left_now;
    was_right_collapsed_ = right_now;
}

void ParagliderSport::step(Tick tick, CommandView cmd, const WorldQuery& world, EventSink& events) {
    const SimTime t = static_cast<double>(tick) * dt_s_;
    const ParaglidingCommand target = ParaglidingCommand::from_view(cmd);

    if (touchdown_) {
        return;
    }

    update_smoothed_controls(target, dt_s_);

    if (flight_phase_ == FlightPhase::LandingRun || flight_phase_ == FlightPhase::Crashed) {
        step_landing(tick, t, world, events);
        return;
    }

    if (flight_phase_ == FlightPhase::GroundReady || flight_phase_ == FlightPhase::Inflating ||
        flight_phase_ == FlightPhase::GroundHandling) {
        step_ground(tick, t, world, events);
        return;
    }

    update_manoeuvres(target, tick, events);
    update_stall_and_spiral(target, tick, events);
    update_turbulence_and_incidents(tick, t, world, events);

    auto add_scaled = [](const RigidState& base, const StateDerivative& k, double h) -> RigidState {
        RigidState out = base;
        out.position = base.position + k.d_position * h;
        out.velocity = base.velocity + k.d_velocity * h;
        out.attitude = quat_normalize(Quat{
            base.attitude.w + k.d_attitude.w * h,
            base.attitude.x + k.d_attitude.x * h,
            base.attitude.y + k.d_attitude.y * h,
            base.attitude.z + k.d_attitude.z * h,
        });
        out.omega_body = base.omega_body + k.d_omega_body * h;
        return out;
    };

    if (integrator_ == IntegratorKind::Rk4) {
        const StateDerivative k1 = evaluate_derivative(state_, t, world, &last_diag_);
        update_pilot_motion(k1);
        const StateDerivative k2 = evaluate_derivative(add_scaled(state_, k1, 0.5 * dt_s_),
                                                       t + 0.5 * dt_s_, world, nullptr);
        const StateDerivative k3 = evaluate_derivative(add_scaled(state_, k2, 0.5 * dt_s_),
                                                       t + 0.5 * dt_s_, world, nullptr);
        const StateDerivative k4 =
            evaluate_derivative(add_scaled(state_, k3, dt_s_), t + dt_s_, world, nullptr);

        const double c = dt_s_ / 6.0;
        state_.position +=
            (k1.d_position + 2.0 * k2.d_position + 2.0 * k3.d_position + k4.d_position) * c;
        state_.velocity +=
            (k1.d_velocity + 2.0 * k2.d_velocity + 2.0 * k3.d_velocity + k4.d_velocity) * c;
        state_.attitude = quat_normalize(Quat{
            state_.attitude.w + (k1.d_attitude.w + 2.0 * k2.d_attitude.w + 2.0 * k3.d_attitude.w +
                                 k4.d_attitude.w) *
                                    c,
            state_.attitude.x + (k1.d_attitude.x + 2.0 * k2.d_attitude.x + 2.0 * k3.d_attitude.x +
                                 k4.d_attitude.x) *
                                    c,
            state_.attitude.y + (k1.d_attitude.y + 2.0 * k2.d_attitude.y + 2.0 * k3.d_attitude.y +
                                 k4.d_attitude.y) *
                                    c,
            state_.attitude.z + (k1.d_attitude.z + 2.0 * k2.d_attitude.z + 2.0 * k3.d_attitude.z +
                                 k4.d_attitude.z) *
                                    c,
        });
        state_.omega_body +=
            (k1.d_omega_body + 2.0 * k2.d_omega_body + 2.0 * k3.d_omega_body + k4.d_omega_body) * c;
    } else {
        // Semi-implicit Euler (symplectic: update velocities first, then position & attitude)
        const StateDerivative k1 = evaluate_derivative(state_, t, world, &last_diag_);
        update_pilot_motion(k1);
        state_.velocity += k1.d_velocity * dt_s_;
        state_.omega_body += k1.d_omega_body * dt_s_;
        state_.position += state_.velocity * dt_s_;
        const Quat dq = quat_derivative(state_.attitude, state_.omega_body);
        state_.attitude = quat_normalize(Quat{
            state_.attitude.w + dq.w * dt_s_,
            state_.attitude.x + dq.x * dt_s_,
            state_.attitude.y + dq.y * dt_s_,
            state_.attitude.z + dq.z * dt_s_,
        });
    }

    if (launch_hop_) {
        const TerrainSample ts = world.terrain({state_.position.x, state_.position.y});
        launch_hop_ = ts.in_bounds && state_.position.z - ts.height_m < kLaunchHopM;
    }
    if (touchdown_enabled_) {
        check_ground_contact(tick, world, events);
    }
}

void ParagliderSport::snapshot(SnapshotWriter& writer) const {
    SnapshotCommon common;
    common.position = state_.position;
    common.attitude = state_.attitude;
    common.velocity = state_.velocity;
    common.angular_velocity = state_.omega_body;
    writer.set_common(common);

    ParaglidingSnapshotPayload payload;
    payload.airspeed_ms = last_diag_.airspeed_ms;
    payload.alpha_rad = last_diag_.alpha_rad;
    payload.beta_rad = last_diag_.beta_rad;
    payload.vertical_speed_ms = state_.velocity.z;
    payload.smoothed_brake_left = state_.brake_left;
    payload.smoothed_brake_right = state_.brake_right;
    payload.smoothed_weight_shift = state_.weight_shift;
    payload.smoothed_speed_bar = state_.speed_bar;
    payload.local_wind_enu = last_diag_.local_wind_enu;
    payload.touchdown = touchdown_;
    payload.flight_phase = flight_phase_;
    payload.ground_contact = ground_contact_;
    payload.inflation_progress = inflation_progress_;
    payload.canopy_pitch_rad = canopy_pitch_rad_;
    payload.canopy_roll_rad = canopy_roll_rad_;
    payload.smoothed_riser_a = state_.riser_a;
    payload.smoothed_run_throttle = state_.run_throttle;
    payload.collapse_left = state_.collapse_left;
    payload.collapse_right = state_.collapse_right;
    payload.canopy_surge_rad = state_.canopy_surge_rad;
    payload.turbulence_intensity = last_turbulence_.intensity;
    payload.turbulence_zone = last_turbulence_.zone;
    payload.big_ears = state_.big_ears;
    payload.b_stall = state_.b_stall;
    payload.reserve = state_.reserve;
    payload.load_factor = load_factor_;
    payload.harness_roll_rad = harness_roll_rad_;
    payload.stall_left = state_.stall_left;
    payload.stall_right = state_.stall_right;
    payload.spiral = state_.spiral;
    payload.impact_ms = impact_ms_;
    payload.landing_outcome = landing_outcome_;
    payload.crash_cause = crash_cause_;
    const bool with_wing = flight_phase_ == FlightPhase::GroundReady ||
                           flight_phase_ == FlightPhase::Inflating ||
                           flight_phase_ == FlightPhase::GroundHandling;
    payload.canopy_yaw_rad =
        with_wing ? wrap_angle_rad(wing_heading_rad_ - ground_heading_rad_) : 0.0;

    writer.set_payload(std::string(kSportId), kSnapshotSchemaVersion, payload.to_bytes());
}

void ParagliderSport::hash_state(StateHasher& hasher) const {
    hasher.write_vec3(state_.position);
    hasher.write_vec3(state_.velocity);
    hasher.write_quat(state_.attitude);
    hasher.write_vec3(state_.omega_body);
    hasher.write_f64(state_.brake_left);
    hasher.write_f64(state_.brake_right);
    hasher.write_f64(state_.weight_shift);
    hasher.write_f64(state_.speed_bar);
    hasher.write_f64(state_.riser_a);
    hasher.write_f64(state_.run_throttle);
    hasher.write_f64(state_.ground_yaw_rate);
    hasher.write_f64(state_.collapse_left);
    hasher.write_f64(state_.collapse_right);
    hasher.write_f64(state_.canopy_surge_rad);
    hasher.write_f64(canopy_surge_rate_rads_);
    hasher.write_f64(prev_canopy_wind_z_);
    hasher.write_bool(has_prev_canopy_wind_);
    hasher.write_bool(touchdown_);
    hasher.write_u64(static_cast<std::uint64_t>(flight_phase_));
    hasher.write_bool(ground_contact_);
    hasher.write_f64(inflation_progress_);
    hasher.write_f64(canopy_pitch_rad_);
    hasher.write_f64(canopy_roll_rad_);
    hasher.write_f64(ground_heading_rad_);
    hasher.write_f64(ground_speed_ms_);
    hasher.write_f64(canopy_rate_rads_);
    hasher.write_f64(wing_heading_rad_);
    hasher.write_f64(ground_pitch_rad_);
    hasher.write_f64(launch_lift_);
    hasher.write_bool(wing_folded_);
    hasher.write_bool(launch_hop_);
    hasher.write_f64(run_on_s_);
    hasher.write_f64(carried_s_);
    hasher.write_f64(state_.big_ears);
    hasher.write_f64(state_.b_stall);
    hasher.write_f64(state_.reserve);
    hasher.write_f64(state_.stall_left);
    hasher.write_f64(state_.stall_right);
    hasher.write_f64(state_.spiral);
    hasher.write_f64(stall_speed_ms_);
    hasher.write_bool(stall_held_left_);
    hasher.write_bool(stall_held_right_);
    hasher.write_u64(static_cast<std::uint64_t>(incident_kind_));
    hasher.write_bool(b_stall_held_);
    hasher.write_bool(reserve_thrown_);
    hasher.write_f64(reserve_delay_s_);
    hasher.write_f64(steep_turn_rad_);
    hasher.write_u64(static_cast<std::uint64_t>(landing_outcome_));
    hasher.write_u64(static_cast<std::uint64_t>(crash_cause_));
    hasher.write_f64(impact_ms_);
    hasher.write_f64(landing_time_s_);
    hasher.write_f64(landing_course_rad_);
    hasher.write_f64(landing_pitch_rad_);
    hasher.write_f64(landing_roll_rad_);
    hasher.write_f64(load_factor_);
    hasher.write_f64(harness_roll_rad_);
    hasher.write_f64(harness_roll_rate_rads_);
    hasher.write_u64(rng_counter_);
}

void register_paragliding_sport(SportRegistry& registry) {
    registry.register_sport(std::string(ParagliderSport::kSportId),
                            []() { return std::make_unique<ParagliderSport>(); });
}

}  // namespace windsim::paragliding
