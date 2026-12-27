#pragma once

#include "windsim/core/types.hpp"
#include "windsim/core/world_query.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace windsim {

struct SiteBounds {
    double x_min = 0.0;
    double x_max = 0.0;
    double y_min = 0.0;
    double y_max = 0.0;
};

struct TerrainTileEntry {
    std::string file;
    std::string sha256;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double origin_x_m = 0.0;
    double origin_y_m = 0.0;
    // A site may surround its detailed tiles with coarser ones, listed after them (ADR-0022).
    // Absent: the values of the layer.
    std::optional<double> cell_size_m;
    std::optional<double> height_scale_m;
    std::optional<double> height_offset_m;
};

struct TerrainLayerSpec {
    std::string format;
    double cell_size_m = 1.0;
    double height_scale_m = 0.01;
    double height_offset_m = 0.0;
    std::string row_order = "north-to-south";
    std::string triangle_diagonal = "nw-se";
    std::vector<TerrainTileEntry> tiles;
};

struct WindCaseEntry {
    std::string id;
    double from_deg = 0.0;
    double speed_ms = 0.0;
    double ref_height_agl_m = 10.0;
    std::string stability = "neutral";
    std::string generator;
    std::string file;
    std::string sha256;
};

struct SiteManifest {
    std::uint32_t schema_version = 0;
    std::string id;
    std::string version;
    double origin_lat_deg = 0.0;
    double origin_lon_deg = 0.0;
    double origin_height_m = 0.0;
    std::string horizontal_proj;
    std::string vertical_datum;
    std::string axes;
    std::string units;
    SiteBounds bounds_m{};

    bool has_terrain_layer = false;
    TerrainLayerSpec terrain{};

    bool has_wind_mean_layer = false;
    std::vector<WindCaseEntry> wind_cases;

    std::map<std::string, std::string> sport_overlays;
    std::string manifest_sha256;

    [[nodiscard]] WorldCapabilities capabilities() const;

    // Parse and validate manifest JSON text (schema v0, §5.4, task C1).
    // Throws std::runtime_error with clear field/layer message on invalid input.
    [[nodiscard]] static SiteManifest from_json(std::string_view json_text);
    [[nodiscard]] static SiteManifest load_file(const std::filesystem::path& path);
};

}  // namespace windsim
