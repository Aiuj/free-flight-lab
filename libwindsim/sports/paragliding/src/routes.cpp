#include "windsim/sports/paragliding/routes.hpp"

#include "windsim/core/json_mini.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace windsim::paragliding {

namespace {

double number(const JsonValue& obj, const char* key, const std::string& where) {
    const auto* f = obj.find(key);
    if (f == nullptr || !f->is_number() || !std::isfinite(f->as_number())) {
        throw std::runtime_error("Route file: " + where + " needs a number '" + key + "'");
    }
    return f->as_number();
}

std::string text(const JsonValue& obj, const char* key, const std::string& where) {
    const auto* f = obj.find(key);
    if (f == nullptr || !f->is_string() || f->as_string().empty()) {
        throw std::runtime_error("Route file: " + where + " needs a text '" + key + "'");
    }
    return f->as_string();
}

TurnpointKind kind_from(const std::string& name, const std::string& where) {
    if (name == "start") {
        return TurnpointKind::Start;
    }
    if (name == "turnpoint") {
        return TurnpointKind::Turnpoint;
    }
    if (name == "goal") {
        return TurnpointKind::Goal;
    }
    throw std::runtime_error("Route file: " + where + " has an unknown kind '" + name + "'");
}

// First share of the segment a-b that lies on the circle, or -1. From inside this is the way out.
double circle_crossing(Vec3 a, Vec3 b, const Turnpoint& tp) {
    const double ax = a.x - tp.east_m;
    const double ay = a.y - tp.north_m;
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double qa = dx * dx + dy * dy;
    if (qa <= 0.0) {
        return -1.0;
    }
    const double qb = ax * dx + ay * dy;
    const double qc = ax * ax + ay * ay - tp.radius_m * tp.radius_m;
    const double disc = qb * qb - qa * qc;
    if (disc < 0.0) {
        return -1.0;
    }
    const double root = std::sqrt(disc);
    for (const double f : {(-qb - root) / qa, (-qb + root) / qa}) {
        if (f >= 0.0 && f <= 1.0) {
            return f;
        }
    }
    return -1.0;
}

bool inside(Vec3 p, const Turnpoint& tp) {
    return std::hypot(p.x - tp.east_m, p.y - tp.north_m) <= tp.radius_m;
}

}  // namespace

std::vector<Route> routes_from_json(std::string_view json_text) {
    const JsonValue root = json_parse(json_text);
    if (!root.is_object() || number(root, "schema_version", "the file") != 0.0) {
        throw std::runtime_error("Route file: unsupported schema_version, expected 0");
    }
    const auto* list = root.find("routes");
    if (list == nullptr || !list->is_array()) {
        throw std::runtime_error("Route file: missing array 'routes'");
    }
    std::vector<Route> routes;
    for (const JsonValue& v : list->as_array()) {
        if (!v.is_object()) {
            throw std::runtime_error("Route file: every route must be an object");
        }
        Route r;
        r.id = text(v, "id", "every route");
        const std::string where = "route '" + r.id + "'";
        for (const Route& other : routes) {
            if (other.id == r.id) {
                throw std::runtime_error("Route file: " + where + " appears twice");
            }
        }
        r.name = text(v, "name", where);
        if (const auto* f = v.find("description"); f != nullptr && f->is_string()) {
            r.description = f->as_string();
        }
        r.level = static_cast<int>(number(v, "level", where));
        if (r.level < 1 || r.level > 4) {
            throw std::runtime_error("Route file: " + where + " needs a level from 1 to 4");
        }
        r.distance_m = number(v, "distance_m", where);
        r.required_glide = number(v, "required_glide", where);
        r.climbs_needed = static_cast<int>(number(v, "climbs_needed", where));
        const auto* tps = v.find("turnpoints");
        if (tps == nullptr || !tps->is_array() || tps->as_array().size() < 2U) {
            throw std::runtime_error("Route file: " + where + " needs a start and a goal");
        }
        const std::size_t count = tps->as_array().size();
        for (std::size_t i = 0; i < count; ++i) {
            const JsonValue& t = tps->as_array()[i];
            const std::string at = where + " turnpoint " + std::to_string(i + 1U);
            Turnpoint tp;
            tp.name = text(t, "name", at);
            tp.kind = kind_from(text(t, "kind", at), at);
            tp.east_m = number(t, "east_m", at);
            tp.north_m = number(t, "north_m", at);
            tp.ground_m = number(t, "ground_m", at);
            tp.radius_m = number(t, "radius_m", at);
            if (tp.radius_m <= 0.0) {
                throw std::runtime_error("Route file: " + at + " needs a radius above zero");
            }
            const TurnpointKind expected = i == 0U           ? TurnpointKind::Start
                                           : i + 1U == count ? TurnpointKind::Goal
                                                             : TurnpointKind::Turnpoint;
            if (tp.kind != expected) {
                throw std::runtime_error("Route file: " + where +
                                         " must begin with its start and end with its goal");
            }
            r.turnpoints.push_back(std::move(tp));
        }
        routes.push_back(std::move(r));
    }
    return routes;
}

std::vector<Route> load_routes(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Cannot open route file: " + path.string());
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return routes_from_json(ss.str());
}

void RouteTracker::reset() noexcept {
    next_ = 0;
    has_last_ = false;
    start_time_s_ = 0.0;
    finish_time_s_ = 0.0;
    last_time_s_ = 0.0;
    last_ = {};
}

void RouteTracker::update(double time_s, Vec3 position) {
    if (has_last_ && time_s < last_time_s_) {
        reset();
    }
    if (!has_last_) {
        has_last_ = true;
        last_ = position;
        last_time_s_ = time_s;
    }
    // One step may pass several cylinders, in order and never backwards along the segment.
    double from = 0.0;
    while (next_ < route_.turnpoints.size()) {
        const Turnpoint& tp = route_.turnpoints[next_];
        const Vec3 a = last_ + (position - last_) * from;
        double f = -1.0;
        if (next_ == 0U) {
            f = circle_crossing(a, position, tp);  // Leaving the start, or flying into it
        } else {
            f = inside(a, tp) ? 0.0 : circle_crossing(a, position, tp);
        }
        if (f < 0.0) {
            break;
        }
        from += (1.0 - from) * f;
        const double when = last_time_s_ + (time_s - last_time_s_) * from;
        if (next_ == 0U) {
            start_time_s_ = when;
        }
        ++next_;
        if (next_ == route_.turnpoints.size()) {
            finish_time_s_ = when;
        }
    }
    last_ = position;
    last_time_s_ = time_s;
}

RouteProgress RouteTracker::progress() const {
    RouteProgress p;
    p.next = next_;
    p.started = next_ > 0U;
    p.finished = next_ >= route_.turnpoints.size();
    p.start_time_s = start_time_s_;
    if (p.started) {
        p.elapsed_s = (p.finished ? finish_time_s_ : last_time_s_) - start_time_s_;
    }
    if (p.finished) {
        return p;
    }
    const Turnpoint& tp = route_.turnpoints[next_];
    const double de = tp.east_m - last_.x;
    const double dn = tp.north_m - last_.y;
    const double centre = std::hypot(de, dn);
    p.distance_to_next_m = std::max(0.0, centre - tp.radius_m);
    const double bearing = std::atan2(de, dn) * kRadToDeg;
    p.bearing_deg = bearing < 0.0 ? bearing + 360.0 : bearing;
    p.remaining_m = centre;
    for (std::size_t i = next_ + 1U; i < route_.turnpoints.size(); ++i) {
        const Turnpoint& a = route_.turnpoints[i - 1U];
        const Turnpoint& b = route_.turnpoints[i];
        p.remaining_m += std::hypot(b.east_m - a.east_m, b.north_m - a.north_m);
    }
    p.remaining_m = std::max(0.0, p.remaining_m - route_.turnpoints.back().radius_m);
    constexpr double kArrivalMarginM = 50.0;
    const double height = last_.z - tp.ground_m - kArrivalMarginM;
    p.glide_to_next = height > 1.0 ? p.distance_to_next_m / height : 0.0;
    return p;
}

}  // namespace windsim::paragliding
