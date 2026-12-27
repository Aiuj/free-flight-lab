#pragma once

#include "windsim/core/world_query.hpp"
#include "windsim/world/atmosphere.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"

#include <memory>

namespace windsim {

// Concrete World implementation of WorldQuery, assembling optional terrain,
// wind and atmosphere providers with explicit capability reporting.
class World final : public WorldQuery {
public:
    World() = default;

    void set_terrain(std::shared_ptr<const TerrainProvider> terrain) {
        terrain_ = std::move(terrain);
        if (terrain_) {
            capabilities_.available_layers.insert("terrain");
        } else {
            capabilities_.available_layers.erase("terrain");
        }
    }

    void set_wind(std::shared_ptr<const WindField> wind) {
        wind_ = std::move(wind);
        if (wind_) {
            capabilities_.available_layers.insert("wind.mean");
        } else {
            capabilities_.available_layers.erase("wind.mean");
        }
    }

    void set_atmosphere(Atmosphere atmosphere) noexcept { atmosphere_ = atmosphere; }

    [[nodiscard]] TerrainSample terrain(Vec2 xy) const override {
        if (!terrain_) {
            return TerrainSample{0.0, Vec3{0.0, 0.0, 1.0}, false};
        }
        return terrain_->sample(xy);
    }

    [[nodiscard]] Vec3 wind(Vec3 position, SimTime t) const override {
        if (!wind_) {
            return Vec3{0.0, 0.0, 0.0};
        }
        return wind_->sample(position, t);
    }

    [[nodiscard]] TurbulenceSample turbulence(Vec3 position, SimTime t) const override {
        if (!wind_) {
            return TurbulenceSample{};
        }
        return wind_->sample_turbulence(position, t);
    }

    [[nodiscard]] AirState air(Vec3 position, SimTime t) const override {
        (void)t;
        return atmosphere_.sample(position.z);
    }

    [[nodiscard]] bool has_layer(LayerId layer) const override {
        return capabilities_.has_layer(layer);
    }

    [[nodiscard]] WorldCapabilities capabilities() const override { return capabilities_; }

    [[nodiscard]] const TerrainProvider* terrain_provider() const noexcept {
        return terrain_.get();
    }
    [[nodiscard]] const WindField* wind_field() const noexcept { return wind_.get(); }

private:
    std::shared_ptr<const TerrainProvider> terrain_;
    std::shared_ptr<const WindField> wind_;
    Atmosphere atmosphere_;
    WorldCapabilities capabilities_;
};

}  // namespace windsim
