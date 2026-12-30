#include "windsim/capi/windsim.h"
#include "windsim/core/hash.hpp"
#include "windsim/core/json_mini.hpp"
#include "windsim/core/math.hpp"
#include "windsim/core/recording.hpp"
#include "windsim/core/session.hpp"
#include "windsim/core/sport.hpp"
#include "windsim/world/atmosphere.hpp"
#include "windsim/world/breeze.hpp"
#include "windsim/world/site_manifest.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/thermals.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#ifdef WINDSIM_WITH_PARAGLIDING
#include "windsim/sports/paragliding/paraglider_sport.hpp"
#include "windsim/sports/paragliding/routes.hpp"
#endif

#ifdef WINDSIM_WITH_TEST_SPORTS
#include "windsim/sports/testing/drift_point/drift_point_sport.hpp"
#endif

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

// Files that a session has read, so that changing the wind in flight does not read them again.
struct WindCache {
    std::map<std::string, std::shared_ptr<const windsim::WindField>> fields;
    std::map<std::string, std::shared_ptr<const windsim::LakeBreezeMap>> lakes;
};

struct ws_session {
    std::unique_ptr<windsim::World> world;
    std::unique_ptr<windsim::Session> session;
    std::vector<std::filesystem::path> search_dirs;
    WindCache wind_cache;
    uint32_t debug_flags = WS_DEBUG_FLAG_NONE;
#ifdef WINDSIM_WITH_PARAGLIDING
    std::vector<windsim::paragliding::Route> routes;
    std::optional<windsim::paragliding::RouteTracker> tracker;
#endif
};

namespace {

constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr double kDefaultTrimSinkMs = -1.1;
constexpr double kQuantScale = 10000.0;

thread_local std::string g_last_error;

void set_error(std::string msg) {
    g_last_error = std::move(msg);
}

void clear_error() {
    g_last_error.clear();
}

void ensure_builtin_sports_registered() {
    static std::once_flag once;
    std::call_once(once, []() {
        auto& reg = windsim::SportRegistry::instance();
#ifdef WINDSIM_WITH_PARAGLIDING
        windsim::paragliding::register_paragliding_sport(reg);
#endif
#ifdef WINDSIM_WITH_TEST_SPORTS
        windsim::testing::register_drift_point_sport(reg);
#endif
    });
}

std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open file: " + path.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::filesystem::path resolve_path(const std::string& raw_path,
                                   const std::vector<std::filesystem::path>& search_dirs) {
    const std::filesystem::path p(raw_path);
    if (p.is_absolute()) {
        return p;
    }
    for (const auto& dir : search_dirs) {
        const std::filesystem::path candidate = dir / p;
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    std::error_code ec;
    if (std::filesystem::exists(p, ec)) {
        return p;
    }
    if (!search_dirs.empty()) {
        return search_dirs.front() / p;
    }
    return p;
}

windsim::Vec3 parse_vec3(const windsim::JsonValue* v, windsim::Vec3 fallback = {}) {
    if (v == nullptr || !v->is_array() || v->as_array().size() != 3) {
        return fallback;
    }
    const auto& a = v->as_array();
    return {a[0].as_number(), a[1].as_number(), a[2].as_number()};
}

windsim::Quat parse_quat(const windsim::JsonValue* v, windsim::Quat fallback = {}) {
    if (v == nullptr || !v->is_array() || v->as_array().size() != 4) {
        return fallback;
    }
    const auto& a = v->as_array();
    return {a[0].as_number(), a[1].as_number(), a[2].as_number(), a[3].as_number()};
}

void copy_cstr(char* dst, std::size_t dst_size, const std::string& src) {
    if (dst == nullptr || dst_size == 0) {
        return;
    }
    const std::size_t n = std::min(dst_size - 1U, src.size());
    if (n > 0) {
        std::memcpy(dst, src.data(), n);
    }
    dst[n] = '\0';
}

void write_i32_le(uint8_t* dst, int32_t v) {
    const auto u = std::bit_cast<uint32_t>(v);
    dst[0] = static_cast<uint8_t>(u & 0xFFU);
    dst[1] = static_cast<uint8_t>((u >> 8U) & 0xFFU);
    dst[2] = static_cast<uint8_t>((u >> 16U) & 0xFFU);
    dst[3] = static_cast<uint8_t>((u >> 24U) & 0xFFU);
}

double read_f64_le(const uint8_t* p) {
    uint64_t u = 0;
    for (int i = 0; i < 8; ++i) {
        u |= static_cast<uint64_t>(p[i]) << (i * 8);
    }
    return std::bit_cast<double>(u);
}

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Name of a wind for the recording, and the hash of the site file behind it if there is one.
struct WindCase {
    std::string id;
    std::string sha256;
};

double number_or(const windsim::JsonValue& obj, const char* key, double fallback) {
    const auto* v = obj.find(key);
    return v != nullptr ? v->as_number(fallback) : fallback;
}

std::shared_ptr<const windsim::WindField> build_wind_from_json(
    const windsim::JsonValue& w, const windsim::TerrainProvider* terrain,
    const std::vector<std::filesystem::path>& search_dirs, WindCache& wind_cache,
    WindCase* out_case);

// Solved wind for several directions (P3-A1). The index lies in the site folder and names its
// grids relative to that folder.
std::shared_ptr<const windsim::WindField> build_directional_library(
    const windsim::JsonValue& w, const windsim::TerrainProvider* terrain,
    const std::vector<std::filesystem::path>& search_dirs, WindCache& wind_cache,
    WindCase* out_case) {
    const auto* index = w.find("index");
    if (index == nullptr || !index->is_string()) {
        throw std::runtime_error("directional_library wind requires a text 'index'");
    }
    if (!w.contains("from_deg") || !w.contains("speed_ms")) {
        throw std::runtime_error("directional_library wind requires 'from_deg' and 'speed_ms'");
    }
    const std::filesystem::path index_path = resolve_path(index->as_string(), search_dirs);
    const std::string text = read_text_file(index_path);
    const windsim::JsonValue root = windsim::json_parse(text);
    const auto* list = root.find("cases");
    if (list == nullptr || !list->is_array()) {
        throw std::runtime_error("Wind library index: missing array 'cases'");
    }
    std::vector<std::filesystem::path> dirs = search_dirs;
    dirs.insert(dirs.begin(), index_path.parent_path().parent_path());
    std::vector<windsim::DirectionalWind::Case> cases;
    for (const auto& c : list->as_array()) {
        if (!c.contains("from_deg") || !c.contains("speed_ms") || !c.contains("wsgrid")) {
            throw std::runtime_error(
                "Wind library index: every case needs 'from_deg', 'speed_ms' and 'wsgrid'");
        }
        windsim::JsonValue::Object grid;
        grid["type"] = std::string("gridded");
        grid["wsgrid"] = c.find("wsgrid")->as_string();
        cases.push_back(
            {number_or(c, "from_deg", 0.0), number_or(c, "speed_ms", 0.0),
             build_wind_from_json(windsim::JsonValue(grid), terrain, dirs, wind_cache, nullptr)});
    }
    windsim::DirectionalWind::Settings s;
    s.from_deg = number_or(w, "from_deg", s.from_deg);
    s.speed_ms = number_or(w, "speed_ms", s.speed_ms);
    s.direction_swing_deg = number_or(w, "direction_swing_deg", s.direction_swing_deg);
    s.direction_cycle_s = number_or(w, "direction_cycle_s", s.direction_cycle_s);
    s.speed_swing_ms = number_or(w, "speed_swing_ms", s.speed_swing_ms);
    s.speed_cycle_s = number_or(w, "speed_cycle_s", s.speed_cycle_s);
    if (out_case != nullptr) {
        out_case->id = "directional-library";
        out_case->sha256 = windsim::sha256_hex(text);
    }
    return std::make_shared<windsim::DirectionalWind>(std::move(cases), s);
}

// "thermals": {"file": "thermal/thermals.json", "predictability": "living", "month": 6, "seed": 1}
// Without a file the generic sources of the synthetic wind get the same life cycle.
windsim::ThermalPlan thermal_plan_from_json(const windsim::JsonValue& w,
                                            const windsim::JsonValue& th,
                                            const windsim::SyntheticSoaringParams& params,
                                            const std::vector<std::filesystem::path>& search_dirs,
                                            WindCase* out_case) {
    windsim::ThermalPlan plan;
    if (const auto* f = th.find("predictability"); f != nullptr && f->is_string()) {
        plan.predictability = windsim::parse_predictability(f->as_string());
    }
    if (const auto* f = w.find("intensity"); f != nullptr && f->is_string()) {
        plan.intensity = windsim::parse_intensity(f->as_string());
    }
    plan.month = static_cast<int>(number_or(th, "month", plan.month));
    if (plan.month < 1 || plan.month > 12) {
        throw std::runtime_error("thermals: 'month' must be from 1 to 12");
    }
    if (const auto* f = th.find("seed"); f != nullptr) {
        plan.seed = f->as_u64();
    }
    const auto* file = th.find("file");
    if (file == nullptr) {
        plan.sources = windsim::generic_thermal_sources(params);
        return plan;
    }
    if (!file->is_string()) {
        throw std::runtime_error("thermals: 'file' must be a text");
    }
    const std::string text = read_text_file(resolve_path(file->as_string(), search_dirs));
    plan.sources = windsim::ThermalMap::from_json(text).sources;
    if (out_case != nullptr) {
        out_case->sha256 = windsim::sha256_hex(text);
    }
    return plan;
}

std::shared_ptr<const windsim::WindField> build_base_wind(
    const windsim::JsonValue& w, const windsim::TerrainProvider* terrain,
    const std::vector<std::filesystem::path>& search_dirs, WindCache& wind_cache,
    WindCase* out_case) {
    std::string type = "uniform";
    if (const auto* t = w.find("type"); t && t->is_string()) {
        type = t->as_string();
    }

    if (type == "gridded" || type == "wsgrid") {
        std::string sidecar_raw;
        std::string bin_raw;
        if (const auto* f = w.find("wsgrid_json"); f && f->is_string()) {
            sidecar_raw = f->as_string();
        }
        if (const auto* f = w.find("wsgrid_bin"); f && f->is_string()) {
            bin_raw = f->as_string();
        }
        if (sidecar_raw.empty() && bin_raw.empty()) {
            std::string single;
            if (const auto* f = w.find("wsgrid"); f && f->is_string()) {
                single = f->as_string();
            } else if (const auto* f2 = w.find("file"); f2 && f2->is_string()) {
                single = f2->as_string();
            }
            if (single.empty()) {
                throw std::runtime_error(
                    "Gridded wind spec requires 'wsgrid', 'file', or 'wsgrid_json'+'wsgrid_bin'");
            }
            if (ends_with(single, ".json")) {
                sidecar_raw = single;
                bin_raw = single.substr(0, single.size() - 5U);
            } else {
                bin_raw = single;
                sidecar_raw = single + ".json";
            }
        } else if (sidecar_raw.empty()) {
            sidecar_raw = bin_raw + ".json";
        } else if (bin_raw.empty()) {
            if (ends_with(sidecar_raw, ".json")) {
                bin_raw = sidecar_raw.substr(0, sidecar_raw.size() - 5U);
            } else {
                throw std::runtime_error("Gridded wind spec missing 'wsgrid_bin'");
            }
        }

        const std::filesystem::path sidecar_path = resolve_path(sidecar_raw, search_dirs);
        const std::filesystem::path bin_path = resolve_path(bin_raw, search_dirs);
        std::error_code ec1;
        std::error_code ec2;
        const std::string key = std::filesystem::weakly_canonical(sidecar_path, ec1).string() +
                                "|" + std::filesystem::weakly_canonical(bin_path, ec2).string();

        if (const auto it = wind_cache.fields.find(key); it != wind_cache.fields.end()) {
            if (out_case != nullptr) {
                if (const auto* gw = dynamic_cast<const windsim::GriddedWind*>(it->second.get())) {
                    out_case->id = gw->metadata().case_id;
                }
            }
            return it->second;
        }

        auto gw = std::make_shared<windsim::GriddedWind>(
            windsim::GriddedWind::load_wsgrid(sidecar_path, bin_path, terrain));
        if (out_case != nullptr) {
            out_case->id = gw->metadata().case_id;
        }
        wind_cache.fields.emplace(key, gw);
        return gw;
    }

    if (type == "directional_library") {
        return build_directional_library(w, terrain, search_dirs, wind_cache, out_case);
    }

    if (type == "synthetic_soaring") {
        // Site values live in the scenario (ADR-0011). The breeze is required,
        // everything else has a neutral or generic default.
        if (!w.contains("from_deg") || !w.contains("speed_ms")) {
            throw std::runtime_error("synthetic_soaring wind requires 'from_deg' and 'speed_ms'");
        }
        windsim::SyntheticSoaringParams p;
        const auto num = [&w](const char* key, double fallback) {
            const auto* v = w.find(key);
            return v != nullptr ? v->as_number(fallback) : fallback;
        };
        p.from_deg = num("from_deg", p.from_deg);
        p.speed_ms = num("speed_ms", p.speed_ms);
        p.speed_variation_ms = num("speed_variation_ms", p.speed_variation_ms);
        p.speed_cycle_s = num("speed_cycle_s", p.speed_cycle_s);
        const auto flag = [&w](const char* key, bool fallback) {
            const auto* v = w.find(key);
            if (v == nullptr) {
                return fallback;
            }
            if (v->is_bool()) {
                return v->as_bool();
            }
            if (v->is_number()) {
                return v->as_number() != 0.0;
            }
            return fallback;
        };
        if (const auto* f = w.find("intensity"); f != nullptr && f->is_string()) {
            // One setting for how rough the air is (P3T-C2). The keys below still win.
            windsim::apply_air_intensity(windsim::parse_intensity(f->as_string()), p);
        }
        p.airmass_instability = num("airmass_instability", p.airmass_instability);
        p.time_of_day_hours = num("time_of_day_hours", p.time_of_day_hours);
        p.diurnal_scaling_enabled = flag("diurnal_scaling_enabled", p.diurnal_scaling_enabled);
        p.wind_coupled_thermal_lean =
            flag("wind_coupled_thermal_lean", p.wind_coupled_thermal_lean);
        p.turbulence_enabled = flag("turbulence_enabled", p.turbulence_enabled);
        p.turbulence_scale = num("turbulence_scale", p.turbulence_scale);
        p.gusts_enabled = flag("gusts_enabled", p.gusts_enabled);
        p.gust_factor = num("gust_factor", p.gust_factor);
        p.wind_direction_shift_deg = num("wind_direction_shift_deg", p.wind_direction_shift_deg);
        p.gust_cycle_s = num("gust_cycle_s", p.gust_cycle_s);
        p.surface_layer_enabled = flag("surface_layer", p.surface_layer_enabled);
        p.lee_rotor_enabled = flag("lee_rotor", p.lee_rotor_enabled);
        p.rotors_allowed = flag("rotors", p.rotors_allowed);
        if (const auto* f = w.find("slope_lift"); f != nullptr) {
            // The keys of "slope" below still win.
            if (!f->is_string() || f->as_string() != "realistic") {
                throw std::runtime_error("synthetic_soaring: 'slope_lift' can only be 'realistic'");
            }
            windsim::apply_realistic_slope_lift(p);
        }
        if (const auto* s = w.find("slope")) {
            const auto snum = [s](const char* key, double fallback) {
                const auto* v = s->find(key);
                return v != nullptr ? v->as_number(fallback) : fallback;
            };
            p.slope_upwind_m = snum("upwind_m", p.slope_upwind_m);
            p.slope_downwind_m = snum("downwind_m", p.slope_downwind_m);
            p.slope_gain = snum("gain", p.slope_gain);
            p.slope_min = snum("min", p.slope_min);
            p.slope_max = snum("max", p.slope_max);
            p.slope_decay_height_m = snum("decay_height_m", p.slope_decay_height_m);
        }
        if (const auto* th = w.find("thermal")) {
            const auto tnum = [th](const char* key, double fallback) {
                const auto* v = th->find(key);
                return v != nullptr ? v->as_number(fallback) : fallback;
            };
            if (const auto* c = th->find("center_enu_m");
                c != nullptr && c->is_array() && c->as_array().size() >= 2U) {
                p.thermal_center_enu_m = {c->as_array()[0].as_number(),
                                          c->as_array()[1].as_number(), 0.0};
            }
            p.thermal_reference_alt_m = tnum("reference_alt_m", p.thermal_reference_alt_m);
            p.thermal_radius_m = tnum("radius_m", p.thermal_radius_m);
            p.thermal_mean_ms = tnum("mean_ms", p.thermal_mean_ms);
            p.thermal_variation_ms = tnum("variation_ms", p.thermal_variation_ms);
            p.thermal_cycle_s = tnum("cycle_s", p.thermal_cycle_s);
            p.thermal_drift_ratio = tnum("drift_ratio", p.thermal_drift_ratio);
            p.thermal_decay_height_m = tnum("decay_height_m", p.thermal_decay_height_m);
        }
        if (out_case != nullptr) {
            out_case->id = "synthetic-soaring";
        }
        if (const auto* th = w.find("thermals"); th != nullptr && th->is_object()) {
            const windsim::ThermalPlan plan =
                thermal_plan_from_json(w, *th, p, search_dirs, out_case);
            return std::make_shared<windsim::SyntheticSoaringWind>(p, terrain, &plan);
        }
        return std::make_shared<windsim::SyntheticSoaringWind>(p, terrain);
    }

    if (type == "synthetic_ridge") {
        const double from_deg = w.find("from_deg") ? w.find("from_deg")->as_number(180.0) : 180.0;
        const double speed_ms = w.find("speed_ms") ? w.find("speed_ms")->as_number(6.0) : 6.0;
        const double lift_gain = w.find("lift_gain") ? w.find("lift_gain")->as_number(0.85) : 0.85;
        const double decay_height_m =
            w.find("decay_height_m") ? w.find("decay_height_m")->as_number(250.0) : 250.0;
        if (out_case != nullptr) {
            out_case->id = "synthetic-ridge";
        }
        return std::make_shared<windsim::SyntheticRidgeWind>(from_deg, speed_ms, terrain, lift_gain,
                                                             decay_height_m);
    }

    if (type != "uniform") {
        throw std::runtime_error("Unsupported wind type: '" + type + "'");
    }

    windsim::Vec3 wind_vel{0.0, 0.0, 0.0};
    if (w.contains("velocity_enu")) {
        wind_vel = parse_vec3(w.find("velocity_enu"));
    } else if (w.contains("from_deg") || w.contains("speed_ms")) {
        const double from_deg = w.find("from_deg") ? w.find("from_deg")->as_number() : 0.0;
        const double speed_ms = w.find("speed_ms") ? w.find("speed_ms")->as_number() : 0.0;
        wind_vel = windsim::wind_from_deg_to_velocity(from_deg, speed_ms);
    }
    if (out_case != nullptr) {
        out_case->id = "uniform";
    }
    std::shared_ptr<const windsim::WindField> uniform =
        std::make_shared<windsim::UniformWind>(wind_vel);
    if (const auto* sl = w.find("surface_layer"); sl != nullptr && sl->is_bool() && sl->as_bool()) {
        return std::make_shared<windsim::SurfaceLayerWind>(std::move(uniform), terrain);
    }
    return uniform;
}

// Any wind can carry the breeze of the lake (P4-B1):
// "breeze": {"lake": "terrain/lake.json", "hour": 15, "month": 7, "latitude_deg": 45.85}
std::shared_ptr<const windsim::WindField> build_wind_from_json(
    const windsim::JsonValue& w, const windsim::TerrainProvider* terrain,
    const std::vector<std::filesystem::path>& search_dirs, WindCache& wind_cache,
    WindCase* out_case) {
    auto base = build_base_wind(w, terrain, search_dirs, wind_cache, out_case);
    const auto* b = w.find("breeze");
    if (b == nullptr) {
        return base;
    }
    const auto* lake = b->is_object() ? b->find("lake") : nullptr;
    if (lake == nullptr || !lake->is_string()) {
        throw std::runtime_error("breeze: needs a text 'lake', the lake file of the site");
    }
    windsim::BreezeParams p;
    p.hour = number_or(*b, "hour", p.hour);
    p.month = static_cast<int>(number_or(*b, "month", p.month));
    p.latitude_deg = number_or(*b, "latitude_deg", p.latitude_deg);
    p.strength = number_or(*b, "strength", p.strength);
    p.lake_ms = number_or(*b, "lake_ms", p.lake_ms);
    p.slope_ms = number_or(*b, "slope_ms", p.slope_ms);
    p.lake_depth_m = number_or(*b, "lake_depth_m", p.lake_depth_m);
    if (p.month < 1 || p.month > 12 || p.hour < 0.0 || p.hour > 24.0) {
        throw std::runtime_error("breeze: 'month' must be from 1 to 12 and 'hour' from 0 to 24");
    }
    if (terrain == nullptr) {
        throw std::runtime_error("breeze: needs a terrain");
    }
    const std::filesystem::path path = resolve_path(lake->as_string(), search_dirs);
    auto& map = wind_cache.lakes[path.string()];
    if (!map) {
        map = std::make_shared<windsim::LakeBreezeMap>(
            windsim::LakeBreezeMap::from_json(read_text_file(path), *terrain));
    }
    if (out_case != nullptr) {
        out_case->id += "+breeze";
    }
    return std::make_shared<windsim::BreezeWind>(std::move(base), map, terrain, p);
}

#ifdef WINDSIM_WITH_PARAGLIDING
void track_route(ws_session& session) {
    const windsim::Snapshot snap = session.session->snapshot();
    session.tracker->update(session.session->current_time_s(), snap.common.position);
}
#endif

ws_status_t create_session_impl(uint32_t expected_api_major, const char* scenario_json,
                                const std::vector<std::filesystem::path>& extra_search_dirs,
                                ws_session_t** out_session) {
    clear_error();
    if (expected_api_major != WINDSIM_API_VERSION_MAJOR) {
        set_error("API major version mismatch: expected " +
                  std::to_string(WINDSIM_API_VERSION_MAJOR) + ", got " +
                  std::to_string(expected_api_major));
        return WS_ERR_API_VERSION;
    }
    if (scenario_json == nullptr || out_session == nullptr) {
        set_error("ws_session_create: scenario_json and out_session must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    *out_session = nullptr;

    try {
        ensure_builtin_sports_registered();
        const windsim::JsonValue root = windsim::json_parse(scenario_json);
        if (!root.is_object()) {
            set_error("Scenario JSON root must be an object");
            return WS_ERR_INVALID_ARG;
        }

        std::vector<std::filesystem::path> search_dirs;
        if (const auto* bd = root.find("base_dir");
            bd && bd->is_string() && !bd->as_string().empty()) {
            search_dirs.emplace_back(bd->as_string());
        }
        for (const auto& d : extra_search_dirs) {
            search_dirs.push_back(d);
        }

        windsim::Scenario scenario;
        if (const auto* f = root.find("sport_id"); f && f->is_string()) {
            scenario.sport_id = f->as_string();
        } else {
            set_error("Scenario JSON missing required string field 'sport_id'");
            return WS_ERR_INVALID_ARG;
        }
        if (const auto* f = root.find("start_mode"); f && f->is_string()) {
            scenario.start_mode = f->as_string();
        }

        // Simulation settings (nested "simulation" object or legacy top-level keys)
        if (const auto* sim = root.find("simulation"); sim && sim->is_object()) {
            if (const auto* f = sim->find("tick_rate_hz")) {
                scenario.tick_rate_hz = static_cast<std::uint32_t>(f->as_u64(1000));
            }
            if (const auto* f = sim->find("integrator"); f && f->is_string()) {
                scenario.integrator = f->as_string();
            }
            if (const auto* f = sim->find("seed")) {
                const std::uint64_t seed = f->as_u64(0);
                scenario.seeds = windsim::SeedSet{seed, seed, seed};
            }
        }
        if (const auto* f = root.find("tick_rate_hz")) {
            scenario.tick_rate_hz = static_cast<std::uint32_t>(f->as_u64(1000));
        }
        if (const auto* f = root.find("integrator"); f && f->is_string()) {
            scenario.integrator = f->as_string();
        }

        // Atmosphere settings (nested "atmosphere" or legacy top-level "temperature_offset_k")
        if (const auto* atm = root.find("atmosphere"); atm && atm->is_object()) {
            if (const auto* f = atm->find("temperature_offset_c")) {
                scenario.temperature_offset_k = f->as_number(0.0);
            } else if (const auto* f2 = atm->find("temperature_offset_k")) {
                scenario.temperature_offset_k = f2->as_number(0.0);
            }
        }
        if (const auto* f = root.find("temperature_offset_k")) {
            scenario.temperature_offset_k = f->as_number(0.0);
        }

        // Equipment settings
        if (const auto* eq = root.find("equipment"); eq && eq->is_object()) {
            if (const auto* f = eq->find("id"); f && f->is_string()) {
                scenario.equipment_id = f->as_string();
            }
            if (const auto* f = eq->find("file"); f && f->is_string() && !f->as_string().empty()) {
                const std::filesystem::path eq_path = resolve_path(f->as_string(), search_dirs);
                scenario.equipment_json = read_text_file(eq_path);
                scenario.equipment_sha256 = windsim::sha256_hex(scenario.equipment_json);
            }
            if (const auto* f = eq->find("pilot_harness_mass_kg")) {
                scenario.numeric_params["pilot_mass_kg"] = f->as_number();
            }
        }
        if (const auto* f = root.find("equipment_id"); f && f->is_string()) {
            scenario.equipment_id = f->as_string();
        }

        // Initial state (nested "initial_state" or legacy top-level fields)
        scenario.initial_position = parse_vec3(root.find("initial_position"), {0.0, 0.0, 300.0});
        scenario.initial_velocity = parse_vec3(root.find("initial_velocity"), {0.0, 10.0, -1.0});
        scenario.initial_attitude =
            parse_quat(root.find("initial_attitude"),
                       windsim::quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0));
        scenario.initial_angular_velocity = parse_vec3(root.find("initial_angular_velocity"), {});

        bool has_initial_airspeed = false;
        double initial_airspeed_ms = 10.5;
        if (const auto* init = root.find("initial_state"); init && init->is_object()) {
            if (const auto* p = init->find("position_m")) {
                scenario.initial_position = parse_vec3(p, scenario.initial_position);
            }
            const double heading_deg =
                init->find("heading_deg") ? init->find("heading_deg")->as_number(0.0) : 0.0;
            const double pitch_deg =
                init->find("pitch_deg") ? init->find("pitch_deg")->as_number(0.0) : 0.0;
            const double roll_deg =
                init->find("roll_deg") ? init->find("roll_deg")->as_number(0.0) : 0.0;
            scenario.initial_attitude = windsim::quat_from_heading_pitch_roll_enu(
                heading_deg * kDegToRad, pitch_deg * kDegToRad, roll_deg * kDegToRad);

            if (const auto* v = init->find("velocity_ms")) {
                scenario.initial_velocity = parse_vec3(v, scenario.initial_velocity);
            } else if (const auto* va = init->find("airspeed_ms")) {
                has_initial_airspeed = true;
                initial_airspeed_ms = va->as_number(10.5);
            }
            if (const auto* w = init->find("angular_velocity_rads")) {
                scenario.initial_angular_velocity =
                    parse_vec3(w, scenario.initial_angular_velocity);
            }
        }

        if (const auto* params = root.find("params"); params && params->is_object()) {
            for (const auto& [k, v] : params->as_object()) {
                if (v.is_number()) {
                    scenario.numeric_params[k] = v.as_number();
                } else if (v.is_string()) {
                    scenario.string_params[k] = v.as_string();
                }
            }
        }

        auto world = std::make_unique<windsim::World>();
        world->set_atmosphere(windsim::Atmosphere(scenario.temperature_offset_k));

        // Site & terrain loading
        bool loaded_site_terrain = false;
        if (const auto* site = root.find("site"); site && site->is_object()) {
            if (const auto* f = site->find("id"); f && f->is_string()) {
                scenario.site_id = f->as_string();
            }
            if (const auto* f = site->find("manifest");
                f && f->is_string() && !f->as_string().empty()) {
                const std::filesystem::path manifest_path =
                    resolve_path(f->as_string(), search_dirs);
                const windsim::SiteManifest manifest =
                    windsim::SiteManifest::load_file(manifest_path);
                if (scenario.site_id.empty()) {
                    scenario.site_id = manifest.id;
                }
                scenario.site_manifest_sha256 = manifest.manifest_sha256;
                const std::filesystem::path site_dir = manifest_path.parent_path();
                search_dirs.push_back(site_dir);
                if (manifest.has_terrain_layer) {
                    auto hm = std::make_shared<windsim::HeightmapTerrain>(
                        windsim::HeightmapTerrain::load_from_manifest(manifest, site_dir));
                    world->set_terrain(std::move(hm));
                    loaded_site_terrain = true;
                }
            }
        }
        if (const auto* f = root.find("site_id"); f && f->is_string()) {
            scenario.site_id = f->as_string();
        }

        if (!loaded_site_terrain) {
            bool has_terrain = true;
            double flat_z = 0.0;
            if (const auto* f = root.find("has_terrain"); f && f->is_bool()) {
                has_terrain = f->as_bool();
            }
            if (const auto* f = root.find("terrain_height_m")) {
                flat_z = f->as_number(0.0);
            }
            if (has_terrain) {
                world->set_terrain(std::make_shared<windsim::FlatTerrain>(flat_z));
            }
        }

        auto handle = std::make_unique<ws_session>();
        handle->search_dirs = std::move(search_dirs);

        // Wind loading
        bool has_wind = true;
        if (const auto* f = root.find("has_wind"); f && f->is_bool()) {
            has_wind = f->as_bool();
        }
        if (has_wind) {
            if (const auto* w = root.find("wind"); w && w->is_object()) {
                WindCase wind_case;
                world->set_wind(build_wind_from_json(*w, world->terrain_provider(),
                                                     handle->search_dirs, handle->wind_cache,
                                                     &wind_case));
                scenario.wind_case_id = wind_case.id;
                scenario.wind_case_sha256 = wind_case.sha256;
            } else {
                world->set_wind(
                    std::make_shared<windsim::UniformWind>(windsim::Vec3{0.0, 0.0, 0.0}));
            }
        }

        // Resolve initial airspeed to ENU ground velocity AFTER wind is loaded:
        // v_ground = v_air + local_wind(pos, t=0).
        if (has_initial_airspeed) {
            if (scenario.start_mode == "ground_launch" || scenario.start_mode == "ground_ready") {
                scenario.initial_velocity = windsim::Vec3{0.0, 0.0, 0.0};
            } else {
                const windsim::Vec3 fwd_enu = windsim::quat_rotate(scenario.initial_attitude,
                                                                   {initial_airspeed_ms, 0.0, 0.0});
                const windsim::Vec3 v_air_enu{fwd_enu.x, fwd_enu.y, fwd_enu.z + kDefaultTrimSinkMs};
                const windsim::Vec3 local_wind =
                    has_wind ? world->wind(scenario.initial_position, 0.0) : windsim::Vec3{};
                scenario.initial_velocity = v_air_enu + local_wind;
            }
        }

        auto sport = windsim::SportRegistry::instance().create_sport(scenario.sport_id);
        if (!sport) {
            set_error("Unknown sport_id: '" + scenario.sport_id + "'");
            return WS_ERR_UNKNOWN_SPORT;
        }

        handle->world = std::move(world);
        handle->session =
            std::make_unique<windsim::Session>(std::move(sport), *handle->world, scenario);
        *out_session = handle.release();
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_VALIDATION;
    }
}

}  // namespace

extern "C" {

uint32_t ws_api_version(uint32_t* major, uint32_t* minor, uint32_t* patch) {
    if (major != nullptr) {
        *major = WINDSIM_API_VERSION_MAJOR;
    }
    if (minor != nullptr) {
        *minor = WINDSIM_API_VERSION_MINOR;
    }
    if (patch != nullptr) {
        *patch = WINDSIM_API_VERSION_PATCH;
    }
    return (WINDSIM_API_VERSION_MAJOR << 16U) | (WINDSIM_API_VERSION_MINOR << 8U) |
           WINDSIM_API_VERSION_PATCH;
}

ws_status_t ws_session_create(uint32_t expected_api_major, const char* scenario_json,
                              ws_session_t** out_session) {
    return create_session_impl(expected_api_major, scenario_json, {}, out_session);
}

ws_status_t ws_session_create_from_file(uint32_t expected_api_major, const char* scenario_json_path,
                                        ws_session_t** out_session) {
    clear_error();
    if (scenario_json_path == nullptr || out_session == nullptr) {
        set_error(
            "ws_session_create_from_file: scenario_json_path and out_session must be "
            "non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        const std::filesystem::path p(scenario_json_path);
        const std::string text = read_text_file(p);
        std::vector<std::filesystem::path> search_dirs;
        if (p.has_parent_path()) {
            const std::filesystem::path parent = p.parent_path();
            if (parent.has_parent_path()) {
                search_dirs.push_back(parent.parent_path());
            }
            search_dirs.push_back(parent);
        }
        return create_session_impl(expected_api_major, text.c_str(), search_dirs, out_session);
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_VALIDATION;
    }
}

ws_status_t ws_session_reset(ws_session_t* session) {
    clear_error();
    if (session == nullptr || !session->session) {
        set_error("ws_session_reset: session is NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        session->session->reset();
#ifdef WINDSIM_WITH_PARAGLIDING
        if (session->tracker) {
            session->tracker->reset();
            track_route(*session);
        }
#endif
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_session_step(ws_session_t* session, uint64_t num_ticks,
                            const ws_command_t* command) {
    clear_error();
    if (session == nullptr || !session->session) {
        set_error("ws_session_step: session is NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        windsim::CommandView view;
        uint8_t upgraded_pg[40]{};
        if (command != nullptr) {
            view.sport_id = command->sport_id != nullptr ? command->sport_id : "";
            view.schema_version = command->schema_version;
            view.data = command->data;
            view.size = command->size;

            // Older paragliding commands become v2 with the missing controls at rest.
            const bool v0 =
                view.schema_version == WS_PARAGLIDING_COMMAND_SCHEMA_V0 && view.size == 16U;
            const bool v1 =
                view.schema_version == WS_PARAGLIDING_COMMAND_SCHEMA_V1 && view.size == 28U;
            if (view.sport_id == "paragliding" && (v0 || v1) && view.data != nullptr) {
                std::memcpy(upgraded_pg, view.data, view.size);
                view.schema_version = WS_PARAGLIDING_COMMAND_SCHEMA_V2;
                view.data = upgraded_pg;
                view.size = sizeof(upgraded_pg);
            }
        }
#ifdef WINDSIM_WITH_PARAGLIDING
        if (session->tracker) {
            // Look at the position ten times a second at fixed ticks, so that a result does not
            // depend on the frame rate of the host.
            const auto every = std::max<uint64_t>(
                1U, static_cast<uint64_t>(session->session->scenario().tick_rate_hz / 10.0));
            uint64_t left = num_ticks;
            while (left > 0U) {
                const uint64_t due = every - session->session->current_tick() % every;
                const uint64_t n = std::min(left, due);
                session->session->step(n, view);
                left -= n;
                if (n == due) {
                    track_route(*session);
                }
            }
            return WS_OK;
        }
#endif
        session->session->step(num_ticks, view);
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_session_set_wind(ws_session_t* session, const char* wind_json) {
    clear_error();
    if (session == nullptr || !session->world || wind_json == nullptr) {
        set_error("ws_session_set_wind: session and wind_json must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        const windsim::JsonValue root = windsim::json_parse(wind_json);
        if (!root.is_object()) {
            set_error("ws_session_set_wind: wind_json must be a JSON object");
            return WS_ERR_INVALID_ARG;
        }
        std::vector<std::filesystem::path> dirs = session->search_dirs;
        if (const auto* bd = root.find("base_dir");
            bd && bd->is_string() && !bd->as_string().empty()) {
            dirs.insert(dirs.begin(), std::filesystem::path(bd->as_string()));
        }
        WindCase wind_case;
        auto wf = build_wind_from_json(root, session->world->terrain_provider(), dirs,
                                       session->wind_cache, &wind_case);
        session->world->set_wind(std::move(wf));
        session->session->set_wind_case(wind_case.id, wind_case.sha256);
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_VALIDATION;
    }
}

ws_status_t ws_session_wind_description(const ws_session_t* session, char* out_buf,
                                        size_t buf_capacity) {
    clear_error();
    if (session == nullptr || !session->world || out_buf == nullptr || buf_capacity == 0) {
        set_error("ws_session_wind_description: invalid arguments");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::WindField* wf = session->world->wind_field();
    const std::string desc = (wf != nullptr) ? wf->description() : std::string("none");
    copy_cstr(out_buf, buf_capacity, desc);
    return WS_OK;
}

ws_status_t ws_session_snapshot(const ws_session_t* session, ws_snapshot_t* out_snapshot,
                                uint8_t* payload_buf, size_t payload_buf_capacity) {
    clear_error();
    if (session == nullptr || !session->session || out_snapshot == nullptr) {
        set_error("ws_session_snapshot: session and out_snapshot must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        const windsim::Snapshot snap = session->session->snapshot();
        out_snapshot->tick = snap.common.tick;
        out_snapshot->time_s = snap.common.time_s;
        out_snapshot->position = {snap.common.position.x, snap.common.position.y,
                                  snap.common.position.z};
        out_snapshot->attitude = {snap.common.attitude.w, snap.common.attitude.x,
                                  snap.common.attitude.y, snap.common.attitude.z};
        out_snapshot->velocity = {snap.common.velocity.x, snap.common.velocity.y,
                                  snap.common.velocity.z};
        out_snapshot->angular_velocity = {snap.common.angular_velocity.x,
                                          snap.common.angular_velocity.y,
                                          snap.common.angular_velocity.z};
        out_snapshot->payload_schema_version = snap.payload_schema_version;
        out_snapshot->payload_size = snap.payload.size();

        if (payload_buf != nullptr && !snap.payload.empty()) {
            if (payload_buf_capacity < snap.payload.size()) {
                set_error("ws_session_snapshot: payload buffer too small");
                return WS_ERR_BUFFER_TOO_SMALL;
            }
            std::memcpy(payload_buf, snap.payload.data(), snap.payload.size());
        }
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_session_telemetry(const ws_session_t* session, ws_telemetry_t* out_telemetry) {
    clear_error();
    if (session == nullptr || !session->session || !session->world || out_telemetry == nullptr) {
        set_error("ws_session_telemetry: session and out_telemetry must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    if (out_telemetry->struct_size != 0U && out_telemetry->struct_size < sizeof(ws_telemetry_t)) {
        set_error("ws_session_telemetry: struct_size smaller than sizeof(ws_telemetry_t)");
        return WS_ERR_BUFFER_TOO_SMALL;
    }

    try {
        std::memset(out_telemetry, 0, sizeof(ws_telemetry_t));
        out_telemetry->struct_size = static_cast<uint32_t>(sizeof(ws_telemetry_t));

        const windsim::Snapshot snap = session->session->snapshot();
        out_telemetry->tick_rate_hz = session->session->scenario().tick_rate_hz;
        out_telemetry->tick = snap.common.tick;
        out_telemetry->time_s = snap.common.time_s;
        out_telemetry->state_hash = session->session->state_hash();
        out_telemetry->position = {snap.common.position.x, snap.common.position.y,
                                   snap.common.position.z};
        out_telemetry->attitude = {snap.common.attitude.w, snap.common.attitude.x,
                                   snap.common.attitude.y, snap.common.attitude.z};
        out_telemetry->velocity = {snap.common.velocity.x, snap.common.velocity.y,
                                   snap.common.velocity.z};
        out_telemetry->angular_velocity = {snap.common.angular_velocity.x,
                                           snap.common.angular_velocity.y,
                                           snap.common.angular_velocity.z};

        out_telemetry->groundspeed_ms = std::sqrt(snap.common.velocity.x * snap.common.velocity.x +
                                                  snap.common.velocity.y * snap.common.velocity.y);
        out_telemetry->vertical_speed_ms = snap.common.velocity.z;
        out_telemetry->altitude_msl_m = snap.common.position.z;

        const windsim::TerrainSample ts =
            session->world->terrain({snap.common.position.x, snap.common.position.y});
        out_telemetry->terrain_height_m = ts.height_m;
        out_telemetry->altitude_agl_m = snap.common.position.z - ts.height_m;

        const windsim::Vec3 queried_wind =
            session->world->wind(snap.common.position, snap.common.time_s);
        out_telemetry->ambient_wind_enu = {queried_wind.x, queried_wind.y, queried_wind.z};
        out_telemetry->flight_state = WS_FLIGHT_AIRBORNE;
        out_telemetry->inflation_progress = 1.0;
        out_telemetry->ground_contact = 0;
        out_telemetry->load_factor = 1.0;

        bool decoded_pg = false;
        if (snap.sport_id == "paragliding" &&
            (snap.payload.size() == 89U || snap.payload.size() == 131U ||
             snap.payload.size() == 164U || snap.payload.size() == 204U ||
             snap.payload.size() == 228U || snap.payload.size() == 238U ||
             snap.payload.size() == 246U)) {
            ws_paragliding_snapshot_v1_t pg{};
            if (ws_paragliding_snapshot_v1_unpack(snap.payload.data(), snap.payload.size(), &pg) ==
                WS_OK) {
                decoded_pg = true;
                out_telemetry->alpha_rad = pg.alpha_rad;
                out_telemetry->beta_rad = pg.beta_rad;
                out_telemetry->applied_brake_left = pg.smoothed_brake_left;
                out_telemetry->applied_brake_right = pg.smoothed_brake_right;
                out_telemetry->applied_weight_shift = pg.smoothed_weight_shift;
                out_telemetry->applied_speed_bar = pg.smoothed_speed_bar;
                out_telemetry->flight_state = pg.flight_state;
                out_telemetry->ground_contact = pg.ground_contact;
                out_telemetry->inflation_progress = pg.inflation_progress;
                out_telemetry->canopy_pitch_rad = pg.canopy_pitch_rad;
                out_telemetry->canopy_roll_rad = pg.canopy_roll_rad;
                out_telemetry->applied_riser_a = pg.smoothed_riser_a;
                out_telemetry->applied_run_throttle = pg.smoothed_run_throttle;
                if (snap.payload.size() >= 164U) {
                    out_telemetry->collapse_left = read_f64_le(snap.payload.data() + 131);
                    out_telemetry->collapse_right = read_f64_le(snap.payload.data() + 139);
                    out_telemetry->canopy_surge_rad = read_f64_le(snap.payload.data() + 147);
                    out_telemetry->turbulence_intensity = read_f64_le(snap.payload.data() + 155);
                    out_telemetry->turbulence_zone =
                        static_cast<ws_turbulence_zone_t>(snap.payload[163]);
                }
                if (snap.payload.size() >= 204U) {
                    out_telemetry->applied_big_ears = read_f64_le(snap.payload.data() + 164);
                    out_telemetry->applied_b_stall = read_f64_le(snap.payload.data() + 172);
                    out_telemetry->reserve = read_f64_le(snap.payload.data() + 180);
                    out_telemetry->load_factor = read_f64_le(snap.payload.data() + 188);
                    out_telemetry->harness_roll_rad = read_f64_le(snap.payload.data() + 196);
                }
                if (snap.payload.size() >= 228U) {
                    out_telemetry->stall_left = read_f64_le(snap.payload.data() + 204);
                    out_telemetry->stall_right = read_f64_le(snap.payload.data() + 212);
                    out_telemetry->spiral = read_f64_le(snap.payload.data() + 220);
                }
                if (snap.payload.size() >= 238U) {
                    out_telemetry->impact_ms = read_f64_le(snap.payload.data() + 228);
                    out_telemetry->landing_outcome =
                        static_cast<ws_landing_outcome_t>(snap.payload[236]);
                    out_telemetry->crash_cause = static_cast<ws_crash_cause_t>(snap.payload[237]);
                    out_telemetry->flight_ended = pg.touchdown;
                }
                if (snap.payload.size() >= 246U) {
                    out_telemetry->canopy_yaw_rad = read_f64_le(snap.payload.data() + 238);
                }
                if (snap.common.tick > 0U) {
                    out_telemetry->airspeed_ms = pg.airspeed_ms;
                    out_telemetry->ambient_wind_enu = pg.local_wind_enu;
                } else {
                    const windsim::Vec3 v_rel = snap.common.velocity - queried_wind;
                    out_telemetry->airspeed_ms = windsim::norm(v_rel);
                    const windsim::TurbulenceSample ts_init =
                        session->world->turbulence(snap.common.position, snap.common.time_s);
                    out_telemetry->turbulence_intensity = ts_init.intensity;
                    out_telemetry->turbulence_zone =
                        static_cast<ws_turbulence_zone_t>(ts_init.zone);
                }
            }
        }
        if (!decoded_pg) {
            const windsim::Vec3 v_rel = snap.common.velocity - queried_wind;
            out_telemetry->airspeed_ms = windsim::norm(v_rel);
        }

        // Wind projections along actual horizontal heading (positive headwind = against nose;
        // positive crosswind = blowing from right to left).
        const windsim::Vec3 fwd_enu = windsim::quat_rotate(snap.common.attitude, {1.0, 0.0, 0.0});
        const double horiz_norm = std::hypot(fwd_enu.x, fwd_enu.y);
        if (horiz_norm > 1e-9) {
            const double hx = fwd_enu.x / horiz_norm;
            const double hy = fwd_enu.y / horiz_norm;
            const double rx = hy;
            const double ry = -hx;
            out_telemetry->headwind_ms =
                -(out_telemetry->ambient_wind_enu.x * hx + out_telemetry->ambient_wind_enu.y * hy);
            out_telemetry->crosswind_ms =
                -(out_telemetry->ambient_wind_enu.x * rx + out_telemetry->ambient_wind_enu.y * ry);
        }

        // Air-relative sink rate: positive when descending relative to the local air mass.
        out_telemetry->sink_rate_ms =
            -(out_telemetry->vertical_speed_ms - out_telemetry->ambient_wind_enu.z);

        copy_cstr(out_telemetry->sport_id, sizeof(out_telemetry->sport_id),
                  std::string(session->session->sport_descriptor().sport_id));
        const windsim::WindField* wf = session->world->wind_field();
        copy_cstr(out_telemetry->wind_description, sizeof(out_telemetry->wind_description),
                  (wf != nullptr) ? wf->description() : std::string("none"));
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_session_query_terrain(const ws_session_t* session, double east_m, double north_m,
                                     ws_terrain_sample_t* out_sample) {
    clear_error();
    if (session == nullptr || !session->world || out_sample == nullptr) {
        set_error("ws_session_query_terrain: session and out_sample must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::TerrainSample ts = session->world->terrain({east_m, north_m});
    out_sample->height_m = ts.height_m;
    out_sample->normal = {ts.normal.x, ts.normal.y, ts.normal.z};
    out_sample->in_bounds = ts.in_bounds ? 1 : 0;
    return WS_OK;
}

ws_status_t ws_session_query_wind(const ws_session_t* session, ws_vec3_t pos_enu,
                                  ws_vec3_t* out_wind_enu) {
    clear_error();
    if (session == nullptr || !session->world || !session->session || out_wind_enu == nullptr) {
        set_error("ws_session_query_wind: session and out_wind_enu must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::Vec3 w =
        session->world->wind({pos_enu.x, pos_enu.y, pos_enu.z}, session->session->current_time_s());
    out_wind_enu->x = w.x;
    out_wind_enu->y = w.y;
    out_wind_enu->z = w.z;
    return WS_OK;
}

ws_status_t ws_session_query_turbulence(const ws_session_t* session, ws_vec3_t pos_enu,
                                        ws_turbulence_sample_t* out_sample) {
    clear_error();
    if (session == nullptr || !session->world || !session->session || out_sample == nullptr) {
        set_error("ws_session_query_turbulence: session and out_sample must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::TurbulenceSample ts = session->world->turbulence(
        {pos_enu.x, pos_enu.y, pos_enu.z}, session->session->current_time_s());
    out_sample->intensity = ts.intensity;
    out_sample->shear_ms = ts.shear_ms;
    out_sample->zone = static_cast<ws_turbulence_zone_t>(ts.zone);
    return WS_OK;
}

ws_status_t ws_session_thermal_count(const ws_session_t* session, size_t* out_count) {
    clear_error();
    if (session == nullptr || !session->world || out_count == nullptr) {
        set_error("ws_session_thermal_count: session and out_count must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::WindField* wf = session->world->wind_field();
    *out_count = (wf != nullptr) ? wf->thermal_count() : 0U;
    return WS_OK;
}

ws_status_t ws_session_query_thermal(const ws_session_t* session, size_t index, double altitude_m,
                                     ws_thermal_section_t* out_section) {
    clear_error();
    const windsim::WindField* wf =
        (session != nullptr && session->world) ? session->world->wind_field() : nullptr;
    if (wf == nullptr || !session->session || out_section == nullptr ||
        index >= wf->thermal_count()) {
        set_error("ws_session_query_thermal: invalid session, index or out_section");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::ThermalSection s =
        wf->thermal_section(index, altitude_m, session->session->current_time_s());
    out_section->center = {s.center.x, s.center.y, s.center.z};
    out_section->radius_m = s.radius_m;
    out_section->core_ms = s.core_ms;
    out_section->base_alt_m = s.base_alt_m;
    out_section->top_alt_m = s.top_alt_m;
    return WS_OK;
}

ws_status_t ws_session_query_thermal_info(const ws_session_t* session, size_t index,
                                          ws_thermal_info_t* out_info) {
    clear_error();
    const windsim::WindField* wf =
        (session != nullptr && session->world) ? session->world->wind_field() : nullptr;
    if (wf == nullptr || !session->session || out_info == nullptr || index >= wf->thermal_count()) {
        set_error("ws_session_query_thermal_info: invalid session, index or out_info");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::ThermalInfo i = wf->thermal_info(index, session->session->current_time_s());
    *out_info = {};
    copy_cstr(out_info->id, sizeof(out_info->id), i.id);
    out_info->ground = {i.ground.x, i.ground.y, i.ground.z};
    out_info->top_alt_m = i.top_alt_m;
    out_info->strength_ms = i.strength_ms;
    out_info->cloud = i.cloud;
    out_info->cloud_base = {i.cloud_base.x, i.cloud_base.y, i.cloud_base.z};
    out_info->is_main = i.main ? 1 : 0;
    out_info->observed = i.observed ? 1 : 0;
    out_info->flights = i.flights;
    out_info->pilots = i.pilots;
    return WS_OK;
}

#ifdef WINDSIM_WITH_PARAGLIDING

ws_status_t ws_session_load_routes(ws_session_t* session, const char* routes_json_path,
                                   size_t* out_count) {
    clear_error();
    if (session == nullptr || routes_json_path == nullptr || out_count == nullptr) {
        set_error("ws_session_load_routes: session, path and out_count must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    *out_count = 0U;
    try {
        auto routes =
            windsim::paragliding::load_routes(resolve_path(routes_json_path, session->search_dirs));
        session->routes = std::move(routes);
        session->tracker.reset();
        *out_count = session->routes.size();
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_VALIDATION;
    }
}

ws_status_t ws_session_route_info(const ws_session_t* session, size_t index,
                                  ws_route_info_t* out_info) {
    clear_error();
    if (session == nullptr || out_info == nullptr || index >= session->routes.size()) {
        set_error("ws_session_route_info: invalid session, index or out_info");
        return WS_ERR_INVALID_ARG;
    }
    const auto& r = session->routes[index];
    *out_info = {};
    copy_cstr(out_info->id, sizeof(out_info->id), r.id);
    copy_cstr(out_info->name, sizeof(out_info->name), r.name);
    out_info->level = r.level;
    out_info->turnpoint_count = r.turnpoints.size();
    out_info->distance_m = r.distance_m;
    out_info->required_glide = r.required_glide;
    out_info->climbs_needed = r.climbs_needed;
    return WS_OK;
}

ws_status_t ws_session_route_turnpoint(const ws_session_t* session, size_t route_index,
                                       size_t turnpoint_index, ws_turnpoint_t* out_turnpoint) {
    clear_error();
    if (session == nullptr || out_turnpoint == nullptr || route_index >= session->routes.size() ||
        turnpoint_index >= session->routes[route_index].turnpoints.size()) {
        set_error("ws_session_route_turnpoint: invalid session, index or out_turnpoint");
        return WS_ERR_INVALID_ARG;
    }
    const auto& tp = session->routes[route_index].turnpoints[turnpoint_index];
    *out_turnpoint = {};
    copy_cstr(out_turnpoint->name, sizeof(out_turnpoint->name), tp.name);
    out_turnpoint->kind = static_cast<ws_turnpoint_kind_t>(tp.kind);
    out_turnpoint->center = {tp.east_m, tp.north_m, tp.ground_m};
    out_turnpoint->radius_m = tp.radius_m;
    return WS_OK;
}

ws_status_t ws_session_select_route(ws_session_t* session, int64_t index) {
    clear_error();
    if (session == nullptr || !session->session ||
        (index >= 0 && static_cast<uint64_t>(index) >= session->routes.size())) {
        set_error("ws_session_select_route: invalid session or index");
        return WS_ERR_INVALID_ARG;
    }
    session->tracker.reset();
    if (index >= 0) {
        session->tracker.emplace(session->routes[static_cast<size_t>(index)]);
        track_route(*session);
    }
    return WS_OK;
}

ws_status_t ws_session_route_progress(const ws_session_t* session,
                                      ws_route_progress_t* out_progress) {
    clear_error();
    if (session == nullptr || out_progress == nullptr) {
        set_error("ws_session_route_progress: session and out_progress must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    *out_progress = {};
    if (!session->tracker) {
        return WS_OK;
    }
    const windsim::paragliding::RouteProgress p = session->tracker->progress();
    out_progress->active = 1;
    out_progress->started = p.started ? 1 : 0;
    out_progress->finished = p.finished ? 1 : 0;
    out_progress->next = p.next;
    out_progress->elapsed_s = p.elapsed_s;
    out_progress->distance_to_next_m = p.distance_to_next_m;
    out_progress->bearing_deg = p.bearing_deg;
    out_progress->remaining_m = p.remaining_m;
    out_progress->glide_to_next = p.glide_to_next;
    return WS_OK;
}

#else

namespace {
ws_status_t routes_unavailable() {
    set_error("Routes need a build with paragliding");
    return WS_ERR_UNKNOWN_SPORT;
}
}  // namespace

ws_status_t ws_session_load_routes(ws_session_t*, const char*, size_t*) {
    return routes_unavailable();
}
ws_status_t ws_session_route_info(const ws_session_t*, size_t, ws_route_info_t*) {
    return routes_unavailable();
}
ws_status_t ws_session_route_turnpoint(const ws_session_t*, size_t, size_t, ws_turnpoint_t*) {
    return routes_unavailable();
}
ws_status_t ws_session_select_route(ws_session_t*, int64_t) {
    return routes_unavailable();
}
ws_status_t ws_session_route_progress(const ws_session_t*, ws_route_progress_t*) {
    return routes_unavailable();
}

#endif

ws_status_t ws_session_query_lee_rotor(const ws_session_t* session, double east_m, double north_m,
                                       ws_lee_rotor_t* out_rotor) {
    clear_error();
    if (session == nullptr || !session->world || !session->session || out_rotor == nullptr) {
        set_error("ws_session_query_lee_rotor: session and out_rotor must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const windsim::WindField* wf = session->world->wind_field();
    const windsim::LeeRotorSection r =
        (wf != nullptr) ? wf->lee_rotor({east_m, north_m}, session->session->current_time_s())
                        : windsim::LeeRotorSection{};
    out_rotor->intensity = r.intensity;
    out_rotor->ground_m = r.ground_m;
    out_rotor->top_m = r.top_m;
    out_rotor->phase_rad = r.phase_rad;
    out_rotor->wavelength_m = r.wavelength_m;
    out_rotor->downwind = {r.downwind.x, r.downwind.y, r.downwind.z};
    return WS_OK;
}

ws_status_t ws_session_state_hash(const ws_session_t* session, uint64_t* out_hash) {
    clear_error();
    if (session == nullptr || !session->session || out_hash == nullptr) {
        set_error("ws_session_state_hash: session and out_hash must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    *out_hash = session->session->state_hash();
    return WS_OK;
}

ws_status_t ws_session_poll_events(ws_session_t* session, ws_event_t* out_events, size_t max_events,
                                   size_t* out_count) {
    clear_error();
    if (session == nullptr || !session->session || out_count == nullptr) {
        set_error("ws_session_poll_events: session and out_count must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const auto events = session->session->poll_events();
    const std::size_t n = (out_events != nullptr) ? std::min(events.size(), max_events) : 0U;
    for (std::size_t i = 0; i < n; ++i) {
        out_events[i].tick = events[i].tick;
        out_events[i].time_s = events[i].time_s;
        copy_cstr(out_events[i].type, sizeof(out_events[i].type), events[i].type);
        copy_cstr(out_events[i].message, sizeof(out_events[i].message), events[i].message);
        out_events[i].position = {events[i].position.x, events[i].position.y, events[i].position.z};
        out_events[i].value = events[i].value;
    }
    *out_count = n;
    return WS_OK;
}

ws_status_t ws_session_set_debug_flags(ws_session_t* session, uint32_t flags) {
    clear_error();
    if (session == nullptr) {
        set_error("ws_session_set_debug_flags: session is NULL");
        return WS_ERR_INVALID_ARG;
    }
    session->debug_flags = flags;
    return WS_OK;
}

uint32_t ws_session_get_debug_flags(const ws_session_t* session) {
    if (session == nullptr) {
        return WS_DEBUG_FLAG_NONE;
    }
    return session->debug_flags;
}

ws_status_t ws_session_export_recording_jsonl(const ws_session_t* session, char* out_buf,
                                              size_t buf_capacity, size_t* out_size) {
    clear_error();
    if (session == nullptr || !session->session || out_size == nullptr) {
        set_error("ws_session_export_recording_jsonl: session and out_size must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    try {
        const std::string jsonl = session->session->finalize_recording().to_jsonl();
        const std::size_t needed = jsonl.size() + 1U;
        *out_size = needed;
        if (out_buf == nullptr) {
            return WS_OK;
        }
        if (buf_capacity < needed) {
            set_error("ws_session_export_recording_jsonl: buffer too small");
            return WS_ERR_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, jsonl.data(), jsonl.size());
        out_buf[jsonl.size()] = '\0';
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_session_replay_jsonl(ws_session_t* session, const char* recording_jsonl,
                                    ws_replay_result_t* out_result) {
    clear_error();
    if (session == nullptr || !session->session || recording_jsonl == nullptr ||
        out_result == nullptr) {
        set_error("ws_session_replay_jsonl: invalid arguments");
        return WS_ERR_INVALID_ARG;
    }
    try {
        const windsim::Recording rec = windsim::Recording::from_jsonl(recording_jsonl);
        const windsim::ReplayResult res = session->session->replay(rec);
        std::memset(out_result, 0, sizeof(ws_replay_result_t));
        out_result->ok = res.ok ? 1 : 0;
        out_result->build_mismatch_warning = res.build_mismatch_warning ? 1 : 0;
        out_result->checkpoints_checked = res.checkpoints_checked;
        out_result->checkpoints_matched = res.checkpoints_matched;
        copy_cstr(out_result->message, sizeof(out_result->message), res.message);
        return WS_OK;
    } catch (const std::exception& ex) {
        set_error(ex.what());
        return WS_ERR_RUNTIME;
    }
}

ws_status_t ws_paragliding_command_pack(const ws_paragliding_command_t* cmd, uint8_t out_buf[16],
                                        size_t* out_size) {
    clear_error();
    if (cmd == nullptr || out_buf == nullptr) {
        set_error("ws_paragliding_command_pack: cmd and out_buf must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    auto quant = [](double v, double lo, double hi) -> int32_t {
        const double clamped = windsim::clamp(v, lo, hi);
        return static_cast<int32_t>(std::llround(clamped * kQuantScale));
    };
    write_i32_le(out_buf + 0, quant(cmd->brake_left, 0.0, 1.0));
    write_i32_le(out_buf + 4, quant(cmd->brake_right, 0.0, 1.0));
    write_i32_le(out_buf + 8, quant(cmd->weight_shift, -1.0, 1.0));
    write_i32_le(out_buf + 12, quant(cmd->speed_bar, 0.0, 1.0));
    if (out_size != nullptr) {
        *out_size = 16U;
    }
    return WS_OK;
}

ws_status_t ws_paragliding_command_v1_pack(const ws_paragliding_command_v1_t* cmd,
                                           uint8_t out_buf[28], size_t* out_size) {
    clear_error();
    if (cmd == nullptr || out_buf == nullptr) {
        set_error("ws_paragliding_command_v1_pack: cmd and out_buf must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    auto quant = [](double v, double lo, double hi) -> int32_t {
        const double clamped = windsim::clamp(v, lo, hi);
        return static_cast<int32_t>(std::llround(clamped * kQuantScale));
    };
    write_i32_le(out_buf + 0, quant(cmd->brake_left, 0.0, 1.0));
    write_i32_le(out_buf + 4, quant(cmd->brake_right, 0.0, 1.0));
    write_i32_le(out_buf + 8, quant(cmd->weight_shift, -1.0, 1.0));
    write_i32_le(out_buf + 12, quant(cmd->speed_bar, 0.0, 1.0));
    write_i32_le(out_buf + 16, quant(cmd->riser_a, 0.0, 1.0));
    write_i32_le(out_buf + 20, quant(cmd->run_throttle, -1.0, 1.0));
    write_i32_le(out_buf + 24, quant(cmd->ground_yaw_rate, -1.0, 1.0));
    if (out_size != nullptr) {
        *out_size = 28U;
    }
    return WS_OK;
}

ws_status_t ws_paragliding_command_v2_pack(const ws_paragliding_command_v2_t* cmd,
                                           uint8_t out_buf[40], size_t* out_size) {
    clear_error();
    if (cmd == nullptr || out_buf == nullptr) {
        set_error("ws_paragliding_command_v2_pack: cmd and out_buf must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    const ws_status_t base = ws_paragliding_command_v1_pack(&cmd->base, out_buf, nullptr);
    if (base != WS_OK) {
        return base;
    }
    auto quant = [](double v) -> int32_t {
        return static_cast<int32_t>(std::llround(windsim::clamp(v, 0.0, 1.0) * kQuantScale));
    };
    write_i32_le(out_buf + 28, quant(cmd->big_ears));
    write_i32_le(out_buf + 32, quant(cmd->b_stall));
    write_i32_le(out_buf + 36, quant(cmd->reserve));
    if (out_size != nullptr) {
        *out_size = 40U;
    }
    return WS_OK;
}

ws_status_t ws_paragliding_snapshot_unpack(const uint8_t* payload, size_t payload_size,
                                           ws_paragliding_snapshot_t* out_pg) {
    clear_error();
    if (payload == nullptr || out_pg == nullptr) {
        set_error("ws_paragliding_snapshot_unpack: payload and out_pg must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    if (payload_size != 89U && payload_size != 131U && payload_size != 164U &&
        payload_size != 204U && payload_size != 228U && payload_size != 238U &&
        payload_size != 246U) {
        set_error(
            "ws_paragliding_snapshot_unpack: expected 89, 131, 164, 204, 228, 238 or 246 "
            "bytes, got " +
            std::to_string(payload_size));
        return WS_ERR_INVALID_ARG;
    }
    out_pg->airspeed_ms = read_f64_le(payload + 0);
    out_pg->alpha_rad = read_f64_le(payload + 8);
    out_pg->beta_rad = read_f64_le(payload + 16);
    out_pg->vertical_speed_ms = read_f64_le(payload + 24);
    out_pg->smoothed_brake_left = read_f64_le(payload + 32);
    out_pg->smoothed_brake_right = read_f64_le(payload + 40);
    out_pg->smoothed_weight_shift = read_f64_le(payload + 48);
    out_pg->smoothed_speed_bar = read_f64_le(payload + 56);
    out_pg->local_wind_enu.x = read_f64_le(payload + 64);
    out_pg->local_wind_enu.y = read_f64_le(payload + 72);
    out_pg->local_wind_enu.z = read_f64_le(payload + 80);
    out_pg->touchdown = (payload[88] != 0U) ? 1 : 0;
    return WS_OK;
}

ws_status_t ws_paragliding_snapshot_v1_unpack(const uint8_t* payload, size_t payload_size,
                                              ws_paragliding_snapshot_v1_t* out_pg) {
    clear_error();
    if (payload == nullptr || out_pg == nullptr) {
        set_error("ws_paragliding_snapshot_v1_unpack: payload and out_pg must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    if (payload_size != 89U && payload_size != 131U && payload_size != 164U &&
        payload_size != 204U && payload_size != 228U && payload_size != 238U &&
        payload_size != 246U) {
        set_error(
            "ws_paragliding_snapshot_v1_unpack: expected 89, 131, 164, 204, 228, 238 or 246 "
            "bytes, got " +
            std::to_string(payload_size));
        return WS_ERR_INVALID_ARG;
    }
    out_pg->airspeed_ms = read_f64_le(payload + 0);
    out_pg->alpha_rad = read_f64_le(payload + 8);
    out_pg->beta_rad = read_f64_le(payload + 16);
    out_pg->vertical_speed_ms = read_f64_le(payload + 24);
    out_pg->smoothed_brake_left = read_f64_le(payload + 32);
    out_pg->smoothed_brake_right = read_f64_le(payload + 40);
    out_pg->smoothed_weight_shift = read_f64_le(payload + 48);
    out_pg->smoothed_speed_bar = read_f64_le(payload + 56);
    out_pg->local_wind_enu.x = read_f64_le(payload + 64);
    out_pg->local_wind_enu.y = read_f64_le(payload + 72);
    out_pg->local_wind_enu.z = read_f64_le(payload + 80);
    out_pg->touchdown = (payload[88] != 0U) ? 1 : 0;
    if (payload_size >= 131U) {
        out_pg->flight_state = static_cast<ws_flight_state_t>(payload[89]);
        out_pg->ground_contact = (payload[90] != 0U) ? 1 : 0;
        out_pg->inflation_progress = read_f64_le(payload + 91);
        out_pg->canopy_pitch_rad = read_f64_le(payload + 99);
        out_pg->canopy_roll_rad = read_f64_le(payload + 107);
        out_pg->smoothed_riser_a = read_f64_le(payload + 115);
        out_pg->smoothed_run_throttle = read_f64_le(payload + 123);
    } else {
        out_pg->flight_state = out_pg->touchdown ? WS_FLIGHT_TOUCHDOWN : WS_FLIGHT_AIRBORNE;
        out_pg->ground_contact = out_pg->touchdown;
        out_pg->inflation_progress = out_pg->touchdown ? 0.0 : 1.0;
        out_pg->canopy_pitch_rad = 0.0;
        out_pg->canopy_roll_rad = 0.0;
        out_pg->smoothed_riser_a = 0.0;
        out_pg->smoothed_run_throttle = 0.0;
    }
    return WS_OK;
}

ws_status_t ws_drift_point_command_pack(const ws_drift_point_command_t* cmd, uint8_t out_buf[12],
                                        size_t* out_size) {
    clear_error();
    if (cmd == nullptr || out_buf == nullptr) {
        set_error("ws_drift_point_command_pack: cmd and out_buf must be non-NULL");
        return WS_ERR_INVALID_ARG;
    }
    auto quant = [](double v) -> int32_t {
        return static_cast<int32_t>(std::llround(v * kQuantScale));
    };
    write_i32_le(out_buf + 0, quant(cmd->gain));
    write_i32_le(out_buf + 4, quant(cmd->nudge_east_ms));
    write_i32_le(out_buf + 8, quant(cmd->nudge_north_ms));
    if (out_size != nullptr) {
        *out_size = 12U;
    }
    return WS_OK;
}

void ws_session_destroy(ws_session_t* session) {
    delete session;
}

const char* ws_last_error(void) {
    return g_last_error.c_str();
}

}  // extern "C"
