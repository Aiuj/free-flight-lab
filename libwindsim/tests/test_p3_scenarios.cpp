// The P3 scenario presets load and give the same flight every time (P3-C1, P3-A1).
#include "windsim/capi/windsim.h"

#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr uint64_t kLaunchTicks = 6000;
constexpr uint64_t kFlightTicks = 24000;

struct Flight {
    bool ok = false;
    uint64_t hash = 0;
    std::string error;
};

bool step(ws_session_t* s, uint64_t ticks, double launch) {
    ws_paragliding_command_v1_t c{};
    c.brake_left = 0.1;
    c.brake_right = 0.1;
    c.riser_a = launch;
    c.run_throttle = launch;
    uint8_t bytes[64]{};
    ws_command_t cmd{};
    if (ws_paragliding_command_v1_pack(&c, bytes, &cmd.size) != WS_OK) {
        return false;
    }
    cmd.sport_id = "paragliding";
    cmd.schema_version = WS_PARAGLIDING_COMMAND_SCHEMA_V1;
    cmd.data = bytes;
    return ws_session_step(s, ticks, &cmd) == WS_OK;
}

Flight fly(const std::string& path) {
    Flight out;
    ws_session_t* s = nullptr;
    // Scenario commands belong to the host, so launch here: inflate and run, then fly at trim.
    out.ok = ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR, path.c_str(), &s) == WS_OK &&
             step(s, kLaunchTicks, 1.0) && step(s, kFlightTicks, 0.0) &&
             ws_session_state_hash(s, &out.hash) == WS_OK;
    if (!out.ok) {
        out.error = ws_last_error();
    }
    ws_session_destroy(s);
    return out;
}

}  // namespace

int main() {
    const std::filesystem::path repo(WINDSIM_SOURCE_DIR);
    if (!std::filesystem::exists(repo / "sites/romaniere-barres-rouges/manifest.json")) {
        std::cout << "SKIP: the local site package is not built\n";
        return 77;
    }
    std::vector<std::string> names{"calm-morning", "spring-thermal", "strong-ridge"};
    if (std::filesystem::exists(repo / "sites/romaniere-barres-rouges/wind/library.json")) {
        names.emplace_back("wind-library");
    }
    std::vector<std::future<Flight>> flights;
    for (const std::string& name : names) {
        const std::string path =
            (repo / "scenarios" / ("romaniere-p3-" + name + ".json")).generic_string();
        for (int i = 0; i < 2; ++i) {
            flights.push_back(std::async(std::launch::async, fly, path));
        }
    }
    int failures = 0;
    std::vector<uint64_t> hashes;
    for (size_t i = 0; i < names.size(); ++i) {
        const Flight a = flights[2 * i].get();
        const Flight b = flights[2 * i + 1].get();
        bool ok = a.ok && b.ok && a.hash == b.hash;
        for (const uint64_t other : hashes) {
            ok = ok && a.hash != other;  // Different weather, different flight
        }
        hashes.push_back(a.hash);
        std::cout << (ok ? "[ok] " : "[FAIL] ") << names[i] << ' ' << a.error << b.error << '\n';
        failures += ok ? 0 : 1;
    }
    return failures == 0 ? 0 : 1;
}
