#include "windsim/core/math.hpp"

#include <cmath>

namespace windsim {

Vec3 mul(const Mat3& a, const Vec3& v) noexcept {
    return {
        a.at(0, 0) * v.x + a.at(0, 1) * v.y + a.at(0, 2) * v.z,
        a.at(1, 0) * v.x + a.at(1, 1) * v.y + a.at(1, 2) * v.z,
        a.at(2, 0) * v.x + a.at(2, 1) * v.y + a.at(2, 2) * v.z,
    };
}

Mat3 mul(const Mat3& a, const Mat3& b) noexcept {
    Mat3 out{};
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            out.at(r, c) =
                a.at(r, 0) * b.at(0, c) + a.at(r, 1) * b.at(1, c) + a.at(r, 2) * b.at(2, c);
        }
    }
    return out;
}

Mat3 transpose(const Mat3& a) noexcept {
    Mat3 out{};
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            out.at(r, c) = a.at(c, r);
        }
    }
    return out;
}

Mat3 inverse(const Mat3& a) noexcept {
    const double c00 = a.at(1, 1) * a.at(2, 2) - a.at(1, 2) * a.at(2, 1);
    const double c01 = -(a.at(1, 0) * a.at(2, 2) - a.at(1, 2) * a.at(2, 0));
    const double c02 = a.at(1, 0) * a.at(2, 1) - a.at(1, 1) * a.at(2, 0);

    const double det = a.at(0, 0) * c00 + a.at(0, 1) * c01 + a.at(0, 2) * c02;
    if (std::abs(det) <= 1e-18) {
        return Mat3::identity();
    }
    const double inv_det = 1.0 / det;

    Mat3 inv{};
    inv.at(0, 0) = c00 * inv_det;
    inv.at(0, 1) = (a.at(0, 2) * a.at(2, 1) - a.at(0, 1) * a.at(2, 2)) * inv_det;
    inv.at(0, 2) = (a.at(0, 1) * a.at(1, 2) - a.at(0, 2) * a.at(1, 1)) * inv_det;

    inv.at(1, 0) = c01 * inv_det;
    inv.at(1, 1) = (a.at(0, 0) * a.at(2, 2) - a.at(0, 2) * a.at(2, 0)) * inv_det;
    inv.at(1, 2) = (a.at(0, 2) * a.at(1, 0) - a.at(0, 0) * a.at(1, 2)) * inv_det;

    inv.at(2, 0) = c02 * inv_det;
    inv.at(2, 1) = (a.at(0, 1) * a.at(2, 0) - a.at(0, 0) * a.at(2, 1)) * inv_det;
    inv.at(2, 2) = (a.at(0, 0) * a.at(1, 1) - a.at(0, 1) * a.at(1, 0)) * inv_det;
    return inv;
}

double quat_norm(const Quat& q) noexcept {
    return std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
}

Quat quat_normalize(const Quat& q) noexcept {
    const double n = quat_norm(q);
    if (n <= 1e-15) {
        return {1.0, 0.0, 0.0, 0.0};
    }
    const double inv = 1.0 / n;
    return {q.w * inv, q.x * inv, q.y * inv, q.z * inv};
}

Quat quat_conjugate(const Quat& q) noexcept {
    return {q.w, -q.x, -q.y, -q.z};
}

Quat quat_multiply(const Quat& a, const Quat& b) noexcept {
    return {
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
    };
}

Vec3 quat_rotate(const Quat& q, const Vec3& v) noexcept {
    const Vec3 qv{q.x, q.y, q.z};
    const Vec3 t = 2.0 * cross(qv, v);
    return v + q.w * t + cross(qv, t);
}

Vec3 quat_rotate_inv(const Quat& q, const Vec3& v) noexcept {
    return quat_rotate(quat_conjugate(q), v);
}

Mat3 quat_to_mat3(const Quat& q) noexcept {
    const Quat u = quat_normalize(q);
    const double xx = u.x * u.x;
    const double yy = u.y * u.y;
    const double zz = u.z * u.z;
    const double xy = u.x * u.y;
    const double xz = u.x * u.z;
    const double yz = u.y * u.z;
    const double wx = u.w * u.x;
    const double wy = u.w * u.y;
    const double wz = u.w * u.z;

    Mat3 m{};
    m.at(0, 0) = 1.0 - 2.0 * (yy + zz);
    m.at(0, 1) = 2.0 * (xy - wz);
    m.at(0, 2) = 2.0 * (xz + wy);

    m.at(1, 0) = 2.0 * (xy + wz);
    m.at(1, 1) = 1.0 - 2.0 * (xx + zz);
    m.at(1, 2) = 2.0 * (yz - wx);

    m.at(2, 0) = 2.0 * (xz - wy);
    m.at(2, 1) = 2.0 * (yz + wx);
    m.at(2, 2) = 1.0 - 2.0 * (xx + yy);
    return m;
}

Quat quat_from_axis_angle(const Vec3& axis, double angle_rad) noexcept {
    const Vec3 u = normalized(axis);
    const double half = 0.5 * angle_rad;
    const double s = std::sin(half);
    return quat_normalize({std::cos(half), u.x * s, u.y * s, u.z * s});
}

Quat quat_derivative(const Quat& q, const Vec3& omega_body) noexcept {
    const Quat omega_q{0.0, omega_body.x, omega_body.y, omega_body.z};
    const Quat dq = quat_multiply(q, omega_q);
    return {0.5 * dq.w, 0.5 * dq.x, 0.5 * dq.y, 0.5 * dq.z};
}

Quat quat_from_heading_pitch_roll_enu(double heading_cw_from_north_rad, double pitch_rad,
                                      double roll_rad) noexcept {
    // Base rotation mapping level-North FRD -> ENU: 180 deg about (1/sqrt(2), 1/sqrt(2), 0)
    constexpr double kInvSqrt2 = 0.70710678118654752440;
    const Quat q_frd_to_enu{0.0, kInvSqrt2, kInvSqrt2, 0.0};
    const Quat q_yaw = quat_from_axis_angle({0.0, 0.0, 1.0}, heading_cw_from_north_rad);
    const Quat q_pitch = quat_from_axis_angle({0.0, 1.0, 0.0}, pitch_rad);
    const Quat q_roll = quat_from_axis_angle({1.0, 0.0, 0.0}, roll_rad);
    return quat_normalize(
        quat_multiply(q_frd_to_enu, quat_multiply(q_yaw, quat_multiply(q_pitch, q_roll))));
}

Vec3 wind_from_deg_to_velocity(double from_deg, double speed_ms) noexcept {
    const double rad = from_deg * kDegToRad;
    return {-speed_ms * std::sin(rad), -speed_ms * std::cos(rad), 0.0};
}

std::pair<double, double> wind_velocity_to_from_deg(const Vec3& velocity_enu) noexcept {
    const double speed =
        std::sqrt(velocity_enu.x * velocity_enu.x + velocity_enu.y * velocity_enu.y);
    if (speed <= 1e-15) {
        return {0.0, 0.0};
    }
    double deg = std::atan2(-velocity_enu.x, -velocity_enu.y) * kRadToDeg;
    if (deg < 0.0) {
        deg += 360.0;
    }
    if (deg >= 360.0) {
        deg -= 360.0;
    }
    return {deg, speed};
}

}  // namespace windsim
