#ifndef WINDSIM_CAPI_WINDSIM_H
#define WINDSIM_CAPI_WINDSIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WINDSIM_API_VERSION_MAJOR 0U
/* v0.11.0: heading of the wing on the ground (canopy_yaw_rad). */
#define WINDSIM_API_VERSION_MINOR 11U
#define WINDSIM_API_VERSION_PATCH 0U

#define WS_PARAGLIDING_COMMAND_SCHEMA_V0 0U
#define WS_PARAGLIDING_COMMAND_SCHEMA_V1 1U
#define WS_PARAGLIDING_COMMAND_SCHEMA_V2 2U
#define WS_PARAGLIDING_SNAPSHOT_SCHEMA_V0 0U
#define WS_PARAGLIDING_SNAPSHOT_SCHEMA_V1 1U

typedef enum ws_status {
    WS_OK = 0,
    WS_ERR_INVALID_ARG = 1,
    WS_ERR_API_VERSION = 2,
    WS_ERR_UNKNOWN_SPORT = 3,
    WS_ERR_VALIDATION = 4,
    WS_ERR_RUNTIME = 5,
    WS_ERR_BUFFER_TOO_SMALL = 6
} ws_status_t;

typedef enum ws_flight_state {
    WS_FLIGHT_AIRBORNE = 0,
    WS_FLIGHT_TOUCHDOWN = 1,
    WS_FLIGHT_LANDED = 1,
    WS_FLIGHT_GROUND_READY = 2,
    WS_FLIGHT_INFLATING = 3,
    WS_FLIGHT_GROUND_HANDLING = 4,
    /* v0.8.0 */
    WS_FLIGHT_LANDING_RUN = 5, /* Feet on the ground, running and lowering the wing */
    WS_FLIGHT_CRASHED = 6
} ws_flight_state_t;

typedef enum ws_landing_outcome {
    WS_LANDING_NONE = 0,
    WS_LANDING_SOFT = 1,
    WS_LANDING_HARD = 2,
    WS_LANDING_CRASH = 3
} ws_landing_outcome_t;

typedef enum ws_crash_cause {
    WS_CRASH_NONE = 0,
    WS_CRASH_IMPACT = 1,     /* Speed into the ground */
    WS_CRASH_SPEED = 2,      /* Too fast along the ground */
    WS_CRASH_BANK = 3,       /* Steep bank at contact */
    WS_CRASH_SLOPE = 4,      /* Ground too steep to stand on */
    WS_CRASH_WING_STRIKE = 5 /* The wing touched the ground first */
} ws_crash_cause_t;

typedef enum ws_turbulence_zone {
    WS_TURB_NONE = 0,
    WS_TURB_THERMAL_SHEAR = 1,
    WS_TURB_THERMAL_LEE = 2,
    WS_TURB_TERRAIN_ROTOR = 3
} ws_turbulence_zone_t;

typedef struct ws_turbulence_sample {
    double intensity; /* Normalized turbulence / rotor intensity [0, 1] */
    double shear_ms;  /* Characteristic gust / shear amplitude (m/s) */
    ws_turbulence_zone_t zone;
} ws_turbulence_sample_t;

/* Debug/overlay flag bits (visual/host metadata only; guaranteed never to affect simulation). */
#define WS_DEBUG_FLAG_NONE 0U
#define WS_DEBUG_FLAG_PATH_OVERLAY (1U << 0)
#define WS_DEBUG_FLAG_WIND_VECTORS (1U << 1)
#define WS_DEBUG_FLAG_TELEMETRY_HUD (1U << 2)

typedef struct ws_vec3 {
    double x;
    double y;
    double z;
} ws_vec3_t;

typedef struct ws_quat {
    double w;
    double x;
    double y;
    double z;
} ws_quat_t;

/* Horizontal section of a thermal column (v0.8.0, estimate). */
typedef struct ws_thermal_section {
    ws_vec3_t center; /* World ENU, z = requested altitude */
    double radius_m;  /* Gaussian radius (1/e of the core updraft) */
    double core_ms;   /* Updraft on the axis (m/s) */
    double base_alt_m;
    double top_alt_m;
} ws_thermal_section_t;

/* One thermal right now, for display (v0.9.0, estimate). */
typedef struct ws_thermal_info {
    char id[64];
    ws_vec3_t ground; /* Where the current thermal leaves the ground */
    double top_alt_m;
    double strength_ms;   /* Core of the current life near the ground, 0 when quiet */
    double cloud;         /* Cumulus above it [0, 1]. It lags the thermal */
    ws_vec3_t cloud_base; /* Follows the wind drift */
    int is_main;
    int observed;     /* 1 when derived from flights, 0 when estimated from the terrain */
    uint32_t flights; /* Evidence behind an observed thermal */
    uint32_t pilots;
} ws_thermal_info_t;

/* A route of the site (v0.9.0). A training aid, not advice for real flying. */
typedef struct ws_route_info {
    char id[64];
    char name[64];
    int level; /* 1 discovery, 2 local, 3 circuit, 4 cross-country */
    size_t turnpoint_count;
    double distance_m;
    double required_glide; /* Best glide needed between two climbs */
    int climbs_needed;
} ws_route_info_t;

typedef enum ws_turnpoint_kind {
    WS_TURNPOINT_START = 0,
    WS_TURNPOINT_TURN = 1,
    WS_TURNPOINT_GOAL = 2
} ws_turnpoint_kind_t;

typedef struct ws_turnpoint {
    char name[64];
    ws_turnpoint_kind_t kind;
    ws_vec3_t center; /* World ENU, z = ground */
    double radius_m;
} ws_turnpoint_t;

typedef struct ws_route_progress {
    int active; /* 0: no route is selected and the rest is zero */
    int started;
    int finished;
    size_t next; /* Index of the turnpoint to reach, the count when finished */
    double elapsed_s;
    double distance_to_next_m; /* To the edge of the cylinder */
    double bearing_deg;
    double remaining_m;
    double glide_to_next; /* Needed to arrive 50 m above the ground, 0 when too low */
} ws_route_progress_t;

/* Terrain rotor above one ground point (v0.8.0, estimate). Rolls lie across the wind. Their axes
 * are where phase_rad is a multiple of 2 pi, one every wavelength_m along `downwind`. */
typedef struct ws_lee_rotor {
    double intensity; /* [0, 1] */
    double ground_m;
    double top_m;
    double phase_rad;
    double wavelength_m; /* 0 when the active wind has no rotor model */
    ws_vec3_t downwind;  /* Unit horizontal vector */
} ws_lee_rotor_t;

typedef struct ws_command {
    const char* sport_id;
    uint32_t schema_version;
    const uint8_t* data;
    size_t size;
} ws_command_t;

typedef struct ws_snapshot {
    uint64_t tick;
    double time_s;
    ws_vec3_t position;
    ws_quat_t attitude;
    ws_vec3_t velocity;
    ws_vec3_t angular_velocity;
    uint32_t payload_schema_version;
    size_t payload_size;
} ws_snapshot_t;

typedef struct ws_event {
    uint64_t tick;
    double time_s;
    char type[64];
    char message[256];
    ws_vec3_t position;
    double value;
} ws_event_t;

typedef struct ws_terrain_sample {
    double height_m;
    ws_vec3_t normal;
    int in_bounds;
} ws_terrain_sample_t;

typedef struct ws_paragliding_command {
    double brake_left;   /* [0.0, 1.0] */
    double brake_right;  /* [0.0, 1.0] */
    double weight_shift; /* [-1.0, +1.0] */
    double speed_bar;    /* [0.0, 1.0] */
} ws_paragliding_command_t;

typedef struct ws_paragliding_command_v1 {
    double brake_left;      /* [0.0, 1.0] */
    double brake_right;     /* [0.0, 1.0] */
    double weight_shift;    /* [-1.0, +1.0] */
    double speed_bar;       /* [0.0, 1.0] */
    double riser_a;         /* [0.0, 1.0] A-riser pull for inflation */
    double run_throttle;    /* [-1.0, +1.0] ground walk/run forward (+1) or back (-1) */
    double ground_yaw_rate; /* [-1.0, +1.0] ground steering left (-1) or right (+1) */
} ws_paragliding_command_v1_t;

typedef struct ws_paragliding_command_v2 {
    ws_paragliding_command_v1_t base;
    double big_ears; /* [0.0, 1.0] outer A-line pull */
    double b_stall;  /* [0.0, 1.0] symmetric B-riser pull, active above 0.5 */
    double reserve;  /* Above 0.5 throws the reserve; it cannot be undone */
} ws_paragliding_command_v2_t;

typedef struct ws_paragliding_snapshot {
    double airspeed_ms;
    double alpha_rad;
    double beta_rad;
    double vertical_speed_ms;
    double smoothed_brake_left;
    double smoothed_brake_right;
    double smoothed_weight_shift;
    double smoothed_speed_bar;
    ws_vec3_t local_wind_enu;
    int touchdown;
} ws_paragliding_snapshot_t;

typedef struct ws_paragliding_snapshot_v1 {
    double airspeed_ms;
    double alpha_rad;
    double beta_rad;
    double vertical_speed_ms;
    double smoothed_brake_left;
    double smoothed_brake_right;
    double smoothed_weight_shift;
    double smoothed_speed_bar;
    ws_vec3_t local_wind_enu;
    int touchdown;
    ws_flight_state_t flight_state;
    int ground_contact;
    double inflation_progress;
    double canopy_pitch_rad;
    double canopy_roll_rad;
    double smoothed_riser_a;
    double smoothed_run_throttle;
} ws_paragliding_snapshot_v1_t;

typedef struct ws_drift_point_command {
    double gain;           /* default 1.0 */
    double nudge_east_ms;  /* m/s */
    double nudge_north_ms; /* m/s */
} ws_drift_point_command_t;

typedef struct ws_telemetry {
    uint32_t struct_size;        /* Caller may set sizeof(ws_telemetry_t) or 0 */
    uint32_t tick_rate_hz;       /* Fixed simulation tick rate (Hz) */
    uint64_t tick;               /* Current tick index */
    double time_s;               /* tick * dt_s */
    uint64_t state_hash;         /* Canonical 64-bit FNV-1a replay state hash */
    ws_vec3_t position;          /* ENU metres (MSL) */
    ws_quat_t attitude;          /* Body FRD -> World ENU unit quaternion */
    ws_vec3_t velocity;          /* Ground velocity ENU (m/s) */
    ws_vec3_t angular_velocity;  /* Body FRD angular velocity (rad/s) */
    double airspeed_ms;          /* True airspeed (m/s) */
    double groundspeed_ms;       /* Horizontal groundspeed sqrt(vx^2 + vy^2) (m/s) */
    double vertical_speed_ms;    /* Vario / inertial vertical speed vz (m/s, positive up) */
    double sink_rate_ms;         /* Air-relative sink rate -(vz - wind.z) (m/s, positive sinking) */
    ws_vec3_t ambient_wind_enu;  /* Ambient wind vector ENU (m/s, z = vertical wind w) */
    double altitude_msl_m;       /* Orthometric altitude MSL (m) */
    double terrain_height_m;     /* Terrain elevation below current (E, N) (m) */
    double altitude_agl_m;       /* Height above ground level (m) */
    double alpha_rad;            /* Angle of attack (rad) */
    double beta_rad;             /* Sideslip angle (rad) */
    double applied_brake_left;   /* Smoothed left brake [0, 1] */
    double applied_brake_right;  /* Smoothed right brake [0, 1] */
    double applied_weight_shift; /* Smoothed weight shift [-1, +1] */
    double applied_speed_bar;    /* Smoothed speed bar [0, 1] */
    ws_flight_state_t flight_state;
    char sport_id[32];
    char wind_description[64];
    /* v0.3.0 additions (append-only) */
    double headwind_ms;          /* Wind component opposing horizontal heading (m/s, + headwind) */
    double crosswind_ms;         /* Wind component from right to left (m/s, + from right) */
    double inflation_progress;   /* Canopy inflation [0.0 = ground, 1.0 = overhead] */
    double canopy_pitch_rad;     /* On the ground: -pi/2 lying down, 0 overhead, > 0 ahead */
    double canopy_roll_rad;      /* Canopy lateral roll on ground / overhead (rad) */
    double applied_riser_a;      /* Smoothed A-riser pull [0, 1] */
    double applied_run_throttle; /* Smoothed ground run throttle [-1, +1] */
    int ground_contact;          /* 1 if pilot feet are in contact with terrain, 0 if airborne */
    /* v0.5.0 additions (append-only): turbulence & collapse incidents */
    double turbulence_intensity;          /* Local turbulence / rotor danger index [0, 1] */
    ws_turbulence_zone_t turbulence_zone; /* Dominant turbulence zone at canopy */
    double collapse_left;                 /* Left half-wing deflation fraction [0, 1] */
    double collapse_right;                /* Right half-wing deflation fraction [0, 1] */
    double canopy_surge_rad;              /* Dynamic canopy pitch surge (rad, + = abattée) */
    /* v0.6.0 additions (append-only): descent manoeuvres and pilot loads (estimates) */
    double applied_big_ears; /* Folded tip fraction [0, 1] */
    double applied_b_stall;  /* B-stall development [0, 1] */
    double reserve;          /* Reserve inflation [0, 1] */
    double load_factor;      /* Pilot load in g (1.0 = level flight) */
    double harness_roll_rad; /* Pilot swing relative to the wing (rad, + = to the right) */
    /* v0.7.0 additions (append-only): stall, spin and spiral dive (estimates). Both sides stalled
     * is a full stall, one side alone is a spin towards that side. */
    double stall_left;  /* Left half-wing flow separation [0, 1] */
    double stall_right; /* Right half-wing flow separation [0, 1] */
    double spiral;      /* Spiral dive engagement [-1, 1] (+ = to the right) */
    /* v0.8.0 additions (append-only): end of flight (estimates) */
    double impact_ms; /* Speed into the ground at first contact (m/s) */
    ws_landing_outcome_t landing_outcome;
    ws_crash_cause_t crash_cause;
    int flight_ended; /* 1 once the pilot has stopped and the wing is down */
    /* v0.11.0 addition (append-only): direction the wing faces relative to the pilot on the ground
     * (rad, + = to the right). 0: wing behind, ready to run. About pi: the pilot faces the wing. */
    double canopy_yaw_rad;
} ws_telemetry_t;

typedef struct ws_replay_result {
    int ok;
    int build_mismatch_warning;
    size_t checkpoints_checked;
    size_t checkpoints_matched;
    char message[256];
} ws_replay_result_t;

typedef struct ws_session ws_session_t;

/* Returns packed version (major << 16 | minor << 8 | patch) and writes components if non-NULL. */
uint32_t ws_api_version(uint32_t* major, uint32_t* minor, uint32_t* patch);

/* Create a new simulation session from a UTF-8 JSON scenario description. */
ws_status_t ws_session_create(uint32_t expected_api_major, const char* scenario_json,
                              ws_session_t** out_session);

/* Create a new simulation session from a UTF-8 JSON scenario file on disk. */
ws_status_t ws_session_create_from_file(uint32_t expected_api_major, const char* scenario_json_path,
                                        ws_session_t** out_session);

/* Restore initial conditions without reloading the site or changing the active wind provider. */
ws_status_t ws_session_reset(ws_session_t* session);

/* Advance the session by num_ticks fixed simulation ticks with the given command (may be NULL). */
ws_status_t ws_session_step(ws_session_t* session, uint64_t num_ticks, const ws_command_t* command);

/* Switch the active wind provider at runtime from a JSON wind spec without reloading terrain.
 * Types: "uniform", "gridded"/"wsgrid", "synthetic_ridge", "synthetic_soaring" (v0.4.0) and
 * "directional_library" (v0.9.0). A "synthetic_soaring" wind takes "thermals" and "intensity"
 * since v0.9.0 (ADR-0020). Every type takes "breeze" since v0.10.0: the breeze of the site's lake
 * and the wind up its sunny slopes, estimates (ADR-0026).
 * Loaded .wsgrid files are cached per session for zero-I/O toggling. Persists across reset. */
ws_status_t ws_session_set_wind(ws_session_t* session, const char* wind_json);

/* Copy the active wind provider description into out_buf (NUL-terminated). */
ws_status_t ws_session_wind_description(const ws_session_t* session, char* out_buf,
                                        size_t buf_capacity);

/* Read current common snapshot and optional sport-specific payload bytes. */
ws_status_t ws_session_snapshot(const ws_session_t* session, ws_snapshot_t* out_snapshot,
                                uint8_t* payload_buf, size_t payload_buf_capacity);

/* Read rich, versioned telemetry for HUD, vario, and wind audio (zero simulation state mutation).
 */
ws_status_t ws_session_telemetry(const ws_session_t* session, ws_telemetry_t* out_telemetry);

/* Read-only terrain query at world ENU (east_m, north_m) (zero simulation state mutation). */
ws_status_t ws_session_query_terrain(const ws_session_t* session, double east_m, double north_m,
                                     ws_terrain_sample_t* out_sample);

/* Read-only ambient wind query at world ENU pos_enu (zero simulation state mutation). */
ws_status_t ws_session_query_wind(const ws_session_t* session, ws_vec3_t pos_enu,
                                  ws_vec3_t* out_wind_enu);

/* Read-only turbulence & rotor zone query at world ENU pos_enu (zero simulation state mutation). */
ws_status_t ws_session_query_turbulence(const ws_session_t* session, ws_vec3_t pos_enu,
                                        ws_turbulence_sample_t* out_sample);

/* Read-only structure of the active wind for display (v0.8.0, zero simulation state mutation).
 * A wind without thermal columns reports 0 of them. */
ws_status_t ws_session_thermal_count(const ws_session_t* session, size_t* out_count);
ws_status_t ws_session_query_thermal(const ws_session_t* session, size_t index, double altitude_m,
                                     ws_thermal_section_t* out_section);
ws_status_t ws_session_query_thermal_info(const ws_session_t* session, size_t index,
                                          ws_thermal_info_t* out_info);
ws_status_t ws_session_query_lee_rotor(const ws_session_t* session, double east_m, double north_m,
                                       ws_lee_rotor_t* out_rotor);

/* Routes (v0.9.0). A relative path is looked up like the other files of the scenario. Loading
 * replaces the previous list and selects nothing. Following a route never changes the simulation.
 * Builds without paragliding return WS_ERR_UNKNOWN_SPORT. */
ws_status_t ws_session_load_routes(ws_session_t* session, const char* routes_json_path,
                                   size_t* out_count);
ws_status_t ws_session_route_info(const ws_session_t* session, size_t index,
                                  ws_route_info_t* out_info);
ws_status_t ws_session_route_turnpoint(const ws_session_t* session, size_t route_index,
                                       size_t turnpoint_index, ws_turnpoint_t* out_turnpoint);
/* index < 0 follows no route. Progress starts over here and at every session reset. */
ws_status_t ws_session_select_route(ws_session_t* session, int64_t index);
ws_status_t ws_session_route_progress(const ws_session_t* session,
                                      ws_route_progress_t* out_progress);

/* Read canonical 64-bit FNV-1a state hash at the current tick. */
ws_status_t ws_session_state_hash(const ws_session_t* session, uint64_t* out_hash);

/* Drain pending simulation events into out_events (up to max_events). */
ws_status_t ws_session_poll_events(ws_session_t* session, ws_event_t* out_events, size_t max_events,
                                   size_t* out_count);

/* Set/get visual debug/overlay flags (guaranteed never to alter simulation state or hashes). */
ws_status_t ws_session_set_debug_flags(ws_session_t* session, uint32_t flags);
uint32_t ws_session_get_debug_flags(const ws_session_t* session);

/* Export the current session recording as UTF-8 JSONL (NUL-terminated).
 * If out_buf is NULL, writes required byte count (including NUL) to *out_size and returns WS_OK. */
ws_status_t ws_session_export_recording_jsonl(const ws_session_t* session, char* out_buf,
                                              size_t buf_capacity, size_t* out_size);

/* Replay a UTF-8 JSONL recording into this session and verify hash checkpoints. */
ws_status_t ws_session_replay_jsonl(ws_session_t* session, const char* recording_jsonl,
                                    ws_replay_result_t* out_result);

/* Pure-C POD pack/unpack helpers (zero sport-library link dependency). */
ws_status_t ws_paragliding_command_pack(const ws_paragliding_command_t* cmd, uint8_t out_buf[16],
                                        size_t* out_size);

ws_status_t ws_paragliding_command_v1_pack(const ws_paragliding_command_v1_t* cmd,
                                           uint8_t out_buf[28], size_t* out_size);

ws_status_t ws_paragliding_command_v2_pack(const ws_paragliding_command_v2_t* cmd,
                                           uint8_t out_buf[40], size_t* out_size);

ws_status_t ws_paragliding_snapshot_unpack(const uint8_t* payload, size_t payload_size,
                                           ws_paragliding_snapshot_t* out_pg);

ws_status_t ws_paragliding_snapshot_v1_unpack(const uint8_t* payload, size_t payload_size,
                                              ws_paragliding_snapshot_v1_t* out_pg);

ws_status_t ws_drift_point_command_pack(const ws_drift_point_command_t* cmd, uint8_t out_buf[12],
                                        size_t* out_size);

/* Destroy session and release resources (safe on NULL). */
void ws_session_destroy(ws_session_t* session);

/* Return the last error message on the calling thread (never NULL). */
const char* ws_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* WINDSIM_CAPI_WINDSIM_H */
