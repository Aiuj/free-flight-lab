#include "windsim/capi/windsim.h"
#include "windsim/core/hash.hpp"
#include "windsim/core/json_mini.hpp"
#include "windsim/core/math.hpp"
#include "windsim/core/recording.hpp"
#include "windsim/core/session.hpp"
#include "windsim/core/sport.hpp"
#include "windsim/world/atmosphere.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#ifdef WINDSIM_WITH_PARAGLIDING
#include "windsim/sports/paragliding/paraglider_sport.hpp"
#include "windsim/sports/paragliding/wing_sheet.hpp"
#endif

#ifdef WINDSIM_WITH_TEST_SPORTS
#include "windsim/sports/testing/drift_point/drift_point_sport.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string read_file_text(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open file: " + p.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

void write_file_text(const std::filesystem::path& p, const std::string& content) {
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path());
    }
    std::ofstream ofs(p, std::ios::binary);
    if (!ofs) {
        throw std::runtime_error("Cannot write file: " + p.string());
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void register_sports() {
    auto& reg = windsim::SportRegistry::instance();
#ifdef WINDSIM_WITH_PARAGLIDING
    windsim::paragliding::register_paragliding_sport(reg);
#endif
#ifdef WINDSIM_WITH_TEST_SPORTS
    windsim::testing::register_drift_point_sport(reg);
#endif
}

struct SessionDeleter {
    void operator()(ws_session_t* s) const noexcept { ws_session_destroy(s); }
};
using SessionPtr = std::unique_ptr<ws_session_t, SessionDeleter>;

struct TimedCommand {
    uint64_t tick = 0;
    std::string sport_id;
    uint32_t schema_version = 0;
    std::vector<uint8_t> bytes;
};

// Conventions §6 (B2 rule): map t_cmd >= 0 to first tick k with k * dt >= t_cmd.
uint64_t time_s_to_tick(double t_s, uint32_t tick_rate_hz) {
    if (t_s <= 0.0) {
        return 0;
    }
    const double exact = t_s * static_cast<double>(tick_rate_hz);
    const double nearest = std::floor(exact + 1e-9);
    if (std::abs(exact - nearest) <= 1e-9) {
        return static_cast<uint64_t>(nearest);
    }
    return static_cast<uint64_t>(std::ceil(exact));
}

struct ScenarioMeta {
    std::string sport_id = "paragliding";
    uint32_t tick_rate_hz = 1000;
    double duration_s = 30.0;
    bool stop_on_touchdown = true;
    std::vector<TimedCommand> commands;
};

ScenarioMeta parse_scenario_meta(const windsim::JsonValue& root) {
    ScenarioMeta meta;
    if (const auto* f = root.find("sport_id"); f && f->is_string()) {
        meta.sport_id = f->as_string();
    }
    if (const auto* sim = root.find("simulation"); sim && sim->is_object()) {
        if (const auto* f = sim->find("tick_rate_hz")) {
            meta.tick_rate_hz = static_cast<uint32_t>(f->as_u64(1000));
        }
        if (const auto* f = sim->find("duration_s")) {
            meta.duration_s = f->as_number(30.0);
        }
        if (const auto* f = sim->find("stop_on_touchdown"); f && f->is_bool()) {
            meta.stop_on_touchdown = f->as_bool();
        }
    }
    if (const auto* f = root.find("tick_rate_hz")) {
        meta.tick_rate_hz = static_cast<uint32_t>(f->as_u64(meta.tick_rate_hz));
    }
    if (const auto* f = root.find("duration_s")) {
        meta.duration_s = f->as_number(meta.duration_s);
    }

    if (const auto* cmds = root.find("commands"); cmds && cmds->is_array()) {
        for (const auto& entry : cmds->as_array()) {
            if (!entry.is_object()) {
                continue;
            }
            const double t_s = entry.find("time_s") ? entry.find("time_s")->as_number(0.0) : 0.0;
            TimedCommand tc;
            tc.tick = time_s_to_tick(t_s, meta.tick_rate_hz);
            tc.sport_id = meta.sport_id;

            if (meta.sport_id == "paragliding") {
                ws_paragliding_command_v2_t cmd{};
                ws_paragliding_command_v1_t& pg = cmd.base;
                pg.brake_left =
                    entry.find("brake_left") ? entry.find("brake_left")->as_number(0.0) : 0.0;
                pg.brake_right =
                    entry.find("brake_right") ? entry.find("brake_right")->as_number(0.0) : 0.0;
                pg.weight_shift =
                    entry.find("weight_shift") ? entry.find("weight_shift")->as_number(0.0) : 0.0;
                pg.speed_bar =
                    entry.find("speed_bar") ? entry.find("speed_bar")->as_number(0.0) : 0.0;
                pg.riser_a = entry.find("riser_a") ? entry.find("riser_a")->as_number(0.0) : 0.0;
                pg.run_throttle =
                    entry.find("run_throttle") ? entry.find("run_throttle")->as_number(0.0) : 0.0;
                pg.ground_yaw_rate = entry.find("ground_yaw_rate")
                                         ? entry.find("ground_yaw_rate")->as_number(0.0)
                                         : 0.0;
                const auto number = [&entry](const char* key) {
                    const auto* f = entry.find(key);
                    return f ? f->as_number(0.0) : 0.0;
                };
                cmd.big_ears = number("big_ears");
                cmd.b_stall = number("b_stall");
                cmd.reserve = number("reserve");
                uint8_t buf[40]{};
                size_t sz = 0;
                if (ws_paragliding_command_v2_pack(&cmd, buf, &sz) == WS_OK) {
                    tc.schema_version = WS_PARAGLIDING_COMMAND_SCHEMA_V2;
                    tc.bytes.assign(buf, buf + sz);
                }
            } else if (meta.sport_id == "test.drift_point") {
                ws_drift_point_command_t dp{};
                dp.gain = entry.find("gain") ? entry.find("gain")->as_number(1.0) : 1.0;
                dp.nudge_east_ms =
                    entry.find("nudge_east_ms") ? entry.find("nudge_east_ms")->as_number(0.0) : 0.0;
                dp.nudge_north_ms = entry.find("nudge_north_ms")
                                        ? entry.find("nudge_north_ms")->as_number(0.0)
                                        : 0.0;
                uint8_t buf[12]{};
                size_t sz = 0;
                if (ws_drift_point_command_pack(&dp, buf, &sz) == WS_OK) {
                    tc.schema_version = 0U;
                    tc.bytes.assign(buf, buf + sz);
                }
            }
            meta.commands.push_back(std::move(tc));
        }
        std::stable_sort(
            meta.commands.begin(), meta.commands.end(),
            [](const TimedCommand& a, const TimedCommand& b) { return a.tick < b.tick; });
    }
    return meta;
}

SessionPtr create_capi_session_for_file(const std::filesystem::path& scenario_path,
                                        const std::string& base_dir_override) {
    ws_session_t* raw = nullptr;
    ws_status_t st = WS_OK;
    if (base_dir_override.empty()) {
        st = ws_session_create_from_file(WINDSIM_API_VERSION_MAJOR, scenario_path.string().c_str(),
                                         &raw);
    } else {
        windsim::JsonValue root = windsim::json_parse(read_file_text(scenario_path));
        if (!root.is_object()) {
            throw std::runtime_error("Scenario JSON root must be an object");
        }
        windsim::JsonValue::Object obj = root.as_object();
        obj["base_dir"] = windsim::JsonValue(base_dir_override);
        const std::string patched = windsim::json_stringify(windsim::JsonValue(std::move(obj)));
        st = ws_session_create(WINDSIM_API_VERSION_MAJOR, patched.c_str(), &raw);
    }
    if (st != WS_OK || raw == nullptr) {
        throw std::runtime_error(std::string("Failed to create session: ") + ws_last_error());
    }
    return SessionPtr(raw);
}

int cmd_info(const std::vector<std::string>& args) {
    uint32_t maj = 0;
    uint32_t min = 0;
    uint32_t pat = 0;
    ws_api_version(&maj, &min, &pat);
    std::cout << "windsim-cli (C API v" << maj << "." << min << "." << pat << ")\n";
    std::cout << "Build: " << windsim::current_build_id() << " / " << windsim::current_platform()
              << "\n";
    std::cout << "Registered sports:";
    for (const auto& id : windsim::SportRegistry::instance().list_sports()) {
        std::cout << " " << id;
    }
    std::cout << "\n";

#ifdef WINDSIM_WITH_PARAGLIDING
    windsim::paragliding::WingSheet sheet = windsim::paragliding::WingSheet::generic_en_b_p0();
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--wing") {
            sheet = windsim::paragliding::WingSheet::load_file(args[i + 1]);
        }
    }
    const auto derived =
        windsim::paragliding::DerivedWingModel::derive(sheet, sheet.default_pilot_harness_mass_kg);
    std::cout << derived.summary_text(sheet);
#else
    (void)args;
#endif
    return 0;
}

int cmd_run(const std::vector<std::string>& args) {
    std::filesystem::path scenario_path;
    std::filesystem::path out_csv;
    std::filesystem::path out_rec;
    std::string base_dir_override;
    double duration_override = -1.0;

    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--scenario") {
            scenario_path = args[i + 1];
        } else if (args[i] == "--out-csv") {
            out_csv = args[i + 1];
        } else if (args[i] == "--out-recording") {
            out_rec = args[i + 1];
        } else if (args[i] == "--duration") {
            duration_override = std::stod(args[i + 1]);
        } else if (args[i] == "--base-dir") {
            base_dir_override = args[i + 1];
        }
    }

    ScenarioMeta meta;
    SessionPtr session;
    if (scenario_path.empty()) {
        const char* default_json =
            "{\"sport_id\":\"paragliding\",\"tick_rate_hz\":1000,"
            "\"initial_position\":[0.0,0.0,250.0],\"initial_velocity\":[0.0,10.0,-1.0]}";
        ws_session_t* raw = nullptr;
        if (ws_session_create(WINDSIM_API_VERSION_MAJOR, default_json, &raw) != WS_OK ||
            raw == nullptr) {
            std::cerr << "Error: " << ws_last_error() << "\n";
            return 1;
        }
        session.reset(raw);
    } else {
        const windsim::JsonValue root = windsim::json_parse(read_file_text(scenario_path));
        meta = parse_scenario_meta(root);
        session = create_capi_session_for_file(scenario_path, base_dir_override);
    }

    if (duration_override > 0.0) {
        meta.duration_s = duration_override;
    }

    const uint64_t total_ticks =
        static_cast<uint64_t>(meta.duration_s * static_cast<double>(meta.tick_rate_hz));

    std::ostringstream csv;
    csv.imbue(std::locale::classic());
    csv << "tick,time_s,x_m,y_m,z_m,vx_ms,vy_ms,vz_ms,airspeed_ms,groundspeed_ms,"
           "headwind_ms,crosswind_ms,wind_u_ms,wind_v_ms,wind_w_ms,sink_rate_ms,"
           "altitude_agl_m,flight_state,inflation_progress\n";
    csv << std::fixed << std::setprecision(6);

    const uint64_t sample_stride = std::max<uint64_t>(1, meta.tick_rate_hz / 10U);
    size_t cmd_idx = 0;
    ws_command_t active_cmd{};
    active_cmd.sport_id = meta.sport_id.c_str();
    active_cmd.schema_version = 0U;
    active_cmd.data = nullptr;
    active_cmd.size = 0U;
    std::vector<uint8_t> active_bytes;

    for (uint64_t k = 0; k < total_ticks; ++k) {
        while (cmd_idx < meta.commands.size() && meta.commands[cmd_idx].tick <= k) {
            active_cmd.schema_version = meta.commands[cmd_idx].schema_version;
            active_bytes = meta.commands[cmd_idx].bytes;
            active_cmd.data = active_bytes.empty() ? nullptr : active_bytes.data();
            active_cmd.size = active_bytes.size();
            ++cmd_idx;
        }

        if ((k % sample_stride) == 0) {
            ws_telemetry_t tel{};
            tel.struct_size = sizeof(tel);
            if (ws_session_telemetry(session.get(), &tel) == WS_OK) {
                csv << tel.tick << "," << tel.time_s << "," << tel.position.x << ","
                    << tel.position.y << "," << tel.position.z << "," << tel.velocity.x << ","
                    << tel.velocity.y << "," << tel.velocity.z << "," << tel.airspeed_ms << ","
                    << tel.groundspeed_ms << "," << tel.headwind_ms << "," << tel.crosswind_ms
                    << "," << tel.ambient_wind_enu.x << "," << tel.ambient_wind_enu.y << ","
                    << tel.ambient_wind_enu.z << "," << tel.sink_rate_ms << ","
                    << tel.altitude_agl_m << "," << static_cast<int>(tel.flight_state) << ","
                    << tel.inflation_progress << "\n";
                if (meta.stop_on_touchdown && tel.flight_ended != 0) {
                    break;
                }
            }
        }

        if (ws_session_step(session.get(), 1U, active_cmd.size > 0 ? &active_cmd : nullptr) !=
            WS_OK) {
            std::cerr << "Step error at tick " << k << ": " << ws_last_error() << "\n";
            return 1;
        }
    }

    if (!out_csv.empty()) {
        write_file_text(out_csv, csv.str());
    }
    if (!out_rec.empty()) {
        size_t rec_size = 0;
        if (ws_session_export_recording_jsonl(session.get(), nullptr, 0, &rec_size) != WS_OK) {
            std::cerr << "Recording export size error: " << ws_last_error() << "\n";
            return 1;
        }
        std::string rec_jsonl(rec_size, '\0');
        if (ws_session_export_recording_jsonl(session.get(), rec_jsonl.data(), rec_jsonl.size(),
                                              &rec_size) != WS_OK) {
            std::cerr << "Recording export error: " << ws_last_error() << "\n";
            return 1;
        }
        if (!rec_jsonl.empty() && rec_jsonl.back() == '\0') {
            rec_jsonl.pop_back();
        }
        write_file_text(out_rec, rec_jsonl);
    }

    ws_telemetry_t final_tel{};
    final_tel.struct_size = sizeof(final_tel);
    ws_session_telemetry(session.get(), &final_tel);
    std::cout << "Completed " << final_tel.tick << " ticks (" << final_tel.time_s
              << " s), final z=" << final_tel.altitude_msl_m
              << " m, state=" << static_cast<int>(final_tel.flight_state)
              << ", state_hash=" << std::hex << final_tel.state_hash << std::dec << "\n";
    return 0;
}

int cmd_replay(const std::vector<std::string>& args) {
    std::filesystem::path scenario_path;
    std::filesystem::path rec_path;
    std::string base_dir_override;
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--scenario") {
            scenario_path = args[i + 1];
        } else if (args[i] == "--recording") {
            rec_path = args[i + 1];
        } else if (args[i] == "--base-dir") {
            base_dir_override = args[i + 1];
        }
    }
    if (rec_path.empty()) {
        std::cerr << "Usage: windsim-cli replay --recording <file.jsonl> [--scenario <file.json>] "
                     "[--base-dir <dir>]\n";
        return 1;
    }

    const std::string rec_text = read_file_text(rec_path);
    if (!scenario_path.empty()) {
        SessionPtr session = create_capi_session_for_file(scenario_path, base_dir_override);
        ws_replay_result_t rep{};
        if (ws_session_replay_jsonl(session.get(), rec_text.c_str(), &rep) != WS_OK) {
            std::cerr << "REPLAY ERROR: " << ws_last_error() << "\n";
            return 1;
        }
        std::cout << (rep.ok ? "REPLAY PASS: " : "REPLAY FAIL: ") << rep.message << " ("
                  << rep.checkpoints_matched << "/" << rep.checkpoints_checked << " checkpoints)\n";
        return rep.ok ? 0 : 1;
    }

    const auto rec = windsim::Recording::from_jsonl(rec_text);
    windsim::World world;
    world.set_terrain(std::make_shared<windsim::FlatTerrain>(0.0));
    world.set_wind(std::make_shared<windsim::UniformWind>(windsim::Vec3{0.0, 0.0, 0.0}));
    windsim::Scenario scenario;
    scenario.sport_id = rec.header.sport_id;
    scenario.tick_rate_hz = rec.header.tick_rate_hz;
    scenario.integrator = rec.header.integrator;
    scenario.initial_position = rec.header.initial_position;
    scenario.initial_velocity = rec.header.initial_velocity;
    scenario.initial_attitude = rec.header.initial_attitude;
    scenario.initial_angular_velocity = rec.header.initial_angular_velocity;

    auto sport = windsim::SportRegistry::instance().create_sport(scenario.sport_id);
    if (!sport) {
        std::cerr << "Error: sport '" << scenario.sport_id << "' is not registered.\n";
        return 1;
    }

    windsim::Session session(std::move(sport), world, scenario, false);
    const auto res = session.replay(rec);
    std::cout << (res.ok ? "REPLAY PASS: " : "REPLAY FAIL: ") << res.message << " ("
              << res.checkpoints_matched << "/" << res.checkpoints_checked << " checkpoints)\n";
    return res.ok ? 0 : 1;
}

int cmd_verify(const std::vector<std::string>& args) {
    return cmd_replay(args);
}

const windsim::JsonValue& trace_object(const windsim::JsonValue& record, const std::string& key) {
    const auto* value = record.find(key);
    if (value == nullptr || !value->is_object()) {
        throw std::runtime_error("trace: no object '" + key + "'");
    }
    return *value;
}

std::string replace_all(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t i = text.find(from); i != std::string::npos;
         i = text.find(from, i + to.size())) {
        text.replace(i, from.size(), to);
    }
    return text;
}

// Flies again a trace of the game (WindSimFlightTrace.h) and compares its state hashes (P4-B3).
int cmd_trace(const std::vector<std::string>& args) {
    std::filesystem::path file;
    std::filesystem::path root = std::filesystem::current_path();
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--file") {
            file = args[i + 1];
        } else if (args[i] == "--root") {
            root = args[i + 1];
        }
    }
    if (file.empty()) {
        std::cerr << "Usage: windsim-cli trace --file <trace.jsonl> [--root <folder with sites>]\n";
        return 1;
    }
    const std::string root_text = replace_all(root.string(), "\\", "/");
    std::istringstream in(read_file_text(file));
    std::string line;
    std::getline(in, line);
    const windsim::JsonValue header = windsim::json_parse(line);
    const auto* schema = header.find("schema");
    const auto* version = header.find("version");
    if (schema == nullptr || !schema->is_string() ||
        schema->as_string() != "windsim-flight-trace" || version == nullptr ||
        version->as_u64(0) != 1U) {
        std::cerr << "Not a flight trace of this version\n";
        return 1;
    }
    auto fields = trace_object(header, "scenario").as_object();
    fields["base_dir"] = root_text;
    const auto scenario = replace_all(
        windsim::json_stringify(windsim::JsonValue(std::move(fields))), "$ROOT/", root_text + "/");
    ws_session_t* raw = nullptr;
    if (ws_session_create(WINDSIM_API_VERSION_MAJOR, scenario.c_str(), &raw) != WS_OK) {
        std::cerr << "TRACE ERROR: " << ws_last_error() << "\n";
        return 1;
    }
    const SessionPtr session(raw);
    std::vector<uint8_t> payload;
    uint32_t payload_schema = 0;
    uint64_t tick = 0;
    std::size_t compared = 0;
    std::size_t differ = 0;
    uint64_t first_difference = 0;
    while (std::getline(in, line)) {
        const auto last = line.find_last_not_of(" \t\r");
        if (last == std::string::npos) {
            continue;
        }
        // Only an unfinished write at EOF can be ignored.
        if (in.eof() && line.front() == '{' && line[last] != '}') {
            break;
        }
        const windsim::JsonValue event = windsim::json_parse(line);
        const auto* kind = event.find("kind");
        const auto* at = event.find("tick");
        if (kind == nullptr || !kind->is_string() || at == nullptr || !at->is_number() ||
            at->as_number() < 0 || at->as_number() > 9007199254740991.0 ||
            std::floor(at->as_number()) != at->as_number()) {
            throw std::runtime_error("trace: invalid event kind or tick");
        }
        const uint64_t target = at->as_u64(0);
        if (target < tick) {
            std::cerr << "TRACE ERROR: ticks go back at " << target << "\n";
            return 1;
        }
        ws_command_t cmd{};
        cmd.sport_id = "paragliding";
        cmd.schema_version = payload_schema;
        cmd.data = payload.data();
        cmd.size = payload.size();
        if (target > tick && ws_session_step(session.get(), target - tick,
                                             payload.empty() ? nullptr : &cmd) != WS_OK) {
            std::cerr << "TRACE ERROR: " << ws_last_error() << "\n";
            return 1;
        }
        tick = target;
        const std::string& what = kind->as_string();
        if (what == "wind") {
            const std::string wind = replace_all(
                windsim::json_stringify(trace_object(event, "wind")), "$ROOT/", root_text + "/");
            if (ws_session_set_wind(session.get(), wind.c_str()) != WS_OK) {
                std::cerr << "TRACE ERROR: " << ws_last_error() << "\n";
                return 1;
            }
        } else if (what == "command") {
            const auto* data = event.find("data");
            const auto* number = event.find("schema");
            if (data == nullptr || !data->is_string() || number == nullptr ||
                !number->is_number() || data->as_string().size() % 2 != 0 ||
                data->as_string().find_first_not_of("0123456789abcdefABCDEF") !=
                    std::string::npos) {
                std::cerr << "TRACE ERROR: damaged command at tick " << tick << "\n";
                return 1;
            }
            payload.clear();
            const std::string& hex = data->as_string();
            for (std::size_t i = 0; i + 1U < hex.size(); i += 2U) {
                payload.push_back(static_cast<uint8_t>(std::stoul(hex.substr(i, 2U), nullptr, 16)));
            }
            payload_schema = static_cast<uint32_t>(number->as_u64(0));
        } else if (what == "sample" || what == "end") {
            const auto* hash = event.find("hash");
            if (hash == nullptr || !hash->is_string() || hash->as_string().size() != 16 ||
                hash->as_string().find_first_not_of("0123456789abcdefABCDEF") !=
                    std::string::npos) {
                throw std::runtime_error("trace: invalid state hash");
            }
            uint64_t now = 0;
            ws_session_state_hash(session.get(), &now);
            ++compared;
            if (now != std::stoull(hash->as_string(), nullptr, 16) && differ++ == 0U) {
                first_difference = tick;
            }
        }
    }
    std::cout << (differ == 0U && compared > 0U ? "TRACE PASS: " : "TRACE DIFFERS: ")
              << (compared - differ) << "/" << compared << " states equal over " << tick
              << " ticks";
    if (differ > 0U) {
        std::cout << ", first difference at tick " << first_difference;
    }
    std::cout << "\n";
    return differ == 0U && compared > 0U ? 0 : 2;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        register_sports();
        if (argc < 2) {
            std::cout << "Usage: windsim-cli <info|run|replay|verify|trace> [options]\n";
            return 0;
        }
        const std::string subcmd = argv[1];
        std::vector<std::string> args;
        for (int i = 2; i < argc; ++i) {
            args.emplace_back(argv[i]);
        }

        if (subcmd == "info") {
            return cmd_info(args);
        }
        if (subcmd == "run") {
            return cmd_run(args);
        }
        if (subcmd == "replay") {
            return cmd_replay(args);
        }
        if (subcmd == "verify") {
            return cmd_verify(args);
        }
        if (subcmd == "trace") {
            return cmd_trace(args);
        }
        std::cerr << "Unknown command: " << subcmd << "\n";
        return 1;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << "\n";
        return 1;
    }
}
