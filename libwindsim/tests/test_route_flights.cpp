// Flies every route of a site in the steady mode with a simple autopilot, through the C API only
// (P3T-D2, P3T-D3, P4-A4). It proves that the routes can be finished with the thermals of the site.
// Arguments: the site id, romaniere-barres-rouges by default.
// Skipped when the site package is not built on this machine.
#include "windsim/capi/windsim.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Site {
    const char* id;
    double from_deg;
    double start[3];  // In the slope lift just above the launch
    int max_flight_s;
    int routes;  // Three found routes, and the circuits of the site after them
};
constexpr Site kSites[] = {{"romaniere-barres-rouges", 180.0, {0.0, -10.0, 305.0}, 3000, 3},
                           {"annecy-planfait", 260.0, {-10.0, 0.0, 1005.0}, 14400, 5},
                           {"moustiers-verdon", 265.0, {1920.0, 953.0, 1458.0}, 10800, 6},
                           {"aiguines-verdon", 250.0, {428.0, -483.0, 1064.0}, 10800, 6}};

struct Outcome {
    bool ok = false;
    std::string log;
};

double wrap(double a) {
    return std::remainder(a, 2.0 * kPi);
}

Outcome fly(const std::string& repo, const Site& site, int64_t index, bool realistic) {
    std::ostringstream log;
    // The weather is the steady mode of the game.
    std::ostringstream place;
    place << R"("from_deg": )" << site.from_deg;
    const std::string from = place.str();
    place.str("");
    place << "[" << site.start[0] << ", " << site.start[1] << ", " << site.start[2]
          << R"(], "heading_deg": )" << site.from_deg;
    const std::string start = place.str();
    const std::string id = site.id;
    const std::string json =
        R"({"sport_id": "paragliding", "start_mode": "airborne", "base_dir": ")" + repo +
        R"(", "site": {"id": ")" + id + R"(", "manifest": "sites/)" + id + R"(/manifest.json"},
        "equipment": {"file": "equipment/paragliding/generic-en-b-p0.json"},
        "simulation": {"tick_rate_hz": 1000, "integrator": "rk4", "seed": 1},
        "wind": {"type": "synthetic_soaring", )" +
        from + (realistic ? R"(, "slope_lift": "realistic")" : "") + R"(, "speed_ms": 2.5,
                 "surface_layer": true, "intensity": "light",
                 "thermals": {"file": "thermal/thermals.json", "predictability": "steady"}},
        "initial_state": {"position_m": )" +
        start + R"(, "airspeed_ms": 10.0}})";
    ws_session_t* s = nullptr;
    size_t count = 0;
    if (ws_session_create(WINDSIM_API_VERSION_MAJOR, json.c_str(), &s) != WS_OK ||
        ws_session_load_routes(s, "sports/paragliding/routes.json", &count) != WS_OK ||
        ws_session_select_route(s, index) != WS_OK) {
        log << "cannot start: " << ws_last_error() << "\n";
        ws_session_destroy(s);
        return {false, log.str()};
    }
    ws_route_info_t info{};
    ws_session_route_info(s, static_cast<size_t>(index), &info);
    log << info.id << ": ";

    ws_turnpoint_t goal{};
    ws_session_route_turnpoint(s, static_cast<size_t>(index), info.turnpoint_count - 1U, &goal);
    int climbs = 0;
    int64_t circling = -1;
    bool ok = false;
    double last_error = 0.0;
    double climb_from_m = 0.0;  // Checked every 5 minutes, to end a flight that goes nowhere
    double climb_from_s = 0.0;
    for (int step = 0; step < site.max_flight_s * 10; ++step) {
        ws_telemetry_t t{};
        t.struct_size = sizeof(t);
        ws_session_telemetry(s, &t);
        ws_route_progress_t p{};
        ws_session_route_progress(s, &p);
        if (p.finished != 0) {
            log << "finished in " << static_cast<int>(p.elapsed_s) << " s with " << climbs
                << " climbs\n";
            ok = true;
            break;
        }
        if (t.flight_ended != 0 || t.altitude_agl_m < 1.0) {
            log << "landed out at " << t.position.x << ", " << t.position.y << " after " << t.time_s
                << " s, before turnpoint " << p.next << "\n";
            break;
        }
        ws_turnpoint_t tp{};
        ws_session_route_turnpoint(s, static_cast<size_t>(index), p.next, &tp);

        double aim_e = tp.center.x - t.position.x;
        double aim_n = tp.center.y - t.position.y;
        // Climb when the way on does not work out from here with 30 % in hand.
        const double to_tp = std::hypot(aim_e, aim_n);
        const double tp_to_goal =
            std::hypot(goal.center.x - tp.center.x, goal.center.y - tp.center.y);
        const double arrival = t.position.z - to_tp / 5.0 - tp.center.z;
        const double at_goal = t.position.z - to_tp / 5.0 - tp_to_goal / 4.5 - goal.center.z;
        const bool enough = (p.next + 1U == info.turnpoint_count)
                                ? arrival > 0.0
                                : arrival > 60.0 && at_goal > 40.0;
        size_t n = 0;
        ws_session_thermal_count(s, &n);
        if (circling < 0 && !enough && info.climbs_needed > 0) {
            double best = 900.0;
            for (size_t i = 0; i < n; ++i) {
                ws_thermal_section_t sec{};
                ws_session_query_thermal(s, i, t.position.z, &sec);
                const double d =
                    std::hypot(sec.center.x - t.position.x, sec.center.y - t.position.y);
                if (d < best && t.position.z > sec.base_alt_m + 20.0 &&
                    t.position.z < sec.base_alt_m + 0.5 * (sec.top_alt_m - sec.base_alt_m)) {
                    best = d;
                    circling = static_cast<int64_t>(i);
                }
            }
            climbs += circling >= 0 ? 1 : 0;
        }
        if (circling < 0) {
            climb_from_m = -1.0e9;
            climb_from_s = t.time_s;
        } else if (t.time_s > climb_from_s + 300.0) {
            if (t.position.z < climb_from_m + 20.0) {
                log << "does not climb, ";
                break;
            }
            climb_from_m = t.position.z;
            climb_from_s = t.time_s;
        }
        const double air_e = t.velocity.x - t.ambient_wind_enu.x;
        const double air_n = t.velocity.y - t.ambient_wind_enu.y;
        const double course = std::atan2(air_e, air_n);
        double wanted = 0.0;
        if (circling >= 0) {
            ws_thermal_section_t sec{};
            ws_session_query_thermal(s, static_cast<size_t>(circling), t.position.z, &sec);
            const double depth = sec.top_alt_m - sec.base_alt_m;
            if (t.position.z > sec.base_alt_m + 0.65 * depth) {
                log << "top " << static_cast<int>(t.position.z) << " m at "
                    << static_cast<int>(t.time_s) << " s, ";
                circling = -1;
                continue;
            }
            // A right-hand circle of 32 m around the centre.
            const double de = t.position.x - sec.center.x;
            const double dn = t.position.y - sec.center.y;
            const double r = std::hypot(de, dn);
            const double out = std::atan2(de, dn);
            wanted = out + 0.5 * kPi + std::atan((r - 32.0) / 22.0);
        } else {
            // Hold the track to the turnpoint against the wind.
            const double track = std::atan2(aim_e, aim_n);
            const double cross =
                t.ambient_wind_enu.x * std::cos(track) - t.ambient_wind_enu.y * std::sin(track);
            wanted = track - std::asin(std::fmax(-0.8, std::fmin(0.8, cross / 9.0)));
        }
        const double error = wrap(wanted - course);
        const double rate = (error - last_error) / 0.1;
        last_error = error;
        double turn = 0.9 * error + 0.5 * std::fmax(-1.0, std::fmin(1.0, rate));
        turn = std::fmax(-0.8, std::fmin(0.8, turn));
        ws_paragliding_command_v2_t c{};
        c.base.brake_left = 0.08 + 0.45 * std::fmax(0.0, -turn);
        c.base.brake_right = 0.08 + 0.45 * std::fmax(0.0, turn);
        c.base.weight_shift = turn;
        uint8_t bytes[40]{};
        size_t size = 0;
        ws_paragliding_command_v2_pack(&c, bytes, &size);
        const ws_command_t cmd{"paragliding", WS_PARAGLIDING_COMMAND_SCHEMA_V2, bytes, size};
        if (ws_session_step(s, 100, &cmd) != WS_OK) {
            log << ws_last_error() << "\n";
            break;
        }
    }
    if (!ok) {
        ws_telemetry_t t{};
        t.struct_size = sizeof(t);
        ws_session_telemetry(s, &t);
        log << "stopped at " << t.position.x << ", " << t.position.y << ", " << t.position.z
            << " after " << t.time_s << " s, circling " << circling << "\n";
    }
    ws_session_destroy(s);
    return {ok, log.str()};
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path root(WINDSIM_SOURCE_DIR);
    const std::string id = argc > 1 ? argv[1] : kSites[0].id;
    // By hand only: the routes are rated for the easy slope lift (ADR-0034).
    const bool realistic = argc > 2 && std::string(argv[2]) == "realistic";
    const Site* chosen = nullptr;
    for (const Site& s : kSites) {
        chosen = id == s.id ? &s : chosen;
    }
    if (chosen == nullptr) {
        std::cout << "[FAIL] unknown site " << id << "\n";
        return 1;
    }
    const std::filesystem::path site = root / "sites" / id;
    if (!std::filesystem::exists(site / "sports" / "paragliding" / "routes.json") ||
        !std::filesystem::exists(site / "thermal" / "thermals.json")) {
        std::cout << "SKIPPED: the thermals and routes of " << id << " are not built here\n";
        return 77;
    }
    const std::string repo = root.generic_string();
#ifndef NDEBUG
    if (chosen->routes > 3) {
        std::cout << "SKIPPED: hours of flight take too long without optimisation\n";
        return 77;
    }
#endif
    const int kRoutes = chosen->routes;
    std::vector<Outcome> results(static_cast<std::size_t>(kRoutes));
    std::vector<std::thread> threads;
    for (int i = 0; i < kRoutes; ++i) {
        threads.emplace_back(
            [&, i] { results[static_cast<size_t>(i)] = fly(repo, *chosen, i, realistic); });
    }
    for (std::thread& t : threads) {
        t.join();
    }
    bool ok = true;
    for (const Outcome& r : results) {
        std::cout << (r.ok ? "" : "[FAIL] ") << r.log;
        ok = ok && r.ok;
    }
    return ok ? 0 : 1;
}
