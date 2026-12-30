#include "windsim/world/wind.hpp"

#include "windsim/core/json_mini.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace windsim {

namespace {

// Deterministic, sampling-order-independent 3D eddy velocity (m/s, unit-amplitude)
// built from incommensurate spatial harmonics advected by the flow.
Vec3 deterministic_eddy_3d(Vec3 p, double t, double advect_east, double advect_north,
                           double base_wavelength_m, double phase_seed) noexcept {
    const double k1 = (2.0 * kPi) / base_wavelength_m;
    const double k2 = (2.0 * kPi) / (base_wavelength_m * 0.53);
    const double k3 = (2.0 * kPi) / (base_wavelength_m * 1.87);

    const double px = p.x - advect_east * t;
    const double py = p.y - advect_north * t;
    const double pz = p.z;

    const double a1 = k1 * (0.71 * px + 0.53 * py + 0.46 * pz) + 0.85 * t + phase_seed;
    const double a2 = k2 * (-0.59 * px + 0.67 * py - 0.45 * pz) - 1.45 * t + 1.7 * phase_seed;
    const double a3 = k3 * (0.41 * px - 0.77 * py + 0.49 * pz) + 0.48 * t + 2.9 * phase_seed;

    const double u = 0.52 * std::sin(a1) + 0.33 * std::cos(a2) + 0.25 * std::sin(a3 + 1.1);
    const double v = 0.52 * std::cos(a1 + 0.9) + 0.33 * std::sin(a2 - 0.6) + 0.25 * std::cos(a3);
    const double w =
        0.58 * std::sin(a1 + 2.1) + 0.36 * std::sin(a2 + 1.3) + 0.26 * std::cos(a3 - 0.8);
    return {u, v, w};
}

struct ThermalTriggerSpec {
    double east_m;
    double north_m;
    double ref_alt_m;
    double radius_m;
    double strength_mult;
    double cycle_s;
    double phase_rad;
    double min_instability;
};

// The user-placed primary thermal and four generic sources, released as the air gets less stable.
std::array<ThermalTriggerSpec, 5> thermal_triggers(const SyntheticSoaringParams& k) {
    return {{
        {k.thermal_center_enu_m.x, k.thermal_center_enu_m.y, k.thermal_reference_alt_m,
         k.thermal_radius_m, 1.00, k.thermal_cycle_s, 0.0, 0.0},
        {230.0, -110.0, 245.0, 64.0, 0.92, 64.0, 2.1, 0.35},
        {-40.0, -340.0, 175.0, 78.0, 0.88, 78.0, 4.0, 0.55},
        {-410.0, -150.0, 240.0, 72.0, 0.95, 72.0, 1.2, 0.75},
        {340.0, -360.0, 165.0, 82.0, 0.85, 84.0, 5.1, 0.90},
    }};
}

double wrap_360(double deg) noexcept {
    const double d = std::fmod(deg, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

double smoothstep(double lo, double hi, double x) noexcept {
    const double f = clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return f * f * (3.0 - 2.0 * f);
}

// Thermal columns (estimates, ADR-0017). They widen with height roughly like the CBL scaling of
// Allen (2006, NASA) and lean less than the wind, because rising air keeps part of the slower
// momentum of the ground.
constexpr double kThermalLeanShare = 0.6;
constexpr double kThermalMaxLean = 0.85;  // 40 degrees from the vertical
constexpr double kThermalTopScale = 1.35;
// Farther than any life of a planned thermal starts from its source (thermals.cpp).
constexpr double kMaxSourceShiftM = 700.0;

double thermal_radius_scale(double height_m) noexcept {
    const double h = std::max(0.0, height_m);
    return 0.55 + 1.1 * h / (h + 500.0);
}

// Terrain rotors (estimates, ADR-0024). The flow that climbs a slope leaves the crest upwards, so
// the wake first stays about level with the crest and then closes along this slope, six to ten
// heights downwind.
constexpr double kShelterSlope = 0.12;
constexpr double kOvershootShare = 0.35;  // Of the slope that faces the wind
constexpr double kOvershootLengthM = 80.0;
constexpr double kMaxFacingSlope = 0.7;
// The wake also stirs the air above the line that closes it.
constexpr double kMixingShare = 0.9;
constexpr double kMixingMinM = 15.0;
// Behind a mountain the mixing stays a layer around that line (estimates, ADR-0033).
constexpr double kMixingLinearM = 54.0;
constexpr double kMixingMaxM = 105.0;
// The air only leaves the relief where the ground turns away from it: slope up before the crest
// plus slope down after it.
constexpr double kAttachedTurn = 0.15;
constexpr double kSeparatedTurn = 0.40;
// The wake of a mountain fades out between these distances.
constexpr double kWakeFadeM = 1800.0;
constexpr double kWakeEndM = 2650.0;
// Far below the top of a deep wake the air is sheltered rather than rough.
constexpr double kDeepFromM = 150.0;
constexpr double kDeepToM = 500.0;
constexpr double kDeepCalm = 0.65;
constexpr double kShelterSlowdown = 0.55;  // Share of the wind lost near the ground in full shelter
constexpr double kShelteredLiftLoss = 0.9;
constexpr double kTornThermalLoss = 0.6;  // A strong rotor over its source tears a thermal
// A light breeze gives no rotor, even in the learning days whose air is otherwise smooth.
constexpr double kRotorMinWindMs = 1.5;
constexpr double kLightAirRotorWindMs = 4.0;
// The flow speeds up over a slope that faces it, which leaves little gradient at a launch
// (estimate).
constexpr double kExposedThinning = 0.92;
constexpr double kRollWavelengthM = 75.0;

// Deterministic 64-bit hash (SplitMix64) for procedural mini-thermal bubbles.
std::uint64_t splitmix64(std::uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31U);
}

double hash_unit(std::int64_t ix, std::int64_t iy, std::int64_t slot, std::uint64_t salt) noexcept {
    std::uint64_t h = splitmix64(static_cast<std::uint64_t>(ix) ^ (salt * 0x9E3779B97F4A7C15ULL));
    h = splitmix64(h ^ static_cast<std::uint64_t>(iy));
    h = splitmix64(h ^ static_cast<std::uint64_t>(slot));
    return static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0);
}

// Small short-lived convective bubbles ("mini thermiques", estimate): detached from sun-warmed
// ground, drifting with the wind, stronger over exposed slopes and crests, fading by ~500 m AGL.
double mini_thermal_bubbles(Vec3 p, double agl_m, double t, Vec3 downwind, double speed_ms,
                            double exposure, double crest_prominence,
                            double convective_scale) noexcept {
    constexpr double kBubbleCellM = 175.0;
    constexpr double kBubbleSlotS = 130.0;
    constexpr double kBubbleRiseMs = 1.4;
    constexpr double kBubbleTopStartM = 260.0;
    constexpr double kBubbleTopEndM = 520.0;

    if (convective_scale <= 0.01 || agl_m <= 0.0 || agl_m >= kBubbleTopEndM) {
        return 0.0;
    }
    // Over flat ground bubbles organize above the landing surface layer (15..50 m AGL);
    // on steep exposed slopes they detach close to the relief (0..18 m AGL).
    const double z_low_flat = smoothstep(15.0, 50.0, agl_m);
    const double z_low_slope = smoothstep(0.0, 18.0, agl_m);
    const double z_low = z_low_flat + (z_low_slope - z_low_flat) * exposure;
    const double z_high = 1.0 - smoothstep(kBubbleTopStartM, kBubbleTopEndM, agl_m);
    const double z_env = z_low * z_high;
    if (z_env <= 1e-6) {
        return 0.0;
    }

    const double lean = clamp(0.45 * speed_ms / kBubbleRiseMs, 0.0, 0.85);
    const double ox = p.x - lean * agl_m * downwind.x;
    const double oy = p.y - lean * agl_m * downwind.y;
    const double t_ground = t - agl_m / kBubbleRiseMs;

    const auto base_ix = static_cast<std::int64_t>(std::floor(ox / kBubbleCellM - 0.5));
    const auto base_iy = static_cast<std::int64_t>(std::floor(oy / kBubbleCellM - 0.5));
    double sum = 0.0;
    for (std::int64_t di = 0; di <= 1; ++di) {
        for (std::int64_t dj = 0; dj <= 1; ++dj) {
            const std::int64_t ix = base_ix + di;
            const std::int64_t iy = base_iy + dj;
            const double phase_s = hash_unit(ix, iy, 0, 1U) * kBubbleSlotS;
            const double local_t = t_ground + phase_s;
            const auto slot = static_cast<std::int64_t>(std::floor(local_t / kBubbleSlotS));
            const double frac = (local_t - static_cast<double>(slot) * kBubbleSlotS) / kBubbleSlotS;

            const double life = 0.55 + 0.27 * hash_unit(ix, iy, slot, 2U);
            const double start = (1.0 - life) * hash_unit(ix, iy, slot, 3U);
            const double u = (frac - start) / life;
            if (u <= 0.0 || u >= 1.0) {
                continue;
            }
            const double time_env = smoothstep(0.0, 0.22, u) * (1.0 - smoothstep(0.70, 1.0, u));

            // Center in [0.25, 0.75] of the cell so cutoff at 2.3 * R (<= 129 m) stays inside 2x2.
            const double cx =
                (static_cast<double>(ix) + 0.25 + 0.50 * hash_unit(ix, iy, slot, 4U)) *
                kBubbleCellM;
            const double cy =
                (static_cast<double>(iy) + 0.25 + 0.50 * hash_unit(ix, iy, slot, 5U)) *
                kBubbleCellM;
            const double radius_m = 36.0 + 20.0 * hash_unit(ix, iy, slot, 6U);
            const double r_norm = std::hypot(ox - cx, oy - cy) / radius_m;
            if (r_norm >= 2.3) {
                continue;
            }
            const double cutoff = 1.0 - smoothstep(1.7, 2.3, r_norm);
            const double core_ms = 0.55 + 0.65 * hash_unit(ix, iy, slot, 7U);
            sum += core_ms * time_env * std::exp(-r_norm * r_norm) * cutoff;
        }
    }
    const double relief_affinity = 0.55 + 0.45 * exposure + 0.25 * crest_prominence;
    return sum * z_env * convective_scale * relief_affinity;
}

}  // namespace

double surface_wind_factor(double agl_m) noexcept {
    constexpr double kRoughnessM = 0.3;
    constexpr double kTopM = 50.0;
    const double h = clamp(agl_m, 0.0, kTopM);
    const double log_profile =
        std::log(1.0 + h / kRoughnessM) / std::log(1.0 + kTopM / kRoughnessM);
    return log_profile * (0.7 + 0.3 * smoothstep(0.0, 20.0, h));
}

ThermalSection WindField::thermal_section(std::size_t index, double altitude_m, SimTime t) const {
    (void)index;
    (void)altitude_m;
    (void)t;
    return ThermalSection{};
}

ThermalInfo WindField::thermal_info(std::size_t index, SimTime t) const {
    (void)index;
    (void)t;
    return ThermalInfo{};
}

LeeRotorSection WindField::lee_rotor(Vec2 xy, SimTime t) const {
    (void)xy;
    (void)t;
    return LeeRotorSection{};
}

Vec3 SurfaceLayerWind::sample(Vec3 position, SimTime t) const {
    Vec3 v = free_wind_->sample(position, t);
    if (terrain_ != nullptr) {
        const TerrainSample ts = terrain_->sample({position.x, position.y});
        if (ts.in_bounds) {
            const double agl = position.z - ts.height_m;
            // As in SyntheticSoaringWind: the layer is thin on a slope that faces the wind, and air
            // can still rise along it.
            double exposure = 0.0;
            const double speed = std::hypot(v.x, v.y);
            if (speed > 0.1) {
                const double east = v.x / speed;
                const double north = v.y / speed;
                const TerrainSample upwind =
                    terrain_->sample({position.x - 100.0 * east, position.y - 100.0 * north});
                const TerrainSample crest =
                    terrain_->sample({position.x + 20.0 * east, position.y + 20.0 * north});
                if (upwind.in_bounds && crest.in_bounds) {
                    exposure = smoothstep(0.04, 0.20, (crest.height_m - upwind.height_m) / 120.0);
                }
            }
            const double f =
                1.0 - (1.0 - surface_wind_factor(agl)) * (1.0 - kExposedThinning * exposure);
            v.x *= f;
            v.y *= f;
            v.z *= std::max(exposure, smoothstep(0.0, 40.0, agl));
        }
    }
    return v;
}

void apply_air_intensity(AirIntensity intensity, SyntheticSoaringParams& p) noexcept {
    switch (intensity) {
        case AirIntensity::Light:
            p.turbulence_enabled = false;
            p.gusts_enabled = false;
            // Smooth air for learning, but a real wind behind a relief is never harmless.
            p.lee_rotor_enabled = p.rotors_allowed = p.speed_ms >= kLightAirRotorWindMs;
            break;
        case AirIntensity::Normal:
            p.turbulence_enabled = true;
            p.turbulence_scale = 0.6;
            p.gusts_enabled = true;
            p.gust_factor = 0.2;
            p.wind_direction_shift_deg = 10.0;
            p.lee_rotor_enabled = true;
            break;
        case AirIntensity::Strong:
            p.turbulence_enabled = true;
            p.turbulence_scale = 1.2;
            p.gusts_enabled = true;
            p.gust_factor = 0.4;
            p.wind_direction_shift_deg = 24.0;
            p.lee_rotor_enabled = true;
            break;
    }
}

void apply_realistic_slope_lift(SyntheticSoaringParams& p) noexcept {
    p.slope_upwind_m = 100.0;
    p.slope_downwind_m = 20.0;
    p.upstream_deflection = true;
    p.slope_gain = 1.0;  // The air follows the ground
    p.slope_min = -0.35;
    p.slope_max = 0.6;
    p.slope_decay_height_m = 300.0;
}

std::vector<ThermalSiteSource> generic_thermal_sources(const SyntheticSoaringParams& params) {
    std::vector<ThermalSiteSource> out;
    for (const ThermalTriggerSpec& tr : thermal_triggers(params)) {
        ThermalSiteSource s;
        s.id = "generic-" + std::to_string(out.size() + 1U);
        s.east_m = tr.east_m;
        s.north_m = tr.north_m;
        s.ground_m = tr.ref_alt_m;
        s.radius_m = tr.radius_m;
        s.strength_p50_ms = 3.4 * tr.strength_mult;
        s.strength_p90_ms = 4.6 * tr.strength_mult;
        s.top_alt_m = tr.ref_alt_m + 1100.0;
        s.share = clamp(1.0 - 0.7 * tr.min_instability, 0.0, 1.0);
        s.main = tr.min_instability < 0.5;
        out.push_back(std::move(s));
    }
    return out;
}

double compute_diurnal_aerology_factor(double time_of_day_hours) noexcept {
    const double h = clamp(time_of_day_hours, 6.0, 21.0);
    // Smooth convective insolation curve: calm early morning (~0.08 at 07h),
    // rapid morning build-up, peak around 14:15 (~1.0), gentle evening restitution (~0.18 at 20h).
    const double delta = (h - 14.25) / 3.10;
    return clamp(std::exp(-0.5 * delta * delta), 0.05, 1.0);
}

GriddedWind::GriddedWind(GridMetadata meta, std::vector<float> uvw_data,
                         const TerrainProvider* terrain)
    : meta_(std::move(meta)), uvw_data_(std::move(uvw_data)), terrain_(terrain) {
    const std::size_t nz = meta_.agl_layers_m.size();
    const std::size_t expected =
        static_cast<std::size_t>(meta_.nx) * static_cast<std::size_t>(meta_.ny) * nz * 3U;
    if (meta_.nx < 2 || meta_.ny < 2 || nz < 1) {
        throw std::invalid_argument("GriddedWind requires nx >= 2, ny >= 2, nz >= 1");
    }
    if (uvw_data_.size() != expected) {
        throw std::invalid_argument("GriddedWind buffer size does not match grid dimensions");
    }
    for (std::size_t i = 1; i < nz; ++i) {
        if (meta_.agl_layers_m[i] <= meta_.agl_layers_m[i - 1]) {
            throw std::invalid_argument("GriddedWind agl_layers_m must be strictly ascending");
        }
    }
}

GriddedWind GriddedWind::load_wsgrid(const std::filesystem::path& sidecar_json_path,
                                     const std::filesystem::path& binary_wsgrid_path,
                                     const TerrainProvider* terrain) {
    std::ifstream jfs(sidecar_json_path, std::ios::binary);
    if (!jfs) {
        throw std::runtime_error("Failed to open wsgrid sidecar: " + sidecar_json_path.string());
    }
    std::ostringstream ss;
    ss << jfs.rdbuf();
    const JsonValue root = json_parse(ss.str());

    GridMetadata meta;
    if (const auto* f = root.find("case_id"); f && f->is_string()) {
        meta.case_id = f->as_string();
    }
    if (const auto* f = root.find("generator"); f && f->is_string()) {
        meta.generator = f->as_string();
    }

    const JsonValue* grid = root.find("grid");
    const JsonValue& g = (grid != nullptr && grid->is_object()) ? *grid : root;

    if (const auto* f = g.find("origin_x_m")) {
        meta.origin_x_m = f->as_number();
    } else if (const auto* fx = g.find("x_min")) {
        meta.origin_x_m = fx->as_number();
    }
    if (const auto* f = g.find("origin_y_m")) {
        meta.origin_y_m = f->as_number();
    } else if (const auto* fy = g.find("y_min")) {
        meta.origin_y_m = fy->as_number();
    }
    if (const auto* f = g.find("dx_m")) {
        meta.dx_m = f->as_number(25.0);
    } else if (const auto* fdx = g.find("dx")) {
        meta.dx_m = fdx->as_number(25.0);
    }
    if (const auto* f = g.find("dy_m")) {
        meta.dy_m = f->as_number(25.0);
    } else if (const auto* fdy = g.find("dy")) {
        meta.dy_m = fdy->as_number(25.0);
    }
    if (const auto* f = g.find("nx")) {
        meta.nx = static_cast<std::uint32_t>(f->as_u64());
    }
    if (const auto* f = g.find("ny")) {
        meta.ny = static_cast<std::uint32_t>(f->as_u64());
    }
    const JsonValue* arr = g.find("agl_layers_m");
    if (arr == nullptr) {
        arr = g.find("agl_levels_m");
    }
    if (arr != nullptr && arr->is_array()) {
        for (const auto& v : arr->as_array()) {
            meta.agl_layers_m.push_back(v.as_number());
        }
    }

    const std::size_t expected_floats = static_cast<std::size_t>(meta.nx) *
                                        static_cast<std::size_t>(meta.ny) *
                                        meta.agl_layers_m.size() * 3U;
    std::ifstream bfs(binary_wsgrid_path, std::ios::binary);
    if (!bfs) {
        throw std::runtime_error("Failed to open wsgrid binary: " + binary_wsgrid_path.string());
    }
    std::vector<std::uint8_t> raw(expected_floats * 4U);
    bfs.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    if (static_cast<std::size_t>(bfs.gcount()) != raw.size()) {
        throw std::runtime_error("Unexpected binary size in wsgrid: " +
                                 binary_wsgrid_path.string());
    }

    std::vector<float> uvw(expected_floats);
    for (std::size_t i = 0; i < expected_floats; ++i) {
        const std::uint32_t bits = static_cast<std::uint32_t>(raw[i * 4U]) |
                                   (static_cast<std::uint32_t>(raw[i * 4U + 1U]) << 8U) |
                                   (static_cast<std::uint32_t>(raw[i * 4U + 2U]) << 16U) |
                                   (static_cast<std::uint32_t>(raw[i * 4U + 3U]) << 24U);
        float val = 0.0f;
        std::memcpy(&val, &bits, sizeof(float));
        uvw[i] = val;
    }

    return GriddedWind(std::move(meta), std::move(uvw), terrain);
}

bool GriddedWind::is_synthetic() const noexcept {
    return meta_.generator.find("synthetic") != std::string::npos;
}

Vec3 GriddedWind::node_velocity(std::uint32_t ix, std::uint32_t iy,
                                std::uint32_t iz) const noexcept {
    const std::size_t idx = ((static_cast<std::size_t>(iz) * meta_.ny + iy) * meta_.nx + ix) * 3U;
    return {static_cast<double>(uvw_data_[idx]), static_cast<double>(uvw_data_[idx + 1U]),
            static_cast<double>(uvw_data_[idx + 2U])};
}

Vec3 GriddedWind::sample(Vec3 position, SimTime t) const {
    (void)t;
    const double ground_z =
        terrain_ != nullptr ? terrain_->sample({position.x, position.y}).height_m : 0.0;
    const double agl = position.z - ground_z;

    const double fx = clamp((position.x - meta_.origin_x_m) / meta_.dx_m, 0.0,
                            static_cast<double>(meta_.nx - 1U));
    const double fy = clamp((position.y - meta_.origin_y_m) / meta_.dy_m, 0.0,
                            static_cast<double>(meta_.ny - 1U));

    const std::uint32_t ix0 = std::min(static_cast<std::uint32_t>(std::floor(fx)), meta_.nx - 2U);
    const std::uint32_t iy0 = std::min(static_cast<std::uint32_t>(std::floor(fy)), meta_.ny - 2U);
    const double tx = fx - static_cast<double>(ix0);
    const double ty = fy - static_cast<double>(iy0);

    std::uint32_t iz0 = 0;
    std::uint32_t iz1 = 0;
    double tz = 0.0;
    const auto& layers = meta_.agl_layers_m;
    if (layers.size() == 1 || agl <= layers.front()) {
        iz0 = 0;
        iz1 = 0;
        tz = 0.0;
    } else if (agl >= layers.back()) {
        iz0 = static_cast<std::uint32_t>(layers.size() - 1U);
        iz1 = iz0;
        tz = 0.0;
    } else {
        for (std::size_t i = 0; i + 1 < layers.size(); ++i) {
            if (agl >= layers[i] && agl <= layers[i + 1]) {
                iz0 = static_cast<std::uint32_t>(i);
                iz1 = static_cast<std::uint32_t>(i + 1U);
                tz = (agl - layers[i]) / (layers[i + 1] - layers[i]);
                break;
            }
        }
    }

    auto bilerp = [&](std::uint32_t iz) -> Vec3 {
        const Vec3 c00 = node_velocity(ix0, iy0, iz);
        const Vec3 c10 = node_velocity(ix0 + 1U, iy0, iz);
        const Vec3 c01 = node_velocity(ix0, iy0 + 1U, iz);
        const Vec3 c11 = node_velocity(ix0 + 1U, iy0 + 1U, iz);
        const Vec3 c0 = c00 * (1.0 - tx) + c10 * tx;
        const Vec3 c1 = c01 * (1.0 - tx) + c11 * tx;
        return c0 * (1.0 - ty) + c1 * ty;
    };

    const Vec3 v0 = bilerp(iz0);
    if (iz0 == iz1) {
        return v0;
    }
    const Vec3 v1 = bilerp(iz1);
    return v0 * (1.0 - tz) + v1 * tz;
}

DirectionalWind::DirectionalWind(std::vector<Case> cases, const Settings& settings)
    : cases_(std::move(cases)), settings_(settings) {
    if (cases_.empty()) {
        throw std::invalid_argument("directional wind library: no cases");
    }
    if (settings_.direction_cycle_s <= 0.0 || settings_.speed_cycle_s <= 0.0 ||
        settings_.speed_ms < 0.0) {
        throw std::invalid_argument(
            "directional wind library: cycles must be positive and the speed not negative");
    }
    for (Case& c : cases_) {
        if (c.field == nullptr || c.speed_ms <= 0.0) {
            throw std::invalid_argument(
                "directional wind library: every case needs a field and a speed above zero");
        }
        c.from_deg = wrap_360(c.from_deg);
    }
    std::sort(cases_.begin(), cases_.end(),
              [](const Case& a, const Case& b) { return a.from_deg < b.from_deg; });
    for (std::size_t i = 1; i < cases_.size(); ++i) {
        if (cases_[i].from_deg - cases_[i - 1U].from_deg < 0.01) {
            throw std::invalid_argument("directional wind library: a direction appears twice");
        }
    }
}

double DirectionalWind::direction_deg(SimTime t) const noexcept {
    return wrap_360(settings_.from_deg + settings_.direction_swing_deg *
                                             std::sin(2.0 * kPi * t / settings_.direction_cycle_s));
}

double DirectionalWind::speed_ms(SimTime t) const noexcept {
    return std::max(
        0.0, settings_.speed_ms +
                 settings_.speed_swing_ms * std::sin(2.0 * kPi * t / settings_.speed_cycle_s));
}

Vec3 DirectionalWind::sample(Vec3 position, SimTime t) const {
    const double speed = speed_ms(t);
    const double from = direction_deg(t);
    const auto above = std::upper_bound(cases_.begin(), cases_.end(), from,
                                        [](double deg, const Case& c) { return deg < c.from_deg; });
    const Case& hi = above == cases_.end() ? cases_.front() : *above;
    const Case& lo = above == cases_.begin() ? cases_.back() : *(above - 1);
    const Vec3 v_lo = lo.field->sample(position, t) * (speed / lo.speed_ms);
    if (cases_.size() == 1U) {
        return v_lo;
    }
    const double gap = wrap_360(hi.from_deg - lo.from_deg) * kDegToRad;
    const double into = wrap_360(from - lo.from_deg) * kDegToRad;
    if (into <= 0.0) {
        return v_lo;
    }
    const Vec3 v_hi = hi.field->sample(position, t) * (speed / hi.speed_ms);
    if (gap > 0.75 * kPi) {
        // Too few cases to turn the wind. A straight blend is the best that is left.
        const double f = into / gap;
        return v_lo * (1.0 - f) + v_hi * f;
    }
    return v_lo * (std::sin(gap - into) / std::sin(gap)) + v_hi * (std::sin(into) / std::sin(gap));
}

std::string DirectionalWind::description() const {
    char buf[80];
    std::snprintf(buf, sizeof(buf), "Vent du relief %.0f km/h %.0fdeg", settings_.speed_ms * 3.6,
                  settings_.from_deg);
    return std::string(buf);
}

SyntheticSoaringWind::SyntheticSoaringWind(const SyntheticSoaringParams& params,
                                           const TerrainProvider* terrain, const ThermalPlan* plan)
    : has_plan_(plan != nullptr),
      params_(params),
      downwind_(wind_from_deg_to_velocity(params.from_deg, 1.0)),
      terrain_(terrain) {
    const auto positive = [](double v) { return std::isfinite(v) && v > 0.0; };
    if (!positive(params.speed_cycle_s) || !positive(params.thermal_cycle_s) ||
        !positive(params.gust_cycle_s) || !positive(params.thermal_radius_m) ||
        !positive(params.slope_decay_height_m) || !positive(params.thermal_decay_height_m) ||
        !positive(params.slope_upwind_m + params.slope_downwind_m)) {
        throw std::invalid_argument(
            "synthetic_soaring: cycles, radius, decay heights and slope "
            "baseline must be positive");
    }
    const double instab = clamp(params.airmass_instability, 0.0, 1.0);
    const double diurnal = params.diurnal_scaling_enabled
                               ? compute_diurnal_aerology_factor(params.time_of_day_hours)
                               : 1.0;
    const auto lean_for = [&params](double core_ms) {
        return clamp(kThermalLeanShare * params.speed_ms / std::max(1.1, core_ms), 0.0,
                     kThermalMaxLean);
    };
    if (plan != nullptr) {
        ThermalDay day;
        day.from_deg = params.from_deg;
        day.speed_ms = params.speed_ms;
        day.hour = params.time_of_day_hours;
        // Without an explicit stability the file already describes a usual day.
        day.strength_scale =
            diurnal * (params.airmass_instability > 0.0 ? 0.4 + 1.2 * instab : 1.0);
        planned_ = schedule_thermals(*plan, day, terrain);
        for (const ScheduledThermal& th : planned_) {
            ThermalSource c;
            c.east_m = th.source.east_m;
            c.north_m = th.source.north_m;
            c.base_alt_m = th.base_alt_m;
            c.radius_m = th.source.radius_m;
            c.core_ms = th.core_ms;
            c.lean = lean_for(th.core_ms);
            c.depth_m = std::max(100.0, th.source.top_alt_m - th.base_alt_m);
            columns_.push_back(c);
        }
        for (ScheduledThermal& th : planned_) {
            for (ThermalLife& life : th.lives) {
                const double torn =
                    shelter({life.east_m, life.north_m}, life.base_alt_m, params.speed_ms).strength;
                life.core_ms *= 1.0 - kTornThermalLoss * torn;
            }
        }
        constexpr std::array<double, 3> kSinkShare = {0.08, 0.16, 0.28};
        sink_share_ = kSinkShare[static_cast<std::size_t>(plan->intensity)];
        return;
    }
    if (!params.wind_coupled_thermal_lean || params.thermal_mean_ms > 0.0) {
        return;
    }
    for (const ThermalTriggerSpec& tr : thermal_triggers(params)) {
        const double core = 6.8 * instab * diurnal * tr.strength_mult;
        if (instab < std::max(0.15, tr.min_instability) || core < 0.05) {
            continue;
        }
        ThermalSource c{
            tr.east_m,   tr.north_m,   tr.ref_alt_m,
            tr.radius_m, core,         lean_for(core),
            tr.cycle_s,  tr.phase_rad, kThermalTopScale * params.thermal_decay_height_m};
        if (terrain != nullptr) {
            // The column starts on the ground of its source.
            const TerrainSample ts = terrain->sample({tr.east_m, tr.north_m});
            if (ts.in_bounds) {
                c.base_alt_m = ts.height_m;
            }
        }
        columns_.push_back(c);
    }
}

std::size_t SyntheticSoaringWind::thermal_count() const noexcept {
    return columns_.size();
}

ThermalSection SyntheticSoaringWind::thermal_section(std::size_t index, double altitude_m,
                                                     SimTime t) const {
    ThermalSection out;
    if (index >= columns_.size()) {
        return out;
    }
    if (has_plan_) {
        return scheduled_section(index, altitude_m, t);
    }
    const ThermalSource& c = columns_[index];
    const double height = std::max(0.0, altitude_m - c.base_alt_m);
    const double depth = c.depth_m;
    const double wander = params_.gusts_enabled ? 12.0 * smoothstep(0.0, 200.0, height) : 0.0;
    const double w = (2.0 * kPi) / c.cycle_s;
    out.center = {
        c.east_m + c.lean * height * downwind_.x + wander * std::sin(w * 0.53 * t + c.phase_rad),
        c.north_m + c.lean * height * downwind_.y +
            wander * std::cos(w * 0.37 * t + c.phase_rad * 1.3),
        altitude_m};
    out.radius_m = c.radius_m * thermal_radius_scale(height);
    // Stronger bubbles climb inside a column that never stops.
    const double bubble = std::cos(w * (t - height / std::max(1.1, c.core_ms)) / 1.5 + c.phase_rad);
    out.core_ms = c.core_ms * (0.86 + 0.14 * bubble) *
                  (0.55 + 0.45 * smoothstep(0.0, 120.0, height)) *
                  (1.0 - smoothstep(0.7 * depth, depth, height)) *
                  smoothstep(c.base_alt_m - 40.0, c.base_alt_m, altitude_m);
    out.base_alt_m = c.base_alt_m;
    out.top_alt_m = c.base_alt_m + depth;
    return out;
}

ThermalSection SyntheticSoaringWind::scheduled_section(std::size_t index, double altitude_m,
                                                       SimTime t) const {
    const ThermalSource& c = columns_[index];
    // The air at this height left the ground a while ago. A thermal therefore starts at the ground,
    // and once its source is dead the last bubble goes on rising.
    const double age_s = std::max(0.0, altitude_m - c.base_alt_m) / std::max(1.1, c.core_ms);
    const ScheduledThermal::Moment now = planned_[index].at(t - age_s);
    ThermalSection out;
    out.radius_m = c.radius_m;
    out.base_alt_m = c.base_alt_m;
    out.top_alt_m = c.base_alt_m + c.depth_m;
    out.center = {c.east_m, c.north_m, altitude_m};
    if (now.life == nullptr) {
        return out;
    }
    const ThermalLife& life = *now.life;
    const double height = std::max(0.0, altitude_m - life.base_alt_m);
    const double depth = std::max(100.0, out.top_alt_m - life.base_alt_m);
    out.center.x = life.east_m + c.lean * height * downwind_.x;
    out.center.y = life.north_m + c.lean * height * downwind_.y;
    out.radius_m = c.radius_m * thermal_radius_scale(height) * (0.75 + 0.25 * now.level);
    out.core_ms = life.core_ms * now.level * (0.55 + 0.45 * smoothstep(0.0, 120.0, height)) *
                  (1.0 - smoothstep(0.75 * depth, depth, height)) *
                  smoothstep(life.base_alt_m - 40.0, life.base_alt_m, altitude_m);
    out.base_alt_m = life.base_alt_m;
    return out;
}

ThermalInfo SyntheticSoaringWind::thermal_info(std::size_t index, SimTime t) const {
    ThermalInfo out;
    if (index >= columns_.size()) {
        return out;
    }
    const ThermalSource& c = columns_[index];
    const double top = c.base_alt_m + c.depth_m;
    // The base of the cloud is where the thermal starts to weaken.
    const double cloud_alt = c.base_alt_m + 0.9 * c.depth_m;
    out.top_alt_m = top;
    if (!has_plan_) {
        out.id = "generic-" + std::to_string(index + 1U);
        out.ground = {c.east_m, c.north_m, c.base_alt_m};
        out.strength_ms = thermal_section(index, c.base_alt_m + 150.0, t).core_ms;
        out.cloud_base = thermal_section(index, cloud_alt, t).center;
        out.cloud = smoothstep(0.4, 1.2, c.core_ms);
        return out;
    }
    const ScheduledThermal& th = planned_[index];
    out.id = th.source.id;
    out.main = th.source.main;
    out.observed = th.source.observed;
    out.flights = th.source.flights;
    out.pilots = th.source.pilots;
    const ScheduledThermal::Moment low = th.at(t);
    if (low.life != nullptr) {
        out.ground = {low.life->east_m, low.life->north_m, low.life->base_alt_m};
        out.strength_ms = low.level * low.life->core_ms;
    }
    const double rise_s = (cloud_alt - c.base_alt_m) / std::max(1.1, c.core_ms);
    const ScheduledThermal::Moment high = th.at(t - rise_s);
    out.cloud_base = thermal_section(index, cloud_alt, t).center;
    if (high.life != nullptr && high.life->cloud) {
        out.cloud = high.level * smoothstep(0.4, 1.2, high.life->core_ms);
    }
    return out;
}

double SyntheticSoaringWind::roll_phase(Vec2 xy, SimTime t) const {
    // Mean values only: a gusting speed multiplied by a growing time would make the rolls jump.
    return (2.0 * kPi / kRollWavelengthM) * (xy.x * downwind_.x + xy.y * downwind_.y) -
           0.55 * params_.speed_ms * t / 12.0;
}

SyntheticSoaringWind::Shelter SyntheticSoaringWind::shelter(Vec2 xy, double ground_m,
                                                            double speed_ms) const {
    Shelter out;
    out.line_m = out.top_m = ground_m;
    const double strength_scale =
        std::max(params_.turbulence_enabled ? clamp(params_.turbulence_scale, 0.0, 1.5) : 0.0,
                 params_.lee_rotor_enabled ? 1.0 : 0.0);
    const bool rotor = params_.rotors_allowed && strength_scale > 0.0 && speed_ms > kRotorMinWindMs;
    // The relief shelters from the wind even when there is no rotor.
    if (terrain_ == nullptr || (!rotor && !params_.surface_layer_enabled)) {
        return out;
    }
    constexpr std::array<double, 23> kProbeDists = {
        20.0,  45.0,  75.0,  110.0,  150.0,  195.0,  245.0,  300.0,  360.0,  430.0,  510.0, 600.0,
        700.0, 810.0, 930.0, 1060.0, 1210.0, 1380.0, 1570.0, 1790.0, 2040.0, 2330.0, 2650.0};
    std::array<double, kProbeDists.size()> height{};
    std::size_t count = 0;
    for (; count < kProbeDists.size(); ++count) {
        const double d = kProbeDists[count];
        const TerrainSample up = terrain_->sample({xy.x - d * downwind_.x, xy.y - d * downwind_.y});
        if (!up.in_bounds) {
            break;
        }
        height[count] = up.height_m;
    }
    double line = ground_m;
    for (std::size_t i = 0; i < count; ++i) {
        const double d = kProbeDists[i];
        double facing = 0.0;  // Slope just upwind of this point, over at least 55 m
        if (i + 2 < count) {
            facing =
                clamp((height[i] - height[i + 2]) / (kProbeDists[i + 2] - d), 0.0, kMaxFacingSlope);
        }
        const double overshoot =
            kOvershootShare * facing * kOvershootLengthM * (1.0 - std::exp(-d / kOvershootLengthM));
        const double rise = height[i] + overshoot - kShelterSlope * d - ground_m;
        if (rise <= line - ground_m) {
            continue;
        }
        // Slope just downwind of this point
        const double lee = i >= 2 ? (height[i] - height[i - 2]) / (d - kProbeDists[i - 2])
                                  : (height[i] - ground_m) / d;
        const double leaves =
            smoothstep(kAttachedTurn, kSeparatedTurn, facing + std::max(0.0, lee)) *
            (1.0 - smoothstep(kWakeFadeM, kWakeEndM, d));
        line = std::max(line, ground_m + leaves * rise);
    }
    const double depth = line - ground_m;
    out.line_m = line;
    out.cover = clamp((depth - 3.0) / 22.0, 0.0, 1.0);
    double mixing = kMixingShare * depth;
    if (mixing > kMixingLinearM) {
        constexpr double kRoom = kMixingMaxM - kMixingLinearM;
        mixing = kMixingLinearM + kRoom * (1.0 - std::exp(-(mixing - kMixingLinearM) / kRoom));
    }
    out.top_m = line + mixing + kMixingMinM;
    if (rotor) {
        // A light breeze behind a ridge is mild, a strong one is severe.
        const double wind = clamp(std::pow((speed_ms - kRotorMinWindMs) / 5.5, 1.3), 0.0, 1.4);
        out.strength = clamp(out.cover * wind * strength_scale, 0.0, 1.0);
    }
    return out;
}

LeeRotorSection SyntheticSoaringWind::lee_rotor(Vec2 xy, SimTime t) const {
    LeeRotorSection out;
    if (terrain_ == nullptr) {
        return out;
    }
    const TerrainSample here = terrain_->sample(xy);
    if (!here.in_bounds) {
        return out;
    }
    const Shelter s = shelter(xy, here.height_m, params_.speed_ms);
    out.intensity = s.strength;
    out.ground_m = here.height_m;
    out.top_m = s.top_m;
    out.phase_rad = roll_phase(xy, t);
    out.wavelength_m = kRollWavelengthM;
    out.downwind = downwind_;
    return out;
}

std::string SyntheticSoaringWind::description() const {
    if (!params_.turbulence_enabled && !params_.diurnal_scaling_enabled &&
        !params_.wind_coupled_thermal_lean && !params_.gusts_enabled && !has_plan_ &&
        params_.airmass_instability <= 0.0) {
        return "Soaring (synthetic ridge + thermal)";
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "Aerologie %.0f km/h %.0fdeg %02.0fh", params_.speed_ms * 3.6,
                  params_.from_deg, params_.time_of_day_hours);
    return std::string(buf);
}

SyntheticSoaringWind::EvaluatedField SyntheticSoaringWind::evaluate(Vec3 p, SimTime t) const {
    const SyntheticSoaringParams& k = params_;
    const bool enhanced = k.turbulence_enabled || k.diurnal_scaling_enabled ||
                          k.wind_coupled_thermal_lean || k.gusts_enabled ||
                          k.airmass_instability > 0.0 || k.surface_layer_enabled ||
                          k.lee_rotor_enabled || has_plan_;

    // P3 dynamic wind direction shifts & multi-harmonic gusts (strictly deterministic in t)
    double dir_shift_rad = 0.0;
    double gust_speed_ms = 0.0;
    if (k.gusts_enabled) {
        const double wg = (2.0 * kPi) / k.gust_cycle_s;
        const double dir_wave =
            0.62 * std::sin(wg * 0.41 * t + 0.7) + 0.38 * std::cos(wg * 0.19 * t + 1.9);
        dir_shift_rad = clamp(k.wind_direction_shift_deg, 0.0, 45.0) * (kPi / 180.0) * dir_wave;

        const double gust_wave = 0.55 * std::sin(wg * t) + 0.30 * std::sin(wg * 1.63 * t + 1.2) +
                                 0.22 * std::cos(wg * 0.41 * t - 0.8);
        const double gf = clamp(k.gust_factor, 0.0, 0.8);
        // Scale gusts subtly with both breeze speed and spatial position
        const double spatial = 0.80 + 0.20 * std::sin(0.011 * p.x - 0.008 * p.y + 0.35 * t);
        gust_speed_ms = k.speed_ms * gf * gust_wave * spatial;
    }

    const double cos_ds = std::cos(dir_shift_rad);
    const double sin_ds = std::sin(dir_shift_rad);
    const double east = downwind_.x * cos_ds - downwind_.y * sin_ds;
    const double north = downwind_.x * sin_ds + downwind_.y * cos_ds;

    const double diurnal =
        k.diurnal_scaling_enabled ? compute_diurnal_aerology_factor(k.time_of_day_hours) : 1.0;
    const double breeze_diurnal_mult = k.diurnal_scaling_enabled ? (0.65 + 0.35 * diurnal) : 1.0;
    const double raw_speed = k.speed_ms * breeze_diurnal_mult +
                             k.speed_variation_ms * std::sin(t * (2.0 * kPi / k.speed_cycle_s)) +
                             gust_speed_ms;
    const double speed = std::max(0.0, raw_speed);

    // Sample the approach slope over a long baseline rather than injecting
    // metre-scale DEM steps into the wing panel velocities.
    double ridge = 0.0;
    double exposure = 0.0;          // 1 on a slope facing the wind, where the gradient is thin
    double crest_prominence = 0.0;  // 1 near the top of a windward ridge or cliff
    TerrainSample here{};
    if (terrain_ != nullptr) {
        here = terrain_->sample({p.x, p.y});
        // Average a short footprint along the flow so a cliff cell does not
        // instantaneously redirect the full air mass. Keep legacy fields exact.
        auto ground = [&](double distance) {
            auto at = [&](double d) { return terrain_->sample({p.x + d * east, p.y + d * north}); };
            auto mid = at(distance);
            if (enhanced && mid.in_bounds) {
                const auto before = at(distance - 18.0);
                const auto after = at(distance + 18.0);
                if (before.in_bounds && after.in_bounds) {
                    mid.height_m = (before.height_m + 2.0 * mid.height_m + after.height_m) / 4.0;
                }
            }
            return mid;
        };
        const auto upwind = ground(-k.slope_upwind_m);
        const auto crest = ground(k.slope_downwind_m);
        if (upwind.in_bounds && crest.in_bounds) {
            const double slope =
                (crest.height_m - upwind.height_m) / (k.slope_upwind_m + k.slope_downwind_m);
            const double above = std::max(0.0, p.z - crest.height_m);
            const auto here_smooth = ground(0.0);
            const double approach =
                here_smooth.in_bounds ? (here_smooth.height_m - upwind.height_m) / k.slope_upwind_m
                                      : slope;
            // Right at a cliff lip or ridge crest, the plateau 20 m downwind should not dilute
            // the approach slope that just deflected the air upward; higher up it averages out.
            const double effective_slope =
                (k.surface_layer_enabled && slope > 0.0)
                    ? slope + std::max(0.0, approach - slope) * std::exp(-above / 40.0)
                    : slope;
            // The flow turns before the foot of a face. Average the rise ahead at two
            // scales, taking the stronger signal without adding the same slope twice.
            // Keep the local slope near the ground and the deep lee (ADR-0034).
            double lifting_slope = effective_slope;
            if (k.upstream_deflection && here_smooth.in_bounds && effective_slope > -0.10 &&
                speed > 2.5 && above > 15.0) {
                double ahead = 0.0;
                for (double distance : {100.0, 200.0}) {
                    const auto face = ground(distance);
                    if (face.in_bounds) {
                        ahead = std::max(ahead, (face.height_m - here_smooth.height_m) / distance);
                    }
                }
                const double attached = smoothstep(-0.10, 0.05, effective_slope);
                lifting_slope += attached * (0.85 * ahead - effective_slope) *
                                 (0.40 + 0.60 * smoothstep(0.23, 0.36, ahead)) *
                                 smoothstep(15.0, 55.0, above) * smoothstep(2.5, 4.5, speed);
            }
            exposure = smoothstep(0.04, 0.20, lifting_slope);
            // Undulations of a landing field are no slope lift.
            const double lift_slope = (k.surface_layer_enabled && lifting_slope > 0.0)
                                          ? lifting_slope * exposure
                                          : lifting_slope;
            ridge = speed * std::clamp(k.slope_gain * lift_slope, k.slope_min, k.slope_max) *
                    std::exp(-above / k.slope_decay_height_m);
            if (k.surface_layer_enabled && here_smooth.in_bounds && effective_slope > 0.0) {
                // Upper slopes and ridge crests compress the flow and hold a stronger dynamic
                // lift band close to the relief (estimate).
                const auto behind = ground(90.0);
                if (behind.in_bounds) {
                    const double after_slope = (behind.height_m - here_smooth.height_m) / 90.0;
                    const double convexity = approach - std::max(0.0, after_slope);
                    crest_prominence =
                        smoothstep(0.08, 0.40, convexity) * smoothstep(0.12, 0.35, approach);
                }
                const double crest_boost =
                    (0.45 + (k.upstream_deflection ? 0.10 * std::exp(-above / 30.0) : 0.0)) *
                        crest_prominence * std::exp(-above / 70.0) +
                    0.16 * smoothstep(0.22, 0.50, effective_slope) * std::exp(-above / 40.0);
                ridge = std::min(ridge * (1.0 + crest_boost), 0.92 * speed);
            }
        }
    }

    // Exact legacy P2 path when none of the P3 aerology/turbulence extensions are active.
    if (!enhanced) {
        const double height = std::max(0.0, p.z - k.thermal_reference_alt_m);
        const double drift = k.thermal_drift_ratio * height;
        const double dx = (p.x - k.thermal_center_enu_m.x - drift * east) / k.thermal_radius_m;
        const double dy = (p.y - k.thermal_center_enu_m.y - drift * north) / k.thermal_radius_m;
        const double pulse = k.thermal_mean_ms +
                             k.thermal_variation_ms * std::cos(t * (2.0 * kPi / k.thermal_cycle_s));
        const double thermal =
            pulse * std::exp(-dx * dx - dy * dy - height / k.thermal_decay_height_m);
        return EvaluatedField{{speed * east, speed * north, ridge + thermal}, TurbulenceSample{}};
    }

    const double agl_m = here.in_bounds ? p.z - here.height_m : 1e9;
    double gradient = 1.0;
    if (k.surface_layer_enabled && here.in_bounds) {
        gradient = 1.0 - (1.0 - surface_wind_factor(agl_m)) * (1.0 - kExposedThinning * exposure);
        // Flat ground damps vertical flow over 30 m AGL; steep windward slopes keep their
        // dynamic lift right down to a few metres above the relief (estimate).
        const double flat_lift_ramp = 0.3 + 0.7 * smoothstep(0.0, 30.0, agl_m);
        const double slope_lift_ramp = 0.70 + 0.30 * smoothstep(0.0, 6.0, agl_m);
        ridge *= flat_lift_ramp + (slope_lift_ramp - flat_lift_ramp) * exposure;
    }
    // Behind the relief the wind is weaker, and a slope there gives no lift.
    Shelter lee{};
    double z_norm = 0.0;
    double shade = 0.0;
    if (here.in_bounds && agl_m > -5.0) {
        lee = shelter({p.x, p.y}, here.height_m, speed);
        if (lee.cover > 0.0 && p.z < lee.top_m) {
            z_norm =
                clamp((p.z - here.height_m) / std::max(20.0, lee.top_m - here.height_m), 0.0, 1.0);
            shade = 1.0 - smoothstep(0.65, 1.0, z_norm);
        }
    }
    if (k.surface_layer_enabled) {
        const double sheltered = lee.cover * shade;
        gradient *= 1.0 - kShelterSlowdown * (1.0 - 0.5 * z_norm) * sheltered;
        if (ridge > 0.0) {
            ridge *= 1.0 - kShelteredLiftLoss * sheltered;
        }
    }
    Vec3 total_vel{speed * gradient * east, speed * gradient * north, ridge};
    // Eddies travel with the mean wind: see roll_phase.
    const double mean_east = k.speed_ms * downwind_.x;
    const double mean_north = k.speed_ms * downwind_.y;
    TurbulenceSample best_turb{};
    const double turb_mult = k.turbulence_enabled ? clamp(k.turbulence_scale, 0.0, 1.5) : 0.0;

    auto update_turb = [&](double intensity, double shear_ms, TurbulenceZone zone) {
        intensity = clamp(intensity, 0.0, 1.0);
        if (intensity > best_turb.intensity) {
            best_turb.intensity = intensity;
            best_turb.shear_ms = shear_ms;
            best_turb.zone = (intensity > 0.05) ? zone : TurbulenceZone::None;
        }
    };

    // 1. Multi-thermal constellation driven by airmass instability & diurnal insolation.
    // Thermals lean downwind with the breeze, carry a sinking ring + edge shear, and shed
    // a turbulent lee wake downwind when the breeze blows across them.
    const double instab = clamp(k.airmass_instability, 0.0, 1.0);
    const double base_core_w =
        (k.thermal_mean_ms > 0.0) ? k.thermal_mean_ms : (6.8 * instab * diurnal);
    const double eff_core_w = (k.thermal_mean_ms > 0.0 && k.airmass_instability > 0.0)
                                  ? (k.thermal_mean_ms * (0.4 + 1.4 * instab) * diurnal)
                                  : (base_core_w * (k.thermal_mean_ms > 0.0 ? diurnal : 1.0));

    const auto triggers = thermal_triggers(k);

    const bool allow_thermals = (eff_core_w > 0.05) || !columns_.empty();
    if (has_plan_ ? !columns_.empty() : allow_thermals) {
        std::size_t column = 0;
        const std::size_t count = has_plan_ ? columns_.size() : triggers.size();
        for (std::size_t idx = 0; idx < count; ++idx) {
            const auto& tr = triggers[std::min(idx, triggers.size() - 1U)];
            // Trigger 0 always obeys thermal_mean_ms if explicitly set; extra triggers require
            // instability.
            if (!has_plan_ && idx > 0 && instab < tr.min_instability) {
                continue;
            }
            if (!has_plan_ && idx == 0 && k.thermal_mean_ms <= 0.0 && instab < 0.15) {
                continue;
            }

            // Two models share the edge and wake turbulence below: a legacy cycling core and the
            // convective columns of ADR-0017.
            double pulse = 0.0;      // Core updraft here and now
            double alt_decay = 1.0;  // Already part of the column's core speed
            double radius_m = tr.radius_m;
            double cx = 0.0;
            double cy = 0.0;
            if (!columns_.empty()) {
                if (column >= columns_.size()) {
                    break;
                }
                if (has_plan_) {
                    // Sites with a far area have thermals many kilometres apart. Skip those whose
                    // widest ring, lean and shift cannot reach this point.
                    const ThermalSource& far = columns_[column];
                    const double reach = 3.8 * 1.65 * far.radius_m +
                                         far.lean * std::max(0.0, p.z - far.base_alt_m + 200.0) +
                                         kMaxSourceShiftM;
                    const double fe = p.x - far.east_m;
                    const double fn = p.y - far.north_m;
                    if (fe * fe + fn * fn > reach * reach) {
                        ++column;
                        continue;
                    }
                }
                const ThermalSection sec = thermal_section(column++, p.z, t);
                pulse = sec.core_ms;
                radius_m = sec.radius_m;
                cx = sec.center.x;
                cy = sec.center.y;
            } else {
                const double var_amp = (k.thermal_variation_ms > 0.0)
                                           ? (k.thermal_variation_ms * diurnal)
                                           : (0.15 * eff_core_w);
                pulse = std::max(
                    0.0, eff_core_w * tr.strength_mult +
                             var_amp * std::cos(t * (2.0 * kPi / tr.cycle_s) + tr.phase_rad));
                const double height = std::max(0.0, p.z - tr.ref_alt_m);
                alt_decay = std::exp(-height / k.thermal_decay_height_m);
                const double drift_ratio =
                    k.wind_coupled_thermal_lean
                        ? clamp(k.speed_ms / std::max(1.1, eff_core_w * tr.strength_mult), 0.0, 2.2)
                        : k.thermal_drift_ratio;
                const double drift = drift_ratio * height;
                // Gentle deterministic horizontal wandering so thermals feel organic in flight
                const double wander_w = (2.0 * kPi) / tr.cycle_s;
                cx = tr.east_m + drift * downwind_.x +
                     (k.gusts_enabled ? 18.0 * std::sin(wander_w * 0.53 * t + tr.phase_rad) : 0.0);
                cy = tr.north_m + drift * downwind_.y +
                     (k.gusts_enabled ? 16.0 * std::cos(wander_w * 0.37 * t + tr.phase_rad * 1.3)
                                      : 0.0);
            }
            if (pulse < 0.05 || alt_decay < 0.02) {
                continue;
            }

            // P3 surface-layer ramp: thermals build smoothly over the first ~35 m AGL.
            const double surface_ramp =
                here.in_bounds ? clamp(agl_m / 35.0, k.surface_layer_enabled ? 0.0 : 0.15, 1.0)
                               : 1.0;

            const double rx_m = p.x - cx;
            const double ry_m = p.y - cy;
            const double r_norm = std::hypot(rx_m, ry_m) / radius_m;

            if (r_norm < 3.8) {
                // Core updraft + compensating sinking ring around r ~ 1.45 R
                const double core_env = std::exp(-r_norm * r_norm);
                const double ring = std::exp(-std::pow((r_norm - 1.45) / 0.48, 2.0));
                const double sink_share = has_plan_              ? sink_share_
                                          : k.turbulence_enabled ? 0.28
                                          : columns_.empty()     ? 0.0
                                                                 : 0.12;
                const double sink_ring = sink_share * ring;
                total_vel.z += pulse * (core_env - sink_ring) * alt_decay * surface_ramp;
                if (!columns_.empty()) {
                    // The rising air drifts along the lean of the column, slower than the wind.
                    const ThermalSource& c = columns_[column - 1];
                    const double drift_ms = c.lean * c.core_ms;
                    const double held = core_env * surface_ramp *
                                        clamp(1.0 - drift_ms / std::max(0.1, k.speed_ms), 0.0, 1.0);
                    total_vel.x -= held * speed * gradient * east;
                    total_vel.y -= held * speed * gradient * north;
                }

                if (turb_mult > 0.0) {
                    // 1a. Thermal edge shear annulus (r ~ 0.65..1.45 R): rocks & pitches the wing
                    const double edge_env = std::exp(-std::pow((r_norm - 1.0) / 0.34, 2.0));
                    const double edge_intensity =
                        edge_env * clamp(pulse / 2.6, 0.0, 1.0) * alt_decay * turb_mult;
                    if (edge_intensity > 0.03) {
                        const double shear_amp = 0.9 * edge_intensity;
                        const Vec3 eddy =
                            deterministic_eddy_3d(p, t, mean_east, mean_north, 28.0,
                                                  1.37 + 0.91 * static_cast<double>(idx));
                        total_vel.x += eddy.x * shear_amp * 0.75;
                        total_vel.y += eddy.y * shear_amp * 0.75;
                        total_vel.z += eddy.z * shear_amp * 1.15;
                        update_turb(edge_intensity * 0.72, shear_amp, TurbulenceZone::ThermalShear);
                    }

                    // 1b. Lee of thermal wake ("sous le vent d'un thermique")
                    if (speed > 1.2) {
                        const double along = (rx_m * east + ry_m * north) / radius_m;
                        const double across = (-rx_m * north + ry_m * east) / radius_m;
                        if (along > 0.5 && along < 3.8 && std::abs(across) < 1.8) {
                            const double lee_env = std::exp(-std::pow((along - 1.85) / 0.90, 2.0) -
                                                            std::pow(across / 0.85, 2.0));
                            const double wind_fac = clamp((speed - 1.0) / 5.5, 0.0, 1.15);
                            const double lee_intensity = lee_env * wind_fac *
                                                         clamp(pulse / 2.2, 0.0, 1.15) * alt_decay *
                                                         turb_mult;
                            if (lee_intensity > 0.03) {
                                const double lee_amp = 2.65 * lee_intensity;
                                const Vec3 eddy = deterministic_eddy_3d(
                                    p, t, mean_east * 0.65, mean_north * 0.65, 11.5,
                                    4.13 + 1.19 * static_cast<double>(idx));
                                total_vel.x += eddy.x * lee_amp * 0.90;
                                total_vel.y += eddy.y * lee_amp * 0.90;
                                total_vel.z += eddy.z * lee_amp * 1.25 - 0.65 * lee_intensity;
                                update_turb(lee_intensity * 0.88, lee_amp,
                                            TurbulenceZone::ThermalLee);
                            }
                        }
                    }
                }
            }
        }
    }

    // 1c. Small convective bubbles ("petites bulles / mini thermiques", estimate):
    // short-lived rising puffs detached from sun-warmed ground, stronger on slopes and crests.
    if (k.surface_layer_enabled && here.in_bounds && (has_plan_ || allow_thermals)) {
        const double conv_instab =
            has_plan_ ? (k.airmass_instability > 0.0 ? 0.45 + 0.75 * instab : 0.75) : instab;
        // Calm learning air (no turbulence or gusts) keeps bubbles gentler than a lively day.
        const double air_life = (k.turbulence_enabled || k.gusts_enabled) ? 1.0 : 0.45;
        const double convective_scale = clamp(conv_instab * diurnal * air_life, 0.0, 1.2);
        const double bubble_w = mini_thermal_bubbles(p, agl_m, t, downwind_, speed, exposure,
                                                     crest_prominence, convective_scale) *
                                (1.0 - kTornThermalLoss * lee.strength);
        total_vel.z += bubble_w;
    }

    // 2. Terrain lee-side rotors ("rouleaux de turbulence derrière un relief")
    if (lee.strength > 0.04 && shade > 0.0) {
        const double deep = smoothstep(kDeepFromM, kDeepToM, lee.line_m - p.z);
        const double rotor_intensity =
            lee.strength * shade * clamp(agl_m / 12.0, 0.25, 1.0) * (1.0 - kDeepCalm * deep);
        if (rotor_intensity > 0.02) {
            // Rolls across the wind that all turn the same way: the top runs downwind, the
            // downwind side sinks and the flow near the ground runs back to the ridge.
            const double phase = roll_phase({p.x, p.y}, t);
            const double roll_horiz = -std::cos(kPi * z_norm) * (0.5 + 0.5 * std::cos(phase));
            const double roll_vert = -std::sin(kPi * z_norm) * std::sin(phase);

            // With the surface layer, the shelter above already slows the mean wind.
            const double slowed =
                k.surface_layer_enabled ? 0.0 : -kShelterSlowdown * (1.0 - 0.5 * z_norm);
            const double along = speed * rotor_intensity * (slowed + 0.75 * roll_horiz);
            total_vel.x += along * east;
            total_vel.y += along * north;
            total_vel.z += (0.45 * speed * roll_vert - 0.85) * rotor_intensity;

            // Gusts with an 11 m base wavelength hit the two half-wings differently.
            const double gust_amp = (1.6 + 0.36 * speed) * rotor_intensity;
            const Vec3 eddy =
                deterministic_eddy_3d(p, t, mean_east * 0.45, mean_north * 0.45, 11.0, 7.23);
            total_vel.x += eddy.x * gust_amp;
            total_vel.y += eddy.y * gust_amp;
            total_vel.z += eddy.z * gust_amp * 1.25;

            update_turb(rotor_intensity, gust_amp, TurbulenceZone::TerrainRotor);
        }
    }

    // 3. P3 background convective/mechanical eddies (Dryden-like estimate) so the air mass is
    // alive everywhere when turbulence is enabled, not only inside thermals or lee rotors.
    if (turb_mult > 0.0) {
        const double bg_amp = (0.06 + 0.025 * speed + 0.18 * instab * diurnal) * turb_mult;
        const Vec3 bg_eddy =
            deterministic_eddy_3d(p, t, mean_east * 0.85, mean_north * 0.85, 29.0, 2.71);
        total_vel.x += bg_eddy.x * bg_amp * 0.85;
        total_vel.y += bg_eddy.y * bg_amp * 0.85;
        total_vel.z += bg_eddy.z * bg_amp;
    }

    return EvaluatedField{total_vel, best_turb};
}

Vec3 SyntheticSoaringWind::sample(Vec3 p, SimTime t) const {
    return evaluate(p, t).velocity;
}

TurbulenceSample SyntheticSoaringWind::sample_turbulence(Vec3 p, SimTime t) const {
    return evaluate(p, t).turbulence;
}

Vec3 SyntheticRidgeWind::sample(Vec3 position, SimTime t) const {
    (void)t;
    if (terrain_ == nullptr) {
        return base_velocity_;
    }
    const TerrainSample ts = terrain_->sample({position.x, position.y});
    const double agl = std::max(0.5, position.z - ts.height_m);

    // Smooth boundary-layer shear near the ground (reaches 1.0 at 10 m AGL)
    const double shear = std::min(1.0, std::pow(agl / 10.0, 0.14));
    const Vec3 horiz = base_velocity_ * shear;

    // Terrain-induced vertical velocity: w_surface = dot(horiz, grad_h)
    // Since normal n is proportional to (-dh/dx, -dh/dy, 1), grad_h = (-nx/nz, -ny/nz).
    const double nz = std::max(0.15, ts.normal.z);
    const double w_surface = -(horiz.x * ts.normal.x + horiz.y * ts.normal.y) / nz;

    const double decay = std::exp(-agl / std::max(1.0, decay_height_m_));
    const double factor = (w_surface >= 0.0) ? lift_gain_ : (0.5 * lift_gain_);
    const double w = w_surface * factor * decay;

    return Vec3{horiz.x, horiz.y, w};
}

}  // namespace windsim
