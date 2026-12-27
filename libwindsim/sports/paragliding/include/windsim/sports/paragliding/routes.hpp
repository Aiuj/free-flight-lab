#pragma once

#include "windsim/core/math.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace windsim::paragliding {

// Routes of a site (P3T, ADR-0020), from sites/<id>/sports/paragliding/routes.json. A route is a
// training aid in the simulator, not advice for real flying.

enum class TurnpointKind { Start = 0, Turnpoint = 1, Goal = 2 };

// Vertical cylinder, as in a competition task.
struct Turnpoint {
    std::string name;
    TurnpointKind kind = TurnpointKind::Turnpoint;
    double east_m = 0.0;
    double north_m = 0.0;
    double ground_m = 0.0;
    double radius_m = 100.0;
};

struct Route {
    std::string id;
    std::string name;
    std::string description;
    int level = 1;                // 1 Decouverte, 2 Local, 3 Parcours, 4 Cross
    double distance_m = 0.0;      // Shortest flight around the cylinders
    double required_glide = 0.0;  // Best glide needed between two climbs
    int climbs_needed = 0;
    std::vector<Turnpoint> turnpoints;  // Start first, goal last
};

// Both throw std::runtime_error with the field name on invalid input.
[[nodiscard]] std::vector<Route> routes_from_json(std::string_view json_text);
[[nodiscard]] std::vector<Route> load_routes(const std::filesystem::path& path);

struct RouteProgress {
    std::size_t next = 0;  // Turnpoint to reach, turnpoints.size() when finished
    bool started = false;
    bool finished = false;
    double start_time_s = 0.0;
    double elapsed_s = 0.0;           // Since the start, up to the finish
    double distance_to_next_m = 0.0;  // To the edge of the cylinder
    double bearing_deg = 0.0;
    double remaining_m = 0.0;    // To the goal through the cylinder centres
    double glide_to_next = 0.0;  // Needed to arrive 50 m above the ground, 0 when too low
};

// Follows a flight along a route. It only reads positions, so the simulation never depends on it.
class RouteTracker {
public:
    explicit RouteTracker(Route route) : route_(std::move(route)) {}

    void reset() noexcept;
    void update(double time_s, Vec3 position);
    [[nodiscard]] RouteProgress progress() const;
    [[nodiscard]] const Route& route() const noexcept { return route_; }

private:
    Route route_;
    std::size_t next_ = 0;
    bool has_last_ = false;
    double start_time_s_ = 0.0;
    double finish_time_s_ = 0.0;
    double last_time_s_ = 0.0;
    Vec3 last_{};
};

}  // namespace windsim::paragliding
