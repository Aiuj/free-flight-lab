#pragma once

#include "windsim/core/types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace windsim {

// Canonical little-endian 64-bit FNV-1a state hasher (§5.3, task B6).
class StateHasher {
public:
    static constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
    static constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

    StateHasher() noexcept = default;

    void reset() noexcept { hash_ = kFnvOffsetBasis; }

    void write_u8(std::uint8_t v) noexcept;
    void write_bool(bool v) noexcept { write_u8(v ? 1U : 0U); }
    void write_u32(std::uint32_t v) noexcept;
    void write_i32(std::int32_t v) noexcept;
    void write_u64(std::uint64_t v) noexcept;
    void write_i64(std::int64_t v) noexcept;
    void write_f32(float v) noexcept;
    void write_f64(double v) noexcept;
    void write_bytes(const void* data, std::size_t size) noexcept;
    void write_string(std::string_view s) noexcept;
    void write_vec2(const Vec2& v) noexcept;
    void write_vec3(const Vec3& v) noexcept;
    void write_quat(const Quat& q) noexcept;

    [[nodiscard]] std::uint64_t finish() const noexcept { return hash_; }
    [[nodiscard]] std::string finish_hex() const;

private:
    std::uint64_t hash_ = kFnvOffsetBasis;
};

// Self-contained SHA-256 helper returning lowercase 64-char hex string.
[[nodiscard]] std::string sha256_hex(const void* data, std::size_t size);
[[nodiscard]] std::string sha256_hex(std::string_view text);

}  // namespace windsim
