#include "windsim/world/terrain.hpp"

#include "windsim/core/math.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace windsim {

double HeightmapTerrain::Tile::height_at_index(std::uint32_t col,
                                               std::uint32_t row_from_south) const noexcept {
    const std::uint32_t file_row = north_to_south ? (height - 1U - row_from_south) : row_from_south;
    const std::size_t idx =
        static_cast<std::size_t>(file_row) * static_cast<std::size_t>(width) + col;
    return height_offset_m + static_cast<double>(samples[idx]) * height_scale_m;
}

TerrainSample HeightmapTerrain::Tile::sample_in_tile(Vec2 xy) const noexcept {
    const double fx = (xy.x - origin_x_m) / cell_size_m;
    const double fy = (xy.y - origin_y_m) / cell_size_m;

    const std::uint32_t max_col = width - 2U;
    const std::uint32_t max_row = height - 2U;

    const std::uint32_t ix =
        static_cast<std::uint32_t>(std::clamp(std::floor(fx), 0.0, static_cast<double>(max_col)));
    const std::uint32_t iy =
        static_cast<std::uint32_t>(std::clamp(std::floor(fy), 0.0, static_cast<double>(max_row)));

    const double u = clamp(fx - static_cast<double>(ix), 0.0, 1.0);  // West -> East
    const double v = clamp(fy - static_cast<double>(iy), 0.0, 1.0);  // South -> North

    const double z_sw = height_at_index(ix, iy);
    const double z_se = height_at_index(ix + 1U, iy);
    const double z_nw = height_at_index(ix, iy + 1U);
    const double z_ne = height_at_index(ix + 1U, iy + 1U);

    // Fixed NW-SE diagonal: line u + v = 1 connects NW (0,1) to SE (1,0)
    double z = 0.0;
    double dz_dx = 0.0;
    double dz_dy = 0.0;
    if (u + v <= 1.0) {
        // Lower-left triangle: SW, SE, NW
        z = z_sw + u * (z_se - z_sw) + v * (z_nw - z_sw);
        dz_dx = (z_se - z_sw) / cell_size_m;
        dz_dy = (z_nw - z_sw) / cell_size_m;
    } else {
        // Upper-right triangle: NE, NW, SE
        z = z_ne + (1.0 - u) * (z_nw - z_ne) + (1.0 - v) * (z_se - z_ne);
        dz_dx = (z_ne - z_nw) / cell_size_m;
        dz_dy = (z_ne - z_se) / cell_size_m;
    }

    const Vec3 normal = normalized(Vec3{-dz_dx, -dz_dy, 1.0});
    return TerrainSample{z, normal, true};
}

HeightmapTerrain::Tile HeightmapTerrain::load_r16_tile(const std::filesystem::path& path,
                                                       std::uint32_t width, std::uint32_t height,
                                                       double origin_x_m, double origin_y_m,
                                                       double cell_size_m, double height_scale_m,
                                                       double height_offset_m,
                                                       bool north_to_south) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open .r16 terrain tile: " + path.string());
    }
    const std::size_t expected_count =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<std::uint8_t> raw(expected_count * 2U);
    ifs.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    if (static_cast<std::size_t>(ifs.gcount()) != raw.size()) {
        throw std::runtime_error("Unexpected file size in .r16 terrain tile: " + path.string());
    }

    Tile tile;
    tile.origin_x_m = origin_x_m;
    tile.origin_y_m = origin_y_m;
    tile.cell_size_m = cell_size_m;
    tile.height_scale_m = height_scale_m;
    tile.height_offset_m = height_offset_m;
    tile.width = width;
    tile.height = height;
    tile.north_to_south = north_to_south;
    tile.samples.resize(expected_count);
    for (std::size_t i = 0; i < expected_count; ++i) {
        tile.samples[i] =
            static_cast<std::uint16_t>(raw[i * 2U]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(raw[i * 2U + 1U]) << 8U);
    }
    return tile;
}

HeightmapTerrain HeightmapTerrain::load_from_manifest(const SiteManifest& manifest,
                                                      const std::filesystem::path& site_dir) {
    if (!manifest.has_terrain_layer) {
        throw std::runtime_error("Site manifest '" + manifest.id + "' has no 'terrain' layer");
    }
    HeightmapTerrain terrain;
    const bool north_to_south = (manifest.terrain.row_order != "south-to-north");
    for (const auto& entry : manifest.terrain.tiles) {
        if (entry.width < 2 || entry.height < 2) {
            throw std::runtime_error("Terrain tile '" + entry.file +
                                     "' must declare width >= 2 and height >= 2");
        }
        terrain.add_tile(load_r16_tile(
            site_dir / entry.file, entry.width, entry.height, entry.origin_x_m, entry.origin_y_m,
            entry.cell_size_m.value_or(manifest.terrain.cell_size_m),
            entry.height_scale_m.value_or(manifest.terrain.height_scale_m),
            entry.height_offset_m.value_or(manifest.terrain.height_offset_m), north_to_south));
    }
    return terrain;
}

TerrainSample HeightmapTerrain::sample(Vec2 xy) const {
    // Tiles are listed from the finest to the coarsest, so the first hit is the best one.
    for (const auto& tile : tiles_) {
        if (tile.contains(xy)) {
            return tile.sample_in_tile(xy);
        }
    }
    return TerrainSample{0.0, Vec3{0.0, 0.0, 1.0}, false};
}

}  // namespace windsim
