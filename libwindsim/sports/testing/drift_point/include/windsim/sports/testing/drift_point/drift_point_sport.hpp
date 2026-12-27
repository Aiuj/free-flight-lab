#pragma once

#include "windsim/core/sport.hpp"

#include <cstdint>
#include <vector>

namespace windsim::testing {

inline constexpr std::int32_t kDriftQuantScale = 10000;
inline constexpr std::uint32_t kDriftCommandSchemaVersion = 0;
inline constexpr std::uint32_t kDriftSnapshotSchemaVersion = 0;

struct DriftPointCommand {
    std::int32_t gain_q = 10000;     // 1.0 by default
    std::int32_t nudge_east_q = 0;   // m/s * 10000
    std::int32_t nudge_north_q = 0;  // m/s * 10000

    [[nodiscard]] static DriftPointCommand from_values(double gain, double nudge_east_ms,
                                                       double nudge_north_ms) noexcept;

    [[nodiscard]] double gain() const noexcept {
        return static_cast<double>(gain_q) / static_cast<double>(kDriftQuantScale);
    }
    [[nodiscard]] double nudge_east_ms() const noexcept {
        return static_cast<double>(nudge_east_q) / static_cast<double>(kDriftQuantScale);
    }
    [[nodiscard]] double nudge_north_ms() const noexcept {
        return static_cast<double>(nudge_north_q) / static_cast<double>(kDriftQuantScale);
    }

    [[nodiscard]] std::vector<std::uint8_t> to_bytes() const;
    [[nodiscard]] static DriftPointCommand from_view(CommandView view);
};

// Test-only architecture fixture sport (task B9, §6.1).
// Never compiled into production builds (gated by WINDSIM_WITH_TEST_SPORTS).
class DriftPointSport final : public Sport {
public:
    static constexpr std::string_view kSportId = "test.drift_point";

    [[nodiscard]] const SportDescriptor& describe() const override;
    [[nodiscard]] ValidationResult validate(const Scenario& scenario,
                                            const WorldCapabilities& world_caps) const override;
    void create(const Scenario& scenario, const WorldQuery& world, const SeedSet& seeds) override;
    void reset() override;
    void step(Tick tick, CommandView cmd, const WorldQuery& world, EventSink& events) override;
    void snapshot(SnapshotWriter& writer) const override;
    void hash_state(StateHasher& hasher) const override;

private:
    double dt_s_ = 0.001;
    Vec3 initial_position_{};
    Vec3 position_{};
    Vec3 velocity_{};
    std::uint64_t rng_counter_ = 0;
};

void register_drift_point_sport(SportRegistry& registry);

}  // namespace windsim::testing
