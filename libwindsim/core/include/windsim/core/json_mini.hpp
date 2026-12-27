#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace windsim {

// Minimal self-contained JSON DOM (UTF-8, invariant locale, ordered object keys).
// Zero third-party dependencies so libwindsim compiles immediately out of the box.
struct JsonValue {
    using Object = std::map<std::string, JsonValue>;
    using Array = std::vector<JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Storage data = nullptr;

    JsonValue() = default;
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool b) : data(b) {}
    JsonValue(double n) : data(n) {}
    JsonValue(int n) : data(static_cast<double>(n)) {}
    JsonValue(std::int64_t n) : data(static_cast<double>(n)) {}
    JsonValue(std::uint64_t n) : data(static_cast<double>(n)) {}
    JsonValue(std::uint32_t n) : data(static_cast<double>(n)) {}
    JsonValue(std::string s) : data(std::move(s)) {}
    JsonValue(const char* s) : data(std::string(s)) {}
    JsonValue(Array a) : data(std::move(a)) {}
    JsonValue(Object o) : data(std::move(o)) {}

    [[nodiscard]] bool is_null() const noexcept {
        return std::holds_alternative<std::nullptr_t>(data);
    }
    [[nodiscard]] bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }
    [[nodiscard]] bool is_number() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool is_string() const noexcept {
        return std::holds_alternative<std::string>(data);
    }
    [[nodiscard]] bool is_array() const noexcept { return std::holds_alternative<Array>(data); }
    [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<Object>(data); }

    [[nodiscard]] bool as_bool(bool fallback = false) const noexcept {
        return is_bool() ? std::get<bool>(data) : fallback;
    }
    [[nodiscard]] double as_number(double fallback = 0.0) const noexcept {
        return is_number() ? std::get<double>(data) : fallback;
    }
    [[nodiscard]] std::int64_t as_i64(std::int64_t fallback = 0) const noexcept {
        return is_number() ? static_cast<std::int64_t>(std::get<double>(data)) : fallback;
    }
    [[nodiscard]] std::uint64_t as_u64(std::uint64_t fallback = 0) const noexcept {
        return is_number() ? static_cast<std::uint64_t>(std::get<double>(data)) : fallback;
    }
    [[nodiscard]] const std::string& as_string() const;
    [[nodiscard]] const Array& as_array() const;
    [[nodiscard]] const Object& as_object() const;

    [[nodiscard]] bool contains(const std::string& key) const;
    [[nodiscard]] const JsonValue* find(const std::string& key) const;
};

// Parse UTF-8 JSON text with invariant decimal point. Throws std::runtime_error on syntax error.
[[nodiscard]] JsonValue json_parse(std::string_view text);

// Serialize to compact single-line UTF-8 JSON (suitable for JSONL) with invariant decimal point.
[[nodiscard]] std::string json_stringify(const JsonValue& value);

// Encode/decode raw bytes as lowercase hex for deterministic JSONL command transport.
[[nodiscard]] std::string bytes_to_hex(const std::uint8_t* data, std::size_t size);
[[nodiscard]] std::vector<std::uint8_t> hex_to_bytes(std::string_view hex);

}  // namespace windsim
