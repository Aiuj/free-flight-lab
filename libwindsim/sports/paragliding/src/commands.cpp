#include "windsim/sports/paragliding/commands.hpp"

#include "windsim/core/math.hpp"

#include <bit>
#include <cmath>
#include <stdexcept>

namespace windsim::paragliding {

namespace {

constexpr std::size_t kCommandBytesV0 = 16U;
constexpr std::size_t kCommandBytesV1 = 28U;
constexpr std::size_t kCommandBytesV2 = 40U;
constexpr std::size_t kSnapshotBytesV0 = 89U;
constexpr std::size_t kSnapshotBytesV1 = 131U;
constexpr std::size_t kSnapshotBytesV2 = 164U;
constexpr std::size_t kSnapshotBytesV3 = 204U;
constexpr std::size_t kSnapshotBytesV4 = 228U;
constexpr std::size_t kSnapshotBytesV5 = 238U;
constexpr std::size_t kSnapshotBytesV6 = 246U;

void append_i32_le(std::vector<std::uint8_t>& buf, std::int32_t v) {
    const auto u = std::bit_cast<std::uint32_t>(v);
    for (int shift = 0; shift < 32; shift += 8) {
        buf.push_back(static_cast<std::uint8_t>((u >> shift) & 0xFFU));
    }
}

std::int32_t read_i32_le(const std::uint8_t* p) {
    const std::uint32_t u =
        static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8U) |
        (static_cast<std::uint32_t>(p[2]) << 16U) | (static_cast<std::uint32_t>(p[3]) << 24U);
    return std::bit_cast<std::int32_t>(u);
}

void append_f64_le(std::vector<std::uint8_t>& buf, double v) {
    if (v == 0.0) {
        v = 0.0;
    }
    const auto u = std::bit_cast<std::uint64_t>(v);
    for (int shift = 0; shift < 64; shift += 8) {
        buf.push_back(static_cast<std::uint8_t>((u >> shift) & 0xFFULL));
    }
}

double read_f64_le(const std::uint8_t* p) {
    std::uint64_t u = 0;
    for (int i = 0; i < 8; ++i) {
        u |= static_cast<std::uint64_t>(p[i]) << (i * 8);
    }
    return std::bit_cast<double>(u);
}

}  // namespace

ParaglidingCommand ParaglidingCommand::from_normalized(double brake_left, double brake_right,
                                                       double weight_shift, double speed_bar,
                                                       double riser_a, double run_throttle,
                                                       double ground_yaw_rate, double big_ears,
                                                       double b_stall, double reserve) noexcept {
    auto quant = [](double v, double lo, double hi) -> std::int32_t {
        const double clamped = clamp(v, lo, hi);
        return static_cast<std::int32_t>(std::llround(clamped * kCommandQuantScale));
    };
    return ParaglidingCommand{
        quant(brake_left, 0.0, 1.0),       quant(brake_right, 0.0, 1.0),
        quant(weight_shift, -1.0, 1.0),    quant(speed_bar, 0.0, 1.0),
        quant(riser_a, 0.0, 1.0),          quant(run_throttle, -1.0, 1.0),
        quant(ground_yaw_rate, -1.0, 1.0), quant(big_ears, 0.0, 1.0),
        quant(b_stall, 0.0, 1.0),          quant(reserve, 0.0, 1.0),
    };
}

std::vector<std::uint8_t> ParaglidingCommand::to_bytes() const {
    std::vector<std::uint8_t> out;
    out.reserve(kCommandBytesV2);
    append_i32_le(out, brake_left_q);
    append_i32_le(out, brake_right_q);
    append_i32_le(out, weight_shift_q);
    append_i32_le(out, speed_bar_q);
    append_i32_le(out, riser_a_q);
    append_i32_le(out, run_throttle_q);
    append_i32_le(out, ground_yaw_rate_q);
    append_i32_le(out, big_ears_q);
    append_i32_le(out, b_stall_q);
    append_i32_le(out, reserve_q);
    return out;
}

ParaglidingCommand ParaglidingCommand::from_bytes(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size == 0) {
        return ParaglidingCommand{};
    }
    if (size != kCommandBytesV0 && size != kCommandBytesV1 && size != kCommandBytesV2) {
        throw std::runtime_error(
            "ParaglidingCommand expects 16 (v0), 28 (v1) or 40 (v2) bytes, got " +
            std::to_string(size));
    }
    ParaglidingCommand c;
    c.brake_left_q = read_i32_le(data);
    c.brake_right_q = read_i32_le(data + 4);
    c.weight_shift_q = read_i32_le(data + 8);
    c.speed_bar_q = read_i32_le(data + 12);
    if (size >= kCommandBytesV1) {
        c.riser_a_q = read_i32_le(data + 16);
        c.run_throttle_q = read_i32_le(data + 20);
        c.ground_yaw_rate_q = read_i32_le(data + 24);
    }
    if (size >= kCommandBytesV2) {
        c.big_ears_q = read_i32_le(data + 28);
        c.b_stall_q = read_i32_le(data + 32);
        c.reserve_q = read_i32_le(data + 36);
    }
    return c;
}

ParaglidingCommand ParaglidingCommand::from_view(CommandView view) {
    if (view.empty()) {
        return ParaglidingCommand{};
    }
    if (view.schema_version != kCommandSchemaVersion &&
        view.schema_version != kCommandSchemaVersionV1 &&
        view.schema_version != kCommandSchemaVersionV0) {
        throw std::runtime_error("Unsupported ParaglidingCommand schema_version: expected " +
                                 std::to_string(kCommandSchemaVersion) + ", found " +
                                 std::to_string(view.schema_version));
    }
    return from_bytes(view.data, view.size);
}

std::vector<std::uint8_t> ParaglidingSnapshotPayload::to_bytes() const {
    std::vector<std::uint8_t> out;
    out.reserve(kSnapshotBytesV6);
    append_f64_le(out, airspeed_ms);
    append_f64_le(out, alpha_rad);
    append_f64_le(out, beta_rad);
    append_f64_le(out, vertical_speed_ms);
    append_f64_le(out, smoothed_brake_left);
    append_f64_le(out, smoothed_brake_right);
    append_f64_le(out, smoothed_weight_shift);
    append_f64_le(out, smoothed_speed_bar);
    append_f64_le(out, local_wind_enu.x);
    append_f64_le(out, local_wind_enu.y);
    append_f64_le(out, local_wind_enu.z);
    out.push_back(touchdown ? 1U : 0U);
    out.push_back(static_cast<std::uint8_t>(flight_phase));
    out.push_back(ground_contact ? 1U : 0U);
    append_f64_le(out, inflation_progress);
    append_f64_le(out, canopy_pitch_rad);
    append_f64_le(out, canopy_roll_rad);
    append_f64_le(out, smoothed_riser_a);
    append_f64_le(out, smoothed_run_throttle);
    append_f64_le(out, collapse_left);
    append_f64_le(out, collapse_right);
    append_f64_le(out, canopy_surge_rad);
    append_f64_le(out, turbulence_intensity);
    out.push_back(static_cast<std::uint8_t>(turbulence_zone));
    append_f64_le(out, big_ears);
    append_f64_le(out, b_stall);
    append_f64_le(out, reserve);
    append_f64_le(out, load_factor);
    append_f64_le(out, harness_roll_rad);
    append_f64_le(out, stall_left);
    append_f64_le(out, stall_right);
    append_f64_le(out, spiral);
    append_f64_le(out, impact_ms);
    out.push_back(static_cast<std::uint8_t>(landing_outcome));
    out.push_back(static_cast<std::uint8_t>(crash_cause));
    append_f64_le(out, canopy_yaw_rad);
    return out;
}

ParaglidingSnapshotPayload ParaglidingSnapshotPayload::from_bytes(const std::uint8_t* data,
                                                                  std::size_t size) {
    if (data == nullptr ||
        (size != kSnapshotBytesV0 && size != kSnapshotBytesV1 && size != kSnapshotBytesV2 &&
         size != kSnapshotBytesV3 && size != kSnapshotBytesV4 && size != kSnapshotBytesV5 &&
         size != kSnapshotBytesV6)) {
        throw std::runtime_error(
            "ParaglidingSnapshotPayload expects 89 (v0), 131 (v1), 164 (v2), 204 (v3), 228 (v4), "
            "238 (v5) or 246 (v6) bytes, got " +
            std::to_string(size));
    }
    ParaglidingSnapshotPayload p;
    p.airspeed_ms = read_f64_le(data + 0);
    p.alpha_rad = read_f64_le(data + 8);
    p.beta_rad = read_f64_le(data + 16);
    p.vertical_speed_ms = read_f64_le(data + 24);
    p.smoothed_brake_left = read_f64_le(data + 32);
    p.smoothed_brake_right = read_f64_le(data + 40);
    p.smoothed_weight_shift = read_f64_le(data + 48);
    p.smoothed_speed_bar = read_f64_le(data + 56);
    p.local_wind_enu.x = read_f64_le(data + 64);
    p.local_wind_enu.y = read_f64_le(data + 72);
    p.local_wind_enu.z = read_f64_le(data + 80);
    p.touchdown = (data[88] != 0U);
    if (size >= kSnapshotBytesV1) {
        p.flight_phase = static_cast<FlightPhase>(data[89]);
        p.ground_contact = (data[90] != 0U);
        p.inflation_progress = read_f64_le(data + 91);
        p.canopy_pitch_rad = read_f64_le(data + 99);
        p.canopy_roll_rad = read_f64_le(data + 107);
        p.smoothed_riser_a = read_f64_le(data + 115);
        p.smoothed_run_throttle = read_f64_le(data + 123);
    } else {
        p.flight_phase = p.touchdown ? FlightPhase::Landed : FlightPhase::Airborne;
        p.ground_contact = p.touchdown;
        p.inflation_progress = p.touchdown ? 0.0 : 1.0;
        p.canopy_pitch_rad = 0.0;
        p.canopy_roll_rad = 0.0;
        p.smoothed_riser_a = 0.0;
        p.smoothed_run_throttle = 0.0;
    }
    if (size >= kSnapshotBytesV2) {
        p.collapse_left = read_f64_le(data + 131);
        p.collapse_right = read_f64_le(data + 139);
        p.canopy_surge_rad = read_f64_le(data + 147);
        p.turbulence_intensity = read_f64_le(data + 155);
        p.turbulence_zone = static_cast<TurbulenceZone>(data[163]);
    }
    if (size >= kSnapshotBytesV3) {
        p.big_ears = read_f64_le(data + 164);
        p.b_stall = read_f64_le(data + 172);
        p.reserve = read_f64_le(data + 180);
        p.load_factor = read_f64_le(data + 188);
        p.harness_roll_rad = read_f64_le(data + 196);
    }
    if (size >= kSnapshotBytesV4) {
        p.stall_left = read_f64_le(data + 204);
        p.stall_right = read_f64_le(data + 212);
        p.spiral = read_f64_le(data + 220);
    }
    if (size >= kSnapshotBytesV5) {
        p.impact_ms = read_f64_le(data + 228);
        p.landing_outcome = static_cast<LandingOutcome>(data[236]);
        p.crash_cause = static_cast<CrashCause>(data[237]);
    }
    if (size >= kSnapshotBytesV6) {
        p.canopy_yaw_rad = read_f64_le(data + 238);
    }
    return p;
}

}  // namespace windsim::paragliding
