// Lake breeze and slope winds (P4-B1), on simple relief and, when it is built here, around Annecy.
#include "windsim/world/breeze.hpp"
#include "windsim/world/site_manifest.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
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

constexpr double kLevel = 450.0;

// A lake of 3 km by 3 km around the origin. Slopes rise from x = +-2 km at 30 %, 600 m high.
// A wall stands in the north, with flat land behind it.
class Valley final : public TerrainProvider {
public:
    [[nodiscard]] TerrainSample sample(Vec2 p) const override {
        const double side = 0.3 * clamp(std::abs(p.x) - 2000.0, 0.0, 2000.0);
        const double wall = p.y > 2500.0 && p.y < 3300.0 ? 900.0 : 0.0;
        return TerrainSample{kLevel + std::max(side, wall), {0.0, 0.0, 1.0}, true};
    }
};

std::vector<LakeBreezeMap::Square> lake() {
    std::vector<LakeBreezeMap::Square> out;
    for (int i = 0; i < 30; ++i) {
        for (int j = 0; j < 30; ++j) {
            out.push_back({-1500.0 + 100.0 * i, -1500.0 + 100.0 * j, 100.0});
        }
    }
    return out;
}

struct Fixture {
    Valley valley;
    std::shared_ptr<const LakeBreezeMap> map =
        std::make_shared<LakeBreezeMap>(lake(), kLevel, valley);
    [[nodiscard]] BreezeWind at(double hour, double slope_ms = 0.0, double lake_ms = 3.5) const {
        BreezeParams p;
        p.hour = hour;
        p.slope_ms = slope_ms;
        p.lake_ms = lake_ms;
        return BreezeWind(std::make_shared<UniformWind>(Vec3{1.0, 2.0, 0.0}), map, &valley, p);
    }
};

void test_lake(const Fixture& f) {
    const BreezeWind day = f.at(15.0);
    const Vec3 east = day.breeze({1800.0, 0.0, kLevel + 60.0});
    const Vec3 west = day.breeze({-1800.0, 0.0, kLevel + 60.0});
    const Vec3 south = day.breeze({0.0, -1800.0, kLevel + 60.0});
    check(east.x > 2.0 && east.x < 3.5 && std::abs(east.y) < 0.1, "East shore: wind from the lake");
    check(std::abs(east.x + west.x) < 0.1, "Both shores mirror each other");
    check(south.y < -2.0, "South shore: wind towards the south");
    check(norm(day.breeze({0.0, 0.0, kLevel + 60.0})) < 0.2, "Hardly any breeze in the middle");
    check(day.breeze({1800.0, 0.0, kLevel + 2.0}).x < 0.7 * east.x, "Weaker near the ground");
    check(norm(day.breeze({1800.0, 0.0, kLevel + 700.0})) < 1e-9, "Nothing above the layer");
    check(day.breeze({3000.0, 0.0, kLevel + 340.0}).z > 0.2, "Air rises on the slope it meets");
    check(day.breeze({3000.0, 0.0, kLevel + 340.0}).x < east.x, "The breeze fades inland");
    check(norm(day.breeze({0.0, 4000.0, kLevel + 40.0})) < 0.05, "Relief holds the breeze back");
    check(norm(day.breeze({50000.0, 0.0, kLevel + 60.0})) == 0.0, "Nothing far away");
    check(f.at(6.0).breeze({1800.0, 0.0, kLevel + 30.0}).x < -0.2, "Reversed early in the morning");
}

void test_day() {
    check(lake_breeze_cycle(15.0) > 0.99 && lake_breeze_cycle(5.0) < -0.2 &&
              lake_breeze_cycle(23.0) < -0.2,
          "Afternoon and night");
    double jump = 0.0;
    for (double h = 0.0; h < 24.0; h += 0.01) {
        jump = std::max(jump, std::abs(lake_breeze_cycle(h + 0.01) - lake_breeze_cycle(h)));
    }
    check(jump < 0.01, "The cycle has no jump");
}

void test_slope(const Fixture& f) {
    const double z = kLevel + 300.0 + 40.0;                           // 40 m above a slope of 30 %
    const Vec3 lit = f.at(15.0, 2.0, 0.0).breeze({-3000.0, 0.0, z});  // Faces east
    const Vec3 warm = f.at(15.0, 2.0, 0.0).breeze({3000.0, 0.0, z});  // Faces west, sun in front
    check(warm.x > 0.3 && warm.z > 0.1, "Air climbs the slope in the sun");
    check(warm.x > -lit.x, "The slope in the sun climbs more in the afternoon");
    const Vec3 morning = f.at(9.0, 2.0, 0.0).breeze({-3000.0, 0.0, z});
    check(-morning.x > f.at(9.0, 2.0, 0.0).breeze({3000.0, 0.0, z}).x, "The other in the morning");
    const Vec3 night = f.at(4.0, 2.0, 0.0).breeze({3000.0, 0.0, kLevel + 315.0});
    check(night.x < 0.0 && night.z < 0.0, "Air runs down at night");
    check(norm(f.at(15.0, 2.0, 0.0).breeze({3000.0, 0.0, z + 400.0})) < 1e-6, "A thin layer");
}

void test_whole(const Fixture& f) {
    const BreezeWind w = f.at(15.0, 2.0);
    const Vec3 p{2600.0, 700.0, kLevel + 250.0};
    const Vec3 sum = Vec3{1.0, 2.0, 0.0} + w.breeze(p);
    check(norm(w.sample(p, 3.0) - sum) < 1e-12, "It adds to the other wind");
    double jump = 0.0;
    Vec3 last = w.breeze({-6000.0, 300.0, kLevel + 650.0});
    for (double x = -6000.0; x < 6000.0; x += 1.0) {
        const Vec3 v = w.breeze({x, 300.0, kLevel + 650.0});
        jump = std::max(jump, norm(v - last));
        last = v;
    }
    check(jump < 0.06, "No jump along a flight");
    check(throws([&] { BreezeWind(nullptr, f.map, &f.valley, {}); }), "It needs a wind");
    check(throws([&] { (void)LakeBreezeMap::from_json(R"({"schema_version": 0})", f.valley); }),
          "A lake file without water is refused");
    check(throws([&] { LakeBreezeMap({{0.0, 0.0, -5.0}}, 0.0, f.valley); }), "A wrong square too");
}

// The launches around the lake face the breeze that pilots fly there (P4-A14).
void test_annecy() {
    const std::filesystem::path site =
        std::filesystem::path(WINDSIM_SOURCE_DIR) / "sites" / "annecy-planfait";
    const std::filesystem::path file = site / "terrain" / "lake.json";
    if (!std::filesystem::exists(file)) {
        std::cout << "Annecy is not built here: launches not checked\n";
        return;
    }
    const HeightmapTerrain terrain =
        HeightmapTerrain::load_from_manifest(SiteManifest::load_file(site / "manifest.json"), site);
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    const auto map = std::make_shared<LakeBreezeMap>(LakeBreezeMap::from_json(text.str(), terrain));
    BreezeParams p;
    p.latitude_deg = 45.85;
    const BreezeWind wind(std::make_shared<UniformWind>(Vec3{}), map, &terrain, p);
    struct Place {
        const char* name;
        double x, y, from_deg;
    };
    for (const Place& l :
         {Place{"Planfait", 0.0, 0.0, 260.0}, Place{"Forclaz", 1858.0, -4346.0, 285.0},
          Place{"Entrevernes", -2268.0, -7144.0, 110.0}}) {
        const double z = terrain.sample({l.x, l.y}).height_m;
        const Vec3 v = wind.breeze({l.x, l.y, z + 15.0});
        const double from = std::atan2(-v.x, -v.y) * 180.0 / 3.14159265358979323846;
        const double off = std::abs(std::remainder(from - l.from_deg, 360.0));
        std::cout << l.name << ": breeze " << std::hypot(v.x, v.y) << " m/s from "
                  << std::fmod(from + 360.0, 360.0) << " deg, up " << v.z << " m/s\n";
        check(off < 60.0 && std::hypot(v.x, v.y) > 0.3,
              std::string(l.name) + ": the afternoon breeze blows onto the launch");
    }
    // Doussard, at the south end: the breeze comes from the lake, in the north.
    const double z = terrain.sample({-82.0, -8043.0}).height_m;
    const Vec3 v = wind.breeze({-82.0, -8043.0, z + 30.0});
    std::cout << "Doussard: " << v.x << ", " << v.y << " m/s\n";
    check(v.y < -0.5, "Doussard: breeze from the lake");
}

}  // namespace

int main() {
    const Fixture f;
    test_lake(f);
    test_day();
    test_slope(f);
    test_whole(f);
    test_annecy();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_breeze PASSED\n";
    return 0;
}
