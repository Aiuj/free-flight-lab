#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace windsim {

using Tick = std::uint64_t;
using SimTime = double;
using LayerId = std::string_view;
using StartMode = std::string_view;

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Quat {
    double w = 1.0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct SemVer {
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;

    [[nodiscard]] bool operator==(const SemVer& other) const = default;
    [[nodiscard]] std::string to_string() const {
        return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
    }
};

struct SchemaVersions {
    std::uint32_t equipment = 0;
    std::uint32_t command = 0;
    std::uint32_t snapshot = 0;

    [[nodiscard]] bool operator==(const SchemaVersions& other) const = default;
};

struct ValidationResult {
    bool ok = true;
    std::string message;
    std::vector<std::string> missing_layers;

    static ValidationResult success() { return ValidationResult{true, {}, {}}; }
    static ValidationResult failure(std::string msg, std::vector<std::string> missing = {}) {
        return ValidationResult{false, std::move(msg), std::move(missing)};
    }
};

struct SeedSet {
    std::uint64_t master_seed = 0;
    std::uint64_t wind_seed = 0;
    std::uint64_t sport_seed = 0;
};

struct CommandView {
    std::string_view sport_id;
    std::uint32_t schema_version = 0;
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;

    [[nodiscard]] bool empty() const noexcept { return data == nullptr || size == 0; }
};

struct Event {
    Tick tick = 0;
    SimTime time_s = 0.0;
    std::string type;
    std::string message;
    Vec3 position{};
    double value = 0.0;
};

class EventSink {
public:
    virtual ~EventSink() = default;
    virtual void emit(Event event) = 0;
};

class VectorEventSink final : public EventSink {
public:
    void emit(Event event) override { events_.push_back(std::move(event)); }
    [[nodiscard]] const std::vector<Event>& events() const noexcept { return events_; }
    std::vector<Event> drain() {
        std::vector<Event> out;
        out.swap(events_);
        return out;
    }
    void clear() noexcept { events_.clear(); }

private:
    std::vector<Event> events_;
};

struct SnapshotCommon {
    Tick tick = 0;
    SimTime time_s = 0.0;
    Vec3 position{};
    Quat attitude{};
    Vec3 velocity{};
    Vec3 angular_velocity{};
};

struct Snapshot {
    SnapshotCommon common{};
    std::string sport_id;
    std::uint32_t payload_schema_version = 0;
    std::vector<std::uint8_t> payload;
};

class SnapshotWriter {
public:
    explicit SnapshotWriter(Snapshot& target) : target_(target) {}

    void set_common(const SnapshotCommon& common) { target_.common = common; }
    void set_payload(std::string sport_id, std::uint32_t schema_version,
                     std::vector<std::uint8_t> bytes) {
        target_.sport_id = std::move(sport_id);
        target_.payload_schema_version = schema_version;
        target_.payload = std::move(bytes);
    }

private:
    Snapshot& target_;
};

struct Scenario {
    std::string sport_id;
    std::string start_mode = "airborne";
    std::uint32_t tick_rate_hz = 1000;
    std::string integrator = "rk4";
    SeedSet seeds{};

    // Site and equipment identifiers + hashes
    std::string site_id;
    std::string site_manifest_sha256;
    std::string equipment_id;
    std::string equipment_sha256;
    std::string equipment_json;  // Raw JSON text for sport to parse
    std::string wind_case_id;
    std::string wind_case_sha256;
    double temperature_offset_k = 0.0;

    // Common initial kinematics in world ENU frame
    Vec3 initial_position{};
    Vec3 initial_velocity{};
    Quat initial_attitude{};
    Vec3 initial_angular_velocity{};

    // Sport-specific key-value parameters (ordered map for determinism)
    std::map<std::string, double> numeric_params;
    std::map<std::string, std::string> string_params;
};

}  // namespace windsim
