// SPDX-License-Identifier: Apache-2.0
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nvs_flash.h"

#include "jz_adpcm.h"
#include "jz_ble.h"
#include "jz_board.h"
#include "jz_ui.h"
#include "jz_wire.h"

enum {
    RECORD_FRAMES = 600,
    DIAGNOSTIC_FRAMES = 200,
    PLAY_FRAMES = 1200,
    TONE_FRAMES = 12,
    QUEUE_DEPTH = 40,
    OUTBOX_DEPTH = 8,
    IDLE_BRIGHTNESS = 18,
    ACTIVE_BRIGHTNESS = 65,
    DIM_AFTER_MS = 45000,
    BATTERY_POLL_MS = 30000,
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

typedef enum {
    EVENT_TOUCH,
    EVENT_BLE,
} event_kind_t;

typedef struct {
    event_kind_t kind;
    union {
        jz_ui_event_t touch;
        struct {
            jz_ble_event_type_t type;
            jz_ble_link_t link;
            esp_err_t status;
            size_t length;
            uint8_t value[JZ_BLE_MAX_VALUE_LEN];
        } ble;
    };
} app_event_t;

typedef struct {
    size_t length;
    uint8_t value[JZ_WIRE_CONTROL_MAX];
} control_t;

typedef struct {
    uint32_t generation;
    esp_err_t status;
} control_completion_t;

typedef struct {
    char value[JZ_WIRE_TEXT_MAX + 1];
    uint16_t size;
    uint16_t received;
} transcript_t;

typedef struct {
    QueueHandle_t queue;
    QueueHandle_t completion;
    jz_ui_state_t ui;
    jz_ble_link_t link;
    app_mode_t mode;
    bool ui_dirty;
    bool ble_enabled;
    bool peer_ready;
    bool control_pending;
    bool dimmed;
    int64_t touched_at;
    int64_t battery_at;
    int64_t deadline;

    control_t outbox[OUTBOX_DEPTH];
    size_t first_control;
    size_t control_count;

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
    unsigned quiet_frames;

    uint16_t expected;
    uint16_t downlink_credit;
    uint8_t received_offset;
    uint16_t replay;
    uint16_t play_at;
    bool replay_is_translation;
} app_t;

static const char *const TAG = "dumpling_go";

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void show_status(app_t *app, const char *text)
{
    app->ui.status = text;
    app->ui_dirty = true;
}

static void render(app_t *app)
{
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
    app->ui.can_replay = app->mode == APP_IDLE && app->replay > 0 && app->replay_is_translation;
    app->ui.original = app->text_ready ? app->transcript[0].value : NULL;
    app->ui.translated = app->text_ready ? app->transcript[1].value : NULL;
    jz_ui_set_state(&app->ui);
    jz_board_display_unlock();
    app->ui_dirty = false;
}

static void display_active(app_t *app)
{
    app->touched_at = now_ms();
    if (app->dimmed && jz_board_display_set_brightness(ACTIVE_BRIGHTNESS) == ESP_OK) {
        app->dimmed = false;
    }
}

static void battery_update(app_t *app)
{
    jz_board_battery_t battery = { .percent = -1 };
    if (jz_board_battery_read(&battery) != ESP_OK) {
        battery.percent = -1;
    }
    if (app->ui.battery_percent != battery.percent) {
        app->ui.battery_percent = (int8_t)battery.percent;
        app->ui_dirty = true;
    }
    app->battery_at = now_ms();
}

static void clear_controls(app_t *app)
{
    app->control_count = 0;
    app->first_control = 0;
    app->control_pending = false;
}

static bool put_control(app_t *app, const uint8_t *value, size_t length)
{
    if (!app->peer_ready || app->control_count == OUTBOX_DEPTH ||
        length == 0 || length > JZ_WIRE_CONTROL_MAX) {
        return false;
    }
    size_t tail = (app->first_control + app->control_count) % OUTBOX_DEPTH;
    app->outbox[tail].length = length;
    memcpy(app->outbox[tail].value, value, length);
    ++app->control_count;
    return true;
}

static bool put_turn_value(app_t *app, uint8_t opcode, uint16_t number)
{
    uint8_t value[5] = { opcode };
    jz_wire_put_u16(value + 1, app->turn);
    jz_wire_put_u16(value + 3, number);
    return put_control(app, value, sizeof(value));
}

static void stop_audio(app_t *app)
{
    if (app->mode == APP_RECORD) {
        jz_board_capture_stop();
    }
    if (app->mode == APP_PLAY || app->mode == APP_TONE) {
        jz_board_playback_stop();
    }
}

static void cancel(app_t *app, uint8_t reason, const char *status)
{
    stop_audio(app);
    if (app->turn != 0 && reason != 0) {
        uint8_t value[4] = { JZ_NOTIFY_CANCEL, 0, 0, reason };
        jz_wire_put_u16(value + 1, app->turn);
        if (!put_control(app, value, sizeof(value))) {
            ESP_LOGW(TAG, "Cancel notification unavailable");
        }
    }
    app->turn = 0;
    app->mode = APP_IDLE;
    app->deadline = 0;
    display_active(app);
    show_status(app, status);
}

static void session_lost(app_t *app)
{
    app->peer_ready = false;
    clear_controls(app);
    if (app->turn != 0) {
        cancel(app, 0, "连接已断开，本句已取消");
    } else if (app->mode == APP_IDLE && app->ui.page != JZ_UI_PAGE_SETTINGS) {
        show_status(app, "请连接 iPhone 上的饺子游");
    }
    app->ui_dirty = true;
}

static bool link_usable(const jz_ble_link_t *link)
{
    return link->connected && link->encrypted && link->control_subscribed &&
           link->audio_subscribed && link->max_value_len > JZ_WIRE_AUDIO_HEADER;
}

static void sync_link(app_t *app)
{
    jz_ble_link_t link;
    if (!app->ble_enabled || jz_ble_get_link(&link) != ESP_OK) {
        return;
    }
    if (app->link.generation != link.generation ||
        (app->peer_ready && !link_usable(&link))) {
        session_lost(app);
    }
    app->link = link;
}

static void service_control(app_t *app)
{
    if (!app->peer_ready || app->control_pending || app->control_count == 0) {
        return;
    }
    control_t *message = &app->outbox[app->first_control];
    esp_err_t err = jz_ble_send_control(app->link.generation, message->value, message->length);
    if (err == ESP_ERR_TIMEOUT) {
        return;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Control send failed: %s", esp_err_to_name(err));
        session_lost(app);
        return;
    }
    app->control_pending = true;
    app->first_control = (app->first_control + 1) % OUTBOX_DEPTH;
    --app->control_count;
}

static void clear_media(app_t *app)
{
    app->frames = 0;
    app->sent = 0;
    app->uplink_credit = 0;
    app->sent_offset = 0;
    app->voice_seen = false;
    app->quiet_frames = 0;
    app->replay = 0;
    app->replay_is_translation = false;
}

static void start_capture(app_t *app, bool is_local_test, uint8_t source)
{
    if (app->mode != APP_IDLE) {
        return;
    }
    if (!is_local_test && !app->peer_ready) {
        show_status(app, "请连接 iPhone 上的饺子游");
        return;
    }
    if (app->audio == NULL) {
        show_status(app, "音频内存不足");
        return;
    }
    esp_err_t err = jz_board_capture_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Capture start failed: %s", esp_err_to_name(err));
        show_status(app, "麦克风启动失败");
        return;
    }

    clear_media(app);
    app->mode = APP_RECORD;
    app->deadline = now_ms() + 15000;
    if (is_local_test) {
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
    app->mode = tone ? APP_TONE : APP_PLAY;
    app->deadline = now_ms() + 30000;
    show_status(app, tone ? "正在播放测试音" : "正在播报");
}

static void finish_capture(app_t *app)
{
    jz_board_capture_stop();
    app->mode = APP_IDLE;
    if (app->frames == 0) {
        cancel(app, JZ_CANCEL_USER, "录音太短，请重试");
        return;
    }
    if (app->turn == 0) {
        app->replay = app->frames;
        start_playback(app, false);
        return;
    }
    app->mode = APP_UPLOAD;
    app->deadline = now_ms() + 8000;
    show_status(app, "正在传输");
}

static bool voice_present(const int16_t samples[JZ_AUDIO_FRAME_SAMPLES])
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
    return energy / JZ_AUDIO_FRAME_SAMPLES >= 380;
}

static void capture_step(app_t *app)
{
    esp_err_t err = jz_board_capture_read(app->pcm, JZ_AUDIO_FRAME_SAMPLES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Microphone read failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "读取麦克风失败");
        return;
    }
    jz_adpcm_encode(app->pcm, app->audio[app->frames++]);
    bool diagnostic = app->turn == 0;
    if (!diagnostic) {
        if (voice_present(app->pcm)) {
            app->voice_seen = true;
            app->quiet_frames = 0;
        } else if (app->voice_seen) {
            ++app->quiet_frames;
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
    while (app->sent < app->frames && app->sent < app->uplink_credit) {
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
    display_active(app);
    show_status(app, status);
}

static void playback_step(app_t *app)
{
    bool tone = app->mode == APP_TONE;
    if (tone) {
        for (size_t i = 0; i < JZ_AUDIO_FRAME_SAMPLES; ++i) {
            float sample = app->play_at * JZ_AUDIO_FRAME_SAMPLES + i;
            float fraction = sample / (TONE_FRAMES * JZ_AUDIO_FRAME_SAMPLES);
            float envelope = fminf(fminf(fraction * 20.0f, (1.0f - fraction) * 16.0f), 1.0f);
            app->pcm[i] = (int16_t)(4500.0f * envelope * sinf(sample * 0.1727875959f));
        }
    } else if (!jz_adpcm_decode(app->audio[app->play_at], app->pcm)) {
        app->replay = 0;
        cancel(app, JZ_CANCEL_WIRE, "音频格式无效");
        return;
    }
    esp_err_t err = jz_board_playback_write(app->pcm, JZ_AUDIO_FRAME_SAMPLES);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Speaker write failed: %s", esp_err_to_name(err));
        cancel(app, JZ_CANCEL_AUDIO, "扬声器播放失败");
        return;
    }
    if (++app->play_at == (tone ? TONE_FRAMES : app->replay)) {
        err = jz_board_playback_drain();
        jz_board_playback_stop();
        app->mode = APP_IDLE;
        if (err != ESP_OK) {
            cancel(app, JZ_CANCEL_AUDIO, "扬声器播放失败");
            return;
        }
        bool diagnostic = app->ui.page == JZ_UI_PAGE_SETTINGS;
        complete_turn(app, diagnostic ? (tone ? "测试音已播放" : "录音已回放") : "可以继续下一句");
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
    app->mode = APP_DOWNLOAD;
    app->deadline = now_ms() + 8000;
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
    app->deadline = now_ms() + 8000;
    if (offset + received != JZ_AUDIO_FRAME_BYTES) {
        app->received_offset += (uint8_t)received;
        return;
    }

    if (!jz_adpcm_decode(app->audio[frame], app->pcm)) {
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
    if (!link_usable(&app->link) || size != 2 || app->turn != 0) {
        return;
    }
    if (value[1] != JZ_WIRE_VERSION) {
        uint8_t reject[] = { JZ_NOTIFY_HELLO_REJECT, JZ_WIRE_VERSION };
        if (!app->control_pending && app->control_count == 0) {
            jz_ble_send_control(app->link.generation, reject, sizeof(reject));
        }
        return;
    }

    uint8_t ack[JZ_WIRE_CONTROL_MAX] = { JZ_NOTIFY_HELLO, JZ_WIRE_VERSION, JZ_WIRE_CODEC_IMA_ADPCM };
    jz_wire_put_u16(ack + 3, app->link.max_value_len);
    jz_wire_put_u16(ack + 5, JZ_BOARD_AUDIO_SAMPLE_RATE);
    jz_wire_put_u16(ack + 7, JZ_AUDIO_FRAME_SAMPLES);
    app->peer_ready = true;
    if (!put_control(app, ack, sizeof(ack))) {
        session_lost(app);
        return;
    }
    if (app->mode == APP_IDLE) {
        show_status(app, "已连接，准备就绪");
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

static void on_touch(app_t *app, jz_ui_event_t touch)
{
    if (app->dimmed) {
        display_active(app);
        return;
    }
    display_active(app);
    switch (touch) {
    case JZ_UI_EVT_SELECT_EN:
    case JZ_UI_EVT_SELECT_JA:
    case JZ_UI_EVT_SELECT_KO:
        if (app->ui.language != (jz_ui_lang_t)(touch - JZ_UI_EVT_SELECT_EN)) {
            app->replay = 0;
            app->text_ready = false;
        }
        app->ui.language = (jz_ui_lang_t)(touch - JZ_UI_EVT_SELECT_EN);
        app->ui_dirty = true;
        break;
    case JZ_UI_EVT_START:
        app->ui.page = JZ_UI_PAGE_CHAT;
        show_status(app, app->peer_ready ? "选择说话方向" : "请连接 iPhone 上的饺子游");
        break;
    case JZ_UI_EVT_SPEAK_LOCAL:
    case JZ_UI_EVT_SPEAK_OTHER:
        if (app->ui.page == JZ_UI_PAGE_CHAT) {
            start_capture(app, false, touch == JZ_UI_EVT_SPEAK_OTHER ? 1 : 0);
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
    case JZ_UI_EVT_STOP:
        if (app->mode == APP_RECORD) {
            finish_capture(app);
        } else if (app->mode != APP_IDLE) {
            cancel(app, JZ_CANCEL_USER, "已停止");
        }
        break;
    case JZ_UI_EVT_BACK:
        if (app->mode != APP_IDLE) {
            cancel(app, JZ_CANCEL_USER, "已结束");
        }
        app->ui.page = JZ_UI_PAGE_HOME;
        show_status(app, app->peer_ready ? "已连接，准备就绪" : "等待 iPhone 连接");
        break;
    case JZ_UI_EVT_OPEN_SETTINGS:
        app->ui.page = JZ_UI_PAGE_SETTINGS;
        show_status(app, "可独立测试麦克风和扬声器");
        break;
    case JZ_UI_EVT_REPLAY:
        if (app->mode == APP_IDLE && app->replay > 0 && app->replay_is_translation) {
            start_playback(app, false);
        }
        break;
    }
}

static void on_event(app_t *app, const app_event_t *event)
{
    if (event->kind == EVENT_TOUCH) {
        on_touch(app, event->touch);
        return;
    }
    if (event->ble.link.generation != app->link.generation) {
        return;
    }
    switch (event->ble.type) {
    case JZ_BLE_EVENT_CONTROL_RX:
        receive_control(app, event->ble.value, event->ble.length);
        break;
    case JZ_BLE_EVENT_AUDIO_RX:
        receive_audio(app, event->ble.value, event->ble.length);
        break;
    case JZ_BLE_EVENT_AUDIO_TX_FAILED:
        if (app->turn != 0 && event->ble.length >= JZ_WIRE_AUDIO_HEADER &&
            jz_wire_u16(event->ble.value) == app->turn) {
            cancel(app, JZ_CANCEL_LINK, "音频传输失败，请重试");
        }
        break;
    case JZ_BLE_EVENT_CONTROL_TX_DONE:
    case JZ_BLE_EVENT_LINK_CHANGED:
        break;
    }
}

static void ui_callback(jz_ui_event_t touch, void *context)
{
    app_t *app = context;
    app_event_t event = { .kind = EVENT_TOUCH, .touch = touch };
    if (xQueueSend(app->queue, &event, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Skipped touch event because the event queue is full");
    }
}

static bool ble_callback(const jz_ble_event_t *event, void *context)
{
    app_t *app = context;
    // An indication completion must survive a full audio receive queue. There
    // can only be one pending indication for the application to acknowledge.
    if (event->type == JZ_BLE_EVENT_CONTROL_TX_DONE) {
        const control_completion_t completion = {
            .generation = event->link.generation,
            .status = event->status,
        };
        return xQueueOverwrite(app->completion, &completion) == pdTRUE;
    }
    if (event->len > JZ_BLE_MAX_VALUE_LEN || (event->len && event->data == NULL)) {
        return false;
    }
    app_event_t message = {
        .kind = EVENT_BLE,
        .ble = {
            .type = event->type,
            .link = event->link,
            .status = event->status,
            .length = event->len,
        },
    };
    if (event->len) {
        memcpy(message.ble.value, event->data, event->len);
    }
    return xQueueSend(app->queue, &message, 0) == pdTRUE;
}

static void app_step(app_t *app)
{
    int64_t at = now_ms();
    if (app->deadline && at >= app->deadline) {
        cancel(app, JZ_CANCEL_TIMEOUT, "本句处理超时，请重试");
    }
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
        if (!app->dimmed && at - app->touched_at >= DIM_AFTER_MS &&
            jz_board_display_set_brightness(IDLE_BRIGHTNESS) == ESP_OK) {
            app->dimmed = true;
        }
        if (at - app->battery_at >= BATTERY_POLL_MS) {
            battery_update(app);
        }
    }
    render(app);
}

void app_main(void)
{
    static app_t app = {
        .ui = {
            .battery_percent = -1,
            .status = "等待 iPhone 连接",
        },
        .ui_dirty = true,
    };

    esp_err_t err = jz_board_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "1.75C board startup failed: %s", esp_err_to_name(err));
        return;
    }
    app.queue = xQueueCreate(QUEUE_DEPTH, sizeof(app_event_t));
    app.completion = xQueueCreate(1, sizeof(control_completion_t));
    if (app.queue == NULL || app.completion == NULL) {
        ESP_LOGE(TAG, "Could not allocate the application event queue");
        return;
    }
    app.audio = heap_caps_malloc(PLAY_FRAMES * JZ_AUDIO_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (app.audio == NULL) {
        show_status(&app, "音频内存不足");
    }
    err = nvs_flash_init();
    if (err == ESP_OK) {
        err = jz_ble_init(ble_callback, &app);
    }
    app.ble_enabled = err == ESP_OK;
    if (!app.ble_enabled) {
        ESP_LOGE(TAG, "BLE startup failed: %s", esp_err_to_name(err));
        show_status(&app, "蓝牙启动失败");
    }

    if (jz_board_display_lock(UINT32_MAX)) {
        jz_ui_init(ui_callback, &app);
        jz_board_display_unlock();
    } else {
        ESP_LOGE(TAG, "Could not acquire the display lock");
        return;
    }
    jz_board_display_set_brightness(ACTIVE_BRIGHTNESS);
    jz_board_playback_set_volume(55);
    display_active(&app);
    battery_update(&app);
    render(&app);
    ESP_LOGI(TAG, "Dumpling Go board bring-up ready. Display, touch, audio and BLE can be checked.");

    while (true) {
        const bool audio_running = app.mode == APP_RECORD || app.mode == APP_PLAY || app.mode == APP_TONE;
        app_event_t event;
        bool received = xQueueReceive(app.queue, &event, audio_running ? 0 : pdMS_TO_TICKS(20)) == pdTRUE;
        sync_link(&app);
        control_completion_t completion;
        if (xQueueReceive(app.completion, &completion, 0) == pdTRUE &&
            completion.generation == app.link.generation && app.control_pending) {
            app.control_pending = false;
            if (completion.status != ESP_OK) {
                session_lost(&app);
            }
        }
        for (unsigned i = 0; received && i < 8; ++i) {
            on_event(&app, &event);
            if (i < 7) {
                received = xQueueReceive(app.queue, &event, 0) == pdTRUE;
            }
        }
        app_step(&app);
    }
}
