/* SPDX-License-Identifier: Apache-2.0 */
#include "jz_ble.h"
#include "jz_ble_test_platform.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { CONTROL = 1, AUDIO_UP = 2, AUDIO_DOWN = 3, INFO = 0, CYCLES = 2640, SCENARIOS = 22 };

struct mock_task { bool notified; };
struct ble_hs_cfg ble_hs_cfg;

static struct {
    struct mock_task scheduler, host;
    struct ble_npl_eventq event_queue;
    struct ble_npl_event *tx_event;
    struct ble_npl_callout *timers[8];
    struct ble_npl_callout *last_armed_timer;
    size_t timer_count;
    uint64_t now;
    const struct ble_gatt_chr_def *chars;
    ble_gap_event_fn *gap;
    void *gap_arg;
    struct ble_gap_conn_desc peer;
    bool synced, advertising, terminating;
    uint16_t mtu;
    unsigned adv_busy, pair_busy, tx_busy, term_busy;
    int term_error, reset_reason;
    unsigned adv_attempts, pair_attempts, term_attempts, injected, submissions, completions, tx_failures;
    unsigned connections;
    unsigned rx_control, rx_audio;
    unsigned notifications;
    uint8_t notification_values[CYCLES * 12];
    esp_err_t last_completion;
    uint32_t last_completion_generation;
    bool comparison_accepted, refuse_rx;
    int lock_depth;
} mock;

void portENTER_CRITICAL(portMUX_TYPE *lock)
{
    assert(*lock == 0 && mock.lock_depth == 0);
    *lock = 1;
    ++mock.lock_depth;
}

void portEXIT_CRITICAL(portMUX_TYPE *lock)
{
    assert(*lock == 1 && mock.lock_depth == 1);
    *lock = 0;
    --mock.lock_depth;
}

QueueHandle_t xQueueCreateStatic(size_t count, size_t size, uint8_t *storage, StaticQueue_t *queue)
{
    *queue = (StaticQueue_t){.capacity = count, .item_size = size, .data = storage};
    return queue;
}

int xQueueSend(QueueHandle_t queue, const void *data, uint32_t wait)
{
    assert(wait == 0);
    if (queue->count == queue->capacity) {
        return 0;
    }
    size_t tail = (queue->first + queue->count) % queue->capacity;
    memcpy(queue->data + tail * queue->item_size, data, queue->item_size);
    ++queue->count;
    return pdPASS;
}

int xQueuePeek(QueueHandle_t queue, void *data, uint32_t wait)
{
    assert(wait == 0);
    if (queue->count == 0) {
        return 0;
    }
    memcpy(data, queue->data + queue->first * queue->item_size, queue->item_size);
    return pdPASS;
}

int xQueueReceive(QueueHandle_t queue, void *data, uint32_t wait)
{
    if (xQueuePeek(queue, data, wait) != pdPASS) {
        return 0;
    }
    queue->first = (queue->first + 1) % queue->capacity;
    --queue->count;
    return pdPASS;
}

size_t uxQueueMessagesWaiting(QueueHandle_t queue) { return queue->count; }

int xTaskCreate(TaskFunction_t run, const char *name, unsigned stack, void *arg,
                unsigned priority, TaskHandle_t *task)
{
    assert(run && name && stack && !arg && priority);
    *task = &mock.scheduler;
    return pdPASS;
}

int xTaskCreatePinnedToCore(TaskFunction_t run, const char *name, unsigned stack, void *arg,
                            unsigned priority, TaskHandle_t *task, int core)
{
    assert(run && name && stack && !arg && priority && core == 0);
    *task = &mock.host;
    return pdPASS;
}

void vTaskDelete(TaskHandle_t task) { (void)task; assert(false); }
void xTaskNotifyGive(TaskHandle_t task) { task->notified = true; }
unsigned ulTaskNotifyTake(int clear, uint32_t wait) { (void)clear; (void)wait; assert(false); return 0; }
void mock_log(const char *tag, const char *format, ...) { assert(tag && format); }

int os_mbuf_append(struct os_mbuf *buffer, const void *data, size_t length)
{
    assert(length <= sizeof(buffer->data) - buffer->length);
    memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
    return 0;
}

int ble_hs_mbuf_to_flat(const struct os_mbuf *buffer, void *data, uint16_t size, uint16_t *copied)
{
    assert(size == buffer->length);
    memcpy(data, buffer->data, size);
    if (copied) {
        *copied = size;
    }
    return 0;
}

struct os_mbuf *ble_hs_mbuf_from_flat(const void *data, uint16_t size)
{
    static struct os_mbuf buffer;
    buffer.length = 0;
    os_mbuf_append(&buffer, data, size);
    return &buffer;
}

void ble_npl_event_init(struct ble_npl_event *event, ble_npl_event_fn *run, void *arg)
{
    assert(!arg);
    event->run = run;
    mock.tx_event = event;
}

void ble_npl_event_deinit(struct ble_npl_event *event) { (void)event; assert(false); }

void ble_npl_eventq_put(struct ble_npl_eventq *queue, struct ble_npl_event *event)
{
    assert(queue == &mock.event_queue && !mock.lock_depth);
    event->run(event);
}

int ble_npl_callout_init(struct ble_npl_callout *timer, struct ble_npl_eventq *queue,
                         ble_npl_event_fn *run, void *arg)
{
    assert(queue == &mock.event_queue && !arg && mock.timer_count < sizeof(mock.timers) / sizeof(mock.timers[0]));
    timer->event.run = run;
    mock.timers[mock.timer_count++] = timer;
    return 0;
}

void ble_npl_callout_stop(struct ble_npl_callout *timer) { timer->active = false; }
void ble_npl_callout_deinit(struct ble_npl_callout *timer) { (void)timer; assert(false); }

int ble_npl_callout_reset(struct ble_npl_callout *timer, uint32_t ticks)
{
    assert(ticks && !mock.lock_depth);
    timer->due = mock.now + ticks;
    timer->active = true;
    mock.last_armed_timer = timer;
    return BLE_NPL_OK;
}

ble_npl_time_t ble_npl_time_get(void) { return (ble_npl_time_t)mock.now; }

esp_err_t nimble_port_init(void) { return ESP_OK; }
esp_err_t nimble_port_deinit(void) { assert(false); return ESP_OK; }
struct ble_npl_eventq *nimble_port_get_dflt_eventq(void) { return &mock.event_queue; }
void nimble_port_run(void) { assert(false); }
void ble_svc_gap_init(void) {}
void ble_svc_gatt_init(void) {}
void ble_store_config_init(void) {}
int ble_svc_gap_device_name_set(const char *name) { assert(strcmp(name, JZ_BLE_DEVICE_NAME) == 0); return 0; }
int ble_gatts_count_cfg(const struct ble_gatt_svc_def *services) { assert(services[0].uuid); return 0; }

int ble_gatts_add_svcs(const struct ble_gatt_svc_def *services)
{
    mock.chars = services[0].characteristics;
    for (size_t index = 0; mock.chars[index].uuid; ++index) {
        *mock.chars[index].val_handle = (uint16_t)(0x20 + index * 3);
    }
    return 0;
}

static uint16_t attr(unsigned index) { return *mock.chars[index].val_handle; }

static void gap(struct ble_gap_event event)
{
    assert(mock.gap && !mock.lock_depth);
    mock.gap(&event, mock.gap_arg);
}

static void indicate_status(uint16_t handle, int status)
{
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_NOTIFY_TX,
        .notify_tx = {.conn_handle = handle, .attr_handle = attr(CONTROL),
                      .indication = true, .status = status}});
}

int ble_gatts_indicate_custom(uint16_t conn, uint16_t handle, struct os_mbuf *buffer)
{
    assert(conn == mock.peer.conn_handle && mock.peer.sec_state.authenticated &&
           handle == attr(CONTROL) && buffer->length && !mock.terminating);
    int status = 0;
    if (mock.tx_busy) {
        --mock.tx_busy;
        status = BLE_HS_ENOMEM;
    } else {
        ++mock.submissions;
    }
    indicate_status(conn, status);
    return status;
}

int ble_gatts_notify_custom(uint16_t conn, uint16_t handle, struct os_mbuf *buffer)
{
    assert(conn == mock.peer.conn_handle && mock.peer.sec_state.authenticated &&
           handle == attr(AUDIO_UP) && buffer->length && !mock.terminating);
    if (mock.tx_busy) {
        --mock.tx_busy;
        return BLE_HS_ENOMEM;
    }
    assert(mock.notifications < sizeof(mock.notification_values));
    mock.notification_values[mock.notifications++] = buffer->data[0];
    return 0;
}

int ble_att_set_preferred_mtu(uint16_t mtu) { assert(mtu == 247); return 0; }
uint16_t ble_att_mtu(uint16_t conn) { assert(conn == mock.peer.conn_handle); return mock.mtu; }
bool ble_hs_synced(void) { return mock.synced; }
bool ble_gap_adv_active(void) { return mock.advertising; }
int ble_hs_util_ensure_addr(int preferred) { assert(preferred == 0); return 0; }
int ble_hs_id_infer_auto(int privacy, uint8_t *type) { assert(!privacy); *type = 0; return 0; }
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields) { assert(fields->num_uuids128 == 1); return 0; }
int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *fields) { assert(fields->name_len); return 0; }

int ble_gap_adv_start(uint8_t type, const void *peer, int32_t duration, const struct ble_gap_adv_params *params,
                      ble_gap_event_fn *callback, void *arg)
{
    assert(type == 0 && !peer && duration == BLE_HS_FOREVER && params && mock.synced && !mock.advertising);
    mock.gap = callback;
    mock.gap_arg = arg;
    ++mock.adv_attempts;
    if (mock.adv_busy) {
        --mock.adv_busy;
        return BLE_HS_EBUSY;
    }
    mock.advertising = true;
    return 0;
}

int ble_gap_terminate(uint16_t conn, uint8_t reason)
{
    assert(conn == mock.peer.conn_handle && reason == BLE_ERR_REM_USER_CONN_TERM);
    ++mock.term_attempts;
    if (mock.term_busy) {
        --mock.term_busy;
        return mock.term_busy % 2 ? BLE_HS_EBUSY : BLE_HS_ENOMEM;
    }
    if (mock.term_error) {
        int error = mock.term_error;
        mock.term_error = 0;
        if (error == BLE_HS_ENOTCONN) {
            mock.peer.conn_handle = BLE_HS_CONN_HANDLE_NONE;
        }
        return error;
    }
    mock.terminating = true;
    return 0;
}

void ble_hs_sched_reset(int reason)
{
    assert(reason && !mock.reset_reason);
    mock.reset_reason = reason;
}

int ble_gap_conn_find(uint16_t conn, struct ble_gap_conn_desc *description)
{
    if (conn != mock.peer.conn_handle) {
        return BLE_HS_ENOTCONN;
    }
    *description = mock.peer;
    return 0;
}

int ble_gap_security_initiate(uint16_t conn)
{
    assert(conn == mock.peer.conn_handle && !mock.lock_depth);
    ++mock.pair_attempts;
    if (mock.pair_busy) {
        --mock.pair_busy;
        return BLE_HS_EBUSY;
    }
    return 0;
}

int ble_sm_inject_io(uint16_t conn, struct ble_sm_io *result)
{
    assert(conn == mock.peer.conn_handle && result->action == BLE_SM_IOACT_NUMCMP && !mock.lock_depth);
    ++mock.injected;
    mock.comparison_accepted = result->numcmp_accept;
    return 0;
}

static void pump(void)
{
    for (unsigned budget = 100; mock.scheduler.notified; --budget) {
        assert(budget);
        mock.scheduler.notified = false;
        ble_npl_eventq_put(&mock.event_queue, mock.tx_event);
    }
}

static void advance(uint64_t duration)
{
    uint64_t target = mock.now + duration;
    for (;;) {
        struct ble_npl_callout *next = NULL;
        for (size_t index = 0; index < mock.timer_count; ++index) {
            struct ble_npl_callout *timer = mock.timers[index];
            if (timer->active && timer->due <= target && (!next || timer->due < next->due)) {
                next = timer;
            }
        }
        if (!next) {
            break;
        }
        mock.now = next->due;
        next->active = false;
        ble_npl_eventq_put(&mock.event_queue, &next->event);
        pump();
    }
    mock.now = target;
}

static jz_ble_link_t link(void)
{
    jz_ble_link_t state;
    assert(jz_ble_get_link(&state) == ESP_OK);
    return state;
}

static bool app_event(const jz_ble_event_t *event, void *ctx)
{
    assert(!ctx && !mock.lock_depth);
    switch (event->type) {
    case JZ_BLE_EVENT_CONTROL_TX_DONE:
        ++mock.completions;
        mock.last_completion = event->status;
        mock.last_completion_generation = event->link.generation;
        break;
    case JZ_BLE_EVENT_AUDIO_TX_FAILED:
        assert(event->data && event->len && event->status != ESP_OK);
        ++mock.tx_failures;
        break;
    case JZ_BLE_EVENT_CONTROL_RX:
    case JZ_BLE_EVENT_AUDIO_RX:
        assert(event->data && event->len && event->link.authenticated);
        if (mock.refuse_rx) {
            return false;
        }
        if (event->type == JZ_BLE_EVENT_CONTROL_RX) {
            ++mock.rx_control;
        } else {
            ++mock.rx_audio;
        }
        break;
    case JZ_BLE_EVENT_LINK_CHANGED:
        assert(event->link.pairing_pending || event->link.pairing_number == 0);
        break;
    }
    return true;
}

static void connect_peer(uint16_t handle)
{
    assert(mock.advertising && !link().connected);
    mock.peer = (struct ble_gap_conn_desc){.conn_handle = handle};
    ++mock.connections;
    mock.advertising = false;
    mock.mtu = BLE_ATT_MTU_DFLT;
    uint32_t previous = link().generation;
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_CONNECT, .connect = {.conn_handle = handle}});
    assert(link().connected && !link().authenticated && link().generation != previous);
    assert(link().max_value_len == 20);
}

static void disconnect_peer(void)
{
    assert(link().connected);
    uint32_t previous = link().generation;
    struct ble_gap_conn_desc departing = mock.peer;
    mock.peer.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    mock.terminating = false;
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_DISCONNECT, .disconnect = {.conn = departing}});
    pump();
    assert(!link().connected && !link().pairing_pending && link().generation != previous);
}

static void subscribe(unsigned characteristic, bool enabled)
{
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_SUBSCRIBE,
        .subscribe = {.conn_handle = mock.peer.conn_handle, .attr_handle = attr(characteristic),
                      .cur_indicate = enabled && characteristic == CONTROL,
                      .cur_notify = enabled && characteristic == AUDIO_UP}});
}

static void prompt(uint32_t number, uint8_t action)
{
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_PASSKEY_ACTION,
        .passkey = {.conn_handle = mock.peer.conn_handle, .params = {.action = action, .numcmp = number}}});
}

static void security(bool authenticated, unsigned key_size, int status)
{
    mock.peer.sec_state.encrypted = status == 0;
    mock.peer.sec_state.authenticated = authenticated;
    mock.peer.sec_state.key_size = key_size;
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_ENC_CHANGE,
        .enc_change = {.conn_handle = mock.peer.conn_handle, .status = status}});
}

static void set_mtu(uint16_t mtu)
{
    mock.mtu = mtu;
    gap((struct ble_gap_event){.type = BLE_GAP_EVENT_MTU, .mtu = {.conn_handle = mock.peer.conn_handle}});
}

static int write_value(unsigned characteristic, uint16_t connection, size_t length)
{
    struct os_mbuf value = {.length = length, .data = {0x77}};
    struct ble_gatt_access_ctxt context = {.op = BLE_GATT_ACCESS_OP_WRITE_CHR, .om = &value};
    return mock.chars[characteristic].access_cb(connection, attr(characteristic), &context, NULL);
}

static void read_info_before_pairing(void)
{
    struct os_mbuf value = {0};
    struct ble_gatt_access_ctxt context = {.op = BLE_GATT_ACCESS_OP_READ_CHR, .om = &value};
    static const uint8_t expected[] = {0x4a, 0x5a, 1, 0, 244, 0, 3, 0x02};
    assert(mock.chars[INFO].access_cb(mock.peer.conn_handle, attr(INFO), &context, NULL) == 0);
    assert(value.length == sizeof(expected) && memcmp(value.data, expected, sizeof(expected)) == 0);
}

static void confirm_locally(uint32_t number, uint32_t generation)
{
    unsigned before = mock.injected;
    assert(link().pairing_pending && link().pairing_number == number);
    assert(jz_ble_confirm_pairing(generation, (number + 1) % 1000000, true) == ESP_ERR_INVALID_STATE);
    assert(jz_ble_confirm_pairing(generation + 1, number, true) == ESP_ERR_INVALID_STATE);
    assert(jz_ble_confirm_pairing(generation, number, true) == ESP_OK);
    assert(jz_ble_confirm_pairing(generation, number, true) == ESP_OK);
    assert(jz_ble_confirm_pairing(generation, number, false) == ESP_ERR_INVALID_STATE);
    pump();
    assert(mock.injected == before + 1 && mock.comparison_accepted);
    assert(!link().pairing_pending && !link().authenticated);
}

static void approve(uint32_t number, uint32_t generation)
{
    confirm_locally(number, generation);
    security(true, 16, 0);
    assert(link().authenticated && link().generation == generation);
}

static void disconnect_during_cccd_change(uint32_t generation, unsigned transient_errors)
{
    const uint8_t sample = 0x52;
    unsigned delivered = mock.notifications;
    unsigned received = mock.rx_control;
    unsigned attempts = mock.term_attempts;
    assert(jz_ble_send_audio(generation, &sample, 1) == ESP_OK);
    assert(jz_ble_disconnect(generation) == ESP_OK);
    subscribe(AUDIO_UP, false);
    subscribe(AUDIO_UP, true);
    assert(link().generation != generation);
    assert(jz_ble_disconnect(generation) == ESP_ERR_INVALID_STATE);
    assert(jz_ble_send_audio(link().generation, &sample, 1) == ESP_ERR_INVALID_STATE);
    assert(write_value(CONTROL, mock.peer.conn_handle, 1) != 0);
    mock.term_busy = transient_errors;
    pump();
    for (unsigned index = 0; index < transient_errors; ++index) {
        assert(mock.term_attempts == attempts + index + 1 && !mock.terminating);
        assert(jz_ble_send_audio(link().generation, &sample, 1) == ESP_ERR_INVALID_STATE);
        mock.scheduler.notified = true;
        pump();
        advance(499);
        assert(mock.term_attempts == attempts + index + 1);
        advance(1);
    }
    assert(mock.term_attempts == attempts + transient_errors + 1 && mock.terminating);
    assert(mock.notifications == delivered && mock.rx_control == received);
}

static void check_cccd_bounce(uint32_t generation)
{
    const uint8_t value = 0xa1;
    unsigned submitted = mock.submissions;
    unsigned completed = mock.completions;
    assert(jz_ble_send_control(generation, &value, 1) == ESP_OK);
    pump();
    assert(mock.submissions == submitted + 1 && mock.completions == completed);
    subscribe(AUDIO_UP, false);
    subscribe(AUDIO_UP, true);
    uint32_t current = link().generation;
    assert(current != generation && link().authenticated);
    assert(jz_ble_send_control(generation, &value, 1) == ESP_ERR_INVALID_STATE);
    assert(jz_ble_send_control(current, &value, 1) == ESP_ERR_TIMEOUT);
    indicate_status(mock.peer.conn_handle, BLE_HS_EDONE);
    assert(mock.completions == completed);
    assert(jz_ble_send_control(current, &value, 1) == ESP_OK);
    pump();
    indicate_status(mock.peer.conn_handle + 1, BLE_HS_EDONE);
    assert(mock.completions == completed);
    assert(jz_ble_send_control(current, &value, 1) == ESP_ERR_TIMEOUT);
    indicate_status(mock.peer.conn_handle, BLE_HS_EDONE);
    assert(mock.completions == completed + 1 && mock.last_completion == ESP_OK);
    assert(mock.last_completion_generation == current);
}

static void check_tx_backpressure(uint32_t generation)
{
    unsigned delivered = mock.notifications;
    unsigned completed = mock.completions;
    unsigned failed = mock.tx_failures;
    const uint8_t control = 0x88;
    for (uint8_t value = 0; value < 8; ++value) {
        assert(jz_ble_send_audio(generation, &value, 1) == ESP_OK);
    }
    assert(jz_ble_send_audio(generation, &control, 1) == ESP_ERR_TIMEOUT);
    assert(jz_ble_send_control(generation, &control, 1) == ESP_ERR_TIMEOUT);
    mock.tx_busy = 2;
    pump();
    assert(mock.notifications == delivered);
    advance(40);
    assert(mock.notifications == delivered + 8);
    for (uint8_t value = 0; value < 8; ++value) {
        assert(mock.notification_values[delivered + value] == value);
    }
    mock.tx_busy = 5;
    assert(jz_ble_send_control(generation, &control, 1) == ESP_OK);
    pump();
    advance(80);
    assert(mock.completions == completed + 1 && mock.last_completion == ESP_ERR_NO_MEM);
    mock.tx_busy = 5;
    assert(jz_ble_send_audio(generation, &control, 1) == ESP_OK);
    pump();
    advance(80);
    assert(mock.tx_failures == failed + 1 && mock.notifications == delivered + 8);
}

static void check_reset(uint32_t generation)
{
    const uint8_t value = 0x90;
    unsigned completed = mock.completions;
    unsigned delivered = mock.notifications;
    assert(jz_ble_send_control(generation, &value, 1) == ESP_OK);
    pump();
    assert(jz_ble_send_audio(generation, &value, 1) == ESP_OK);
    mock.synced = false;
    mock.peer.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    ble_hs_cfg.reset_cb(BLE_HS_ETIMEOUT);
    pump();
    assert(!link().connected && link().generation != generation);
    assert(mock.completions == completed && mock.notifications == delivered);
    assert(!mock.advertising);
    mock.adv_busy = 1;
    mock.synced = true;
    ble_hs_cfg.sync_cb();
    assert(!mock.advertising);
    advance(1000);
    assert(mock.advertising);
}

static void check_disconnect_terminal(uint32_t generation, int error)
{
    unsigned attempts = mock.term_attempts;
    mock.term_error = error;
    assert(jz_ble_disconnect(generation) == ESP_OK);
    pump();
    assert(mock.term_attempts == attempts + 1);
    if (error == BLE_HS_ENOTCONN) {
        assert(!link().connected && mock.advertising && !mock.reset_reason);
        advance(500);
    } else {
        assert(link().connected && !mock.advertising && mock.reset_reason == error);
        disconnect_peer(); /* The old GAP event can arrive ahead of a scheduled host reset. */
        assert(!mock.advertising);
        mock.synced = false;
        ble_hs_cfg.reset_cb(mock.reset_reason);
        mock.reset_reason = 0;
        mock.synced = true;
        ble_hs_cfg.sync_cb();
        assert(mock.advertising);
    }
    assert(mock.term_attempts == attempts + 1);
}

static void check_disconnect_timer_scope(uint32_t generation, uint16_t handle)
{
    unsigned attempts = mock.term_attempts;
    mock.term_busy = 1;
    assert(jz_ble_disconnect(generation) == ESP_OK);
    pump();
    assert(mock.term_attempts == attempts + 1 && !mock.terminating);
    advance(250);
    disconnect_peer();
    connect_peer(handle); /* The controller may immediately reuse the same handle. */
    assert(jz_ble_disconnect(generation) == ESP_ERR_INVALID_STATE);
    advance(1000);
    assert(mock.term_attempts == attempts + 1 && link().connected && !mock.terminating);
}

static void complete_host_reset(void)
{
    assert(mock.reset_reason && !mock.advertising);
    mock.synced = false;
    mock.peer.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    mock.terminating = false;
    ble_hs_cfg.reset_cb(mock.reset_reason);
    mock.reset_reason = 0;
    pump();
    assert(!link().connected && !mock.advertising);
    mock.synced = true;
    ble_hs_cfg.sync_cb();
    assert(mock.advertising);
}

static void check_busy_disconnect_limit(uint32_t generation)
{
    unsigned attempts = mock.term_attempts;
    mock.term_busy = 20;
    assert(jz_ble_disconnect(generation) == ESP_OK);
    pump();
    advance(2999);
    assert(mock.term_attempts == attempts + 6 && !mock.reset_reason);
    advance(1);
    assert(mock.term_attempts == attempts + 7 && mock.reset_reason);
    advance(2000);
    assert(mock.term_attempts == attempts + 7);
    mock.term_busy = 0;
    complete_host_reset();
}

static void check_disconnect_watchdog(uint32_t generation, int submit_status)
{
    unsigned attempts = mock.term_attempts;
    mock.term_error = submit_status;
    assert(jz_ble_disconnect(generation) == ESP_OK);
    pump();
    advance(34999);
    assert(mock.term_attempts == attempts + 1 && !mock.reset_reason);
    advance(1);
    assert(mock.term_attempts == attempts + 1 && mock.reset_reason == BLE_HS_ETIMEOUT);
    complete_host_reset();
}

static void check_late_watchdog(uint32_t generation, uint16_t handle)
{
    unsigned attempts = mock.term_attempts;
    /* The host's NPL clock uses 32-bit ticks even though the test clock does not. */
    mock.now = ((mock.now >> 32) + 1) * (UINT64_C(1) << 32) - 20000;
    assert(jz_ble_disconnect(generation) == ESP_OK);
    pump();
    struct ble_npl_callout *old = mock.last_armed_timer;
    advance(34000);
    assert(!mock.reset_reason);
    disconnect_peer();
    connect_peer(handle);
    assert(jz_ble_disconnect(link().generation) == ESP_OK);
    pump();
    advance(1000);
    /* stop removed the old queued event. Also simulate an already running timer
       callback that reposts the reused event after stop and after the new arm. */
    ble_npl_eventq_put(&mock.event_queue, &old->event);
    assert(!mock.reset_reason && mock.term_attempts == attempts + 2);
    advance(33999);
    assert(!mock.reset_reason);
    advance(1);
    assert(mock.reset_reason == BLE_HS_ETIMEOUT && mock.term_attempts == attempts + 2);
    complete_host_reset();
}

static void run_cycle(unsigned index, unsigned mode)
{
    static uint32_t previous_peer;
    uint16_t handle = (uint16_t)(0x100 + index % 3); /* Reuse realistic controller handles. */
    uint32_t number = (index * 1777u) % 1000000;
    const uint8_t byte = 0xaa;
    connect_peer(handle);
    uint32_t generation = link().generation;
    assert(jz_ble_disconnect(previous_peer) == ESP_ERR_INVALID_STATE);
    previous_peer = generation;
    read_info_before_pairing();
    assert(write_value(CONTROL, handle, 1) != 0);
    assert(write_value(AUDIO_DOWN, handle, 1) != 0);
    assert(jz_ble_send_control(generation, &byte, 1) == ESP_ERR_INVALID_STATE);
    assert(jz_ble_send_audio(generation, &byte, 1) == ESP_ERR_INVALID_STATE);
    unsigned pair_attempts = mock.pair_attempts;
    if (mode == 7) {
        mock.pair_busy = 2;
    }
    subscribe(CONTROL, true);
    subscribe(AUDIO_UP, true);
    if (mode == 7) {
        advance(400);
    }
    assert(mock.pair_attempts == pair_attempts + (mode == 7 ? 3u : 1u));

    if (mode == 4) {
        security(false, 16, 0); /* An encrypted Just Works link cannot open data. */
        assert(!link().authenticated && write_value(CONTROL, handle, 1) == BLE_ATT_ERR_INSUFFICIENT_AUTHEN);
        pump();
    } else if (mode == 10) {
        prompt(number, BLE_SM_IOACT_INPUT);
        assert(!link().pairing_pending);
        pump();
    } else if (mode == 13) {
        advance(30000);
    } else {
        prompt(number, BLE_SM_IOACT_NUMCMP);
        if (mode == 2) {
            unsigned injections = mock.injected;
            mock.term_busy = 1;
            assert(jz_ble_confirm_pairing(generation, number, false) == ESP_OK);
            pump();
            assert(!mock.terminating && mock.injected == injections + 1 && !mock.comparison_accepted);
            advance(500);
        } else if (mode == 3) {
            unsigned injections = mock.injected;
            advance(26000);
            assert(mock.injected == injections + 1 && !mock.comparison_accepted);
        } else if (mode == 5) {
            unsigned injections = mock.injected;
            assert(jz_ble_confirm_pairing(generation, number, true) == ESP_OK);
            disconnect_peer();
            assert(mock.injected == injections);
            assert(jz_ble_confirm_pairing(generation, number, true) == ESP_ERR_INVALID_STATE);
            return;
        } else if (mode == 11) {
            confirm_locally(number, generation);
            security(true, 15, 0);
            assert(!link().authenticated);
            pump();
        } else if (mode == 12) {
            confirm_locally(number, generation);
            security(false, 0, BLE_HS_ETIMEOUT);
            pump();
        } else {
            approve(number, generation);
        }
    }

    if (mode == 2 || mode == 3 || mode == 4 || (mode >= 10 && mode <= 13)) {
        assert(mock.terminating && !link().authenticated && !link().pairing_pending);
        disconnect_peer();
        assert(!mock.advertising);
        advance(1000);
        assert(mock.advertising);
        return;
    }

    switch (mode) {
    case 0: check_cccd_bounce(generation); break;
    case 1: disconnect_during_cccd_change(generation, 0); break;
    case 6: check_tx_backpressure(generation); break;
    case 7: check_reset(generation); return;
    case 8:
        set_mtu(247);
        assert(link().max_value_len == 244);
        assert(write_value(CONTROL, handle, 244) == 0);
        assert(write_value(CONTROL, handle, 245) == BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN);
        assert(write_value(AUDIO_DOWN, handle, 1) == 0);
        mock.refuse_rx = true;
        assert(write_value(CONTROL, handle, 1) == BLE_ATT_ERR_INSUFFICIENT_RES);
        mock.refuse_rx = false;
        assert(write_value(CONTROL, handle + 1, 1) != 0);
        break;
    case 9: {
        unsigned delivered = mock.notifications;
        unsigned completed = mock.completions;
        assert(jz_ble_send_control(generation, &byte, 1) == ESP_OK);
        pump();
        assert(jz_ble_send_audio(generation, &byte, 1) == ESP_OK);
        disconnect_peer();
        indicate_status(handle, BLE_HS_EDONE);
        assert(mock.completions == completed && mock.notifications == delivered);
        return;
    }
    case 14: disconnect_during_cccd_change(generation, 2); break;
    case 15: check_disconnect_terminal(generation, BLE_HS_ENOTCONN); return;
    case 16: check_disconnect_terminal(generation, BLE_HS_HCI_ERR(BLE_ERR_UNK_CONN_ID)); return;
    case 17: check_disconnect_timer_scope(generation, handle); break;
    case 18: check_busy_disconnect_limit(generation); return;
    case 19: check_disconnect_watchdog(generation, 0); return;
    case 20: check_disconnect_watchdog(generation, BLE_HS_EALREADY); return;
    case 21: check_late_watchdog(generation, handle); return;
    default: assert(false);
    }
    disconnect_peer();
    assert(mock.advertising);
}

int main(int argc, char **argv)
{
    assert(jz_ble_init(app_event, NULL) == ESP_OK && mock.host.notified);
    assert(ble_hs_cfg.sm_io_cap == BLE_HS_IO_DISPLAY_YESNO && ble_hs_cfg.sm_sc &&
           ble_hs_cfg.sm_sc_only && ble_hs_cfg.sm_mitm && !ble_hs_cfg.sm_bonding);
    assert(mock.chars[INFO].flags == BLE_GATT_CHR_F_READ);
    assert((mock.chars[CONTROL].flags & BLE_GATT_CHR_F_WRITE_AUTHEN) && mock.chars[CONTROL].min_key_size == 16);
    assert((mock.chars[AUDIO_DOWN].flags & BLE_GATT_CHR_F_WRITE_AUTHEN) && mock.chars[AUDIO_DOWN].min_key_size == 16);
    mock.synced = true;
    mock.adv_busy = 1;
    ble_hs_cfg.sync_cb();
    assert(!mock.advertising);
    advance(1000);
    assert(mock.advertising && mock.adv_attempts == 2);

    if (argc == 2 && strcmp(argv[1], "disconnect-bounce") == 0) {
        run_cycle(0, 1);
        puts("disconnect across CCCD generation change passed");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "disconnect-bounce-busy") == 0) {
        run_cycle(0, 14);
        puts("disconnect across CCCD generation change and two transient errors passed");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "disconnect-stall") == 0) {
        for (unsigned scenario = 18; scenario <= 21; ++scenario) {
            run_cycle(scenario, scenario);
        }
        puts("disconnect retry budget, completion watchdog and stale callback passed");
        return 0;
    }
    assert(argc == 1);
    for (unsigned index = 0; index < CYCLES; ++index) {
        run_cycle(index, index % SCENARIOS);
    }
    printf("BLE host stress passed: %d rounds, %d scenarios, %u physical connections, %u indication completions, "
           "%u delivered notifications, %u forced audio failures.\n",
           CYCLES, SCENARIOS, mock.connections, mock.completions, mock.notifications, mock.tx_failures);
    return 0;
}
