#pragma once

#include "windsim/core/math.hpp"
#include "windsim/core/types.hpp"
#include "windsim/core/world_query.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/thermals.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace windsim {

// Share of the free wind left at a height above open ground: a log profile with extra shelter below
// 20 m, 1 above 50 m (estimate, ADR-0017).
[[nodiscard]] double surface_wind_factor(double agl_m) noexcept;

// Horizontal section of one thermal column (estimate, ADR-0017).
struct ThermalSection {
    Vec3 center{};          // World ENU, z = requested altitude
    double radius_m = 0.0;  // Gaussian radius (1/e of the core updraft)
    double core_ms = 0.0;   // Updraft on the axis
    double base_alt_m = 0.0;
    double top_alt_m = 0.0;
};

// One thermal right now, for display. Fields that live only in a site thermal file stay empty for
// the generic columns.
struct ThermalInfo {
    std::string id;
    Vec3 ground{};  // Where the current thermal leaves the ground
    double top_alt_m = 0.0;
    double strength_ms = 0.0;  // Core of the current life just above its source, 0 when quiet
    double cloud = 0.0;        // [0, 1] cumulus above it. It lags the thermal
    Vec3 cloud_base{};
    bool main = true;
    bool observed = false;
    std::uint32_t flights = 0;
    std::uint32_t pilots = 0;
};

// Terrain rotor above one ground point (estimate, ADR-0017). Rolls lie across the wind, one every
// wavelength_m; their axes are where phase_rad is a multiple of 2 pi.
struct LeeRotorSection {
    double intensity = 0.0;  // [0, 1] at half height
    double ground_m = 0.0;
    double top_m = 0.0;
    double phase_rad = 0.0;
    double wavelength_m = 0.0;
    Vec3 downwind{};  // Unit horizontal
};

// WindField interface (task C3).
// Returns the velocity of the air in world ENU frame (m/s).
class WindField {
public:
    virtual ~WindField() = default;

    [[nodiscard]] virtual Vec3 sample(Vec3 position, SimTime t) const = 0;
    [[nodiscard]] virtual TurbulenceSample sample_turbulence(Vec3 position, SimTime t) const {
        (void)position;
        (void)t;
        return TurbulenceSample{};
    }
    [[nodiscard]] virtual bool is_synthetic() const noexcept { return false; }
    [[nodiscard]] virtual std::string description() const = 0;
    // Structure of the field for display. Fields without thermals or rotors keep the defaults.
    [[nodiscard]] virtual std::size_t thermal_count() const noexcept { return 0; }
    [[nodiscard]] virtual ThermalSection thermal_section(std::size_t index, double altitude_m,
                                                         SimTime t) const;
    [[nodiscard]] virtual ThermalInfo thermal_info(std::size_t index, SimTime t) const;
    [[nodiscard]] virtual LeeRotorSection lee_rotor(Vec2 xy, SimTime t) const;
};

// Constant uniform wind in world ENU frame.
class UniformWind final : public WindField {
public:
    explicit UniformWind(Vec3 air_velocity_enu) noexcept : velocity_(air_velocity_enu) {}

    static UniformWind from_meteorological(double from_deg, double speed_ms) noexcept {
        return UniformWind(wind_from_deg_to_velocity(from_deg, speed_ms));
    }

    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override {
        (void)position;
        (void)t;
        return velocity_;
    }

    [[nodiscard]] bool is_synthetic() const noexcept override { return true; }
    [[nodiscard]] std::string description() const override { return "uniform"; }

private:
    Vec3 velocity_{};
};

// Adds the wind gradient of the lowest 50 m to a field that has none, and fades its vertical part
// near the ground (ADR-0017).
class SurfaceLayerWind final : public WindField {
public:
    SurfaceLayerWind(std::shared_ptr<const WindField> free_wind, const TerrainProvider* terrain)
        : free_wind_(std::move(free_wind)), terrain_(terrain) {}

    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override;
    [[nodiscard]] TurbulenceSample sample_turbulence(Vec3 position, SimTime t) const override {
        return free_wind_->sample_turbulence(position, t);
    }
    [[nodiscard]] bool is_synthetic() const noexcept override { return true; }
    [[nodiscard]] std::string description() const override { return free_wind_->description(); }

private:
    std::shared_ptr<const WindField> free_wind_;
    const TerrainProvider* terrain_ = nullptr;
};

// Terrain-following 3D gridded wind field (.wsgrid v0, §5.6, task C3).
class GriddedWind final : public WindField {
public:
    struct GridMetadata {
        std::string case_id;
        std::string generator;
        double origin_x_m = 0.0;
        double origin_y_m = 0.0;
        double dx_m = 25.0;
        double dy_m = 25.0;
        std::uint32_t nx = 0;
        std::uint32_t ny = 0;
        std::vector<double> agl_layers_m;  // Strictly ascending heights above ground
    };

    GriddedWind(GridMetadata meta, std::vector<float> uvw_data, const TerrainProvider* terrain);

    // Load from JSON sidecar + binary .wsgrid file.
    [[nodiscard]] static GriddedWind load_wsgrid(const std::filesystem::path& sidecar_json_path,
                                                 const std::filesystem::path& binary_wsgrid_path,
                                                 const TerrainProvider* terrain);

    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override;
    [[nodiscard]] bool is_synthetic() const noexcept override;
    [[nodiscard]] std::string description() const override { return meta_.generator; }
    [[nodiscard]] const GridMetadata& metadata() const noexcept { return meta_; }

private:
    [[nodiscard]] Vec3 node_velocity(std::uint32_t ix, std::uint32_t iy,
                                     std::uint32_t iz) const noexcept;

    GridMetadata meta_;
    std::vector<float> uvw_data_;  // Layout: ((iz * ny + iy) * nx + ix) * 3 + {0,1,2}
    const TerrainProvider* terrain_ = nullptr;
};

// Solved wind fields for several directions, blended into a seamless one (P3-A1). Between two cases
// the weights keep a uniform wind exact in speed and direction. The speed scales linearly.
class DirectionalWind final : public WindField {
public:
    struct Case {
        double from_deg = 0.0;
        double speed_ms = 1.0;
        std::shared_ptr<const WindField> field;
    };
    struct Settings {
        double from_deg = 180.0;
        double speed_ms = 5.0;
        double direction_swing_deg = 0.0;  // The direction swings by this much to each side
        double direction_cycle_s = 600.0;
        double speed_swing_ms = 0.0;
        double speed_cycle_s = 240.0;
    };

    DirectionalWind(std::vector<Case> cases, const Settings& settings);
    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override;
    [[nodiscard]] bool is_synthetic() const noexcept override { return false; }
    [[nodiscard]] std::string description() const override;
    [[nodiscard]] double direction_deg(SimTime t) const noexcept;
    [[nodiscard]] double speed_ms(SimTime t) const noexcept;

private:
    std::vector<Case> cases_;  // Ascending direction in [0, 360)
    Settings settings_;
};

// Synthetic training field: a slowly varying breeze, slope lift from a terrain
// gradient, cycling thermals (tilted by breeze with edge shear & lee wakes),
// and terrain lee-side rotors behind ridges (ADR-0011 + P3 aerology/turbulence).
// Every value is a pedagogical/training estimate, not measured weather.
struct SyntheticSoaringParams {
    double from_deg = 180.0;               // Meteorological direction the breeze blows from
    double speed_ms = 0.0;                 // Mean breeze speed (at peak diurnal if diurnal enabled)
    double speed_variation_ms = 0.0;       // Sinusoidal amplitude around the mean
    double speed_cycle_s = 60.0;           // Period of the breeze variation
    double slope_upwind_m = 100.0;         // Terrain sample distance upwind of the glider
    double slope_downwind_m = 20.0;        // Terrain sample distance downwind (crest side)
    bool upstream_deflection = false;      // Rising terrain ahead deflects the flow before the face
    double slope_gain = 2.5;               // Vertical wind per unit slope and breeze speed
    double slope_min = -0.15;              // Clamp on gain * slope (lee sink)
    double slope_max = 0.7;                // Clamp on gain * slope (windward lift)
    double slope_decay_height_m = 160.0;   // e-folding height above the crest sample
    Vec3 thermal_center_enu_m{};           // x, y of primary thermal core at reference altitude
    double thermal_reference_alt_m = 0.0;  // Above this altitude the core drifts and weakens
    double thermal_radius_m = 68.0;        // Gaussian radius of the primary core
    double thermal_mean_ms = 0.0;          // Mean core updraft (legacy mode when instability == 0)
    double thermal_variation_ms = 0.0;     // Cosine amplitude of the core updraft
    double thermal_cycle_s = 70.0;         // Period of the thermal cycle
    double thermal_drift_ratio = 0.5;      // Horizontal drift downwind per metre of height
    double thermal_decay_height_m = 350.0;  // e-folding height above the reference altitude

    // Pedagogical aerology & turbulence parameters (all opt-in; legacy defaults preserve P2 tests)
    double airmass_instability = 0.0;  // [0, 1] 0=stable/legacy, 1=very unstable (multi-thermal)
    double time_of_day_hours = 14.0;   // [6, 21] Local solar time driving diurnal activity
    bool diurnal_scaling_enabled = false;    // Scale thermals & breeze by time-of-day curve
    bool wind_coupled_thermal_lean = false;  // Tilt thermals dynamically by V_breeze / W_core
    bool turbulence_enabled = false;  // Enable thermal edge shear, thermal lee, terrain rotors
    double turbulence_scale = 1.0;    // Multiplier on turbulence amplitude [0, 1.5]
    bool gusts_enabled = false;       // Enable dynamic multi-harmonic gusts & wind direction shifts
    double gust_factor = 0.28;        // Gust amplitude fraction of mean breeze [0, 0.8] (estimate)
    double wind_direction_shift_deg = 12.0;  // Max wind heading shift deg (estimate)
    double gust_cycle_s = 19.0;              // Primary gust period in seconds (estimate)
    bool surface_layer_enabled =
        false;                       // Wind gradient and no slope lift on flat ground (ADR-0017)
    bool lee_rotor_enabled = false;  // Terrain rotors even with turbulence_enabled off
    bool rotors_allowed = true;      // False: no terrain rotors whatever the other switches say
};

// Sets gusts, turbulence and rotors for one level of difficulty (P3T-C2, estimates).
void apply_air_intensity(AirIntensity intensity, SyntheticSoaringParams& params) noexcept;

// Slope lift fitted on the WindNinja winds of La Romaniere and Annecy, instead of the generous one
// of the scenarios (ADR-0034, estimate): weaker near the slope, and it reaches higher.
void apply_realistic_slope_lift(SyntheticSoaringParams& params) noexcept;

// The user-placed thermal and the generic ones of the synthetic wind, as the sources of a site
// without a thermal file.
[[nodiscard]] std::vector<ThermalSiteSource> generic_thermal_sources(
    const SyntheticSoaringParams& params);

// Smooth diurnal insolation / convective activity curve in [0.05, 1.0], peaking near 14:15.
[[nodiscard]] double compute_diurnal_aerology_factor(double time_of_day_hours) noexcept;

class SyntheticSoaringWind final : public WindField {
public:
    // With a plan, the thermals of the site replace the user-placed and generic ones.
    SyntheticSoaringWind(const SyntheticSoaringParams& params, const TerrainProvider* terrain,
                         const ThermalPlan* plan = nullptr);
    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override;
    [[nodiscard]] TurbulenceSample sample_turbulence(Vec3 position, SimTime t) const override;
    [[nodiscard]] bool is_synthetic() const noexcept override { return true; }
    [[nodiscard]] std::string description() const override;
    [[nodiscard]] const SyntheticSoaringParams& params() const noexcept { return params_; }
    [[nodiscard]] std::size_t thermal_count() const noexcept override;
    [[nodiscard]] ThermalSection thermal_section(std::size_t index, double altitude_m,
                                                 SimTime t) const override;
    [[nodiscard]] ThermalInfo thermal_info(std::size_t index, SimTime t) const override;
    [[nodiscard]] LeeRotorSection lee_rotor(Vec2 xy, SimTime t) const override;

private:
    struct ThermalSource {
        double east_m = 0.0;
        double north_m = 0.0;
        double base_alt_m = 0.0;
        double radius_m = 0.0;
        double core_ms = 0.0;  // Peak updraft
        double lean = 0.0;     // Downwind drift per metre of height
        double cycle_s = 1.0;
        double phase_rad = 0.0;
        double depth_m = 0.0;  // From the ground to the top
    };
    struct Shelter {
        double line_m = 0.0;    // Altitude under which the relief shelters this place
        double top_m = 0.0;     // The same with the layer it stirs above
        double cover = 0.0;     // [0, 1] how sheltered the ground is, whatever the wind
        double strength = 0.0;  // [0, 1] before the vertical envelope
    };
    struct EvaluatedField {
        Vec3 velocity{};
        TurbulenceSample turbulence{};
    };

    [[nodiscard]] EvaluatedField evaluate(Vec3 position, SimTime t) const;
    [[nodiscard]] Shelter shelter(Vec2 xy, double ground_m, double speed_ms) const;
    [[nodiscard]] double roll_phase(Vec2 xy, SimTime t) const;

    [[nodiscard]] ThermalSection scheduled_section(std::size_t index, double altitude_m,
                                                   SimTime t) const;

    std::vector<ThermalSource> columns_;     // Convective columns (wind-coupled mode or plan)
    std::vector<ScheduledThermal> planned_;  // Same order as columns_ when has_plan_
    bool has_plan_ = false;
    double sink_share_ = 0.12;  // Ring of sinking air around a planned thermal
    SyntheticSoaringParams params_;
    Vec3 downwind_{};  // Unit horizontal vector the breeze blows toward
    const TerrainProvider* terrain_ = nullptr;
};

// Analytic synthetic ridge wind field explicitly labelled "synthetic" (task C3, F5).
// Uses terrain slope and height above ground to produce ridge lift on the windward slope
// and gentle lee sink, with boundary-layer shear near the ground.
class SyntheticRidgeWind final : public WindField {
public:
    SyntheticRidgeWind(double from_deg, double base_speed_ms, const TerrainProvider* terrain,
                       double lift_gain = 0.85, double decay_height_m = 250.0) noexcept
        : base_velocity_(wind_from_deg_to_velocity(from_deg, base_speed_ms)),
          terrain_(terrain),
          lift_gain_(lift_gain),
          decay_height_m_(decay_height_m) {}

    [[nodiscard]] Vec3 sample(Vec3 position, SimTime t) const override;
    [[nodiscard]] bool is_synthetic() const noexcept override { return true; }
    [[nodiscard]] std::string description() const override { return "synthetic-ridge"; }

private:
    Vec3 base_velocity_{};
    const TerrainProvider* terrain_ = nullptr;
    double lift_gain_ = 0.85;
    double decay_height_m_ = 250.0;
};

}  // namespace windsim
