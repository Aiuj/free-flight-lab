#pragma once

#include "windsim/core/types.hpp"

#include <set>
#include <string>

namespace windsim {

struct TerrainSample {
    double height_m = 0.0;
    Vec3 normal{0.0, 0.0, 1.0};
    bool in_bounds = false;
};

struct AirState {
    double density_kgm3 = 1.225;
    double temperature_k = 288.15;
    double pressure_pa = 101325.0;
};

enum class TurbulenceZone : std::uint8_t {
    None = 0,
    ThermalShear = 1,
    ThermalLee = 2,
    TerrainRotor = 3,
};

struct TurbulenceSample {
    double intensity = 0.0;  // Normalized turbulence / rotor intensity in [0, 1]
    double shear_ms = 0.0;   // Characteristic gust / shear amplitude (m/s)
    TurbulenceZone zone = TurbulenceZone::None;
};

struct WorldCapabilities {
    std::set<std::string> available_layers;

    [[nodiscard]] bool has_layer(LayerId layer) const {
        return available_layers.find(std::string(layer)) != available_layers.end();
    }
};

// Read-only, time-dependent world query interface (§5.2).
// Defined in core so sports and world share the boundary without cyclic dependencies.
class WorldQuery {
public:
    virtual ~WorldQuery() = default;

    [[nodiscard]] virtual TerrainSample terrain(Vec2 xy) const = 0;
    [[nodiscard]] virtual Vec3 wind(Vec3 position, SimTime t) const = 0;
    [[nodiscard]] virtual TurbulenceSample turbulence(Vec3 position, SimTime t) const {
        (void)position;
        (void)t;
        return TurbulenceSample{};
    }
    [[nodiscard]] virtual AirState air(Vec3 position, SimTime t) const = 0;
    [[nodiscard]] virtual bool has_layer(LayerId layer) const = 0;
    [[nodiscard]] virtual WorldCapabilities capabilities() const = 0;
};

}  // namespace windsim
