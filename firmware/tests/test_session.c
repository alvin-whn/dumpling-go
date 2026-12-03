// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#define JZ_HOST_TEST
#include "../main/main.c"

static struct {
    jz_ble_link_t link;
    esp_err_t board_result;
    esp_err_t ble_init_result;
    esp_err_t control_result;
    bool block_audio_once;
    esp_err_t stop_result;
    bool voice;
    unsigned reference_hz;
    unsigned reference_peak;
    unsigned control_sends;
    unsigned audio_sends;
    unsigned disconnects;
    unsigned capture_stops;
    unsigned playback_starts;
    unsigned playback_stops;
    uint8_t speaker_volume;
    uint8_t mic_gain_db;
    unsigned playback_samples;
    unsigned playback_peak;
    unsigned playback_last_peak;
    unsigned battery_reads;
    bool battery_charging;
    uint8_t brightness;
    unsigned board_starts;
    unsigned ble_starts;
    unsigned ui_starts;
    unsigned ui_start_failures;
    unsigned ui_renders;
    bool ui_ready;
    unsigned display_lock_failures;
    unsigned startup_lock_attempts;
    unsigned pair_replies;
    bool pair_accepted;
    uint8_t control[JZ_WIRE_CONTROL_MAX];
    size_t control_length;
    uint8_t audio[JZ_BLE_MAX_VALUE_LEN];
    size_t audio_length;
} stub;

esp_err_t jz_ble_init(jz_ble_event_callback_t callback, void *context)
{
    assert(callback != NULL && context != NULL);
    assert(stub.ui_ready);
    ++stub.ble_starts;
    return stub.ble_init_result;
}

esp_err_t jz_ble_get_link(jz_ble_link_t *link)
{
    *link = stub.link;
    return ESP_OK;
}

esp_err_t jz_ble_send_control(uint32_t generation, const void *data, size_t len)
{
    assert(generation == stub.link.generation && len <= sizeof(stub.control));
    if (stub.control_result != ESP_OK) {
        return stub.control_result;
    }
    ++stub.control_sends;
    stub.control_length = len;
    memcpy(stub.control, data, len);
    return ESP_OK;
}

esp_err_t jz_ble_send_audio(uint32_t generation, const void *data, size_t len)
{
    assert(generation == stub.link.generation && len <= stub.link.max_value_len);
    if (stub.block_audio_once) {
        stub.block_audio_once = false;
        return ESP_ERR_TIMEOUT;
    }
    ++stub.audio_sends;
    stub.audio_length = len;
    memcpy(stub.audio, data, len);
    return ESP_OK;
}

esp_err_t jz_ble_disconnect(uint32_t generation)
{
    assert(generation == stub.link.generation);
    ++stub.disconnects;
    return ESP_OK;
}

esp_err_t jz_ble_confirm_pairing(uint32_t generation, uint32_t number, bool accepted)
{
    assert(stub.link.pairing_pending && generation == stub.link.generation && number == stub.link.pairing_number);
    ++stub.pair_replies;
    stub.pair_accepted = accepted;
    return ESP_OK;
}

esp_err_t jz_board_init(void)
{
    ++stub.board_starts;
    return stub.board_result;
}

bool jz_board_display_lock(uint32_t timeout_ms)
{
    if (timeout_ms == STARTUP_DISPLAY_LOCK_MS) {
        ++stub.startup_lock_attempts;
        if (stub.display_lock_failures != 0) {
            --stub.display_lock_failures;
            host_now_ms += timeout_ms;
            return false;
        }
    }
    return true;
}
void jz_board_display_unlock(void) {}
esp_err_t jz_board_display_set_brightness(uint8_t percent)
{
    assert(percent <= 100);
    stub.brightness = percent;
    return ESP_OK;
}
esp_err_t jz_board_capture_start(void) { return ESP_OK; }

esp_err_t jz_board_capture_read(int16_t *samples, size_t sample_count)
{
    for (size_t i = 0; i < sample_count; ++i) {
        if (stub.reference_hz) {
            float phase = (float)i * (6.28318530718f * stub.reference_hz / JZ_BOARD_AUDIO_SAMPLE_RATE);
            samples[i] = (int16_t)((float)stub.reference_peak * sinf(phase));
        } else {
            samples[i] = stub.voice ? ((i & 1) ? 1800 : -1800) : 0;
        }
    }
    return ESP_OK;
}

esp_err_t jz_board_capture_read_with_stats(int16_t *samples, size_t sample_count,
                                           jz_board_capture_stats_t *stats)
{
    *stats = (jz_board_capture_stats_t){ .left_ac = 1800, .right_ac = 1800 };
    return jz_board_capture_read(samples, sample_count);
}

esp_err_t jz_board_capture_set_gain(uint8_t db)
{
    if (db > 30 || db % 3 != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    stub.mic_gain_db = db;
    return ESP_OK;
}

esp_err_t jz_board_capture_stop(void)
{
    ++stub.capture_stops;
    return stub.stop_result;
}

esp_err_t jz_board_playback_start(void)
{
    ++stub.playback_starts;
    return ESP_OK;
}

esp_err_t jz_board_playback_stop(void)
{
    ++stub.playback_stops;
    return ESP_OK;
}
esp_err_t jz_board_playback_drain(void) { return ESP_OK; }
esp_err_t jz_board_playback_set_volume(uint8_t percent)
{
    if (percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    stub.speaker_volume = percent;
    return ESP_OK;
}
esp_err_t jz_board_battery_read(jz_board_battery_t *battery)
{
    ++stub.battery_reads;
    battery->present = true;
    battery->charging = stub.battery_charging;
    battery->percent = 65;
    return ESP_OK;
}
esp_err_t jz_board_playback_write(const int16_t *samples, size_t count)
{
    assert(samples != NULL && count == JZ_AUDIO_FRAME_SAMPLES);
    stub.playback_samples += count;
    unsigned peak = 0;
    for (size_t i = 0; i < count; ++i) {
        int sample = samples[i];
        unsigned absolute = (unsigned)(sample < 0 ? -sample : sample);
        if (absolute > peak) {
            peak = absolute;
        }
    }
    stub.playback_last_peak = peak;
    if (peak > stub.playback_peak) {
        stub.playback_peak = peak;
    }
    return ESP_OK;
}

bool jz_ui_init(jz_ui_event_cb_t callback, void *ctx)
{
    assert(callback != NULL && ctx != NULL);
    ++stub.ui_starts;
    if (stub.ui_start_failures != 0) {
        --stub.ui_start_failures;
        return false;
    }
    stub.ui_ready = true;
    return true;
}

void jz_ui_set_state(const jz_ui_state_t *state)
{
    assert(state != NULL);
    ++stub.ui_renders;
}

static const uint8_t hello[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION };

static void reset_environment(void)
{
    memset(&stub, 0, sizeof(stub));
    host_now_ms = 100;
    host_nvs_result = ESP_OK;
    host_nvs_calls = 0;
    host_volume_saved = false;
    host_volume_commits = 0;
    host_pending_volume = UINT8_MAX;
    host_mic_gain_saved = false;
    host_mic_gain_commits = 0;
    host_pending_mic_gain = UINT8_MAX;
    host_saved_brightness = UINT8_MAX;
    host_pending_brightness = UINT8_MAX;
    host_saved_timeout = UINT8_MAX;
    host_pending_timeout = UINT8_MAX;
    host_allocation_fails = false;
    host_allocation_calls = 0;
}

static void reset(app_t *app)
{
    static uint8_t audio[PLAY_FRAMES][JZ_AUDIO_FRAME_BYTES];
    reset_environment();
    memset(app, 0, sizeof(*app));
    stub.link = (jz_ble_link_t){
        .connected = true,
        .encrypted = true,
        .authenticated = true,
        .control_subscribed = true,
        .audio_subscribed = true,
        .mtu = 23,
        .max_value_len = 20,
        .generation = 1,
    };
    app->link = stub.link;
    app->ble_enabled = true;
    app->audio = audio;
    app->dim_at = host_now_ms + SCREEN_TIMEOUT_DEFAULT * 1000;
    init_queues(app);
}

static void test_startup_endurance(void)
{
    enum { REPEATS = 100, CASES = 9 };

    for (unsigned cycle = 0; cycle < REPEATS; ++cycle) {
        for (unsigned scenario = 0; scenario < CASES; ++scenario) {
            app_t app = {0};
            reset_environment();
            switch (scenario) {
            case 1: stub.display_lock_failures = STARTUP_DISPLAY_ATTEMPTS - 1; break;
            case 2: stub.display_lock_failures = STARTUP_DISPLAY_ATTEMPTS; break;
            case 3: stub.board_result = ESP_FAIL; break;
            case 4: host_allocation_fails = true; break;
            case 5: host_nvs_result = ESP_FAIL; break;
            case 6: stub.ble_init_result = ESP_FAIL; break;
            case 7: stub.ui_start_failures = 1; break;
            case 8: stub.ui_start_failures = STARTUP_DISPLAY_ATTEMPTS; break;
            default: break;
            }
            bool ui_ready = scenario != 2 && scenario != 3 && scenario != 8;
            assert(initialize_app(&app) == ui_ready);
            assert(stub.board_starts == 1);
            assert(stub.ui_ready == ui_ready);
            if (scenario == 7) {
                assert(stub.ui_starts == 2);
            } else if (scenario == 8) {
                assert(stub.ui_starts == STARTUP_DISPLAY_ATTEMPTS);
            } else {
                assert(stub.ui_starts == (unsigned)ui_ready);
            }
            assert(host_allocation_calls == (unsigned)ui_ready && host_nvs_calls == (unsigned)ui_ready);
            assert(stub.ble_starts == (unsigned)(ui_ready && scenario != 5));
            assert(app.ble_enabled == (ui_ready && scenario != 5 && scenario != 6));
            if (scenario == 1 || scenario == 2) {
                assert(stub.startup_lock_attempts == STARTUP_DISPLAY_ATTEMPTS);
            }
            if (ui_ready) {
                assert(stub.ui_renders == 1 && app.ui.battery_percent == 65);
                assert(app.ui.volume_percent == 90 && stub.speaker_volume == 90);
                assert(app.ui.mic_gain_db == 24 && stub.mic_gain_db == 24);
                assert((app.audio == NULL) == (scenario == 4));
                assert(strstr(host_health_log, "event=ready") != NULL);
            }
            free(app.audio);
        }
    }
    printf("Application restart stress passed (%u starts across %u profiles).\n", REPEATS * CASES, CASES);
}

static void test_speaker_volume_and_diagnostics(void)
{
    reset_environment();
    app_t app = {0};
    assert(initialize_app(&app));
    assert(app.ui.volume_percent == 90 && stub.speaker_volume == 90 && host_volume_commits == 0);
    on_touch(&app, JZ_UI_EVT_VOLUME_CHANGED, 100);
    assert(app.ui.volume_percent == 90 && host_volume_commits == 0);
    on_touch(&app, JZ_UI_EVT_OPEN_SETTINGS, 0);

    app.dimmed = true;
    ui_callback(JZ_UI_EVT_ACTIVITY, 0, &app);
    service_events(&app);
    assert(!app.dimmed && host_volume_commits == 0 && host_mic_gain_commits == 0);

    ui_callback(JZ_UI_EVT_VOLUME_CHANGED, 100, &app);
    service_events(&app);
    on_touch(&app, JZ_UI_EVT_VOLUME_CHANGED, 100);
    assert(app.ui.volume_percent == 100 && stub.speaker_volume == 100 && host_volume_commits == 1);
    on_touch(&app, JZ_UI_EVT_VOLUME_CHANGED, 0);
    on_touch(&app, JZ_UI_EVT_MIC_GAIN_CHANGED, 12);
    on_touch(&app, JZ_UI_EVT_MIC_GAIN_CHANGED, 13);
    assert(app.ui.volume_percent == 0 && stub.speaker_volume == 0 && host_volume_commits == 2);
    assert(app.ui.mic_gain_db == 12 && stub.mic_gain_db == 12 && host_mic_gain_commits == 1);

    app_t rebooted = {0};
    assert(initialize_app(&rebooted));
    assert(rebooted.ui.volume_percent == 0 && stub.speaker_volume == 0);
    assert(rebooted.ui.mic_gain_db == 12 && stub.mic_gain_db == 12);
    free(rebooted.audio);

    on_touch(&app, JZ_UI_EVT_VOLUME_CHANGED, 90);
    on_touch(&app, JZ_UI_EVT_TEST_TONE, 0);
    assert(app.mode == APP_TONE);
    on_touch(&app, JZ_UI_EVT_VOLUME_CHANGED, 80);
    on_touch(&app, JZ_UI_EVT_MIC_GAIN_CHANGED, 18);
    assert(app.ui.volume_percent == 90 && host_volume_commits == 3 && host_mic_gain_commits == 1);
    for (unsigned i = 0; i < TONE_FRAMES; ++i) {
        playback_step(&app);
    }
    assert(app.mode == APP_IDLE && stub.playback_samples == JZ_BOARD_AUDIO_SAMPLE_RATE);
    assert(stub.playback_peak == TONE_PEAK_PCM && strcmp(app.ui.status, "测试音已播放") == 0);

    stub.reference_hz = 800;
    stub.reference_peak = 1800;
    on_touch(&app, JZ_UI_EVT_TEST_MIC, 0);
    render(&app);
    assert(app.ui.record_seconds_left == 4);
    for (unsigned i = 0; i < DIAGNOSTIC_FRAMES; ++i) {
        capture_step(&app);
        if (i == (JZ_BOARD_AUDIO_SAMPLE_RATE / JZ_AUDIO_FRAME_SAMPLES) - 1) {
            render(&app);
            assert(app.ui.record_seconds_left == 3);
        }
    }
    render(&app);
    assert(app.ui.record_seconds_left == 0);
    assert(app.mode == APP_PLAY && app.diagnostic_mono_ac > 1000);
    assert(app.diagnostic_reference_frames[0] == DIAGNOSTIC_FRAMES && app.diagnostic_reference_frames[1] == 0);
    for (unsigned i = 0; i < REPLAY_CUE_FRAMES; ++i) {
        playback_step(&app);
    }
    assert(app.play_at == 0);
    stub.playback_samples = stub.playback_peak = 0;
    for (unsigned i = 0; i < DIAGNOSTIC_FRAMES; ++i) {
        playback_step(&app);
    }
    assert(app.mode == APP_IDLE && strcmp(app.ui.status, "录音已回放") == 0);
    assert(stub.playback_samples == DIAGNOSTIC_FRAMES * JZ_AUDIO_FRAME_SAMPLES);
    assert(stub.playback_peak < REPLAY_PEAK_LIMIT && app.diagnostic_replay_ac > 1000);
    assert(app.diagnostic_gain > REPLAY_GAIN_UNIT && app.diagnostic_output_ac > 4000);

    stub.reference_hz = 0;
    on_touch(&app, JZ_UI_EVT_TEST_MIC, 0);
    capture_step(&app);
    const unsigned playback_starts = stub.playback_starts;
    on_touch(&app, JZ_UI_EVT_CANCEL_TEST, 0);
    assert(app.mode == APP_IDLE && app.ui.page == JZ_UI_PAGE_SETTINGS &&
           stub.playback_starts == playback_starts);
    on_touch(&app, JZ_UI_EVT_TEST_MIC, 0);
    capture_step(&app);
    finish_capture(&app);
    assert(app.diagnostic_gain == REPLAY_GAIN_UNIT);
    for (unsigned i = 0; i <= REPLAY_CUE_FRAMES; ++i) {
        playback_step(&app);
    }
    assert(app.mode == APP_IDLE && strcmp(app.ui.status, "收音太轻，请重试") == 0);
    assert(stub.playback_last_peak == 0);
    free(app.audio);

    host_saved_volume = 255;
    host_saved_mic_gain = 13;
    rebooted = (app_t){0};
    assert(initialize_app(&rebooted));
    assert(rebooted.ui.volume_percent == 90 && stub.speaker_volume == 90);
    assert(rebooted.ui.mic_gain_db == 24 && stub.mic_gain_db == 24);
    free(rebooted.audio);
}

static void test_quiet_replay_with_loud_transient(void)
{
    enum { QUIET_PEAK = 650, LOUD_PEAK = 30000, LOUD_FRAME = DIAGNOSTIC_FRAMES / 2 };
    reset_environment();
    app_t app = {0};
    assert(initialize_app(&app));
    on_touch(&app, JZ_UI_EVT_OPEN_SETTINGS, 0);
    on_touch(&app, JZ_UI_EVT_TEST_MIC, 0);
    stub.reference_hz = 800;
    for (unsigned frame = 0; frame < DIAGNOSTIC_FRAMES; ++frame) {
        stub.reference_peak = frame == LOUD_FRAME ? LOUD_PEAK : QUIET_PEAK;
        capture_step(&app);
    }
    assert(app.mode == APP_PLAY && app.diagnostic_gain > 8 * REPLAY_GAIN_UNIT);
    for (unsigned frame = 0; frame < REPLAY_CUE_FRAMES; ++frame) {
        playback_step(&app);
    }
    stub.playback_samples = stub.playback_peak = 0;
    for (unsigned frame = 0; frame < DIAGNOSTIC_FRAMES; ++frame) {
        playback_step(&app);
        if (frame == LOUD_FRAME / 2 || frame == LOUD_FRAME + LOUD_FRAME / 2) {
            assert(stub.playback_last_peak >= 10 * QUIET_PEAK);
        }
    }
    assert(app.mode == APP_IDLE && strcmp(app.ui.status, "录音已回放") == 0);
    assert(stub.playback_samples == DIAGNOSTIC_FRAMES * JZ_AUDIO_FRAME_SAMPLES);
    assert(stub.playback_peak <= REPLAY_PEAK_LIMIT);
    free(app.audio);
}

static unsigned diagnostic_replay_tone_level(unsigned frequency_hz)
{
    enum { WINDOW_SAMPLES = JZ_BOARD_AUDIO_SAMPLE_RATE / 10, SOURCE_PEAK = 1400 };
    replay_voice_filter_t filter = {0};
    const float phase_step = 6.28318530718f * (float)frequency_hz / JZ_BOARD_AUDIO_SAMPLE_RATE;
    unsigned total = 0;
    // Let the filter settle for 100 ms before measuring one equal-length window.
    for (size_t i = 0; i < 2 * WINDOW_SAMPLES; ++i) {
        const int16_t input = (int16_t)(SOURCE_PEAK * sinf((float)i * phase_step));
        const int sample = diagnostic_replay_sample(input, &filter, REPLAY_GAIN_UNIT);
        if (i >= WINDOW_SAMPLES) {
            total += (unsigned)(sample < 0 ? -sample : sample);
        }
    }
    return total / WINDOW_SAMPLES;
}

static void test_diagnostic_speech_presence_filter(void)
{
    const unsigned low_level = diagnostic_replay_tone_level(80);
    const unsigned speech_level = diagnostic_replay_tone_level(1000);
    assert(speech_level >= 1000 && 2 * speech_level >= 5 * low_level);

    // A full-scale swing after a DC offset exercises the largest limiter product.
    replay_voice_filter_t rising = { .dc_q8 = INT16_MIN * REPLAY_FILTER_SCALE };
    replay_voice_filter_t falling = { .dc_q8 = INT16_MAX * REPLAY_FILTER_SCALE };
    const int positive = diagnostic_replay_sample(INT16_MAX, &rising, REPLAY_GAIN_MAX);
    const int negative = diagnostic_replay_sample(INT16_MIN, &falling, REPLAY_GAIN_MAX);
    assert(positive >= REPLAY_PEAK_LIMIT - 100 && positive <= REPLAY_PEAK_LIMIT);
    assert(negative <= -(REPLAY_PEAK_LIMIT - 100) && negative >= -REPLAY_PEAK_LIMIT);
}

static void confirm(app_t *app, uint32_t generation, esp_err_t status)
{
    jz_ble_event_t event = {
        .type = JZ_BLE_EVENT_CONTROL_TX_DONE,
        .link.generation = generation,
        .status = status,
    };
    assert(ble_callback(&event, app));
    service_events(app);
}

static void test_handshake(void)
{
    app_t app;
    reset(&app);

    const uint8_t incompatible[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION + 1 };
    receive_hello(&app, incompatible, sizeof(incompatible));
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_HELLO_REJECT && !app.peer_ready);
    confirm(&app, 1, ESP_OK);
    assert(!app.hello_pending && !app.peer_ready);

    receive_hello(&app, hello, sizeof(hello));
    receive_hello(&app, hello, sizeof(hello));
    assert(app.control_count == 1 && app.hello_pending && !app.peer_ready);
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_HELLO && !app.peer_ready);
    assert(jz_wire_u16(stub.control + 3) == 20);
    confirm(&app, 0, ESP_OK);
    assert(!app.peer_ready && app.control_pending == JZ_NOTIFY_HELLO);
    confirm(&app, 1, ESP_OK);
    assert(app.peer_ready && !app.hello_pending && app.control_deadline == 0);
}

static void test_display_settings(void)
{
    reset_environment();
    app_t app = {0};
    assert(initialize_app(&app));
    assert(app.ui.brightness_percent == BRIGHTNESS_DEFAULT && stub.brightness == BRIGHTNESS_DEFAULT);
    assert(app.ui.screen_timeout_seconds == SCREEN_TIMEOUT_DEFAULT);
    on_touch(&app, JZ_UI_EVT_BRIGHTNESS_CHANGED, 48);
    assert(host_saved_brightness == UINT8_MAX);
    on_touch(&app, JZ_UI_EVT_OPEN_SETTINGS, 0);
    on_touch(&app, JZ_UI_EVT_BRIGHTNESS_CHANGED, 48);
    on_touch(&app, JZ_UI_EVT_BRIGHTNESS_CHANGED, 0);
    on_touch(&app, JZ_UI_EVT_TIMEOUT_CHANGED, 15);
    on_touch(&app, JZ_UI_EVT_TIMEOUT_CHANGED, 45);
    assert(stub.brightness == 48 && app.ui.brightness_percent == 48 && host_saved_brightness == 48);
    assert(app.ui.screen_timeout_seconds == 15 && host_saved_timeout == 15);

    stub.battery_charging = true;
    host_now_ms = app.dim_at - 1;
    app_step(&app);
    assert(!app.ui.screen_off && app.ui.charging);
    ++host_now_ms;
    app_step(&app);
    assert(app.ui.screen_off && stub.brightness == 0);
    on_touch(&app, JZ_UI_EVT_ACTIVITY, 0);
    assert(!app.ui.screen_off && stub.brightness == 48);
    free(app.audio);

    app_t rebooted = {0};
    assert(initialize_app(&rebooted));
    assert(rebooted.ui.brightness_percent == 48 && stub.brightness == 48);
    assert(rebooted.ui.screen_timeout_seconds == 15 && !rebooted.ui.clock_valid);
    free(rebooted.audio);
}

static void test_dashboard_and_phone_clock(void)
{
    app_t app;
    reset(&app);
    on_touch(&app, JZ_UI_EVT_TRANSLATE, 0);
    assert(app.ui.page == JZ_UI_PAGE_HOME && app.mode == APP_IDLE);
    on_touch(&app, JZ_UI_EVT_HOME_SWAP, 0);
    assert(app.ui.foreign_first);

    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    confirm(&app, 1, ESP_OK);
    on_touch(&app, JZ_UI_EVT_LINK_RETRY, 0);
    assert(app.peer_ready && !app.link_restarting);
    on_touch(&app, JZ_UI_EVT_TRANSLATE, 0);
    service_control(&app);
    assert(app.ui.page == JZ_UI_PAGE_CHAT && app.mode == APP_RECORD);
    assert(stub.control[0] == JZ_NOTIFY_BEGIN && stub.control[4] == JZ_SOURCE_TARGET);
    confirm(&app, 1, ESP_OK);
    cancel(&app, 0, "");
    on_touch(&app, JZ_UI_EVT_BACK, 0);
    on_touch(&app, JZ_UI_EVT_OPEN_SETTINGS, 0);
    on_touch(&app, JZ_UI_EVT_SYNC_CLOCK, 0);
    assert(!app.ui.clock_valid && app.control_count == 0);

    const uint8_t extended[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION,
                                 JZ_HELLO_PHONE_CLOCK | JZ_HELLO_AUTOMATIC_SOURCE };
    receive_hello(&app, extended, sizeof(extended));
    service_control(&app);
    confirm(&app, 1, ESP_OK);
    assert(app.peer_phone_clock && app.peer_automatic_source);
    // 2026-01-01 00:00 UTC with an offset of -60 minutes is Wednesday 23:00.
    uint8_t packet[] = { JZ_CMD_CLOCK_SET, 0, 0, 0, 0, 0xc4, 0xff };
    jz_wire_put_u16(packet + 1, (uint16_t)UINT32_C(1767225600));
    jz_wire_put_u16(packet + 3, (uint16_t)(UINT32_C(1767225600) >> 16));
    receive_control(&app, packet, sizeof(packet));
    assert(!app.ui.clock_valid);
    on_touch(&app, JZ_UI_EVT_SYNC_CLOCK, 0);
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_CLOCK_REQUEST && stub.control_length == 1);
    confirm(&app, 1, ESP_OK);
    receive_control(&app, packet, sizeof(packet) - 1);
    assert(!app.ui.clock_valid);
    receive_control(&app, packet, sizeof(packet));
    assert(app.ui.clock_valid && app.ui.clock_hour == 23 && app.ui.clock_minute == 0);
    assert(app.ui.clock_month == 12 && app.ui.clock_day == 31 && app.ui.clock_weekday == 3);
    assert(app.clock_request_until == 0);
    host_now_ms += 61000;
    clock_update(&app, host_now_ms);
    assert(app.ui.clock_minute == 1);
    on_touch(&app, JZ_UI_EVT_SYNC_CLOCK, 0);
    service_control(&app);
    confirm(&app, 1, ESP_OK);
    host_now_ms += CLOCK_REQUEST_TIMEOUT_MS;
    app_step(&app);
    assert(app.ui.clock_valid && app.clock_request_until == 0);
    assert(strcmp(app.ui.clock_status, "校时超时，请重试") == 0);
}

static void test_automatic_source_negotiation(void)
{
    const uint8_t extended[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION, JZ_HELLO_AUTOMATIC_SOURCE };
    const uint8_t unsupported[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION, 0x80 };
    app_t app;
    reset(&app);
    receive_hello(&app, extended, sizeof(extended));
    service_control(&app);
    assert(app.hello_pending && app.hello_automatic_source && !app.peer_automatic_source);
    assert(stub.control[0] == JZ_NOTIFY_HELLO && stub.control_length == JZ_WIRE_CONTROL_MAX);

    stub.link.generation = 2;
    sync_link(&app);
    confirm(&app, 1, ESP_OK);
    assert(!app.peer_ready && !app.peer_automatic_source && !app.hello_automatic_source);
    receive_hello(&app, extended, sizeof(extended));
    service_control(&app);
    confirm(&app, 2, ESP_OK);
    assert(automatic_source(&app));

    on_touch(&app, JZ_UI_EVT_START, 0);
    on_touch(&app, JZ_UI_EVT_SPEAK_LOCAL, 0);
    assert(app.mode == APP_IDLE);
    on_touch(&app, JZ_UI_EVT_SPEAK_AUTO, 0);
    service_control(&app);
    assert(app.mode == APP_RECORD && stub.control[0] == JZ_NOTIFY_BEGIN && stub.control[4] == JZ_SOURCE_AUTOMATIC);
    confirm(&app, 2, ESP_OK);
    cancel(&app, 0, "");

    on_touch(&app, JZ_UI_EVT_TOGGLE_DIRECTION, 0);
    assert(!automatic_source(&app));
    on_touch(&app, JZ_UI_EVT_SPEAK_AUTO, 0);
    assert(app.mode == APP_IDLE);
    on_touch(&app, JZ_UI_EVT_SPEAK_OTHER, 0);
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_BEGIN && stub.control[4] == JZ_SOURCE_TARGET);
    confirm(&app, 2, ESP_OK);
    cancel(&app, 0, "");

    // A legacy HELLO retires the feature on the same physical connection.
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    confirm(&app, 2, ESP_OK);
    assert(app.peer_ready && !app.peer_automatic_source && !app.manual_source_selected);
    on_touch(&app, JZ_UI_EVT_SPEAK_AUTO, 0);
    assert(app.mode == APP_IDLE && app.control_count == 0);

    // Unknown options are rejected without leaving the negotiated mode active.
    receive_hello(&app, extended, sizeof(extended));
    service_control(&app);
    confirm(&app, 2, ESP_OK);
    receive_hello(&app, unsupported, sizeof(unsupported));
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_HELLO_REJECT);
    confirm(&app, 2, ESP_OK);
    assert(!app.peer_ready && !app.peer_automatic_source);

    reset(&app);
    assert(!app.peer_automatic_source && !app.hello_automatic_source && !app.manual_source_selected);
}

static void test_pairing_checks_displayed_challenge(void)
{
    app_t app;
    reset(&app);
    stub.link.authenticated = false;
    stub.link.pairing_pending = true;
    stub.link.pairing_number = 7;
    service_events(&app);
    receive_hello(&app, hello, sizeof(hello));
    assert(!app.peer_ready && app.control_count == 0);
    render(&app);
    assert(app.ui.pairing_pending && app.ui.pairing_number == 7 && app.ui.pairing_token == 1);

    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, 0, &app);
    stub.link.pairing_number = 42;
    service_events(&app);
    assert(stub.pair_replies == 0);
    render(&app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, 0, &app);
    ++stub.link.generation;
    service_events(&app);
    assert(stub.pair_replies == 0);

    render(&app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, 0, &app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, 0, &app);
    service_events(&app);
    assert(stub.pair_replies == 1 && stub.pair_accepted && !app.peer_ready);
    render(&app);
    assert(!app.ui.pairing_pending);

    stub.link.pairing_pending = false;
    stub.link.authenticated = true;
    service_events(&app);
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    confirm(&app, stub.link.generation, ESP_OK);
    assert(app.peer_ready);
}

static void test_pairing_timeout_and_redacted_health(void)
{
    app_t app;
    reset(&app);
    stub.link.authenticated = false;
    stub.link.pairing_pending = true;
    stub.link.pairing_number = 913256;
    app.mode = APP_PLAY;
    service_events(&app);
    render(&app);
    assert(!app.ui.pairing_pending);
    assert(stub.pair_replies == 1 && !stub.pair_accepted && app.pairing_busy == 1 && app.mode == APP_PLAY);

    reset(&app);
    stub.link.authenticated = false;
    stub.link.pairing_pending = true;
    stub.link.pairing_number = 913256;
    service_events(&app);
    host_now_ms += PAIRING_RESPONSE_MS;
    service_events(&app);
    assert(stub.pair_replies == 1 && !stub.pair_accepted && app.pairing_timeouts == 1);
    assert(app.mode == APP_IDLE);

    strcpy(app.transcript[0].value, "private test transcript");
    app.text_ready = true;
    log_health(&app, "settings");
    assert(strstr(host_health_log, "event=settings") != NULL);
    assert(strstr(host_health_log, "pair_timeouts=1") != NULL);
    assert(strstr(host_health_log, "913256") == NULL);
    assert(strstr(host_health_log, "private test transcript") == NULL);
}

static void test_unfinished_setup_releases_link(void)
{
    app_t app;
    reset(&app);
    app.link.connected = false;
    app.link.generation = 0;
    service_events(&app);
    assert(app.link_setup_until == host_now_ms + LINK_SETUP_MS);
    host_now_ms += LINK_SETUP_MS;
    service_events(&app);
    service_control(&app);
    assert(app.link_restarting && app.setup_timeouts == 1 && stub.disconnects == 1);

    reset(&app);
    app.link.connected = false;
    service_events(&app);
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    confirm(&app, 1, ESP_OK);
    host_now_ms += LINK_SETUP_MS;
    service_events(&app);
    assert(app.peer_ready && !app.link_restarting && app.setup_timeouts == 0);
}

static void test_control_timeout_and_reconnect(void)
{
    app_t app;
    reset(&app);
    receive_hello(&app, hello, sizeof(hello));
    stub.control_result = ESP_ERR_TIMEOUT;
    service_control(&app);
    assert(stub.control_sends == 0 && app.control_count == 1);
    host_now_ms += INDICATION_TIMEOUT_MS;
    service_control(&app);
    assert(!app.peer_ready && !app.hello_pending && app.link_restarting);
    assert(app.control_count == 0 && app.control_pending == 0);
    service_control(&app);
    service_control(&app);
    assert(stub.disconnects == 1);

    stub.link.generation = 2;
    stub.control_result = ESP_OK;
    service_events(&app);
    assert(!app.link_restarting && !app.peer_ready && app.link.generation == 2);
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    host_now_ms += INDICATION_TIMEOUT_MS;
    service_control(&app);
    assert(app.link_restarting && !app.peer_ready);

    stub.link.generation = 3;
    service_events(&app);
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    confirm(&app, 3, ESP_FAIL);
    assert(app.link_restarting && !app.peer_ready);
}

static void test_disconnect_and_stale_packets(void)
{
    app_t app;
    reset(&app);
    app.ui.page = JZ_UI_PAGE_CHAT;
    app.peer_ready = true;
    app.mode = APP_RECORD;
    app.turn = 7;
    const jz_ble_event_t old_hello = {
        .type = JZ_BLE_EVENT_CONTROL_RX,
        .link = stub.link,
        .data = hello,
        .len = sizeof(hello),
    };
    assert(ble_callback(&old_hello, &app));

    ++stub.link.generation;
    service_events(&app);
    assert(app.mode == APP_IDLE && app.turn == 0 && stub.capture_stops == 1);
    assert(!app.peer_ready && !app.hello_pending && app.control_count == 0);
}

static void test_discard_only_interrupted_media(void)
{
    app_t app;
    reset(&app);
    app.peer_ready = true;
    app.ui.page = JZ_UI_PAGE_CHAT;
    app.mode = APP_PLAY;
    app.turn = 7;
    app.text_started = true;
    app.text_ready = true;
    app.replay = 1;
    app.replay_is_translation = true;
    app.uplink_credit = 10;
    app.downlink_credit = 1;
    ++stub.link.generation;
    service_events(&app);
    assert(app.mode == APP_IDLE && app.turn == 0 && app.text_ready && !app.text_started);
    assert(app.replay == 0 && !app.replay_is_translation);
    assert(app.uplink_credit == 0 && app.downlink_credit == 0);

    app.replay = 2;
    app.replay_is_translation = true;
    ++stub.link.generation;
    service_events(&app);
    assert(app.replay == 2 && app.replay_is_translation && app.text_ready);
}

static void test_urgent_events_survive_rx_flood(void)
{
    app_t app;
    reset(&app);
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);

    const jz_ble_event_t flood = {
        .type = JZ_BLE_EVENT_CONTROL_RX,
        .link = stub.link,
    };
    for (unsigned i = 0; i < BLE_QUEUE_DEPTH; ++i) {
        assert(ble_callback(&flood, &app));
    }
    assert(!ble_callback(&flood, &app));
    confirm(&app, 1, ESP_OK);
    assert(app.peer_ready && uxQueueMessagesWaiting(app.ble_events) != 0);

    app.ui.page = JZ_UI_PAGE_SETTINGS;
    app.mode = APP_RECORD;
    ui_callback(JZ_UI_EVT_BACK, 0, &app);
    service_events(&app);
    assert(app.ui.page == JZ_UI_PAGE_HOME && app.mode == APP_IDLE && stub.capture_stops == 1);
}

static void test_upload_backpressure_and_small_mtu(void)
{
    app_t app;
    reset(&app);
    app.peer_ready = true;
    app.mode = APP_UPLOAD;
    app.turn = 12;
    app.frames = 1;
    app.uplink_credit = 1;
    stub.block_audio_once = true;
    upload_step(&app);
    assert(app.sent == 0 && app.sent_offset == 0 && stub.audio_sends == 0);

    upload_step(&app);
    assert(stub.audio_sends == 11 && stub.audio_length == 19 && stub.audio[4] == 150);
    assert(jz_wire_u16(stub.audio) == 12 && jz_wire_u16(stub.audio + 2) == 0);
    assert(app.mode == APP_WAIT_RESULT && app.control_count == 1);

    const uint8_t late_credit[] = { JZ_CMD_UPLOAD_CREDIT, 12, 0, 2, 0 };
    receive_control(&app, late_credit, sizeof(late_credit));
    assert(app.turn == 12 && app.mode == APP_WAIT_RESULT);
}

static void test_full_length_upload_with_late_credit(void)
{
    app_t app;
    reset(&app);
    app.peer_ready = true;
    app.mode = APP_RECORD;
    app.turn = 11;
    app.frames = RECORD_FRAMES;
    finish_capture(&app);

    const uint8_t credit[] = { JZ_CMD_UPLOAD_CREDIT, 11, 0, 0x58, 0x02 };
    receive_control(&app, credit, sizeof(credit));
    int64_t started = host_now_ms;
    while (app.mode == APP_UPLOAD && host_now_ms - started <= TRANSFER_TOTAL_MS) {
        service_events(&app);
        if (app.mode == APP_UPLOAD) {
            upload_step(&app);
        }
        host_now_ms += 20;
    }
    assert(host_now_ms - started > TRANSFER_IDLE_MS);
    assert(app.mode == APP_WAIT_RESULT && app.sent == RECORD_FRAMES && stub.audio_sends == 6600);

    reset(&app);
    app.peer_ready = true;
    app.turn = 12;
    app.frames = 1;
    begin_transfer(&app, APP_UPLOAD);
    host_now_ms += TRANSFER_IDLE_MS;
    service_events(&app);
    assert(app.mode == APP_IDLE && app.turn == 0 && stub.audio_sends == 0);
    assert(app.outbox[app.first_control].value[0] == JZ_NOTIFY_CANCEL);
}

static void begin_result(app_t *app)
{
    app->peer_ready = true;
    app->mode = APP_WAIT_RESULT;
    app->turn = 3;
    const uint8_t lengths[] = { JZ_CMD_RESULT_LENGTHS, 3, 0, 3, 0, 2, 0 };
    receive_control(app, lengths, sizeof(lengths));
}

static void test_transcript_and_download_bounds(void)
{
    app_t app;
    reset(&app);
    begin_result(&app);
    // Split the three UTF-8 bytes for 问 across two characteristic writes.
    const uint8_t first[] = { JZ_CMD_TEXT_CHUNK, 3, 0, 0, 0, 0, 0xe9 };
    const uint8_t rest[] = { JZ_CMD_TEXT_CHUNK, 3, 0, 0, 1, 0, 0x97, 0xae };
    const uint8_t translation[] = { JZ_CMD_TEXT_CHUNK, 3, 0, 1, 0, 0, 'O', 'K' };
    receive_control(&app, first, sizeof(first));
    receive_control(&app, rest, sizeof(rest));
    assert(!app.text_ready);
    receive_control(&app, translation, sizeof(translation));
    assert(app.text_ready && strcmp(app.transcript[1].value, "OK") == 0);

    const uint8_t start[] = { JZ_CMD_PLAY_BEGIN, 3, 0, 1, 0 };
    receive_control(&app, start, sizeof(start));
    assert(app.mode == APP_DOWNLOAD && app.downlink_credit == 1);
    uint8_t frame[20] = { 3, 0, 0, 0, 0 };
    for (unsigned offset = 0; offset < 120; offset += 15) {
        host_now_ms += TRANSFER_IDLE_MS - 1;
        frame[4] = (uint8_t)offset;
        assert(host_now_ms < app.deadline);
        service_events(&app);
        receive_audio(&app, frame, sizeof(frame));
    }
    assert(app.mode == APP_IDLE && app.turn == 0 && app.text_ready && stub.playback_starts == 0);

    reset(&app);
    begin_result(&app);
    const uint8_t invalid[] = { JZ_CMD_TEXT_CHUNK, 3, 0, 0, 0, 0, 0xed, 0xa0, 0x80 };
    receive_control(&app, invalid, sizeof(invalid));
    assert(!app.text_ready && app.turn == 0 && app.mode == APP_IDLE);
}

static void test_playback_and_replay(void)
{
    app_t app;
    reset(&app);
    app.ui.page = JZ_UI_PAGE_CHAT;
    app.peer_ready = true;
    app.mode = APP_WAIT_RESULT;
    app.turn = 9;
    app.text_ready = true;
    const uint8_t start[] = { JZ_CMD_PLAY_BEGIN, 9, 0, 1, 0 };
    receive_control(&app, start, sizeof(start));
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_PLAY_CREDIT && jz_wire_u16(stub.control + 3) == 1);
    confirm(&app, 1, ESP_OK);
    uint8_t packet[20] = { 9, 0, 0, 0, 0 };
    for (size_t offset = 0; offset < JZ_AUDIO_FRAME_BYTES; offset += 15) {
        packet[4] = (uint8_t)offset;
        size_t payload = JZ_AUDIO_FRAME_BYTES - offset;
        receive_audio(&app, packet, JZ_WIRE_AUDIO_HEADER + (payload < 15 ? payload : 15));
    }
    assert(app.mode == APP_PLAY && app.replay == 1 && stub.playback_starts == 1);
    playback_step(&app);
    assert(app.mode == APP_IDLE && app.turn == 0);
    service_control(&app);
    assert(stub.control[0] == JZ_NOTIFY_DONE && jz_wire_u16(stub.control + 1) == 9);
    confirm(&app, 1, ESP_OK);
    on_touch(&app, JZ_UI_EVT_REPLAY, 0);
    playback_step(&app);
    assert(app.mode == APP_IDLE && stub.playback_starts == 2 && app.control_count == 0);
}

static void test_vad_and_audio_stop(void)
{
    app_t app;
    reset(&app);
    app.ui.page = JZ_UI_PAGE_CHAT;
    app.peer_ready = true;
    start_capture(&app, false, 0);
    stub.voice = true;
    capture_step(&app);
    stub.voice = false;
    for (unsigned i = 0; i < 45; ++i) {
        capture_step(&app);
    }
    assert(app.mode == APP_RECORD && !app.voice_seen);

    stub.voice = true;
    for (unsigned i = 0; i < VOICE_START_FRAMES; ++i) {
        capture_step(&app);
    }
    stub.voice = false;
    for (unsigned i = 0; i < 40; ++i) {
        capture_step(&app);
    }
    assert(app.mode == APP_UPLOAD && stub.capture_stops == 1);

    reset(&app);
    app.ui.page = JZ_UI_PAGE_SETTINGS;
    start_capture(&app, true, 0);
    capture_step(&app);
    stub.stop_result = ESP_FAIL;
    finish_capture(&app);
    assert(app.mode == APP_IDLE && stub.capture_stops == 1 && stub.playback_starts == 0);
}

static void test_setup_ack_at_deadline(void)
{
    app_t app;
    reset(&app);
    app.link.connected = false;
    service_events(&app);
    host_now_ms = app.link_setup_until - 1;
    receive_hello(&app, hello, sizeof(hello));
    service_control(&app);
    assert(app.control_pending == JZ_NOTIFY_HELLO);
    host_now_ms = app.link_setup_until;
    confirm(&app, stub.link.generation, ESP_OK);
    assert(app.peer_ready && app.setup_timeouts == 0 && !app.link_restarting);
}

static void receive_control_event(app_t *app, const uint8_t *value, size_t length)
{
    const jz_ble_event_t event = {
        .type = JZ_BLE_EVENT_CONTROL_RX,
        .link = stub.link,
        .data = value,
        .len = length,
    };
    assert(ble_callback(&event, app));
    service_events(app);
}

static void send_and_confirm_control(app_t *app, uint8_t opcode)
{
    service_control(app);
    assert(app->control_pending == opcode && stub.control[0] == opcode);
    confirm(app, stub.link.generation, ESP_OK);
}

static void stress_playback_turn(app_t *app)
{
    const uint16_t turn = app->turn;
    uint8_t lengths[] = { JZ_CMD_RESULT_LENGTHS, 0, 0, 1, 0, 1, 0 };
    uint8_t fragment[] = { JZ_CMD_TEXT_CHUNK, 0, 0, 0, 0, 0, 'A' };
    uint8_t play[] = { JZ_CMD_PLAY_BEGIN, 0, 0, 1, 0 };
    jz_wire_put_u16(lengths + 1, turn);
    jz_wire_put_u16(fragment + 1, turn);
    jz_wire_put_u16(play + 1, turn);
    receive_control_event(app, lengths, sizeof(lengths));
    receive_control_event(app, fragment, sizeof(fragment));
    fragment[3] = 1;
    receive_control_event(app, fragment, sizeof(fragment));
    assert(app->text_ready);
    receive_control_event(app, play, sizeof(play));
    send_and_confirm_control(app, JZ_NOTIFY_PLAY_CREDIT);

    uint8_t packet[JZ_WIRE_AUDIO_HEADER + JZ_AUDIO_FRAME_BYTES] = {0};
    jz_wire_put_u16(packet, turn);
    const size_t capacity = stub.link.max_value_len - JZ_WIRE_AUDIO_HEADER;
    for (size_t offset = 0; offset < JZ_AUDIO_FRAME_BYTES; offset += capacity) {
        packet[4] = (uint8_t)offset;
        size_t count = JZ_AUDIO_FRAME_BYTES - offset;
        const jz_ble_event_t event = {
            .type = JZ_BLE_EVENT_AUDIO_RX,
            .link = stub.link,
            .data = packet,
            .len = JZ_WIRE_AUDIO_HEADER + (count < capacity ? count : capacity),
        };
        assert(ble_callback(&event, app));
        service_events(app);
    }
    assert(app->mode == APP_PLAY);
    playback_step(app);
    assert(app->mode == APP_IDLE && app->turn == 0 && app->replay == 1);
    send_and_confirm_control(app, JZ_NOTIFY_DONE);
}

static void next_link_generation(void)
{
    stub.link.generation = stub.link.generation == UINT32_MAX ? 1 : stub.link.generation + 1;
}

static void test_mixed_operation_soak(void)
{
    enum { ROUNDS = 12000, LONG_IDLE_MS = 8 * 60 * 1000 };
    app_t app;
    reset(&app);
    jz_ble_link_t good_link = stub.link;
    stub.link = (jz_ble_link_t){ .generation = UINT32_MAX - 25 };
    service_events(&app);
    app.next_turn = UINT16_MAX - 25;
    const int64_t started = (int64_t)UINT32_MAX - 1500;
    host_now_ms = started;
    bool turn_wrapped = false;

    for (unsigned i = 0; i < ROUNDS; ++i) {
        host_now_ms += LONG_IDLE_MS;
        app_step(&app);
        assert(app.dimmed && stub.battery_reads == i + 1);
        display_active(&app);
        assert(!app.dimmed);

        const uint32_t previous_generation = stub.link.generation;
        stub.link = good_link;
        stub.link.generation = previous_generation;
        next_link_generation();
        if ((i & 4) != 0) {
            stub.link.mtu = 247;
            stub.link.max_value_len = 244;
        }
        receive_control_event(&app, hello, sizeof(hello));
        service_control(&app);
        assert(app.control_pending == JZ_NOTIFY_HELLO && !app.peer_ready);
        confirm(&app, previous_generation, ESP_OK);
        assert(!app.peer_ready);

        if (i % 4 == 3) {
            host_now_ms += INDICATION_TIMEOUT_MS;
            service_control(&app);
            service_control(&app);
            assert(app.link_restarting && !app.peer_ready);
        } else {
            confirm(&app, stub.link.generation, ESP_OK);
            assert(app.peer_ready);
            if (i % 4 == 1) {
                app.ui.page = JZ_UI_PAGE_SETTINGS;
                on_touch(&app, JZ_UI_EVT_TEST_MIC, 0);
                capture_step(&app);
                on_touch(&app, JZ_UI_EVT_STOP, 0);
                assert(app.mode == APP_PLAY && app.turn == 0);
                for (unsigned f = 0; f <= REPLAY_CUE_FRAMES; ++f) {
                    playback_step(&app);
                }
                on_touch(&app, JZ_UI_EVT_TEST_TONE, 0);
                for (unsigned f = 0; f < TONE_FRAMES; ++f) {
                    playback_step(&app);
                }
                assert(app.mode == APP_IDLE);
            } else {
                app.ui.page = JZ_UI_PAGE_CHAT;
                on_touch(&app, JZ_UI_EVT_SPEAK_LOCAL, 0);
                assert(app.mode == APP_RECORD && app.turn != 0);
                turn_wrapped |= app.turn == 1;
                send_and_confirm_control(&app, JZ_NOTIFY_BEGIN);
                capture_step(&app);
                if (i % 4 == 0) {
                    uint8_t credit[] = { JZ_CMD_UPLOAD_CREDIT, 0, 0, 2, 0 };
                    jz_wire_put_u16(credit + 1, app.turn);
                    receive_control_event(&app, credit, sizeof(credit));
                    capture_step(&app);
                    on_touch(&app, JZ_UI_EVT_STOP, 0);
                    for (unsigned step = 0; app.mode == APP_UPLOAD && step < 3; ++step) {
                        upload_step(&app);
                    }
                    assert(app.mode == APP_WAIT_RESULT);
                    send_and_confirm_control(&app, JZ_NOTIFY_CAPTURE_END);
                    stress_playback_turn(&app);
                }
            }
        }

        uint32_t generation = stub.link.generation;
        next_link_generation();
        stub.link = (jz_ble_link_t){ .generation = stub.link.generation };
        confirm(&app, generation, ESP_OK);
        assert(app.mode == APP_IDLE && app.turn == 0 && !app.peer_ready);
        assert(app.control_pending == 0 && app.control_count == 0 && !app.link_restarting);
    }

    assert(turn_wrapped);
    assert(stub.capture_stops == ROUNDS * 3 / 4);
    assert(stub.playback_starts == ROUNDS * 3 / 4 && stub.playback_stops == stub.playback_starts);
    assert(stub.disconnects == ROUNDS / 4 && app.link_recoveries == ROUNDS / 4);
    printf("Mixed soak passed (%u reconnect cycles, %u capture and %u playback operations, "
           "%lld virtual minutes).\n", ROUNDS, stub.capture_stops, stub.playback_starts,
           (long long)((host_now_ms - started) / 60000));
}

int main(void)
{
    test_handshake();
    test_display_settings();
    test_dashboard_and_phone_clock();
    test_automatic_source_negotiation();
    test_pairing_checks_displayed_challenge();
    test_pairing_timeout_and_redacted_health();
    test_unfinished_setup_releases_link();
    test_control_timeout_and_reconnect();
    test_disconnect_and_stale_packets();
    test_discard_only_interrupted_media();
    test_urgent_events_survive_rx_flood();
    test_upload_backpressure_and_small_mtu();
    test_full_length_upload_with_late_credit();
    test_transcript_and_download_bounds();
    test_playback_and_replay();
    test_vad_and_audio_stop();
    test_setup_ack_at_deadline();
    test_startup_endurance();
    test_speaker_volume_and_diagnostics();
    test_quiet_replay_with_loud_transient();
    test_diagnostic_speech_presence_filter();
    test_mixed_operation_soak();
    puts("Firmware flow regressions passed");
    return 0;
}
