// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#define JZ_HOST_TEST
#include "../main/main.c"

static struct {
    jz_ble_link_t link;
    esp_err_t control_result;
    bool block_audio_once;
    esp_err_t stop_result;
    bool voice;
    unsigned control_sends;
    unsigned audio_sends;
    unsigned disconnects;
    unsigned capture_stops;
    unsigned playback_starts;
    unsigned pair_replies;
    bool pair_accepted;
    uint8_t control[JZ_WIRE_CONTROL_MAX];
    uint8_t audio[JZ_BLE_MAX_VALUE_LEN];
    size_t audio_length;
} stub;

esp_err_t jz_ble_init(jz_ble_event_callback_t callback, void *context)
{
    assert(callback != NULL && context != NULL);
    return ESP_OK;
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

esp_err_t jz_board_init(void) { return ESP_OK; }
bool jz_board_display_lock(uint32_t timeout_ms) { (void)timeout_ms; return true; }
void jz_board_display_unlock(void) {}
esp_err_t jz_board_display_set_brightness(uint8_t percent) { (void)percent; return ESP_OK; }
esp_err_t jz_board_capture_start(void) { return ESP_OK; }

esp_err_t jz_board_capture_read(int16_t *samples, size_t sample_count)
{
    for (size_t i = 0; i < sample_count; ++i) {
        samples[i] = stub.voice ? ((i & 1) ? 1800 : -1800) : 0;
    }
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

esp_err_t jz_board_playback_stop(void) { return ESP_OK; }
esp_err_t jz_board_playback_drain(void) { return ESP_OK; }
esp_err_t jz_board_playback_set_volume(uint8_t percent) { (void)percent; return ESP_OK; }
esp_err_t jz_board_battery_read(jz_board_battery_t *battery) { (void)battery; return ESP_OK; }
esp_err_t jz_board_playback_write(const int16_t *samples, size_t count)
{
    assert(samples != NULL && count == JZ_AUDIO_FRAME_SAMPLES);
    return ESP_OK;
}

void jz_ui_init(jz_ui_event_cb_t callback, void *ctx) { assert(callback != NULL && ctx != NULL); }
void jz_ui_set_state(const jz_ui_state_t *state) { assert(state != NULL); }

static const uint8_t hello[] = { JZ_CMD_HELLO, JZ_WIRE_VERSION };

static void reset(app_t *app)
{
    static uint8_t audio[PLAY_FRAMES][JZ_AUDIO_FRAME_BYTES];
    memset(&stub, 0, sizeof(stub));
    memset(app, 0, sizeof(*app));
    host_now_ms = 100;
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
    app->dim_at = host_now_ms + DIM_AFTER_MS;
    init_queues(app);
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

    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, &app);
    stub.link.pairing_number = 42;
    service_events(&app);
    assert(stub.pair_replies == 0);
    render(&app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, &app);
    ++stub.link.generation;
    service_events(&app);
    assert(stub.pair_replies == 0);

    render(&app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, &app);
    ui_callback(JZ_UI_EVT_PAIR_ACCEPT, &app);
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
    ui_callback(JZ_UI_EVT_BACK, &app);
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
    on_touch(&app, JZ_UI_EVT_REPLAY);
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

int main(void)
{
    test_handshake();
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
    puts("Firmware flow regressions passed");
    return 0;
}
