#pragma once

#include "windsim/core/types.hpp"

#include <array>
#include <cmath>
#include <utility>

namespace windsim {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kDegToRad = kPi / 180.0;
inline constexpr double kRadToDeg = 180.0 / kPi;
inline constexpr double kGravity = 9.80665;  // Standard gravity, m/s^2

// Vec2 operations
[[nodiscard]] inline Vec2 operator+(const Vec2& a, const Vec2& b) noexcept {
    return {a.x + b.x, a.y + b.y};
}
[[nodiscard]] inline Vec2 operator-(const Vec2& a, const Vec2& b) noexcept {
    return {a.x - b.x, a.y - b.y};
}
[[nodiscard]] inline Vec2 operator*(const Vec2& a, double s) noexcept {
    return {a.x * s, a.y * s};
}
[[nodiscard]] inline Vec2 operator*(double s, const Vec2& a) noexcept {
    return {a.x * s, a.y * s};
}
[[nodiscard]] inline double dot(const Vec2& a, const Vec2& b) noexcept {
    return a.x * b.x + a.y * b.y;
}
[[nodiscard]] inline double norm_sq(const Vec2& a) noexcept {
    return dot(a, a);
}
[[nodiscard]] inline double norm(const Vec2& a) noexcept {
    return std::sqrt(norm_sq(a));
}

// Vec3 operations
[[nodiscard]] inline Vec3 operator+(const Vec3& a, const Vec3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
[[nodiscard]] inline Vec3 operator-(const Vec3& a, const Vec3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
[[nodiscard]] inline Vec3 operator-(const Vec3& a) noexcept {
    return {-a.x, -a.y, -a.z};
}
[[nodiscard]] inline Vec3 operator*(const Vec3& a, double s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
[[nodiscard]] inline Vec3 operator*(double s, const Vec3& a) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
[[nodiscard]] inline Vec3 operator/(const Vec3& a, double s) noexcept {
    return {a.x / s, a.y / s, a.z / s};
}
inline Vec3& operator+=(Vec3& a, const Vec3& b) noexcept {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    return a;
}
inline Vec3& operator-=(Vec3& a, const Vec3& b) noexcept {
    a.x -= b.x;
    a.y -= b.y;
    a.z -= b.z;
    return a;
}
[[nodiscard]] inline double dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] inline Vec3 cross(const Vec3& a, const Vec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline double norm_sq(const Vec3& a) noexcept {
    return dot(a, a);
}
[[nodiscard]] inline double norm(const Vec3& a) noexcept {
    return std::sqrt(norm_sq(a));
}
[[nodiscard]] inline Vec3 normalized(const Vec3& a) noexcept {
    const double n = norm(a);
    if (n <= 1e-15) {
        return {0.0, 0.0, 0.0};
    }
    return a / n;
}

[[nodiscard]] inline double clamp(double v, double lo, double hi) noexcept {
    return v < lo ? lo : (v > hi ? hi : v);
}

// 3x3 row-major matrix
struct Mat3 {
    std::array<double, 9> m{1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0};

    [[nodiscard]] double& at(std::size_t r, std::size_t c) noexcept { return m[r * 3 + c]; }
    [[nodiscard]] double at(std::size_t r, std::size_t c) const noexcept { return m[r * 3 + c]; }

    static Mat3 identity() noexcept { return Mat3{}; }
    static Mat3 diagonal(double d0, double d1, double d2) noexcept {
        return Mat3{{d0, 0.0, 0.0, 0.0, d1, 0.0, 0.0, 0.0, d2}};
    }
};

[[nodiscard]] Vec3 mul(const Mat3& a, const Vec3& v) noexcept;
[[nodiscard]] Mat3 mul(const Mat3& a, const Mat3& b) noexcept;
[[nodiscard]] Mat3 transpose(const Mat3& a) noexcept;
[[nodiscard]] Mat3 inverse(const Mat3& a) noexcept;

// Quaternion operations (Hamilton convention: w + xi + yj + zk)
// Attitude quaternion q maps a vector from body FRD frame to world ENU frame:
//   v_enu = quat_rotate(q, v_frd)
[[nodiscard]] double quat_norm(const Quat& q) noexcept;
[[nodiscard]] Quat quat_normalize(const Quat& q) noexcept;
[[nodiscard]] Quat quat_conjugate(const Quat& q) noexcept;
[[nodiscard]] Quat quat_multiply(const Quat& a, const Quat& b) noexcept;
[[nodiscard]] Vec3 quat_rotate(const Quat& q, const Vec3& v) noexcept;
[[nodiscard]] Vec3 quat_rotate_inv(const Quat& q, const Vec3& v) noexcept;
[[nodiscard]] Mat3 quat_to_mat3(const Quat& q) noexcept;
[[nodiscard]] Quat quat_from_axis_angle(const Vec3& axis, double angle_rad) noexcept;

// Quaternion derivative dq/dt = 0.5 * q * (0, omega_body)
[[nodiscard]] Quat quat_derivative(const Quat& q, const Vec3& omega_body) noexcept;

// Frame conversions (§5.1):
// World frame: ENU (x = east, y = north, z = up)
// Body frame (zero attitude / heading North): FRD (x = forward/north, y = right/east, z = down)
// At heading = 0 rad (facing North, level):
//   body +x (forward) -> world +y (north)
//   body +y (right)   -> world +x (east)
//   body +z (down)    -> world -z (down)
[[nodiscard]] Quat quat_from_heading_pitch_roll_enu(double heading_cw_from_north_rad,
                                                    double pitch_rad, double roll_rad) noexcept;

// Pure ENU <-> NED / level-North FRD conversions (heading = 0, pitch = 0, roll = 0)
[[nodiscard]] inline Vec3 enu_to_ned(const Vec3& enu) noexcept {
    return {enu.y, enu.x, -enu.z};
}
[[nodiscard]] inline Vec3 ned_to_enu(const Vec3& ned) noexcept {
    return {ned.y, ned.x, -ned.z};
}

// Convert meteorological wind ("from" bearing clockwise from North in degrees, speed in m/s)
// to air velocity vector in world ENU frame (the direction the air moves towards).
// Example: wind from North (0 deg) at 5 m/s -> (0, -5, 0) m/s.
// Example: wind from East (90 deg) at 5 m/s -> (-5, 0, 0) m/s.
[[nodiscard]] Vec3 wind_from_deg_to_velocity(double from_deg, double speed_ms) noexcept;

// Inverse: air velocity in world ENU -> meteorological (from_deg in [0, 360), horizontal speed_ms)
[[nodiscard]] std::pair<double, double> wind_velocity_to_from_deg(
    const Vec3& velocity_enu) noexcept;

// Unreal Engine boundary (§5.1): East-South-Up centimetres
// X_ue = 100 * x_east, Y_ue = -100 * y_north, Z_ue = 100 * z_up
[[nodiscard]] inline Vec3 enu_m_to_unreal_cm(const Vec3& enu_m) noexcept {
    return {100.0 * enu_m.x, -100.0 * enu_m.y, 100.0 * enu_m.z};
}
[[nodiscard]] inline Vec3 unreal_cm_to_enu_m(const Vec3& ue_cm) noexcept {
    return {0.01 * ue_cm.x, -0.01 * ue_cm.y, 0.01 * ue_cm.z};
}

}  // namespace windsim
