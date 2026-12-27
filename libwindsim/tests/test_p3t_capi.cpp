// Site thermals and routes through the C API, on the synthetic fixture site (P3T-C1, P3T-D3).
#include "windsim/capi/windsim.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << " (" << ws_last_error() << ")\n";
        ++g_failures;
    }
}

const std::string kRepo = std::filesystem::path(WINDSIM_SOURCE_DIR).generic_string();

std::string wind(const std::string& thermals, const std::string& more = "") {
    return R"({"type": "synthetic_soaring", "from_deg": 180, "speed_ms": 3.0, "surface_layer": true, )" +
           more + R"("thermals": {)" + thermals + "}}";
}

ws_session_t* create(const std::string& wind_json, double x = 0.0, double y = 0.0,
                     double z = 700.0) {
    const std::string json =
        R"({"sport_id": "paragliding", "start_mode": "airborne", "base_dir": ")" + kRepo +
        R"(", "site": {"id": "romaniere-synthetic", "manifest": "tests/fixtures/sites/romaniere-synthetic/manifest.json"},
        "equipment": {"file": "equipment/paragliding/generic-en-b-p0.json"},
        "simulation": {"tick_rate_hz": 1000, "integrator": "rk4", "seed": 1},
        "wind": )" +
        wind_json + R"(, "initial_state": {"position_m": [)" + std::to_string(x) + "," +
        std::to_string(y) + "," + std::to_string(z) +
        R"(], "heading_deg": 180, "airspeed_ms": 10.0}})";
    ws_session_t* s = nullptr;
    expect(ws_session_create(WINDSIM_API_VERSION_MAJOR, json.c_str(), &s) == WS_OK && s != nullptr,
           "Create a session on the fixture site");
    return s;
}

std::string recording(const ws_session_t* s) {
    size_t size = 0;
    ws_session_export_recording_jsonl(s, nullptr, 0, &size);
    std::string out(size, '\0');
    ws_session_export_recording_jsonl(s, out.data(), out.size(), &size);
    return out;
}

const std::string kFile = R"("file": "thermal/thermals.json", )";

void test_thermal_file_and_replay() {
    for (const std::string mode : {"steady", "living", "erratic", "random"}) {
        const std::string json =
            wind(kFile + R"("predictability": ")" + mode + R"(", "seed": 5, "month": 6)",
                 R"("intensity": "normal", )");
        ws_session_t* s = create(json);
        if (s == nullptr) {
            return;
        }
        size_t n = 0;
        expect(ws_session_thermal_count(s, &n) == WS_OK && n > 0U, mode + ": has thermals");
        expect(ws_session_step(s, 12000, nullptr) == WS_OK, mode + ": flies 12 s");
        uint64_t h1 = 0;
        ws_session_state_hash(s, &h1);

        const std::string rec = recording(s);
        ws_replay_result_t rep{};
        ws_session_t* other = create(json);
        expect(ws_session_replay_jsonl(other, rec.c_str(), &rep) == WS_OK && rep.ok == 1 &&
                   rep.checkpoints_checked > 0U &&
                   rep.checkpoints_checked == rep.checkpoints_matched,
               mode + ": the replay matches");
        uint64_t h2 = 0;
        ws_session_state_hash(other, &h2);
        expect(h1 == h2, mode + ": same day, same flight");
        // The recording names the thermal file by its hash.
        const std::string key = "\"wind_case_sha256\":\"";
        const size_t at = rec.find(key);
        expect(at != std::string::npos && rec[at + key.size()] != '"',
               mode + ": the thermal file is recorded");
        ws_session_destroy(other);
        ws_session_destroy(s);
    }
}

void test_thermal_info() {
    ws_session_t* s = create(wind(kFile + R"("predictability": "steady")"));
    if (s == nullptr) {
        return;
    }
    size_t n = 0;
    ws_session_thermal_count(s, &n);
    expect(n == 2U, "Steady shows the two main thermals of the fixture");
    ws_thermal_info_t info{};
    expect(ws_session_query_thermal_info(s, 0, &info) == WS_OK &&
               std::string(info.id) == "west-spur" && info.is_main == 1 && info.observed == 0 &&
               info.flights == 0U && info.cloud == 1.0 && info.cloud_base.z > 1000.0,
           "Thermal information names its source and evidence");
    ws_vec3_t up{};
    ws_thermal_section_t sec{};
    ws_session_query_thermal(s, 0, 800.0, &sec);
    ws_session_query_wind(s, sec.center, &up);
    expect(up.z > 1.8, "The air climbs where the section says");
    expect(ws_session_query_thermal_info(s, n, &info) == WS_ERR_INVALID_ARG, "Bad index refused");
    expect(ws_session_set_wind(s, wind(R"("file": "thermal/none.json")").c_str()) != WS_OK,
           "A missing thermal file is an error");
    expect(
        ws_session_set_wind(s, wind(R"("predictability": "living", "seed": 3)").c_str()) == WS_OK &&
            ws_session_thermal_count(s, &n) == WS_OK && n >= 1U,
        "Without a file the generic sources live too");
    ws_session_destroy(s);
}

void test_directional_index() {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "windsim-library-test" / "wind";
    std::filesystem::create_directories(dir);
    const std::string grid =
        kRepo + "/tests/fixtures/sites/romaniere-synthetic/wind/southerly_6p5ms_synthetic.wsgrid";
    std::ofstream(dir / "library.json")
        << R"({"schema_version": 0, "cases": [{"from_deg": 180, "speed_ms": 6.5, "wsgrid": ")"
        << grid << R"("}]})";
    ws_session_t* s = create(R"({"type": "directional_library", "index": ")" +
                             (dir / "library.json").generic_string() +
                             R"(", "from_deg": 180, "speed_ms": 3.25})");
    if (s != nullptr) {
        ws_vec3_t half{};
        ws_vec3_t full{};
        const ws_vec3_t p{50.0, -100.0, 300.0};
        ws_session_query_wind(s, p, &half);
        expect(ws_session_set_wind(
                   s, (R"({"type": "gridded", "wsgrid": ")" + grid + "\"}").c_str()) == WS_OK,
               "Load the grid itself");
        ws_session_query_wind(s, p, &full);
        expect(full.y > 1.0 && std::abs(half.y - 0.5 * full.y) < 1e-9 &&
                   std::abs(half.z - 0.5 * full.z) < 1e-9,
               "The library scales its grid to the wanted speed");
        ws_session_destroy(s);
    }
    std::filesystem::remove_all(dir.parent_path());
}

void test_route() {
    const std::string still = R"({"type": "uniform", "from_deg": 0, "speed_ms": 0})";
    // Start north of the launch cylinder, flying south towards the landing.
    ws_session_t* s = create(still, 30.0, 0.0, 420.0);
    ws_session_t* plain = create(still, 30.0, 0.0, 420.0);
    if (s == nullptr || plain == nullptr) {
        return;
    }
    size_t n = 0;
    expect(ws_session_load_routes(s, "sports/paragliding/routes.json", &n) == WS_OK && n == 1U,
           "The routes of the site load");
    ws_route_info_t info{};
    expect(ws_session_route_info(s, 0, &info) == WS_OK && info.level == 1 &&
               info.turnpoint_count == 3U && std::string(info.id) == "ridge-and-land",
           "Route information");
    ws_turnpoint_t tp{};
    expect(ws_session_route_turnpoint(s, 0, 2, &tp) == WS_OK && tp.kind == WS_TURNPOINT_GOAL &&
               tp.radius_m == 120.0,
           "The last turnpoint is the goal");
    expect(ws_session_route_turnpoint(s, 0, 3, &tp) == WS_ERR_INVALID_ARG, "No fourth turnpoint");
    ws_route_progress_t p{};
    expect(ws_session_route_progress(s, &p) == WS_OK && p.active == 0, "No route selected yet");
    expect(ws_session_select_route(s, 0) == WS_OK, "Select the route");
    ws_session_route_progress(s, &p);
    expect(p.active == 1 && p.started == 0 && p.next == 0U, "Waiting for the start");
    // Uneven steps, as a host with a varying frame rate would ask for.
    for (int i = 0; i < 100; ++i) {
        ws_session_step(s, i % 3 == 0 ? 137U : 63U, nullptr);
    }
    uint64_t ticks = 34U * 137U + 66U * 63U;
    ws_session_step(plain, ticks, nullptr);
    uint64_t h1 = 0;
    uint64_t h2 = 1;
    ws_session_state_hash(s, &h1);
    ws_session_state_hash(plain, &h2);
    expect(h1 == h2, "Following a route never changes the flight");
    ws_session_route_progress(s, &p);
    expect(p.started == 1 && p.next == 1U && p.elapsed_s > 0.5 && p.elapsed_s < 9.0,
           "Leaving the start cylinder starts the clock");
    expect(p.distance_to_next_m > 0.0 && p.bearing_deg > 180.0 && p.remaining_m > 500.0,
           "Distance and bearing to the next turnpoint");
    ws_session_reset(s);
    ws_session_route_progress(s, &p);
    expect(p.started == 0 && p.active == 1, "A restart keeps the route and clears its progress");
    expect(ws_session_select_route(s, 1) == WS_ERR_INVALID_ARG &&
               ws_session_select_route(s, -1) == WS_OK,
           "Route selection checks its index");
    ws_session_destroy(plain);
    ws_session_destroy(s);
}

}  // namespace

int main() {
    test_thermal_file_and_replay();
    test_thermal_info();
    test_directional_index();
    test_route();
    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "test_p3t_capi PASSED\n";
    return 0;
}
