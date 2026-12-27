#pragma once

#include "windsim/core/sport.hpp"
#include "windsim/core/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace windsim {

inline constexpr std::uint32_t kRecordingFormatVersion = 0;
inline constexpr Tick kDefaultCheckpointInterval = 1000;

struct RecordingHeader {
    std::uint32_t format_version = kRecordingFormatVersion;
    std::string build_id;
    std::string platform;
    std::string sport_id;
    SemVer module_version{};
    SchemaVersions schemas{};
    std::uint32_t tick_rate_hz = 1000;
    std::string integrator = "rk4";
    SeedSet seeds{};
    std::string site_id;
    std::string site_manifest_sha256;
    std::string equipment_id;
    std::string equipment_sha256;
    std::string wind_case_id;
    std::string wind_case_sha256;
    double temperature_offset_k = 0.0;
    Vec3 initial_position{};
    Vec3 initial_velocity{};
    Quat initial_attitude{};
    Vec3 initial_angular_velocity{};
};

struct CommandRecord {
    Tick tick = 0;
    std::uint32_t schema_version = 0;
    std::vector<std::uint8_t> bytes;
};

struct HashCheckpoint {
    Tick tick = 0;
    std::uint64_t state_hash = 0;
};

struct Recording {
    RecordingHeader header{};
    std::vector<CommandRecord> commands;
    std::vector<HashCheckpoint> checkpoints;

    [[nodiscard]] std::string to_jsonl() const;
    [[nodiscard]] static Recording from_jsonl(std::string_view text);
};

struct ReplayCompatibilityResult {
    bool compatible = true;
    bool build_mismatch_warning = false;
    std::string error_message;
    std::string warning_message;
};

// Returns compile-time build identifier and platform string for recording headers.
[[nodiscard]] std::string current_build_id();
[[nodiscard]] std::string current_platform();

// Validates a recording header against an active sport descriptor and scenario (§5.3, task B6).
// Rejects mismatched format version, sport ID, module major version, schema versions,
// site manifest hash, or equipment hash with a clear message naming field, expected, and found.
// Build ID / platform differences produce a warning (informative hash comparison).
[[nodiscard]] ReplayCompatibilityResult validate_recording_compatibility(
    const RecordingHeader& recorded, const SportDescriptor& active_sport,
    const Scenario& active_scenario);

}  // namespace windsim
