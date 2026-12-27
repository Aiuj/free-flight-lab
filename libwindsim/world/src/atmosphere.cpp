#include "windsim/world/atmosphere.hpp"

#include <algorithm>
#include <cmath>

namespace windsim {

AirState Atmosphere::sample(double altitude_m) const noexcept {
    // Clamp below -500 m to prevent unphysical extrapolation; handle troposphere & lower
    // stratosphere
    const double h = std::max(altitude_m, -500.0);
    const double exponent = kGravityMps2 / (kGasConstantAir * kLapseRateKPerM);

    double t_isa = 0.0;
    double p = 0.0;
    if (h <= kTropopauseAltM) {
        t_isa = kSeaLevelTempK - kLapseRateKPerM * h;
        p = kSeaLevelPressurePa * std::pow(t_isa / kSeaLevelTempK, exponent);
    } else {
        const double t_trop = kSeaLevelTempK - kLapseRateKPerM * kTropopauseAltM;
        const double p_trop = kSeaLevelPressurePa * std::pow(t_trop / kSeaLevelTempK, exponent);
        t_isa = t_trop;
        p = p_trop * std::exp(-kGravityMps2 * (h - kTropopauseAltM) / (kGasConstantAir * t_trop));
    }

    const double temp_k = std::max(100.0, t_isa + temperature_offset_k_);
    const double rho = p / (kGasConstantAir * temp_k);
    return AirState{rho, temp_k, p};
}

}  // namespace windsim
