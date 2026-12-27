// Route file and tracker (P3T-D1, P3T-D3).
#include "windsim/sports/paragliding/routes.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace windsim;
using namespace windsim::paragliding;

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++g_failures;
    }
}

const std::string kRoutes = R"({"schema_version": 0, "routes": [{"id": "r", "name": "R", "level": 2,
  "distance_m": 1000, "required_glide": 6, "climbs_needed": 1, "turnpoints": [
  {"name": "S", "kind": "start", "east_m": 0, "north_m": 0, "ground_m": 200, "radius_m": 50},
  {"name": "T", "kind": "turnpoint", "east_m": 500, "north_m": 0, "ground_m": 150, "radius_m": 40},
  {"name": "G", "kind": "goal", "east_m": 500, "north_m": -500, "ground_m": 100, "radius_m": 60}]}]})";

bool refused(const std::string& what, const std::string& with) {
    std::string bad = kRoutes;
    bad.replace(bad.find(what), what.size(), with);
    try {
        (void)routes_from_json(bad);
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

void test_file() {
    const auto routes = routes_from_json(kRoutes);
    check(routes.size() == 1U && routes[0].turnpoints.size() == 3U && routes[0].level == 2,
          "A route loads");
    check(refused("\"level\": 2", "\"level\": 5"), "Level out of range");
    check(refused("\"start\"", "\"goal\""), "The start comes first");
    check(refused("\"radius_m\": 40", "\"radius_m\": 0"), "Empty cylinder");
    check(refused("\"schema_version\": 0", "\"schema_version\": 3"), "Unknown schema");
}

void test_tracking() {
    RouteTracker t(routes_from_json(kRoutes)[0]);
    t.update(0.0, {0.0, 0.0, 600.0});
    check(!t.progress().started, "On the start nothing has begun");
    t.update(10.0, {100.0, 0.0, 600.0});
    RouteProgress p = t.progress();
    check(p.started && p.next == 1U && std::abs(p.start_time_s - 5.0) < 1e-9,
          "The start time is when the edge is crossed");
    check(std::abs(p.distance_to_next_m - 360.0) < 1e-9 && std::abs(p.bearing_deg - 90.0) < 1e-9,
          "Distance to the edge and bearing");
    check(std::abs(p.glide_to_next - 360.0 / 400.0) < 1e-9, "Glide keeps 50 m above the ground");

    // Passing the goal first does not count.
    t.update(60.0, {500.0, -500.0, 500.0});
    check(t.progress().next == 1U, "Turnpoints count in order");
    // One long step through the turnpoint and into the goal.
    t.update(70.0, {500.0, 200.0, 500.0});
    check(t.progress().next == 2U, "A fast pass through a cylinder counts");
    t.update(80.0, {500.0, -500.0, 300.0});
    p = t.progress();
    check(p.finished && p.next == 3U, "The goal ends the route");
    const double end = p.elapsed_s;
    check(std::abs(end - (70.0 + 10.0 * 640.0 / 700.0 - 5.0)) < 1e-9, "Finish at the goal's edge");
    t.update(200.0, {0.0, 0.0, 200.0});
    check(t.progress().elapsed_s == end, "The time stops");
    t.update(1.0, {0.0, 0.0, 200.0});
    check(!t.progress().started, "Time going back starts over");
}

}  // namespace

int main() {
    test_file();
    test_tracking();
    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "test_routes PASSED\n";
    return 0;
}
