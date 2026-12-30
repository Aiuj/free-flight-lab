#include "windsim/capi/windsim.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

std::filesystem::path find_repo_root() {
#ifdef WINDSIM_SOURCE_DIR
    return std::filesystem::path(WINDSIM_SOURCE_DIR);
#else
    return std::filesystem::current_path();
#endif
}

#ifdef WINDSIM_WITH_PARAGLIDING

void test_synthetic_ridge_vs_uniform_runtime_switch() {
    const std::filesystem::path repo = find_repo_root();
    const std::filesystem::path scenario_path = repo / "scenarios" / "romaniere-ridge-soar.json";
    expect(std::filesystem::exists(scenario_path),
           "Synthetic scenario exists: " + scenario_path.string());

    ws_session_t* session = nullptr;
    ws_status_t st = ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR,
                                                 scenario_path.string().c_str(), &session);
    expect(st == WS_OK && session != nullptr,
           std::string("Create synthetic ridge session: ") + ws_last_error());
    if (session == nullptr) {
        return;
    }

    uint64_t hash0 = 0;
    expect(ws_session_state_hash(session, &hash0) == WS_OK, "Initial state hash succeeds");

    // Pack steady trim-brake command
    ws_paragliding_command_t pg_cmd{0.15, 0.15, 0.0, 0.0};
    uint8_t cmd_bytes[16]{};
    size_t cmd_size = 0;
    expect(ws_paragliding_command_pack(&pg_cmd, cmd_bytes, &cmd_size) == WS_OK && cmd_size == 16U,
           "Pack paragliding command");
    ws_command_t cmd{"paragliding", 0U, cmd_bytes, cmd_size};

    // Pass 1: synthetic ridge wind for 10 seconds (stays on windward slope before crest)
    expect(ws_session_step(session, 10000, &cmd) == WS_OK, "Step 10s in synthetic ridge wind");
    ws_telemetry_t tel_ridge{};
    tel_ridge.struct_size = sizeof(ws_telemetry_t);
    expect(ws_session_telemetry(session, &tel_ridge) == WS_OK, "Telemetry after ridge pass");
    const uint64_t ridge_hash_1 = tel_ridge.state_hash;

    // Export recording before switching wind
    size_t rec_size = 0;
    expect(
        ws_session_export_recording_jsonl(session, nullptr, 0, &rec_size) == WS_OK && rec_size > 0,
        "Export recording size");
    std::string rec_jsonl(rec_size, '\0');
    expect(ws_session_export_recording_jsonl(session, rec_jsonl.data(), rec_jsonl.size(),
                                             &rec_size) == WS_OK,
           "Export recording JSONL");

    // Verify replay matches 100%
    ws_replay_result_t rep{};
    expect(ws_session_replay_jsonl(session, rec_jsonl.c_str(), &rep) == WS_OK && rep.ok == 1,
           std::string("Replay synthetic ridge recording: ") + rep.message);
    expect(rep.checkpoints_checked > 0 && rep.checkpoints_matched == rep.checkpoints_checked,
           "All synthetic ridge replay checkpoints matched");

    // Reset + enable debug/overlay flags -> must produce identical hash
    expect(ws_session_reset(session) == WS_OK, "Reset session");
    uint64_t hash_reset = 0;
    ws_session_state_hash(session, &hash_reset);
    expect(hash_reset == hash0, "Reset restores exact initial state hash");

    ws_session_set_debug_flags(session, WS_DEBUG_FLAG_PATH_OVERLAY | WS_DEBUG_FLAG_WIND_VECTORS |
                                            WS_DEBUG_FLAG_TELEMETRY_HUD);
    expect(ws_session_step(session, 10000, &cmd) == WS_OK, "Step 10s with debug flags on");
    uint64_t ridge_hash_debug = 0;
    ws_session_state_hash(session, &ridge_hash_debug);
    expect(ridge_hash_debug == ridge_hash_1, "Debug/overlay flags leave replay hash identical");

    // Switch at runtime to uniform wind (180 deg, 6 m/s) without reloading terrain
    expect(ws_session_set_wind(
               session, "{\"type\":\"uniform\",\"from_deg\":180.0,\"speed_ms\":6.0}") == WS_OK,
           std::string("Switch to uniform wind: ") + ws_last_error());
    expect(ws_session_reset(session) == WS_OK, "Reset after switching to uniform wind");
    expect(ws_session_step(session, 10000, &cmd) == WS_OK, "Step 10s in uniform wind");

    ws_telemetry_t tel_uniform{};
    tel_uniform.struct_size = sizeof(ws_telemetry_t);
    expect(ws_session_telemetry(session, &tel_uniform) == WS_OK, "Telemetry after uniform pass");

    const double delta_z = tel_ridge.altitude_msl_m - tel_uniform.altitude_msl_m;
    std::cout << "Synthetic ridge pass (10s): z_ridge=" << tel_ridge.altitude_msl_m
              << " m, z_uniform=" << tel_uniform.altitude_msl_m << " m, gain=" << delta_z << " m\n";
    expect(delta_z > 2.0, "Synthetic ridge wind produces repeatable height gain vs uniform wind");
    expect(std::abs(tel_uniform.ambient_wind_enu.z) < 1e-9, "Uniform wind has zero vertical w");

    ws_session_destroy(session);
}

void test_real_romaniere_windninja_vs_uniform() {
    const std::filesystem::path repo = find_repo_root();
    const std::filesystem::path& site_root = repo;
    if (!std::filesystem::exists(site_root / "sites" / "romaniere-barres-rouges" /
                                 "manifest.json")) {
        std::cout << "SKIP: real sites/romaniere-barres-rouges/ not present locally.\n";
        return;
    }

    const std::string base_dir_escaped = site_root.generic_string();
    const std::string ridge_json =
        "{"
        "\"base_dir\": \"" +
        base_dir_escaped +
        "\","
        "\"sport_id\": \"paragliding\","
        "\"start_mode\": \"airborne\","
        "\"site\": { \"id\": \"romaniere-barres-rouges\", "
        "\"manifest\": \"sites/romaniere-barres-rouges/manifest.json\" },"
        "\"equipment\": { \"id\": \"generic-en-b-p0\", "
        "\"file\": \"equipment/paragliding/generic-en-b-p0.json\", "
        "\"pilot_harness_mass_kg\": 85.0 },"
        "\"simulation\": { \"tick_rate_hz\": 1000, \"integrator\": \"rk4\", \"seed\": 20261220 },"
        "\"wind\": { \"type\": \"gridded\", "
        "\"wsgrid\": \"sites/romaniere-barres-rouges/wind/romaniere-wn4-180deg-6ms.wsgrid\" },"
        "\"initial_state\": { \"position_m\": [-150.0, -90.0, 285.0], "
        "\"heading_deg\": 95.0, \"pitch_deg\": 0.0, \"roll_deg\": 0.0, \"airspeed_ms\": 10.5 }"
        "}";

    ws_session_t* session = nullptr;
    ws_status_t st = ws_session_create(WINDSIM_API_VERSION_MAJOR, ridge_json.c_str(), &session);
    expect(st == WS_OK && session != nullptr,
           std::string("Create real La Romaniere WindNinja session: ") + ws_last_error());
    if (session == nullptr) {
        return;
    }

    // Verify real terrain height at Launch 1875 (0, 0) ~ 251 m
    ws_terrain_sample_t launch_ts{};
    expect(ws_session_query_terrain(session, 0.0, 0.0, &launch_ts) == WS_OK &&
               launch_ts.in_bounds == 1,
           "Terrain query at Launch 1875 in bounds");
    expect(launch_ts.height_m > 245.0 && launch_ts.height_m < 260.0,
           "Launch 1875 terrain elevation matches IGN RGE ALTI (~251 m)");

    // Verify positive ridge lift w near Barres Rouges ridge (0, -50, 280)
    ws_vec3_t ridge_w{};
    expect(ws_session_query_wind(session, {0.0, -50.0, 280.0}, &ridge_w) == WS_OK,
           "WindNinja ridge wind query succeeds");
    expect(ridge_w.z > 0.5, "WindNinja southerly wind has positive updraft w > 0.5 m/s on ridge");

    ws_paragliding_command_t pg_cmd{0.15, 0.15, 0.0, 0.0};
    uint8_t cmd_bytes[16]{};
    size_t cmd_size = 0;
    ws_paragliding_command_pack(&pg_cmd, cmd_bytes, &cmd_size);
    ws_command_t cmd{"paragliding", 0U, cmd_bytes, cmd_size};

    // Pass 1: 25s in WindNinja ridge wind
    expect(ws_session_step(session, 25000, &cmd) == WS_OK, "Step 25s in WindNinja ridge field");
    ws_telemetry_t tel_ridge{};
    tel_ridge.struct_size = sizeof(ws_telemetry_t);
    expect(ws_session_telemetry(session, &tel_ridge) == WS_OK, "Telemetry after WindNinja pass");
    const uint64_t ridge_hash_1 = tel_ridge.state_hash;
    expect(tel_ridge.flight_state == WS_FLIGHT_AIRBORNE, "Remains airborne during ridge pass");
    expect(tel_ridge.airspeed_ms > 5.0 && tel_ridge.airspeed_ms < 20.0, "Plausible airspeed");
    expect(tel_ridge.altitude_agl_m > 10.0, "Positive AGL altitude on ridge pass");

    // Pass 2: Switch to uniform 180 deg 6 m/s without reloading terrain, reset, step 25s
    expect(ws_session_set_wind(
               session, "{\"type\":\"uniform\",\"from_deg\":180.0,\"speed_ms\":6.0}") == WS_OK,
           std::string("Switch to uniform wind on real site: ") + ws_last_error());
    expect(ws_session_reset(session) == WS_OK, "Reset real site session");
    expect(ws_session_step(session, 25000, &cmd) == WS_OK, "Step 25s in uniform wind");
    ws_telemetry_t tel_uniform{};
    tel_uniform.struct_size = sizeof(ws_telemetry_t);
    expect(ws_session_telemetry(session, &tel_uniform) == WS_OK, "Telemetry after uniform pass");

    const double gain_m = tel_ridge.altitude_msl_m - tel_uniform.altitude_msl_m;
    std::cout << "Real La Romaniere WindNinja pass (25s): z_ridge=" << tel_ridge.altitude_msl_m
              << " m (w=" << tel_ridge.ambient_wind_enu.z
              << " m/s), z_uniform=" << tel_uniform.altitude_msl_m << " m, gain=" << gain_m
              << " m\n";
    expect(gain_m > 10.0,
           "Real WindNinja ridge wind produces substantial height gain (>10 m) vs uniform wind");

    // Pass 3: Switch back to WindNinja ridge (hits .wsgrid cache!), reset, verify exact hash match
    const std::string ridge_wind_json =
        "{\"type\":\"gridded\","
        "\"wsgrid\":\"sites/romaniere-barres-rouges/wind/romaniere-wn4-180deg-6ms.wsgrid\"}";
    expect(ws_session_set_wind(session, ridge_wind_json.c_str()) == WS_OK,
           std::string("Switch back to cached WindNinja wsgrid: ") + ws_last_error());
    expect(ws_session_reset(session) == WS_OK, "Reset before repeat WindNinja pass");
    expect(ws_session_step(session, 25000, &cmd) == WS_OK, "Repeat 25s WindNinja pass");
    uint64_t ridge_hash_2 = 0;
    ws_session_state_hash(session, &ridge_hash_2);
    expect(ridge_hash_2 == ridge_hash_1,
           "Repeat WindNinja pass after round-trip wind switch + reset has identical replay hash");

    // Match the UE hands-up setting. Compare each post-step hash as visual
    // flags change, including the ticks immediately after each toggle.
    pg_cmd = {0.10, 0.10, 0.0, 0.0};
    expect(ws_paragliding_command_pack(&pg_cmd, cmd_bytes, &cmd_size) == WS_OK,
           "Pack hands-up command");
    std::vector<uint64_t> baseline(25000);
    for (int pass = 0; pass < 2; ++pass) {
        expect(ws_session_reset(session) == WS_OK, "Reset hands-up flight");
        for (size_t tick = 0; tick < baseline.size(); ++tick) {
            const uint32_t flags = pass == 0
                                       ? 0U
                                       : ((tick / 500 % 2 ? WS_DEBUG_FLAG_PATH_OVERLAY : 0U) |
                                          (tick / 750 % 2 ? WS_DEBUG_FLAG_TELEMETRY_HUD : 0U));
            uint64_t hash = 0;
            if (ws_session_set_debug_flags(session, flags) != WS_OK ||
                ws_session_get_debug_flags(session) != flags ||
                ws_session_step(session, 1, &cmd) != WS_OK ||
                ws_session_state_hash(session, &hash) != WS_OK) {
                expect(false, "Hands-up replay failed at tick " + std::to_string(tick + 1));
                break;
            }
            if (pass == 0) {
                baseline[tick] = hash;
                if ((tick + 1) % 5000 == 0) {
                    ws_telemetry_t sample{};
                    sample.struct_size = sizeof(sample);
                    expect(ws_session_telemetry(session, &sample) == WS_OK, "Hands-up sample");
                    std::cout << "Hands-up " << (tick + 1) / 1000
                              << "s MSL=" << sample.altitude_msl_m << " north=" << sample.position.y
                              << " wind N=" << sample.ambient_wind_enu.y
                              << " up=" << sample.ambient_wind_enu.z
                              << " sink=" << sample.sink_rate_ms
                              << " vario=" << sample.vertical_speed_ms << "\n";
                }
            } else if (hash != baseline[tick]) {
                expect(false, "HUD or overlay changed hash at tick " + std::to_string(tick + 1));
                break;
            }
        }
    }

    ws_session_destroy(session);
}

void test_p2_airspeed_seeding_galilean_invariance() {
    // Uniform southerly wind (180 deg, 6 m/s => +6 m/s North).
    // Seeding initial_state.airspeed_ms = 10.5 must produce identical initial airspeed (~10.56 m/s)
    // and identical altitude profile across headings (95 deg vs 180 deg), and accurate
    // headwind/crosswind projections.
    auto make_json = [](double hdg) {
        return std::string("{") +
               "\"sport_id\": \"paragliding\","
               "\"start_mode\": \"airborne\","
               "\"simulation\": { \"tick_rate_hz\": 1000, \"integrator\": \"rk4\", \"seed\": 1 },"
               "\"wind\": { \"type\": \"uniform\", \"from_deg\": 180.0, \"speed_ms\": 6.0 },"
               "\"initial_state\": { \"position_m\": [0.0, 0.0, 500.0], \"heading_deg\": " +
               std::to_string(hdg) +
               ", \"pitch_deg\": 0.0, \"roll_deg\": 0.0, \"airspeed_ms\": 10.5 }"
               "}";
    };

    ws_session_t* s95 = nullptr;
    ws_session_t* s180 = nullptr;
    expect(ws_session_create(WINDSIM_API_VERSION_MAJOR, make_json(95.0).c_str(), &s95) == WS_OK &&
               s95 != nullptr,
           "Create hdg=95 uniform session");
    expect(ws_session_create(WINDSIM_API_VERSION_MAJOR, make_json(180.0).c_str(), &s180) == WS_OK &&
               s180 != nullptr,
           "Create hdg=180 uniform session");
    if (!s95 || !s180) {
        ws_session_destroy(s95);
        ws_session_destroy(s180);
        return;
    }

    ws_telemetry_t t95_0{}, t180_0{};
    t95_0.struct_size = sizeof(t95_0);
    t180_0.struct_size = sizeof(t180_0);
    ws_session_telemetry(s95, &t95_0);
    ws_session_telemetry(s180, &t180_0);
    const double expected_va0 = std::hypot(10.5, -1.1);
    expect(std::abs(t95_0.airspeed_ms - expected_va0) < 1e-4 &&
               std::abs(t180_0.airspeed_ms - expected_va0) < 1e-4,
           "Initial airspeed_ms seeded accurately regardless of heading");
    expect(std::abs(t180_0.headwind_ms - 6.0) < 1e-4 && std::abs(t180_0.crosswind_ms) < 1e-4,
           "Heading 180 into 180 deg 6 m/s wind reports headwind=6.0, crosswind=0.0");

    ws_paragliding_command_v1_t pg{0.15, 0.15, 0.0, 0.0, 0.0, 0.0, 0.0};
    uint8_t buf[28]{};
    size_t sz = 0;
    expect(ws_paragliding_command_v1_pack(&pg, buf, &sz) == WS_OK && sz == 28U, "Pack v1 command");
    ws_command_t cmd{"paragliding", WS_PARAGLIDING_COMMAND_SCHEMA_V1, buf, sz};

    expect(ws_session_step(s95, 10000, &cmd) == WS_OK, "Step hdg=95 10s");
    expect(ws_session_step(s180, 10000, &cmd) == WS_OK, "Step hdg=180 10s");

    ws_telemetry_t t95{}, t180{};
    t95.struct_size = sizeof(t95);
    t180.struct_size = sizeof(t180);
    ws_session_telemetry(s95, &t95);
    ws_session_telemetry(s180, &t180);
    expect(std::abs(t95.altitude_msl_m - t180.altitude_msl_m) < 1e-3,
           "Uniform wind Galilean invariance: final altitude matches across headings");
    expect(std::abs(t95.airspeed_ms - t180.airspeed_ms) < 1e-3,
           "Uniform wind Galilean invariance: airspeed matches across headings");

    ws_session_destroy(s95);
    ws_session_destroy(s180);
}

void test_p2_capi_launch_to_landing_synthetic() {
    const std::filesystem::path repo = find_repo_root();
    const std::filesystem::path scenario_path =
        repo / "scenarios" / "romaniere-p2-launch-synthetic.json";
    expect(std::filesystem::exists(scenario_path),
           "P2 synthetic launch scenario exists: " + scenario_path.string());

    ws_session_t* session = nullptr;
    expect(ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR, scenario_path.string().c_str(),
                                       &session) == WS_OK &&
               session != nullptr,
           std::string("Create P2 synthetic launch session: ") + ws_last_error());
    if (session == nullptr) {
        return;
    }

    ws_telemetry_t t0{};
    t0.struct_size = sizeof(t0);
    expect(ws_session_telemetry(session, &t0) == WS_OK, "Initial launch telemetry");
    expect(t0.flight_state == WS_FLIGHT_GROUND_READY && t0.ground_contact == 1 &&
               std::abs(t0.altitude_agl_m) < 1e-6 && std::abs(t0.inflation_progress) < 1e-6,
           "Initial launch state is GROUND_READY with exact terrain contact");
    const uint64_t hash0 = t0.state_hash;

    auto step_v1 = [&](ws_paragliding_command_v1_t pg, uint64_t ticks) {
        uint8_t buf[28]{};
        size_t sz = 0;
        ws_paragliding_command_v1_pack(&pg, buf, &sz);
        ws_command_t cmd{"paragliding", WS_PARAGLIDING_COMMAND_SCHEMA_V1, buf, sz};
        return ws_session_step(session, ticks, &cmd);
    };

    // Inflate -> GroundHandling -> Liftoff -> Flight -> Touchdown
    expect(step_v1({0.0, 0.0, 0.0, 0.0, 1.0, 0.25, 0.0}, 2000) == WS_OK, "Inflate 2s");
    ws_telemetry_t t_ovh{};
    t_ovh.struct_size = sizeof(t_ovh);
    ws_session_telemetry(session, &t_ovh);
    expect(t_ovh.flight_state == WS_FLIGHT_GROUND_HANDLING && t_ovh.inflation_progress > 0.99,
           "Canopy overhead in GROUND_HANDLING");

    expect(step_v1({0.15, 0.15, 0.0, 0.0, 0.0, 0.9, 0.0}, 3000) == WS_OK, "Launch run 3s");
    ws_telemetry_t t_air{};
    t_air.struct_size = sizeof(t_air);
    ws_session_telemetry(session, &t_air);
    expect(t_air.flight_state == WS_FLIGHT_AIRBORNE && t_air.ground_contact == 0,
           "Lifted off into AIRBORNE");

    // The wing now leaves the launch for good and glides along the ridge down to the plain
    // (ADR-0037), about four minutes away.
    ws_telemetry_t t_end{};
    t_end.struct_size = sizeof(t_end);
    int legs = 0;
    while (legs < 40 && t_end.flight_ended == 0) {
        expect(step_v1({0.0, 0.0, 0.0, 0.7, 0.0, 0.0, 0.0}, 10000) == WS_OK, "Fly to touchdown");
        ws_session_telemetry(session, &t_end);
        ++legs;
    }
    expect(t_end.flight_state == WS_FLIGHT_LANDED && t_end.ground_contact == 1,
           "Landed cleanly on terrain");
    const uint64_t hash_end = t_end.state_hash;

    // Replay check
    size_t rec_sz = 0;
    expect(ws_session_export_recording_jsonl(session, nullptr, 0, &rec_sz) == WS_OK && rec_sz > 0,
           "Export P2 launch recording size");
    std::string rec_jsonl(rec_sz, '\0');
    expect(ws_session_export_recording_jsonl(session, rec_jsonl.data(), rec_jsonl.size(),
                                             &rec_sz) == WS_OK,
           "Export P2 launch recording");
    ws_replay_result_t rep{};
    expect(ws_session_replay_jsonl(session, rec_jsonl.c_str(), &rep) == WS_OK && rep.ok == 1,
           std::string("Replay P2 launch recording: ") + rep.message);

    // Reset + debug flags must produce identical hash
    expect(ws_session_reset(session) == WS_OK, "Reset P2 launch session");
    uint64_t h_reset = 0;
    ws_session_state_hash(session, &h_reset);
    expect(h_reset == hash0, "Reset restores exact initial launch hash");

    ws_session_set_debug_flags(session, WS_DEBUG_FLAG_PATH_OVERLAY | WS_DEBUG_FLAG_WIND_VECTORS |
                                            WS_DEBUG_FLAG_TELEMETRY_HUD);
    step_v1({0.0, 0.0, 0.0, 0.0, 1.0, 0.25, 0.0}, 2000);
    step_v1({0.15, 0.15, 0.0, 0.0, 0.0, 0.9, 0.0}, 3000);
    for (int i = 0; i < legs; ++i) {
        step_v1({0.0, 0.0, 0.0, 0.7, 0.0, 0.0, 0.0}, 10000);
    }
    uint64_t h_debug = 0;
    ws_session_state_hash(session, &h_debug);
    expect(h_debug == hash_end, "Debug/overlay flags leave P2 launch-to-landing hash identical");

    ws_session_destroy(session);
}

// P2-D4 training scenarios (practice approach and synthetic soaring). The site terrain is
// local only (P0-X6), so the test is skipped when the manifest is absent.
struct TrainingStep {
    double until_s;
    ws_paragliding_command_v1_t cmd;
};

// Creates the session, records its initial hash and flies the script one second at a time.
ws_session_t* run_training_script(
    const std::filesystem::path& scenario_path, const std::vector<TrainingStep>& script,
    uint64_t* hash0, const std::function<void(double, const ws_telemetry_t&)>& at_second) {
    ws_session_t* session = nullptr;
    if (ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR, scenario_path.string().c_str(),
                                    &session) != WS_OK ||
        session == nullptr) {
        expect(false, "Create " + scenario_path.filename().string() + ": " + ws_last_error());
        return nullptr;
    }
    ws_session_state_hash(session, hash0);
    double t = 0.0;
    for (const TrainingStep& step : script) {
        uint8_t buf[64]{};
        size_t sz = 0;
        ws_paragliding_command_v1_pack(&step.cmd, buf, &sz);
        const ws_command_t cmd{"paragliding", WS_PARAGLIDING_COMMAND_SCHEMA_V1, buf, sz};
        while (t + 0.5 < step.until_s) {
            ws_session_step(session, 1000, &cmd);
            t += 1.0;
            ws_telemetry_t tel{};
            tel.struct_size = sizeof(tel);
            ws_session_telemetry(session, &tel);
            at_second(t, tel);
            if (tel.flight_state == WS_FLIGHT_LANDED && t > 10.0) {
                return session;
            }
        }
    }
    return session;
}

void expect_replay_and_reset(ws_session_t* session, uint64_t hash0, const std::string& name) {
    size_t rec_sz = 0;
    ws_session_export_recording_jsonl(session, nullptr, 0, &rec_sz);
    std::string rec(rec_sz, '\0');
    expect(rec_sz > 0 &&
               ws_session_export_recording_jsonl(session, rec.data(), rec.size(), &rec_sz) == WS_OK,
           name + ": export recording");
    ws_replay_result_t rep{};
    expect(ws_session_replay_jsonl(session, rec.c_str(), &rep) == WS_OK && rep.ok == 1 &&
               rep.checkpoints_checked > 0,
           name + ": replay matches (" + rep.message + ")");
    uint64_t h = 0;
    expect(ws_session_reset(session) == WS_OK && ws_session_state_hash(session, &h) == WS_OK &&
               h == hash0,
           name + ": reset restores the initial hash");
}

void test_p2_training_scenarios() {
    const std::filesystem::path repo = find_repo_root();
    if (!std::filesystem::exists(repo / "sites" / "romaniere-barres-rouges" / "manifest.json")) {
        std::cout << "[SKIP] P2 training scenarios: local site terrain not present\n";
        return;
    }
    constexpr double kLaunchMslM = 251.16;
    const ws_paragliding_command_v1_t run{0.1, 0.1, 0.0, 0.0, 1.0, 1.0, 0.0};
    const ws_paragliding_command_v1_t trim{0.1, 0.1, 0.0, 0.0, 0.0, 0.0, 0.0};
    const ws_paragliding_command_v1_t right{0.1, 0.55, 0.4, 0.0, 0.0, 0.0, 0.0};

    // Soaring: the exit report (2026-12-20) gives +17.5 m at 20 s, w = +2.17 m/s west of
    // launch at 50 s and +32.6 m at 60 s. Thresholds keep a margin below those values.
    {
        double alt20 = 0.0;
        ws_telemetry_t t50{};
        ws_telemetry_t t60{};
        uint64_t hash0 = 0;
        ws_session_t* s =
            run_training_script(repo / "scenarios" / "romaniere-p2-soaring.json",
                                {{6.0, run}, {20.0, trim}, {27.0, right}, {60.0, trim}}, &hash0,
                                [&](double t, const ws_telemetry_t& tel) {
                                    if (t == 20.0) {
                                        alt20 = tel.altitude_msl_m;
                                    } else if (t == 50.0) {
                                        t50 = tel;
                                    } else if (t == 60.0) {
                                        t60 = tel;
                                    }
                                });
        if (s != nullptr) {
            expect(std::string(t60.wind_description).find("Soaring") != std::string::npos,
                   "Soaring: wind description names the synthetic field");
            expect(alt20 > kLaunchMslM + 10.0, "Soaring: slope lift above launch at 20 s");
            expect(t50.position.x < -100.0 && t50.ambient_wind_enu.z > 1.8 &&
                       t50.vertical_speed_ms > 0.3,
                   "Soaring: climbing in the thermal west of launch at 50 s");
            expect(
                t60.flight_state == WS_FLIGHT_AIRBORNE && t60.altitude_msl_m > kLaunchMslM + 25.0,
                "Soaring: more than 25 m above launch at 60 s");
            expect_replay_and_reset(s, hash0, "Soaring");
            ws_session_destroy(s);
        }
    }

    // Practice: touchdown near FFVL 1876 (about 105 m east and 700 m south of launch).
    {
        ws_telemetry_t last{};
        uint64_t hash0 = 0;
        ws_session_t* s = run_training_script(
            repo / "scenarios" / "romaniere-p2-practice.json", {{6.0, run}, {240.0, trim}}, &hash0,
            [&](double, const ws_telemetry_t& tel) { last = tel; });
        if (s != nullptr) {
            expect(last.flight_state == WS_FLIGHT_LANDED &&
                       std::hypot(last.position.x - 105.0, last.position.y + 700.0) < 40.0,
                   "Practice: touchdown within 40 m of the FFVL 1876 reference");
            expect_replay_and_reset(s, hash0, "Practice");
            ws_session_destroy(s);
        }
    }
}

void test_p1_legacy_velocity_regression() {
    // Explicitly preserve the P1 exit report ridge-vs-uniform reference (291.286 m vs 256.381 m,
    // gain 34.905 m) using the explicit P1 ground velocity vector [10.46005, -0.915135, -1.1].
    // Re-recorded for the P3 rate-damping model (was 289.342 m / 254.554 m) and the smooth terrain
    // of ADR-0013 (see docs/setup/flight-handling.md), then for the coordinated-turn model of
    // ADR-0015 (was 290.613 m / 255.888 m): this flight starts with 6 m/s of crosswind, so its
    // first seconds depend on the sideslip terms. The +/-0.01 m tolerance is unchanged.
    const std::filesystem::path repo = find_repo_root();
    const std::filesystem::path& site_root = repo;
    if (!std::filesystem::exists(site_root / "sites" / "romaniere-barres-rouges" /
                                 "manifest.json")) {
        std::cout << "SKIP: real sites/romaniere-barres-rouges/ not present locally.\n";
        return;
    }

    const std::string base_dir_escaped = site_root.generic_string();
    const std::string json =
        "{"
        "\"base_dir\": \"" +
        base_dir_escaped +
        "\","
        "\"sport_id\": \"paragliding\","
        "\"start_mode\": \"airborne\","
        "\"site\": { \"id\": \"romaniere-barres-rouges\", "
        "\"manifest\": \"sites/romaniere-barres-rouges/manifest.json\" },"
        "\"equipment\": { \"id\": \"generic-en-b-p0\", "
        "\"file\": \"equipment/paragliding/generic-en-b-p0.json\", "
        "\"pilot_harness_mass_kg\": 85.0 },"
        "\"simulation\": { \"tick_rate_hz\": 1000, \"integrator\": \"rk4\", \"seed\": 20261220 },"
        "\"wind\": { \"type\": \"gridded\", "
        "\"wsgrid\": \"sites/romaniere-barres-rouges/wind/romaniere-wn4-180deg-6ms.wsgrid\" },"
        "\"initial_state\": { \"position_m\": [-150.0, -90.0, 285.0], "
        "\"heading_deg\": 95.0, \"pitch_deg\": 0.0, \"roll_deg\": 0.0, "
        "\"velocity_ms\": [10.460047819209964, -0.9151353560224739, -1.1] }"
        "}";

    ws_session_t* s = nullptr;
    expect(ws_session_create(WINDSIM_API_VERSION_MAJOR, json.c_str(), &s) == WS_OK && s != nullptr,
           "Create P1 legacy regression session");
    if (!s) {
        return;
    }

    ws_paragliding_command_t pg{0.15, 0.15, 0.0, 0.0};
    uint8_t buf[16]{};
    size_t sz = 0;
    ws_paragliding_command_pack(&pg, buf, &sz);
    ws_command_t cmd{"paragliding", 0U, buf, sz};

    ws_session_step(s, 25000, &cmd);
    ws_telemetry_t tr{};
    tr.struct_size = sizeof(tr);
    ws_session_telemetry(s, &tr);

    ws_session_set_wind(s, "{\"type\":\"uniform\",\"from_deg\":180.0,\"speed_ms\":6.0}");
    ws_session_reset(s);
    ws_session_step(s, 25000, &cmd);
    ws_telemetry_t tu{};
    tu.struct_size = sizeof(tu);
    ws_session_telemetry(s, &tu);

    std::printf("P1 legacy regression: ridge %.4f m, uniform %.4f m MSL\n", tr.altitude_msl_m,
                tu.altitude_msl_m);
    expect(std::abs(tr.altitude_msl_m - 291.286) < 0.01,
           "P1 legacy regression ridge MSL matches 291.286 m");
    expect(std::abs(tu.altitude_msl_m - 256.381) < 0.01,
           "P1 legacy regression uniform MSL matches 256.381 m");
    ws_session_destroy(s);
}

#endif  // WINDSIM_WITH_PARAGLIDING

#ifdef WINDSIM_WITH_TEST_SPORTS

void test_drift_point_through_capi() {
    const std::filesystem::path repo = find_repo_root();
    const std::filesystem::path scenario_path = repo / "scenarios" / "drift-point-uniform.json";
    expect(std::filesystem::exists(scenario_path),
           "drift-point scenario exists: " + scenario_path.string());

    ws_session_t* session = nullptr;
    ws_status_t st = ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR,
                                                 scenario_path.string().c_str(), &session);
    expect(st == WS_OK && session != nullptr,
           std::string("Create test.drift_point session from file: ") + ws_last_error());
    if (session == nullptr) {
        return;
    }

    uint64_t hash0 = 0;
    ws_session_state_hash(session, &hash0);

    ws_drift_point_command_t dp_cmd{1.0, 0.5, -1.0};
    uint8_t cmd_bytes[12]{};
    size_t cmd_size = 0;
    expect(ws_drift_point_command_pack(&dp_cmd, cmd_bytes, &cmd_size) == WS_OK && cmd_size == 12U,
           "Pack drift_point command");
    ws_command_t cmd{"test.drift_point", 0U, cmd_bytes, cmd_size};

    // Wind from 270 deg at 5 m/s => (+5, 0, 0) + nudge (+0.5, -1.0, 0) = (+5.5, -1.0, 0) m/s
    expect(ws_session_step(session, 5000, &cmd) == WS_OK, "Step 5s drift_point");
    ws_telemetry_t tel{};
    tel.struct_size = sizeof(ws_telemetry_t);
    expect(ws_session_telemetry(session, &tel) == WS_OK, "Telemetry for test.drift_point");
    expect(std::string(tel.sport_id) == "test.drift_point",
           "Telemetry sport_id is test.drift_point");
    expect(std::abs(tel.position.x - 27.5) < 1e-6, "drift_point moved +27.5 m East");
    expect(std::abs(tel.position.y - (-5.0)) < 1e-6, "drift_point moved -5.0 m North");

    // Reset restores exact hash0
    expect(ws_session_reset(session) == WS_OK, "Reset drift_point session");
    uint64_t hash_reset = 0;
    ws_session_state_hash(session, &hash_reset);
    expect(hash_reset == hash0, "drift_point reset restores exact initial hash");

    ws_session_destroy(session);
}

#endif  // WINDSIM_WITH_TEST_SPORTS

}  // namespace

// Thermal columns, lee rotors and the end of the flight (API v0.8.0).
void test_wind_structure_and_flight_end() {
    const char* json =
        "{\"sport_id\":\"paragliding\",\"start_mode\":\"airborne\",\"tick_rate_hz\":1000,"
        "\"has_terrain\":true,\"terrain_height_m\":0.0,"
        "\"initial_position\":[0.0,0.0,3.0],\"initial_velocity\":[0.0,5.0,-1.2],"
        "\"wind\":{\"type\":\"synthetic_soaring\",\"from_deg\":180.0,\"speed_ms\":4.0,"
        "\"airmass_instability\":0.7,\"time_of_day_hours\":14.0,\"diurnal_scaling_enabled\":true,"
        "\"wind_coupled_thermal_lean\":true,\"surface_layer\":true,\"lee_rotor\":true,"
        "\"thermal\":{\"center_enu_m\":[400.0,0.0],\"reference_alt_m\":0.0,\"radius_m\":88.0,"
        "\"mean_ms\":0.0,\"variation_ms\":0.0,\"decay_height_m\":1050.0}}}";
    ws_session_t* s = nullptr;
    if (ws_session_create(WINDSIM_API_VERSION_MAJOR, json, &s) != WS_OK || s == nullptr) {
        expect(false, std::string("Create v0.8 session: ") + ws_last_error());
        return;
    }
    uint64_t before = 0;
    uint64_t after = 0;
    ws_session_state_hash(s, &before);
    size_t count = 0;
    ws_thermal_section_t low{};
    ws_thermal_section_t high{};
    ws_lee_rotor_t rotor{};
    expect(ws_session_thermal_count(s, &count) == WS_OK && count > 0, "Thermal columns reported");
    expect(ws_session_query_thermal(s, 0, 200.0, &low) == WS_OK &&
               ws_session_query_thermal(s, 0, 800.0, &high) == WS_OK &&
               high.radius_m > low.radius_m && high.center.y > low.center.y + 50.0,
           "A column widens and leans downwind");
    expect(ws_session_query_thermal(s, count, 200.0, &low) != WS_OK, "Thermal index is checked");
    expect(ws_session_query_lee_rotor(s, 0.0, 0.0, &rotor) == WS_OK && rotor.wavelength_m > 0.0 &&
               rotor.intensity == 0.0,
           "No rotor over flat ground");
    expect(ws_session_thermal_count(nullptr, &count) != WS_OK, "Null session is rejected");
    ws_session_state_hash(s, &after);
    expect(before == after, "Structure queries do not change the state");

    ws_telemetry_t tel{};
    tel.struct_size = sizeof(tel);
    bool ran = false;
    for (int i = 0; i < 400 && !tel.flight_ended; ++i) {
        ws_session_step(s, 100, nullptr);
        ws_session_telemetry(s, &tel);
        ran = ran || tel.flight_state == WS_FLIGHT_LANDING_RUN;
    }
    expect(ran && tel.flight_ended == 1 && tel.flight_state == WS_FLIGHT_LANDED &&
               tel.landing_outcome != WS_LANDING_NONE && tel.landing_outcome != WS_LANDING_CRASH &&
               tel.crash_cause == WS_CRASH_NONE && tel.impact_ms > 0.0,
           "Landing run, then the flight ends");
    ws_session_destroy(s);
}

int main() {
#ifdef WINDSIM_WITH_PARAGLIDING
    test_synthetic_ridge_vs_uniform_runtime_switch();
    test_real_romaniere_windninja_vs_uniform();
    test_p2_airspeed_seeding_galilean_invariance();
    test_p2_capi_launch_to_landing_synthetic();
    test_wind_structure_and_flight_end();
    test_p1_legacy_velocity_regression();
    test_p2_training_scenarios();
#endif
#ifdef WINDSIM_WITH_TEST_SPORTS
    test_drift_point_through_capi();
#endif

    if (g_failures > 0) {
        std::cerr << "test_p1_capi FAILED with " << g_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "test_p1_capi PASSED.\n";
    return 0;
}
