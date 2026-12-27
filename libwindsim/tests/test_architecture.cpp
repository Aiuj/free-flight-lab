#include "windsim/core/recording.hpp"
#include "windsim/core/session.hpp"
#include "windsim/sports/testing/drift_point/drift_point_sport.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#include <cmath>
#include <iostream>
#include <memory>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

bool near(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

}  // namespace

int main() {
    using namespace windsim;
    using namespace windsim::testing;

    // 1. Uniform wind analytic trajectory (no terrain layer needed!)
    World world;
    world.set_wind(std::make_shared<UniformWind>(Vec3{3.0, -2.0, 0.5}));

    Scenario sc;
    sc.sport_id = "test.drift_point";
    sc.tick_rate_hz = 1000;
    sc.initial_position = {10.0, 20.0, 100.0};

    Session session(std::make_unique<DriftPointSport>(), world, sc, true, 500);
    const std::uint64_t hash0 = session.state_hash();

    const auto cmd_struct = DriftPointCommand::from_values(1.5, 0.5, -0.25);
    const auto cmd_bytes = cmd_struct.to_bytes();
    CommandView cmd{"test.drift_point", kDriftCommandSchemaVersion, cmd_bytes.data(),
                    cmd_bytes.size()};

    session.step(2000, cmd);  // 2.0 seconds
    const Snapshot snap = session.snapshot();
    const double expected_x = 10.0 + (1.5 * 3.0 + 0.5) * 2.0;
    const double expected_y = 20.0 + (1.5 * -2.0 - 0.25) * 2.0;
    const double expected_z = 100.0 + (1.5 * 0.5) * 2.0;
    check(near(snap.common.position.x, expected_x) && near(snap.common.position.y, expected_y) &&
              near(snap.common.position.z, expected_z),
          "Drift point matches analytic uniform-wind trajectory");

    // 2. Record & replay JSONL round-trip
    const Recording rec = session.finalize_recording();
    const std::string jsonl = rec.to_jsonl();
    const Recording rec_loaded = Recording::from_jsonl(jsonl);
    const ReplayResult replay_res = session.replay(rec_loaded);
    check(replay_res.ok && replay_res.checkpoints_checked >= 4,
          "Drift point JSONL record & replay matches all checkpoints");

    // 3. Reset restores exact initial state hash
    session.reset();
    check(session.state_hash() == hash0, "Reset restores exact initial state hash");

    // 4. Scenario on a site without wind.mean must be rejected naming 'wind.mean'
    World empty_world;
    bool rejected_missing_layer = false;
    try {
        Session bad_session(std::make_unique<DriftPointSport>(), empty_world, sc);
    } catch (const std::exception& ex) {
        const std::string msg = ex.what();
        rejected_missing_layer = (msg.find("wind.mean") != std::string::npos);
    }
    check(rejected_missing_layer, "Missing 'wind.mean' layer rejected by name");

    // 5. Reject mismatched sport_id
    Recording wrong_sport = rec_loaded;
    wrong_sport.header.sport_id = "paragliding";
    const ReplayResult res_sport = session.replay(wrong_sport);
    check(!res_sport.ok && res_sport.message.find("sport_id") != std::string::npos,
          "Mismatched sport_id rejected naming sport_id");

    // 6. Reject changed command schema version
    Recording wrong_schema = rec_loaded;
    wrong_schema.header.schemas.command = 99;
    const ReplayResult res_schema = session.replay(wrong_schema);
    check(!res_schema.ok && res_schema.message.find("schemas.command") != std::string::npos,
          "Mismatched command schema rejected naming schema and versions");

    // 7. HostScheduler determinism across 72 Hz, 90 Hz, and stalls (task B7)
    session.reset();
    session.step(1000, cmd);
    const std::uint64_t hash_headless = session.state_hash();

    for (const double hz : {72.0, 90.0}) {
        session.reset();
        HostScheduler sched(0.001, 200);
        const double frame_dt = 1.0 / hz;
        while (session.current_tick() < 1000) {
            const double remaining_s = static_cast<double>(1000 - session.current_tick()) * 0.001;
            const double step_dt = std::min(frame_dt, remaining_s);
            sched.advance_frame(session, step_dt, cmd);
        }
        check(session.state_hash() == hash_headless,
              "HostScheduler matches headless hash at 72/90 Hz");
    }

    // Stall frame test (150 ms stall + normal frames)
    {
        session.reset();
        HostScheduler sched(0.001, 50);  // cap at 50 ticks/frame to exercise overrun reporting
        sched.advance_frame(session, 0.150, cmd);  // overrun occurs
        check(sched.stats().overrun_frames == 1, "Stall triggers bounded catch-up overrun");
        while (session.current_tick() < 1000) {
            sched.advance_frame(session, 0.010, cmd);
        }
        check(session.state_hash() == hash_headless,
              "HostScheduler with stall matches headless hash at equal tick");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_architecture PASSED\n";
    return 0;
}
