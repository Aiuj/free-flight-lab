#include "windsim/sports/testing/drift_point/drift_point_sport.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace windsim::testing {

namespace {

constexpr std::array<LayerId, 1> kRequiredLayers = {"wind.mean"};
constexpr std::array<StartMode, 1> kStartModes = {"airborne"};

const SportDescriptor kDescriptor{
    DriftPointSport::kSportId,
    SemVer{0, 1, 0},
    SchemaVersions{0, kDriftCommandSchemaVersion, kDriftSnapshotSchemaVersion},
    kRequiredLayers,
    kStartModes,
};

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

}  // namespace

DriftPointCommand DriftPointCommand::from_values(double gain, double nudge_east_ms,
                                                 double nudge_north_ms) noexcept {
    return DriftPointCommand{
        static_cast<std::int32_t>(std::llround(gain * kDriftQuantScale)),
        static_cast<std::int32_t>(std::llround(nudge_east_ms * kDriftQuantScale)),
        static_cast<std::int32_t>(std::llround(nudge_north_ms * kDriftQuantScale)),
    };
}

std::vector<std::uint8_t> DriftPointCommand::to_bytes() const {
    std::vector<std::uint8_t> out;
    out.reserve(12);
    append_i32_le(out, gain_q);
    append_i32_le(out, nudge_east_q);
    append_i32_le(out, nudge_north_q);
    return out;
}

DriftPointCommand DriftPointCommand::from_view(CommandView view) {
    if (view.empty()) {
        return DriftPointCommand{};
    }
    if (view.schema_version != kDriftCommandSchemaVersion) {
        throw std::runtime_error("Unsupported DriftPointCommand schema_version: expected " +
                                 std::to_string(kDriftCommandSchemaVersion) + ", found " +
                                 std::to_string(view.schema_version));
    }
    if (view.size != 12) {
        throw std::runtime_error("DriftPointCommand v0 expects 12 bytes, got " +
                                 std::to_string(view.size));
    }
    return DriftPointCommand{
        read_i32_le(view.data),
        read_i32_le(view.data + 4),
        read_i32_le(view.data + 8),
    };
}

const SportDescriptor& DriftPointSport::describe() const {
    return kDescriptor;
}

ValidationResult DriftPointSport::validate(const Scenario& scenario,
                                           const WorldCapabilities& world_caps) const {
    if (scenario.sport_id != kSportId) {
        return ValidationResult::failure("Scenario sport_id '" + scenario.sport_id +
                                         "' does not match 'test.drift_point'");
    }
    if (!world_caps.has_layer("wind.mean")) {
        return ValidationResult::failure("Missing required site layer: wind.mean", {"wind.mean"});
    }
    if (scenario.start_mode != "airborne") {
        return ValidationResult::failure("Unsupported start_mode '" + scenario.start_mode +
                                         "' for test.drift_point (supported: airborne)");
    }
    return ValidationResult::success();
}

void DriftPointSport::create(const Scenario& scenario, const WorldQuery& world,
                             const SeedSet& seeds) {
    (void)world;
    (void)seeds;
    dt_s_ = 1.0 / static_cast<double>(scenario.tick_rate_hz > 0 ? scenario.tick_rate_hz : 1000U);
    initial_position_ = scenario.initial_position;
    reset();
}

void DriftPointSport::reset() {
    position_ = initial_position_;
    velocity_ = Vec3{0.0, 0.0, 0.0};
    rng_counter_ = 0;
}

void DriftPointSport::step(Tick tick, CommandView cmd, const WorldQuery& world, EventSink& events) {
    (void)events;
    const SimTime t = static_cast<double>(tick) * dt_s_;
    const DriftPointCommand c = DriftPointCommand::from_view(cmd);
    const Vec3 w = world.wind(position_, t);
    velocity_ = Vec3{
        c.gain() * w.x + c.nudge_east_ms(),
        c.gain() * w.y + c.nudge_north_ms(),
        c.gain() * w.z,
    };
    position_ = Vec3{
        position_.x + velocity_.x * dt_s_,
        position_.y + velocity_.y * dt_s_,
        position_.z + velocity_.z * dt_s_,
    };
}

void DriftPointSport::snapshot(SnapshotWriter& writer) const {
    SnapshotCommon common;
    common.position = position_;
    common.attitude = Quat{1.0, 0.0, 0.0, 0.0};
    common.velocity = velocity_;
    common.angular_velocity = Vec3{0.0, 0.0, 0.0};
    writer.set_common(common);
    writer.set_payload(std::string(kSportId), kDriftSnapshotSchemaVersion, {});
}

void DriftPointSport::hash_state(StateHasher& hasher) const {
    hasher.write_vec3(position_);
    hasher.write_vec3(velocity_);
    hasher.write_u64(rng_counter_);
}

void register_drift_point_sport(SportRegistry& registry) {
    registry.register_sport(std::string(DriftPointSport::kSportId),
                            []() { return std::make_unique<DriftPointSport>(); });
}

}  // namespace windsim::testing
