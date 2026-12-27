#include "windsim/core/hash.hpp"

#include <array>
#include <bit>
#include <cstring>

namespace windsim {

namespace {

constexpr char kHexDigits[] = "0123456789abcdef";

inline std::uint32_t rotr32(std::uint32_t x, unsigned int n) noexcept {
    return (x >> n) | (x << (32U - n));
}

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
    0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
    0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
    0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
    0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
    0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
    0xc67178f2U};

void sha256_transform(std::array<std::uint32_t, 8>& state, const std::uint8_t block[64]) noexcept {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
        const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];

    for (std::size_t i = 0; i < 64; ++i) {
        const std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        const std::uint32_t ch = (e & f) ^ ((~e) & g);
        const std::uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
        const std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

}  // namespace

void StateHasher::write_u8(std::uint8_t v) noexcept {
    hash_ ^= static_cast<std::uint64_t>(v);
    hash_ *= kFnvPrime;
}

void StateHasher::write_u32(std::uint32_t v) noexcept {
    for (int shift = 0; shift < 32; shift += 8) {
        write_u8(static_cast<std::uint8_t>((v >> shift) & 0xFFU));
    }
}

void StateHasher::write_i32(std::int32_t v) noexcept {
    write_u32(std::bit_cast<std::uint32_t>(v));
}

void StateHasher::write_u64(std::uint64_t v) noexcept {
    for (int shift = 0; shift < 64; shift += 8) {
        write_u8(static_cast<std::uint8_t>((v >> shift) & 0xFFULL));
    }
}

void StateHasher::write_i64(std::int64_t v) noexcept {
    write_u64(std::bit_cast<std::uint64_t>(v));
}

void StateHasher::write_f32(float v) noexcept {
    if (v == 0.0f) {
        v = 0.0f;  // Canonicalize -0.0f to +0.0f
    }
    write_u32(std::bit_cast<std::uint32_t>(v));
}

void StateHasher::write_f64(double v) noexcept {
    if (v == 0.0) {
        v = 0.0;  // Canonicalize -0.0 to +0.0
    }
    write_u64(std::bit_cast<std::uint64_t>(v));
}

void StateHasher::write_bytes(const void* data, std::size_t size) noexcept {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < size; ++i) {
        write_u8(bytes[i]);
    }
}

void StateHasher::write_string(std::string_view s) noexcept {
    write_u64(static_cast<std::uint64_t>(s.size()));
    write_bytes(s.data(), s.size());
}

void StateHasher::write_vec2(const Vec2& v) noexcept {
    write_f64(v.x);
    write_f64(v.y);
}

void StateHasher::write_vec3(const Vec3& v) noexcept {
    write_f64(v.x);
    write_f64(v.y);
    write_f64(v.z);
}

void StateHasher::write_quat(const Quat& q) noexcept {
    write_f64(q.w);
    write_f64(q.x);
    write_f64(q.y);
    write_f64(q.z);
}

std::string StateHasher::finish_hex() const {
    std::string out(16, '0');
    for (int i = 0; i < 16; ++i) {
        const int shift = (15 - i) * 4;
        out[static_cast<std::size_t>(i)] = kHexDigits[(hash_ >> shift) & 0xFULL];
    }
    return out;
}

std::string sha256_hex(const void* data, std::size_t size) {
    std::array<std::uint32_t, 8> state = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                          0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};

    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::size_t offset = 0;
    while (size - offset >= 64) {
        sha256_transform(state, bytes + offset);
        offset += 64;
    }

    std::uint8_t tail[128]{};
    const std::size_t rem = size - offset;
    if (rem > 0) {
        std::memcpy(tail, bytes + offset, rem);
    }
    tail[rem] = 0x80U;
    const std::size_t total_blocks = (rem + 9 <= 64) ? 1 : 2;
    const std::size_t len_offset = total_blocks * 64 - 8;
    const std::uint64_t bit_len = static_cast<std::uint64_t>(size) * 8ULL;
    for (int i = 0; i < 8; ++i) {
        tail[len_offset + static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((bit_len >> ((7 - i) * 8)) & 0xFFULL);
    }
    sha256_transform(state, tail);
    if (total_blocks == 2) {
        sha256_transform(state, tail + 64);
    }

    std::string out;
    out.reserve(64);
    for (const std::uint32_t word : state) {
        for (int i = 7; i >= 0; --i) {
            out.push_back(kHexDigits[(word >> (i * 4)) & 0xFU]);
        }
    }
    return out;
}

std::string sha256_hex(std::string_view text) {
    return sha256_hex(text.data(), text.size());
}

}  // namespace windsim
