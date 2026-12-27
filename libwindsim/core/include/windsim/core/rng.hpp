#pragma once

#include <cmath>
#include <cstdint>

namespace windsim {

// Counter-based deterministic RNG stream (task B3, design §6.4).
// Output depends solely on (seed, stream_id, counter) — completely independent
// of sampling order across different streams.
class RngStream {
public:
    RngStream(std::uint64_t seed, std::uint64_t stream_id,
              std::uint64_t initial_counter = 0) noexcept
        : seed_(seed), stream_id_(stream_id), counter_(initial_counter) {}

    [[nodiscard]] std::uint64_t seed() const noexcept { return seed_; }
    [[nodiscard]] std::uint64_t stream_id() const noexcept { return stream_id_; }
    [[nodiscard]] std::uint64_t counter() const noexcept { return counter_; }

    void reset(std::uint64_t counter = 0) noexcept { counter_ = counter; }

    // Pure stateless evaluation at any counter without mutating stream state.
    [[nodiscard]] static std::uint64_t eval_u64(std::uint64_t seed, std::uint64_t stream_id,
                                                std::uint64_t counter) noexcept {
        // Bijective SplitMix64 mixing of three 64-bit keys
        std::uint64_t z = seed + 0x9e3779b97f4a7c15ULL;
        z = mix64(z ^ (stream_id * 0xbf58476d1ce4e5b9ULL + 0x94d049bb133111ebULL));
        z = mix64(z ^ (counter * 0x9e3779b97f4a7c15ULL + 0x517cc1b727220a95ULL));
        return z;
    }

    [[nodiscard]] std::uint64_t next_u64() noexcept {
        return eval_u64(seed_, stream_id_, counter_++);
    }

    // Uniform double in [0, 1) using top 53 bits
    [[nodiscard]] double next_uniform01() noexcept {
        const std::uint64_t bits = next_u64() >> 11;
        return static_cast<double>(bits) * (1.0 / 9007199254740992.0);  // 2^-53
    }

    // Uniform double in [lo, hi)
    [[nodiscard]] double next_uniform(double lo, double hi) noexcept {
        return lo + (hi - lo) * next_uniform01();
    }

    // Standard normal N(0, 1) via Box-Muller (always consumes exactly 2 counters)
    [[nodiscard]] double next_normal() noexcept {
        double u1 = next_uniform01();
        const double u2 = next_uniform01();
        if (u1 < 1e-15) {
            u1 = 1e-15;
        }
        constexpr double kTwoPi = 6.28318530717958647692;
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(kTwoPi * u2);
    }

private:
    static constexpr std::uint64_t mix64(std::uint64_t x) noexcept {
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    }

    std::uint64_t seed_;
    std::uint64_t stream_id_;
    std::uint64_t counter_;
};

}  // namespace windsim
