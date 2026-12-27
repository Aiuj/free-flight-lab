#pragma once

#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace windsim {

// Where a lake pushes its breeze, worked out once per site from its outline and the relief
// (P4-B1, ADR-0026). It holds no time of day.
class LakeBreezeMap {
public:
    struct Square {  // South-west corner and side, site metres
        double east_m = 0.0;
        double north_m = 0.0;
        double size_m = 0.0;
    };
    struct Sample {
        Vec2 push{};             // Away from the lake, length [0, 1]
        double barrier_m = 0.0;  // Highest ground on the way to the lake, above the water
        Vec2 slope{};            // Uphill, rise over run at a scale of about 300 m
    };

    LakeBreezeMap(const std::vector<Square>& squares, double level_m,
                  const TerrainProvider& terrain);
    // terrain/lake.json of a site package.
    [[nodiscard]] static LakeBreezeMap from_json(std::string_view text,
                                                 const TerrainProvider& terrain);

    // Continuous in xy. Zero away from the lake and its surroundings.
    [[nodiscard]] Sample sample(Vec2 xy) const noexcept;
    [[nodiscard]] double level_m() const noexcept { return level_m_; }

private:
    std::vector<Sample> cells_;  // Row by row from the south-west
    std::size_t nx_ = 0;
    std::size_t ny_ = 0;
    double x0_m_ = 0.0;  // Centre of the first cell
    double y0_m_ = 0.0;
    double level_m_ = 0.0;
};

struct BreezeParams {
    double hour = 15.0;  // Local solar time
    int month = 7;
    double latitude_deg = 45.0;
    double strength = 1.0;        // [0, 1.5] the sun of the day: season, clouds
    double lake_ms = 3.5;         // Lake and valley breeze at its best, on the shore (estimate)
    double slope_ms = 2.0;        // Slope wind on a steep slope that faces the sun (estimate)
    double lake_depth_m = 600.0;  // Depth of the lake breeze at its best (estimate)
};

// [-0.25, 1]: up and inland in the afternoon, weak and reversed at night and early in the morning.
[[nodiscard]] double lake_breeze_cycle(double hour) noexcept;

// Adds the breeze of a lake and the wind up sunny slopes to any other wind. Smooth air without
// turbulence of its own: thermals, rotors and gusts come from the other wind. All *estimates*.
class BreezeWind final : public WindField {
public:
    BreezeWind(std::shared_ptr<const WindField> base, std::shared_ptr<const LakeBreezeMap> map,
               const TerrainProvider* terrain, const BreezeParams& params);

    [[nodiscard]] Vec3 breeze(Vec3 position) const;
    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override {
        return base_->sample(position, t) + breeze(position);
    }
    [[nodiscard]] TurbulenceSample sample_turbulence(Vec3 position, SimTime t) const override {
        return base_->sample_turbulence(position, t);
    }
    [[nodiscard]] bool is_synthetic() const noexcept override { return true; }
    [[nodiscard]] std::string description() const override;
    [[nodiscard]] std::size_t thermal_count() const noexcept override {
        return base_->thermal_count();
    }
    [[nodiscard]] ThermalSection thermal_section(std::size_t index, double altitude_m,
                                                 SimTime t) const override {
        return base_->thermal_section(index, altitude_m, t);
    }
    [[nodiscard]] ThermalInfo thermal_info(std::size_t index, SimTime t) const override {
        return base_->thermal_info(index, t);
    }
    [[nodiscard]] LeeRotorSection lee_rotor(Vec2 xy, SimTime t) const override {
        return base_->lee_rotor(xy, t);
    }

private:
    std::shared_ptr<const WindField> base_;
    std::shared_ptr<const LakeBreezeMap> map_;
    const TerrainProvider* terrain_ = nullptr;
    double lake_speed_ms_ = 0.0;  // Signed
    double slope_speed_ms_ = 0.0;
    double lake_depth_m_ = 0.0;
    double night_ = 0.0;  // [0, 1] air running down the slopes
    Vec3 sun_{};          // Towards the sun
};

}  // namespace windsim
