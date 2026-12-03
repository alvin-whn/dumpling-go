// SPDX-License-Identifier: Apache-2.0
#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#ifdef JZ_HOST_TEST
#include "test_platform.h"
#else
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#endif

#include "jz_adpcm.h"
#include "jz_ble.h"
#include "jz_board.h"
#include "jz_ui.h"
#include "jz_wire.h"

enum {
    RECORD_FRAMES = 600,
    DIAGNOSTIC_FRAMES = 200,
    PLAY_FRAMES = 1200,
    TONE_FRAMES = 50,
    REPLAY_CUE_FRAMES = 10,
    TONE_FREQUENCY_HZ = 880,
    TONE_PEAK_PCM = 10000,
    SPEAKER_VOLUME_DEFAULT = 90,
    SPEAKER_VOLUME_MAX = 100,
    MIC_GAIN_DEFAULT_DB = 24,
    MIC_GAIN_MAX_DB = 30,
    MIC_GAIN_STEP_DB = 3,
    VOICE_MIN_AC = 380,
    REPLAY_GAIN_UNIT = 256,
    REPLAY_GAIN_MAX = 16 * REPLAY_GAIN_UNIT,
    REPLAY_TARGET_AC = 8500,
    REPLAY_LEVEL_FLOOR = 128,
    REPLAY_LEVEL_FRAMES = 12,
    REPLAY_LEVEL_MIN_FRAMES = 5,
    REPLAY_LIMIT_KNEE = 15000,
    REPLAY_PEAK_LIMIT = 21000,
    REPLAY_FILTER_SCALE = 256,
    REPLAY_DC_PERIOD = 24,
    REPLAY_BASS_PERIOD = 5,
    BLE_QUEUE_DEPTH = 40,
    TOUCH_QUEUE_DEPTH = 8,
    UPLOAD_BUDGET = 16,
    OUTBOX_DEPTH = 8,
    STARTUP_DISPLAY_ATTEMPTS = 3,
    STARTUP_DISPLAY_LOCK_MS = 1000,
    PAIRING_RESPONSE_MS = 25000,
    LINK_SETUP_MS = 60000,
    BRIGHTNESS_DEFAULT = 70,
    BRIGHTNESS_MIN = 10,
    BRIGHTNESS_MAX = 100,
    SCREEN_TIMEOUT_DEFAULT = 30,
    DIM_RETRY_MS = 5000,
    BATTERY_POLL_MS = 5000,
    CLOCK_REQUEST_TIMEOUT_MS = 5000,
    CLOCK_REFRESH_MS = 1000,
    CLOCK_PACKET_BYTES = 7,
    INDICATION_TIMEOUT_MS = 5000,
    DISCONNECT_RETRY_MS = 500,
    TRANSFER_IDLE_MS = 8000,
    TRANSFER_TOTAL_MS = 60000,
    VOICE_START_FRAMES = 3,
};

typedef enum {
    APP_IDLE,
    APP_RECORD,
    APP_UPLOAD,
    APP_WAIT_RESULT,
    APP_DOWNLOAD,
    APP_PLAY,
    APP_TONE,
} app_mode_t;

typedef struct {
    jz_ble_event_type_t type;
    uint32_t generation;
    size_t length;
    uint8_t value[JZ_BLE_MAX_VALUE_LEN];
} ble_event_t;

typedef struct {
    size_t length;
    uint8_t value[JZ_WIRE_CONTROL_MAX];
} control_t;

typedef struct {
    uint32_t generation;
    esp_err_t status;
} control_completion_t;

typedef struct {
    uint32_t generation;
    uint16_t turn;
} audio_failure_t;

typedef struct {
    jz_ui_event_t action;
    uint8_t value;
    uint32_t pairing_generation;
    uint32_t pairing_number;
} touch_event_t;

typedef struct {
    char value[JZ_WIRE_TEXT_MAX + 1];
    uint16_t size;
    uint16_t received;
} transcript_t;

typedef struct {
    int32_t dc_q8;
    int32_t bass_q8;
    int32_t upper_q8;
} replay_voice_filter_t;

typedef struct {
    TaskHandle_t task;
    QueueHandle_t ble_events;
    QueueHandle_t touches;
    QueueHandle_t control_completions;
    QueueHandle_t audio_failures;
    nvs_handle_t settings;
    jz_ui_state_t ui;
    jz_ble_link_t link;
    app_mode_t mode;
    bool ui_dirty;
    bool ble_enabled;
    bool peer_ready;
    bool hello_pending;
    bool hello_automatic_source;
    bool peer_automatic_source;
    bool hello_phone_clock;
    bool peer_phone_clock;
    bool manual_source_selected;
    bool link_restarting;
    bool dimmed;
    bool pairing_submitted;
    int64_t dim_at;
    int64_t battery_at;
    int64_t clock_request_until;
    int64_t clock_received_at;
    int64_t clock_refresh_at;
    uint32_t clock_epoch;
    int16_t clock_offset_minutes;
    int64_t deadline;
    int64_t transfer_limit;
    int64_t disconnect_at;
    int64_t pairing_until;
    int64_t link_setup_until;
    /* Accessed only under the LVGL display lock. */
    uint32_t displayed_pairing_generation;
    uint32_t displayed_pairing_number;

    atomic_uint touch_overruns;
    atomic_uint ble_overruns;
    unsigned audio_faults;
    unsigned link_recoveries;
    unsigned pairing_timeouts;
    unsigned pairing_busy;
    unsigned setup_timeouts;

    control_t outbox[OUTBOX_DEPTH];
    size_t first_control;
    size_t control_count;
    uint8_t control_pending;
    int64_t control_deadline;

    uint16_t turn;
    uint16_t next_turn;
    bool text_started;
    bool text_ready;
    transcript_t transcript[2];

    uint8_t (*audio)[JZ_AUDIO_FRAME_BYTES];
    int16_t pcm[JZ_AUDIO_FRAME_SAMPLES];
    uint16_t frames;
    uint16_t sent;
    uint16_t uplink_credit;
    uint8_t sent_offset;
    bool voice_seen;
    unsigned voiced_frames;
    unsigned quiet_frames;
    jz_board_capture_stats_t diagnostic_input;
    unsigned diagnostic_mono_ac;
    unsigned diagnostic_voice_frames;
    unsigned diagnostic_reference_frames[2];
    unsigned diagnostic_replay_ac;
    unsigned diagnostic_output_ac;
    unsigned diagnostic_gain;
    unsigned diagnostic_level_ac;
    replay_voice_filter_t diagnostic_filter;
    uint8_t diagnostic_cue_at;

    uint16_t expected;
    uint16_t downlink_credit;
    uint8_t received_offset;
    uint16_t replay;
    uint16_t play_at;
    bool replay_is_translation;
} app_t;

static const char *const TAG = "dumpling_go";
static const char *const SETTINGS_NAMESPACE = "jz_settings";
static const char *const SPEAKER_VOLUME_KEY = "speaker_volume";
static const char *const MIC_GAIN_KEY = "mic_gain_db";
static const char *const BRIGHTNESS_KEY = "brightness_pct";
static const char *const SCREEN_TIMEOUT_KEY = "screen_off_s";

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void show_status(app_t *app, const char *text)
{
    app->ui.status = text;
    app->ui_dirty = true;
}

static bool valid_screen_timeout(uint8_t seconds)
{
    return seconds == 15 || seconds == 30 || seconds == 60 || seconds == 120;
}

static uint8_t load_setting(nvs_handle_t settings, const char *key,
                            uint8_t fallback, uint8_t min, uint8_t max, uint8_t step)
{
    uint8_t saved;
    esp_err_t err = nvs_get_u8(settings, key, &saved);
    if (err == ESP_OK && saved >= min && saved <= max && (saved - min) % step == 0) {
        return saved;
    }
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Invalid or unreadable device setting: %s", key);
    }
    return fallback;
}

static void load_settings(app_t *app)
{
    esp_err_t err = nvs_open(SETTINGS_NAMESPACE, NVS_READWRITE, &app->settings);
    if (err != ESP_OK) {
        app->settings = 0;
        ESP_LOGW(TAG, "Could not open device settings: %s", esp_err_to_name(err));
        return;
    }
    app->ui.volume_percent = load_setting(app->settings, SPEAKER_VOLUME_KEY,
        SPEAKER_VOLUME_DEFAULT, 0, SPEAKER_VOLUME_MAX, 1);
    app->ui.mic_gain_db = load_setting(app->settings, MIC_GAIN_KEY,
        MIC_GAIN_DEFAULT_DB, 0, MIC_GAIN_MAX_DB, MIC_GAIN_STEP_DB);
    app->ui.brightness_percent = load_setting(app->settings, BRIGHTNESS_KEY,
        BRIGHTNESS_DEFAULT, BRIGHTNESS_MIN, BRIGHTNESS_MAX, 1);
    uint8_t timeout = load_setting(app->settings, SCREEN_TIMEOUT_KEY, SCREEN_TIMEOUT_DEFAULT, 15, 120, 1);
    app->ui.screen_timeout_seconds = valid_screen_timeout(timeout) ? timeout : SCREEN_TIMEOUT_DEFAULT;
}

static void save_setting(app_t *app, const char *key, uint8_t value)
{
    if (app->settings == 0) {
        return;
    }
    esp_err_t err = nvs_set_u8(app->settings, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(app->settings);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save %s: %s", key, esp_err_to_name(err));
    }
}

static void update_audio_setting(app_t *app, bool speaker, uint8_t value)
{
    uint8_t *current = speaker ? &app->ui.volume_percent : &app->ui.mic_gain_db;
    if (*current == value) {
        return;
    }
    const char *key = speaker ? SPEAKER_VOLUME_KEY : MIC_GAIN_KEY;
    esp_err_t err = speaker ? jz_board_playback_set_volume(value) : jz_board_capture_set_gain(value);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not change %s: %s", key, esp_err_to_name(err));
        app->ui_dirty = true;
        return;
    }
    *current = value;
    app->ui_dirty = true;
    ESP_LOGI(TAG, "Audio setting %s set to %u", key, (unsigned)value);
    save_setting(app, key, value);
}

static bool pairing_visible(const app_t *app)
{
    return app->link.pairing_pending && !app->pairing_submitted &&
           !app->link_restarting && app->mode == APP_IDLE;
}

static void log_health(const app_t *app, const char *event)
{
    ESP_LOGI("jz_health",
             "event=%s version=%s reset=%d uptime_ms=%lld heap_min=%u psram_free=%u "
             "stack_min=%u ble=%d authenticated=%d ready=%d audio_faults=%u reconnects=%u "
             "pair_timeouts=%u pair_busy=%u setup_timeouts=%u touch_overruns=%u ble_overruns=%u",
             event, esp_app_get_description()->version, (int)esp_reset_reason(),
             (long long)now_ms(),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)uxTaskGetStackHighWaterMark(NULL),
             app->ble_enabled, app->link.authenticated, app->peer_ready, app->audio_faults,
             app->link_recoveries, app->pairing_timeouts, app->pairing_busy, app->setup_timeouts,
             atomic_load_explicit(&app->touch_overruns, memory_order_relaxed),
             atomic_load_explicit(&app->ble_overruns, memory_order_relaxed));
}

static void render(app_t *app)
{
    unsigned record_seconds = 0;
    if (app->mode == APP_RECORD && app->turn == 0 && app->frames < DIAGNOSTIC_FRAMES) {
        const unsigned frames_per_second = JZ_BOARD_AUDIO_SAMPLE_RATE / JZ_AUDIO_FRAME_SAMPLES;
        record_seconds = (DIAGNOSTIC_FRAMES - app->frames + frames_per_second - 1) / frames_per_second;
    }
    if (record_seconds != app->ui.record_seconds_left) {
        app->ui.record_seconds_left = (uint8_t)record_seconds;
        app->ui_dirty = true;
    }
    if (!app->ui_dirty || !jz_board_display_lock(25)) {
        return;
    }
    app->ui.phase = JZ_UI_PHASE_IDLE;
    switch (app->mode) {
    case APP_RECORD:
        app->ui.phase = JZ_UI_PHASE_RECORDING;
        break;
    case APP_UPLOAD:
    case APP_WAIT_RESULT:
    case APP_DOWNLOAD:
        app->ui.phase = JZ_UI_PHASE_PROCESSING;
        break;
    case APP_PLAY:
    case APP_TONE:
        app->ui.phase = JZ_UI_PHASE_PLAYING;
        break;
    default:
        break;
    }
    app->ui.connected = app->peer_ready;
    app->ui.supports_automatic_source = app->peer_ready && app->peer_automatic_source;
    app->ui.automatic_source = app->ui.supports_automatic_source && !app->manual_source_selected;
    app->ui.can_replay = app->mode == APP_IDLE && app->replay > 0 && app->replay_is_translation;
    app->ui.original = app->text_ready ? app->transcript[0].value : NULL;
    app->ui.translated = app->text_ready ? app->transcript[1].value : NULL;
    app->ui.pairing_pending = pairing_visible(app);
    app->displayed_pairing_generation = app->ui.pairing_pending ? app->link.generation : 0;
    app->displayed_pairing_number = app->ui.pairing_pending ? app->link.pairing_number : 0;
    app->ui.pairing_token = app->displayed_pairing_generation;
    app->ui.pairing_number = app->displayed_pairing_number;
    jz_ui_set_state(&app->ui);
    jz_board_display_unlock();
    app->ui_dirty = false;
}

static void display_active(app_t *app)
{
    const uint8_t timeout = app->ui.screen_timeout_seconds ? app->ui.screen_timeout_seconds : SCREEN_TIMEOUT_DEFAULT;
    const uint8_t brightness = app->ui.brightness_percent ? app->ui.brightness_percent : BRIGHTNESS_DEFAULT;
    app->dim_at = now_ms() + timeout * 1000;
    if (app->dimmed && jz_board_display_set_brightness(brightness) == ESP_OK) {
        app->dimmed = false;
        app->ui.screen_off = false;
        app->ui_dirty = true;
    }
}

static void update_display_setting(app_t *app, bool brightness, uint8_t value)
{
    uint8_t *current = brightness ? &app->ui.brightness_percent : &app->ui.screen_timeout_seconds;
    if (*current == value) {
        return;
    }
    if (brightness) {
        if (value < BRIGHTNESS_MIN || value > BRIGHTNESS_MAX ||
            jz_board_display_set_brightness(value) != ESP_OK) {
            app->ui_dirty = true;
            return;
        }
    } else if (!valid_screen_timeout(value)) {
        return;
    }
    *current = value;
    display_active(app);
    app->ui_dirty = true;
    save_setting(app, brightness ? BRIGHTNESS_KEY : SCREEN_TIMEOUT_KEY, value);
}

static void battery_update(app_t *app)
{
    jz_board_battery_t battery = { .percent = -1 };
    if (jz_board_battery_read(&battery) != ESP_OK) {
        battery.percent = -1;
    }
    const bool charging = battery.present && battery.charging;
    if (app->ui.battery_percent != battery.percent || app->ui.charging != charging) {
        app->ui.battery_percent = (int8_t)battery.percent;
        app->ui.charging = charging;
        app->ui_dirty = true;
    }
    app->battery_at = now_ms();
}

static void clear_controls(app_t *app)
{
    app->control_count = 0;
    app->first_control = 0;
    app->control_pending = 0;
    app->control_deadline = 0;
    app->hello_pending = false;
    app->hello_automatic_source = false;
    app->hello_phone_clock = false;
}

static bool link_usable(const jz_ble_link_t *link)
{
    return link->connected && link->encrypted && link->authenticated && link->control_subscribed &&
           link->audio_subscribed && link->max_value_len >= JZ_WIRE_CONTROL_MAX &&
           link->max_value_len <= JZ_BLE_MAX_VALUE_LEN;
}

static const char *connection_status(const app_t *app, const char *ready)
{
    if (!app->ble_enabled) {
        return "蓝牙启动失败，请重启";
    }
    if (app->link_restarting) {
        return "蓝牙连接异常，请重连";
    }
    if (app->hello_pending) {
        return "正在连接手机";
    }
    return app->peer_ready ? ready : "等待手机连接";
}

static bool automatic_source(const app_t *app)
{
    return app->peer_ready && app->peer_automatic_source && !app->manual_source_selected;
}

static const char *chat_ready_status(const app_t *app)
{
    return automatic_source(app) ? "点开始说话" : "选择说话方向";
}

static bool put_control(app_t *app, const uint8_t *value, size_t length)
{
    if (!link_usable(&app->link) || app->link_restarting || app->control_count == OUTBOX_DEPTH ||
        length == 0 || length > JZ_WIRE_CONTROL_MAX) {
        return false;
    }
    size_t tail = (app->first_control + app->control_count) % OUTBOX_DEPTH;
    app->outbox[tail].length = length;
    memcpy(app->outbox[tail].value, value, length);
    ++app->control_count;
    if (!app->control_deadline) {
        app->control_deadline = now_ms() + INDICATION_TIMEOUT_MS;
    }
    return true;
}

static void set_clock_status(app_t *app, const char *status)
{
    app->ui.clock_status = status;
    app->ui_dirty = true;
}

static void clock_update(app_t *app, int64_t at)
{
    if (!app->ui.clock_valid || at < app->clock_refresh_at) {
        return;
    }
    app->clock_refresh_at = at + CLOCK_REFRESH_MS;
    int64_t elapsed_seconds = (at - app->clock_received_at) / 1000;
    time_t local_time = (time_t)((int64_t)app->clock_epoch + elapsed_seconds +
                                app->clock_offset_minutes * 60);
    const struct tm *date = gmtime(&local_time);
    if (date == NULL) {
        app->ui.clock_valid = false;
        set_clock_status(app, "时间无效，请重新校时");
        return;
    }
    if (app->ui.clock_hour != date->tm_hour || app->ui.clock_minute != date->tm_min ||
        app->ui.clock_day != date->tm_mday || app->ui.clock_month != date->tm_mon + 1 ||
        app->ui.clock_weekday != date->tm_wday) {
        app->ui.clock_hour = (uint8_t)date->tm_hour;
        app->ui.clock_minute = (uint8_t)date->tm_min;
        app->ui.clock_month = (uint8_t)(date->tm_mon + 1);
        app->ui.clock_day = (uint8_t)date->tm_mday;
        app->ui.clock_weekday = (uint8_t)date->tm_wday;
        app->ui_dirty = true;
    }
}

static void request_phone_clock(app_t *app)
{
    if (!app->peer_ready) {
        set_clock_status(app, "请先连接手机");
    } else if (!app->peer_phone_clock) {
        set_clock_status(app, "手机 App 暂不支持校时");
    } else if (app->clock_request_until == 0) {
        const uint8_t request = JZ_NOTIFY_CLOCK_REQUEST;
        if (put_control(app, &request, sizeof(request))) {
            app->clock_request_until = now_ms() + CLOCK_REQUEST_TIMEOUT_MS;
            set_clock_status(app, "等待手机校时");
        } else {
            set_clock_status(app, "蓝牙暂忙，请重试");
        }
    }
}

static void receive_phone_clock(app_t *app, const uint8_t *value, size_t size)
{
    int64_t at = now_ms();
    if (!app->peer_ready || !app->peer_phone_clock || !link_usable(&app->link) ||
        app->clock_request_until == 0 || at >= app->clock_request_until ||
        size != CLOCK_PACKET_BYTES) {
        return;
    }
    uint32_t epoch = jz_wire_u32(value + 1);
    uint16_t wire_offset = jz_wire_u16(value + 5);
    int32_t offset = wire_offset <= INT16_MAX ? (int32_t)wire_offset : (int32_t)wire_offset - 65536;
    /* Accept contemporary clocks from 2020 to 2100 and valid UTC offsets. */
    if (epoch < UINT32_C(1577836800) || epoch >= UINT32_C(4102444800) ||
        offset < -720 || offset > 840) {
        return;
    }
    app->clock_request_until = 0;
    app->clock_epoch = epoch;
    app->clock_offset_minutes = (int16_t)offset;
    app->clock_received_at = at;
    app->clock_refresh_at = at;
    app->ui.clock_valid = true;
    set_clock_status(app, "已从手机校时");
    clock_update(app, at);
}

static bool put_turn_value(app_t *app, uint8_t opcode, uint16_t number)
{
    uint8_t value[5] = { opcode };
    jz_wire_put_u16(value + 1, app->turn);
    jz_wire_put_u16(value + 3, number);
    return put_control(app, value, sizeof(value));
}

static void clear_media(app_t *app)
{
    app->frames = 0;
    app->sent = 0;
    app->uplink_credit = 0;
    app->sent_offset = 0;
    app->voice_seen = false;
    app->voiced_frames = 0;
    app->quiet_frames = 0;
    app->expected = 0;
    app->downlink_credit = 0;
    app->received_offset = 0;
    app->replay = 0;
    app->play_at = 0;
    app->replay_is_translation = false;
}

static void stop_audio(app_t *app)
{
    esp_err_t err = ESP_OK;
    if (app->mode == APP_RECORD) {
        err = jz_board_capture_stop();
    } else if (app->mode == APP_PLAY || app->mode == APP_TONE) {
        err = jz_board_playback_stop();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not stop audio: %s", esp_err_to_name(err));
        ++app->audio_faults;
    }
}

static void cancel(app_t *app, uint8_t reason, const char *status)
{
    stop_audio(app);
    if (reason == JZ_CANCEL_AUDIO) {
        ++app->audio_faults;
    }
    if (app->turn != 0 && reason != 0) {
        uint8_t value[4] = { JZ_NOTIFY_CANCEL, 0, 0, reason };
        jz_wire_put_u16(value + 1, app->turn);
        if (!put_control(app, value, sizeof(value))) {
            ESP_LOGW(TAG, "Cancel notification unavailable");
        }
    }
    if (app->turn != 0) {
        clear_media(app);
        app->text_started = false;
    }
    app->turn = 0;
    app->mode = APP_IDLE;
    app->deadline = 0;
    app->transfer_limit = 0;
    display_active(app);
    show_status(app, status);
}

static void session_lost(app_t *app, const char *status)
{
    app->peer_ready = false;
    app->peer_automatic_source = false;
    app->peer_phone_clock = false;
    if (app->clock_request_until != 0) {
        app->clock_request_until = 0;
        set_clock_status(app, "连接已断开，请重新校时");
    }
    app->manual_source_selected = false;
    clear_controls(app);
    if (app->turn != 0) {
        cancel(app, 0, status);
    } else if (app->mode == APP_IDLE && app->ui.page != JZ_UI_PAGE_SETTINGS) {
        show_status(app, status);
    }
    app->ui_dirty = true;
}

static void request_link_recovery(app_t *app, const char *status)
{
    ++app->link_recoveries;
    app->link_restarting = true;
    app->disconnect_at = now_ms();
    session_lost(app, status);
}

static void reconnect_after_control_failure(app_t *app, esp_err_t error)
{
    ESP_LOGW(TAG, "BLE control failed: %s", esp_err_to_name(error));
    request_link_recovery(app, "蓝牙连接异常，请重连");
}

static void sync_link(app_t *app)
{
    jz_ble_link_t link;
    if (!app->ble_enabled || jz_ble_get_link(&link) != ESP_OK) {
        return;
    }
    const bool generation_changed = link.generation != app->link.generation;
    const bool challenge_changed = link.pairing_pending != app->link.pairing_pending ||
        (link.pairing_pending && (generation_changed ||
                                  link.pairing_number != app->link.pairing_number));
    bool had_session = app->peer_ready || app->hello_pending;
    if (generation_changed || (had_session && !link_usable(&link))) {
        if (generation_changed || !link.connected) {
            app->link_restarting = false;
        }
        const char *status = "等待手机连接";
        if (app->turn != 0) {
            status = app->text_ready ? "连接已断开，译文仍可查看" : "连接已断开，本句已取消";
        }
        session_lost(app, status);
    }
    if (generation_changed || link.connected != app->link.connected) {
        app->link_setup_until = link.connected ? now_ms() + LINK_SETUP_MS : 0;
    }
    app->link = link;
    if (challenge_changed) {
        app->pairing_submitted = false;
        app->pairing_until = link.pairing_pending ? now_ms() + PAIRING_RESPONSE_MS : 0;
        if (pairing_visible(app)) {
            display_active(app);
        }
        app->ui_dirty = true;
    }
}

static bool reply_to_pairing(app_t *app, bool accepted)
{
    esp_err_t result = jz_ble_confirm_pairing(app->link.generation, app->link.pairing_number, accepted);
    if (result != ESP_OK) {
        return false;
    }
    app->pairing_submitted = true;
    app->ui_dirty = true;
    return true;
}

static void service_pairing(app_t *app)
{
    if (!app->link.pairing_pending || app->pairing_submitted) {
        return;
    }
    if (app->mode != APP_IDLE) {
        // A new peer must not interrupt a local recording or replay. Reject it
        // immediately so the phone can retry after the device returns to idle.
        if (reply_to_pairing(app, false)) {
            ++app->pairing_busy;
            ESP_LOGI(TAG, "Pairing declined while audio is active");
        }
    } else if (now_ms() >= app->pairing_until) {
        if (reply_to_pairing(app, false)) {
            ++app->pairing_timeouts;
            show_status(app, "配对超时，请重试");
        }
    }
}

static void service_link_setup_deadline(app_t *app)
{
    if (!app->link_restarting && !app->peer_ready && app->link_setup_until && now_ms() >= app->link_setup_until) {
        ++app->setup_timeouts;
        request_link_recovery(app, "连接准备超时，请重试");
    }
}

static void service_control(app_t *app)
{
    int64_t now = now_ms();
    if (app->link_restarting) {
        if (app->link.connected && now >= app->disconnect_at) {
            jz_ble_disconnect(app->link.generation);
            app->disconnect_at = now + DISCONNECT_RETRY_MS;
        }
        return;
    }
    if (app->control_deadline && now >= app->control_deadline) {
        reconnect_after_control_failure(app, ESP_ERR_TIMEOUT);
        return;
    }
    if (app->control_pending || app->control_count == 0) {
        return;
    }
    control_t *message = &app->outbox[app->first_control];
    esp_err_t err = jz_ble_send_control(app->link.generation, message->value, message->length);
    if (err == ESP_ERR_TIMEOUT) {
        return;
    }
    if (err != ESP_OK) {
        reconnect_after_control_failure(app, err);
        return;
    }
    app->control_pending = message->value[0];
    app->control_deadline = now + INDICATION_TIMEOUT_MS;
    app->first_control = (app->first_control + 1) % OUTBOX_DEPTH;
    --app->control_count;
}

static void begin_transfer(app_t *app, app_mode_t mode)
{
    int64_t now = now_ms();
    app->mode = mode;
    app->deadline = now + TRANSFER_IDLE_MS;
    app->transfer_limit = now + TRANSFER_TOTAL_MS;
}

static void start_capture(app_t *app, bool is_local_test, uint8_t source)
{
    if (app->mode != APP_IDLE) {
        return;
    }
    if (!is_local_test && !app->peer_ready) {
        show_status(app, connection_status(app, chat_ready_status(app)));
        return;
    }
    if (!is_local_test && (source > JZ_SOURCE_AUTOMATIC ||
                           (source == JZ_SOURCE_AUTOMATIC && !automatic_source(app)))) {
        return;
    }
    if (app->audio == NULL) {
        show_status(app, "音频内存不足");
        return;
    }
    esp_err_t err = jz_board_capture_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Capture start failed: %s", esp_err_to_name(err));
        ++app->audio_faults;
        show_status(app, "麦克风启动失败");
        return;
    }

    clear_media(app);
    app->mode = APP_RECORD;
    app->deadline = now_ms() + 15000;
    if (is_local_test) {
        app->diagnostic_input = (jz_board_capture_stats_t){0};
        app->diagnostic_mono_ac = 0;
        app->diagnostic_voice_frames = 0;
        memset(app->diagnostic_reference_frames, 0, sizeof(app->diagnostic_reference_frames));
        show_status(app, "正在录音，约 4 秒后回放");
        return;
    }

    if (++app->next_turn == 0) {
        ++app->next_turn;
    }
    app->turn = app->next_turn;
    app->text_started = false;
    app->text_ready = false;

    uint8_t value[5] = { JZ_NOTIFY_BEGIN, 0, 0, (uint8_t)app->ui.language, source };
    jz_wire_put_u16(value + 1, app->turn);
    if (!put_control(app, value, sizeof(value))) {
        cancel(app, JZ_CANCEL_LINK, "蓝牙暂忙，请重试");
        return;
    }
    show_status(app, "正在聆听");
}

static void start_playback(app_t *app, bool tone)
{
    esp_err_t err = jz_board_playback_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Playback start failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "扬声器启动失败");
        return;
    }
    app->play_at = 0;
    app->diagnostic_cue_at = 0;
    app->diagnostic_replay_ac = 0;
    app->diagnostic_output_ac = 0;
    app->diagnostic_filter = (replay_voice_filter_t){0};
    app->mode = tone ? APP_TONE : APP_PLAY;
    app->deadline = now_ms() + 30000;
    app->transfer_limit = 0;
    show_status(app, tone ? "正在播放测试音" : "正在播报");
}

static int32_t shape_diagnostic_replay_sample(int16_t sample, replay_voice_filter_t *filter)
{
    const int32_t input = (int32_t)sample * REPLAY_FILTER_SCALE;
    // Remove rumble, give consonants more weight, and smooth the top of the band.
    // Keep the filter continuous across the 20 ms ADPCM frames.
    filter->dc_q8 += (input - filter->dc_q8) / REPLAY_DC_PERIOD;
    const int32_t clean = input - filter->dc_q8;
    filter->bass_q8 += (clean - filter->bass_q8) / REPLAY_BASS_PERIOD;
    const int32_t presence = clean + 2 * (clean - filter->bass_q8);
    filter->upper_q8 += 3 * (presence - filter->upper_q8) / 4;
    return filter->upper_q8 / REPLAY_FILTER_SCALE;
}

static unsigned diagnostic_replay_gain(app_t *app)
{
    unsigned loudest[REPLAY_LEVEL_FRAMES] = {0};
    unsigned active_frames = 0;
    replay_voice_filter_t filter = {0};
    app->diagnostic_level_ac = 0;
    for (uint16_t frame = 0; frame < app->frames; ++frame) {
        if (!jz_adpcm_decode(app->audio[frame], app->pcm)) {
            return REPLAY_GAIN_UNIT;
        }
        unsigned total = 0;
        for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
            const int32_t sample = shape_diagnostic_replay_sample(app->pcm[i], &filter);
            total += (unsigned)(sample < 0 ? -sample : sample);
        }
        unsigned level = total / JZ_AUDIO_FRAME_SAMPLES;
        if (level < REPLAY_LEVEL_FLOOR) {
            continue;
        }
        ++active_frames;
        for (size_t i = 0; i < REPLAY_LEVEL_FRAMES && level > loudest[REPLAY_LEVEL_FRAMES - 1]; ++i) {
            if (level > loudest[i]) {
                const unsigned displaced = loudest[i];
                loudest[i] = level;
                level = displaced;
            }
        }
    }
    if (active_frames < REPLAY_LEVEL_MIN_FRAMES) {
        return REPLAY_GAIN_UNIT;
    }
    // For normal-length clips, use the level sustained by roughly 240 ms of
    // audio. For a short clip, use its active-frame median instead.
    const unsigned rank = active_frames >= REPLAY_LEVEL_FRAMES ? REPLAY_LEVEL_FRAMES - 1 : active_frames / 2;
    app->diagnostic_level_ac = loudest[rank];
    if (app->diagnostic_level_ac >= REPLAY_TARGET_AC) {
        return REPLAY_GAIN_UNIT;
    }
    const unsigned gain = REPLAY_TARGET_AC * REPLAY_GAIN_UNIT / app->diagnostic_level_ac;
    return gain < REPLAY_GAIN_MAX ? gain : REPLAY_GAIN_MAX;
}

static int16_t diagnostic_replay_sample(int16_t sample, replay_voice_filter_t *filter, unsigned gain)
{
    const int32_t output = shape_diagnostic_replay_sample(sample, filter) * (int32_t)gain / REPLAY_GAIN_UNIT;
    unsigned magnitude = (unsigned)(output < 0 ? -output : output);
    if (magnitude > REPLAY_LIMIT_KNEE) {
        const unsigned excess = magnitude - REPLAY_LIMIT_KNEE;
        const unsigned headroom = REPLAY_PEAK_LIMIT - REPLAY_LIMIT_KNEE;
        magnitude = REPLAY_LIMIT_KNEE + (unsigned)((uint64_t)headroom * excess / (headroom + excess));
    }
    return (int16_t)(output < 0 ? -(int32_t)magnitude : (int32_t)magnitude);
}

static void finish_capture(app_t *app)
{
    esp_err_t err = jz_board_capture_stop();
    app->mode = APP_IDLE;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Capture stop failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "录音结束失败，请重试");
        return;
    }
    if (app->frames == 0) {
        cancel(app, JZ_CANCEL_USER, "录音太短，请重试");
        return;
    }
    if (app->turn == 0) {
        ESP_LOGI(TAG, "Local mic: frames=%u gain_db=%u left_ac=%u right_ac=%u mono_ac=%u "
                 "voice_level_frames=%u left_clipped=%u right_clipped=%u ref_800_frames=%u ref_1500_frames=%u",
                 (unsigned)app->frames, (unsigned)app->ui.mic_gain_db,
                 app->diagnostic_input.left_ac, app->diagnostic_input.right_ac,
                 app->diagnostic_mono_ac, app->diagnostic_voice_frames,
                 (unsigned)app->diagnostic_input.left_clipped, (unsigned)app->diagnostic_input.right_clipped,
                 app->diagnostic_reference_frames[0], app->diagnostic_reference_frames[1]);
        app->replay = app->frames;
        app->diagnostic_gain = diagnostic_replay_gain(app);
        start_playback(app, false);
        return;
    }
    begin_transfer(app, APP_UPLOAD);
    show_status(app, "正在传输");
}

static unsigned frame_ac_level(const int16_t samples[JZ_AUDIO_FRAME_SAMPLES])
{
    int32_t sum = 0;
    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        sum += samples[i];
    }
    int32_t mean = sum / JZ_AUDIO_FRAME_SAMPLES;
    int32_t energy = 0;
    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        int32_t delta = (int32_t)samples[i] - mean;
        energy += delta >= 0 ? delta : -delta;
    }
    return (unsigned)(energy / JZ_AUDIO_FRAME_SAMPLES);
}

/* Goertzel analysis of two optional acoustic reference tones. Log only counts
 * of frames dominated by a test frequency, with no raw microphone data. */
static void count_reference_frames(app_t *app)
{
    // Twice cosine of 2πf/fs for 800 Hz and 1500 Hz on the 16 kHz stream.
    const float coeff[] = { 1.90211303f, 1.66293922f };
    float previous[2] = {0};
    float previous2[2] = {0};
    int32_t sum = 0;
    float squared = 0.0f;
    for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
        const float sample = app->pcm[i];
        sum += app->pcm[i];
        squared += sample * sample;
        for (size_t j = 0; j < 2; ++j) {
            const float state = sample + coeff[j] * previous[j] - previous2[j];
            previous2[j] = previous[j];
            previous[j] = state;
        }
    }
    // Both tones fall exactly on DFT bins. De-mean the total energy so DC
    // cannot dominate the comparison. Require a majority of energy in one bin.
    const float threshold = 0.30f * (squared * JZ_AUDIO_FRAME_SAMPLES - (float)sum * sum);
    for (size_t j = 0; j < 2; ++j) {
        const float power = previous[j] * previous[j] + previous2[j] * previous2[j]
                            - coeff[j] * previous[j] * previous2[j];
        if (power > threshold) {
            ++app->diagnostic_reference_frames[j];
        }
    }
}

static void capture_step(app_t *app)
{
    const bool diagnostic = app->turn == 0;
    jz_board_capture_stats_t input;
    esp_err_t err = diagnostic
        ? jz_board_capture_read_with_stats(app->pcm, JZ_AUDIO_FRAME_SAMPLES, &input)
        : jz_board_capture_read(app->pcm, JZ_AUDIO_FRAME_SAMPLES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Microphone read failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "读取麦克风失败");
        return;
    }
    jz_adpcm_encode(app->pcm, app->audio[app->frames++]);
    unsigned level = frame_ac_level(app->pcm);
    if (diagnostic) {
        if (input.left_ac > app->diagnostic_input.left_ac) {
            app->diagnostic_input.left_ac = input.left_ac;
        }
        if (input.right_ac > app->diagnostic_input.right_ac) {
            app->diagnostic_input.right_ac = input.right_ac;
        }
        app->diagnostic_input.left_clipped += input.left_clipped;
        app->diagnostic_input.right_clipped += input.right_clipped;
        if (level > app->diagnostic_mono_ac) {
            app->diagnostic_mono_ac = level;
        }
        app->diagnostic_voice_frames += level >= VOICE_MIN_AC;
        if (level >= VOICE_MIN_AC) {
            count_reference_frames(app);
        }
    } else {
        if (level >= VOICE_MIN_AC) {
            if (app->voiced_frames < VOICE_START_FRAMES) {
                ++app->voiced_frames;
            }
            app->voice_seen |= app->voiced_frames == VOICE_START_FRAMES;
            app->quiet_frames = 0;
        } else {
            app->voiced_frames = 0;
            if (app->voice_seen) {
                ++app->quiet_frames;
            }
        }
    }
    if (app->frames == (diagnostic ? DIAGNOSTIC_FRAMES : RECORD_FRAMES) ||
        (app->frames >= 30 && app->quiet_frames >= 40)) {
        finish_capture(app);
    }
}

static void upload_step(app_t *app)
{
    if (app->turn == 0 || app->control_pending || app->control_count > 0) {
        return;
    }
    for (unsigned packets = 0; packets < UPLOAD_BUDGET &&
         app->sent < app->frames && app->sent < app->uplink_credit; ++packets) {
        uint8_t packet[JZ_BLE_MAX_VALUE_LEN];
        size_t remaining = JZ_AUDIO_FRAME_BYTES - app->sent_offset;
        size_t chunk = app->link.max_value_len - JZ_WIRE_AUDIO_HEADER;
        if (chunk > remaining) {
            chunk = remaining;
        }
        jz_wire_put_u16(packet, app->turn);
        jz_wire_put_u16(packet + 2, app->sent);
        packet[4] = app->sent_offset;
        memcpy(packet + JZ_WIRE_AUDIO_HEADER, app->audio[app->sent] + app->sent_offset, chunk);
        esp_err_t err = jz_ble_send_audio(app->link.generation, packet, JZ_WIRE_AUDIO_HEADER + chunk);
        if (err == ESP_ERR_TIMEOUT) {
            return;
        }
        if (err != ESP_OK) {
            cancel(app, JZ_CANCEL_LINK, "音频传输失败，请重试");
            return;
        }
        if (app->mode == APP_UPLOAD) {
            app->deadline = now_ms() + TRANSFER_IDLE_MS;
        }
        if (chunk == remaining) {
            ++app->sent;
            app->sent_offset = 0;
        } else {
            app->sent_offset += (uint8_t)chunk;
        }
    }

    if (app->mode == APP_UPLOAD && app->sent == app->frames) {
        if (!put_turn_value(app, JZ_NOTIFY_CAPTURE_END, app->frames)) {
            cancel(app, JZ_CANCEL_LINK, "蓝牙暂忙，请重试");
            return;
        }
        app->mode = APP_WAIT_RESULT;
        app->deadline = now_ms() + 30000;
        app->transfer_limit = 0;
        show_status(app, "正在翻译");
    }
}

static void complete_turn(app_t *app, const char *status)
{
    if (app->turn != 0) {
        uint8_t value[3] = { JZ_NOTIFY_DONE };
        jz_wire_put_u16(value + 1, app->turn);
        if (!put_control(app, value, sizeof(value))) {
            ESP_LOGW(TAG, "Completion notification unavailable");
        }
    }
    app->turn = 0;
    app->mode = APP_IDLE;
    app->deadline = 0;
    app->transfer_limit = 0;
    display_active(app);
    show_status(app, status);
}

static void playback_step(app_t *app)
{
    const bool tone = app->mode == APP_TONE;
    const bool diagnostic = app->ui.page == JZ_UI_PAGE_SETTINGS;
    const bool cue = diagnostic && !tone && app->diagnostic_cue_at < REPLAY_CUE_FRAMES;
    if (tone || cue) {
        const float phase_step = 2.0f * 3.14159265358979323846f *
                                 TONE_FREQUENCY_HZ / JZ_BOARD_AUDIO_SAMPLE_RATE;
        const unsigned frame = tone ? app->play_at : app->diagnostic_cue_at;
        const unsigned frames = tone ? TONE_FRAMES : REPLAY_CUE_FRAMES;
        for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
            float sample = frame * JZ_AUDIO_FRAME_SAMPLES + i;
            float fraction = sample / (frames * JZ_AUDIO_FRAME_SAMPLES);
            float envelope = fminf(fminf(fraction * 20.0f, (1.0f - fraction) * 16.0f), 1.0f);
            app->pcm[i] = (int16_t)(TONE_PEAK_PCM * envelope * sinf(sample * phase_step));
        }
    } else if (!jz_adpcm_decode(app->audio[app->play_at], app->pcm)) {
        app->replay = 0;
        cancel(app, JZ_CANCEL_WIRE, "音频格式无效");
        return;
    }
    if (diagnostic && !tone && !cue) {
        unsigned level = frame_ac_level(app->pcm);
        if (level > app->diagnostic_replay_ac) {
            app->diagnostic_replay_ac = level;
        }
        for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
            app->pcm[i] = diagnostic_replay_sample(app->pcm[i], &app->diagnostic_filter, app->diagnostic_gain);
        }
        level = frame_ac_level(app->pcm);
        if (level > app->diagnostic_output_ac) {
            app->diagnostic_output_ac = level;
        }
    }
    esp_err_t err = jz_board_playback_write(app->pcm, JZ_AUDIO_FRAME_SAMPLES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Speaker write failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "扬声器播放失败");
        return;
    }
    if (cue) {
        ++app->diagnostic_cue_at;
        return;
    }
    if (++app->play_at == (tone ? TONE_FRAMES : app->replay)) {
        err = jz_board_playback_drain();
        esp_err_t stop_err = jz_board_playback_stop();
        app->mode = APP_IDLE;
        if (err != ESP_OK || stop_err != ESP_OK) {
            ESP_LOGW(TAG, "Playback end failed: %s", esp_err_to_name(err != ESP_OK ? err : stop_err));
            cancel(app, JZ_CANCEL_AUDIO, "扬声器播放失败");
            return;
        }
        if (diagnostic) {
            ESP_LOGI(TAG, "Local %s test completed at %u%% volume, replay_ac=%u output_ac=%u gain_percent=%u sustained_ac=%u",
                     tone ? "tone" : "record/playback", (unsigned)app->ui.volume_percent,
                     app->diagnostic_replay_ac, app->diagnostic_output_ac,
                     tone ? 100u : app->diagnostic_gain * 100 / REPLAY_GAIN_UNIT,
                     tone ? 0u : app->diagnostic_level_ac);
            const char *status = tone ? "测试音已播放" : "录音已回放";
            if (app->ui.volume_percent == 0) {
                status = "音量为 0%，请调高音量";
            } else if (!tone && app->diagnostic_level_ac == 0) {
                status = "收音太轻，请重试";
            }
            complete_turn(app, status);
        } else {
            complete_turn(app, "可以继续下一句");
        }
    }
}

static bool valid_utf8(const char *text, size_t size)
{
    size_t i = 0;
    while (i < size) {
        uint8_t byte = (uint8_t)text[i++];
        if (byte < 0x80) {
            if ((byte < 0x20 && byte != '\n' && byte != '\t') || byte == 0x7f) {
                return false;
            }
            continue;
        }

        uint32_t codepoint;
        uint32_t minimum;
        unsigned remaining;
        if (byte >= 0xc2 && byte <= 0xdf) {
            codepoint = byte & 0x1f;
            minimum = 0x80;
            remaining = 1;
        } else if (byte >= 0xe0 && byte <= 0xef) {
            codepoint = byte & 0x0f;
            minimum = 0x800;
            remaining = 2;
        } else if (byte >= 0xf0 && byte <= 0xf4) {
            codepoint = byte & 0x07;
            minimum = 0x10000;
            remaining = 3;
        } else {
            return false;
        }
        if (size - i < remaining) {
            return false;
        }
        for (; remaining > 0; --remaining) {
            byte = (uint8_t)text[i++];
            if ((byte & 0xc0) != 0x80) {
                return false;
            }
            codepoint = (codepoint << 6) | (byte & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff)) {
            return false;
        }
    }
    return true;
}

static bool take_text_lengths(app_t *app, const uint8_t *value, size_t size)
{
    if (size != 7 || app->text_started) {
        return false;
    }
    uint16_t original = jz_wire_u16(value + 3);
    uint16_t translated = jz_wire_u16(value + 5);
    if (original == 0 || translated == 0 || original > JZ_WIRE_TEXT_MAX || translated > JZ_WIRE_TEXT_MAX) {
        return false;
    }
    app->transcript[0].size = original;
    app->transcript[1].size = translated;
    app->transcript[0].received = 0;
    app->transcript[1].received = 0;
    app->text_started = true;
    return true;
}

static bool take_text_chunk(app_t *app, const uint8_t *value, size_t size)
{
    if (!app->text_started || size <= 6 || value[3] > 1) {
        return false;
    }
    transcript_t *text = &app->transcript[value[3]];
    uint16_t offset = jz_wire_u16(value + 4);
    size_t length = size - 6;
    if (offset != text->received || length > (size_t)(text->size - text->received)) {
        return false;
    }
    memcpy(text->value + offset, value + 6, length);
    text->received += (uint16_t)length;
    if (text->received == text->size) {
        if (!valid_utf8(text->value, text->size)) {
            return false;
        }
        text->value[text->size] = '\0';
    }
    if (app->transcript[0].size == app->transcript[0].received &&
        app->transcript[1].size == app->transcript[1].received) {
        app->text_ready = true;
        app->deadline = now_ms() + 15000;
        show_status(app, "译文已到");
    }
    return true;
}

static bool offer_downlink_credit(app_t *app)
{
    size_t payload = app->link.max_value_len - JZ_WIRE_AUDIO_HEADER;
    size_t fragments_per_frame = (JZ_AUDIO_FRAME_BYTES + payload - 1) / payload;
    size_t window = 20 / fragments_per_frame;
    if (window < 1) {
        window = 1;
    }
    if (window > 10) {
        window = 10;
    }
    uint16_t credit = app->frames + (uint16_t)window;
    if (credit > app->expected) {
        credit = app->expected;
    }
    if (app->downlink_credit == credit) {
        return true;
    }
    if (!put_turn_value(app, JZ_NOTIFY_PLAY_CREDIT, credit)) {
        return false;
    }
    app->downlink_credit = credit;
    return true;
}

static bool take_audio_begin(app_t *app, const uint8_t *value, size_t size)
{
    if (size != 5 || !app->text_ready) {
        return false;
    }
    uint16_t frames = jz_wire_u16(value + 3);
    if (frames == 0 || frames > PLAY_FRAMES) {
        return false;
    }
    app->frames = 0;
    app->expected = frames;
    app->received_offset = 0;
    app->downlink_credit = 0;
    begin_transfer(app, APP_DOWNLOAD);
    show_status(app, "正在接收播报");
    return offer_downlink_credit(app);
}

static void receive_audio(app_t *app, const uint8_t *value, size_t size)
{
    if (app->mode != APP_DOWNLOAD || size <= JZ_WIRE_AUDIO_HEADER ||
        jz_wire_u16(value) != app->turn) {
        return;
    }
    uint16_t frame = jz_wire_u16(value + 2);
    uint8_t offset = value[4];
    size_t received = size - JZ_WIRE_AUDIO_HEADER;
    if (frame != app->frames || frame >= app->downlink_credit || offset != app->received_offset ||
        received > (size_t)(JZ_AUDIO_FRAME_BYTES - offset)) {
        cancel(app, JZ_CANCEL_WIRE, "播报音频缺失，请重试");
        return;
    }
    memcpy(app->audio[frame] + offset, value + JZ_WIRE_AUDIO_HEADER, received);
    app->deadline = now_ms() + TRANSFER_IDLE_MS;
    if (offset + received != JZ_AUDIO_FRAME_BYTES) {
        app->received_offset += (uint8_t)received;
        return;
    }

    if (!jz_adpcm_frame_valid(app->audio[frame])) {
        cancel(app, JZ_CANCEL_WIRE, "音频格式无效");
        return;
    }
    app->received_offset = 0;
    ++app->frames;
    if (app->frames == app->expected) {
        app->replay = app->frames;
        app->replay_is_translation = true;
        start_playback(app, false);
    } else if (app->frames == app->downlink_credit && !offer_downlink_credit(app)) {
        cancel(app, JZ_CANCEL_LINK, "蓝牙暂忙，请重试");
    }
}

static void receive_hello(app_t *app, const uint8_t *value, size_t size)
{
    if (!link_usable(&app->link) || (size != 2 && size != 3) || app->turn != 0 || app->hello_pending ||
        app->link_restarting) {
        return;
    }

    uint8_t ack[JZ_WIRE_CONTROL_MAX] = { JZ_NOTIFY_HELLO, JZ_WIRE_VERSION, JZ_WIRE_CODEC_IMA_ADPCM };
    jz_wire_put_u16(ack + 3, app->link.max_value_len);
    jz_wire_put_u16(ack + 5, JZ_BOARD_AUDIO_SAMPLE_RATE);
    jz_wire_put_u16(ack + 7, JZ_AUDIO_FRAME_SAMPLES);
    const uint8_t reject[] = { JZ_NOTIFY_HELLO_REJECT, JZ_WIRE_VERSION };
    const uint8_t options = size == 3 ? value[2] : 0;
    const bool compatible = value[1] == JZ_WIRE_VERSION &&
        (options & ~(JZ_HELLO_AUTOMATIC_SOURCE | JZ_HELLO_PHONE_CLOCK)) == 0;
    if (!put_control(app, compatible ? ack : reject, compatible ? sizeof(ack) : sizeof(reject))) {
        reconnect_after_control_failure(app, ESP_ERR_NO_MEM);
        return;
    }
    app->peer_ready = false;
    app->hello_pending = true;
    app->hello_automatic_source = compatible && (options & JZ_HELLO_AUTOMATIC_SOURCE) != 0;
    app->hello_phone_clock = compatible && (options & JZ_HELLO_PHONE_CLOCK) != 0;
    if (app->mode == APP_IDLE && app->ui.page != JZ_UI_PAGE_SETTINGS) {
        show_status(app, "正在连接手机");
    }
    app->ui_dirty = true;
}

static void complete_control(app_t *app, const control_completion_t *completion)
{
    if (completion->generation != app->link.generation || !app->control_pending) {
        return;
    }
    uint8_t opcode = app->control_pending;
    app->control_pending = 0;
    if (completion->status != ESP_OK) {
        reconnect_after_control_failure(app, completion->status);
        return;
    }
    app->control_deadline = app->control_count ? now_ms() + INDICATION_TIMEOUT_MS : 0;
    if (opcode != JZ_NOTIFY_HELLO && opcode != JZ_NOTIFY_HELLO_REJECT) {
        return;
    }
    app->hello_pending = false;
    app->peer_ready = opcode == JZ_NOTIFY_HELLO;
    app->peer_automatic_source = app->peer_ready && app->hello_automatic_source;
    app->peer_phone_clock = app->peer_ready && app->hello_phone_clock;
    app->hello_automatic_source = false;
    app->hello_phone_clock = false;
    if (!app->peer_automatic_source) {
        app->manual_source_selected = false;
    }
    if (app->peer_ready) {
        app->link_setup_until = 0;
    }
    if (app->mode == APP_IDLE && app->ui.page != JZ_UI_PAGE_SETTINGS) {
        const char *ready = app->ui.page == JZ_UI_PAGE_CHAT ? chat_ready_status(app) : "已连接，准备就绪";
        show_status(app, app->peer_ready ? ready : "手机协议版本不兼容");
    }
    app->ui_dirty = true;
}

static void receive_control(app_t *app, const uint8_t *value, size_t size)
{
    if (size == 0) {
        return;
    }
    if (value[0] == JZ_CMD_HELLO) {
        receive_hello(app, value, size);
        return;
    }
    if (value[0] == JZ_CMD_CLOCK_SET) {
        receive_phone_clock(app, value, size);
        return;
    }
    if (!app->peer_ready || app->turn == 0 || size < 3 || jz_wire_u16(value + 1) != app->turn) {
        return;
    }
    if (value[0] == JZ_CMD_CANCEL && size == 3) {
        cancel(app, 0, "手机已取消本句");
        return;
    }

    bool accepted = false;
    switch (value[0]) {
    case JZ_CMD_UPLOAD_CREDIT:
        if (size == 5 && jz_wire_u16(value + 3) <= RECORD_FRAMES) {
            uint16_t credit = jz_wire_u16(value + 3);
            if ((app->mode == APP_RECORD || app->mode == APP_UPLOAD) && credit > app->uplink_credit) {
                app->uplink_credit = credit;
            }
            accepted = true;
        }
        break;
    case JZ_CMD_RESULT_LENGTHS:
        accepted = app->mode == APP_WAIT_RESULT && take_text_lengths(app, value, size);
        break;
    case JZ_CMD_TEXT_CHUNK:
        accepted = app->mode == APP_WAIT_RESULT && take_text_chunk(app, value, size);
        break;
    case JZ_CMD_PLAY_BEGIN:
        accepted = app->mode == APP_WAIT_RESULT && take_audio_begin(app, value, size);
        break;
    case JZ_CMD_TEXT_ONLY:
        if (size == 3 && app->mode == APP_WAIT_RESULT && app->text_ready) {
            complete_turn(app, "译文已到");
            accepted = true;
        }
        break;
    default:
        break;
    }
    if (!accepted) {
        cancel(app, JZ_CANCEL_WIRE, "手机数据不完整，请重试");
    }
}

static void on_touch(app_t *app, jz_ui_event_t touch, uint8_t value)
{
    const bool was_dimmed = app->dimmed;
    display_active(app);
    if (was_dimmed && touch != JZ_UI_EVT_VOLUME_CHANGED && touch != JZ_UI_EVT_MIC_GAIN_CHANGED) {
        return;
    }
    switch (touch) {
    case JZ_UI_EVT_ACTIVITY:
        break;
    case JZ_UI_EVT_SELECT_EN:
    case JZ_UI_EVT_SELECT_JA:
    case JZ_UI_EVT_SELECT_KO:
        if (app->ui.page != JZ_UI_PAGE_HOME || app->mode != APP_IDLE) {
            break;
        }
        if (app->ui.language != (jz_ui_lang_t)(touch - JZ_UI_EVT_SELECT_EN)) {
            app->replay = 0;
            app->text_ready = false;
        }
        app->ui.language = (jz_ui_lang_t)(touch - JZ_UI_EVT_SELECT_EN);
        app->ui_dirty = true;
        break;
    case JZ_UI_EVT_START:
        if (app->ui.page != JZ_UI_PAGE_HOME || app->mode != APP_IDLE) {
            break;
        }
        app->ui.page = JZ_UI_PAGE_CHAT;
        show_status(app, connection_status(app, chat_ready_status(app)));
        break;
    case JZ_UI_EVT_HOME_SWAP:
        if (app->ui.page == JZ_UI_PAGE_HOME && app->mode == APP_IDLE) {
            app->ui.foreign_first = !app->ui.foreign_first;
            app->ui_dirty = true;
        }
        break;
    case JZ_UI_EVT_TRANSLATE:
        if (app->ui.page != JZ_UI_PAGE_HOME || app->mode != APP_IDLE) {
            break;
        }
        if (!app->peer_ready) {
            show_status(app, connection_status(app, "请先连接手机"));
            break;
        }
        app->ui.page = JZ_UI_PAGE_CHAT;
        show_status(app, chat_ready_status(app));
        start_capture(app, false, automatic_source(app) ? JZ_SOURCE_AUTOMATIC :
                      app->ui.foreign_first ? JZ_SOURCE_TARGET : JZ_SOURCE_MANDARIN);
        break;
    case JZ_UI_EVT_SPEAK_LOCAL:
    case JZ_UI_EVT_SPEAK_OTHER:
        if (app->ui.page == JZ_UI_PAGE_CHAT && !automatic_source(app)) {
            start_capture(app, false, touch == JZ_UI_EVT_SPEAK_OTHER ? JZ_SOURCE_TARGET : JZ_SOURCE_MANDARIN);
        }
        break;
    case JZ_UI_EVT_SPEAK_AUTO:
        if (app->ui.page == JZ_UI_PAGE_CHAT && automatic_source(app)) {
            start_capture(app, false, JZ_SOURCE_AUTOMATIC);
        }
        break;
    case JZ_UI_EVT_TOGGLE_DIRECTION:
        if (app->ui.page == JZ_UI_PAGE_CHAT && app->mode == APP_IDLE && app->peer_ready &&
            app->peer_automatic_source) {
            app->manual_source_selected = !app->manual_source_selected;
            show_status(app, chat_ready_status(app));
        }
        break;
    case JZ_UI_EVT_TEST_MIC:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS) {
            start_capture(app, true, 0);
        }
        break;
    case JZ_UI_EVT_TEST_TONE:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS && app->mode == APP_IDLE) {
            start_playback(app, true);
        }
        break;
    case JZ_UI_EVT_VOLUME_CHANGED:
    case JZ_UI_EVT_MIC_GAIN_CHANGED:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS && app->mode == APP_IDLE) {
            update_audio_setting(app, touch == JZ_UI_EVT_VOLUME_CHANGED, value);
        }
        break;
    case JZ_UI_EVT_BRIGHTNESS_CHANGED:
    case JZ_UI_EVT_TIMEOUT_CHANGED:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS && app->mode == APP_IDLE) {
            update_display_setting(app, touch == JZ_UI_EVT_BRIGHTNESS_CHANGED, value);
        }
        break;
    case JZ_UI_EVT_LINK_RETRY:
        if (app->mode != APP_IDLE || (app->ui.page != JZ_UI_PAGE_HOME &&
                                      app->ui.page != JZ_UI_PAGE_SETTINGS)) {
            break;
        }
        if (!app->ble_enabled || app->peer_ready || app->hello_pending || app->link.pairing_pending) {
            show_status(app, connection_status(app, "手机已连接"));
        } else if (app->link.connected && !app->link_restarting) {
            request_link_recovery(app, "打开手机上的饺子游 App");
            show_status(app, "打开手机上的饺子游 App");
        } else {
            /* Idle peripherals already advertise continuously for phone discovery. */
            show_status(app, "打开手机上的饺子游 App");
        }
        break;
    case JZ_UI_EVT_SYNC_CLOCK:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS && app->mode == APP_IDLE) {
            request_phone_clock(app);
        }
        break;
    case JZ_UI_EVT_CANCEL_TEST:
        if (app->ui.page == JZ_UI_PAGE_SETTINGS && app->turn == 0 &&
            (app->mode == APP_RECORD || app->mode == APP_PLAY || app->mode == APP_TONE)) {
            cancel(app, 0, "已取消测试");
        }
        break;
    case JZ_UI_EVT_STOP:
        if (app->mode == APP_RECORD) {
            finish_capture(app);
        } else if (app->mode != APP_IDLE) {
            cancel(app, JZ_CANCEL_USER, "已停止");
        }
        break;
    case JZ_UI_EVT_BACK:
        if (app->ui.page == JZ_UI_PAGE_HOME) {
            break;
        }
        if (app->mode != APP_IDLE) {
            cancel(app, JZ_CANCEL_USER, "已结束");
        }
        app->ui.page = JZ_UI_PAGE_HOME;
        show_status(app, connection_status(app, "已连接，准备就绪"));
        break;
    case JZ_UI_EVT_OPEN_SETTINGS:
        if (app->ui.page != JZ_UI_PAGE_HOME || app->mode != APP_IDLE) {
            break;
        }
        app->ui.page = JZ_UI_PAGE_SETTINGS;
        show_status(app, "可离线使用");
        log_health(app, "settings");
        break;
    case JZ_UI_EVT_REPLAY:
        if (app->ui.page == JZ_UI_PAGE_CHAT && app->mode == APP_IDLE &&
            app->replay > 0 && app->replay_is_translation) {
            start_playback(app, false);
        }
        break;
    case JZ_UI_EVT_PAIR_ACCEPT:
    case JZ_UI_EVT_PAIR_REJECT:
        // Pairing choices are processed only with their displayed challenge.
        break;
    }
}

static void on_queued_touch(app_t *app, const touch_event_t *touch)
{
    if (touch->action == JZ_UI_EVT_PAIR_ACCEPT || touch->action == JZ_UI_EVT_PAIR_REJECT) {
        if (!pairing_visible(app) || touch->pairing_generation != app->link.generation ||
            touch->pairing_number != app->link.pairing_number || now_ms() >= app->pairing_until) {
            return;
        }
        bool accepted = touch->action == JZ_UI_EVT_PAIR_ACCEPT;
        if (reply_to_pairing(app, accepted)) {
            show_status(app, accepted ? "正在验证配对" : "已拒绝配对");
        }
        return;
    }
    if (!pairing_visible(app)) {
        on_touch(app, touch->action, touch->value);
    }
}

static void on_ble_event(app_t *app, const ble_event_t *event)
{
    if (event->generation != app->link.generation || !link_usable(&app->link)) {
        return;
    }
    if (event->type == JZ_BLE_EVENT_CONTROL_RX) {
        receive_control(app, event->value, event->length);
    } else if (event->type == JZ_BLE_EVENT_AUDIO_RX) {
        receive_audio(app, event->value, event->length);
    }
}

static void ui_callback(jz_ui_event_t touch, uint8_t value, void *context)
{
    app_t *app = context;
    const touch_event_t event = {
        .action = touch,
        .value = value,
        .pairing_generation = app->displayed_pairing_generation,
        .pairing_number = app->displayed_pairing_number,
    };
    if (xQueueSend(app->touches, &event, 0) == pdTRUE) {
        xTaskNotifyGive(app->task);
    } else {
        atomic_fetch_add_explicit(&app->touch_overruns, 1, memory_order_relaxed);
    }
}

static bool ble_callback(const jz_ble_event_t *event, void *context)
{
    app_t *app = context;
    bool accepted = true;
    if (event->type == JZ_BLE_EVENT_LINK_CHANGED) {
        // The main task reads the coalesced state directly.
    } else if (event->type == JZ_BLE_EVENT_CONTROL_TX_DONE) {
        const control_completion_t completion = {
            .generation = event->link.generation,
            .status = event->status,
        };
        accepted = xQueueOverwrite(app->control_completions, &completion) == pdTRUE;
    } else if (event->type == JZ_BLE_EVENT_AUDIO_TX_FAILED) {
        if (event->len < JZ_WIRE_AUDIO_HEADER || event->data == NULL) {
            return false;
        }
        const audio_failure_t failure = {
            .generation = event->link.generation,
            .turn = jz_wire_u16(event->data),
        };
        accepted = xQueueOverwrite(app->audio_failures, &failure) == pdTRUE;
    } else {
        if (event->len > JZ_BLE_MAX_VALUE_LEN || (event->len && event->data == NULL)) {
            return false;
        }
        ble_event_t message = {
            .type = event->type,
            .generation = event->link.generation,
            .length = event->len,
        };
        if (event->len) {
            memcpy(message.value, event->data, event->len);
        }
        accepted = xQueueSend(app->ble_events, &message, 0) == pdTRUE;
        if (!accepted) {
            atomic_fetch_add_explicit(&app->ble_overruns, 1, memory_order_relaxed);
        }
    }
    if (accepted) {
        xTaskNotifyGive(app->task);
    }
    return accepted;
}

static void service_events(app_t *app)
{
    sync_link(app);
    control_completion_t completion;
    if (xQueueReceive(app->control_completions, &completion, 0) == pdTRUE) {
        complete_control(app, &completion);
    }
    service_link_setup_deadline(app);
    service_pairing(app);
    audio_failure_t failure;
    if (xQueueReceive(app->audio_failures, &failure, 0) == pdTRUE &&
        failure.generation == app->link.generation && app->turn != 0 && failure.turn == app->turn) {
        cancel(app, JZ_CANCEL_LINK, "音频传输失败，请重试");
    }

    touch_event_t touch;
    for (unsigned i = 0; i < TOUCH_QUEUE_DEPTH && xQueueReceive(app->touches, &touch, 0) == pdTRUE; ++i) {
        on_queued_touch(app, &touch);
    }

    int64_t now = now_ms();
    if ((app->deadline && now >= app->deadline) ||
        (app->transfer_limit && now >= app->transfer_limit)) {
        const char *status = "本句处理超时，请重试";
        if (app->mode == APP_UPLOAD) {
            status = "音频发送超时，请重试";
        } else if (app->mode == APP_DOWNLOAD) {
            status = "播报接收超时，可查看译文";
        }
        cancel(app, JZ_CANCEL_TIMEOUT, status);
    }

    ble_event_t event;
    for (unsigned i = 0; i < 8 && xQueueReceive(app->ble_events, &event, 0) == pdTRUE; ++i) {
        on_ble_event(app, &event);
    }
}

static void app_step(app_t *app)
{
    int64_t at = now_ms();
    service_control(app);

    if (app->mode == APP_RECORD) {
        capture_step(app);
    }
    if (app->mode == APP_RECORD || app->mode == APP_UPLOAD) {
        upload_step(app);
    }
    if (app->mode == APP_PLAY || app->mode == APP_TONE) {
        playback_step(app);
    }

    if (app->mode == APP_IDLE) {
        if (!app->dimmed && at >= app->dim_at && !pairing_visible(app)) {
            if (jz_board_display_set_brightness(0) == ESP_OK) {
                app->dimmed = true;
                app->ui.screen_off = true;
                app->ui_dirty = true;
            } else {
                app->dim_at = at + DIM_RETRY_MS;
            }
        }
        if (at - app->battery_at >= BATTERY_POLL_MS) {
            battery_update(app);
        }
    }
    if (app->clock_request_until && at >= app->clock_request_until) {
        app->clock_request_until = 0;
        set_clock_status(app, "校时超时，请重试");
    }
    clock_update(app, at);
    render(app);
}

static void init_queues(app_t *app)
{
    static StaticQueue_t ble_storage, touch_storage, completion_storage, failure_storage;
    static uint8_t ble_bytes[BLE_QUEUE_DEPTH * sizeof(ble_event_t)];
    static uint8_t touch_bytes[TOUCH_QUEUE_DEPTH * sizeof(touch_event_t)];
    static uint8_t completion_bytes[sizeof(control_completion_t)];
    static uint8_t failure_bytes[sizeof(audio_failure_t)];
    app->task = xTaskGetCurrentTaskHandle();
    atomic_init(&app->touch_overruns, 0);
    atomic_init(&app->ble_overruns, 0);
    app->ble_events = xQueueCreateStatic(BLE_QUEUE_DEPTH, sizeof(ble_event_t), ble_bytes, &ble_storage);
    app->touches = xQueueCreateStatic(TOUCH_QUEUE_DEPTH, sizeof(touch_event_t), touch_bytes, &touch_storage);
    app->control_completions = xQueueCreateStatic(1, sizeof(control_completion_t), completion_bytes, &completion_storage);
    app->audio_failures = xQueueCreateStatic(1, sizeof(audio_failure_t), failure_bytes, &failure_storage);
}

static bool start_ui(app_t *app)
{
    for (unsigned attempt = 0; attempt < STARTUP_DISPLAY_ATTEMPTS; ++attempt) {
        if (jz_board_display_lock(STARTUP_DISPLAY_LOCK_MS)) {
            bool ready = jz_ui_init(ui_callback, app);
            jz_board_display_unlock();
            if (ready) {
                return true;
            }
        }
    }
    ESP_LOGE(TAG, "Could not initialize the round-screen UI");
    return false;
}

static bool initialize_app(app_t *app)
{
    esp_err_t err = jz_board_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "1.75C board startup failed: %s", esp_err_to_name(err));
        return false;
    }
    init_queues(app);
    app->ui.battery_percent = -1;
    app->ui.volume_percent = SPEAKER_VOLUME_DEFAULT;
    app->ui.mic_gain_db = MIC_GAIN_DEFAULT_DB;
    app->ui.brightness_percent = BRIGHTNESS_DEFAULT;
    app->ui.screen_timeout_seconds = SCREEN_TIMEOUT_DEFAULT;
    show_status(app, "等待手机连接");
    // Pairing callbacks require a live main task and a working display.
    if (!start_ui(app)) {
        return false;
    }
    app->audio = heap_caps_malloc(PLAY_FRAMES * JZ_AUDIO_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (app->audio == NULL) {
        show_status(app, "音频内存不足");
    }
    err = nvs_flash_init();
    if (err == ESP_OK) {
        load_settings(app);
        err = jz_ble_init(ble_callback, app);
    }
    app->ble_enabled = err == ESP_OK;
    if (!app->ble_enabled) {
        ESP_LOGE(TAG, "BLE startup failed: %s", esp_err_to_name(err));
        show_status(app, "蓝牙启动失败");
    }

    jz_board_display_set_brightness(app->ui.brightness_percent);
    jz_board_playback_set_volume(app->ui.volume_percent);
    jz_board_capture_set_gain(app->ui.mic_gain_db);
    display_active(app);
    battery_update(app);
    render(app);
    log_health(app, "ready");
    return true;
}

void app_main(void)
{
    static app_t app;
    if (!initialize_app(&app)) {
        return;
    }
    while (true) {
        const bool audio_running = app.mode == APP_RECORD || app.mode == APP_PLAY || app.mode == APP_TONE;
        const bool events_pending = uxQueueMessagesWaiting(app.ble_events) || uxQueueMessagesWaiting(app.touches);
        ulTaskNotifyTake(pdTRUE, audio_running || events_pending ? 0 : pdMS_TO_TICKS(20));
        service_events(&app);
        app_step(&app);
    }
}
