#include "windsim/world/atmosphere.hpp"
#include "windsim/world/site_manifest.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}

void test_atmosphere_isa() {
    using namespace windsim;
    const Atmosphere isa(0.0);
    // Standard ISA density values: 0m: 1.2250, 500m: 1.1673, 1000m: 1.1117, 3000m: 0.9093 kg/m^3
    check(near(isa.sample(0.0).density_kgm3, 1.2250, 1e-3), "ISA density at 0 m");
    check(near(isa.sample(500.0).density_kgm3, 1.1673, 1e-3), "ISA density at 500 m");
    check(near(isa.sample(1000.0).density_kgm3, 1.1117, 1e-3), "ISA density at 1000 m");
    check(near(isa.sample(3000.0).density_kgm3, 0.9093, 1e-3), "ISA density at 3000 m");

    const Atmosphere warm(+10.0);
    check(warm.sample(0.0).density_kgm3 < isa.sample(0.0).density_kgm3,
          "Warmer atmosphere has lower density");
}

void test_site_manifest() {
    using namespace windsim;
    const char* valid_json = R"({
        "schema_version": 0,
        "id": "test-site",
        "version": "0.1.0",
        "origin": { "lat_deg": 43.7, "lon_deg": 4.98, "height_m": 250.0 },
        "frame": { "horizontal": "+proj=tmerc", "vertical_datum": "EPSG:5720", "axes": "ENU", "units": "m" },
        "bounds_m": { "x_min": -100, "x_max": 100, "y_min": -100, "y_max": 100 },
        "layers": {
            "terrain": { "format": "heightmap-u16-tiles", "cell_size_m": 1.0, "height_scale_m": 0.01, "height_offset_m": 0.0, "triangle_diagonal": "nw-se", "tiles": [] }
        }
    })";
    const SiteManifest m = SiteManifest::from_json(valid_json);
    check(m.id == "test-site" && m.has_terrain_layer && !m.has_wind_mean_layer,
          "Valid manifest loads and detects layers");

    bool rejected = false;
    try {
        (void)SiteManifest::from_json(R"({"schema_version": 99, "id": "bad"})");
    } catch (const std::exception&) {
        rejected = true;
    }
    check(rejected, "Invalid schema_version manifest rejected");
}

void test_terrain_plane_and_seam() {
    using namespace windsim;
    // Analytic tilted plane: z(x, y) = 100.0 + 0.2 * x + 0.1 * y
    auto make_plane_tile = [](double ox, double oy) {
        HeightmapTerrain::Tile tile;
        tile.origin_x_m = ox;
        tile.origin_y_m = oy;
        tile.cell_size_m = 10.0;
        tile.height_scale_m = 0.01;
        tile.height_offset_m = 0.0;
        tile.width = 11;
        tile.height = 11;
        tile.north_to_south = true;
        tile.samples.resize(11U * 11U);
        for (std::uint32_t r = 0; r < 11; ++r) {
            const std::uint32_t row_from_south = 10U - r;
            const double y = oy + static_cast<double>(row_from_south) * 10.0;
            for (std::uint32_t c = 0; c < 11; ++c) {
                const double x = ox + static_cast<double>(c) * 10.0;
                const double z = 100.0 + 0.2 * x + 0.1 * y;
                tile.samples[r * 11U + c] = static_cast<std::uint16_t>(std::llround(z / 0.01));
            }
        }
        return tile;
    };

    HeightmapTerrain terrain;
    terrain.add_tile(make_plane_tile(0.0, 0.0));
    terrain.add_tile(make_plane_tile(100.0, 0.0));  // Adjacent tile sharing seam x = 100

    const TerrainSample s1 = terrain.sample({33.0, 47.0});
    const double expected_z = 100.0 + 0.2 * 33.0 + 0.1 * 47.0;
    const Vec3 expected_n = normalized(Vec3{-0.2, -0.1, 1.0});
    check(s1.in_bounds && near(s1.height_m, expected_z, 0.02), "Plane height interpolation");
    check(near(s1.normal.x, expected_n.x, 1e-4) && near(s1.normal.y, expected_n.y, 1e-4) &&
              near(s1.normal.z, expected_n.z, 1e-4),
          "Plane normal interpolation");

    // Tile seam continuity at x = 100
    const TerrainSample left = terrain.sample({99.999, 50.0});
    const TerrainSample right = terrain.sample({100.001, 50.0});
    check(left.in_bounds && right.in_bounds && near(left.height_m, right.height_m, 0.01),
          "Continuous height across tile seam");

    // Outside bounds flag
    const TerrainSample out = terrain.sample({-10.0, 50.0});
    check(!out.in_bounds, "Outside terrain sets in_bounds = false");

    // Synthetic ridge wind produces positive lift on windward slope
    // Slope rises towards +x and +y (dh/dx = +0.2, dh/dy = +0.1); wind from West (270 deg -> +x)
    // climbs slope!
    const SyntheticRidgeWind ridge(270.0, 6.0, &terrain);
    const Vec3 w_windward = ridge.sample({50.0, 50.0, expected_z + 20.0}, 0.0);
    check(ridge.is_synthetic() && w_windward.z > 0.2,
          "SyntheticRidgeWind gives positive windward lift");
}

void test_terrain_with_coarser_surroundings() {
    using namespace windsim;
    const auto dir = std::filesystem::temp_directory_path() / "windsim_far_terrain_test";
    std::filesystem::create_directories(dir);
    const auto write = [&](const char* name, std::uint16_t value) {
        std::ofstream ofs(dir / name, std::ios::binary);
        for (int i = 0; i < 9; ++i) {
            ofs.put(static_cast<char>(value & 0xFFU));
            ofs.put(static_cast<char>(value >> 8U));
        }
    };
    write("near.r16", 1000);
    write("far.r16", 1000);
    const SiteManifest m = SiteManifest::from_json(R"({
        "schema_version": 0, "id": "far-test",
        "origin": {"lat_deg": 45, "lon_deg": 6}, "frame": {"units": "m"},
        "bounds_m": {"x_min": -1, "x_max": 1, "y_min": -1, "y_max": 1},
        "layers": {"terrain": {"cell_size_m": 1.0, "height_scale_m": 0.05,
            "triangle_diagonal": "nw-se", "tiles": [
            {"file": "near.r16", "nx": 3, "ny": 3, "x_min": -1, "y_min": -1},
            {"file": "far.r16", "nx": 3, "ny": 3, "x_min": -10, "y_min": -10,
             "cell_size_m": 10.0, "height_scale_m": 0.1, "height_offset_m": 5.0}]}}})");
    const HeightmapTerrain terrain = HeightmapTerrain::load_from_manifest(m, dir);
    check(std::abs(terrain.sample({0.5, 0.5}).height_m - 50.0) < 1e-9,
          "The detailed tile wins where both exist");
    check(std::abs(terrain.sample({8.0, -9.0}).height_m - 105.0) < 1e-9,
          "The surrounding tile uses its own cell, scale and offset");
    check(!terrain.sample({11.0, 0.0}).in_bounds, "Nothing beyond the surrounding tile");
    std::filesystem::remove_all(dir);
}

void test_soaring_wind() {
    using namespace windsim;
    SyntheticSoaringParams params;
    params.from_deg = 171.5;
    params.speed_ms = 3.55;
    params.speed_variation_ms = 0.25;
    params.speed_cycle_s = 52.36;
    params.thermal_center_enu_m = {-180, -80, 0};
    params.thermal_reference_alt_m = 250;
    params.thermal_mean_ms = 1.55;
    params.thermal_variation_ms = 0.55;
    params.thermal_cycle_s = 69.81;
    const SyntheticSoaringWind field(params, nullptr);
    const Vec3 core{-180, -80, 260};
    const auto peak = field.sample(core, 0);
    check(field.is_synthetic() && peak.z > 1.5, "Right-hand thermal core");
    check(field.sample(core, 35).z < peak.z && field.sample(core, 35).y != peak.y,
          "Thermal pulses and breeze varies");
    check(field.sample(core, 0).z == peak.z, "Field queries are replayable");
    check(field.sample({105, -700, 110}, 0).z < 0.05, "Landing field outside lift");
    bool rejected = false;
    try {
        params.thermal_radius_m = 0.0;
        const SyntheticSoaringWind invalid(params, nullptr);
        (void)invalid;
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "Soaring field rejects a zero thermal radius");
}

void test_gridded_wind() {
    using namespace windsim;
    FlatTerrain flat(100.0);
    GriddedWind::GridMetadata meta;
    meta.case_id = "unit-test";
    meta.generator = "synthetic";
    meta.origin_x_m = 0.0;
    meta.origin_y_m = 0.0;
    meta.dx_m = 10.0;
    meta.dy_m = 10.0;
    meta.nx = 2;
    meta.ny = 2;
    meta.agl_layers_m = {10.0, 30.0};

    // Linear field: u = 2, v = -4, w = 0.1 * agl
    std::vector<float> data(2U * 2U * 2U * 3U, 0.0f);
    for (std::size_t iz = 0; iz < 2; ++iz) {
        const float w_val = static_cast<float>(0.1 * meta.agl_layers_m[iz]);
        for (std::size_t iy = 0; iy < 2; ++iy) {
            for (std::size_t ix = 0; ix < 2; ++ix) {
                const std::size_t idx = ((iz * 2U + iy) * 2U + ix) * 3U;
                data[idx] = 2.0f;
                data[idx + 1U] = -4.0f;
                data[idx + 2U] = w_val;
            }
        }
    }
    const GriddedWind gw(meta, std::move(data), &flat);
    const Vec3 v = gw.sample({5.0, 5.0, 120.0}, 0.0);  // agl = 20 m -> w = 2.0
    check(near(v.x, 2.0, 1e-5) && near(v.y, -4.0, 1e-5) && near(v.z, 2.0, 1e-5),
          "GriddedWind trilinear interpolation");
}

void test_aerology_turbulence_rotors_and_tilted_thermals() {
    using namespace windsim;

    // 1. Diurnal aerology curve: calm early morning & late evening, peak mid-afternoon
    const double f07 = compute_diurnal_aerology_factor(7.0);
    const double f14 = compute_diurnal_aerology_factor(14.0);
    const double f20 = compute_diurnal_aerology_factor(20.0);
    check(f14 > 0.95 && f07 < 0.15 && f20 < 0.25,
          "Diurnal aerology factor peaks near 14h and is low at 7h and 20h");

    // 2. Wind-coupled thermal lean, edge shear, and lee-of-thermal wake
    SyntheticSoaringParams light_p;
    light_p.from_deg = 180.0;  // Southerly (blows North, +y)
    light_p.speed_ms = 1.0;
    light_p.thermal_center_enu_m = {0.0, 0.0, 0.0};
    light_p.thermal_reference_alt_m = 200.0;
    light_p.thermal_radius_m = 60.0;
    light_p.airmass_instability = 0.75;
    light_p.time_of_day_hours = 14.0;
    light_p.diurnal_scaling_enabled = true;
    light_p.wind_coupled_thermal_lean = true;
    light_p.turbulence_enabled = true;

    SyntheticSoaringParams strong_p = light_p;
    strong_p.speed_ms = 8.0;

    const SyntheticSoaringWind f_light(light_p, nullptr);
    const SyntheticSoaringWind f_strong(strong_p, nullptr);

    // At z = 300 m (100 m above ref), a strong breeze leans the column 85 m downwind (ADR-0017)
    const Vec3 w_light_downwind = f_light.sample({0.0, 85.0, 300.0}, 0.0);
    const Vec3 w_strong_downwind = f_strong.sample({0.0, 85.0, 300.0}, 0.0);
    check(w_strong_downwind.z > w_light_downwind.z + 0.8,
          "Stronger breeze leans thermal column further downwind");

    // Thermal edge shear at r = R, 100 m above the source
    const ThermalSection light_sec = f_light.thermal_section(0, 300.0, 0.0);
    const TurbulenceSample edge_t = f_light.sample_turbulence(
        {light_sec.center.x + light_sec.radius_m, light_sec.center.y, 300.0}, 0.0);
    check(edge_t.intensity > 0.25 && edge_t.zone == TurbulenceZone::ThermalShear,
          "Thermal edge detects ThermalShear turbulence");

    // Lee of thermal wake downwind at along = 1.85 R
    const ThermalSection strong_sec = f_strong.thermal_section(0, 300.0, 0.0);
    const TurbulenceSample lee_th = f_strong.sample_turbulence(
        {strong_sec.center.x, strong_sec.center.y + 1.85 * strong_sec.radius_m, 300.0}, 0.0);
    check(lee_th.intensity > 0.35 && lee_th.zone == TurbulenceZone::ThermalLee,
          "Downwind of active thermal detects ThermalLee wake");

    // Morning (07h) vs afternoon (14h) thermal core strength
    SyntheticSoaringParams morning_p = light_p;
    morning_p.time_of_day_hours = 7.0;
    const SyntheticSoaringWind f_morning(morning_p, nullptr);
    check(
        f_light.sample({0.0, 0.0, 200.0}, 0.0).z > f_morning.sample({0.0, 0.0, 200.0}, 0.0).z + 1.5,
        "Afternoon thermals are much stronger than early morning");

    // 3. Terrain lee-side rotor behind an analytic E-W ridge crest at y = 0
    class RidgeTerrain final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            // Smooth ridge crest z = 180 + 120 * exp(-(y / 80)^2)
            const double y = xy.y;
            const double h = 180.0 + 120.0 * std::exp(-(y / 80.0) * (y / 80.0));
            return TerrainSample{h, Vec3{0.0, 0.0, 1.0}, true};
        }
    };
    RidgeTerrain ridge_terrain;
    SyntheticSoaringParams rotor_p = strong_p;
    rotor_p.airmass_instability = 0.0;  // Isolate pure terrain lee rotor
    const SyntheticSoaringWind f_rotor(rotor_p, &ridge_terrain);

    // Downwind of crest (y = +120 m, ground ~ 192 m, crest = 300 m, drop ~ 108 m)
    const Vec3 lee_pos{0.0, 120.0, 240.0};
    const TurbulenceSample rotor_t = f_rotor.sample_turbulence(lee_pos, 5.0);
    check(rotor_t.intensity > 0.55 && rotor_t.zone == TurbulenceZone::TerrainRotor,
          "Strong breeze behind ridge produces severe TerrainRotor turbulence");

    // Windward slope (y = -120 m) must NOT be a terrain lee rotor
    const TurbulenceSample windward_t = f_rotor.sample_turbulence({0.0, -120.0, 240.0}, 5.0);
    check(windward_t.zone != TurbulenceZone::TerrainRotor,
          "Windward slope is free of terrain lee rotor");

    // Rotors do not need the general turbulence switch, and they turn: near the ground the air runs
    // back to the ridge, higher up it runs with the wind.
    SyntheticSoaringParams smooth_p = rotor_p;
    smooth_p.turbulence_enabled = false;
    check(
        SyntheticSoaringWind(smooth_p, &ridge_terrain).sample_turbulence(lee_pos, 5.0).intensity ==
            0.0,
        "No rotor when both switches are off");
    smooth_p.lee_rotor_enabled = true;
    const SyntheticSoaringWind f_lee(smooth_p, &ridge_terrain);
    const LeeRotorSection roll = f_lee.lee_rotor({0.0, 120.0}, 5.0);
    check(roll.intensity > 0.55 && f_lee.sample_turbulence(lee_pos, 5.0).intensity > 0.3,
          "The lee of a ridge is turbulent in smooth weather too");
    double low_flow = 0.0;
    double high_flow = 0.0;
    double lowest_flow = 100.0;
    for (int i = 0; i < 60; ++i) {
        const double low = f_lee.sample({3.0 * i, 120.0, roll.ground_m + 12.0}, 5.0 + i).y;
        lowest_flow = std::min(lowest_flow, low);
        low_flow += low / 60.0;
        high_flow += f_lee.sample({3.0 * i, 120.0, roll.top_m - 25.0}, 5.0 + i).y / 60.0;
    }
    printf("Lee rotor: mean flow %.2f m/s low, %.2f m/s high, lowest %.2f m/s\n", low_flow,
           high_flow, lowest_flow);
    check(lowest_flow < -1.0 && low_flow < 0.3 * 8.0 && high_flow > low_flow + 3.0,
          "The rotor recirculates under the crest");
    // The probes behind a crest must not make the field jump.
    double worst_step = 0.0;
    for (double y = -50.0; y < 450.0; y += 0.5) {
        worst_step = std::max(worst_step, std::abs(f_lee.lee_rotor({0.0, y + 0.5}, 5.0).intensity -
                                                   f_lee.lee_rotor({0.0, y}, 5.0).intensity));
    }
    check(worst_step < 0.05, "Rotor intensity varies smoothly over the ground");

    // A steep launch slope with a drop of only 20 m behind it, like La Romaniere (ADR-0024).
    class SmallDip final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double h = (xy.y < 0.0) ? 300.0 + 0.45 * std::max(xy.y, -400.0)
                                          : 280.0 + 20.0 * std::exp(-(xy.y / 70.0) * (xy.y / 70.0));
            return TerrainSample{h, Vec3{0.0, 0.0, 1.0}, true};
        }
    };
    SmallDip dip;
    const auto behind_dip = [&dip](double speed_ms, AirIntensity air) {
        SyntheticSoaringParams q;
        q.from_deg = 180.0;
        q.speed_ms = speed_ms;
        q.airmass_instability = 0.0;
        apply_air_intensity(air, q);
        return SyntheticSoaringWind(q, &dip).lee_rotor({0.0, 130.0}, 5.0).intensity;
    };
    const double breeze_rotor = behind_dip(4.5, AirIntensity::Normal);
    const double strong_rotor = behind_dip(8.5, AirIntensity::Normal);
    printf("Rotor behind a 20 m drop: %.2f at 4.5 m/s, %.2f at 8.5 m/s\n", breeze_rotor,
           strong_rotor);
    check(breeze_rotor > 0.1 && strong_rotor > 2.0 * breeze_rotor,
          "A small drop behind a steep launch gives a rotor that grows with the wind");
    check(behind_dip(2.5, AirIntensity::Light) == 0.0 && behind_dip(4.5, AirIntensity::Light) > 0.1,
          "Light air has rotors only in a real wind");

    // Behind a mountain (P4-B10): 1000 m high, a steep lee, then a small slope that faces the wind.
    class Mountain final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double y = xy.y;
            double h = 500.0;
            if (y < 0.0) {
                h = 1500.0 + 0.5 * std::max(y, -2000.0);
            } else if (y < 1000.0) {
                h = 1500.0 - y;
            } else if (y > 1400.0) {
                h = 500.0 + 0.4 * std::min(y - 1400.0, 300.0);
            }
            return TerrainSample{h, Vec3{0.0, 0.0, 1.0}, true};
        }
    };
    const Mountain mountain;
    const auto over = [&mountain](double speed_ms, const TerrainProvider* terrain) {
        SyntheticSoaringParams q;
        q.from_deg = 180.0;
        q.speed_ms = speed_ms;
        q.surface_layer_enabled = true;
        q.lee_rotor_enabled = speed_ms > 4.0;
        q.rotors_allowed = speed_ms > 4.0;
        return SyntheticSoaringWind(q, terrain != nullptr ? terrain : &mountain);
    };
    const SyntheticSoaringWind windy = over(7.0, nullptr);
    double highest_top = 0.0;
    for (double y = 0.0; y < 4000.0; y += 50.0) {
        highest_top = std::max(highest_top, windy.lee_rotor({0.0, y}, 0.0).top_m);
    }
    check(highest_top > 1500.0 && highest_top < 1650.0,
          "The rotor of a mountain is a layer over its crest, not a second mountain");
    check(windy.lee_rotor({0.0, 1300.0}, 0.0).intensity > 0.3 &&
              windy.lee_rotor({0.0, 3900.0}, 0.0).intensity == 0.0,
          "The wake covers the valley behind it and ends further on");
    check(windy.sample_turbulence({0.0, 1300.0, 550.0}, 0.0).intensity <
              0.6 * windy.sample_turbulence({0.0, 300.0, 1400.0}, 0.0).intensity,
          "Deep under the crest the air is sheltered rather than rough");
    const SyntheticSoaringWind calm = over(2.5, nullptr);
    check(calm.sample({0.0, 1550.0, 600.0}, 0.0).z < 0.2 &&
              calm.sample({0.0, -300.0, 1400.0}, 0.0).z > 1.0,
          "A slope behind a mountain gives no lift, the one in front does");
    check(
        calm.sample({0.0, 1300.0, 550.0}, 0.0).y < 0.6 * calm.sample({0.0, -300.0, 1400.0}, 0.0).y,
        "The wind is weaker in the shelter, without any rotor");

    // A gentle rounded hill: the air follows the ground.
    class Gentle final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            return TerrainSample{100.0 + 60.0 * std::exp(-(xy.y / 1200.0) * (xy.y / 1200.0)),
                                 Vec3{0.0, 0.0, 1.0}, true};
        }
    };
    const Gentle gentle;
    const SyntheticSoaringWind over_gentle = over(7.0, &gentle);
    double gentle_rotor = 0.0;
    for (double y = -500.0; y < 4000.0; y += 50.0) {
        gentle_rotor = std::max(gentle_rotor, over_gentle.lee_rotor({0.0, y}, 0.0).intensity);
    }
    check(gentle_rotor == 0.0, "No rotor behind a gentle hill");

    // Replay determinism (sampling order independence)
    const Vec3 v_a = f_rotor.sample(lee_pos, 12.34);
    (void)f_rotor.sample({50.0, 180.0, 250.0}, 99.0);
    const Vec3 v_b = f_rotor.sample(lee_pos, 12.34);
    check(v_a.x == v_b.x && v_a.y == v_b.y && v_a.z == v_b.z,
          "Turbulent lee rotor field is strictly deterministic and sampling-order independent");
}

void test_p3_gusts_shifts_and_surface_layer() {
    using namespace windsim;

    FlatTerrain flat(200.0);
    SyntheticSoaringParams p;
    p.from_deg = 180.0;  // Southerly (blows North, +y)
    p.speed_ms = 5.0;
    p.thermal_center_enu_m = {0.0, 0.0, 0.0};
    p.thermal_reference_alt_m = 200.0;
    p.thermal_radius_m = 65.0;
    p.airmass_instability = 0.65;
    p.time_of_day_hours = 14.0;
    p.diurnal_scaling_enabled = true;
    p.wind_coupled_thermal_lean = true;
    p.turbulence_enabled = true;
    p.turbulence_scale = 1.0;
    p.gusts_enabled = true;
    p.gust_factor = 0.30;
    p.wind_direction_shift_deg = 14.0;
    p.gust_cycle_s = 19.0;

    const SyntheticSoaringWind field(p, &flat);

    // 1. Dynamic gusts & wind-direction shifts produce non-static speed and crosswind variation
    double min_speed = 1e9;
    double max_speed = 0.0;
    double max_abs_east = 0.0;
    for (int i = 0; i < 40; ++i) {
        const double t = static_cast<double>(i) * 1.5;
        const Vec3 v = field.sample({300.0, 300.0, 350.0}, t);
        const double sp = std::hypot(v.x, v.y);
        min_speed = std::min(min_speed, sp);
        max_speed = std::max(max_speed, sp);
        max_abs_east = std::max(max_abs_east, std::abs(v.x));
    }
    check(max_speed - min_speed > 1.5, "P3 gusts create meaningful wind speed variation over time");
    check(max_abs_east > 0.6, "P3 wind direction shifts oscillate crosswind component over time");

    // 2. Surface-layer ramp: thermal updraft is weaker at 5 m AGL than at 55 m AGL
    SyntheticSoaringParams calm_p = p;
    calm_p.speed_ms = 0.0;
    calm_p.gusts_enabled = false;
    calm_p.wind_coupled_thermal_lean = false;
    const SyntheticSoaringWind calm_field(calm_p, &flat);
    const Vec3 low_v = calm_field.sample({0.0, 0.0, 205.0}, 0.0);
    const Vec3 high_v = calm_field.sample({0.0, 0.0, 255.0}, 0.0);
    check(high_v.z > low_v.z + 1.0, "P3 thermal surface layer ramps updraft down near the ground");

    // 3. Background eddies vary spatially far from any thermal or rotor
    const Vec3 bg_a = field.sample({800.0, 800.0, 350.0}, 4.0);
    const Vec3 bg_b = field.sample({815.0, 812.0, 358.0}, 4.0);
    check(std::abs(bg_a.z - bg_b.z) > 0.02 || std::abs(bg_a.x - bg_b.x) > 0.02,
          "P3 background eddies create living spatial variation outside thermals");

    // 4. Strict determinism
    const Vec3 r1 = field.sample({42.0, 77.0, 280.0}, 13.7);
    (void)field.sample({-100.0, 20.0, 310.0}, 41.2);
    const Vec3 r2 = field.sample({42.0, 77.0, 280.0}, 13.7);
    check(r1.x == r2.x && r1.y == r2.y && r1.z == r2.z,
          "P3 dynamic aerology field is strictly deterministic");

    // Convective columns (ADR-0017)
    SyntheticSoaringParams parcels;
    parcels.airmass_instability = 0.5;
    parcels.wind_coupled_thermal_lean = true;
    parcels.thermal_reference_alt_m = 200;
    parcels.thermal_cycle_s = 70;
    parcels.thermal_decay_height_m = 1050;
    parcels.thermal_center_enu_m = {0, 0, 0};
    const SyntheticSoaringWind plume(parcels, nullptr);
    double previous_radius = 0.0;
    for (const double z : {210.0, 400.0, 700.0, 1100.0}) {
        for (const double t : {0.0, 35.0, 105.0}) {
            check(plume.sample({0, 0, z}, t).z > 1.2, "A column rises at every height and time");
        }
        const double radius = plume.thermal_section(0, z, 0.0).radius_m;
        check(radius > previous_radius + 5.0, "A column widens as it rises");
        const double off = 0.8 * radius;
        check(plume.sample({off, 0, z}, 0).z < plume.sample({0, 0, z}, 0).z,
              "The core is stronger than the edge");
        previous_radius = radius;
    }
    check(plume.sample({0, 0, 1700}, 0).z < 0.05, "The column stops at its top");
    check(plume.sample({0, 0, 100}, 0).z < 0.05, "Nothing rises below the source");

    // Wind lays the column over a little, and the air inside follows the lean.
    parcels.speed_ms = 4.0;
    parcels.from_deg = 180.0;
    const SyntheticSoaringWind leaning(parcels, nullptr);
    const ThermalSection low = leaning.thermal_section(0, 300.0, 0.0);
    const ThermalSection high = leaning.thermal_section(0, 700.0, 0.0);
    const double lean = (high.center.y - low.center.y) / 400.0;
    check(lean > 0.3 && lean <= 0.85, "Columns lean downwind by less than 41 degrees");
    const Vec3 in_core = leaning.sample(high.center, 0.0);
    check(in_core.y < 4.0 * 0.8 && in_core.z > 1.5, "Rising air drifts slower than the wind");
    parcels.speed_ms = 0.0;
    parcels.diurnal_scaling_enabled = true;
    parcels.time_of_day_hours = 7;
    const SyntheticSoaringWind dawn(parcels, nullptr);
    check(dawn.sample({0, 0, 200}, 140).z < 0.9, "Weak morning heating limits pulse strength");

    // Wind gradient near flat ground, and no slope lift there
    SyntheticSoaringParams final_p;
    final_p.from_deg = 180.0;
    final_p.speed_ms = 5.0;
    final_p.surface_layer_enabled = true;
    const SyntheticSoaringWind final_field(final_p, &flat);
    const double wind_2m = final_field.sample({0, 0, 202}, 0).y;
    const double wind_10m = final_field.sample({0, 0, 210}, 0).y;
    const double wind_60m = final_field.sample({0, 0, 260}, 0).y;
    check(near(wind_60m, 5.0, 1e-9) && wind_10m < 4.0 && wind_2m < 2.0 && wind_2m > 0.5,
          "The headwind fades towards the ground");
    check(near(final_field.sample({0, 0, 205}, 0).z, 0.0, 1e-9), "No lift over flat ground");

    // 5. Reject non-positive gust cycle
    SyntheticSoaringParams bad = p;
    bad.gust_cycle_s = 0.0;
    bool rejected = false;
    try {
        const SyntheticSoaringWind invalid(bad, &flat);
        (void)invalid;
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "Soaring field rejects a zero gust cycle");
}

void test_p4_ridge_crest_and_mini_thermals() {
    using namespace windsim;

    // 1. Steep windward slope keeps dynamic lift close to the relief (gradient is for flat ground)
    class RampTerrain final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            return TerrainSample{200.0 + 0.35 * xy.y, {0.0, 0.0, 1.0}, true};
        }
    };
    class CrestTerrain final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            // Rises at 35 % up to y = 0, then flattens into a plateau.
            const double h = xy.y <= 0.0 ? 200.0 + 0.35 * xy.y : 200.0;
            return TerrainSample{h, {0.0, 0.0, 1.0}, true};
        }
    };
    RampTerrain ramp;
    CrestTerrain crest;

    SyntheticSoaringParams rp;
    rp.from_deg = 180.0;  // Blows North (+y) up the slope
    rp.speed_ms = 5.0;
    rp.surface_layer_enabled = true;
    apply_realistic_slope_lift(rp);

    const SyntheticSoaringWind on_ramp(rp, &ramp);
    const SyntheticSoaringWind on_crest(rp, &crest);

    const double w_ramp_8m = on_ramp.sample({0.0, 0.0, 208.0}, 0.0).z;
    const double w_ramp_35m = on_ramp.sample({0.0, 0.0, 235.0}, 0.0).z;
    check(w_ramp_8m > w_ramp_35m,
          "On a steep windward slope, lift at 8 m AGL is not crushed by the flat-ground gradient");

    // Near the upper crest, compression gives stronger lift than on an endless uniform ramp.
    const double w_crest_15m = on_crest.sample({0.0, -5.0, 215.0}, 0.0).z;
    const double w_ramp_15m = on_ramp.sample({0.0, -5.0, 215.0}, 0.0).z;
    check(w_crest_15m > w_ramp_15m * 1.15,
          "Upper ridge crest gives extra dynamic lift near the relief");

    // 2. Mini-thermal bubbles: absent when convection is off, present and smooth when on,
    // stronger on slopes than over flat ground, and fading above ~520 m AGL.
    FlatTerrain flat(200.0);
    SyntheticSoaringParams mp;
    mp.from_deg = 180.0;
    mp.speed_ms = 2.0;
    mp.surface_layer_enabled = true;
    mp.diurnal_scaling_enabled = true;
    mp.time_of_day_hours = 14.0;
    mp.airmass_instability = 0.6;
    mp.gusts_enabled = true;
    mp.thermal_mean_ms = 0.0;
    // Place the primary thermal far away so we isolate mini-thermal bubbles around x = 2000.
    mp.thermal_center_enu_m = {-5000.0, -5000.0, 0.0};
    const SyntheticSoaringWind flat_bubbles(mp, &flat);
    const SyntheticSoaringWind slope_bubbles(mp, &ramp);

    // Pure mechanical wind (no instability) has no bubbles on flat ground.
    SyntheticSoaringParams no_conv = mp;
    no_conv.airmass_instability = 0.0;
    const SyntheticSoaringWind dry_flat(no_conv, &flat);
    const SyntheticSoaringWind dry_ramp(no_conv, &ramp);

    double max_flat_bubble = 0.0;
    double max_slope_bubble = 0.0;
    double max_high_bubble = 0.0;
    for (int ix = 0; ix < 16; ++ix) {
        for (int iy = 0; iy < 16; ++iy) {
            const double x = 2000.0 + 30.0 * static_cast<double>(ix);
            const double y = 2000.0 + 30.0 * static_cast<double>(iy);
            const double wf = flat_bubbles.sample({x, y, 300.0}, 40.0).z;
            const double df = dry_flat.sample({x, y, 300.0}, 40.0).z;
            check(near(df, 0.0, 1e-9), "No mini-thermal bubbles when convection is off");
            max_flat_bubble = std::max(max_flat_bubble, wf);

            const double z_slope = ramp.sample({x, y}).height_m + 100.0;
            const double ws = slope_bubbles.sample({x, y, z_slope}, 40.0).z -
                              dry_ramp.sample({x, y, z_slope}, 40.0).z;
            max_slope_bubble = std::max(max_slope_bubble, ws);

            max_high_bubble = std::max(max_high_bubble, flat_bubbles.sample({x, y, 750.0}, 40.0).z);
        }
    }
    double max_jump = 0.0;
    double prev_w = flat_bubbles.sample({2000.0, 2000.0, 300.0}, 40.0).z;
    for (int i = 1; i < 200; ++i) {
        const double step_w =
            flat_bubbles.sample({2000.0 + 2.0 * static_cast<double>(i), 2000.0, 300.0}, 40.0).z;
        max_jump = std::max(max_jump, std::abs(step_w - prev_w));
        prev_w = step_w;
    }
    check(max_flat_bubble > 0.15 && max_flat_bubble < 1.2,
          "Mini-thermal bubbles create gentle rising puffs over sun-warmed ground");
    check(max_slope_bubble > max_flat_bubble * 1.25,
          "Mini-thermal bubbles are stronger over exposed slopes than flat ground");
    check(near(max_high_bubble, 0.0, 1e-9), "Mini-thermal bubbles fade out above ~520 m AGL");
    check(max_jump < 0.15, "Mini-thermal bubble field is smooth in space");
}

}  // namespace

int main() {
    test_atmosphere_isa();
    test_site_manifest();
    test_terrain_plane_and_seam();
    test_terrain_with_coarser_surroundings();
    test_soaring_wind();
    test_gridded_wind();
    test_aerology_turbulence_rotors_and_tilted_thermals();
    test_p3_gusts_shifts_and_surface_layer();
    test_p4_ridge_crest_and_mini_thermals();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_world PASSED\n";
    return 0;
}
