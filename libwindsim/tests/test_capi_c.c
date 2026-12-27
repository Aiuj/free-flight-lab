#include "windsim/capi/windsim.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef WINDSIM_CAPI_TEST_SPORT
#define WINDSIM_CAPI_TEST_SPORT "paragliding"
#endif

int main(void) {
    uint32_t major = 99U;
    uint32_t minor = 99U;
    uint32_t patch = 99U;
    ws_api_version(&major, &minor, &patch);
    if (major != WINDSIM_API_VERSION_MAJOR || minor != WINDSIM_API_VERSION_MINOR ||
        patch != WINDSIM_API_VERSION_PATCH) {
        fprintf(stderr, "FAIL: unexpected API version %u.%u.%u\n", major, minor, patch);
        return 1;
    }

    /* Wrong API major version must be rejected cleanly */
    ws_session_t* bad_session = NULL;
    if (ws_session_create(WINDSIM_API_VERSION_MAJOR + 1U, "{}", &bad_session) !=
        WS_ERR_API_VERSION) {
        fprintf(stderr, "FAIL: expected WS_ERR_API_VERSION\n");
        return 1;
    }

    /* Pure-C POD pack/unpack helpers must work regardless of which sports are linked */
    {
        ws_paragliding_command_t pg_cmd = {0.25, 0.50, -0.30, 0.10};
        uint8_t pg_buf[16];
        size_t pg_size = 0;
        if (ws_paragliding_command_pack(&pg_cmd, pg_buf, &pg_size) != WS_OK || pg_size != 16U) {
            fprintf(stderr, "FAIL: ws_paragliding_command_pack failed\n");
            return 1;
        }

        ws_paragliding_command_v1_t pg_v1 = {0.25, 0.50, -0.30, 0.10, 0.80, 0.60, -0.20};
        uint8_t pg_v1_buf[28];
        size_t pg_v1_size = 0;
        if (ws_paragliding_command_v1_pack(&pg_v1, pg_v1_buf, &pg_v1_size) != WS_OK ||
            pg_v1_size != 28U) {
            fprintf(stderr, "FAIL: ws_paragliding_command_v1_pack failed\n");
            return 1;
        }

        ws_paragliding_command_v2_t pg_v2 = {
            {0.25, 0.50, -0.30, 0.10, 0.0, 0.0, 0.0}, 1.0, 0.0, 0.0};
        uint8_t pg_v2_buf[40];
        size_t pg_v2_size = 0;
        if (ws_paragliding_command_v2_pack(&pg_v2, pg_v2_buf, &pg_v2_size) != WS_OK ||
            pg_v2_size != 40U || memcmp(pg_v2_buf, pg_buf, 16) != 0) {
            fprintf(stderr, "FAIL: ws_paragliding_command_v2_pack failed\n");
            return 1;
        }

        ws_drift_point_command_t dp_cmd = {1.0, 0.5, -0.25};
        uint8_t dp_buf[12];
        size_t dp_size = 0;
        if (ws_drift_point_command_pack(&dp_cmd, dp_buf, &dp_size) != WS_OK || dp_size != 12U) {
            fprintf(stderr, "FAIL: ws_drift_point_command_pack failed\n");
            return 1;
        }
    }

    const char* scenario_json =
        "{"
        "\"sport_id\": \"" WINDSIM_CAPI_TEST_SPORT
        "\","
        "\"tick_rate_hz\": 1000,"
        "\"initial_position\": [0.0, 0.0, 200.0],"
        "\"initial_velocity\": [0.0, 10.0, -1.0],"
        "\"wind\": { \"from_deg\": 0.0, \"speed_ms\": 3.0 }"
        "}";

    ws_session_t* session = NULL;
    ws_status_t st = ws_session_create(WINDSIM_API_VERSION_MAJOR, scenario_json, &session);
    if (st != WS_OK || session == NULL) {
        fprintf(stderr, "FAIL: ws_session_create failed (%d): %s\n", (int)st, ws_last_error());
        return 1;
    }

    uint64_t hash0 = 0;
    if (ws_session_state_hash(session, &hash0) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_state_hash at tick 0 failed\n");
        ws_session_destroy(session);
        return 1;
    }

    /* Read-only terrain and wind queries */
    ws_terrain_sample_t ts;
    memset(&ts, 0, sizeof(ts));
    if (ws_session_query_terrain(session, 0.0, 0.0, &ts) != WS_OK || !ts.in_bounds) {
        fprintf(stderr, "FAIL: ws_session_query_terrain failed\n");
        ws_session_destroy(session);
        return 1;
    }
    ws_vec3_t wind_q = {0.0, 0.0, 0.0};
    ws_vec3_t query_pos = {0.0, 0.0, 200.0};
    if (ws_session_query_wind(session, query_pos, &wind_q) != WS_OK ||
        fabs(wind_q.y - (-3.0)) > 1e-6) {
        fprintf(stderr, "FAIL: ws_session_query_wind unexpected (%.3f, %.3f, %.3f)\n", wind_q.x,
                wind_q.y, wind_q.z);
        ws_session_destroy(session);
        return 1;
    }

    if (ws_session_step(session, 250, NULL) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_step failed: %s\n", ws_last_error());
        ws_session_destroy(session);
        return 1;
    }

    ws_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    uint8_t payload[256];
    if (ws_session_snapshot(session, &snap, payload, sizeof(payload)) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_snapshot failed: %s\n", ws_last_error());
        ws_session_destroy(session);
        return 1;
    }
    if (snap.tick != 250ULL) {
        fprintf(stderr, "FAIL: expected tick 250, got %llu\n", (unsigned long long)snap.tick);
        ws_session_destroy(session);
        return 1;
    }

    /* Rich telemetry getter */
    ws_telemetry_t tel;
    memset(&tel, 0, sizeof(tel));
    tel.struct_size = (uint32_t)sizeof(ws_telemetry_t);
    if (ws_session_telemetry(session, &tel) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_telemetry failed: %s\n", ws_last_error());
        ws_session_destroy(session);
        return 1;
    }
    if (tel.tick != 250ULL || tel.tick_rate_hz != 1000U ||
        strcmp(tel.sport_id, WINDSIM_CAPI_TEST_SPORT) != 0) {
        fprintf(stderr, "FAIL: telemetry fields mismatch (tick=%llu, sport=%s)\n",
                (unsigned long long)tel.tick, tel.sport_id);
        ws_session_destroy(session);
        return 1;
    }
    uint64_t hash_250_no_debug = tel.state_hash;

    /* Export recording and verify replay */
    size_t rec_size = 0;
    if (ws_session_export_recording_jsonl(session, NULL, 0, &rec_size) != WS_OK || rec_size == 0) {
        fprintf(stderr, "FAIL: export recording size query failed\n");
        ws_session_destroy(session);
        return 1;
    }
    char* rec_buf = (char*)malloc(rec_size);
    if (rec_buf == NULL ||
        ws_session_export_recording_jsonl(session, rec_buf, rec_size, &rec_size) != WS_OK) {
        fprintf(stderr, "FAIL: export recording failed\n");
        free(rec_buf);
        ws_session_destroy(session);
        return 1;
    }
    ws_replay_result_t rep;
    memset(&rep, 0, sizeof(rep));
    if (ws_session_replay_jsonl(session, rec_buf, &rep) != WS_OK || !rep.ok ||
        rep.checkpoints_checked == 0 || rep.checkpoints_matched != rep.checkpoints_checked) {
        fprintf(stderr, "FAIL: replay failed: %s\n", rep.message);
        free(rec_buf);
        ws_session_destroy(session);
        return 1;
    }
    free(rec_buf);

    /* Reset must restore tick 0 and exact initial state hash */
    if (ws_session_reset(session) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_reset failed\n");
        ws_session_destroy(session);
        return 1;
    }
    uint64_t hash_after_reset = 0;
    ws_session_state_hash(session, &hash_after_reset);
    if (hash_after_reset != hash0) {
        fprintf(stderr, "FAIL: hash after reset != initial hash\n");
        ws_session_destroy(session);
        return 1;
    }

    /* Debug/overlay flags must never alter simulation state hash */
    const uint32_t all_flags =
        WS_DEBUG_FLAG_PATH_OVERLAY | WS_DEBUG_FLAG_WIND_VECTORS | WS_DEBUG_FLAG_TELEMETRY_HUD;
    if (ws_session_set_debug_flags(session, all_flags) != WS_OK ||
        ws_session_get_debug_flags(session) != all_flags) {
        fprintf(stderr, "FAIL: debug flags round-trip failed\n");
        ws_session_destroy(session);
        return 1;
    }
    if (ws_session_step(session, 250, NULL) != WS_OK) {
        fprintf(stderr, "FAIL: step with debug flags failed\n");
        ws_session_destroy(session);
        return 1;
    }
    uint64_t hash_250_with_debug = 0;
    ws_session_state_hash(session, &hash_250_with_debug);
    if (hash_250_with_debug != hash_250_no_debug) {
        fprintf(stderr, "FAIL: debug flags changed replay state hash\n");
        ws_session_destroy(session);
        return 1;
    }

    /* Runtime wind switch persists across reset */
    if (ws_session_set_wind(
            session, "{\"type\":\"uniform\",\"from_deg\":270.0,\"speed_ms\":5.0}") != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_set_wind failed: %s\n", ws_last_error());
        ws_session_destroy(session);
        return 1;
    }
    if (ws_session_reset(session) != WS_OK) {
        fprintf(stderr, "FAIL: reset after set_wind failed\n");
        ws_session_destroy(session);
        return 1;
    }
    if (ws_session_query_wind(session, query_pos, &wind_q) != WS_OK ||
        fabs(wind_q.x - 5.0) > 1e-6) {
        fprintf(stderr, "FAIL: switched wind did not persist across reset\n");
        ws_session_destroy(session);
        return 1;
    }

    ws_event_t events[8];
    size_t event_count = 0;
    if (ws_session_poll_events(session, events, 8, &event_count) != WS_OK) {
        fprintf(stderr, "FAIL: ws_session_poll_events failed\n");
        ws_session_destroy(session);
        return 1;
    }

    ws_session_destroy(session);
    printf("test_capi_c PASSED\n");
    return 0;
}
