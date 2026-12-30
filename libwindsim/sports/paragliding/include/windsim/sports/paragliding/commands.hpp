#pragma once

#include "windsim/core/types.hpp"
#include "windsim/core/world_query.hpp"

#include <cstdint>
#include <vector>

namespace windsim::paragliding {

inline constexpr std::int32_t kCommandQuantScale = 10000;
inline constexpr std::uint32_t kCommandSchemaVersionV0 = 0;
inline constexpr std::uint32_t kCommandSchemaVersionV1 = 1;
inline constexpr std::uint32_t kCommandSchemaVersion = 2;
inline constexpr std::uint32_t kSnapshotSchemaVersionV0 = 0;
inline constexpr std::uint32_t kSnapshotSchemaVersion = 1;

// Flight / ground-handling phase (values match ws_flight_state_t in windsim.h).
enum class FlightPhase : std::uint8_t {
    Airborne = 0,
    Landed = 1,
    GroundReady = 2,
    Inflating = 3,
    GroundHandling = 4,
    LandingRun = 5,  // Feet on the ground, wing still flying or coming down
    Crashed = 6,
};

// How a flight ended (values match ws_landing_outcome_t and ws_crash_cause_t).
enum class LandingOutcome : std::uint8_t {
    None = 0,
    Soft = 1,
    Hard = 2,
    Crash = 3,
};

enum class CrashCause : std::uint8_t {
    None = 0,
    Impact = 1,      // Speed into the ground
    Speed = 2,       // Too fast along the ground to run it out
    Bank = 3,        // Steep bank at contact
    Slope = 4,       // Ground too steep to stand on
    WingStrike = 5,  // The wing touched the ground first
};

// Quantized paragliding command v2 (v1 launch/ground/flight controls + descent manoeuvres).
// Values are quantized to integers in units of 1/10,000 before recording.
struct ParaglidingCommand {
    std::int32_t brake_left_q = 0;       // [0, 10000]
    std::int32_t brake_right_q = 0;      // [0, 10000]
    std::int32_t weight_shift_q = 0;     // [-10000, +10000]
    std::int32_t speed_bar_q = 0;        // [0, 10000]
    std::int32_t riser_a_q = 0;          // [0, 10000]
    std::int32_t run_throttle_q = 0;     // [-10000, +10000]
    std::int32_t ground_yaw_rate_q = 0;  // [-10000, +10000]
    std::int32_t big_ears_q = 0;         // [0, 10000] outer A-line pull, folds both tips
    std::int32_t b_stall_q = 0;          // [0, 10000] symmetric B-riser pull
    std::int32_t reserve_q = 0;          // [0, 10000] above one half throws the reserve (one way)

    [[nodiscard]] static ParaglidingCommand from_normalized(
        double brake_left, double brake_right, double weight_shift, double speed_bar,
        double riser_a = 0.0, double run_throttle = 0.0, double ground_yaw_rate = 0.0,
        double big_ears = 0.0, double b_stall = 0.0, double reserve = 0.0) noexcept;

    [[nodiscard]] double brake_left() const noexcept {
        return static_cast<double>(brake_left_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double brake_right() const noexcept {
        return static_cast<double>(brake_right_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double weight_shift() const noexcept {
        return static_cast<double>(weight_shift_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double speed_bar() const noexcept {
        return static_cast<double>(speed_bar_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double riser_a() const noexcept {
        return static_cast<double>(riser_a_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double run_throttle() const noexcept {
        return static_cast<double>(run_throttle_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double ground_yaw_rate() const noexcept {
        return static_cast<double>(ground_yaw_rate_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double big_ears() const noexcept {
        return static_cast<double>(big_ears_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] double b_stall() const noexcept {
        return static_cast<double>(b_stall_q) / static_cast<double>(kCommandQuantScale);
    }
    [[nodiscard]] bool reserve_thrown() const noexcept {
        return reserve_q > kCommandQuantScale / 2;
    }

    [[nodiscard]] std::vector<std::uint8_t> to_bytes() const;
    [[nodiscard]] static ParaglidingCommand from_bytes(const std::uint8_t* data, std::size_t size);
    [[nodiscard]] static ParaglidingCommand from_view(CommandView view);
};

// Snapshot payload v1 (89-byte v0 prefix + 42-byte P2 launch/inflation/ground-handling tail = 131
// bytes).
struct ParaglidingSnapshotPayload {
    double airspeed_ms = 0.0;
    double alpha_rad = 0.0;
    double beta_rad = 0.0;
    double vertical_speed_ms = 0.0;
    double smoothed_brake_left = 0.0;
    double smoothed_brake_right = 0.0;
    double smoothed_weight_shift = 0.0;
    double smoothed_speed_bar = 0.0;
    Vec3 local_wind_enu{};
    bool touchdown = false;

    // P2 v1 extension
    FlightPhase flight_phase = FlightPhase::Airborne;
    bool ground_contact = false;
    double inflation_progress = 1.0;
    double canopy_pitch_rad = 0.0;
    double canopy_roll_rad = 0.0;
    double smoothed_riser_a = 0.0;
    double smoothed_run_throttle = 0.0;

    // P3 v2 append-only turbulence & incident extension (bytes 131..163)
    double collapse_left = 0.0;         // [0, 1] left half-wing deflation fraction
    double collapse_right = 0.0;        // [0, 1] right half-wing deflation fraction
    double canopy_surge_rad = 0.0;      // Dynamic forward pitch surge (rad, + = abattée)
    double turbulence_intensity = 0.0;  // Local turbulence intensity [0, 1]
    TurbulenceZone turbulence_zone = TurbulenceZone::None;

    // P3 v3 append-only descent manoeuvres and pilot loads (bytes 164..203)
    double big_ears = 0.0;          // [0, 1] folded tip fraction
    double b_stall = 0.0;           // [0, 1] B-stall development
    double reserve = 0.0;           // [0, 1] reserve inflation
    double load_factor = 1.0;       // Pilot specific force / g
    double harness_roll_rad = 0.0;  // Pilot swing relative to the wing (rad, + = to the right)

    // P3 v4 append-only stall, spin and spiral dive (bytes 204..227)
    double stall_left = 0.0;   // [0, 1] separated flow on the left half-wing
    double stall_right = 0.0;  // [0, 1] separated flow on the right half-wing
    double spiral = 0.0;       // [-1 left, +1 right] engaged spiral dive

    // P3 v5 append-only end of flight (bytes 228..237)
    double impact_ms = 0.0;  // Speed into the ground at first contact
    LandingOutcome landing_outcome = LandingOutcome::None;
    CrashCause crash_cause = CrashCause::None;

    // P4 v6 append-only: direction the wing faces, seen from the pilot on the ground (bytes
    // 238..245). 0: wing behind, ready to run. About pi: the pilot faces the wing.
    double canopy_yaw_rad = 0.0;

    [[nodiscard]] std::vector<std::uint8_t> to_bytes() const;
    [[nodiscard]] static ParaglidingSnapshotPayload from_bytes(const std::uint8_t* data,
                                                               std::size_t size);
};

}  // namespace windsim::paragliding
