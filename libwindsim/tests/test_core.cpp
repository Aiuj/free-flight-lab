#include "windsim/core/clock.hpp"
#include "windsim/core/hash.hpp"
#include "windsim/core/json_mini.hpp"
#include "windsim/core/math.hpp"
#include "windsim/core/rng.hpp"

#include <cmath>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

bool near(double a, double b, double tol = 1e-9) {
    return std::abs(a - b) <= tol;
}

void test_math_and_conventions() {
    using namespace windsim;

    // Wind from North (0 deg) blows South (0, -5, 0)
    const Vec3 w_n = wind_from_deg_to_velocity(0.0, 5.0);
    check(near(w_n.x, 0.0) && near(w_n.y, -5.0) && near(w_n.z, 0.0), "wind from North");

    // Wind from East (90 deg) blows West (-5, 0, 0)
    const Vec3 w_e = wind_from_deg_to_velocity(90.0, 5.0);
    check(near(w_e.x, -5.0) && near(w_e.y, 0.0) && near(w_e.z, 0.0), "wind from East");

    // Round-trip wind velocity <-> from_deg
    for (const double deg : {0.0, 45.0, 90.0, 180.0, 270.0, 315.0}) {
        const Vec3 v = wind_from_deg_to_velocity(deg, 7.5);
        const auto [deg_rt, spd_rt] = wind_velocity_to_from_deg(v);
        check(near(deg_rt, deg, 1e-6) && near(spd_rt, 7.5, 1e-9), "wind from_deg round-trip");
    }

    // ENU <-> NED and Unreal cm round-trips
    const Vec3 p_enu{12.5, -45.25, 251.0};
    const Vec3 p_rt1 = ned_to_enu(enu_to_ned(p_enu));
    check(near(p_rt1.x, p_enu.x) && near(p_rt1.y, p_enu.y) && near(p_rt1.z, p_enu.z),
          "ENU <-> NED round-trip");

    const Vec3 p_ue = enu_m_to_unreal_cm(p_enu);
    check(near(p_ue.x, 1250.0) && near(p_ue.y, 4525.0) && near(p_ue.z, 25100.0),
          "ENU to Unreal ESU cm");
    const Vec3 p_rt2 = unreal_cm_to_enu_m(p_ue);
    check(near(p_rt2.x, p_enu.x) && near(p_rt2.y, p_enu.y) && near(p_rt2.z, p_enu.z),
          "Unreal cm round-trip");

    // Level North FRD -> ENU quaternion check
    const Quat q_north = quat_from_heading_pitch_roll_enu(0.0, 0.0, 0.0);
    const Vec3 fwd_n = quat_rotate(q_north, {1.0, 0.0, 0.0});
    const Vec3 right_n = quat_rotate(q_north, {0.0, 1.0, 0.0});
    const Vec3 down_n = quat_rotate(q_north, {0.0, 0.0, 1.0});
    check(near(fwd_n.x, 0.0) && near(fwd_n.y, 1.0) && near(fwd_n.z, 0.0), "heading 0 fwd -> North");
    check(near(right_n.x, 1.0) && near(right_n.y, 0.0) && near(right_n.z, 0.0),
          "heading 0 right -> East");
    check(near(down_n.x, 0.0) && near(down_n.y, 0.0) && near(down_n.z, -1.0),
          "heading 0 down -> -Z");

    // Heading 90 deg (East)
    const Quat q_east = quat_from_heading_pitch_roll_enu(90.0 * kDegToRad, 0.0, 0.0);
    const Vec3 fwd_e = quat_rotate(q_east, {1.0, 0.0, 0.0});
    check(near(fwd_e.x, 1.0, 1e-9) && near(fwd_e.y, 0.0, 1e-9) && near(fwd_e.z, 0.0, 1e-9),
          "heading 90 fwd -> East");
}

void test_fixed_clock() {
    using namespace windsim;
    for (const std::uint32_t rate : {500U, 1000U, 10000U}) {
        const FixedClock clk(rate);
        for (const double t : {0.0, 0.1, 0.25, 0.3, 1.5, 12.345}) {
            const Tick k = clk.tick_for_time(t);
            check(clk.time_s(k) + 1e-12 >= t, "clock k*dt >= t");
            if (k > 0) {
                check(clk.time_s(k - 1) < t + 1e-12, "clock minimal tick k");
            }
        }
    }
    const FixedClock clk1000(1000);
    check(clk1000.tick_for_time(0.3) == 300ULL, "0.3 s at 1000 Hz maps to tick 300");
}

void test_rng_streams() {
    using namespace windsim;
    RngStream a1(42, 1);
    RngStream b1(42, 2);
    std::vector<std::uint64_t> seq_a1, seq_b1;
    for (int i = 0; i < 10; ++i) {
        seq_a1.push_back(a1.next_u64());
        seq_b1.push_back(b1.next_u64());
    }

    // Consume in completely different interleaving
    RngStream a2(42, 1);
    RngStream b2(42, 2);
    std::vector<std::uint64_t> seq_a2, seq_b2;
    for (int i = 0; i < 10; ++i) {
        seq_b2.push_back(b2.next_u64());
    }
    for (int i = 0; i < 10; ++i) {
        seq_a2.push_back(a2.next_u64());
    }
    check(seq_a1 == seq_a2 && seq_b1 == seq_b2, "RNG streams independent of interleaving");
    check(seq_a1 != seq_b1, "Distinct stream IDs produce distinct sequences");
}

void test_hash_and_json() {
    using namespace windsim;
    StateHasher h1, h2;
    h1.write_f64(0.0);
    h2.write_f64(-0.0);
    check(h1.finish() == h2.finish(), "StateHasher canonicalizes -0.0 to +0.0");

    const std::string empty_sha = sha256_hex("");
    check(empty_sha == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "SHA-256 empty string vector");

    const JsonValue parsed = json_parse(R"({"a":1.25,"b":[true,false,null,"hi"]})");
    check(near(parsed.find("a")->as_number(), 1.25), "JSON parse number");
    const std::string serialized = json_stringify(parsed);
    const JsonValue reparsed = json_parse(serialized);
    check(near(reparsed.find("a")->as_number(), 1.25), "JSON stringify round-trip");
}

}  // namespace

int main() {
    test_math_and_conventions();
    test_fixed_clock();
    test_rng_streams();
    test_hash_and_json();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_core PASSED\n";
    return 0;
}
