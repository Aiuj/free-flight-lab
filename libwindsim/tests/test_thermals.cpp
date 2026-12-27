// Site thermals, difficulty settings (P3T-C1, P3T-C2) and the directional wind library (P3-A1).
#include "windsim/world/thermals.hpp"
#include "windsim/world/wind.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace windsim;

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

template <typename F>
bool throws(F&& f) {
    try {
        f();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

const char* kMap = R"({"schema_version": 0, "site_id": "t", "sources": [
  {"id": "a", "east_m": 0, "north_m": 0, "ground_m": 200, "radius_m": 80, "strength_p50_ms": 2.5,
   "strength_p90_ms": 3.5, "top_alt_m": 1400, "months": [6], "hours": [11, 18],
   "wind_sectors_deg": [[300, 60]], "share": 0.8, "main": true,
   "confidence": "observed", "flights": 12, "pilots": 5},
  {"id": "b", "east_m": 600, "north_m": 0, "ground_m": 250, "radius_m": 70, "strength_p50_ms": 2.0,
   "strength_p90_ms": 3.0, "top_alt_m": 1300, "share": 1.0, "main": false},
  {"id": "c", "east_m": -600, "north_m": 200, "ground_m": 220, "radius_m": 70,
   "strength_p50_ms": 2.2, "strength_p90_ms": 3.2, "top_alt_m": 1300, "share": 0.6, "main": true}]})";

ThermalPlan plan_of(ThermalPredictability mode, std::uint64_t seed = 7) {
    ThermalPlan p;
    p.sources = ThermalMap::from_json(kMap).sources;
    p.predictability = mode;
    p.seed = seed;
    return p;
}

SyntheticSoaringParams breeze() {
    SyntheticSoaringParams p;
    p.from_deg = 0.0;
    p.speed_ms = 3.0;
    return p;
}

void test_file() {
    const ThermalMap m = ThermalMap::from_json(kMap);
    check(m.sources.size() == 3U && m.sources[0].observed && m.sources[0].flights == 12U,
          "The thermal file loads with its evidence");
    check(!m.sources[1].main && !m.sources[1].observed, "Optional fields have defaults");
    check(throws([] { (void)ThermalMap::from_json(R"({"schema_version": 1, "sources": []})"); }),
          "An unknown schema is refused");
    check(throws([] {
              (void)ThermalMap::from_json(R"({"schema_version": 0, "sources": [{"id": "x"}]})");
          }),
          "A source without a place is refused");
    std::string twice = kMap;
    twice.replace(twice.find("\"b\""), 3, "\"a\"");
    check(throws([&] { (void)ThermalMap::from_json(twice); }), "A repeated id is refused");
}

void test_activity() {
    const ThermalSiteSource s = ThermalMap::from_json(kMap).sources[0];
    ThermalDay d;
    d.speed_ms = 5.0;
    d.hour = 14.0;
    for (const double deg : {300.0, 330.0, 0.0, 59.0}) {
        d.from_deg = deg;
        check(thermal_activity(s, 6, d) == 1.0, "Wind sector across north");
    }
    d.from_deg = 180.0;
    check(thermal_activity(s, 6, d) == 0.0, "The wrong wind stops the thermal");
    d.speed_ms = 0.5;
    check(thermal_activity(s, 6, d) == 1.0, "Direction does not matter without wind");
    check(thermal_activity(s, 1, d) == 0.0, "Out of its months");
    d.hour = 7.0;
    check(thermal_activity(s, 6, d) == 0.0, "Too early");
}

void test_steady() {
    const ThermalPlan p = plan_of(ThermalPredictability::Steady);
    const SyntheticSoaringWind w(breeze(), nullptr, &p);
    check(w.thermal_count() == 2U, "Steady: only the main thermals");
    const Vec3 at = w.thermal_section(0, 700.0, 0.0).center;
    const Vec3 v0 = w.sample(at, 0.0);
    check(v0.z > 2.0, "Steady: the core climbs at its usual strength");
    bool same = true;
    for (int t = 0; t < 7200; t += 13) {
        const Vec3 v = w.sample(at, t);
        same = same && v.x == v0.x && v.y == v0.y && v.z == v0.z;
    }
    check(same, "Steady: nothing ever changes");
    check(w.thermal_info(0, 5000.0).cloud == 1.0 && w.thermal_info(0, 0.0).observed,
          "Steady: a cloud on each thermal");
    check(at.y < -100.0, "The column leans with the wind");
}

void test_living() {
    const ThermalPlan p = plan_of(ThermalPredictability::Living);
    const SyntheticSoaringWind w(breeze(), nullptr, &p);
    check(w.thermal_count() == 3U, "Living: main and secondary thermals");
    for (std::size_t i = 0; i < w.thermal_count(); ++i) {
        double strongest = 0.0;
        double weakest = 1e9;
        double worst_jump = 0.0;
        double last = w.sample(w.thermal_section(i, 700.0, 0.0).center, 0.0).z;
        int births = 0;
        bool alive = w.thermal_info(i, 0.0).strength_ms > 0.0;
        double longest = 0.0;
        double since = 0.0;
        for (double t = 0.5; t < 7200.0; t += 0.5) {
            const double core = w.thermal_section(i, 700.0, t).core_ms;
            strongest = std::max(strongest, core);
            weakest = std::min(weakest, core);
            const Vec3 fixed{p.sources[i].east_m, p.sources[i].north_m - 200.0, 700.0};
            const double z = w.sample(fixed, t).z;
            if (t > 0.5) {
                worst_jump = std::max(worst_jump, std::abs(z - last));
            }
            last = z;
            const bool now = w.thermal_info(i, t).strength_ms > 0.0;
            if (now && !alive) {
                ++births;
                since = t;
            }
            if (!now && alive && since > 0.0) {
                longest = std::max(longest, t - since);
            }
            alive = now;
        }
        check(strongest > 1.0 && weakest == 0.0, "Living: a thermal grows and fades");
        check(worst_jump < 0.1, "Living: the air never jumps");
        check(births >= 4 && longest >= 300.0 && longest <= 900.0,
              "Living: lives last from 5 to 15 minutes");
    }
}

void test_top_follows_ground() {
    // The bottom dies first, and the cloud last.
    const ThermalPlan p = plan_of(ThermalPredictability::Living);
    const SyntheticSoaringWind w(breeze(), nullptr, &p);
    bool detached = false;
    bool cloud_after = false;
    for (double t = 0.0; t < 7200.0; t += 5.0) {
        const ThermalInfo i = w.thermal_info(0, t);
        detached =
            detached || (i.strength_ms == 0.0 && w.thermal_section(0, 900.0, t).core_ms > 0.8);
        cloud_after = cloud_after || (i.strength_ms == 0.0 && i.cloud > 0.5);
    }
    check(detached, "The last bubble goes on rising after its source stops");
    check(cloud_after, "The cloud outlives the source");
}

void test_seeds_and_modes() {
    const auto trace = [](ThermalPredictability mode, std::uint64_t seed) {
        const ThermalPlan p = plan_of(mode, seed);
        const SyntheticSoaringWind w(breeze(), nullptr, &p);
        std::vector<double> out;
        for (double t = 0.0; t < 3600.0; t += 60.0) {
            for (std::size_t i = 0; i < w.thermal_count(); ++i) {
                const ThermalInfo info = w.thermal_info(i, t);
                out.push_back(info.strength_ms);
                out.push_back(info.ground.x);
            }
        }
        return out;
    };
    for (const auto mode : {ThermalPredictability::Living, ThermalPredictability::Erratic,
                            ThermalPredictability::Random}) {
        check(trace(mode, 1) == trace(mode, 1), "The same seed gives the same day");
        check(trace(mode, 1) != trace(mode, 2), "Another seed gives another day");
    }

    const ThermalPlan e = plan_of(ThermalPredictability::Erratic);
    const SyntheticSoaringWind w(breeze(), nullptr, &e);
    check(w.thermal_count() > 3U, "Erratic: extra triggers");
    bool blue = false;
    for (double t = 0.0; t < 7200.0; t += 20.0) {
        for (std::size_t i = 0; i < w.thermal_count(); ++i) {
            const double old = w.thermal_section(i, 1150.0, t).core_ms;
            blue = blue || (old > 0.4 && w.thermal_info(i, t).cloud == 0.0);
        }
    }
    check(blue, "Erratic: some thermals have no cloud");

    // A random day follows how often each source works.
    int with_b = 0;
    int with_c = 0;
    ThermalDay d;
    d.speed_ms = 3.0;
    d.from_deg = 0.0;
    for (std::uint64_t seed = 0; seed < 400; ++seed) {
        for (const ScheduledThermal& th :
             schedule_thermals(plan_of(ThermalPredictability::Random, seed), d, nullptr)) {
            with_b += th.source.id == "b" ? 1 : 0;
            with_c += th.source.id == "c" ? 1 : 0;
        }
    }
    check(with_b == 400 && with_c > 200 && with_c < 280, "Random: sources come at their share");
}

void test_intensity() {
    const auto peak = [](AirIntensity level) {
        ThermalPlan p = plan_of(ThermalPredictability::Steady);
        p.intensity = level;
        SyntheticSoaringParams air = breeze();
        apply_air_intensity(level, air);
        const SyntheticSoaringWind w(air, nullptr, &p);
        return w.thermal_section(0, 700.0, 0.0).core_ms;
    };
    check(peak(AirIntensity::Light) < peak(AirIntensity::Normal) &&
              peak(AirIntensity::Normal) < peak(AirIntensity::Strong),
          "Intensity sets the climb");
    SyntheticSoaringParams light = breeze();
    apply_air_intensity(AirIntensity::Light, light);
    check(!light.gusts_enabled && !light.turbulence_enabled && !light.rotors_allowed,
          "Light air in a light breeze has no gusts, turbulence or rotors");
    light.speed_ms = 6.0;
    apply_air_intensity(AirIntensity::Light, light);
    check(!light.gusts_enabled && !light.turbulence_enabled && light.lee_rotor_enabled,
          "Light air in a real wind keeps the rotors behind the relief");
    check(throws([] { (void)parse_intensity("huge"); }) &&
              throws([] { (void)parse_predictability("maybe"); }),
          "Unknown settings are refused");
}

void test_no_thermal() {
    ThermalPlan p;
    p.predictability = ThermalPredictability::Random;
    const SyntheticSoaringWind w(breeze(), nullptr, &p);
    check(w.thermal_count() == 0U && w.sample({0.0, 0.0, 500.0}, 10.0).z == 0.0,
          "A site without thermals stays calm");
}

void test_directional_library() {
    std::vector<DirectionalWind::Case> cases;
    for (int i = 0; i < 16; ++i) {
        const double deg = 22.5 * i;
        cases.push_back(
            {deg, 6.0, std::make_shared<UniformWind>(UniformWind::from_meteorological(deg, 6.0))});
    }
    // Uniform cases give the exact wind in between, all around the compass.
    double worst = 0.0;
    double worst_step = 0.0;
    Vec3 last{};
    for (int i = 0; i <= 3600; ++i) {
        DirectionalWind::Settings s;
        s.from_deg = 0.1 * i;
        s.speed_ms = 4.0;
        const Vec3 v = DirectionalWind(cases, s).sample({}, 0.0);
        worst = std::max(worst, norm(v - wind_from_deg_to_velocity(0.1 * i, 4.0)));
        if (i > 0) {
            worst_step = std::max(worst_step, norm(v - last));
        }
        last = v;
    }
    check(worst < 1e-9, "Between cases the wind keeps its speed and direction");
    check(worst_step < 4.0 * 0.1 * kDegToRad * 1.01, "No step anywhere, north included");

    // Different lift in each case still blends without a seam.
    for (std::size_t i = 0; i < cases.size(); ++i) {
        Vec3 v = wind_from_deg_to_velocity(cases[i].from_deg, 6.0);
        v.z = (i % 2U == 0U) ? 1.5 : -0.5;
        cases[i].field = std::make_shared<UniformWind>(v);
    }
    DirectionalWind::Settings swing;
    swing.from_deg = 355.0;
    swing.speed_ms = 6.0;
    swing.direction_swing_deg = 40.0;
    swing.direction_cycle_s = 300.0;
    const DirectionalWind w(cases, swing);
    double jump = 0.0;
    last = w.sample({}, 0.0);
    for (double t = 0.1; t < 600.0; t += 0.1) {
        const Vec3 v = w.sample({}, t);
        jump = std::max(jump, norm(v - last));
        last = v;
    }
    check(jump < 0.05, "A turning wind passes from case to case without a jump");
    check(throws([] { DirectionalWind({}, DirectionalWind::Settings{}); }), "No cases is an error");
}

}  // namespace

int main() {
    test_file();
    test_activity();
    test_steady();
    test_living();
    test_top_follows_ground();
    test_seeds_and_modes();
    test_intensity();
    test_no_thermal();
    test_directional_library();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_thermals PASSED\n";
    return 0;
}
