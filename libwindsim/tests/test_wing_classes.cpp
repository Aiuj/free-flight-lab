// The classes of wing differ in handling, turbulence, collapses and spirals (P4-A21, ADR-0032).
// Every wing gets the same controls and the same air. All values are estimates: these tests hold
// the order of the classes, not the numbers of real wings.

#include "windsim/core/math.hpp"
#include "windsim/core/session.hpp"
#include "windsim/sports/paragliding/commands.hpp"
#include "windsim/sports/paragliding/paraglider_sport.hpp"
#include "windsim/sports/paragliding/wing_sheet.hpp"
#include "windsim/world/terrain.hpp"
#include "windsim/world/wind.hpp"
#include "windsim/world/world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

using namespace windsim;
using namespace windsim::paragliding;

constexpr double kDeg = 180.0 / 3.141592653589793;
constexpr std::array<const char*, 3> kClasses = {"generic-en-a-24", "light-en-b-24",
                                                 "generic-en-c-24"};
int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

std::string sheet_text(const std::string& wing) {
    std::ifstream ifs(
        std::filesystem::path(WINDSIM_SOURCE_DIR) / "equipment" / "paragliding" / (wing + ".json"),
        std::ios::binary);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

// Sinking air on the left half of the wing for one second, in rough air that calms down after.
class LeftGust final : public WindField {
public:
    LeftGust(double sink_ms, bool both_sides, TurbulenceZone zone, double intensity)
        : zone_(zone), intensity_(intensity), sink_ms_(sink_ms), both_sides_(both_sides) {}
    static constexpr double kStartS = 10.0;

    Vec3 sample(Vec3 position, SimTime t) const override {
        const double s = (t - kStartS) / kLengthS;
        if (s <= 0.0 || s >= 1.0) {
            return {};
        }
        const double side = both_sides_ ? 1.0 : clamp(-position.x / 2.0, 0.0, 1.0);
        const double shape = std::sin(3.141592653589793 * s);
        return {0.0, 0.0, -sink_ms_ * side * shape * shape};
    }
    TurbulenceSample sample_turbulence(Vec3, SimTime t) const override {
        TurbulenceSample r{};
        r.intensity = t < kStartS ? 0.0 : t < kStartS + 2.5 ? intensity_ : 0.1;
        r.zone = zone_;
        return r;
    }
    std::string description() const override { return "test gust"; }

private:
    static constexpr double kLengthS = 1.0;
    TurbulenceZone zone_;
    double intensity_;
    double sink_ms_;
    bool both_sides_;
};

class Flight {
public:
    struct State {
        double t = 0.0, z = 0.0, sink_ms = 0.0, bank_deg = 0.0, heading_deg = 0.0;
        ParaglidingSnapshotPayload p;
    };

    explicit Flight(
        const std::string& wing,
        std::shared_ptr<const WindField> wind = std::make_shared<UniformWind>(Vec3{}),
        std::shared_ptr<const TerrainProvider> terrain = std::make_shared<FlatTerrain>(-3000.0),
        Vec3 start = {0.0, 0.0, 1000.0}, double heading_rad = 0.0) {
        world_.set_terrain(std::move(terrain));
        world_.set_wind(std::move(wind));
        Scenario sc;
        sc.sport_id = "paragliding";
        sc.tick_rate_hz = 1000;
        sc.integrator = "rk4";
        sc.initial_position = start;
        sc.initial_velocity = {10.0 * std::sin(heading_rad), 10.0 * std::cos(heading_rad), -1.2};
        sc.initial_attitude = quat_from_heading_pitch_roll_enu(heading_rad, 0.0, 0.0);
        sc.numeric_params["touchdown_enabled"] = 0.0;
        sc.equipment_json = sheet_text(wing);
        session_ =
            std::make_unique<Session>(std::make_unique<ParagliderSport>(), world_, sc, true, 1000);
    }

    // Flies until `done` or for `seconds`, and returns the time flown.
    template <typename Done>
    double fly(double left, double right, double shift, double seconds, Done done) {
        const auto bytes = ParaglidingCommand::from_normalized(left, right, shift, 0.0).to_bytes();
        const CommandView view{"paragliding", kCommandSchemaVersion, bytes.data(), bytes.size()};
        const int steps = static_cast<int>(std::lround(seconds * 100.0));
        for (int i = 1; i <= steps; ++i) {
            session_->step(10, view);
            if (done(state())) {
                return i * 0.01;
            }
        }
        return seconds;
    }

    State state() const {
        const Snapshot s = session_->snapshot();
        const Vec3 fwd = quat_rotate(s.common.attitude, {1.0, 0.0, 0.0});
        const Vec3 right = quat_rotate(s.common.attitude, {0.0, 1.0, 0.0});
        State r;
        r.t = s.common.time_s;
        r.z = s.common.position.z;
        r.sink_ms = -s.common.velocity.z;
        r.bank_deg = -std::asin(clamp(right.z, -1.0, 1.0)) * kDeg;
        r.heading_deg = std::atan2(fwd.x, fwd.y) * kDeg;
        r.p = ParaglidingSnapshotPayload::from_bytes(s.payload.data(), s.payload.size());
        return r;
    }

    std::uint64_t hash() const { return session_->state_hash(); }
    bool replays() {
        const Recording rec = session_->finalize_recording();
        const auto rep = session_->replay(Recording::from_jsonl(rec.to_jsonl()));
        return rep.ok && rep.checkpoints_checked > 0 &&
               rep.checkpoints_matched == rep.checkpoints_checked;
    }

private:
    World world_;
    std::unique_ptr<Session> session_;
};

constexpr auto kNever = [](const Flight::State&) { return false; };

struct Handling {
    double bank_in_s, reversal_s, yaw_dps;
};

Handling measure_handling(const std::string& wing) {
    Flight f(wing);
    f.fly(0, 0, 0, 10, kNever);
    Handling h{};
    const auto right = [](const Flight::State& s) { return s.bank_deg > 20.0; };
    const auto left = [](const Flight::State& s) { return s.bank_deg < -20.0; };
    h.bank_in_s = f.fly(0, 0.5, 1, 15, right);
    f.fly(0, 0.5, 1, 6, kNever);
    const double before = f.state().heading_deg;
    f.fly(0, 0.5, 1, 1, kNever);
    h.yaw_dps = std::remainder(f.state().heading_deg - before, 360.0);
    h.reversal_s = f.fly(0.5, 0, -1, 15, left);
    return h;
}

struct Fold {
    double worst = 0.0, open_s = 0.0, turn_deg = 0.0, lost_m = 0.0, surge_deg = 0.0;
    bool replays = true;
};

// `brake`: what the pilot holds on both sides once the gust has passed.
Fold measure_fold(const std::string& wing, double gust_ms, bool both_sides, double brake,
                  bool check_replay = false, TurbulenceZone zone = TurbulenceZone::None,
                  double intensity = 0.5, double ground = -3000.0) {
    Flight f(wing, std::make_shared<LeftGust>(gust_ms, both_sides, zone, intensity),
             std::make_shared<FlatTerrain>(ground));
    f.fly(0, 0, 0, LeftGust::kStartS, kNever);
    const auto start = f.state();
    Fold r;
    double last_folded = start.t;
    const auto watch = [&](const Flight::State& s) {
        const double c = std::max(s.p.collapse_left, s.p.collapse_right);
        r.worst = std::max(r.worst, c);
        r.surge_deg = std::max(r.surge_deg, s.p.canopy_surge_rad * kDeg);
        if (c > 0.02) {
            last_folded = s.t;
        }
        r.turn_deg = std::max(r.turn_deg, std::abs(std::remainder(s.heading_deg, 360.0)));
        return false;
    };
    f.fly(0, 0, 0, 1.0, watch);
    f.fly(brake, brake, 0, 5.0, watch);
    r.lost_m = start.z - f.state().z;
    f.fly(brake, brake, 0, 6.0, watch);
    r.open_s = last_folded - start.t;
    if (check_replay) {
        r.replays = f.replays();
    }
    return r;
}

struct Spiral {
    double entry_s, sink_ms, load, yaw_dps, exit_s, exit_lost_m, eased_sink_ms;
};

Spiral measure_spiral(const std::string& wing) {
    Flight f(wing);
    f.fly(0, 0, 0, 5, kNever);
    Spiral r{};
    r.entry_s = f.fly(0, 1, 1, 30, [](const Flight::State& s) { return s.sink_ms > 7.0; });
    f.fly(0, 1, 1, 15, kNever);
    const double z = f.state().z;
    double heading = f.state().heading_deg;
    f.fly(0, 1, 1, 5, [&](const Flight::State& s) {
        r.load = std::max(r.load, s.p.load_factor);
        r.yaw_dps += std::remainder(s.heading_deg - heading, 360.0) / 5.0;
        heading = s.heading_deg;
        return false;
    });
    r.sink_ms = (z - f.state().z) / 5.0;
    const double out = f.state().z;
    r.exit_s = f.fly(0, 0, 0, 30, [](const Flight::State& s) {
        return std::abs(s.bank_deg) < 15.0 && s.sink_ms < 2.5 && std::abs(s.p.spiral) < 0.05;
    });
    r.exit_lost_m = out - f.state().z;

    // Brake eased to 60 %, no weight shift: does the wing leave the spiral by itself?
    Flight eased(wing);
    eased.fly(0, 1, 1, 25, kNever);
    eased.fly(0, 0.6, 0, 10, kNever);
    const double from = eased.state().z;
    eased.fly(0, 0.6, 0, 5, kNever);
    r.eased_sink_ms = (from - eased.state().z) / 5.0;
    return r;
}

// Flies the three classes side by side: `measure` gets the index of the wing.
template <typename Measure>
auto each_class(Measure measure) {
    std::array<std::future<decltype(measure(0U))>, 3> jobs;
    for (std::size_t i = 0; i < 3; ++i) {
        jobs[i] = std::async(std::launch::async, measure, i);
    }
    std::array<decltype(measure(0U)), 3> r{};
    for (std::size_t i = 0; i < 3; ++i) {
        r[i] = jobs[i].get();
    }
    return r;
}

void test_handling() {
    const auto h = each_class([](std::size_t i) { return measure_handling(kClasses[i]); });
    for (std::size_t i = 0; i < 3; ++i) {
        printf("%-16s 20 deg of bank in %.2f s, reversal %.2f s, turn %.1f deg/s\n", kClasses[i],
               h[i].bank_in_s, h[i].reversal_s, h[i].yaw_dps);
    }
    for (std::size_t i = 1; i < 3; ++i) {
        check(h[i].bank_in_s < h[i - 1].bank_in_s, "A higher class banks sooner");
        check(h[i].reversal_s < h[i - 1].reversal_s, "A higher class reverses a turn sooner");
        check(h[i].yaw_dps > h[i - 1].yaw_dps, "A higher class turns faster");
    }
    check(h[2].bank_in_s < 0.65 * h[0].bank_in_s && h[2].reversal_s < 0.75 * h[0].reversal_s,
          "The EN-C is much quicker to react than the EN-A");
    check(h[2].yaw_dps > 1.2 * h[0].yaw_dps, "The EN-C turns clearly faster than the EN-A");
}

void test_collapses() {
    for (auto zone :
         {TurbulenceZone::TerrainRotor, TurbulenceZone::ThermalShear, TurbulenceZone::ThermalLee}) {
        check(measure_fold(kClasses[1], 5.0, false, 0.0, false, zone, 0.38).worst == 0.0,
              "Moderate turbulence does not initiate a fold");
        check(measure_fold(kClasses[1], 5.0, false, 0.0, false, zone, 0.8).worst > 0.2,
              "Severe unloading aloft can still fold a tip");
    }
    check(
        measure_fold(kClasses[1], 5.0, false, 0.0, false, TurbulenceZone::ThermalShear, 0.8, 950.0)
                .worst == 0.0,
        "Near the ground a thermal edge pitches without folding");
    // Weakest gust that folds a fifth of one side.
    const auto needed = each_class([](std::size_t i) {
        double gust = 1.0;
        while (gust < 9.0 && measure_fold(kClasses[i], gust, false, 0.0).worst < 0.2) {
            gust += 0.25;
        }
        return gust;
    });
    for (const bool both : {false, true}) {
        const double gust = both ? 3.5 : 5.0;
        const auto hands_up = each_class(
            [=](std::size_t i) { return measure_fold(kClasses[i], gust, both, 0.0, !both); });
        const auto braked =
            each_class([=](std::size_t i) { return measure_fold(kClasses[i], gust, both, 0.3); });
        for (std::size_t i = 0; i < 3; ++i) {
            printf(
                "%-16s %s fold: gust from %.2f m/s, worst %.2f, open in %.1f s (braked %.1f), "
                "turn %.0f deg, lost %.1f m, surge %.0f deg\n",
                kClasses[i], both ? "frontal" : "one-sided", needed[i], hands_up[i].worst,
                hands_up[i].open_s, braked[i].open_s, hands_up[i].turn_deg, hands_up[i].lost_m,
                hands_up[i].surge_deg);
        }
        for (const Fold& r : hands_up) {
            check(r.replays, "A collapse replays with identical state hashes");
        }
        for (std::size_t i = 1; i < 3; ++i) {
            check(needed[i] < needed[i - 1], "A higher class folds in a weaker gust");
            check(hands_up[i].worst > hands_up[i - 1].worst, "A higher class folds more");
            check(hands_up[i].open_s > hands_up[i - 1].open_s, "A higher class reopens later");
            check(hands_up[i].surge_deg > hands_up[i - 1].surge_deg, "A higher class dives more");
            check(both || hands_up[i].turn_deg > hands_up[i - 1].turn_deg,
                  "A higher class turns more when one side folds");
            check(hands_up[i].lost_m > hands_up[i - 1].lost_m,
                  "A higher class loses more height in a collapse");
        }
        check(hands_up[2].open_s - braked[2].open_s > hands_up[0].open_s - braked[0].open_s,
              "The brakes help the EN-C to reopen more than the EN-A");
        check(hands_up[2].worst < 0.95 && hands_up[2].open_s < 9.0,
              "The EN-C reopens in the end, even without the pilot");
    }
}

// The rotor of the game behind a ridge, hands up along the lee side, from nine starting points.
void test_lee_rotor() {
    class Ridge final : public TerrainProvider {
    public:
        TerrainSample sample(Vec2 xy) const override {
            const double h = 120.0 * std::exp(-(xy.y * xy.y) / (2.0 * 60.0 * 60.0));
            const double slope = -h * xy.y / (60.0 * 60.0);
            const double n = std::sqrt(1.0 + slope * slope);
            return {h, Vec3{0.0, -slope / n, 1.0 / n}, true};
        }
    };
    struct Rough {
        double folded_s = 0.0, collapse_sum = 0.0;
    };
    const auto r = each_class([](std::size_t i) {
        const auto ridge = std::make_shared<Ridge>();
        SyntheticSoaringParams wind;
        wind.from_deg = 180.0;
        wind.speed_ms = 4.5;
        wind.surface_layer_enabled = true;
        wind.lee_rotor_enabled = true;
        Rough sum;
        for (const double y : {130.0, 170.0, 210.0}) {
            for (const double z : {110.0, 125.0, 140.0}) {
                Flight f(kClasses[i], std::make_shared<SyntheticSoaringWind>(wind, ridge.get()),
                         ridge, {-250.0, y, z}, 0.5 * 3.141592653589793);
                f.fly(0, 0, 0, 12, [&](const Flight::State& s) {
                    const double c = std::max(s.p.collapse_left, s.p.collapse_right);
                    sum.folded_s += c > 0.2 ? 0.01 : 0.0;
                    sum.collapse_sum += c * 0.01;
                    return false;
                });
            }
        }
        return sum;
    });
    for (std::size_t i = 0; i < 3; ++i) {
        printf("%-16s lee rotor: folded %.0f %% of the time, mean collapse %.2f\n", kClasses[i],
               r[i].folded_s / 1.08, r[i].collapse_sum / 108.0);
    }
    for (std::size_t i = 1; i < 3; ++i) {
        check(r[i].folded_s > r[i - 1].folded_s && r[i].collapse_sum > r[i - 1].collapse_sum,
              "A higher class spends more time folded in a rotor");
    }
    check(r[0].folded_s > 0.0, "An EN-A folds too in a rotor");
}

void test_spirals() {
    const auto s = each_class([](std::size_t i) { return measure_spiral(kClasses[i]); });
    for (std::size_t i = 0; i < 3; ++i) {
        printf(
            "%-16s spiral: 7 m/s in %.1f s, sinks %.1f m/s, %.2f g, %.0f deg/s, out in %.1f s and "
            "%.0f m, "
            "eased to 60 %% %.1f m/s\n",
            kClasses[i], s[i].entry_s, s[i].sink_ms, s[i].load, s[i].yaw_dps, s[i].exit_s,
            s[i].exit_lost_m, s[i].eased_sink_ms);
    }
    for (std::size_t i = 1; i < 3; ++i) {
        check(s[i].entry_s < s[i - 1].entry_s, "A higher class enters a spiral sooner");
        check(s[i].sink_ms > s[i - 1].sink_ms, "A higher class sinks faster in a spiral");
        check(s[i].load > s[i - 1].load, "A higher class pulls more g in a spiral");
        check(s[i].exit_s > s[i - 1].exit_s, "A higher class leaves a spiral later");
        check(s[i].exit_lost_m > s[i - 1].exit_lost_m, "and loses more height on the way out");
    }
    check(s[2].exit_lost_m > 1.5 * s[0].exit_lost_m, "The EN-C needs much more height to come out");
    check(
        s[0].eased_sink_ms < 3.5 && s[2].eased_sink_ms > s[0].eased_sink_ms + 1.0,
        "With the brake eased, the EN-A leaves the spiral by itself and the EN-C keeps on diving");
}

// A sheet without the block flies as before, and nonsense is refused.
void test_sheet_block() {
    const WingSheet b = WingSheet::from_json(sheet_text("light-en-b-24"));
    check(b.steering_authority == 1.0 && b.collapse_margin_rad == 0.0 && b.collapse_size == 1.0 &&
              b.collapse_growth == 1.0 && b.collapse_reopen_alone == 1.0 &&
              b.collapse_turn == 1.0 && b.surge_gain == 1.0 && b.surge_damping == 1.0 &&
              b.spiral_entry_time == 1.0 && b.spiral_dive == 1.0 && b.spiral_load == 1.0 &&
              b.spiral_exit_time == 1.0 && b.spiral_let_go_drive == 0.4,
          "The EN-B is the reference of the classes");
    bool refused = false;
    try {
        (void)WingSheet::from_json(R"({"class_behaviour_estimate": {"spiral_exit_time": 0}})");
    } catch (const std::runtime_error&) {
        refused = true;
    }
    check(refused, "A class factor that is not positive is refused");
}

// State of the EN-B after hard flying, to compare two versions of the library.
void print_reference_hashes() {
    for (const char* wing : {"light-en-b-24", "generic-en-b-p0"}) {
        Flight f(wing, std::make_shared<LeftGust>(6.5, false, TurbulenceZone::None, 0.5));
        f.fly(0, 0.5, 1, 9, kNever);
        f.fly(0.1, 0.1, 0, 12, kNever);
        f.fly(0, 1, 1, 15, kNever);
        f.fly(0, 0, 0, 10, kNever);
        printf("%-16s reference state %016llx\n", wing, static_cast<unsigned long long>(f.hash()));
    }
}

}  // namespace

int main() {
    test_sheet_block();
    test_handling();
    test_collapses();
    test_lee_rotor();
    test_spirals();
    print_reference_hashes();
    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed.\n";
        return 1;
    }
    std::cout << "test_wing_classes PASSED\n";
    return 0;
}
