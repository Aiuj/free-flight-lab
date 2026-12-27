#pragma once

#include "windsim/core/types.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace windsim {

// Fixed-tick simulation clock (§5.1, task B2).
// Simulation time is ALWAYS computed as t = static_cast<double>(tick) * dt_s,
// never by accumulating floating-point dt.
class FixedClock {
public:
    explicit FixedClock(std::uint32_t tick_rate_hz) : tick_rate_hz_(tick_rate_hz) {
        if (tick_rate_hz_ == 0) {
            throw std::invalid_argument("tick_rate_hz must be positive");
        }
        dt_s_ = 1.0 / static_cast<double>(tick_rate_hz_);
    }

    [[nodiscard]] std::uint32_t tick_rate_hz() const noexcept { return tick_rate_hz_; }
    [[nodiscard]] double dt_s() const noexcept { return dt_s_; }

    [[nodiscard]] SimTime time_s(Tick tick) const noexcept {
        return static_cast<double>(tick) * dt_s_;
    }

    // Maps a control timed at t_s to the first tick k such that k * dt >= t_s (task B2).
    // Uses exact rate multiplication with a small epsilon guard for exact integer multiples
    // (e.g. t_s = 0.3 at 1000 Hz -> tick 300, not 301 due to binary float representation).
    [[nodiscard]] Tick tick_for_time(SimTime t_s) const noexcept {
        if (t_s <= 0.0) {
            return 0;
        }
        const double exact_ticks = t_s * static_cast<double>(tick_rate_hz_);
        const double nearest = std::round(exact_ticks);
        if (std::abs(exact_ticks - nearest) <= 1e-9 * std::max(1.0, nearest)) {
            return static_cast<Tick>(nearest);
        }
        Tick k = static_cast<Tick>(std::ceil(exact_ticks));
        while (k > 0 && time_s(k - 1) >= t_s) {
            --k;
        }
        while (time_s(k) < t_s) {
            ++k;
        }
        return k;
    }

private:
    std::uint32_t tick_rate_hz_;
    double dt_s_;
};

}  // namespace windsim
