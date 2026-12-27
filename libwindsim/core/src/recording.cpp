#include "windsim/core/recording.hpp"

#include "windsim/core/json_mini.hpp"

#include <sstream>
#include <stdexcept>

namespace windsim {

namespace {

JsonValue vec3_to_json(const Vec3& v) {
    return JsonValue(JsonValue::Array{v.x, v.y, v.z});
}

Vec3 json_to_vec3(const JsonValue* v) {
    if (v == nullptr || !v->is_array() || v->as_array().size() != 3) {
        return {};
    }
    const auto& a = v->as_array();
    return {a[0].as_number(), a[1].as_number(), a[2].as_number()};
}

JsonValue quat_to_json(const Quat& q) {
    return JsonValue(JsonValue::Array{q.w, q.x, q.y, q.z});
}

Quat json_to_quat(const JsonValue* v) {
    if (v == nullptr || !v->is_array() || v->as_array().size() != 4) {
        return {};
    }
    const auto& a = v->as_array();
    return {a[0].as_number(), a[1].as_number(), a[2].as_number(), a[3].as_number()};
}

std::string u64_to_hex(std::uint64_t val) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 0; i < 16; ++i) {
        out[static_cast<std::size_t>(i)] = kHex[(val >> ((15 - i) * 4)) & 0xFULL];
    }
    return out;
}

std::uint64_t hex_to_u64(std::string_view s) {
    std::uint64_t v = 0;
    for (const char c : s) {
        v <<= 4;
        if (c >= '0' && c <= '9') {
            v |= static_cast<std::uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            v |= static_cast<std::uint64_t>(10 + c - 'a');
        } else if (c >= 'A' && c <= 'F') {
            v |= static_cast<std::uint64_t>(10 + c - 'A');
        } else {
            throw std::runtime_error("Invalid hex digit in state_hash");
        }
    }
    return v;
}

}  // namespace

std::string current_build_id() {
#if defined(_MSC_VER)
    return "msvc-" + std::to_string(_MSC_VER) + "-fp_precise";
#elif defined(__clang__)
    return "clang-" + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
    return "gcc-" + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#else
    return "unknown-compiler";
#endif
}

std::string current_platform() {
#if defined(_WIN32)
    return "windows-x64";
#elif defined(__linux__)
    return "linux-x64";
#elif defined(__APPLE__)
    return "macos";
#else
    return "unknown";
#endif
}

std::string Recording::to_jsonl() const {
    std::ostringstream os;

    JsonValue::Object hdr;
    hdr["record_type"] = "header";
    hdr["format_version"] = header.format_version;
    hdr["build_id"] = header.build_id;
    hdr["platform"] = header.platform;
    hdr["sport_id"] = header.sport_id;
    hdr["module_version"] = JsonValue::Object{
        {"major", header.module_version.major},
        {"minor", header.module_version.minor},
        {"patch", header.module_version.patch},
    };
    hdr["schemas"] = JsonValue::Object{
        {"equipment", header.schemas.equipment},
        {"command", header.schemas.command},
        {"snapshot", header.schemas.snapshot},
    };
    hdr["tick_rate_hz"] = header.tick_rate_hz;
    hdr["integrator"] = header.integrator;
    hdr["seeds"] = JsonValue::Object{
        {"master", u64_to_hex(header.seeds.master_seed)},
        {"wind", u64_to_hex(header.seeds.wind_seed)},
        {"sport", u64_to_hex(header.seeds.sport_seed)},
    };
    hdr["site_id"] = header.site_id;
    hdr["site_manifest_sha256"] = header.site_manifest_sha256;
    hdr["equipment_id"] = header.equipment_id;
    hdr["equipment_sha256"] = header.equipment_sha256;
    hdr["wind_case_id"] = header.wind_case_id;
    hdr["wind_case_sha256"] = header.wind_case_sha256;
    hdr["temperature_offset_k"] = header.temperature_offset_k;
    hdr["initial_position"] = vec3_to_json(header.initial_position);
    hdr["initial_velocity"] = vec3_to_json(header.initial_velocity);
    hdr["initial_attitude"] = quat_to_json(header.initial_attitude);
    hdr["initial_angular_velocity"] = vec3_to_json(header.initial_angular_velocity);
    os << json_stringify(JsonValue(std::move(hdr))) << '\n';

    for (const auto& cmd : commands) {
        JsonValue::Object obj;
        obj["record_type"] = "command";
        obj["tick"] = cmd.tick;
        obj["schema_version"] = cmd.schema_version;
        obj["bytes_hex"] = bytes_to_hex(cmd.bytes.data(), cmd.bytes.size());
        os << json_stringify(JsonValue(std::move(obj))) << '\n';
    }

    for (const auto& cp : checkpoints) {
        JsonValue::Object obj;
        obj["record_type"] = "checkpoint";
        obj["tick"] = cp.tick;
        obj["state_hash"] = u64_to_hex(cp.state_hash);
        os << json_stringify(JsonValue(std::move(obj))) << '\n';
    }

    return os.str();
}

Recording Recording::from_jsonl(std::string_view text) {
    Recording rec;
    bool has_header = false;

    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        start = end + 1;
        if (line.empty()) {
            continue;
        }

        const JsonValue val = json_parse(line);
        const auto* rtype = val.find("record_type");
        if (rtype == nullptr || !rtype->is_string()) {
            throw std::runtime_error("Recording line missing string field 'record_type'");
        }
        const std::string& kind = rtype->as_string();
        if (kind == "header") {
            if (has_header) {
                throw std::runtime_error("Duplicate header record in JSONL recording");
            }
            has_header = true;
            if (const auto* f = val.find("format_version")) {
                rec.header.format_version = static_cast<std::uint32_t>(f->as_u64());
            }
            if (const auto* f = val.find("build_id"); f && f->is_string()) {
                rec.header.build_id = f->as_string();
            }
            if (const auto* f = val.find("platform"); f && f->is_string()) {
                rec.header.platform = f->as_string();
            }
            if (const auto* f = val.find("sport_id"); f && f->is_string()) {
                rec.header.sport_id = f->as_string();
            }
            if (const auto* mv = val.find("module_version"); mv && mv->is_object()) {
                if (const auto* x = mv->find("major")) {
                    rec.header.module_version.major = static_cast<std::uint32_t>(x->as_u64());
                }
                if (const auto* x = mv->find("minor")) {
                    rec.header.module_version.minor = static_cast<std::uint32_t>(x->as_u64());
                }
                if (const auto* x = mv->find("patch")) {
                    rec.header.module_version.patch = static_cast<std::uint32_t>(x->as_u64());
                }
            }
            if (const auto* sc = val.find("schemas"); sc && sc->is_object()) {
                if (const auto* x = sc->find("equipment")) {
                    rec.header.schemas.equipment = static_cast<std::uint32_t>(x->as_u64());
                }
                if (const auto* x = sc->find("command")) {
                    rec.header.schemas.command = static_cast<std::uint32_t>(x->as_u64());
                }
                if (const auto* x = sc->find("snapshot")) {
                    rec.header.schemas.snapshot = static_cast<std::uint32_t>(x->as_u64());
                }
            }
            if (const auto* f = val.find("tick_rate_hz")) {
                rec.header.tick_rate_hz = static_cast<std::uint32_t>(f->as_u64(1000));
            }
            if (const auto* f = val.find("integrator"); f && f->is_string()) {
                rec.header.integrator = f->as_string();
            }
            if (const auto* sd = val.find("seeds"); sd && sd->is_object()) {
                if (const auto* x = sd->find("master"); x && x->is_string()) {
                    rec.header.seeds.master_seed = hex_to_u64(x->as_string());
                }
                if (const auto* x = sd->find("wind"); x && x->is_string()) {
                    rec.header.seeds.wind_seed = hex_to_u64(x->as_string());
                }
                if (const auto* x = sd->find("sport"); x && x->is_string()) {
                    rec.header.seeds.sport_seed = hex_to_u64(x->as_string());
                }
            }
            if (const auto* f = val.find("site_id"); f && f->is_string()) {
                rec.header.site_id = f->as_string();
            }
            if (const auto* f = val.find("site_manifest_sha256"); f && f->is_string()) {
                rec.header.site_manifest_sha256 = f->as_string();
            }
            if (const auto* f = val.find("equipment_id"); f && f->is_string()) {
                rec.header.equipment_id = f->as_string();
            }
            if (const auto* f = val.find("equipment_sha256"); f && f->is_string()) {
                rec.header.equipment_sha256 = f->as_string();
            }
            if (const auto* f = val.find("wind_case_id"); f && f->is_string()) {
                rec.header.wind_case_id = f->as_string();
            }
            if (const auto* f = val.find("wind_case_sha256"); f && f->is_string()) {
                rec.header.wind_case_sha256 = f->as_string();
            }
            if (const auto* f = val.find("temperature_offset_k")) {
                rec.header.temperature_offset_k = f->as_number();
            }
            rec.header.initial_position = json_to_vec3(val.find("initial_position"));
            rec.header.initial_velocity = json_to_vec3(val.find("initial_velocity"));
            rec.header.initial_attitude = json_to_quat(val.find("initial_attitude"));
            rec.header.initial_angular_velocity =
                json_to_vec3(val.find("initial_angular_velocity"));
        } else if (kind == "command") {
            CommandRecord cmd;
            if (const auto* f = val.find("tick")) {
                cmd.tick = f->as_u64();
            }
            if (const auto* f = val.find("schema_version")) {
                cmd.schema_version = static_cast<std::uint32_t>(f->as_u64());
            }
            if (const auto* f = val.find("bytes_hex"); f && f->is_string()) {
                cmd.bytes = hex_to_bytes(f->as_string());
            }
            rec.commands.push_back(std::move(cmd));
        } else if (kind == "checkpoint") {
            HashCheckpoint cp;
            if (const auto* f = val.find("tick")) {
                cp.tick = f->as_u64();
            }
            if (const auto* f = val.find("state_hash"); f && f->is_string()) {
                cp.state_hash = hex_to_u64(f->as_string());
            }
            rec.checkpoints.push_back(cp);
        }
    }

    if (!has_header) {
        throw std::runtime_error("Recording is missing header record");
    }
    return rec;
}

ReplayCompatibilityResult validate_recording_compatibility(const RecordingHeader& recorded,
                                                           const SportDescriptor& active_sport,
                                                           const Scenario& active_scenario) {
    ReplayCompatibilityResult res;

    if (recorded.format_version != kRecordingFormatVersion) {
        res.compatible = false;
        res.error_message = "format_version mismatch: expected " +
                            std::to_string(kRecordingFormatVersion) + ", found " +
                            std::to_string(recorded.format_version);
        return res;
    }

    if (recorded.sport_id != active_sport.sport_id) {
        res.compatible = false;
        res.error_message = "sport_id mismatch: expected '" + std::string(active_sport.sport_id) +
                            "', found '" + recorded.sport_id + "'";
        return res;
    }

    if (recorded.module_version.major != active_sport.module_version.major) {
        res.compatible = false;
        res.error_message = "module_version.major mismatch: expected " +
                            std::to_string(active_sport.module_version.major) + ", found " +
                            std::to_string(recorded.module_version.major);
        return res;
    }

    if (recorded.schemas.equipment != active_sport.schemas.equipment) {
        res.compatible = false;
        res.error_message = "schemas.equipment mismatch: expected " +
                            std::to_string(active_sport.schemas.equipment) + ", found " +
                            std::to_string(recorded.schemas.equipment);
        return res;
    }

    if (recorded.schemas.command != active_sport.schemas.command) {
        res.compatible = false;
        res.error_message = "schemas.command mismatch: expected " +
                            std::to_string(active_sport.schemas.command) + ", found " +
                            std::to_string(recorded.schemas.command);
        return res;
    }

    if (recorded.schemas.snapshot != active_sport.schemas.snapshot) {
        res.compatible = false;
        res.error_message = "schemas.snapshot mismatch: expected " +
                            std::to_string(active_sport.schemas.snapshot) + ", found " +
                            std::to_string(recorded.schemas.snapshot);
        return res;
    }

    if (!recorded.site_manifest_sha256.empty() && !active_scenario.site_manifest_sha256.empty() &&
        recorded.site_manifest_sha256 != active_scenario.site_manifest_sha256) {
        res.compatible = false;
        res.error_message = "site_manifest_sha256 mismatch: expected '" +
                            active_scenario.site_manifest_sha256 + "', found '" +
                            recorded.site_manifest_sha256 + "'";
        return res;
    }

    if (!recorded.equipment_sha256.empty() && !active_scenario.equipment_sha256.empty() &&
        recorded.equipment_sha256 != active_scenario.equipment_sha256) {
        res.compatible = false;
        res.error_message = "equipment_sha256 mismatch: expected '" +
                            active_scenario.equipment_sha256 + "', found '" +
                            recorded.equipment_sha256 + "'";
        return res;
    }

    if (recorded.build_id != current_build_id() || recorded.platform != current_platform()) {
        res.build_mismatch_warning = true;
        res.warning_message = "Build/platform differs (recorded: " + recorded.build_id + "/" +
                              recorded.platform + ", current: " + current_build_id() + "/" +
                              current_platform() + "); state hash comparison is informative only.";
    }

    return res;
}

}  // namespace windsim
