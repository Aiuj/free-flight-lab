#pragma once

#include "windsim/core/world_query.hpp"
#include "windsim/world/site_manifest.hpp"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace windsim {

class TerrainProvider {
public:
    virtual ~TerrainProvider() = default;
    [[nodiscard]] virtual TerrainSample sample(Vec2 xy) const = 0;
};

// Constant-elevation flat terrain (useful for analytic tests and default world).
class FlatTerrain final : public TerrainProvider {
public:
    explicit FlatTerrain(double elevation_m = 0.0) noexcept : elevation_m_(elevation_m) {}
    [[nodiscard]] TerrainSample sample(Vec2 xy) const override {
        (void)xy;
        return TerrainSample{elevation_m_, Vec3{0.0, 0.0, 1.0}, true};
    }

private:
    double elevation_m_ = 0.0;
};

// 16-bit unsigned heightmap tile grid with fixed NW-SE triangle diagonal (task C2, §5.2/§5.4).
class HeightmapTerrain final : public TerrainProvider {
public:
    struct Tile {
        double origin_x_m = 0.0;  // West edge (minimum x)
        double origin_y_m = 0.0;  // South edge (minimum y)
        double cell_size_m = 1.0;
        double height_scale_m = 0.01;
        double height_offset_m = 0.0;
        std::uint32_t width = 0;   // Number of columns (samples along x)
        std::uint32_t height = 0;  // Number of rows (samples along y)
        bool north_to_south = true;
        std::vector<std::uint16_t> samples;

        [[nodiscard]] double max_x_m() const noexcept {
            return origin_x_m + static_cast<double>(width > 0 ? width - 1 : 0) * cell_size_m;
        }
        [[nodiscard]] double max_y_m() const noexcept {
            return origin_y_m + static_cast<double>(height > 0 ? height - 1 : 0) * cell_size_m;
        }
        [[nodiscard]] bool contains(Vec2 xy) const noexcept {
            return width >= 2 && height >= 2 && xy.x >= origin_x_m && xy.x <= max_x_m() &&
                   xy.y >= origin_y_m && xy.y <= max_y_m();
        }
        [[nodiscard]] double height_at_index(std::uint32_t col,
                                             std::uint32_t row_from_south) const noexcept;
        [[nodiscard]] TerrainSample sample_in_tile(Vec2 xy) const noexcept;
    };

    HeightmapTerrain() = default;
    explicit HeightmapTerrain(std::vector<Tile> tiles) : tiles_(std::move(tiles)) {}

    void add_tile(Tile tile) { tiles_.push_back(std::move(tile)); }

    [[nodiscard]] static Tile load_r16_tile(const std::filesystem::path& path, std::uint32_t width,
                                            std::uint32_t height, double origin_x_m,
                                            double origin_y_m, double cell_size_m,
                                            double height_scale_m, double height_offset_m,
                                            bool north_to_south = true);

    [[nodiscard]] static HeightmapTerrain load_from_manifest(const SiteManifest& manifest,
                                                             const std::filesystem::path& site_dir);

    [[nodiscard]] TerrainSample sample(Vec2 xy) const override;

    [[nodiscard]] const std::vector<Tile>& tiles() const noexcept { return tiles_; }

private:
    std::vector<Tile> tiles_;
};

}  // namespace windsim
