#pragma once

#include "windsim/core/clock.hpp"
#include "windsim/core/recording.hpp"
#include "windsim/core/sport.hpp"
#include "windsim/core/types.hpp"
#include "windsim/core/world_query.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace windsim {

struct ReplayResult {
    bool ok = true;
    bool build_mismatch_warning = false;
    std::size_t checkpoints_checked = 0;
    std::size_t checkpoints_matched = 0;
    std::string message;
};

class Session {
public:
    Session(std::unique_ptr<Sport> sport, const WorldQuery& world, Scenario scenario,
            bool enable_recording = true, Tick checkpoint_interval = kDefaultCheckpointInterval);

    [[nodiscard]] const SportDescriptor& sport_descriptor() const { return sport_->describe(); }
    [[nodiscard]] const Scenario& scenario() const noexcept { return scenario_; }
    [[nodiscard]] const FixedClock& clock() const noexcept { return clock_; }
    [[nodiscard]] Tick current_tick() const noexcept { return tick_; }
    [[nodiscard]] SimTime current_time_s() const noexcept { return clock_.time_s(tick_); }

    void reset();

    // Advance by N fixed ticks using the supplied command for each tick.
    void step(std::uint64_t num_ticks, CommandView cmd);

    // Advance by a single tick.
    void step_one(CommandView cmd);

    [[nodiscard]] Snapshot snapshot() const;
    [[nodiscard]] std::uint64_t state_hash() const;
    std::vector<Event> poll_events();

    // Name the wind that replaces the scenario's one, for the recording header.
    void set_wind_case(std::string id, std::string sha256);

    // Finalize and return the current recording (appends a final hash checkpoint if needed).
    [[nodiscard]] Recording finalize_recording() const;

    // Replay a recording into this session, validating compatibility and verifying checkpoints.
    [[nodiscard]] ReplayResult replay(const Recording& recording);

private:
    void record_checkpoint(Tick tick, std::uint64_t hash);

    std::unique_ptr<Sport> sport_;
    const WorldQuery& world_;
    Scenario scenario_;
    FixedClock clock_;
    Tick tick_ = 0;
    VectorEventSink event_sink_;

    bool recording_enabled_ = true;
    Tick checkpoint_interval_ = kDefaultCheckpointInterval;
    Recording recording_;
    bool has_last_command_ = false;
    std::uint32_t last_command_schema_ = 0;
    std::vector<std::uint8_t> last_command_bytes_;
};

// Headless host scheduler (task B7, design §4.3).
// Simulates variable/fixed render rates (72 Hz, 90 Hz) and frame stalls while
// advancing the session in whole fixed ticks with bounded catch-up.
struct HostSchedulerStats {
    std::uint64_t frames_processed = 0;
    std::uint64_t ticks_executed = 0;
    std::uint64_t overrun_frames = 0;
    double dropped_time_s = 0.0;
};

class HostScheduler {
public:
    explicit HostScheduler(double dt_s, std::uint64_t max_ticks_per_frame = 200) noexcept
        : dt_s_(dt_s), max_ticks_per_frame_(max_ticks_per_frame) {}

    void reset() noexcept {
        accumulator_s_ = 0.0;
        stats_ = {};
    }

    // Advance a session for one host frame of duration frame_dt_s.
    // Returns the number of whole simulation ticks executed in this frame.
    std::uint64_t advance_frame(Session& session, double frame_dt_s, CommandView cmd);

    [[nodiscard]] const HostSchedulerStats& stats() const noexcept { return stats_; }
    [[nodiscard]] double accumulator_s() const noexcept { return accumulator_s_; }

private:
    double dt_s_;
    std::uint64_t max_ticks_per_frame_;
    double accumulator_s_ = 0.0;
    HostSchedulerStats stats_{};
};

}  // namespace windsim
