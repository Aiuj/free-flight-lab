#pragma once

#include "windsim/core/world_query.hpp"

namespace windsim {

// International Standard Atmosphere (ISA) model with optional temperature offset (task C4).
class Atmosphere {
public:
    static constexpr double kSeaLevelTempK = 288.15;
    static constexpr double kSeaLevelPressurePa = 101325.0;
    static constexpr double kLapseRateKPerM = 0.0065;
    static constexpr double kTropopauseAltM = 11000.0;
    static constexpr double kGravityMps2 = 9.80665;
    static constexpr double kGasConstantAir = 287.05287;  // J/(kg*K)

    explicit Atmosphere(double temperature_offset_k = 0.0) noexcept
        : temperature_offset_k_(temperature_offset_k) {}

    [[nodiscard]] double temperature_offset_k() const noexcept { return temperature_offset_k_; }

    [[nodiscard]] AirState sample(double altitude_m) const noexcept;

private:
    double temperature_offset_k_ = 0.0;
};

}  // namespace windsim
