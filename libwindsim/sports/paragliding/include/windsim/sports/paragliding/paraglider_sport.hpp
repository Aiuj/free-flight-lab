#pragma once

#include "windsim/core/clock.hpp"
#include "windsim/core/sport.hpp"
#include "windsim/sports/paragliding/commands.hpp"
#include "windsim/sports/paragliding/wing_sheet.hpp"

namespace windsim::paragliding {

enum class IntegratorKind {
    Rk4,
    SemiImplicitEuler,
};

// Rigid 6-DOF paraglider sport module with P2 launch, inflation, ground handling & landing.
class ParagliderSport final : public Sport {
public:
    static constexpr std::string_view kSportId = "paragliding";

    ParagliderSport() = default;

    [[nodiscard]] const SportDescriptor& describe() const override;
    [[nodiscard]] ValidationResult validate(const Scenario& scenario,
                                            const WorldCapabilities& world_caps) const override;
    void create(const Scenario& scenario, const WorldQuery& world, const SeedSet& seeds) override;
    void reset() override;
    void step(Tick tick, CommandView cmd, const WorldQuery& world, EventSink& events) override;
    void snapshot(SnapshotWriter& writer) const override;
    void hash_state(StateHasher& hasher) const override;

    [[nodiscard]] const WingSheet& wing_sheet() const noexcept { return wing_sheet_; }
    [[nodiscard]] const DerivedWingModel& derived_model() const noexcept { return derived_; }

private:
    struct RigidState {
        Vec3 position{};
        Vec3 velocity{};
        Quat attitude{};
        Vec3 omega_body{};
        double brake_left = 0.0;
        double brake_right = 0.0;
        double weight_shift = 0.0;
        double speed_bar = 0.0;
        double riser_a = 0.0;
        double run_throttle = 0.0;
        double ground_yaw_rate = 0.0;
        double collapse_left = 0.0;
        double collapse_right = 0.0;
        double canopy_surge_rad = 0.0;
        double big_ears = 0.0;     // Folded tip fraction [0, 1]
        double b_stall = 0.0;      // B-stall development [0, 1]
        double reserve = 0.0;      // Reserve inflation [0, 1]
        double stall_left = 0.0;   // Separated flow on the left half-wing [0, 1]
        double stall_right = 0.0;  // Separated flow on the right half-wing [0, 1]
        double spiral = 0.0;       // Engaged spiral dive [-1 left, +1 right]
    };

    struct StateDerivative {
        Vec3 d_position{};
        Vec3 d_velocity{};
        Quat d_attitude{};
        Vec3 d_omega_body{};
    };

    struct Diagnostics {
        double airspeed_ms = 0.0;
        double alpha_rad = 0.0;
        double beta_rad = 0.0;
        double density_ratio = 1.0;  // Air density relative to sea level
        Vec3 local_wind_enu{};
    };

    void compute_mass_properties(double weight_shift, Vec3& cg_from_pilot_frd,
                                 Mat3& inertia_body) const noexcept;

    void compute_forces_and_moments(const RigidState& s, SimTime t, const WorldQuery& world,
                                    Vec3& force_enu_out, Vec3& moment_body_out,
                                    Mat3& inertia_body_out, Diagnostics* diag_out) const;

    [[nodiscard]] StateDerivative evaluate_derivative(const RigidState& s, SimTime t,
                                                      const WorldQuery& world,
                                                      Diagnostics* diag_out) const;

    void update_smoothed_controls(const ParaglidingCommand& target, double dt);

    // Big ears, B-stall and reserve: pilot commands to canopy shape (estimate).
    void update_manoeuvres(const ParaglidingCommand& target, Tick tick, EventSink& events);

    // Brake stall of each half-wing (both: full stall, one: spin) and the engagement of a spiral
    // dive (estimate).
    void update_stall_and_spiral(const ParaglidingCommand& target, Tick tick, EventSink& events);

    // Pilot load factor and lateral swing below the carabiners, driven by the pilot's own
    // specific force. Output only: it does not feed back into the wing (estimate).
    void update_pilot_motion(const StateDerivative& k);

    // On the ground with the wing: laid out, coming up, overhead, and the run (estimate, ADR-0037).
    void step_ground(Tick tick, SimTime t, const WorldQuery& world, EventSink& events);

    // Where the wing faces on the ground. The pilot turns under it.
    [[nodiscard]] static double laid_out_heading(const WorldQuery& world, Vec3 position,
                                                 double pilot_heading_rad, SimTime t);
    void update_wing_heading(double headwind_ms, double wing_airflow_ms, double yaw_rate_rads,
                             const Vec3& wind_enu);

    // First contact with the terrain: decides between a landing and a crash (estimate).
    void check_ground_contact(Tick tick, const WorldQuery& world, EventSink& events);

    // From first contact to the end of the flight: run out and lower the wing, or slide to a stop
    // after a crash (estimate).
    void step_landing(Tick tick, SimTime t, const WorldQuery& world, EventSink& events);

    void update_turbulence_and_incidents(Tick tick, SimTime t, const WorldQuery& world,
                                         EventSink& events);

    WingSheet wing_sheet_{};
    DerivedWingModel derived_{};
    IntegratorKind integrator_ = IntegratorKind::Rk4;
    double dt_s_ = 0.001;
    bool aerodynamics_enabled_ = true;
    bool gravity_enabled_ = true;
    bool touchdown_enabled_ = true;

    RigidState initial_state_{};
    FlightPhase initial_phase_ = FlightPhase::Airborne;
    bool initial_ground_contact_ = false;
    double initial_inflation_ = 1.0;
    double initial_canopy_pitch_rad_ = 0.0;
    double initial_canopy_roll_rad_ = 0.0;
    double initial_ground_heading_rad_ = 0.0;
    double initial_wing_heading_rad_ = 0.0;

    RigidState state_{};
    Diagnostics last_diag_{};
    bool touchdown_ = false;
    FlightPhase flight_phase_ = FlightPhase::Airborne;
    bool ground_contact_ = false;
    double inflation_progress_ = 1.0;
    double canopy_pitch_rad_ = 0.0;
    double canopy_roll_rad_ = 0.0;
    double ground_heading_rad_ = 0.0;
    double ground_speed_ms_ = 0.0;
    double canopy_rate_rads_ = 0.0;  // Swing of the wing over the pilot, on the ground
    double wing_heading_rad_ = 0.0;  // Where the leading edge points, on the ground
    double ground_pitch_rad_ = 0.0;  // Body leaning into the run
    double launch_lift_ = 0.0;       // Share of the weight that the wing carries in the run
    bool wing_folded_ = false;       // Shot ahead and folded: down before it can come up again
    bool launch_hop_ = false;        // Just off the launch: feet may touch again without landing
    double run_on_s_ = 0.0;          // Time left of the reflex run after such a touch
    double carried_s_ = 0.0;         // Time since the wing carries the whole weight in the run
    double canopy_surge_rate_rads_ = 0.0;
    double prev_canopy_wind_z_ = 0.0;
    bool has_prev_canopy_wind_ = false;
    bool was_left_collapsed_ = false;
    bool was_right_collapsed_ = false;
    TurbulenceSample last_turbulence_{};
    bool b_stall_held_ = false;
    bool stall_held_left_ = false;
    bool stall_held_right_ = false;
    double stall_speed_ms_ = 0.0;  // Recent chordwise speed, scaled to 1 g and sea level
    int incident_kind_ = 0;        // Last reported: 0 none, 1 full stall, 2 spin, 3 spiral dive
    bool reserve_thrown_ = false;
    double reserve_delay_s_ = 0.0;
    double steep_turn_rad_ = 0.0;  // Heading change since the inner brake went deep in this turn
    LandingOutcome landing_outcome_ = LandingOutcome::None;
    CrashCause crash_cause_ = CrashCause::None;
    double impact_ms_ = 0.0;
    double landing_time_s_ = 0.0;
    double landing_course_rad_ = 0.0;  // Direction of travel over the ground
    double landing_pitch_rad_ = 0.0;   // Attitude left from the flight, fading to upright
    double landing_roll_rad_ = 0.0;
    double load_factor_ = 1.0;
    double harness_roll_rad_ = 0.0;
    double harness_roll_rate_rads_ = 0.0;
    std::uint64_t rng_counter_ = 0;
};

void register_paragliding_sport(SportRegistry& registry);

}  // namespace windsim::paragliding
