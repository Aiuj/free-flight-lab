#include "windsim/world/thermals.hpp"

#include "windsim/core/json_mini.hpp"
#include "windsim/core/math.hpp"
#include "windsim/core/rng.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace windsim {

namespace {

constexpr std::uint64_t kDayStream = 0x7E000000ULL;
constexpr std::uint64_t kLifeStream = 0x7E100000ULL;
constexpr std::uint64_t kExtraStream = 0x7E200000ULL;
constexpr double kHorizonS = 6.0 * 3600.0;  // The lives repeat after this time
constexpr int kExtraTriggers = 4;
constexpr int kMaxSecondary = 3;

double ramp(double lo, double hi, double x) noexcept {
    const double f = clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return f * f * (3.0 - 2.0 * f);
}

double wrap_deg(double deg) noexcept {
    const double d = std::fmod(deg, 360.0);
    return d < 0.0 ? d + 360.0 : d;
}

double climb_scale(AirIntensity intensity) noexcept {
    switch (intensity) {
        case AirIntensity::Light:
            return 0.85;
        case AirIntensity::Strong:
            return 1.3;
        case AirIntensity::Normal:
        default:
            return 1.0;
    }
}

double required_number(const JsonValue& obj, const char* key, const std::string& where) {
    const auto* f = obj.find(key);
    if (f == nullptr || !f->is_number() || !std::isfinite(f->as_number())) {
        throw std::runtime_error("Thermal file: " + where + " needs a number '" + key + "'");
    }
    return f->as_number();
}

// How one kind of source lives (estimates).
struct LifeStyle {
    double slot_min_s;
    double slot_max_s;
    double share_min;  // Life as a share of the slot
    double share_max;
    double core_min;  // Strength of one life relative to the source
    double core_max;
    double shift_m;
    double happens;  // Probability that the slot has a life at all
    double cloud;
};
constexpr LifeStyle kLivingMain{420.0, 1010.0, 0.74, 0.88, 0.85, 1.15, 30.0, 1.0, 1.0};
constexpr LifeStyle kLivingSecondary{720.0, 1400.0, 0.43, 0.60, 0.75, 1.10, 40.0, 1.0, 1.0};
constexpr LifeStyle kErratic{400.0, 800.0, 0.35, 0.60, 0.60, 1.50, 90.0, 0.75, 0.6};
constexpr LifeStyle kExtra{360.0, 720.0, 0.33, 0.45, 0.70, 1.40, 0.0, 0.6, 0.35};

double ground_at(const TerrainProvider* terrain, double east, double north, double fallback) {
    if (terrain != nullptr) {
        const TerrainSample ts = terrain->sample({east, north});
        if (ts.in_bounds) {
            return ts.height_m;
        }
    }
    return fallback;
}

void add_lives(ScheduledThermal& th, const LifeStyle& style, RngStream& rng,
               const TerrainProvider* terrain) {
    th.slot_s = rng.next_uniform(style.slot_min_s, style.slot_max_s);
    th.phase_s = rng.next_uniform(0.0, th.slot_s);
    const int count = static_cast<int>(std::ceil(kHorizonS / th.slot_s));
    th.lives.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        ThermalLife l;
        l.life_s = th.slot_s * rng.next_uniform(style.share_min, style.share_max);
        l.start_s = rng.next_uniform(0.0, th.slot_s - l.life_s);
        l.core_ms = th.core_ms * rng.next_uniform(style.core_min, style.core_max);
        l.east_m = th.source.east_m + rng.next_uniform(-style.shift_m, style.shift_m);
        l.north_m = th.source.north_m + rng.next_uniform(-style.shift_m, style.shift_m);
        l.cloud = rng.next_uniform01() < style.cloud;
        if (rng.next_uniform01() >= style.happens) {
            l.core_ms = 0.0;
            l.cloud = false;
        }
        l.base_alt_m = ground_at(terrain, l.east_m, l.north_m, th.base_alt_m);
        th.lives.push_back(l);
    }
}

}  // namespace

ThermalPredictability parse_predictability(std::string_view name) {
    if (name == "steady") {
        return ThermalPredictability::Steady;
    }
    if (name == "living") {
        return ThermalPredictability::Living;
    }
    if (name == "erratic") {
        return ThermalPredictability::Erratic;
    }
    if (name == "random") {
        return ThermalPredictability::Random;
    }
    throw std::runtime_error("Unknown thermal predictability '" + std::string(name) +
                             "' (steady, living, erratic or random)");
}

AirIntensity parse_intensity(std::string_view name) {
    if (name == "light") {
        return AirIntensity::Light;
    }
    if (name == "normal") {
        return AirIntensity::Normal;
    }
    if (name == "strong") {
        return AirIntensity::Strong;
    }
    throw std::runtime_error("Unknown air intensity '" + std::string(name) +
                             "' (light, normal or strong)");
}

ThermalMap ThermalMap::from_json(std::string_view json_text) {
    const JsonValue root = json_parse(json_text);
    if (!root.is_object()) {
        throw std::runtime_error("Thermal file: the root must be an object");
    }
    if (required_number(root, "schema_version", "the file") != 0.0) {
        throw std::runtime_error("Thermal file: unsupported schema_version, expected 0");
    }
    ThermalMap map;
    if (const auto* f = root.find("site_id"); f != nullptr && f->is_string()) {
        map.site_id = f->as_string();
    }
    const auto* list = root.find("sources");
    if (list == nullptr || !list->is_array()) {
        throw std::runtime_error("Thermal file: missing array 'sources'");
    }
    for (const JsonValue& v : list->as_array()) {
        ThermalSiteSource s;
        const auto* id = v.is_object() ? v.find("id") : nullptr;
        if (id == nullptr || !id->is_string() || id->as_string().empty()) {
            throw std::runtime_error("Thermal file: every source needs a text 'id'");
        }
        s.id = id->as_string();
        const std::string where = "source '" + s.id + "'";
        for (const ThermalSiteSource& other : map.sources) {
            if (other.id == s.id) {
                throw std::runtime_error("Thermal file: " + where + " appears twice");
            }
        }
        s.east_m = required_number(v, "east_m", where);
        s.north_m = required_number(v, "north_m", where);
        s.ground_m = required_number(v, "ground_m", where);
        s.radius_m = required_number(v, "radius_m", where);
        s.strength_p50_ms = required_number(v, "strength_p50_ms", where);
        s.strength_p90_ms = required_number(v, "strength_p90_ms", where);
        s.top_alt_m = required_number(v, "top_alt_m", where);
        if (s.radius_m <= 0.0 || s.strength_p50_ms <= 0.0 ||
            s.strength_p90_ms < s.strength_p50_ms || s.top_alt_m < s.ground_m + 100.0) {
            throw std::runtime_error("Thermal file: " + where +
                                     " needs radius > 0, 0 < p50 <= p90 and a top at least 100 m "
                                     "above its ground");
        }
        if (const auto* f = v.find("share"); f != nullptr) {
            s.share = clamp(f->as_number(s.share), 0.0, 1.0);
        }
        if (const auto* f = v.find("main"); f != nullptr) {
            s.main = f->as_bool(true);
        }
        if (const auto* f = v.find("confidence"); f != nullptr && f->is_string()) {
            s.observed = f->as_string() == "observed";
        }
        if (const auto* f = v.find("flights"); f != nullptr) {
            s.flights = static_cast<std::uint32_t>(f->as_u64());
        }
        if (const auto* f = v.find("pilots"); f != nullptr) {
            s.pilots = static_cast<std::uint32_t>(f->as_u64());
        }
        if (const auto* f = v.find("months"); f != nullptr && f->is_array()) {
            for (const JsonValue& m : f->as_array()) {
                s.months.push_back(static_cast<int>(m.as_i64()));
            }
        }
        if (const auto* f = v.find("hours"); f != nullptr && f->is_array()) {
            if (f->as_array().size() != 2U) {
                throw std::runtime_error("Thermal file: " + where + " needs 'hours' as [from, to]");
            }
            s.hour_from = f->as_array()[0].as_number();
            s.hour_to = f->as_array()[1].as_number();
        }
        if (const auto* f = v.find("wind_sectors_deg"); f != nullptr && f->is_array()) {
            for (const JsonValue& w : f->as_array()) {
                if (!w.is_array() || w.as_array().size() != 2U) {
                    throw std::runtime_error("Thermal file: " + where +
                                             " needs 'wind_sectors_deg' as [[from, to], ...]");
                }
                s.wind_sectors.push_back(
                    {w.as_array()[0].as_number(), w.as_array()[1].as_number()});
            }
        }
        map.sources.push_back(std::move(s));
    }
    return map;
}

ThermalMap ThermalMap::load_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open thermal file: " + path.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return from_json(ss.str());
}

double thermal_activity(const ThermalSiteSource& s, int month, const ThermalDay& day) noexcept {
    if (!s.months.empty() && std::find(s.months.begin(), s.months.end(), month) == s.months.end()) {
        return 0.0;
    }
    constexpr double kHourTaper = 1.5;
    const double hour = ramp(s.hour_from - kHourTaper, s.hour_from, day.hour) *
                        (1.0 - ramp(s.hour_to, s.hour_to + kHourTaper, day.hour));
    double wind = 1.0;
    if (!s.wind_sectors.empty()) {
        constexpr double kSectorTaperDeg = 30.0;
        double best = 0.0;
        for (const WindSector& w : s.wind_sectors) {
            const double width =
                (w.to_deg - w.from_deg >= 360.0) ? 360.0 : wrap_deg(w.to_deg - w.from_deg);
            const double inside = wrap_deg(day.from_deg - w.from_deg);
            const double outside = inside <= width ? 0.0 : std::min(inside - width, 360.0 - inside);
            best = std::max(best, 1.0 - ramp(0.0, kSectorTaperDeg, outside));
        }
        // In very light air the direction does not matter.
        wind = std::max(best, 1.0 - ramp(1.0, 2.5, day.speed_ms));
    }
    return hour * wind;
}

ScheduledThermal::Moment ScheduledThermal::at(double time_s) const noexcept {
    if (lives.empty()) {
        return {};
    }
    if (slot_s <= 0.0) {
        return {&lives.front(), 1.0};
    }
    const double local_s = time_s + phase_s;
    const double slot = std::floor(local_s / slot_s);
    const auto count = static_cast<std::int64_t>(lives.size());
    std::int64_t index = static_cast<std::int64_t>(slot) % count;
    if (index < 0) {
        index += count;
    }
    const ThermalLife& l = lives[static_cast<std::size_t>(index)];
    const double x = (local_s - slot * slot_s - l.start_s) / l.life_s;
    if (x <= 0.0 || x >= 1.0) {
        return {&l, 0.0};
    }
    return {&l, ramp(0.0, 0.2, x) * (1.0 - ramp(0.65, 1.0, x))};
}

std::vector<ScheduledThermal> schedule_thermals(const ThermalPlan& plan, const ThermalDay& day,
                                                const TerrainProvider* terrain) {
    std::vector<ScheduledThermal> out;
    const double climb = climb_scale(plan.intensity);
    const auto make = [&](const ThermalSiteSource& s, double core_ms) {
        ScheduledThermal th;
        th.source = s;
        th.base_alt_m = ground_at(terrain, s.east_m, s.north_m, s.ground_m);
        th.core_ms = core_ms;
        return th;
    };

    if (plan.predictability == ThermalPredictability::Steady) {
        // Learning mode: the main thermals work whatever the month, hour and wind.
        const bool any_main = std::any_of(plan.sources.begin(), plan.sources.end(),
                                          [](const ThermalSiteSource& s) { return s.main; });
        for (const ThermalSiteSource& s : plan.sources) {
            if (any_main && !s.main) {
                continue;
            }
            ScheduledThermal th = make(s, s.strength_p50_ms * climb);
            th.lives.push_back({0.0, 1.0, th.core_ms, s.east_m, s.north_m, th.base_alt_m, true});
            out.push_back(std::move(th));
        }
        return out;
    }

    const bool random_day = plan.predictability == ThermalPredictability::Random;
    const bool erratic = plan.predictability == ThermalPredictability::Erratic ||
                         (random_day && plan.intensity == AirIntensity::Strong);
    // Each source has its own streams, so removing one from the file leaves the others alone.
    const auto stream_of = [](const ThermalSiteSource& s) {
        std::uint64_t h = 14695981039346656037ULL;
        for (const char c : s.id) {
            h = (h ^ static_cast<std::uint8_t>(c)) * 1099511628211ULL;
        }
        return h;
    };

    std::vector<const ThermalSiteSource*> chosen;
    int secondary = 0;
    double best_fallback = 0.0;
    const ThermalSiteSource* fallback = nullptr;
    for (const ThermalSiteSource& s : plan.sources) {
        const double activity = thermal_activity(s, plan.month, day);
        if (activity * s.share > best_fallback) {
            best_fallback = activity * s.share;
            fallback = &s;
        }
        RngStream rng(plan.seed, kDayStream ^ stream_of(s));
        const double draw = rng.next_uniform01();
        bool works = false;
        if (random_day) {
            works = draw < activity * s.share;
        } else if (s.main) {
            works = activity > 0.2;
        } else {
            works = activity > 0.2 && (erratic || (draw < s.share && secondary < kMaxSecondary));
        }
        if (works) {
            secondary += s.main ? 0 : 1;
            chosen.push_back(&s);
        }
    }
    if (random_day && chosen.empty() && fallback != nullptr) {
        chosen.push_back(fallback);  // A day without a single thermal is no fun to replay
    }

    for (const ThermalSiteSource* s : chosen) {
        double core = s->strength_p50_ms;
        if (random_day) {
            RngStream rng(plan.seed, kDayStream ^ stream_of(*s), 8);
            const double z = clamp(rng.next_normal(), -1.0, 1.6);  // p90 is at 1.28
            core *= std::pow(s->strength_p90_ms / s->strength_p50_ms, z / 1.28);
        }
        core *= climb * day.strength_scale;
        if (core < 0.3) {
            continue;
        }
        ScheduledThermal th = make(*s, core);
        RngStream rng(plan.seed, kLifeStream ^ stream_of(*s));
        const LifeStyle& style = erratic ? kErratic : s->main ? kLivingMain : kLivingSecondary;
        add_lives(th, style, rng, terrain);
        out.push_back(std::move(th));
    }

    if (erratic && !out.empty()) {
        const std::size_t known = out.size();
        for (int i = 0; i < kExtraTriggers; ++i) {
            RngStream rng(plan.seed, kExtraStream + static_cast<std::uint64_t>(i));
            const ScheduledThermal& near =
                out[static_cast<std::size_t>(rng.next_u64() % static_cast<std::uint64_t>(known))];
            ThermalSiteSource s = near.source;
            s.id = "extra-" + std::to_string(i + 1);
            s.main = false;
            s.observed = false;
            s.flights = 0;
            s.pilots = 0;
            s.radius_m = rng.next_uniform(45.0, 75.0);
            ScheduledThermal th = make(s, near.core_ms);
            add_lives(th, kExtra, rng, terrain);
            for (ThermalLife& l : th.lives) {
                // Somewhere new each time, around a known place.
                const double angle = rng.next_uniform(0.0, 2.0 * kPi);
                const double range = rng.next_uniform(150.0, 450.0);
                l.east_m = s.east_m + range * std::cos(angle);
                l.north_m = s.north_m + range * std::sin(angle);
                l.base_alt_m = ground_at(terrain, l.east_m, l.north_m, th.base_alt_m);
            }
            out.push_back(std::move(th));
        }
    }
    return out;
}

}  // namespace windsim
