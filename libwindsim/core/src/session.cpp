#include "windsim/core/session.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace windsim {

Session::Session(std::unique_ptr<Sport> sport, const WorldQuery& world, Scenario scenario,
                 bool enable_recording, Tick checkpoint_interval)
    : sport_(std::move(sport)),
      world_(world),
      scenario_(std::move(scenario)),
      clock_(scenario_.tick_rate_hz),
      recording_enabled_(enable_recording),
      checkpoint_interval_(checkpoint_interval) {
    if (!sport_) {
        throw std::invalid_argument("Session requires a non-null Sport");
    }
    const ValidationResult val = sport_->validate(scenario_, world_.capabilities());
    if (!val.ok) {
        throw std::runtime_error("Scenario validation failed: " + val.message);
    }
    sport_->create(scenario_, world_, scenario_.seeds);

    const SportDescriptor& desc = sport_->describe();
    recording_.header.format_version = kRecordingFormatVersion;
    recording_.header.build_id = current_build_id();
    recording_.header.platform = current_platform();
    recording_.header.sport_id = std::string(desc.sport_id);
    recording_.header.module_version = desc.module_version;
    recording_.header.schemas = desc.schemas;
    recording_.header.tick_rate_hz = scenario_.tick_rate_hz;
    recording_.header.integrator = scenario_.integrator;
    recording_.header.seeds = scenario_.seeds;
    recording_.header.site_id = scenario_.site_id;
    recording_.header.site_manifest_sha256 = scenario_.site_manifest_sha256;
    recording_.header.equipment_id = scenario_.equipment_id;
    recording_.header.equipment_sha256 = scenario_.equipment_sha256;
    recording_.header.wind_case_id = scenario_.wind_case_id;
    recording_.header.wind_case_sha256 = scenario_.wind_case_sha256;
    recording_.header.temperature_offset_k = scenario_.temperature_offset_k;
    recording_.header.initial_position = scenario_.initial_position;
    recording_.header.initial_velocity = scenario_.initial_velocity;
    recording_.header.initial_attitude = scenario_.initial_attitude;
    recording_.header.initial_angular_velocity = scenario_.initial_angular_velocity;
}

void Session::reset() {
    sport_->reset();
    tick_ = 0;
    event_sink_.clear();
    recording_.commands.clear();
    recording_.checkpoints.clear();
    has_last_command_ = false;
    last_command_schema_ = 0;
    last_command_bytes_.clear();
}

void Session::step(std::uint64_t num_ticks, CommandView cmd) {
    for (std::uint64_t i = 0; i < num_ticks; ++i) {
        step_one(cmd);
    }
}

void Session::step_one(CommandView cmd) {
    const SportDescriptor& desc = sport_->describe();
    if (!cmd.sport_id.empty() && cmd.sport_id != desc.sport_id) {
        throw std::runtime_error("Command sport_id mismatch: expected '" +
                                 std::string(desc.sport_id) + "', found '" +
                                 std::string(cmd.sport_id) + "'");
    }
    if (cmd.size > 0 && cmd.schema_version != desc.schemas.command) {
        throw std::runtime_error("Command schema_version mismatch: expected " +
                                 std::to_string(desc.schemas.command) + ", found " +
                                 std::to_string(cmd.schema_version));
    }

    if (recording_enabled_) {
        const std::uint32_t effective_schema =
            (cmd.size > 0) ? cmd.schema_version : desc.schemas.command;
        const bool same_as_last =
            has_last_command_ && last_command_schema_ == effective_schema &&
            last_command_bytes_.size() == cmd.size &&
            (cmd.size == 0 || std::memcmp(last_command_bytes_.data(), cmd.data, cmd.size) == 0);
        if (!same_as_last) {
            CommandRecord rec;
            rec.tick = tick_;
            rec.schema_version = effective_schema;
            if (cmd.size > 0 && cmd.data != nullptr) {
                rec.bytes.assign(cmd.data, cmd.data + cmd.size);
            }
            recording_.commands.push_back(rec);
            has_last_command_ = true;
            last_command_schema_ = effective_schema;
            last_command_bytes_ = rec.bytes;
        }
    }

    sport_->step(tick_, cmd, world_, event_sink_);
    ++tick_;

    if (recording_enabled_ && checkpoint_interval_ > 0 && (tick_ % checkpoint_interval_) == 0) {
        record_checkpoint(tick_, state_hash());
    }
}

Snapshot Session::snapshot() const {
    Snapshot snap;
    SnapshotWriter writer(snap);
    sport_->snapshot(writer);
    snap.common.tick = tick_;
    snap.common.time_s = clock_.time_s(tick_);
    return snap;
}

std::uint64_t Session::state_hash() const {
    StateHasher hasher;
    hasher.write_u64(tick_);
    sport_->hash_state(hasher);
    return hasher.finish();
}

std::vector<Event> Session::poll_events() {
    return event_sink_.drain();
}

void Session::set_wind_case(std::string id, std::string sha256) {
    scenario_.wind_case_id = std::move(id);
    scenario_.wind_case_sha256 = std::move(sha256);
    recording_.header.wind_case_id = scenario_.wind_case_id;
    recording_.header.wind_case_sha256 = scenario_.wind_case_sha256;
}

void Session::record_checkpoint(Tick tick, std::uint64_t hash) {
    if (!recording_.checkpoints.empty() && recording_.checkpoints.back().tick == tick) {
        recording_.checkpoints.back().state_hash = hash;
        return;
    }
    recording_.checkpoints.push_back(HashCheckpoint{tick, hash});
}

Recording Session::finalize_recording() const {
    Recording out = recording_;
    const std::uint64_t final_hash = state_hash();
    if (out.checkpoints.empty() || out.checkpoints.back().tick != tick_) {
        out.checkpoints.push_back(HashCheckpoint{tick_, final_hash});
    }
    return out;
}

ReplayResult Session::replay(const Recording& recording) {
    ReplayResult result;
    const SportDescriptor& desc = sport_->describe();

    const ReplayCompatibilityResult compat =
        validate_recording_compatibility(recording.header, desc, scenario_);
    if (!compat.compatible) {
        result.ok = false;
        result.message = compat.error_message;
        return result;
    }
    result.build_mismatch_warning = compat.build_mismatch_warning;

    if (recording.header.tick_rate_hz != scenario_.tick_rate_hz) {
        result.ok = false;
        result.message = "tick_rate_hz mismatch: expected " +
                         std::to_string(scenario_.tick_rate_hz) + ", found " +
                         std::to_string(recording.header.tick_rate_hz);
        return result;
    }

    for (const auto& cmd : recording.commands) {
        if (cmd.schema_version != desc.schemas.command) {
            result.ok = false;
            result.message = "command record schema_version mismatch at tick " +
                             std::to_string(cmd.tick) + ": expected " +
                             std::to_string(desc.schemas.command) + ", found " +
                             std::to_string(cmd.schema_version);
            return result;
        }
    }

    const bool prev_recording_enabled = recording_enabled_;
    recording_enabled_ = false;
    reset();

    Tick target_tick = 0;
    if (!recording.checkpoints.empty()) {
        target_tick = std::max(target_tick, recording.checkpoints.back().tick);
    }
    if (!recording.commands.empty()) {
        target_tick = std::max(target_tick, recording.commands.back().tick + 1);
    }

    std::size_t cmd_idx = 0;
    std::size_t cp_idx = 0;
    std::vector<std::uint8_t> active_cmd_bytes;
    std::uint32_t active_cmd_schema = desc.schemas.command;

    // Check tick 0 checkpoint if present
    while (cp_idx < recording.checkpoints.size() && recording.checkpoints[cp_idx].tick == 0) {
        const std::uint64_t actual = state_hash();
        ++result.checkpoints_checked;
        if (actual == recording.checkpoints[cp_idx].state_hash) {
            ++result.checkpoints_matched;
        } else if (!result.build_mismatch_warning) {
            result.ok = false;
            result.message = "State hash mismatch at tick 0";
            recording_enabled_ = prev_recording_enabled;
            return result;
        }
        ++cp_idx;
    }

    while (tick_ < target_tick) {
        while (cmd_idx < recording.commands.size() && recording.commands[cmd_idx].tick == tick_) {
            active_cmd_bytes = recording.commands[cmd_idx].bytes;
            active_cmd_schema = recording.commands[cmd_idx].schema_version;
            ++cmd_idx;
        }

        CommandView cmd;
        cmd.sport_id = desc.sport_id;
        cmd.schema_version = active_cmd_schema;
        cmd.data = active_cmd_bytes.empty() ? nullptr : active_cmd_bytes.data();
        cmd.size = active_cmd_bytes.size();

        step_one(cmd);

        while (cp_idx < recording.checkpoints.size() &&
               recording.checkpoints[cp_idx].tick == tick_) {
            const std::uint64_t actual = state_hash();
            ++result.checkpoints_checked;
            if (actual == recording.checkpoints[cp_idx].state_hash) {
                ++result.checkpoints_matched;
            } else if (!result.build_mismatch_warning) {
                result.ok = false;
                result.message = "State hash mismatch at tick " + std::to_string(tick_);
                recording_enabled_ = prev_recording_enabled;
                return result;
            }
            ++cp_idx;
        }
    }

    recording_enabled_ = prev_recording_enabled;
    result.message = compat.build_mismatch_warning ? compat.warning_message : "Replay verified";
    return result;
}

std::uint64_t HostScheduler::advance_frame(Session& session, double frame_dt_s, CommandView cmd) {
    ++stats_.frames_processed;
    if (frame_dt_s > 0.0) {
        accumulator_s_ += frame_dt_s;
    }
    std::uint64_t ticks = 0;
    while (accumulator_s_ + 1e-12 >= dt_s_ && ticks < max_ticks_per_frame_) {
        session.step_one(cmd);
        accumulator_s_ -= dt_s_;
        if (accumulator_s_ < 0.0) {
            accumulator_s_ = 0.0;
        }
        ++ticks;
    }
    if (accumulator_s_ + 1e-12 >= dt_s_) {
        // Bounded catch-up overrun: drop excess time without changing dt_s_
        ++stats_.overrun_frames;
        const double dropped = accumulator_s_;
        stats_.dropped_time_s += dropped;
        accumulator_s_ = 0.0;
    }
    stats_.ticks_executed += ticks;
    return ticks;
}

}  // namespace windsim
