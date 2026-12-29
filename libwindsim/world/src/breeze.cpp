#include "windsim/world/breeze.hpp"

#include "windsim/core/json_mini.hpp"
#include "windsim/core/math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace windsim {
namespace {

// Every value here is an estimate (ADR-0026).
constexpr double kCellM = 160.0;
constexpr double kMarginM = 6000.0;  // The breeze is worked out this far around the lake
constexpr double kReachM = 3000.0;   // Inland fading
constexpr double kHalfPush = 0.35;   // Share of an endless shore that gives 70 % of the breeze
constexpr double kLiftDecayM = 165.0;
constexpr double kMaxLiftSlope = 0.7;
constexpr double kSlopeLayerM = 90.0;
constexpr double kNightLayerM = 40.0;
constexpr double kNightShare = 0.35;
constexpr double kNightDepthM = 150.0;
constexpr double kGroundLagH = 0.75;  // The ground is warmest after the sun has passed

double smooth(double lo, double hi, double x) noexcept {
    const double f = clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return f * f * (3.0 - 2.0 * f);
}

// Unit vector towards the sun in ENU, from the solar hour.
Vec3 sun_direction(double hour, int month, double latitude_deg) noexcept {
    const double rad = std::numbers::pi / 180.0;
    const double declination =
        -23.44 * rad * std::cos(2.0 * std::numbers::pi * (30.4 * (month - 0.5) + 10.0) / 365.0);
    const double angle = (hour - 12.0) * 15.0 * rad;
    const double lat = latitude_deg * rad;
    return {-std::cos(declination) * std::sin(angle),
            std::cos(lat) * std::sin(declination) -
                std::sin(lat) * std::cos(declination) * std::cos(angle),
            std::sin(lat) * std::sin(declination) +
                std::cos(lat) * std::cos(declination) * std::cos(angle)};
}

}  // namespace

LakeBreezeMap::LakeBreezeMap(const std::vector<Square>& squares, double level_m,
                             const TerrainProvider& terrain)
    : level_m_(level_m) {
    if (squares.empty()) {
        throw std::runtime_error("Lake file: no water");
    }
    double x_min = squares.front().east_m;
    double y_min = squares.front().north_m;
    double x_max = x_min;
    double y_max = y_min;
    for (const Square& s : squares) {
        if (!(s.size_m > 0.0) || s.size_m > 5000.0 || !(std::abs(s.east_m) < 1.0e6) ||
            !(std::abs(s.north_m) < 1.0e6)) {
            throw std::runtime_error("Lake file: a square has a wrong size or place");
        }
        x_min = std::min(x_min, s.east_m);
        y_min = std::min(y_min, s.north_m);
        x_max = std::max(x_max, s.east_m + s.size_m);
        y_max = std::max(y_max, s.north_m + s.size_m);
    }
    if (x_max - x_min > 60000.0 || y_max - y_min > 60000.0) {
        throw std::runtime_error("Lake file: the lake is too large");
    }
    x0_m_ = (std::floor((x_min - kMarginM) / kCellM) + 0.5) * kCellM;
    y0_m_ = (std::floor((y_min - kMarginM) / kCellM) + 0.5) * kCellM;
    nx_ = static_cast<std::size_t>(std::ceil((x_max + kMarginM - x0_m_) / kCellM)) + 1U;
    ny_ = static_cast<std::size_t>(std::ceil((y_max + kMarginM - y0_m_) / kCellM)) + 1U;
    cells_.resize(nx_ * ny_);

    // Water of each cell. The outline has many small squares, and a cell holds each at its centre.
    struct Water {
        double x = 0.0;
        double y = 0.0;
        double area_m2 = 0.0;
    };
    std::vector<double> area(nx_ * ny_, 0.0);
    const auto cell_of = [&](double x, double y) {
        const auto ix = static_cast<std::size_t>(
            clamp(std::floor((x - x0_m_) / kCellM + 0.5), 0.0, static_cast<double>(nx_ - 1U)));
        const auto iy = static_cast<std::size_t>(
            clamp(std::floor((y - y0_m_) / kCellM + 0.5), 0.0, static_cast<double>(ny_ - 1U)));
        return iy * nx_ + ix;
    };
    for (const Square& s : squares) {
        const int parts = std::max(1, static_cast<int>(std::ceil(s.size_m / kCellM)));
        const double side = s.size_m / parts;
        for (int j = 0; j < parts; ++j) {
            for (int i = 0; i < parts; ++i) {
                area[cell_of(s.east_m + (i + 0.5) * side, s.north_m + (j + 0.5) * side)] +=
                    side * side;
            }
        }
    }
    std::vector<Water> water;
    for (std::size_t k = 0; k < area.size(); ++k) {
        if (area[k] > 0.0) {
            water.push_back({x0_m_ + kCellM * static_cast<double>(k % nx_),
                             y0_m_ + kCellM * static_cast<double>(k / nx_), area[k]});
        }
    }

    // Straight, endless shore: the sum below gives reach / pi there.
    const double full = kReachM / std::numbers::pi;
    for (std::size_t iy = 0; iy < ny_; ++iy) {
        for (std::size_t ix = 0; ix < nx_; ++ix) {
            const double x = x0_m_ + kCellM * static_cast<double>(ix);
            const double y = y0_m_ + kCellM * static_cast<double>(iy);
            Sample& c = cells_[iy * nx_ + ix];
            const bool edge = ix == 0U || iy == 0U || ix + 1U == nx_ || iy + 1U == ny_;
            const TerrainSample here = terrain.sample({x, y});
            if (edge || !here.in_bounds) {
                continue;
            }
            // Air spreads out from every piece of water and fades inland.
            double fx = 0.0;
            double fy = 0.0;
            for (const Water& w : water) {
                const double dx = x - w.x;
                const double dy = y - w.y;
                const double r2 = dx * dx + dy * dy;
                if (r2 < 1.0) {
                    continue;
                }
                const double g =
                    w.area_m2 / r2 * std::exp(-std::sqrt(r2) / kReachM) / (2.0 * std::numbers::pi);
                fx += g * dx;
                fy += g * dy;
            }
            const double f = std::hypot(fx, fy) / full;
            if (f > 1.0e-9) {
                const double share = f / std::hypot(f, kHalfPush);
                c.push = {share * fx / (f * full), share * fy / (f * full)};
                // Walk back to the lake: relief in between holds the breeze.
                const double ux = fx / (f * full);
                const double uy = fy / (f * full);
                for (double d = kCellM; d <= 1.5 * kMarginM; d += kCellM) {
                    const double px = x - d * ux;
                    const double py = y - d * uy;
                    if (area[cell_of(px, py)] > 0.5 * kCellM * kCellM) {
                        break;
                    }
                    const TerrainSample on_way = terrain.sample({px, py});
                    if (on_way.in_bounds) {
                        c.barrier_m = std::max(c.barrier_m, on_way.height_m - level_m_);
                    }
                }
            }
            constexpr double h = 150.0;
            const TerrainSample e = terrain.sample({x + h, y});
            const TerrainSample w = terrain.sample({x - h, y});
            const TerrainSample n = terrain.sample({x, y + h});
            const TerrainSample s = terrain.sample({x, y - h});
            if (e.in_bounds && w.in_bounds && n.in_bounds && s.in_bounds) {
                c.slope = {(e.height_m - w.height_m) / (2.0 * h),
                           (n.height_m - s.height_m) / (2.0 * h)};
            }
        }
    }
}

LakeBreezeMap LakeBreezeMap::from_json(std::string_view text, const TerrainProvider& terrain) {
    const JsonValue root = json_parse(text);
    const auto* version = root.is_object() ? root.find("schema_version") : nullptr;
    const auto* level = root.is_object() ? root.find("surface_m") : nullptr;
    const auto* list = root.is_object() ? root.find("squares_east_north_size_m") : nullptr;
    if (version == nullptr || version->as_number(-1.0) != 0.0) {
        throw std::runtime_error("Lake file: unsupported schema_version, expected 0");
    }
    if (level == nullptr || !level->is_number() || list == nullptr || !list->is_array()) {
        throw std::runtime_error("Lake file: needs 'surface_m' and 'squares_east_north_size_m'");
    }
    std::vector<Square> squares;
    squares.reserve(list->as_array().size());
    for (const JsonValue& v : list->as_array()) {
        if (!v.is_array() || v.as_array().size() != 3U) {
            throw std::runtime_error("Lake file: every square needs three numbers");
        }
        const auto& a = v.as_array();
        squares.push_back({a[0].as_number(), a[1].as_number(), a[2].as_number()});
    }
    return LakeBreezeMap(squares, level->as_number(), terrain);
}

LakeBreezeMap::Sample LakeBreezeMap::sample(Vec2 xy) const noexcept {
    const double fx = (xy.x - x0_m_) / kCellM;
    const double fy = (xy.y - y0_m_) / kCellM;
    if (!(fx >= 0.0) || !(fy >= 0.0) || fx >= static_cast<double>(nx_ - 1U) ||
        fy >= static_cast<double>(ny_ - 1U)) {
        return {};
    }
    const auto ix = static_cast<std::size_t>(fx);
    const auto iy = static_cast<std::size_t>(fy);
    const double tx = fx - static_cast<double>(ix);
    const double ty = fy - static_cast<double>(iy);
    Sample out;
    const auto add = [&](std::size_t cx, std::size_t cy, double w) {
        const Sample& c = cells_[cy * nx_ + cx];
        out.push.x += w * c.push.x;
        out.push.y += w * c.push.y;
        out.barrier_m += w * c.barrier_m;
        out.slope.x += w * c.slope.x;
        out.slope.y += w * c.slope.y;
    };
    add(ix, iy, (1.0 - tx) * (1.0 - ty));
    add(ix + 1U, iy, tx * (1.0 - ty));
    add(ix, iy + 1U, (1.0 - tx) * ty);
    add(ix + 1U, iy + 1U, tx * ty);
    return out;
}

double lake_breeze_cycle(double hour) noexcept {
    const double h = clamp(hour, 0.0, 24.0);
    const double day = smooth(9.5, 14.0, h) * (1.0 - smooth(17.0, 20.5, h));
    const double night = (1.0 - smooth(7.0, 9.5, h)) + smooth(20.5, 22.0, h);
    return day - 0.25 * night;
}

BreezeWind::BreezeWind(std::shared_ptr<const WindField> base,
                       std::shared_ptr<const LakeBreezeMap> map, const TerrainProvider* terrain,
                       const BreezeParams& params)
    : base_(std::move(base)), map_(std::move(map)), terrain_(terrain) {
    if (!base_ || !map_ || terrain_ == nullptr) {
        throw std::runtime_error("The breeze needs a wind, a lake and a terrain");
    }
    const double strength = clamp(params.strength, 0.0, 1.5);
    const double cycle = lake_breeze_cycle(params.hour);
    lake_speed_ms_ = params.lake_ms * strength * cycle;
    slope_speed_ms_ = params.slope_ms * strength;
    // The layer grows with the breeze. The return flow of the night stays shallow.
    lake_depth_m_ =
        std::max(kNightDepthM, params.lake_depth_m * (0.35 + 0.65 * std::max(0.0, cycle)));
    sun_ = sun_direction(params.hour - kGroundLagH, params.month, params.latitude_deg);
    night_ = 1.0 - smooth(-0.05, 0.12, sun_.z);
}

Vec3 BreezeWind::breeze(Vec3 p) const {
    const LakeBreezeMap::Sample m = map_->sample({p.x, p.y});
    const TerrainSample ground = terrain_->sample({p.x, p.y});
    if (!ground.in_bounds) {
        return {};
    }
    const double agl = std::max(0.0, p.z - ground.height_m);
    const double steep = std::hypot(m.slope.x, m.slope.y);
    const double slope_exposure = smooth(0.04, 0.20, steep);
    const double near_ground = surface_wind_factor(agl);
    const double flat_lift_ramp = 0.3 + 0.7 * smooth(0.0, 30.0, agl);
    const double slope_lift_ramp = 0.70 + 0.30 * smooth(0.0, 6.0, agl);
    const double lift_ramp = flat_lift_ramp + (slope_lift_ramp - flat_lift_ramp) * slope_exposure;
    Vec3 out{};

    // 1. Lake and valley breeze: a layer above the water that stops at the relief.
    const double over_water = p.z - map_->level_m();
    const double layer = 1.0 - smooth(0.55 * lake_depth_m_, lake_depth_m_, over_water);
    if (layer > 0.0) {
        const double open = 1.0 - smooth(0.4 * lake_depth_m_, lake_depth_m_, m.barrier_m);
        const double speed = lake_speed_ms_ * layer * open;
        const double east = speed * m.push.x;
        const double north = speed * m.push.y;
        const double full = std::hypot(east, north);
        const double rise =
            clamp(east * m.slope.x + north * m.slope.y, -0.35 * full, kMaxLiftSlope * full);
        const double horiz_factor = 1.0 - (1.0 - near_ground) * (1.0 - 0.8 * slope_exposure);
        out.x += east * horiz_factor;
        out.y += north * horiz_factor;
        out.z += rise * std::exp(-agl / kLiftDecayM) * lift_ramp;
    }

    // 2. Slope wind: up where the sun heats the ground, down at night.
    if (steep > 1.0e-6) {
        const double norm = std::sqrt(1.0 + steep * steep);
        const double lit = (sun_.z * 1.0 - sun_.x * m.slope.x - sun_.y * m.slope.y) / norm;
        const double heat = (1.0 - night_) * clamp(lit / 0.8, 0.0, 1.0);
        // Sunny anabatic flow hugs the slope closely; flat-ground gradient does not kill it.
        const double anabatic_ground = 0.55 + 0.45 * smooth(0.0, 10.0, agl);
        const auto shape = [&](double depth, double ground_fac) {
            return ground_fac * std::exp(-(agl / depth) * (agl / depth));
        };
        const double along = slope_speed_ms_ * smooth(0.08, 0.35, steep) *
                             (heat * shape(kSlopeLayerM, anabatic_ground) -
                              kNightShare * night_ * shape(kNightLayerM, near_ground));
        // Along the ground: the horizontal part and the rise share the speed.
        out.x += along * m.slope.x / (steep * norm);
        out.y += along * m.slope.y / (steep * norm);
        out.z += along * steep / norm;
    }
    return out;
}

std::string BreezeWind::description() const {
    return base_->description() + " + brises";
}

}  // namespace windsim
