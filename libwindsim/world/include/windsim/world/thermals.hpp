#pragma once

#include "windsim/world/terrain.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace windsim {

// Thermals of a site and how they live during a flight (P3T, ADR-0020). Every value is an estimate.

// Which thermals exist and when.
enum class ThermalPredictability : std::uint8_t {
    Steady = 0,   // The main ones, always on, same place and strength
    Living = 1,   // They grow and fade, with a few secondary ones
    Erratic = 2,  // Short lives, quiet spells, extra triggers, some without a cloud
    Random = 3,   // Drawn for the day from the statistics of the site
};

// How strong the climbs, the sink and the rough air are.
enum class AirIntensity : std::uint8_t { Light = 0, Normal = 1, Strong = 2 };

[[nodiscard]] ThermalPredictability parse_predictability(std::string_view name);
[[nodiscard]] AirIntensity parse_intensity(std::string_view name);

// Clockwise range of directions the wind comes from. {0, 360} accepts every wind.
struct WindSector {
    double from_deg = 0.0;
    double to_deg = 360.0;
};

// One place where thermals start, from sites/<id>/thermal/thermals.json.
struct ThermalSiteSource {
    std::string id;
    double east_m = 0.0;
    double north_m = 0.0;
    double ground_m = 0.0;         // Used where the session has no terrain
    double radius_m = 80.0;        // Gaussian radius of the core about 350 m above the source
    double strength_p50_ms = 2.5;  // Median and strong updraft on the axis
    double strength_p90_ms = 3.5;
    double top_alt_m = 1400.0;
    double hour_from = 11.0;  // Local solar time
    double hour_to = 18.0;
    std::vector<int> months;               // Empty: all year
    std::vector<WindSector> wind_sectors;  // Empty: every wind
    double share = 0.7;                    // [0, 1] how often it works in its own conditions
    bool main = true;
    bool observed = false;  // Derived from flights, not from the terrain alone
    std::uint32_t flights = 0;
    std::uint32_t pilots = 0;
};

struct ThermalMap {
    std::string site_id;
    std::vector<ThermalSiteSource> sources;

    // Throws std::runtime_error with the field name on invalid input.
    [[nodiscard]] static ThermalMap from_json(std::string_view json_text);
    [[nodiscard]] static ThermalMap load_file(const std::filesystem::path& path);
};

struct ThermalPlan {
    std::vector<ThermalSiteSource> sources;
    ThermalPredictability predictability = ThermalPredictability::Steady;
    AirIntensity intensity = AirIntensity::Normal;
    int month = 6;
    std::uint64_t seed = 0;
};

struct ThermalDay {
    double from_deg = 180.0;
    double speed_ms = 0.0;
    double hour = 14.0;
    double strength_scale = 1.0;  // Season, hour and stability of the air. Not used when steady
};

// One thermal rising from a source, from its birth to its end.
struct ThermalLife {
    double start_s = 0.0;  // Within its time slot
    double life_s = 1.0;
    double core_ms = 0.0;
    double east_m = 0.0;
    double north_m = 0.0;
    double base_alt_m = 0.0;
    bool cloud = true;
};

// The lives of one source. Everything is decided when the wind is created, so a sample depends
// only on position and time.
struct ScheduledThermal {
    ThermalSiteSource source;
    double base_alt_m = 0.0;
    double core_ms = 0.0;  // Typical core
    double slot_s = 0.0;   // 0: steady
    double phase_s = 0.0;  // How far into its first slot the source is at the start
    std::vector<ThermalLife> lives;

    struct Moment {
        const ThermalLife* life = nullptr;
        double level = 0.0;  // [0, 1], 0 at the start and end of every slot
    };
    [[nodiscard]] Moment at(double time_s) const noexcept;
};

[[nodiscard]] std::vector<ScheduledThermal> schedule_thermals(const ThermalPlan& plan,
                                                              const ThermalDay& day,
                                                              const TerrainProvider* terrain);

// How well a source suits the conditions, [0, 1].
[[nodiscard]] double thermal_activity(const ThermalSiteSource& source, int month,
                                      const ThermalDay& day) noexcept;

}  // namespace windsim
