#include "windsim/core/math.hpp"
#include "windsim/core/session.hpp"
#include "windsim/sports/paragliding/commands.hpp"
#include "windsim/sports/paragliding/paraglider_sport.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;
std::string g_flight;  // Wing and altitude of the flight under test, for the messages

// One sheet for each set of physics numbers: generic-en-b-24 flies like light-en-b-24.
constexpr std::array<const char*, 4> kWings = {"generic-en-b-p0.json", "light-en-b-24.json",
                                               "generic-en-a-24.json", "generic-en-c-24.json"};

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << " [" << g_flight << "]\n";
        ++g_failures;
    }
}

bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}

windsim::World make_still_world(double ground_z = 0.0) {
    windsim::World w;
    w.set_terrain(std::make_shared<windsim::FlatTerrain>(ground_z));
    w.set_wind(std::make_shared<windsim::UniformWind>(windsim::Vec3{0.0, 0.0, 0.0}));
    return w;
}

windsim::Scenario make_base_scenario(const std::string& integrator = "rk4") {
    windsim::Scenario sc;
    sc.sport_id = "paragliding";
    sc.tick_rate_hz = 1000;
    sc.integrator = integrator;
    sc.initial_position = {0.0, 0.0, 500.0};
    sc.initial_velocity = {0.0, 10.0, -1.2};
    sc.initial_attitude = windsim::quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);
    return sc;
}

void test_thermal_circle() {
    using namespace windsim;
    using namespace windsim::paragliding;
    World world = make_still_world(200);
    SyntheticSoaringParams p;
    p.from_deg = 180;
    p.thermal_reference_alt_m = 250;
    p.thermal_center_enu_m = {-32, 0, 0};
    p.thermal_radius_m = 88;
    p.thermal_decay_height_m = 1050;
    p.airmass_instability = 0.525;
    p.diurnal_scaling_enabled = true;
    p.wind_coupled_thermal_lean = true;
    world.set_wind(std::make_shared<SyntheticSoaringWind>(p, nullptr));
    auto sc = make_base_scenario();
    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    const auto bytes = ParaglidingCommand::from_normalized(0.65, 0.1, 0, 0).to_bytes();
    const CommandView command{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
    session.step(25000, command);
    const double first = session.snapshot().common.position.z;
    check(first > sc.initial_position.z + 10, "Net climb in a synthetic afternoon thermal");
    session.step(25000, command);
    const auto final_pos = session.snapshot().common.position;
    check(final_pos.z > first + 5, "Glider keeps climbing through a second drifting circle");

    printf("Thermal circle: first %.2f m, second %.2f m\n", first - sc.initial_position.z,
           final_pos.z - first);
}

void test_free_fall() {
    using namespace windsim;
    using namespace windsim::paragliding;

    for (const std::string& integ : {"rk4", "semi_implicit_euler"}) {
        const World world = make_still_world(-10000.0);
        Scenario sc = make_base_scenario(integ);
        sc.initial_position = {0.0, 0.0, 500.0};
        sc.initial_velocity = {3.0, 10.0, 2.0};
        sc.numeric_params["aerodynamics_enabled"] = 0.0;
        sc.numeric_params["touchdown_enabled"] = 0.0;

        Session session(std::make_unique<ParagliderSport>(), world, sc, false);
        session.step(2000, CommandView{"paragliding", 0, nullptr, 0});  // 2.0 s
        const Snapshot s = session.snapshot();

        const double t = 2.0;
        const double z_analytic = 500.0 + 2.0 * t - 0.5 * kGravity * t * t;
        const double vz_analytic = 2.0 - kGravity * t;
        const double tol = (integ == "rk4") ? 1e-6 : 0.02;
        check(near(s.common.position.x, 3.0 * t, tol) && near(s.common.position.y, 10.0 * t, tol) &&
                  near(s.common.position.z, z_analytic, tol) &&
                  near(s.common.velocity.z, vz_analytic, tol),
              "Free fall matches analytic projectile");
    }
}

void test_torque_free_rotation() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const World world = make_still_world(-10000.0);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_velocity = {0.0, 0.0, 0.0};
    sc.initial_angular_velocity = {0.4, 0.7, 0.3};  // Non-principal axis spin
    sc.numeric_params["aerodynamics_enabled"] = 0.0;
    sc.numeric_params["gravity_enabled"] = 0.0;
    sc.numeric_params["touchdown_enabled"] = 0.0;

    auto sport = std::make_unique<ParagliderSport>();
    const auto* sport_ptr = sport.get();
    Session session(std::move(sport), world, sc, false);

    const Mat3 I = sport_ptr->derived_model().base_inertia_kgm2;
    const Vec3 w0 = sc.initial_angular_velocity;
    const double L0 = norm(mul(I, w0));
    const double T0 = 0.5 * dot(w0, mul(I, w0));

    session.step(5000, CommandView{"paragliding", 0, nullptr, 0});  // 5.0 s
    const Snapshot s = session.snapshot();
    const Vec3 w1 = s.common.angular_velocity;
    const double L1 = norm(mul(I, w1));
    const double T1 = 0.5 * dot(w1, mul(I, w1));

    check(near(L1, L0, 1e-5), "Torque-free angular momentum conserved");
    check(near(T1, T0, 1e-5), "Torque-free rotational energy conserved");
    check(near(quat_norm(s.common.attitude), 1.0, 1e-9), "Quaternion norm stays 1");
}

void test_steady_trim_glide() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const World world = make_still_world(-1000.0);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 0.0, 1000.0};
    sc.numeric_params["touchdown_enabled"] = 0.0;

    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    session.step(30000, CommandView{"paragliding", 0, nullptr, 0});  // 30 s
    const Snapshot s = session.snapshot();
    const auto payload = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());

    check(payload.airspeed_ms > 5.0 && payload.airspeed_ms < 18.0,
          "Trim glide airspeed settles in plausible band (estimate)");
    check(s.common.velocity.z < -0.3 && s.common.velocity.z > -4.0,
          "Trim glide sink rate settles in plausible band (estimate)");
}

void test_mirrored_turns_and_weight_shift() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const World world = make_still_world(-1000.0);
    Scenario sc = make_base_scenario("rk4");
    sc.numeric_params["touchdown_enabled"] = 0.0;

    auto run_with_cmd = [&](const ParaglidingCommand& c) {
        Session session(std::make_unique<ParagliderSport>(), world, sc, false);
        const auto bytes = c.to_bytes();
        CommandView view{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
        session.step(10000, view);  // 10 s
        return session.snapshot();
    };

    double previous_rate = 0.0;
    for (double brake : {0.2, 0.35, 0.5, 0.65, 0.8, 0.9, 1.0}) {
        const auto right = run_with_cmd(ParaglidingCommand::from_normalized(0.1, brake, 0, 0));
        const auto left = run_with_cmd(ParaglidingCommand::from_normalized(brake, 0.1, 0, 0));
        const double rate = right.common.angular_velocity.z;
        check(rate > previous_rate && near(rate, -left.common.angular_velocity.z, 1e-5),
              "Increasing inside brake progressively tightens both turns");
        previous_rate = rate;
    }
    const auto spiral = run_with_cmd(ParaglidingCommand::from_normalized(1, 0.1, -1, 0));
    // Heading rate over the ground: a steeply banked wing turns mostly about its other body axes.
    const double spiral_heading_rate =
        -quat_rotate(spiral.common.attitude, spiral.common.angular_velocity).z;
    check(spiral_heading_rate < -0.42 && spiral.common.velocity.z < -2.3,
          "Deep left brake and coordinated shift produce a descending turn");

    // Mirrored 50% brakes
    const Snapshot left_brake =
        run_with_cmd(ParaglidingCommand::from_normalized(0.5, 0.0, 0.0, 0.0));
    const Snapshot right_brake =
        run_with_cmd(ParaglidingCommand::from_normalized(0.0, 0.5, 0.0, 0.0));
    check(near(left_brake.common.position.y, right_brake.common.position.y, 1e-4) &&
              near(left_brake.common.position.z, right_brake.common.position.z, 1e-4) &&
              near(left_brake.common.position.x, -right_brake.common.position.x, 1e-4),
          "Mirrored brake turns are symmetric (heading North -> x opposite, y & z equal)");

    // Mirrored weight shift (heading North -> Left is -X, Right is +X)
    const Snapshot left_ws = run_with_cmd(ParaglidingCommand::from_normalized(0.0, 0.0, -1.0, 0.0));
    const Snapshot right_ws = run_with_cmd(ParaglidingCommand::from_normalized(0.0, 0.0, 1.0, 0.0));
    check(near(left_ws.common.position.y, right_ws.common.position.y, 1e-4) &&
              near(left_ws.common.position.z, right_ws.common.position.z, 1e-4) &&
              near(left_ws.common.position.x, -right_ws.common.position.x, 1e-4),
          "Mirrored weight shift turns are symmetric");
    check(left_brake.common.position.x < -5.0 && left_ws.common.position.x < -2.0 &&
              right_ws.common.position.x > 2.0,
          "Left weight shift (-1) turns left (-X when heading North), matching left brake");
}

void test_uniform_wind_invariance() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const Vec3 wind_vel = wind_from_deg_to_velocity(270.0, 5.0);  // +5 m/s East
    const World w_still = make_still_world(-1000.0);
    World w_wind = make_still_world(-1000.0);
    w_wind.set_wind(std::make_shared<UniformWind>(wind_vel));

    Scenario sc_still = make_base_scenario("rk4");
    sc_still.numeric_params["touchdown_enabled"] = 0.0;

    Scenario sc_wind = sc_still;
    sc_wind.initial_velocity = sc_still.initial_velocity + wind_vel;  // Same initial airspeed

    Session s_still(std::make_unique<ParagliderSport>(), w_still, sc_still, false);
    Session s_wind(std::make_unique<ParagliderSport>(), w_wind, sc_wind, false);

    const CommandView cmd{"paragliding", 0, nullptr, 0};
    s_still.step(10000, cmd);
    s_wind.step(10000, cmd);

    const Vec3 p_still = s_still.snapshot().common.position;
    const Vec3 p_wind = s_wind.snapshot().common.position;
    const Vec3 expected = p_still + wind_vel * 10.0;
    check(near(p_wind.x, expected.x, 1e-4) && near(p_wind.y, expected.y, 1e-4) &&
              near(p_wind.z, expected.z, 1e-4),
          "Uniform wind invariance: pos_wind == pos_still + wind * t");
}

void test_touchdown_and_replay() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const World world = make_still_world(100.0);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 0.0, 115.0};  // 15 m AGL

    Session session(std::make_unique<ParagliderSport>(), world, sc, true, 1000);
    const CommandView cmd{"paragliding", 0, nullptr, 0};
    session.step(20000, cmd);  // 20 s — plenty to reach ground

    const auto events = session.poll_events();
    int td_count = 0;
    for (const auto& ev : events) {
        if (ev.type == "touchdown") {
            ++td_count;
            check(near(ev.position.z, 100.0, 0.05), "Touchdown event at terrain height");
        }
    }
    check(td_count == 1, "Exactly one touchdown event emitted");

    const Recording rec = session.finalize_recording();
    const Recording loaded = Recording::from_jsonl(rec.to_jsonl());
    const ReplayResult r = session.replay(loaded);
    check(r.ok && r.checkpoints_checked > 0, "Paragliding touchdown run replays with exact hashes");
}

void test_brake_release_and_turn_recovery() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const World world = make_still_world(-1000.0);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 0.0, 1000.0};
    sc.numeric_params["touchdown_enabled"] = 0.0;

    // 1. Symmetric brake release: hold 0.60 brake for 5 s, then release to 0.0 for 10 s
    {
        Session session(std::make_unique<ParagliderSport>(), world, sc, false);
        const auto brk_bytes = ParaglidingCommand::from_normalized(0.60, 0.60, 0.0, 0.0).to_bytes();
        const CommandView brk_cmd{"paragliding", kCommandSchemaVersion, brk_bytes.data(),
                                  brk_bytes.size()};
        session.step(5000, brk_cmd);
        const Snapshot s_braked = session.snapshot();
        const auto p_braked = ParaglidingSnapshotPayload::from_bytes(s_braked.payload.data(),
                                                                     s_braked.payload.size());

        const auto rel_bytes = ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0).to_bytes();
        const CommandView rel_cmd{"paragliding", kCommandSchemaVersion, rel_bytes.data(),
                                  rel_bytes.size()};
        session.step(10000, rel_cmd);
        const Snapshot s_rec = session.snapshot();
        const auto p_rec =
            ParaglidingSnapshotPayload::from_bytes(s_rec.payload.data(), s_rec.payload.size());

        check(std::isfinite(p_rec.airspeed_ms) && p_rec.airspeed_ms > p_braked.airspeed_ms + 0.5,
              "Brake release recovers airspeed above deep-brake speed");
        check(std::abs(s_rec.common.angular_velocity.y) < 0.05,
              "Pitch rate damps out after symmetric brake release");
    }

    // 2. Turn entry and recovery: right turn for 5 s, then release to neutral for 10 s
    {
        Session session(std::make_unique<ParagliderSport>(), world, sc, false);
        const auto turn_bytes =
            ParaglidingCommand::from_normalized(0.0, 0.50, 0.50, 0.0).to_bytes();
        const CommandView turn_cmd{"paragliding", kCommandSchemaVersion, turn_bytes.data(),
                                   turn_bytes.size()};
        session.step(5000, turn_cmd);
        const Snapshot s_turn = session.snapshot();
        const Vec3 fwd_turn = quat_rotate(s_turn.common.attitude, {1.0, 0.0, 0.0});
        const double hdg_turn_deg = std::atan2(fwd_turn.x, fwd_turn.y) * 180.0 / 3.141592653589793;
        check(hdg_turn_deg > 15.0, "Right brake + weight shift establishes right turn (>15 deg)");

        const auto neu_bytes = ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0).to_bytes();
        const CommandView neu_cmd{"paragliding", kCommandSchemaVersion, neu_bytes.data(),
                                  neu_bytes.size()};
        session.step(15000, neu_cmd);
        const Snapshot s_rec = session.snapshot();
        const Vec3 right_rec = quat_rotate(s_rec.common.attitude, {0.0, 1.0, 0.0});
        const double roll_rad = std::asin(clamp(-right_rec.z, -1.0, 1.0));
        check(std::abs(roll_rad) < 0.10, "Turn recovery returns wings near level (<0.10 rad)");
        check(std::abs(s_rec.common.angular_velocity.x) < 0.08 &&
                  std::abs(s_rec.common.angular_velocity.z) < 0.02,
              "Turn recovery damps roll and yaw rates");
    }
}

// Flat top at 250 m for y > 0, a slope of 20 degrees towards the south, then a field at 215 m.
class LaunchSlope final : public windsim::TerrainProvider {
public:
    [[nodiscard]] windsim::TerrainSample sample(windsim::Vec2 xy) const override {
        const double fall = -xy.y * std::tan(20.0 * windsim::kPi / 180.0);
        if (fall <= 0.0 || fall >= 35.0) {
            return {fall <= 0.0 ? 250.0 : 215.0, windsim::Vec3{0.0, 0.0, 1.0}, true};
        }
        return {250.0 - fall,
                windsim::Vec3{0.0, -std::sin(20.0 * windsim::kPi / 180.0),
                              std::cos(20.0 * windsim::kPi / 180.0)},
                true};
    }
};

windsim::paragliding::ParaglidingSnapshotPayload payload_of(const windsim::Session& session) {
    const auto s = session.snapshot();
    return windsim::paragliding::ParaglidingSnapshotPayload::from_bytes(s.payload.data(),
                                                                        s.payload.size());
}

void send(windsim::Session& session, double brake, double riser, double run, double yaw,
          std::uint64_t ticks) {
    const auto bytes = windsim::paragliding::ParaglidingCommand::from_normalized(
                           brake, brake, 0.0, 0.0, riser, run, yaw)
                           .to_bytes();
    session.step(ticks,
                 windsim::CommandView{"paragliding", windsim::paragliding::kCommandSchemaVersion,
                                      bytes.data(), bytes.size()});
}

void test_ground_launch_inflation_abort_and_replay() {
    using namespace windsim;
    using namespace windsim::paragliding;

    // Launch on a slope of 20 degrees from z=250 m down to a field 35 m lower, with 4 m/s southerly
    // wind (blowing North, +y). Feet that touch again next to the launch run on (ADR-0037), so a
    // landing needs a field away from it. The uniform wind has no slope lift: at 6 m/s the wing
    // would glide over the ground at 17 degrees and skim the slope instead of leaving it.
    World world;
    world.set_terrain(std::make_shared<LaunchSlope>());
    world.set_wind(std::make_shared<UniformWind>(wind_from_deg_to_velocity(180.0, 4.0)));

    Scenario sc = make_base_scenario("rk4");
    sc.start_mode = "ground_launch";
    sc.initial_position = {0.0, 0.0, 260.0};  // Should snap to terrain height 250.0 m
    sc.initial_attitude = quat_from_heading_pitch_roll_enu(3.141592653589793, 0.0, 0.0);  // South

    Session session(std::make_unique<ParagliderSport>(), world, sc, true, 500);
    const std::uint64_t hash0 = session.state_hash();

    const Snapshot s0 = session.snapshot();
    const auto p0 = ParaglidingSnapshotPayload::from_bytes(s0.payload.data(), s0.payload.size());
    check(near(s0.common.position.z, 250.0, 1e-6), "ground_launch snaps initial Z to terrain");
    check(p0.flight_phase == FlightPhase::GroundReady && p0.ground_contact &&
              near(p0.inflation_progress, 0.0, 1e-6),
          "Initial state is GroundReady on terrain with 0 inflation");

    auto send_cmd = [&](double bl, double br, double ws, double sb, double ra, double run,
                        double yaw, std::uint64_t ticks) {
        const auto bytes =
            ParaglidingCommand::from_normalized(bl, br, ws, sb, ra, run, yaw).to_bytes();
        const CommandView view{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
        session.step(ticks, view);
    };

    // Partial inflation then abort back to GroundReady
    send_cmd(0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 500);  // 0.5 s inflate
    const auto p_mid = ParaglidingSnapshotPayload::from_bytes(session.snapshot().payload.data(),
                                                              session.snapshot().payload.size());
    check(p_mid.flight_phase == FlightPhase::Inflating && p_mid.inflation_progress > 0.05 &&
              p_mid.inflation_progress < 0.95,
          "Partial A-riser pull enters Inflating phase");

    send_cmd(0.5, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 2200);  // Release risers + brake -> abort
    const auto p_abort = ParaglidingSnapshotPayload::from_bytes(session.snapshot().payload.data(),
                                                                session.snapshot().payload.size());
    check(p_abort.flight_phase == FlightPhase::GroundReady,
          "Aborting inflation returns cleanly to GroundReady");

    // Full inflation -> GroundHandling -> Liftoff -> Airborne -> Touchdown
    send_cmd(0.0, 0.0, 0.0, 0.0, 1.0, 0.2, 0.0, 2000);  // 2.0 s inflate to overhead
    const auto p_ovh = ParaglidingSnapshotPayload::from_bytes(session.snapshot().payload.data(),
                                                              session.snapshot().payload.size());
    check(p_ovh.flight_phase == FlightPhase::GroundHandling &&
              near(p_ovh.inflation_progress, 1.0, 1e-6),
          "Sustained inflation reaches GroundHandling overhead");

    // Launch run -> liftoff (step in 100 ms increments to observe Airborne before flat-ground
    // touchdown)
    bool saw_airborne = false;
    for (int i = 0; i < 40; ++i) {
        send_cmd(0.15, 0.15, 0.0, 0.0, 0.0, 0.95, 0.0, 100);
        const Snapshot s_step = session.snapshot();
        const auto p_step =
            ParaglidingSnapshotPayload::from_bytes(s_step.payload.data(), s_step.payload.size());
        if (p_step.flight_phase == FlightPhase::Airborne && !p_step.ground_contact) {
            saw_airborne = true;
        }
    }
    check(saw_airborne, "Launch run achieves liftoff into Airborne phase");

    // Fly into uniform wind (zero updraft) until touchdown back on flat terrain
    send_cmd(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 60000);
    const Snapshot s_end = session.snapshot();
    const auto p_end =
        ParaglidingSnapshotPayload::from_bytes(s_end.payload.data(), s_end.payload.size());
    check(p_end.flight_phase == FlightPhase::Landed && p_end.touchdown && p_end.ground_contact,
          "Airborne flight settles cleanly into Landed phase on terrain");

    const auto events = session.poll_events();
    bool saw_start = false, saw_abort = false, saw_overhead = false, saw_liftoff = false,
         saw_touchdown = false;
    for (const auto& ev : events) {
        if (ev.type == "inflation_started")
            saw_start = true;
        if (ev.type == "inflation_aborted")
            saw_abort = true;
        if (ev.type == "canopy_overhead")
            saw_overhead = true;
        if (ev.type == "liftoff")
            saw_liftoff = true;
        if (ev.type == "touchdown")
            saw_touchdown = true;
    }
    check(saw_start && saw_abort && saw_overhead && saw_liftoff && saw_touchdown,
          "All launch/abort/overhead/liftoff/touchdown lifecycle events emitted");

    // Replay verification
    const std::uint64_t final_hash = session.state_hash();
    const Recording rec = session.finalize_recording();
    const ReplayResult rep = session.replay(Recording::from_jsonl(rec.to_jsonl()));
    check(
        rep.ok && rep.checkpoints_checked > 0 && rep.checkpoints_matched == rep.checkpoints_checked,
        "Full ground-launch to landing recording replays with exact hashes");

    // Reset restores exact initial hash and repeatability
    session.reset();
    check(session.state_hash() == hash0, "Reset after landing restores exact GroundReady hash");
    send_cmd(0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 500);
    send_cmd(0.5, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, 2200);
    send_cmd(0.0, 0.0, 0.0, 0.0, 1.0, 0.2, 0.0, 2000);
    send_cmd(0.15, 0.15, 0.0, 0.0, 0.0, 0.95, 0.0, 4000);
    send_cmd(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 60000);
    check(session.state_hash() == final_hash,
          "Repeated ground-launch to landing run produces bit-identical final hash");
}

void test_forward_and_reverse_launch() {
    using namespace windsim;
    using namespace windsim::paragliding;

    // 1. Forward launch in light/calm wind: running alone (without holding A-risers) raises the
    // wing overhead in zero wind and achieves liftoff in a light breeze (< 3.5 m/s).
    {
        World world = make_still_world(250.0);
        Scenario sc = make_base_scenario("rk4");
        sc.start_mode = "ground_launch";
        sc.initial_position = {0.0, 0.0, 250.0};
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);  // North
        Session session(std::make_unique<ParagliderSport>(), world, sc, true, 500);

        const auto run_bytes =
            ParaglidingCommand::from_normalized(0.10, 0.10, 0.0, 0.0, 0.0, 1.0, 0.0).to_bytes();
        const CommandView run_cmd{"paragliding", kCommandSchemaVersion, run_bytes.data(),
                                  run_bytes.size()};

        bool saw_inflating = false;
        bool saw_overhead = false;
        for (int i = 0; i < 60; ++i) {
            session.step(100, run_cmd);
            const auto p = ParaglidingSnapshotPayload::from_bytes(
                session.snapshot().payload.data(), session.snapshot().payload.size());
            if (p.flight_phase == FlightPhase::Inflating) {
                saw_inflating = true;
            } else if (p.flight_phase == FlightPhase::GroundHandling) {
                saw_overhead = true;
                break;
            }
        }
        check(saw_inflating && saw_overhead,
              "Forward launch in zero wind inflates canopy overhead by running alone");
    }
    {
        World world;
        world.set_terrain(std::make_shared<FlatTerrain>(250.0));
        world.set_wind(std::make_shared<UniformWind>(wind_from_deg_to_velocity(0.0, 2.5)));
        Scenario sc = make_base_scenario("rk4");
        sc.start_mode = "ground_launch";
        sc.initial_position = {0.0, 0.0, 250.0};
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);  // North (into wind)
        Session session(std::make_unique<ParagliderSport>(), world, sc, true, 500);

        const auto run_bytes =
            ParaglidingCommand::from_normalized(0.10, 0.10, 0.0, 0.0, 0.0, 1.0, 0.0).to_bytes();
        const CommandView run_cmd{"paragliding", kCommandSchemaVersion, run_bytes.data(),
                                  run_bytes.size()};
        bool saw_airborne = false;
        for (int i = 0; i < 60; ++i) {
            session.step(100, run_cmd);
            const auto p = ParaglidingSnapshotPayload::from_bytes(
                session.snapshot().payload.data(), session.snapshot().payload.size());
            if (p.flight_phase == FlightPhase::Airborne) {
                saw_airborne = true;
                break;
            }
        }
        check(saw_airborne, "Forward launch in light 2.5 m/s breeze lifts off by running alone");
    }

    // 2. Reverse launch in 5 m/s breeze: facing the wing (back to the wind), A-risers raise the
    // canopy overhead without lifting off backwards; turning around 180 deg and running lifts off.
    {
        World world;
        world.set_terrain(std::make_shared<FlatTerrain>(250.0));
        world.set_wind(std::make_shared<UniformWind>(wind_from_deg_to_velocity(180.0, 5.0)));
        Scenario sc = make_base_scenario("rk4");
        sc.start_mode = "ground_launch";
        sc.initial_position = {0.0, 0.0, 250.0};
        // Wind blows from South (180) to North (+y). Facing North puts wind on the pilot's back.
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);
        Session session(std::make_unique<ParagliderSport>(), world, sc, true, 500);

        const auto pull_bytes =
            ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0).to_bytes();
        const CommandView pull_cmd{"paragliding", kCommandSchemaVersion, pull_bytes.data(),
                                   pull_bytes.size()};
        session.step(2500, pull_cmd);
        const auto p_ovh = ParaglidingSnapshotPayload::from_bytes(
            session.snapshot().payload.data(), session.snapshot().payload.size());
        check(p_ovh.flight_phase == FlightPhase::GroundHandling &&
                  near(p_ovh.inflation_progress, 1.0, 1e-6),
              "Reverse launch facing the wing raises canopy overhead in breeze");

        // Trying to run while still facing backwards must not lift off backwards.
        const auto back_bytes =
            ParaglidingCommand::from_normalized(0.10, 0.10, 0.0, 0.0, 0.0, 1.0, 0.0).to_bytes();
        session.step(500, CommandView{"paragliding", kCommandSchemaVersion, back_bytes.data(),
                                      back_bytes.size()});
        const auto p_still_back = ParaglidingSnapshotPayload::from_bytes(
            session.snapshot().payload.data(), session.snapshot().payload.size());
        check(p_still_back.flight_phase != FlightPhase::Airborne,
              "Reverse launch does not lift off backwards before turning around");

        // Turn around 180 deg to face into the wind (South), then run to lift off.
        const auto turn_bytes =
            ParaglidingCommand::from_normalized(0.15, 0.15, 0.0, 0.0, 0.0, 0.0, 1.0).to_bytes();
        session.step(2800, CommandView{"paragliding", kCommandSchemaVersion, turn_bytes.data(),
                                       turn_bytes.size()});

        const auto go_bytes =
            ParaglidingCommand::from_normalized(0.10, 0.10, 0.0, 0.0, 0.0, 1.0, 0.0).to_bytes();
        bool saw_airborne = false;
        for (int i = 0; i < 30; ++i) {
            session.step(100, CommandView{"paragliding", kCommandSchemaVersion, go_bytes.data(),
                                          go_bytes.size()});
            const auto p_step = ParaglidingSnapshotPayload::from_bytes(
                session.snapshot().payload.data(), session.snapshot().payload.size());
            if (p_step.flight_phase == FlightPhase::Airborne) {
                saw_airborne = true;
                break;
            }
        }
        check(saw_airborne, "Reverse launch lifts off after turning around and running");
    }
}

// ADR-0037: the wing needs air, is checked with the brakes, and the feet leave the ground smoothly.
void test_launch_behaves_like_a_wing() {
    using namespace windsim;
    using namespace windsim::paragliding;
    std::vector<std::unique_ptr<World>> worlds;
    const auto session_in = [&worlds](double from_deg, double speed_ms, double heading_deg,
                                      bool slope) {
        // The session refers to its world, which must stay where it is.
        worlds.push_back(std::make_unique<World>());
        World& world = *worlds.back();
        if (slope) {
            world.set_terrain(std::make_shared<LaunchSlope>());
        } else {
            world.set_terrain(std::make_shared<FlatTerrain>(250.0));
        }
        world.set_wind(
            std::make_shared<UniformWind>(wind_from_deg_to_velocity(from_deg, speed_ms)));
        Scenario sc = make_base_scenario("rk4");
        sc.start_mode = "ground_launch";
        sc.initial_position = {0.0, 0.0, 250.0};
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(heading_deg * kPi / 180.0, 0.0, 0.0);
        return Session(std::make_unique<ParagliderSport>(), world, sc, true, 500);
    };

    // No air, no wing: the risers alone do nothing, and a wing left alone in calm air comes down.
    {
        Session calm = session_in(0.0, 0.0, 180.0, true);
        send(calm, 0.0, 1.0, 0.0, 0.0, 4000);
        check(payload_of(calm).inflation_progress < 0.05, "No wind and no run: no inflation");
        send(calm, 0.1, 1.0, 0.5, 0.0, 4500);
        bool up = false;
        for (int i = 0; i < 40 && !up; ++i) {
            send(calm, 0.1, 1.0, 0.7, 0.0, 100);
            up = payload_of(calm).flight_phase == FlightPhase::GroundHandling;
        }
        check(up, "A run raises the wing in calm air");
        send(calm, 0.1, 0.0, 0.0, 0.0, 6000);
        check(payload_of(calm).flight_phase == FlightPhase::GroundReady,
              "The wing comes down when the pilot stops in calm air");
    }

    // The wing overshoots, and brakes check it. In strong wind an unchecked wing folds.
    const auto highest = [&](double wind_ms, double brake, bool& folded) {
        Session s = session_in(180.0, wind_ms, 180.0, false);
        double top = -10.0;
        for (int i = 0; i < 300; ++i) {
            send(s, brake, 1.0, 0.0, 0.0, 20);
            top = std::max(top, payload_of(s).canopy_pitch_rad);
        }
        folded = false;
        for (const auto& ev : s.poll_events()) {
            folded = folded || ev.type == "canopy_overshoot";
        }
        return top;
    };
    bool folded = false;
    const double unchecked = highest(4.0, 0.0, folded);
    check(!folded && unchecked > 0.25 && unchecked < 0.60, "The wing overshoots, but not too far");
    check(highest(4.0, 0.3, folded) < 0.4 * unchecked, "Brakes check the overshoot");
    highest(8.0, 0.0, folded);
    check(folded, "Strong wind, risers held and no brakes: the wing shoots ahead and folds");
    highest(8.0, 0.3, folded);
    check(!folded, "The same with some brake: it stays");

    // Calm air on a slope: take-off without a jump in speed or height.
    {
        Session s = session_in(0.0, 0.0, 180.0, true);
        Vec3 before = s.snapshot().common.velocity;
        double z_before = s.snapshot().common.position.z;
        bool airborne = false;
        double left_s = 0.0;
        for (int i = 0; i < 10000 && !airborne; ++i) {
            before = s.snapshot().common.velocity;
            z_before = s.snapshot().common.position.z;
            send(s, 0.15, i < 3000 ? 1.0 : 0.0, 1.0, 0.0, 1);
            airborne = payload_of(s).flight_phase == FlightPhase::Airborne;
            left_s = 0.001 * i;
        }
        const auto after = s.snapshot().common;
        check(airborne && left_s > 2.5 && left_s < 8.0, "Calm air: the run leads to a take-off");
        check(norm(after.velocity - before) < 0.6 && std::abs(after.position.z - z_before) < 0.1,
              "The feet leave the ground without a jump");
        send(s, 0.10, 0.0, 1.0, 0.0, 6000);
        const Vec3 away = s.snapshot().common.position;
        check(payload_of(s).flight_phase == FlightPhase::Airborne &&
                  away.z - LaunchSlope{}.sample({away.x, away.y}).height_m > 5.0,
              "The wing flies away from the slope");
    }

    // The host sets the wind after the start: the wing lies behind the pilot all the same.
    {
        Session s = session_in(0.0, 5.0, 180.0, true);
        check(std::abs(payload_of(s).canopy_yaw_rad) > 3.0, "Wind in the back: the wing in front");
        worlds.back()->set_wind(
            std::make_shared<UniformWind>(wind_from_deg_to_velocity(180.0, 2.5)));
        send(s, 0.1, 1.0, 1.0, 0.0, 5000);
        check(payload_of(s).flight_phase == FlightPhase::Airborne,
              "Running at once in the new wind takes off");
    }

    // Feet that touch again near the launch run on.
    {
        Session s = session_in(180.0, 6.0, 180.0, false);
        send(s, 0.1, 1.0, 1.0, 0.0, 2500);
        send(s, 0.1, 0.0, 0.0, 0.0, 8000);
        bool ran_on = false, ended = false;
        for (const auto& ev : s.poll_events()) {
            ran_on = ran_on || ev.type == "launch_run_on";
            ended = ended || ev.type == "touchdown" || ev.type == "flight_ended";
        }
        check(ran_on && !ended, "A hop does not end the flight");
    }

    // Facing the wing: it stays where it is while the pilot turns round under it.
    {
        Session s = session_in(180.0, 5.0, 0.0, false);
        check(std::abs(payload_of(s).canopy_yaw_rad) > 3.0, "Wind in the back: facing the wing");
        send(s, 0.0, 1.0, 0.0, 0.0, 2500);
        check(std::abs(payload_of(s).canopy_yaw_rad) > 2.9, "The wing rises in front of the pilot");
        send(s, 0.1, 0.0, 0.0, 1.0, 2650);
        const auto p = payload_of(s);
        check(p.flight_phase == FlightPhase::GroundHandling && std::abs(p.canopy_yaw_rad) < 0.4,
              "The pilot has turned under the wing");
    }
}

void test_light_wing_sheet_load_and_flight() {
    using namespace windsim;
    using namespace windsim::paragliding;

    const std::filesystem::path wing_path = std::filesystem::path(WINDSIM_SOURCE_DIR) /
                                            "equipment" / "paragliding" / "light-en-b-24.json";
    check(std::filesystem::exists(wing_path), "Light EN-B 24 JSON exists in library");

    const WingSheet sheet = WingSheet::load_file(wing_path);
    check(sheet.id == "light-en-b-24", "Loaded Light EN-B wing sheet ID matches");
    check(sheet.cells == 55U, "Light EN-B 24 has 55 cells");
    check(near(sheet.flat_area_m2, 23.8, 1e-6), "Light EN-B 24 flat area is 23.8 m^2");
    check(near(sheet.projected_area_m2, 20.33, 1e-6), "Light EN-B 24 projected area is 20.33 m^2");
    check(near(sheet.projected_span_m, 9.22, 1e-6), "Light EN-B 24 projected span is 9.22 m");
    check(near(sheet.glider_weight_kg, 3.32, 1e-6), "Light EN-B 24 glider weight is 3.32 kg");

    std::ifstream ifs(wing_path, std::ios::binary);
    std::ostringstream ss;
    ss << ifs.rdbuf();

    const World world = make_still_world(-1000.0);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 0.0, 1000.0};
    sc.numeric_params["touchdown_enabled"] = 0.0;
    sc.equipment_json = ss.str();

    Session session_a(std::make_unique<ParagliderSport>(), world, sc, false);
    Session session_b(std::make_unique<ParagliderSport>(), world, sc, false);
    const auto trim_bytes = ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0).to_bytes();
    const CommandView trim_cmd{"paragliding", kCommandSchemaVersion, trim_bytes.data(),
                               trim_bytes.size()};
    session_a.step(20000, trim_cmd);
    session_b.step(20000, trim_cmd);

    const Snapshot s = session_a.snapshot();
    const auto p = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
    check(p.airspeed_ms > 5.0 && p.airspeed_ms < 18.0,
          "Light EN-B 24 trim airspeed is within plausible EN-B range");
    check(s.common.velocity.z < -0.3 && s.common.velocity.z > -4.0,
          "Light EN-B 24 steady sink rate is within plausible EN-B range");
    check(session_a.state_hash() == session_b.state_hash(),
          "Light EN-B 24 flight is bit-for-bit deterministic");
}

void test_lee_rotor_surges_and_asymmetric_collapse() {
    using namespace windsim;
    using namespace windsim::paragliding;

    // Analytic E-W ridge crest at y = 0 (300 m), lee valley to the North (+y, 180 m)
    class LeeRidgeTerrain final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double y = xy.y;
            const double h = 180.0 + 120.0 * std::exp(-(y / 80.0) * (y / 80.0));
            return TerrainSample{h, Vec3{0.0, 0.0, 1.0}, true};
        }
    };

    auto terrain = std::make_shared<LeeRidgeTerrain>();
    SyntheticSoaringParams wp;
    wp.from_deg = 180.0;  // Strong southerly breeze blowing North (+y) over the crest
    wp.speed_ms = 9.0;
    wp.speed_variation_ms = 0.6;
    wp.speed_cycle_s = 30.0;
    wp.airmass_instability = 0.0;
    wp.turbulence_enabled = true;
    wp.turbulence_scale = 1.0;

    World world;
    world.set_terrain(terrain);
    world.set_wind(std::make_shared<SyntheticSoaringWind>(wp, terrain.get()));

    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 110.0, 265.0};  // Behind crest in lee rotor zone
    sc.initial_velocity = {9.5, 9.0, -1.0};     // Flying East across the lee rotor
    sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.5 * 3.141592653589793, 0.0, 0.0);
    sc.numeric_params["touchdown_enabled"] = 0.0;

    Session session(std::make_unique<ParagliderSport>(), world, sc, true, 1000);
    const auto trim_bytes = ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.3).to_bytes();
    const CommandView cmd{"paragliding", kCommandSchemaVersion, trim_bytes.data(),
                          trim_bytes.size()};

    double max_turb = 0.0;
    double max_surge = 0.0;
    double max_collapse = 0.0;
    bool saw_rotor_zone = false;

    for (int i = 0; i < 80; ++i) {
        session.step(100, cmd);  // 8.0 seconds total
        const Snapshot s = session.snapshot();
        const auto p = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
        max_turb = std::max(max_turb, p.turbulence_intensity);
        max_surge = std::max(max_surge, std::abs(p.canopy_surge_rad));
        max_collapse = std::max(max_collapse, std::max(p.collapse_left, p.collapse_right));
        if (p.turbulence_zone == TurbulenceZone::TerrainRotor) {
            saw_rotor_zone = true;
        }
    }

    check(saw_rotor_zone && max_turb > 0.45,
          "Flight behind ridge in strong breeze detects severe TerrainRotor turbulence");
    check(max_surge > 0.06, "Lee rotor induces realistic canopy pitch surges (abattees)");
    check(max_collapse > 0.15, "Lee rotor triggers asymmetric/frontal collapse when unbraked");

    // Exact replay determinism check across turbulent collapse sequence
    const Recording rec = session.finalize_recording();
    const ReplayResult rep = session.replay(Recording::from_jsonl(rec.to_jsonl()));
    check(
        rep.ok && rep.checkpoints_checked > 0 && rep.checkpoints_matched == rep.checkpoints_checked,
        "Turbulent lee-rotor collapse flight replays with bit-identical state hashes");
}

// Owner report: behind the crest of La Romaniere, where the relief drops by only some 20 m, nothing
// happened. The rotor must fold the wing there, on one side more than the other, and only in wind.
void test_small_crest_folds_one_side_in_wind_only() {
    using namespace windsim;
    using namespace windsim::paragliding;

    // Slope up to a crest at y = 0 (280 m), then a plateau 20 m lower.
    class SmallCrest final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double slope = 100.0 * std::exp(-(xy.y / 150.0) * (xy.y / 150.0));
            const double lee = 80.0 + 20.0 * std::exp(-(xy.y / 60.0) * (xy.y / 60.0));
            return TerrainSample{180.0 + (xy.y < 0.0 ? slope : lee), Vec3{0.0, 0.0, 1.0}, true};
        }
    };
    const auto terrain = std::make_shared<SmallCrest>();
    double worst[2] = {}, asymmetry[2] = {};
    for (int windy = 0; windy < 2; ++windy) {
        for (const double y : {60.0, 90.0, 120.0}) {
            SyntheticSoaringParams wp;
            wp.from_deg = 180.0;
            wp.speed_ms = windy ? 6.5 : 2.5;
            wp.speed_variation_ms = 0.0;
            wp.airmass_instability = 0.0;
            wp.lee_rotor_enabled = true;
            wp.surface_layer_enabled = true;
            World world;
            world.set_terrain(terrain);
            world.set_wind(std::make_shared<SyntheticSoaringWind>(wp, terrain.get()));
            Scenario sc = make_base_scenario("rk4");
            sc.initial_position = {0.0, y, 295.0};
            sc.initial_velocity = {9.5, wp.speed_ms, -1.0};
            sc.initial_attitude =
                quat_from_heading_pitch_roll_enu(0.5 * 3.141592653589793, 0.0, 0.0);
            Session session(std::make_unique<ParagliderSport>(), world, sc, true, 1000);
            const auto bytes = ParaglidingCommand::from_normalized(0.05, 0.05, 0.0, 0.0).to_bytes();
            const CommandView cmd{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
            for (int i = 0; i < 160; ++i) {
                session.step(50, cmd);
                const Snapshot s = session.snapshot();
                if (s.common.position.z -
                        terrain->sample({s.common.position.x, s.common.position.y}).height_m <
                    3.0)
                    break;
                const auto p =
                    ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
                worst[windy] = std::max({worst[windy], p.collapse_left, p.collapse_right});
                asymmetry[windy] =
                    std::max(asymmetry[windy], std::abs(p.collapse_left - p.collapse_right));
            }
        }
    }
    printf("Small crest: worst collapse %.2f / %.2f, asymmetry %.2f / %.2f (2.5 / 6.5 m/s)\n",
           worst[0], worst[1], asymmetry[0], asymmetry[1]);
    check(worst[0] < 0.05, "No collapse behind a small crest in a light breeze");
    check(worst[1] > 0.20, "The rotor behind a 20 m crest folds the wing in 23 km/h");
    check(asymmetry[1] > 0.25, "and one side more than the other");
}

// Sustained full travel must stay flyable: no dive, no inversion, no runaway rotation, and
// the wing must settle after release (owner report: behaviour "goes crazy").
void test_full_control_stays_bounded_and_recovers() {
    using namespace windsim;
    using namespace windsim::paragliding;
    constexpr double kDeg = 180.0 / 3.141592653589793;

    for (const char* wing : kWings) {
        g_flight = wing;
        std::ifstream ifs(
            std::filesystem::path(WINDSIM_SOURCE_DIR) / "equipment" / "paragliding" / wing,
            std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        const World world = make_still_world(-3000.0);
        Scenario sc = make_base_scenario("rk4");
        sc.initial_position = {0.0, 0.0, 1000.0};
        sc.numeric_params["touchdown_enabled"] = 0.0;
        sc.equipment_json = ss.str();

        struct Case {
            double left, right, shift;
        };
        for (const Case c : {Case{1.0, 0.0, 0.0}, Case{1.0, 0.0, -1.0}, Case{0.0, 1.0, 1.0},
                             Case{0.0, 0.0, -1.0}, Case{1.0, 1.0, 0.0}}) {
            Session session(std::make_unique<ParagliderSport>(), world, sc, false);
            double max_pitch = 0.0, max_roll = 0.0, max_rate = 0.0, max_speed = 0.0;
            bool inverted = false;
            const auto fly = [&](const ParaglidingCommand& command, int steps) {
                const auto bytes = command.to_bytes();
                for (int i = 0; i < steps; ++i) {
                    session.step(50, CommandView{"paragliding", kCommandSchemaVersion, bytes.data(),
                                                 bytes.size()});
                    const auto s = session.snapshot().common;
                    const Vec3 fwd = quat_rotate(s.attitude, {1.0, 0.0, 0.0});
                    const Vec3 right = quat_rotate(s.attitude, {0.0, 1.0, 0.0});
                    max_pitch = std::max(max_pitch, std::abs(std::asin(clamp(fwd.z, -1.0, 1.0))));
                    max_roll = std::max(max_roll, std::abs(std::asin(clamp(right.z, -1.0, 1.0))));
                    max_rate = std::max(max_rate, norm(s.angular_velocity));
                    max_speed = std::max(max_speed, norm(s.velocity));
                    inverted = inverted || quat_rotate(s.attitude, {0.0, 0.0, 1.0}).z > 0.0;
                }
            };
            // Full brake held on is a spiral dive, with weight shift since v0.4.0 of the sport and
            // alone since v0.5.0 (ADR-0017): it is meant to be steeper and faster, and to need
            // longer to bleed its speed off.
            const bool spiral = c.left != c.right;
            fly(ParaglidingCommand::from_normalized(c.left, c.right, c.shift, 0.0), 400);  // 20 s
            check(!inverted && max_pitch * kDeg < (spiral ? 50.0 : 45.0) &&
                      max_roll * kDeg < (spiral ? 66.0 : 60.0),
                  "Sustained full control keeps the wing overhead");
            check(max_rate * kDeg < 90.0 && max_speed < (spiral ? 25.0 : 22.0),
                  "Sustained full control keeps rotation and speed bounded");
            const double turn = c.right - c.left + c.shift;
            if (turn != 0.0) {
                check(session.snapshot().common.angular_velocity.z * turn > 0.0,
                      "Brake and weight shift turn towards the commanded side");
            }

            fly(ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0), spiral ? 280 : 160);
            max_pitch = max_roll = max_rate = 0.0;
            fly(ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0), 160);
            check(max_roll * kDeg < 8.0 && max_pitch * kDeg < 15.0 && max_rate * kDeg < 12.0,
                  "Wing settles within 8 s of releasing full control (14 s after a spiral)");
        }
    }
}

// Steep turns must bank the wing to the inside like a pendulum, not skid it flat overhead
// (owner report). Bank is compared with the coordinated value atan(V * yaw_rate / g).
void test_steep_turns_bank_into_the_turn() {
    using namespace windsim;
    using namespace windsim::paragliding;
    constexpr double kDeg = 180.0 / 3.141592653589793;
    for (const char* wing : kWings) {
        g_flight = wing;
        std::ifstream ifs(
            std::filesystem::path(WINDSIM_SOURCE_DIR) / "equipment" / "paragliding" / wing,
            std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        const World world = make_still_world(-3000.0);
        Scenario sc = make_base_scenario("rk4");
        sc.numeric_params["touchdown_enabled"] = 0.0;
        sc.equipment_json = ss.str();
        // Thinner air raises the speed; a turn tuned at one altitude once stalled at another.
        for (const double altitude_m : {300.0, 1500.0, 3000.0}) {
            sc.initial_position.z = altitude_m;
            double previous_bank = 0.0;
            // More than 68 % of brake difference held on is a spiral dive since v0.5.0 (ADR-0017):
            // it still banks and loads, but the flat-turn coordination formula no longer applies.
            for (const auto& command : {ParaglidingCommand::from_normalized(0.0, 0.4, 0.0, 0.0),
                                        ParaglidingCommand::from_normalized(0.0, 0.65, 0.0, 0.0),
                                        ParaglidingCommand::from_normalized(0.0, 1.0, 0.0, 0.0)}) {
                Session session(std::make_unique<ParagliderSport>(), world, sc, false);
                const auto bytes = command.to_bytes();
                session.step(20000, CommandView{"paragliding", kCommandSchemaVersion, bytes.data(),
                                                bytes.size()});
                const Snapshot s = session.snapshot();
                const auto p =
                    ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
                const Vec3 right = quat_rotate(s.common.attitude, {0.0, 1.0, 0.0});
                const double bank = -std::asin(clamp(right.z, -1.0, 1.0));
                const double yaw_rate =
                    -quat_rotate(s.common.attitude, s.common.angular_velocity).z;
                const double coordinated = std::atan(p.airspeed_ms * yaw_rate / kGravity);
                check(bank > previous_bank + 0.05, "More control gives more bank towards the turn");
                previous_bank = bank;
                if (command.brake_right() == 1.0) {
                    // The nose drops in a spiral, so the roll angle alone understates the lean of
                    // the wing: measure the angle between its normal and the vertical.
                    const Vec3 normal = quat_rotate(s.common.attitude, {0.0, 0.0, 1.0});
                    const double tilt = std::acos(clamp(std::abs(normal.z), 0.0, 1.0));
                    check(tilt * kDeg > 38.0 && p.load_factor > 1.2,
                          "Full brake banks beyond 38 deg and loads the pilot");
                    continue;
                }
                check(p.spiral == 0.0, "A steep turn is not yet a spiral");
                check(std::abs(bank - coordinated) * kDeg < 12.0,
                      "Turn is coordinated instead of skidding flat");
                check(std::abs(p.beta_rad) * kDeg < 8.0, "Sideslip stays small in a steep turn");
            }
        }
    }
}

void test_descent_manoeuvres() {
    using namespace windsim;
    using namespace windsim::paragliding;
    for (const char* wing : kWings) {
        g_flight = wing;
        std::ifstream ifs(
            std::filesystem::path(WINDSIM_SOURCE_DIR) / "equipment" / "paragliding" / wing,
            std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        const World world = make_still_world(-3000.0);
        Scenario sc = make_base_scenario("rk4");
        sc.initial_position = {0.0, 0.0, 1000.0};
        sc.numeric_params["touchdown_enabled"] = 0.0;
        sc.equipment_json = ss.str();
        Session session(std::make_unique<ParagliderSport>(), world, sc, true, 1000);
        std::vector<std::string> seen;
        double mean_sink = 0.0;
        double max_pitch_rad = 0.0;
        // Flies for `seconds`; the mean sink covers the last three quarters.
        const auto fly = [&](const ParaglidingCommand& c, int seconds) {
            const auto bytes = c.to_bytes();
            const CommandView view{"paragliding", kCommandSchemaVersion, bytes.data(),
                                   bytes.size()};
            session.step(static_cast<Tick>(seconds) * 250U, view);
            const double z = session.snapshot().common.position.z;
            max_pitch_rad = 0.0;
            for (int i = 0; i < seconds * 3; ++i) {
                session.step(250, view);
                const Vec3 fwd = quat_rotate(session.snapshot().common.attitude, {1.0, 0.0, 0.0});
                max_pitch_rad = std::max(max_pitch_rad, std::abs(std::asin(clamp(fwd.z, -1., 1.))));
            }
            const Snapshot s = session.snapshot();
            mean_sink = (z - s.common.position.z) / (0.75 * seconds);
            for (const auto& ev : session.poll_events()) {
                seen.push_back(ev.type);
            }
            return ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
        };
        const auto trim = ParaglidingCommand::from_normalized(0, 0, 0, 0);
        const auto ears = ParaglidingCommand::from_normalized(0, 0, 0, 0, 0, 0, 0, 1);
        const auto b_stall = ParaglidingCommand::from_normalized(0, 0, 0, 0, 0, 0, 0, 0, 1);
        const auto reserve = ParaglidingCommand::from_normalized(0, 0, 0, 0, 0, 0, 0, 0, 0, 1);

        fly(trim, 20);
        const double trim_sink = mean_sink;
        const auto p_ears = fly(ears, 20);
        check(p_ears.big_ears > 0.99 && mean_sink > trim_sink + 1.0 && mean_sink < 4.5,
              "Big ears add 1 to 3 m/s of sink");
        check(p_ears.airspeed_ms > 7.0 && p_ears.airspeed_ms > 2.0 * mean_sink,
              "Big ears keep forward speed above sink");
        check(fly(trim, 12).big_ears == 0.0 && mean_sink < trim_sink + 0.6,
              "Released ears reopen and normal glide returns");

        // Held together, as in a real descent on ears: the bar and the harness still work.
        fly(ears, 40);
        const auto p_only_ears = fly(ears, 40);
        const double ears_sink = mean_sink;
        const auto ears_bar = ParaglidingCommand::from_normalized(0, 0, 0, 1, 0, 0, 0, 1);
        fly(ears_bar, 40);
        const auto p_bar = fly(ears_bar, 40);
        const double bar_sink = mean_sink;
        check(p_bar.big_ears > 0.99 && p_bar.smoothed_speed_bar > 0.99 &&
                  bar_sink > trim_sink + 1.0 && p_bar.airspeed_ms > 7.0,
              "Speed bar works while the ears stay folded");
        // The generic wing mushes with full ears, and the bar brings it back to normal flight.
        if (std::string_view(wing) == "light-en-b-24.json") {
            check(bar_sink > ears_sink + 0.2 && p_bar.airspeed_ms > p_only_ears.airspeed_ms + 0.4,
                  "Speed bar on big ears flies faster and sinks faster");
        }
        const auto ears_bar_lean = ParaglidingCommand::from_normalized(0, 0, 1, 1, 0, 0, 0, 1);
        const auto heading = [&] {
            const Vec3 fwd = quat_rotate(session.snapshot().common.attitude, {1.0, 0.0, 0.0});
            return std::atan2(fwd.x, fwd.y);
        };
        fly(ears_bar_lean, 6);
        const double h0 = heading();
        const auto p_lean = fly(ears_bar_lean, 4);
        const double turned = std::remainder(heading() - h0, 2.0 * 3.14159265358979323846);
        check(p_lean.big_ears > 0.99 && turned > 0.1 && p_lean.collapse_left == 0.0 &&
                  p_lean.collapse_right == 0.0,
              "Weight shift steers on big ears and speed bar, without a collapse");
        fly(trim, 20);

        const auto p_stall = fly(b_stall, 12);
        check(p_stall.b_stall > 0.99 && mean_sink > 6.0 && mean_sink < 10.0,
              "B-stall sinks at 6 to 10 m/s");
        const auto p_exit = fly(trim, 12);
        check(p_exit.b_stall == 0.0 && p_exit.airspeed_ms > 7.0 && mean_sink < 3.0 &&
                  max_pitch_rad < 0.7,
              "B-stall exit flies again without a dive");

        fly(reserve, 3);
        const auto p_reserve = fly(trim, 12);  // Letting go of the handle changes nothing
        check(p_reserve.reserve == 1.0 && mean_sink > 4.5 && mean_sink < 6.5,
              "The reserve opens once and sinks at about 5.5 m/s");
        for (const char* type : {"b_stall_entry", "b_stall_exit", "reserve_thrown"}) {
            check(std::count(seen.begin(), seen.end(), type) == 1,
                  "Each manoeuvre event is emitted once");
        }

        const Recording rec = session.finalize_recording();
        const ReplayResult rep = session.replay(Recording::from_jsonl(rec.to_jsonl()));
        check(rep.ok && rep.checkpoints_checked > 0 &&
                  rep.checkpoints_matched == rep.checkpoints_checked,
              "Descent manoeuvres replay with bit-identical state hashes");
    }

    // Older command payloads stay readable.
    const auto bytes = ParaglidingCommand::from_normalized(0.2, 0.3, 0.1, 0, 0, 0, 0, 1).to_bytes();
    const auto v1 = ParaglidingCommand::from_bytes(bytes.data(), 28);
    check(bytes.size() == 40 && v1.brake_right_q == 3000 && v1.big_ears_q == 0,
          "v1 commands decode with the new controls at rest");
}

// Flies one wing in still air and reports what a stall, spin or spiral looks like from outside.
class ManoeuvreFlight {
public:
    struct Result {
        windsim::paragliding::ParaglidingSnapshotPayload payload;
        double sink_ms = 0.0;       // Mean over the leg
        double yaw_rate_dps = 0.0;  // Mean, + = to the right
        double max_stall_left = 0.0;
        double max_stall_right = 0.0;
        double max_spiral = 0.0;
        double max_load = 0.0;
        double max_speed = 0.0;
        double max_pitch_deg = 0.0;
        double roll_deg = 0.0;  // At the end
    };

    ManoeuvreFlight(const char* wing, double altitude_m) : world_(make_still_world(-3000.0)) {
        g_flight = std::string(wing) + ", " + std::to_string(static_cast<int>(altitude_m)) + " m";
        std::ifstream ifs(
            std::filesystem::path(WINDSIM_SOURCE_DIR) / "equipment" / "paragliding" / wing,
            std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        windsim::Scenario sc = make_base_scenario("rk4");
        sc.initial_position = {0.0, 0.0, altitude_m};
        sc.numeric_params["touchdown_enabled"] = 0.0;
        sc.equipment_json = ss.str();
        session_ = std::make_unique<windsim::Session>(
            std::make_unique<windsim::paragliding::ParagliderSport>(), world_, sc, true, 1000);
    }

    Result fly(double left, double right, double shift, double seconds, double speed_bar = 0.0) {
        using namespace windsim;
        using namespace windsim::paragliding;
        constexpr double kDeg = 180.0 / 3.141592653589793;
        const auto bytes =
            ParaglidingCommand::from_normalized(left, right, shift, speed_bar).to_bytes();
        const CommandView view{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
        const int steps = static_cast<int>(seconds * 20.0);
        const double z = session_->snapshot().common.position.z;
        Result r;
        for (int i = 0; i < steps; ++i) {
            session_->step(50, view);
            const Snapshot s = session_->snapshot();
            r.payload = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
            const auto& c = s.common;
            r.yaw_rate_dps -= quat_rotate(c.attitude, c.angular_velocity).z * kDeg / steps;
            r.max_stall_left = std::max(r.max_stall_left, r.payload.stall_left);
            r.max_stall_right = std::max(r.max_stall_right, r.payload.stall_right);
            r.max_spiral = std::max(r.max_spiral, std::abs(r.payload.spiral));
            r.max_load = std::max(r.max_load, r.payload.load_factor);
            r.max_speed = std::max(r.max_speed, norm(c.velocity));
            const double nose = quat_rotate(c.attitude, {1.0, 0.0, 0.0}).z;
            r.max_pitch_deg =
                std::max(r.max_pitch_deg, std::abs(std::asin(clamp(nose, -1.0, 1.0))) * kDeg);
            r.roll_deg =
                -std::asin(clamp(quat_rotate(c.attitude, {0.0, 1.0, 0.0}).z, -1.0, 1.0)) * kDeg;
            check(quat_rotate(c.attitude, {0.0, 0.0, 1.0}).z < 0.0, "The wing never inverts");
        }
        r.sink_ms = (z - session_->snapshot().common.position.z) / seconds;
        return r;
    }

    int events(const char* type) {
        for (const auto& ev : session_->poll_events()) {
            seen_.push_back(ev.type);
        }
        return static_cast<int>(std::count(seen_.begin(), seen_.end(), type));
    }

    bool replays() {
        const windsim::Recording rec = session_->finalize_recording();
        const auto rep = session_->replay(windsim::Recording::from_jsonl(rec.to_jsonl()));
        return rep.ok && rep.checkpoints_checked > 0 &&
               rep.checkpoints_matched == rep.checkpoints_checked;
    }

private:
    windsim::World world_;
    std::unique_ptr<windsim::Session> session_;
    std::vector<std::string> seen_;
};

void test_spiral_dive() {
    for (const char* wing : kWings) {
        for (const double altitude_m : {300.0, 1500.0, 3000.0}) {
            double right_sink = 0.0;
            for (const double side : {1.0, -1.0}) {
                ManoeuvreFlight f(wing, altitude_m);
                const double l = side < 0.0 ? 1.0 : 0.0;
                const double r = side > 0.0 ? 1.0 : 0.0;
                check(f.fly(l, r, side, 4).max_spiral == 0.0, "A spiral needs a sustained entry");
                f.fly(l, r, side, 12);
                const auto dive = f.fly(l, r, side, 8);
                check(dive.payload.spiral * side > 0.8, "Brake and weight shift engage a spiral");
                check(dive.sink_ms > 8.0 && dive.sink_ms < 16.0, "A spiral sinks at 8 to 16 m/s");
                check(dive.yaw_rate_dps * side > 60.0 && dive.yaw_rate_dps * side < 120.0,
                      "A spiral turns once in 3 to 6 s");
                check(dive.max_load > 2.2 && dive.max_load < 4.0, "A spiral pulls 2 to 4 g");
                check(dive.max_pitch_deg > 25.0 && dive.max_pitch_deg < 55.0,
                      "A spiral dives nose down without tumbling");
                check(dive.max_speed > 18.0 && dive.max_speed < 27.0, "Spiral speed is bounded");
                if (side > 0.0) {
                    right_sink = dive.sink_ms;
                } else {
                    check(std::abs(dive.sink_ms - right_sink) < 1e-6, "Spirals are symmetric");
                }
                f.fly(0, 0, 0, 14);
                const auto after = f.fly(0, 0, 0, 6);
                check(after.payload.spiral == 0.0 || std::abs(after.payload.spiral) < 0.01,
                      "Releasing the controls ends the spiral");
                check(std::abs(after.roll_deg) < 8.0 && after.sink_ms < 3.0,
                      "The wing flies straight again after a spiral");
                check(f.events("spiral_dive") == 1 && f.events("flight_recovered") == 1,
                      "Spiral entry and recovery are reported once");
                check(f.events("spin") == 0 && f.events("full_stall") == 0,
                      "A spiral is neither a spin nor a stall");
                if (altitude_m == 1500.0) {
                    check(f.replays(), "A spiral replays with identical state hashes");
                }
            }
        }
    }
}

// The owner flies engaged 360s on the brake alone and expects 8 to 10 m/s of sink from their EN-B.
// They asked for gentler spirals on an EN-A, so that one may sink a little less (ADR-0032).
void test_engaged_360_on_the_brake() {
    for (const char* wing : kWings) {
        const double least_sink_ms = std::string(wing) == "generic-en-a-24.json" ? 7.0 : 7.8;
        for (const double altitude_m : {300.0, 1500.0, 3000.0}) {
            ManoeuvreFlight f(wing, altitude_m);
            f.fly(0.1, 1, 0, 16);
            const auto dive = f.fly(0.1, 1, 0, 10);
            check(dive.sink_ms > least_sink_ms && dive.sink_ms < 11.5,
                  "Engaged 360s on the brake sink at about 8 to 11 m/s");
            check(dive.max_load < 4.0 && dive.max_speed < 27.0, "Engaged 360s stay bounded");
            f.fly(0, 0, 0, 14);
            const auto after = f.fly(0, 0, 0, 6);
            check(std::abs(after.roll_deg) < 8.0 && after.sink_ms < 3.0,
                  "The wing flies straight again after engaged 360s");
        }
    }
}

// Starts low over flat ground and flies the final with fixed controls until the flight ends.
struct Arrival {
    windsim::paragliding::ParaglidingSnapshotPayload end;
    std::vector<std::string> events;
    double run_m = 0.0;     // Ground covered after first contact
    double ground_s = 0.0;  // From first contact to the end of the flight
    double sink_5m_ms = 0.0;
    bool saw_run = false;
    bool replays = false;
};

Arrival fly_arrival(double brake, double flare, double heading_wind_ms, bool surface_layer,
                    double height_m, double dive_ms = 1.2, double roll_rad = 0.0) {
    using namespace windsim;
    using namespace windsim::paragliding;
    World world = make_still_world(0.0);
    std::shared_ptr<const WindField> wind =
        std::make_shared<UniformWind>(Vec3{0.0, -heading_wind_ms, 0.0});
    if (surface_layer) {
        wind = std::make_shared<SurfaceLayerWind>(wind, world.terrain_provider());
    }
    world.set_wind(wind);
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, 0.0, height_m};
    sc.initial_velocity = {0.0, 9.0 - heading_wind_ms, -dive_ms};
    sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.0, 0.0, roll_rad);
    Session session(std::make_unique<ParagliderSport>(), world, sc, true, 1000);
    Arrival a;
    double contact_y = 0.0;
    double contact_t = -1.0;
    for (int i = 0; i < 6000 && !a.end.touchdown; ++i) {
        const auto before = session.snapshot().common;
        const double b = before.position.z < 2.0 ? flare : brake;
        const auto bytes = ParaglidingCommand::from_normalized(b, b, 0, 0).to_bytes();
        session.step(20,
                     CommandView{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()});
        const Snapshot s = session.snapshot();
        a.end = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
        if (before.position.z >= 5.0) {
            a.sink_5m_ms = -s.common.velocity.z;
        }
        a.saw_run = a.saw_run || a.end.flight_phase == FlightPhase::LandingRun;
        if (contact_t < 0.0 && a.end.ground_contact) {
            contact_t = s.common.time_s;
            contact_y = s.common.position.y;
        }
        a.ground_s = s.common.time_s - contact_t;
        a.run_m = s.common.position.y - contact_y;
    }
    for (const auto& ev : session.poll_events()) {
        a.events.push_back(ev.type);
    }
    const auto rep = session.replay(Recording::from_jsonl(session.finalize_recording().to_jsonl()));
    a.replays = rep.ok && rep.checkpoints_checked > 0;
    return a;
}

void test_landing_run_and_crash() {
    using namespace windsim::paragliding;
    using Names = std::vector<std::string>;

    const Arrival flared = fly_arrival(0.15, 0.9, 3.0, true, 20.0);
    check(flared.end.landing_outcome == LandingOutcome::Soft && flared.saw_run &&
              flared.end.flight_phase == FlightPhase::Landed && flared.end.touchdown,
          "A flared landing into wind is soft and ends the flight");
    check(flared.end.inflation_progress == 0.0 && flared.ground_s > 2.5,
          "The wing stays overhead briefly, then comes down before the flight ends");
    check(flared.end.canopy_pitch_rad < -1.55, "The wing lies flat on the ground once landed");
    check(flared.events == Names({"touchdown", "flight_ended"}), "Landing events in order");
    check(flared.replays, "A landing replays with identical state hashes");

    const Arrival fast = fly_arrival(0.0, 0.0, -3.0, false, 20.0);
    check(fast.end.landing_outcome == LandingOutcome::Hard && fast.run_m > flared.run_m + 5.0,
          "A downwind landing without flare is hard and needs a longer run");

    const Arrival dive = fly_arrival(0.0, 0.0, 0.0, false, 0.5, 9.0);
    check(dive.end.landing_outcome == LandingOutcome::Crash &&
              dive.end.crash_cause == CrashCause::Impact && dive.end.impact_ms > 4.5 &&
              dive.end.flight_phase == FlightPhase::Crashed && dive.end.touchdown,
          "Hitting the ground at speed is a crash that ends the flight");
    check(dive.events == Names({"crash", "flight_ended"}), "Crash events in order");
    check(dive.ground_s < 6.0 && dive.replays, "A crash ends quickly and replays");

    const Arrival banked = fly_arrival(0.0, 0.0, 0.0, false, 0.6, 2.0, 1.0);
    check(banked.end.landing_outcome == LandingOutcome::Crash, "A steeply banked contact crashes");

    // The gradient takes headwind away on the way down, so the glider sinks faster (owner report).
    const Arrival gradient = fly_arrival(0.15, 0.15, 6.0, true, 60.0);
    const Arrival uniform = fly_arrival(0.15, 0.15, 6.0, false, 60.0);
    check(gradient.sink_5m_ms > uniform.sink_5m_ms + 0.05, "A wind gradient adds sink on final");
}

// Flying into a hillside is a crash, not a landing.
void test_hillside_crash() {
    using namespace windsim;
    using namespace windsim::paragliding;
    class Hill final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double c = std::sqrt(0.5);
            return xy.y < 0.0 ? TerrainSample{0.0, Vec3{0.0, 0.0, 1.0}, true}
                              : TerrainSample{xy.y, Vec3{0.0, -c, c}, true};
        }
    };
    World world;
    world.set_terrain(std::make_shared<Hill>());
    world.set_wind(std::make_shared<UniformWind>(Vec3{}));
    Scenario sc = make_base_scenario("rk4");
    sc.initial_position = {0.0, -30.0, 25.0};
    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    session.step(15000, CommandView{"paragliding", 0, nullptr, 0});
    const Snapshot s = session.snapshot();
    const auto p = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
    check(p.landing_outcome == LandingOutcome::Crash && p.touchdown,
          "Flying into a hillside ends the flight as a crash");
}

// Circles are carried along by the wind, whatever the thermal model does.
void test_circles_drift_with_the_wind() {
    using namespace windsim;
    using namespace windsim::paragliding;
    World world = make_still_world(-1000.0);
    world.set_wind(std::make_shared<UniformWind>(Vec3{0.0, 4.5, 0.0}));
    Scenario sc = make_base_scenario("rk4");
    sc.numeric_params["touchdown_enabled"] = 0.0;
    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    const auto bytes = ParaglidingCommand::from_normalized(0.1, 0.5, 0.0, 0.0).to_bytes();
    const CommandView command{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
    session.step(10000, command);
    // Average each full turn, since one position also contains the turn radius and its phase.
    const auto centre = [&](double& mid_s) {
        double turned = 0.0;
        double y = 0.0;
        double time = 0.0;
        int n = 0;
        while (turned < 2.0 * 3.141592653589793 && n < 600) {
            session.step(100, command);
            const auto c = session.snapshot().common;
            turned += 0.1 * std::abs(quat_rotate(c.attitude, c.angular_velocity).z);
            y += c.position.y;
            time += c.time_s;
            ++n;
        }
        mid_s = time / n;
        return y / n;
    };
    double t0 = 0.0;
    double t1 = 0.0;
    const double y0 = centre(t0);
    const double y1 = centre(t1);
    check(t1 - t0 > 5.0 && std::abs((y1 - y0) - 4.5 * (t1 - t0)) < 5.0,
          "Circles advect with the breeze");
}

// Smooth weather is never smooth behind a ridge: the rotor must shake and fold the wing.
void test_lee_rotor_reaches_the_wing() {
    using namespace windsim;
    using namespace windsim::paragliding;
    class Ridge final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double h = 120.0 * std::exp(-(xy.y * xy.y) / (2.0 * 60.0 * 60.0));
            const double slope = -h * xy.y / (60.0 * 60.0);
            const double n = std::sqrt(1.0 + slope * slope);
            return {h, Vec3{0.0, -slope / n, 1.0 / n}, true};
        }
    };
    double worst_collapse[2] = {};
    double vario_spread[2] = {};
    for (const bool rotor : {false, true}) {
        World world;
        const auto ridge = std::make_shared<Ridge>();
        world.set_terrain(ridge);
        SyntheticSoaringParams wind;
        wind.from_deg = 180.0;
        wind.speed_ms = 8.0;
        wind.surface_layer_enabled = true;
        wind.lee_rotor_enabled = rotor;
        wind.wind_coupled_thermal_lean = true;
        world.set_wind(std::make_shared<SyntheticSoaringWind>(wind, ridge.get()));
        Scenario sc = make_base_scenario("rk4");
        sc.initial_position = {-250.0, 170.0, 95.0};
        sc.initial_velocity = {9.0, 0.0, 0.0};
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.5 * 3.141592653589793, 0.0, 0.0);
        Session session(std::make_unique<ParagliderSport>(), world, sc, false);
        double low = 100.0;
        double high = -100.0;
        for (int i = 0; i < 200; ++i) {
            session.step(100, CommandView{"paragliding", 0, nullptr, 0});
            const Snapshot s = session.snapshot();
            const auto p =
                ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
            if (p.ground_contact) {
                break;
            }
            worst_collapse[rotor] =
                std::max({worst_collapse[rotor], p.collapse_left, p.collapse_right});
            low = std::min(low, s.common.velocity.z);
            high = std::max(high, s.common.velocity.z);
        }
        vario_spread[rotor] = high - low;
    }
    printf("Lee side: vario spread %.1f -> %.1f m/s, worst collapse %.2f -> %.2f\n",
           vario_spread[0], vario_spread[1], worst_collapse[0], worst_collapse[1]);
    check(vario_spread[1] > vario_spread[0] + 2.0, "The rotor shakes the wing");
    check(worst_collapse[0] < 0.05 && worst_collapse[1] > 0.10, "The rotor can fold the wing");
}

// Each wing flies inside the reference band of its own sheet, and the classes stay in order: an
// EN-C glides further and goes faster on the bar than an EN-B, and an EN-B than an EN-A.
void test_wing_reference_performance() {
    struct Band {
        const char* wing;
        double sink_min, sink_max, glide_min, glide_max, trim_min_kmh, trim_max_kmh;
        double bar_min_kmh, bar_max_kmh;
    };
    double last_glide = 0.0, last_bar_kmh = 0.0;
    for (const Band& b :
         {Band{"generic-en-a-24.json", 1.05, 1.35, 7.8, 9.3, 34.0, 39.0, 39.0, 43.0},
          Band{"light-en-b-24.json", 0.95, 1.30, 8.5, 10.8, 35.0, 41.0, 0.0, 99.0},
          Band{"generic-en-c-24.json", 0.85, 1.15, 10.0, 11.8, 37.0, 42.0, 47.0, 52.0}}) {
        ManoeuvreFlight f(b.wing, 300.0);
        f.fly(0, 0, 0, 15);
        const auto trim = f.fly(0, 0, 0, 10);
        const double glide = std::sqrt(trim.payload.airspeed_ms * trim.payload.airspeed_ms -
                                       trim.sink_ms * trim.sink_ms) /
                             trim.sink_ms;
        const double trim_kmh = trim.payload.airspeed_ms * 3.6;
        f.fly(0, 0, 0, 15, 1.0);
        const auto bar = f.fly(0, 0, 0, 10, 1.0);
        const double bar_kmh = bar.payload.airspeed_ms * 3.6;
        printf("%s: trim %.1f km/h, sink %.2f m/s, glide %.1f, full bar %.1f km/h, sink %.2f\n",
               b.wing, trim_kmh, trim.sink_ms, glide, bar_kmh, bar.sink_ms);
        check(trim.sink_ms > b.sink_min && trim.sink_ms < b.sink_max,
              "Sink is in the reference band of the sheet");
        check(glide > b.glide_min && glide < b.glide_max,
              "Glide is in the reference band of the sheet");
        check(trim_kmh > b.trim_min_kmh && trim_kmh < b.trim_max_kmh,
              "Trim speed is in the reference band of the sheet");
        check(bar_kmh > b.bar_min_kmh && bar_kmh < b.bar_max_kmh,
              "Speed on full bar is near the maximum of the sheet");
        check(glide > last_glide + 0.4 && bar_kmh > last_bar_kmh + 1.0,
              "A higher class glides further and goes faster");
        last_glide = glide;
        last_bar_kmh = bar_kmh;
    }
}

void test_full_stall_and_spin() {
    for (const char* wing : kWings) {
        for (const double altitude_m : {300.0, 1500.0, 3000.0}) {
            {
                ManoeuvreFlight f(wing, altitude_m);
                f.fly(1, 1, 0, 6);
                const auto stall = f.fly(1, 1, 0, 4);
                check(stall.payload.stall_left == 1.0 && stall.payload.stall_right == 1.0,
                      "Both brakes held at full travel stall the wing");
                check(stall.sink_ms > 7.0 && stall.sink_ms < 11.0,
                      "A full stall sinks at 7 to 11 m/s");
                check(std::abs(stall.yaw_rate_dps) < 1.0, "A symmetric stall does not rotate");
                f.fly(0, 0, 0, 10);
                const auto after = f.fly(0, 0, 0, 6);
                check(after.max_stall_left == 0.0 && after.payload.airspeed_ms > 6.5 &&
                          after.sink_ms < 3.0,
                      "The wing flies again after a full stall");
                check(f.events("full_stall") == 1 && f.events("flight_recovered") == 1,
                      "Stall and recovery are reported once");
                if (altitude_m == 1500.0) {
                    check(f.replays(), "A full stall replays with identical state hashes");
                }
            }
            double right_yaw = 0.0;
            for (const double side : {1.0, -1.0}) {
                ManoeuvreFlight f(wing, altitude_m);
                const double l = side < 0.0 ? 1.0 : 0.0;
                const double r = side > 0.0 ? 1.0 : 0.0;
                check(f.fly(0.8, 0.8, 0, 4).max_stall_left == 0.0, "80 % brake flies slowly");
                f.fly(l, r, 0, 3);
                const auto spin = f.fly(l, r, 0, 4);
                const double inner =
                    side > 0.0 ? spin.payload.stall_right : spin.payload.stall_left;
                const double outer = side > 0.0 ? spin.max_stall_left : spin.max_stall_right;
                check(inner == 1.0 && outer == 0.0, "One deep brake at low speed stalls one side");
                check(spin.yaw_rate_dps * side > 90.0 && spin.yaw_rate_dps * side < 220.0,
                      "A spin rotates at 90 to 220 deg/s towards the stalled side");
                check(spin.sink_ms > 4.0 && spin.sink_ms < 11.0, "A spin sinks at 4 to 11 m/s");
                if (side > 0.0) {
                    right_yaw = spin.yaw_rate_dps;
                } else {
                    check(std::abs(spin.yaw_rate_dps + right_yaw) < 1e-6, "Spins are symmetric");
                }
                f.fly(0, 0, 0, 10);
                const auto after = f.fly(0, 0, 0, 6);
                check(after.max_stall_left + after.max_stall_right == 0.0 &&
                          std::abs(after.yaw_rate_dps) < 8.0 && after.sink_ms < 3.0,
                      "Releasing the brakes stops a spin");
                check(f.events("spin") == 1 && f.events("full_stall") == 0 &&
                          f.events("flight_recovered") == 1,
                      "Spin and recovery are reported once");
                if (altitude_m == 1500.0) {
                    check(f.replays(), "A spin replays with identical state hashes");
                }
            }
        }
    }
}

// Normal piloting must not stall: turns from trim speed, slow flight and a landing flare.
void test_normal_control_does_not_stall() {
    struct Leg {
        double left, right, shift, seconds;
    };
    const std::vector<std::vector<Leg>> flights = {
        {{0, 1, 0, 4}, {0, 0.1, 0, 5}},                    // One quick steep half turn
        {{0, 0.6, 0, 20}},                                 // Steep turn held
        {{0, 1, 0, 6}, {1, 0, 0, 6}},                      // Full reversal
        {{0, 0.6, 1, 20}},                                 // Thermal-style turn with weight shift
        {{0.7, 0.7, 0, 15}},                               // Slow flight
        {{0.6, 0.6, 0, 6}, {0.4, 0.8, 0, 8}},              // Turn from slow flight
        {{0.2, 0.2, 0, 4}, {1, 1, 0, 1.5}, {0, 0, 0, 5}},  // Flare
    };
    for (const char* wing : kWings) {
        for (const double altitude_m : {300.0, 1500.0, 3000.0}) {
            for (const auto& legs : flights) {
                ManoeuvreFlight f(wing, altitude_m);
                double stall = 0.0;
                double spiral = 0.0;
                for (const Leg& leg : legs) {
                    const auto r = f.fly(leg.left, leg.right, leg.shift, leg.seconds);
                    stall = std::max({stall, r.max_stall_left, r.max_stall_right});
                    spiral = std::max(spiral, r.max_spiral);
                }
                check(stall < 0.05 && spiral == 0.0, "Normal control neither stalls nor spirals");
            }
        }
    }
}

}  // namespace

int main() {
    test_spiral_dive();
    test_engaged_360_on_the_brake();
    test_landing_run_and_crash();
    test_hillside_crash();
    test_circles_drift_with_the_wind();
    test_lee_rotor_reaches_the_wing();
    test_wing_reference_performance();
    test_full_stall_and_spin();
    test_normal_control_does_not_stall();
    test_steep_turns_bank_into_the_turn();
    test_descent_manoeuvres();
    test_full_control_stays_bounded_and_recovers();
    test_thermal_circle();
    test_free_fall();
    test_torque_free_rotation();
    test_steady_trim_glide();
    test_mirrored_turns_and_weight_shift();
    test_uniform_wind_invariance();
    test_touchdown_and_replay();
    test_brake_release_and_turn_recovery();
    test_ground_launch_inflation_abort_and_replay();
    test_forward_and_reverse_launch();
    test_launch_behaves_like_a_wing();
    test_light_wing_sheet_load_and_flight();
    test_lee_rotor_surges_and_asymmetric_collapse();
    test_small_crest_folds_one_side_in_wind_only();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_paragliding PASSED\n";
    return 0;
}
