// The breeze of a lake through the C API (P4-B1), and the P4 scenarios of Annecy.
#include "windsim/capi/windsim.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << " (" << ws_last_error() << ")\n";
        ++g_failures;
    }
}

ws_vec3_t wind_at(const ws_session_t* s, double x, double y, double z) {
    ws_vec3_t out{};
    check(ws_session_query_wind(s, ws_vec3_t{x, y, z}, &out) == WS_OK, "Wind query");
    return out;
}

void test_small_lake() {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "windsim-test-p4-capi";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "lake.json") << R"({"schema_version": 0, "surface_m": 100.0,
               "squares_east_north_size_m": [[-1500, -1500, 3000]]})";
    const std::string breeze =
        R"("breeze": {"lake": "lake.json", "hour": 15, "month": 7, "slope_ms": 0})";
    const std::string calm = R"({"type": "uniform", "from_deg": 0, "speed_ms": 0})";
    const std::string blows =
        R"({"type": "uniform", "from_deg": 0, "speed_ms": 0, )" + breeze + "}";
    const std::string scenario = R"({"sport_id": "paragliding", "start_mode": "airborne",
        "terrain_height_m": 100.0, "base_dir": ")" +
                                 dir.generic_string() + R"(", "wind": )" + blows +
                                 R"(, "initial_state": {"position_m": [1800, 0, 400],
                                 "heading_deg": 0, "airspeed_ms": 10}})";
    ws_session_t* s = nullptr;
    check(ws_session_create(WINDSIM_API_VERSION_MAJOR, scenario.c_str(), &s) == WS_OK, "Session");
    if (s == nullptr) {
        return;
    }
    check(wind_at(s, 1800.0, 0.0, 160.0).x > 2.0, "The lake blows onto its east shore");
    check(ws_session_set_wind(s, calm.c_str()) == WS_OK, "Breeze off");
    check(wind_at(s, 1800.0, 0.0, 160.0).x == 0.0, "No breeze without the key");
    check(ws_session_set_wind(s, blows.c_str()) == WS_OK, "Breeze on again");
    const std::string wrong =
        R"({"type": "uniform", "breeze": {"lake": "missing.json", "hour": 15}})";
    check(ws_session_set_wind(s, wrong.c_str()) != WS_OK, "A missing lake file is an error");
    check(ws_session_set_wind(s, R"({"type": "uniform", "breeze": {}})") != WS_OK, "No lake named");
    check(wind_at(s, 1800.0, 0.0, 160.0).x > 2.0, "An error leaves the wind as it was");
    ws_session_destroy(s);
}

uint64_t fly(const std::string& path, double* seconds) {
    ws_session_t* s = nullptr;
    uint64_t hash = 0;
    check(ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR, path.c_str(), &s) == WS_OK, path);
    if (s == nullptr) {
        return 0;
    }
    ws_paragliding_command_v1_t c{};
    c.brake_left = c.brake_right = 0.1;
    uint8_t bytes[64]{};
    ws_command_t cmd{};
    const auto start = std::chrono::steady_clock::now();
    for (const double launch : {1.0, 0.0}) {
        c.riser_a = c.run_throttle = launch;
        ws_paragliding_command_v1_pack(&c, bytes, &cmd.size);
        cmd.sport_id = "paragliding";
        cmd.schema_version = WS_PARAGLIDING_COMMAND_SCHEMA_V1;
        cmd.data = bytes;
        check(ws_session_step(s, launch > 0.0 ? 6000 : 24000, &cmd) == WS_OK, "Step");
    }
    *seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    ws_session_state_hash(s, &hash);
    ws_session_destroy(s);
    return hash;
}

void test_annecy() {
    const std::filesystem::path repo(WINDSIM_SOURCE_DIR);
    for (const char* name : {"p4-lake-breeze", "p4-wind-library"}) {
        const auto site = repo / "sites/annecy-planfait";
        const bool library = std::string(name) == "p4-wind-library";
        if (!std::filesystem::exists(site / "terrain/lake.json") ||
            (library && !std::filesystem::exists(site / "wind/library.json"))) {
            std::cout << name << ": not built here, not flown\n";
            continue;
        }
        const std::string path =
            (repo / "scenarios" / (std::string("annecy-planfait-") + name + ".json"))
                .generic_string();
        double seconds = 0.0;
        const uint64_t a = fly(path, &seconds);
        const uint64_t b = fly(path, &seconds);
        check(a != 0U && a == b, std::string(name) + ": the same flight every time");
        std::cout << name << ": 30 s flown in " << seconds << " s\n";
    }
}

}  // namespace

int main() {
    test_small_lake();
    test_annecy();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_p4_capi PASSED\n";
    return 0;
}
