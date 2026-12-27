#include "windsim/core/clock.hpp"
#include "windsim/core/math.hpp"
#include "windsim/core/session.hpp"
#include "windsim/sports/paragliding/commands.hpp"
#include "windsim/sports/paragliding/paraglider_sport.hpp"
#include "windsim/world/atmosphere.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <locale>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace windsim;
using namespace windsim::paragliding;

struct TimedControl {
    double t_s = 0.0;
    ParaglidingCommand cmd{};
};

struct SamplePoint {
    double t_s = 0.0;
    Vec3 pos{};
    Vec3 vel{};
    double heading_deg = 0.0;
};

struct RunOutput {
    std::vector<SamplePoint> samples;
    bool touchdown = false;
    Tick touchdown_tick = 0;
    double touchdown_time_s = 0.0;
    double mean_sink_ms = 0.0;
};

struct CandidateConfig {
    std::string name;
    std::string integrator;
    std::uint32_t rate_hz = 1000;
};

struct TimingStats {
    std::size_t steps = 0;
    double mean_us = 0.0;
    double p50_us = 0.0;
    double p99_us = 0.0;
    double budget_us = 0.0;
    double p99_pct_budget = 0.0;
    bool flagged_over_20pct = false;
};

// Build a synthetic ridge heightmap (4 km x 4 km, 20 m cell) + SyntheticRidgeWind (6 m/s from S)
// so every simulation step exercises both HeightmapTerrain and SyntheticRidgeWind sampling.
World make_ridge_world() {
    HeightmapTerrain::Tile tile;
    tile.origin_x_m = -2000.0;
    tile.origin_y_m = -2000.0;
    tile.cell_size_m = 20.0;
    tile.height_scale_m = 0.01;
    tile.height_offset_m = 0.0;
    tile.width = 201;
    tile.height = 201;
    tile.north_to_south = true;
    tile.samples.resize(static_cast<std::size_t>(tile.width) * tile.height);

    for (std::uint32_t r = 0; r < tile.height; ++r) {
        const std::uint32_t row_from_south = tile.height - 1U - r;
        const double y = tile.origin_y_m + static_cast<double>(row_from_south) * tile.cell_size_m;
        for (std::uint32_t c = 0; c < tile.width; ++c) {
            const double x = tile.origin_x_m + static_cast<double>(c) * tile.cell_size_m;
            // Smooth E-W ridge peaking at y = 0 (251 m) dropping to valley floor (109 m)
            const double ridge = 142.0 * std::exp(-(y * y) / (2.0 * 320.0 * 320.0));
            const double undulation =
                8.0 * std::sin(x / 600.0) * std::exp(-(y * y) / (2.0 * 500.0 * 500.0));
            const double z = clamp(109.0 + ridge + undulation, 0.0, 650.0);
            tile.samples[static_cast<std::size_t>(r) * tile.width + c] =
                static_cast<std::uint16_t>(std::llround(z / tile.height_scale_m));
        }
    }

    auto terrain = std::make_shared<HeightmapTerrain>();
    terrain->add_tile(std::move(tile));

    // Wind from South (180 deg) at 6 m/s blowing North onto the south-facing slope
    auto wind = std::make_shared<SyntheticRidgeWind>(180.0, 6.0, terrain.get());

    World world;
    world.set_terrain(terrain);
    world.set_wind(wind);
    world.set_atmosphere(Atmosphere(0.0));
    return world;
}

double heading_deg_from_attitude(const Quat& q) {
    // Body +x (forward) in world ENU
    const Vec3 fwd = quat_rotate(q, Vec3{1.0, 0.0, 0.0});
    double deg = std::atan2(fwd.x, fwd.y) * kRadToDeg;
    if (deg < 0.0) {
        deg += 360.0;
    }
    return deg;
}

double angle_diff_deg(double a, double b) {
    double d = a - b;
    while (d > 180.0) {
        d -= 360.0;
    }
    while (d < -180.0) {
        d += 360.0;
    }
    return std::abs(d);
}

RunOutput run_scenario(const World& world, const CandidateConfig& cfg, double duration_s,
                       const Vec3& init_pos, const Vec3& init_vel, double init_heading_deg,
                       bool touchdown_enabled, const std::vector<TimedControl>& script) {
    Scenario sc;
    sc.sport_id = "paragliding";
    sc.tick_rate_hz = cfg.rate_hz;
    sc.integrator = cfg.integrator;
    sc.initial_position = init_pos;
    sc.initial_velocity = init_vel;
    sc.initial_attitude = quat_from_heading_pitch_roll_enu(init_heading_deg * kDegToRad, 0.0, 0.0);
    sc.numeric_params["touchdown_enabled"] = touchdown_enabled ? 1.0 : 0.0;

    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    const FixedClock clk(cfg.rate_hz);
    const Tick total_ticks = clk.tick_for_time(duration_s);
    const Tick sample_stride = std::max<Tick>(1, cfg.rate_hz / 10U);  // 10 Hz comparison grid

    // Pre-map timed controls using B2 rule (k * dt >= t)
    struct MappedCmd {
        Tick tick = 0;
        std::vector<std::uint8_t> bytes;
    };
    std::vector<MappedCmd> mapped;
    mapped.reserve(script.size());
    for (const auto& item : script) {
        mapped.push_back(MappedCmd{clk.tick_for_time(item.t_s), item.cmd.to_bytes()});
    }

    RunOutput out;
    out.samples.reserve(static_cast<std::size_t>(total_ticks / sample_stride) + 2U);

    std::size_t cmd_idx = 0;
    std::vector<std::uint8_t> active_bytes = ParaglidingCommand{}.to_bytes();

    double sink_sum = 0.0;
    std::size_t sink_count = 0;

    for (Tick k = 0; k < total_ticks; ++k) {
        while (cmd_idx < mapped.size() && mapped[cmd_idx].tick <= k) {
            active_bytes = mapped[cmd_idx].bytes;
            ++cmd_idx;
        }
        if ((k % sample_stride) == 0) {
            const Snapshot snap = session.snapshot();
            out.samples.push_back(SamplePoint{snap.common.time_s, snap.common.position,
                                              snap.common.velocity,
                                              heading_deg_from_attitude(snap.common.attitude)});
        }

        CommandView cv{"paragliding", kCommandSchemaVersion, active_bytes.data(),
                       active_bytes.size()};
        session.step_one(cv);

        const auto events = session.poll_events();
        for (const auto& ev : events) {
            if (ev.type == "touchdown") {
                out.touchdown = true;
                out.touchdown_tick = ev.tick;
                out.touchdown_time_s = ev.time_s;
            }
        }
        if (out.touchdown) {
            const Snapshot snap = session.snapshot();
            out.samples.push_back(SamplePoint{snap.common.time_s, snap.common.position,
                                              snap.common.velocity,
                                              heading_deg_from_attitude(snap.common.attitude)});
            break;
        }

        if ((k % sample_stride) == 0) {
            const Snapshot snap = session.snapshot();
            sink_sum += -snap.common.velocity.z;
            ++sink_count;
        }
    }

    if (!out.touchdown) {
        const Snapshot snap = session.snapshot();
        out.samples.push_back(SamplePoint{snap.common.time_s, snap.common.position,
                                          snap.common.velocity,
                                          heading_deg_from_attitude(snap.common.attitude)});
    }
    out.mean_sink_ms = sink_count > 0 ? (sink_sum / static_cast<double>(sink_count)) : 0.0;
    return out;
}

struct AccuracyMetrics {
    double max_pos_diff_m = 0.0;
    double final_pos_diff_m = 0.0;
    double max_heading_diff_deg = 0.0;
    double final_heading_diff_deg = 0.0;
    double mean_sink_diff_ms = 0.0;
    double touchdown_time_diff_s = 0.0;
    double touchdown_tick_diff = 0.0;
};

AccuracyMetrics compare_against_ref(const RunOutput& ref, const RunOutput& cand,
                                    std::uint32_t cand_rate_hz) {
    AccuracyMetrics m;
    const std::size_t n = std::min(ref.samples.size(), cand.samples.size());
    for (std::size_t i = 0; i < n; ++i) {
        const double dp = norm(cand.samples[i].pos - ref.samples[i].pos);
        m.max_pos_diff_m = std::max(m.max_pos_diff_m, dp);
        const double dh = angle_diff_deg(cand.samples[i].heading_deg, ref.samples[i].heading_deg);
        m.max_heading_diff_deg = std::max(m.max_heading_diff_deg, dh);
    }
    if (n > 0) {
        m.final_pos_diff_m = norm(cand.samples.back().pos - ref.samples.back().pos);
        m.final_heading_diff_deg =
            angle_diff_deg(cand.samples.back().heading_deg, ref.samples.back().heading_deg);
    }
    m.mean_sink_diff_ms = std::abs(cand.mean_sink_ms - ref.mean_sink_ms);
    if (ref.touchdown && cand.touchdown) {
        m.touchdown_time_diff_s = std::abs(cand.touchdown_time_s - ref.touchdown_time_s);
        m.touchdown_tick_diff = m.touchdown_time_diff_s * static_cast<double>(cand_rate_hz);
    }
    return m;
}

TimingStats benchmark_step_time(const World& world, const CandidateConfig& cfg,
                                std::size_t measure_steps = 120000) {
    Scenario sc;
    sc.sport_id = "paragliding";
    sc.tick_rate_hz = cfg.rate_hz;
    sc.integrator = cfg.integrator;
    sc.initial_position = {0.0, -150.0, 500.0};
    sc.initial_velocity = {0.0, 10.0, -1.2};
    sc.initial_attitude = quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);
    sc.numeric_params["touchdown_enabled"] = 0.0;

    Session session(std::make_unique<ParagliderSport>(), world, sc, false);
    const auto cmd_bytes = ParaglidingCommand::from_normalized(0.15, 0.25, 0.1, 0.0).to_bytes();
    const CommandView cv{"paragliding", kCommandSchemaVersion, cmd_bytes.data(), cmd_bytes.size()};

    // Warmup
    for (std::size_t i = 0; i < 5000; ++i) {
        session.step_one(cv);
    }

    // Measure individual step latencies over measure_steps
    std::vector<double> samples_us;
    samples_us.reserve(measure_steps);

    const auto batch_start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < measure_steps; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        session.step_one(cv);
        const auto t1 = std::chrono::steady_clock::now();
        const double dt_us = std::chrono::duration<double, std::micro>(t1 - t0).count();
        samples_us.push_back(dt_us);
    }
    const auto batch_end = std::chrono::steady_clock::now();
    const double total_us =
        std::chrono::duration<double, std::micro>(batch_end - batch_start).count();

    std::sort(samples_us.begin(), samples_us.end());
    TimingStats st;
    st.steps = measure_steps;
    st.mean_us = total_us / static_cast<double>(measure_steps);
    st.p50_us = samples_us[measure_steps / 2U];
    st.p99_us = samples_us[static_cast<std::size_t>(static_cast<double>(measure_steps) * 0.99)];
    st.budget_us = 1e6 / static_cast<double>(cfg.rate_hz);
    st.p99_pct_budget = (st.p99_us / st.budget_us) * 100.0;
    st.flagged_over_20pct = (st.p99_pct_budget > 20.0);
    return st;
}

}  // namespace

int main() {
    std::cout.imbue(std::locale::classic());
    std::cout << std::fixed;

    const World world = make_ridge_world();

    const CandidateConfig ref_cfg{"rk4_10000hz_ref", "rk4", 10000};
    const std::vector<CandidateConfig> candidates = {
        {"rk4_500hz", "rk4", 500},
        {"rk4_1000hz", "rk4", 1000},
        {"euler_1000hz", "semi_implicit_euler", 1000},
    };

    struct ScenarioDef {
        std::string name;
        double duration_s;
        Vec3 init_pos;
        Vec3 init_vel;
        double init_heading_deg;
        bool touchdown_enabled;
        std::vector<TimedControl> script;
    };

    const std::vector<ScenarioDef> scenarios = {
        {
            "trim_glide_120s",
            120.0,
            {0.0, -250.0, 550.0},
            {0.0, 10.0, -1.1},
            0.0,
            false,
            {{0.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)}},
        },
        {
            "mirrored_turns_20s",
            20.0,
            {0.0, -150.0, 450.0},
            {0.0, 10.0, -1.1},
            0.0,
            false,
            {
                {0.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)},
                {2.0, ParaglidingCommand::from_normalized(0.0, 0.5, 0.0, 0.0)},
                {12.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)},
            },
        },
        {
            "brake_sequence_30s",
            30.0,
            {0.0, -200.0, 500.0},
            {0.0, 10.0, -1.1},
            0.0,
            false,
            {
                {0.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)},
                {5.0, ParaglidingCommand::from_normalized(0.3, 0.3, 0.0, 0.0)},
                {10.0, ParaglidingCommand::from_normalized(0.5, 0.0, -0.5, 0.0)},
                {15.0, ParaglidingCommand::from_normalized(0.0, 0.5, 0.5, 0.0)},
                {20.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.7)},
                {25.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)},
            },
        },
        {
            "touchdown_glide",
            150.0,
            {0.0, -50.0, 265.0},
            {0.0, -9.5, -1.1},
            180.0,  // Fly south off the ridge towards the 109 m valley
            true,
            {{0.0, ParaglidingCommand::from_normalized(0.0, 0.0, 0.0, 0.0)}},
        },
    };

    std::cout << "=== P0-D7 Integration Rate Study (Build: " << current_build_id() << " / "
              << current_platform() << ") ===\n\n";

    std::cout << "## Accuracy vs Reference (RK4 @ 10,000 Hz)\n";
    std::cout << "| Scenario | Candidate | Max Pos Diff (m) | Final Pos Diff (m) | Max Hdg Diff "
                 "(deg) | Mean Sink Diff (m/s) | TD Time Diff (s) | TD Tick Diff |\n";
    std::cout << "|---|---|---:|---:|---:|---:|---:|---:|\n";

    for (const auto& sc : scenarios) {
        const RunOutput ref = run_scenario(world, ref_cfg, sc.duration_s, sc.init_pos, sc.init_vel,
                                           sc.init_heading_deg, sc.touchdown_enabled, sc.script);
        for (const auto& cand : candidates) {
            const RunOutput out =
                run_scenario(world, cand, sc.duration_s, sc.init_pos, sc.init_vel,
                             sc.init_heading_deg, sc.touchdown_enabled, sc.script);
            const AccuracyMetrics m = compare_against_ref(ref, out, cand.rate_hz);
            std::cout << "| " << sc.name << " | " << cand.name << " | " << std::setprecision(6)
                      << m.max_pos_diff_m << " | " << m.final_pos_diff_m << " | "
                      << std::setprecision(5) << m.max_heading_diff_deg << " | "
                      << std::setprecision(6) << m.mean_sink_diff_ms << " | ";
            if (sc.touchdown_enabled) {
                std::cout << std::setprecision(6) << m.touchdown_time_diff_s << " | "
                          << std::setprecision(2) << m.touchdown_tick_diff << " |\n";
            } else {
                std::cout << "n/a | n/a |\n";
            }
        }
    }

    std::cout
        << "\n## Single-Thread Step Cost (120,000 steps, SyntheticRidgeWind + HeightmapTerrain)\n";
    std::cout << "| Candidate | Steps | Mean (us) | p50 (us) | p99 (us) | Budget (us) | p99 % "
                 "Budget | Flag (>20%) |\n";
    std::cout << "|---|---:|---:|---:|---:|---:|---:|---|\n";

    for (const auto& cand : candidates) {
        const TimingStats st = benchmark_step_time(world, cand, 120000);
        std::cout << "| " << cand.name << " | " << st.steps << " | " << std::setprecision(3)
                  << st.mean_us << " | " << st.p50_us << " | " << st.p99_us << " | "
                  << std::setprecision(1) << st.budget_us << " | " << std::setprecision(3)
                  << st.p99_pct_budget << "% | " << (st.flagged_over_20pct ? "FLAG" : "OK")
                  << " |\n";
    }

    return 0;
}
