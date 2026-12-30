// Audits the simulated air over the relief of every site built on this machine, through the C API
// only (P4-B10). It prints one table for each site, and checks what must hold on any relief.
// Arguments: site ids, all sites by default. Skipped when no site package is there.
#include "windsim/capi/windsim.h"
#include "windsim/core/json_mini.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

struct Place {
    std::string name;
    double e, n, up, from_deg;
};
struct Site {
    std::string id;
    double half_m;
    std::vector<Place> launches, landings;
};

std::string read_text(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::vector<Place> places(const windsim::JsonValue& root, const char* key) {
    std::vector<Place> out;
    const auto* list = root.find(key);
    if (list == nullptr || !list->is_array()) {
        return out;
    }
    for (const auto& v : list->as_array()) {
        const auto num = [&](const char* k) {
            const auto* f = v.find(k);
            return f != nullptr ? f->as_number() : 0.0;
        };
        out.push_back({v.find("name")->as_string(), num("east_m"), num("north_m"), num("up_m"),
                       num("wind_from_deg")});
    }
    return out;
}

class Air {
public:
    Air(const std::string& repo, const std::string& site) {
        const std::string json =
            R"({"sport_id": "paragliding", "start_mode": "airborne", "base_dir": ")" + repo +
            R"(", "site": {"id": ")" + site + R"(", "manifest": "sites/)" + site +
            R"(/manifest.json"}, "equipment": {"file":
            "equipment/paragliding/generic-en-b-p0.json"},
            "wind": {"type": "uniform", "from_deg": 0, "speed_ms": 0},
            "initial_state": {"position_m": [0, 0, 3000], "heading_deg": 0, "airspeed_ms": 10}})";
        if (ws_session_create(WINDSIM_API_VERSION_MAJOR, json.c_str(), &s_) != WS_OK) {
            check(false, site + ": " + ws_last_error());
        }
    }
    ~Air() { ws_session_destroy(s_); }
    Air(const Air&) = delete;
    Air& operator=(const Air&) = delete;
    [[nodiscard]] bool ok() const { return s_ != nullptr; }
    [[nodiscard]] const ws_session_t* get() const { return s_; }
    bool set(const std::string& wind) {
        const bool done = ws_session_set_wind(s_, wind.c_str()) == WS_OK;
        check(done, std::string("Wind: ") + ws_last_error());
        return done;
    }
    // The wind of the game (BuildCustomAerologyWindJson), without what changes with time.
    bool soaring(double from, double speed, bool rotors, const std::string& more = "",
                 bool realistic = false) {
        std::ostringstream w;
        w << R"({"type": "synthetic_soaring", "from_deg": )" << from << R"(, "speed_ms": )" << speed
          << R"(, "intensity": "normal", "gusts_enabled": false, "turbulence_enabled": false,
             "surface_layer": true, "rotors": )"
          << (rotors ? "true" : "false") << more
          << (realistic ? R"(, "slope_lift": "realistic"})"
                        : R"(, "slope": {"upwind_m": 100, "downwind_m": 20, "gain": 2.5,
             "min": -0.35, "max": 0.72, "decay_height_m": 165}})");
        return set(w.str());
    }
    [[nodiscard]] double ground(double e, double n) const {
        ws_terrain_sample_t t{};
        ws_session_query_terrain(s_, e, n, &t);
        return t.in_bounds != 0 ? t.height_m : -1.0;
    }
    [[nodiscard]] ws_vec3_t wind(double e, double n, double z) const {
        ws_vec3_t v{};
        ws_session_query_wind(s_, {e, n, z}, &v);
        return v;
    }
    [[nodiscard]] ws_lee_rotor_t rotor(double e, double n) const {
        ws_lee_rotor_t r{};
        ws_session_query_lee_rotor(s_, e, n, &r);
        return r;
    }

private:
    ws_session_t* s_ = nullptr;
};

double percentile(std::vector<double>& v, double p) {
    if (v.empty()) {
        return 0.0;
    }
    const auto k = static_cast<std::size_t>(p * static_cast<double>(v.size() - 1U));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}

void audit_relief(Air& air, const Site& site, double speed) {
    const double step = site.half_m > 3000.0 ? 200.0 : 50.0;
    std::vector<double> above;  // Top of the rotor over the highest relief upwind (m)
    std::vector<double> jumps;  // Change of the top over 20 m of flat ground (m)
    std::size_t points = 0, rotor = 0, facing = 0, sheltered_lift = 0;
    double worst_e = 0.0, worst_n = 0.0, worst = -1e9, worst_from = 0.0;
    double worst_jump = 0.0, jump_e = 0.0, jump_n = 0.0, jump_from = 0.0;
    for (int d = 0; d < 8; ++d) {
        const double from = 45.0 * d;
        const double ue = std::sin(from * kPi / 180.0), un = std::cos(from * kPi / 180.0);
        std::vector<char> lift;
        air.soaring(from, speed, false);
        for (double e = -site.half_m; e <= site.half_m; e += step) {
            for (double n = -site.half_m; n <= site.half_m; n += step) {
                const double g = air.ground(e, n);
                lift.push_back(g >= 0.0 && air.wind(e, n, g + 50.0).z > 0.15 * speed ? 1 : 0);
            }
        }
        air.soaring(from, speed, true);
        std::size_t k = 0;
        for (double e = -site.half_m; e <= site.half_m; e += step) {
            for (double n = -site.half_m; n <= site.half_m; n += step, ++k) {
                const double g = air.ground(e, n);
                if (g < 0.0) {
                    continue;
                }
                ++points;
                const ws_lee_rotor_t r = air.rotor(e, n);
                facing += lift[k] != 0 ? 1U : 0U;
                if (r.intensity < 0.1) {
                    continue;
                }
                ++rotor;
                sheltered_lift +=
                    lift[k] != 0 && r.intensity > 0.4 && air.wind(e, n, g + 50.0).z > 0.15 * speed
                        ? 1U
                        : 0U;
                double crest = g;
                for (double q = 20.0; q <= 6000.0; q += 20.0) {
                    crest = std::max(crest, air.ground(e + q * ue, n + q * un));
                }
                above.push_back(r.top_m - crest);
                if (above.back() > worst) {
                    worst = above.back();
                    worst_e = e;
                    worst_n = n;
                    worst_from = from;
                }
                // Without the relief upwind, beyond the edge of the map, nobody knows the wake.
                if (air.ground(e + 2700.0 * ue, n + 2700.0 * un) < 0.0 ||
                    air.ground(e - 20.0 * ue, n - 20.0 * un) < 0.0) {
                    continue;
                }
                const ws_lee_rotor_t next = air.rotor(e - 20.0 * ue, n - 20.0 * un);
                jumps.push_back(std::abs(next.top_m - r.top_m) -
                                std::abs(next.ground_m - r.ground_m));
                if (jumps.back() > worst_jump) {
                    worst_jump = jumps.back();
                    jump_e = e;
                    jump_n = n;
                    jump_from = from;
                }
            }
        }
    }
    const auto share = [](std::size_t a, std::size_t b) {
        return 100.0 * static_cast<double>(a) / static_cast<double>(std::max<std::size_t>(1, b));
    };
    std::printf(
        "  %4.1f m/s: rotor over %4.1f %% of the ground, %4.1f %% of the slopes with lift "
        "lie in one\n",
        speed, share(rotor, points), share(sheltered_lift, facing));
    std::printf(
        "            top of the rotor over the relief upwind: median %.0f, p95 %.0f, max "
        "%.0f m (%.0f, %.0f from %.0f)\n",
        percentile(above, 0.5), percentile(above, 0.95), worst, worst_e, worst_n, worst_from);
    std::printf(
        "            jump of the top in 20 m: p95 %.0f, p99.9 %.0f, max %.0f m (%.0f, %.0f from "
        "%.0f)\n",
        percentile(jumps, 0.95), percentile(jumps, 0.999), worst_jump, jump_e, jump_n, jump_from);
    check(worst < 140.0, site.id + ": a rotor stays a layer over the relief that makes it");
    check(percentile(jumps, 0.999) < 120.0, site.id + ": the wake has no edge in the open air");
    check(share(sheltered_lift, facing) < 6.0, site.id + ": a sheltered slope gives no lift");
}

void audit_places(Air& air, const Site& site) {
    for (const Place& p : site.launches) {
        for (const double speed : {2.5, 4.2, 7.0}) {
            air.soaring(p.from_deg, speed, true);
            const double g = air.ground(p.e, p.n);
            const double ue = std::sin(p.from_deg * kPi / 180.0);
            const double un = std::cos(p.from_deg * kPi / 180.0);
            const auto at = [&](double ahead) {
                return air.wind(p.e + ahead * ue, p.n + ahead * un, g + 30.0).z;
            };
            check(air.rotor(p.e, p.n).intensity == 0.0 && at(0.0) > 0.0 && at(60.0) > 0.0,
                  site.id + ": rising air without a rotor at " + p.name);
            std::printf(
                "  launch %-34.34s %3.0f deg %.1f m/s: rotor %.2f, rise 30 m over it %+.2f, "
                "60 m ahead %+.2f, 150 m %+.2f\n",
                p.name.c_str(), p.from_deg, speed, air.rotor(p.e, p.n).intensity, at(0.0), at(60.0),
                at(150.0));
        }
    }
    for (const Place& p : site.landings) {
        std::printf("  landing %-33.33s 5 m/s rotor by wind from N..NW:", p.name.c_str());
        for (int d = 0; d < 8; ++d) {
            air.soaring(45.0 * d, 5.0, true);
            std::printf(" %.2f", air.rotor(p.e, p.n).intensity);
        }
        std::printf("\n");
    }
}

// Fly west across the windward face, in the normal turbulence setting of a living day.
void audit_romaniere_pass(const std::string& repo) {
    const std::string json =
        R"({"sport_id":"paragliding","start_mode":"airborne","base_dir":")" + repo +
        R"(","site":{"id":"romaniere-barres-rouges","manifest":"sites/romaniere-barres-rouges/manifest.json"},
        "equipment":{"file":"equipment/paragliding/generic-en-b-p0.json"},
        "simulation":{"tick_rate_hz":1000,"integrator":"rk4","seed":1},
        "wind":{"type":"synthetic_soaring","from_deg":195,"speed_ms":5,"surface_layer":true,
        "intensity":"normal","slope_lift":"realistic","time_of_day_hours":14.5,
        "thermals":{"file":"thermal/thermals.json","predictability":"living","month":6,"seed":1}},
        "initial_state":{"position_m":[40,-45,285],"heading_deg":260,"airspeed_ms":10}})";
    ws_session_t* session = nullptr;
    if (ws_session_create(WINDSIM_API_VERSION_MAJOR, json.c_str(), &session) != WS_OK) {
        check(false, ws_last_error());
        return;
    }
    ws_telemetry_t t{};
    t.struct_size = sizeof(t);
    double fold = 0;
    for (int i = 0; i < 280; ++i) {
        if (ws_session_step(session, 100, nullptr) != WS_OK ||
            ws_session_telemetry(session, &t) != WS_OK) {
            check(false, ws_last_error());
            break;
        }
        fold = std::max(fold, std::max(t.collapse_left, t.collapse_right));
    }
    std::printf("West pass: %.1f %.1f %.1f, fold %.3f\n", t.position.x, t.position.y, t.position.z,
                fold);
    check(t.position.x < -90 && t.position.z > 285 && fold == 0.0 && !t.flight_ended,
          "Gain height without a fold across the launch");
    ws_session_destroy(session);
}

void audit_thermals(Air& air, const Site& site) {
    const double from = site.launches.front().from_deg;
    for (const double speed : {2.5, 7.0}) {
        air.soaring(from, speed, true,
                    R"(, "time_of_day_hours": 14.5, "wind_coupled_thermal_lean": true,
                    "thermals": {"file": "thermal/thermals.json", "predictability": "living",
                    "month": 6, "seed": 1})");
        size_t count = 0;
        ws_session_thermal_count(air.get(), &count);
        std::size_t buried = 0, in_rotor = 0, floating = 0, low = 0;
        double lean = 0.0;
        for (size_t i = 0; i < count; ++i) {
            ws_thermal_section_t s{};
            ws_session_query_thermal(air.get(), i, 0.0, &s);
            const double base = s.base_alt_m, top = s.top_alt_m;
            ws_session_query_thermal(air.get(), i, base, &s);
            floating += std::abs(air.ground(s.center.x, s.center.y) - base) > 25.0 ? 1U : 0U;
            in_rotor += air.rotor(s.center.x, s.center.y).intensity > 0.3 ? 1U : 0U;
            low += top - base < 600.0 ? 1U : 0U;
            const double x0 = s.center.x, y0 = s.center.y;
            bool hits = false;
            for (double h = 60.0; h < top - base; h += 40.0) {
                ws_session_query_thermal(air.get(), i, base + h, &s);
                hits = hits || air.ground(s.center.x, s.center.y) > base + h;
            }
            lean = std::max(lean, std::hypot(s.center.x - x0, s.center.y - y0) / (top - base));
            buried += hits ? 1U : 0U;
        }
        check(count > 0 && floating == 0 && low == 0,
              site.id + ": every thermal starts on the ground and is deep enough to climb in");
        check(speed > 4.0 || in_rotor == 0, site.id + ": no thermal in a rotor on a light day");
        std::printf(
            "  thermals, %.1f m/s from %.0f: %zu, %zu start in a rotor, %zu run into the "
            "relief, %zu not on the ground, %zu under 600 m deep, largest lean %.2f\n",
            speed, from, count, in_rotor, buried, floating, low, lean);
    }
}

// WindNinja solved the same relief. It has no rotor either, so only the flow is compared.
void compare_solved(Air& air, const std::string& repo, const Site& site) {
    if (!std::filesystem::exists(std::filesystem::path(repo) / "sites" / site.id /
                                 "wind/library.json")) {
        std::printf("  no solved wind for this site\n");
        return;
    }
    std::vector<double> lift[3];  // Solved, easy, realistic, all directions together
    for (int d = 0; d < 8; ++d) {
        const double from = 45.0 * d;
        struct P {
            double e, n, z;
            ws_vec3_t v;
        };
        std::vector<P> pts;
        std::ostringstream w;
        w << R"({"type": "directional_library", "index": "wind/library.json",
             "from_deg": )"
          << from << R"(, "speed_ms": 6})";
        if (!air.set(w.str())) {
            return;
        }
        for (double e = -1100.0; e <= 1100.0; e += 50.0) {
            for (double n = -1100.0; n <= 1100.0; n += 50.0) {
                const double z = air.ground(e, n) + 60.0;
                pts.push_back({e, n, z, air.wind(e, n, z)});
            }
        }
        for (const bool rotors : {false, true}) {
            air.soaring(from, 6.0, rotors);
            double sw = 0, ss = 0, sww = 0, sss = 0, sws = 0, hw = 0, hs = 0;
            for (const P& p : pts) {
                const ws_vec3_t v = air.wind(p.e, p.n, p.z);
                sw += p.v.z;
                ss += v.z;
                sww += p.v.z * p.v.z;
                sss += v.z * v.z;
                sws += p.v.z * v.z;
                hw += std::hypot(p.v.x, p.v.y);
                hs += std::hypot(v.x, v.y);
            }
            const auto c = static_cast<double>(pts.size());
            const double r = (c * sws - sw * ss) /
                             std::sqrt(std::max(1e-9, (c * sww - sw * sw) * (c * sss - ss * ss)));
            std::printf(
                "  WindNinja %3.0f deg, rotors %s: r(w) %.2f, rms w %.2f solved %.2f "
                "ours, mean wind %.1f solved %.1f ours\n",
                from, rotors ? "on " : "off", r, std::sqrt(sww / c), std::sqrt(sss / c), hw / c,
                hs / c);
        }
        for (const P& p : pts) {
            lift[0].push_back(p.v.z);
        }
        for (const bool realistic : {false, true}) {
            air.soaring(from, 6.0, false, "", realistic);
            for (const P& p : pts) {
                lift[realistic ? 2 : 1].push_back(air.wind(p.e, p.n, p.z).z);
            }
        }
    }
    // The good slopes, 60 m above the ground: one place in ten rises more than this.
    const double solved = percentile(lift[0], 0.9);
    const double easy = percentile(lift[1], 0.9);
    const double realistic = percentile(lift[2], 0.9);
    std::printf("  lift of the good slopes, wind 6 m/s: %.2f solved, %.2f realistic, %.2f easy\n",
                solved, realistic, easy);
    check(std::abs(realistic / solved - 1.0) < 0.25,
          site.id + ": the realistic slope lift is that of WindNinja");
    check(easy > 1.4 * realistic, site.id + ": the easy slope lift is easier");
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path repo(WINDSIM_SOURCE_DIR);
    const std::string root = repo.generic_string();
    std::vector<std::string> ids;
    for (int i = 1; i < argc; ++i) {
        ids.emplace_back(argv[i]);
    }
    if (ids.empty()) {
        ids = {"romaniere-barres-rouges", "annecy-planfait", "moustiers-verdon", "aiguines-verdon"};
    }
    int done = 0;
    for (const std::string& id : ids) {
        const auto dir = repo / "sites" / id;
        if (!std::filesystem::exists(dir / "terrain/t_0_0.r16")) {
            std::printf("%s: not built here\n", id.c_str());
            continue;
        }
        Site site{id, 1600.0, {}, {}};
        if (std::filesystem::exists(dir / "terrain/far_meta.json")) {
            const auto meta = windsim::json_parse(read_text(dir / "terrain/far_meta.json"));
            site.half_m = 9000.0;
            site.launches = places(meta, "launches");
            site.landings = places(meta, "landings");
        } else {
            site.launches = {{"Barres Rouges", 0.0, 0.0, 251.0, 180.0}};
            site.landings = {{"Atterrissage", 104.8, -700.0, 110.0, 180.0}};
        }
        std::printf("%s\n", id.c_str());
        Air air(root, id);
        if (!air.ok()) {
            continue;
        }
        ++done;
        if (id == "romaniere-barres-rouges") {
            audit_romaniere_pass(root);
            for (double from : {180.0, 195.0, 202.5}) {
                air.soaring(from, 5.0, true, "", true);
                double sum = 0.0;
                for (auto [x, y] : {std::pair{0, -40},
                                    {-100, 0},
                                    {-175, 55},
                                    {-210, 125},
                                    {-230, 240},
                                    {-260, 410},
                                    {-300, 450},
                                    {-220, 1030}}) {
                    const double z = air.ground(x, y) + 45.0;
                    const double w = air.wind(x, y, z).z;
                    check(air.rotor(x, y).intensity < 0.2,
                          "No strong rotor on the windward approach");
                    check(w > 0.75, "The approach to the rock band keeps lifting");
                    sum += w;
                    std::printf("ROM %.1f %d %d w %.2f\n", from, x, y, w);
                }
                check(sum / 8.0 > 1.5, "South to SSW supports soaring along the ridge");
            }
        }
        audit_relief(air, site, 5.0);
        audit_relief(air, site, 9.0);
        audit_places(air, site);
        audit_thermals(air, site);
        compare_solved(air, root, site);
    }
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    if (done == 0) {
        return 77;
    }
    std::cout << "test_site_air PASSED\n";
    return 0;
}
