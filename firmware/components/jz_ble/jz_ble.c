/* SPDX-License-Identifier: Apache-2.0 */
#include "jz_ble.h"

#include <string.h>

#ifdef JZ_BLE_HOST_TEST
#include "jz_ble_test_platform.h"
#else
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "sdkconfig.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#endif

#if !defined(CONFIG_BT_NIMBLE_SECURITY_ENABLE) || !defined(CONFIG_BT_NIMBLE_SM_SC) || \
    defined(CONFIG_BT_NIMBLE_SM_SC_DEBUG_KEYS)
#error "Dumpling Go requires NimBLE Secure Connections with production keys"
#endif

#define PREFERRED_ATT_MTU (JZ_BLE_MAX_VALUE_LEN + 3)
#define TX_QUEUE_DEPTH 8
#define TX_BATCH_SIZE 4
#define TX_RETRY_LIMIT 4
#define TX_RETRY_MS 20
#define ADV_RETRY_MS 1000
#define PAIR_RETRY_LIMIT 3
#define PAIR_RETRY_MS 200
#define PAIR_START_TIMEOUT_MS 30000
#define PAIR_CONFIRMATION_MS 26000
#define PAIR_FINISH_TIMEOUT_MS 8000
#define DISCONNECT_RETRY_MS 500
#define DISCONNECT_RETRY_LIMIT 6
/* BLE link supervision permits up to 32 seconds. Allow a further 3 seconds. */
#define DISCONNECT_WATCHDOG_MS 35000
#define PAIR_NUMBER_MAX 999999u
#define SECURE_KEY_SIZE 16

#define JZ_UUID(last) \
    BLE_UUID128_INIT(last, 0x17, 0x5a, 0xec, 0x1d, 0x2d, 0x4d, 0x8d, \
                     0xf1, 0x41, 0xa7, 0x10, 0x00, 0xe4, 0xc5, 0xf1)

typedef struct {
    uint32_t generation;
    uint16_t len;
    bool control;
    uint8_t data[JZ_BLE_MAX_VALUE_LEN];
} tx_request_t;

typedef enum {
    PAIR_NO_DECISION,
    PAIR_ACCEPTED,
    PAIR_REJECTED,
} pairing_decision_t;

static const char *TAG = "jz_ble";
static const ble_uuid128_t service_uuid = JZ_UUID(0x60);
static const ble_uuid128_t info_uuid = JZ_UUID(0x61);
static const ble_uuid128_t control_uuid = JZ_UUID(0x62);
static const ble_uuid128_t audio_up_uuid = JZ_UUID(0x63);
static const ble_uuid128_t audio_down_uuid = JZ_UUID(0x64);

static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static jz_ble_link_t link_state;
static bool initialized;
static uint32_t control_generation;
static bool disconnect_requested;
static uint32_t pairing_generation;
static uint32_t pairing_number;
static pairing_decision_t pairing_decision;

/* The handle and the indication call state belong to the NimBLE host task. */
static uint16_t peer_handle = BLE_HS_CONN_HANDLE_NONE;
static uint32_t indication_generation;
static bool termination_started;
static bool termination_backing_off;
static bool termination_reset_requested;
static unsigned termination_retries;
static ble_npl_time_t termination_deadline;
static bool pairing_started;
static bool pairing_confirmed;
static bool pairing_failed;
static unsigned tx_retry_count;
static bool tx_backing_off;
static unsigned pair_retry_count;
static uint8_t own_address_type;
static uint16_t info_handle;
static uint16_t control_handle;
static uint16_t audio_up_handle;
static uint16_t audio_down_handle;

static jz_ble_event_callback_t event_callback;
static void *event_context;
static StaticQueue_t tx_queue_state;
static uint8_t tx_queue_storage[TX_QUEUE_DEPTH * sizeof(tx_request_t)];
static QueueHandle_t tx_queue;
static TaskHandle_t tx_scheduler;
static struct ble_npl_event tx_event;
static struct ble_npl_callout tx_retry;
static struct ble_npl_callout adv_retry;
static struct ble_npl_callout disconnect_timer;
static struct ble_npl_callout pair_retry;
static struct ble_npl_callout pair_timeout;

static int gap_event_cb(struct ble_gap_event *event, void *context);
static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *context, void *arg);
static void request_pairing(struct ble_npl_event *event);
static void finish_disconnect(esp_err_t status);
void ble_store_config_init(void);

static const struct ble_gatt_chr_def characteristics[] = {
    {
        .uuid = &info_uuid.u,
        .access_cb = gatt_access,
        .val_handle = &info_handle,
        .flags = BLE_GATT_CHR_F_READ,
    },
    {
        .uuid = &control_uuid.u,
        .access_cb = gatt_access,
        .val_handle = &control_handle,
        /* The CCCD stays accessible to trigger SMP on subscribe. */
        .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC |
                 BLE_GATT_CHR_F_WRITE_AUTHEN | BLE_GATT_CHR_F_INDICATE,
        .min_key_size = SECURE_KEY_SIZE,
    },
    {
        .uuid = &audio_up_uuid.u,
        .access_cb = gatt_access,
        .val_handle = &audio_up_handle,
        .flags = BLE_GATT_CHR_F_NOTIFY,
    },
    {
        .uuid = &audio_down_uuid.u,
        .access_cb = gatt_access,
        .val_handle = &audio_down_handle,
        .flags = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN,
        .min_key_size = SECURE_KEY_SIZE,
    },
    {0},
};

static const struct ble_gatt_svc_def services[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &service_uuid.u,
        .characteristics = characteristics,
    },
    {0},
};

esp_err_t jz_ble_get_link(jz_ble_link_t *link)
{
    if (!link) {
        return ESP_ERR_INVALID_ARG;
    }

    portENTER_CRITICAL(&state_lock);
    *link = link_state;
    bool started = initialized;
    portEXIT_CRITICAL(&state_lock);
    return started ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static bool emit(jz_ble_event_type_t type, esp_err_t status, const void *data, size_t len)
{
    jz_ble_event_t event = {
        .type = type,
        .status = status,
        .data = data,
        .len = len,
    };
    jz_ble_get_link(&event.link);
    return event_callback(&event, event_context);
}

static bool disconnect_pending(void)
{
    portENTER_CRITICAL(&state_lock);
    bool pending = disconnect_requested;
    portEXIT_CRITICAL(&state_lock);
    return pending;
}

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *context, void *arg)
{
    (void)arg;
    if (attr_handle == info_handle && context->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        /* Transport 1.0, packet cap, authenticated link and automatic source support. */
        static const uint8_t info[] = {'J', 'Z', 1, 0, JZ_BLE_MAX_VALUE_LEN, 0, 3, 0x02};
        return os_mbuf_append(context->om, info, sizeof(info)) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR ||
        (attr_handle != control_handle && attr_handle != audio_down_handle)) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    jz_ble_link_t link;
    jz_ble_get_link(&link);
    if (conn_handle != peer_handle || !link.encrypted || termination_started) {
        return BLE_ATT_ERR_INSUFFICIENT_ENC;
    }
    if (!link.authenticated) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    if (disconnect_pending()) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    uint16_t len = OS_MBUF_PKTLEN(context->om);
    uint8_t data[JZ_BLE_MAX_VALUE_LEN];
    if (len == 0 || len > link.max_value_len || len > sizeof(data)) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (ble_hs_mbuf_to_flat(context->om, data, len, NULL) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    jz_ble_event_type_t type = attr_handle == control_handle
                                   ? JZ_BLE_EVENT_CONTROL_RX : JZ_BLE_EVENT_AUDIO_RX;
    return emit(type, ESP_OK, data, len) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static void tx_scheduler_task(void *context)
{
    (void)context;
    /* Posting can block on the NimBLE event queue. Keep it off the host and app tasks. */
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &tx_event);
    }
}

static uint32_t next_generation(uint32_t generation)
{
    return generation == UINT32_MAX ? 1 : generation + 1;
}

/* The caller holds state_lock so losing readiness cannot race a queue reservation. */
static bool ready_locked(void)
{
    return link_state.connected && link_state.encrypted && link_state.authenticated &&
           link_state.control_subscribed && link_state.audio_subscribed;
}

static bool release_control(uint32_t generation)
{
    portENTER_CRITICAL(&state_lock);
    bool released = control_generation == generation;
    if (released) {
        control_generation = 0;
    }
    portEXIT_CRITICAL(&state_lock);
    return released;
}

static esp_err_t enqueue_tx(uint32_t generation, bool control, const void *data, size_t len)
{
    if (!data || len == 0 || len > JZ_BLE_MAX_VALUE_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    portENTER_CRITICAL(&state_lock);
    esp_err_t result = ESP_OK;
    if (!link_state.connected || link_state.generation != generation || !link_state.encrypted ||
        !link_state.authenticated ||
        disconnect_requested ||
        !(control ? link_state.control_subscribed : link_state.audio_subscribed)) {
        result = ESP_ERR_INVALID_STATE;
    } else if (len > link_state.max_value_len) {
        result = ESP_ERR_INVALID_SIZE;
    } else if (control && control_generation != 0) {
        result = ESP_ERR_TIMEOUT;
    } else if (control) {
        control_generation = generation;
    }
    portEXIT_CRITICAL(&state_lock);
    if (result != ESP_OK) {
        return result;
    }

    tx_request_t request = {.generation = generation, .len = len, .control = control};
    memcpy(request.data, data, len);
    if (xQueueSend(tx_queue, &request, 0) != pdPASS) {
        if (control) {
            release_control(generation);
        }
        return ESP_ERR_TIMEOUT;
    }
    xTaskNotifyGive(tx_scheduler);
    return ESP_OK;
}

esp_err_t jz_ble_send_control(uint32_t generation, const void *data, size_t len)
{
    return enqueue_tx(generation, true, data, len);
}

esp_err_t jz_ble_send_audio(uint32_t generation, const void *data, size_t len)
{
    return enqueue_tx(generation, false, data, len);
}

esp_err_t jz_ble_disconnect(uint32_t generation)
{
    portENTER_CRITICAL(&state_lock);
    bool current = link_state.connected && link_state.generation == generation;
    if (current) {
        /* The generation authorizes the request. Once accepted it belongs to
           the physical peer and survives a subscription-only generation change. */
        disconnect_requested = true;
    }
    portEXIT_CRITICAL(&state_lock);
    if (!current) {
        return ESP_ERR_INVALID_STATE;
    }
    xTaskNotifyGive(tx_scheduler);
    return ESP_OK;
}

esp_err_t jz_ble_confirm_pairing(uint32_t generation, uint32_t number, bool accepted)
{
    if (number > PAIR_NUMBER_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    pairing_decision_t decision = accepted ? PAIR_ACCEPTED : PAIR_REJECTED;
    portENTER_CRITICAL(&state_lock);
    bool matching = link_state.connected && link_state.generation == generation &&
                    pairing_generation == generation && pairing_number == number;
    bool queue = matching && !disconnect_requested && link_state.pairing_pending &&
                 pairing_decision == PAIR_NO_DECISION;
    bool duplicate = matching && pairing_decision == decision;
    if (queue) {
        pairing_decision = decision;
    }
    portEXIT_CRITICAL(&state_lock);
    if (queue) {
        xTaskNotifyGive(tx_scheduler);
    }
    return queue || duplicate ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t tx_status(int rc)
{
    switch (rc) {
    case 0:
    case BLE_HS_EDONE:
        return ESP_OK;
    case BLE_HS_ENOMEM:
        return ESP_ERR_NO_MEM;
    case BLE_HS_ETIMEOUT:
        return ESP_ERR_TIMEOUT;
    case BLE_HS_ENOTCONN:
        return ESP_ERR_INVALID_STATE;
    case BLE_HS_EMSGSIZE:
        return ESP_ERR_INVALID_SIZE;
    case BLE_HS_EAGAIN:
    case BLE_HS_EBUSY:
    case BLE_HS_EALREADY:
        return ESP_ERR_TIMEOUT;
    default:
        return ESP_FAIL;
    }
}

static bool temporarily_busy(int rc)
{
    return rc == BLE_HS_ENOMEM || rc == BLE_HS_EAGAIN || rc == BLE_HS_EBUSY;
}

static void fail_pairing(esp_err_t status)
{
    if (pairing_failed || peer_handle == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    pairing_failed = true;
    pairing_confirmed = false;
    ble_npl_callout_stop(&pair_retry);
    ble_npl_callout_stop(&pair_timeout);
    portENTER_CRITICAL(&state_lock);
    bool was_ready = ready_locked();
    link_state.pairing_pending = false;
    link_state.pairing_number = 0;
    link_state.authenticated = false;
    if (was_ready) {
        link_state.generation = next_generation(link_state.generation);
    }
    disconnect_requested = true;
    portEXIT_CRITICAL(&state_lock);
    emit(JZ_BLE_EVENT_LINK_CHANGED, status, NULL, 0);
    xTaskNotifyGive(tx_scheduler);
}

static bool apply_pairing_decision(bool expired)
{
    portENTER_CRITICAL(&state_lock);
    bool current = link_state.connected && !disconnect_requested && link_state.pairing_pending &&
                   pairing_generation == link_state.generation && pairing_number == link_state.pairing_number;
    pairing_decision_t decision = expired ? PAIR_REJECTED : pairing_decision;
    bool apply = current && decision != PAIR_NO_DECISION;
    if (apply) {
        link_state.pairing_pending = false;
        link_state.pairing_number = 0;
        pairing_decision = decision;
    }
    portEXIT_CRITICAL(&state_lock);
    if (!apply) {
        return false;
    }

    pairing_confirmed = decision == PAIR_ACCEPTED;
    if (pairing_confirmed) {
        if (ble_npl_callout_reset(&pair_timeout, ble_npl_time_ms_to_ticks32(PAIR_FINISH_TIMEOUT_MS)) != BLE_NPL_OK) {
            fail_pairing(ESP_FAIL);
            return true;
        }
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
    }
    struct ble_sm_io result = {
        .action = BLE_SM_IOACT_NUMCMP,
        .numcmp_accept = pairing_confirmed,
    };
    /* Inject after returning from the GAP callback that requested the choice. */
    int rc = ble_sm_inject_io(peer_handle, &result);
    if (rc != 0 || decision != PAIR_ACCEPTED) {
        fail_pairing(expired ? ESP_ERR_TIMEOUT : ESP_FAIL);
    }
    return true;
}

static void pairing_timed_out(struct ble_npl_event *event)
{
    (void)event;
    if (!pairing_failed && !apply_pairing_decision(true)) {
        jz_ble_link_t link;
        jz_ble_get_link(&link);
        if (link.connected && !link.authenticated) {
            fail_pairing(ESP_ERR_TIMEOUT);
        }
    }
}

static int send_to_peer(const tx_request_t *request, const jz_ble_link_t *link)
{
    if (!link->encrypted || !link->authenticated ||
        !(request->control ? link->control_subscribed : link->audio_subscribed)) {
        return BLE_HS_ENOTCONN;
    }
    if (request->len > link->max_value_len) {
        return BLE_HS_EMSGSIZE;
    }
    struct os_mbuf *value = ble_hs_mbuf_from_flat(request->data, request->len);
    if (!value) {
        return BLE_HS_ENOMEM;
    }

    if (!request->control) {
        return ble_gatts_notify_custom(peer_handle, audio_up_handle, value);
    }
    int rc = ble_gatts_indicate_custom(peer_handle, control_handle, value);
    /* NimBLE calls NOTIFY_TX synchronously for the submission. Only a later
       event can complete the ATT indication accepted here. */
    if (rc == 0) {
        indication_generation = request->generation;
    }
    return rc;
}

static bool arm_disconnect_timer(uint32_t duration_ms)
{
    ble_npl_time_t interval = ble_npl_time_ms_to_ticks32(duration_ms);
    termination_deadline = ble_npl_time_get() + interval;
    return ble_npl_callout_reset(&disconnect_timer, interval) == BLE_NPL_OK;
}

static void reset_after_disconnect_failure(int status)
{
    ESP_LOGW(TAG, "Disconnect failed (%d). Resynchronizing BLE host", status);
    termination_reset_requested = true;
    termination_backing_off = false;
    termination_started = true;
    emit(JZ_BLE_EVENT_LINK_CHANGED, tx_status(status), NULL, 0);
    ble_hs_sched_reset(status);
}

static bool process_disconnect_request(void)
{
    if (termination_backing_off) {
        return true;
    }
    if (termination_started || !disconnect_pending()) {
        return termination_started;
    }

    int rc = ble_gap_terminate(peer_handle, BLE_ERR_REM_USER_CONN_TERM);
    if (rc == 0 || rc == BLE_HS_EALREADY) {
        termination_started = true;
        if (!arm_disconnect_timer(DISCONNECT_WATCHDOG_MS)) {
            reset_after_disconnect_failure(BLE_HS_ETIMEOUT);
        }
        return true;
    }
    if (rc == BLE_HS_ENOTCONN) {
        finish_disconnect(ESP_OK);
        return true;
    }

    bool retryable = temporarily_busy(rc) || rc == BLE_HS_HCI_ERR(BLE_ERR_CTLR_BUSY) ||
                     rc == BLE_HS_HCI_ERR(BLE_ERR_MEM_CAPACITY);
    if (retryable && termination_retries < DISCONNECT_RETRY_LIMIT && arm_disconnect_timer(DISCONNECT_RETRY_MS)) {
        ++termination_retries;
        termination_backing_off = true;
        return true;
    }

    reset_after_disconnect_failure(rc);
    return true;
}

static void disconnect_timer_expired(struct ble_npl_event *event)
{
    (void)event;
    if (termination_reset_requested || !(termination_started || termination_backing_off) || !disconnect_pending()) {
        return;
    }
    /* Stop removes queued events, but an in-flight timer callback can post the
       reused event again. Only act when this physical peer's deadline expires. */
    ble_npl_time_t remaining = termination_deadline - ble_npl_time_get();
    if (remaining != 0 && remaining <= INT32_MAX) {
        if (ble_npl_callout_reset(&disconnect_timer, remaining) != BLE_NPL_OK) {
            reset_after_disconnect_failure(BLE_HS_ETIMEOUT);
        }
        return;
    }
    if (termination_started) {
        reset_after_disconnect_failure(BLE_HS_ETIMEOUT);
        return;
    }
    termination_backing_off = false;
    process_disconnect_request();
}

static void drain_tx(struct ble_npl_event *event)
{
    (void)event;
    if (process_disconnect_request()) {
        return;
    }
    apply_pairing_decision(false);
    if (pairing_failed || tx_backing_off) {
        return;
    }
    tx_request_t request;
    for (int index = 0; index < TX_BATCH_SIZE && xQueuePeek(tx_queue, &request, 0) == pdPASS; ++index) {
        if (disconnect_pending()) {
            break;
        }
        jz_ble_link_t link;
        jz_ble_get_link(&link);
        bool current = link.connected && link.generation == request.generation;
        int rc = current ? send_to_peer(&request, &link) : BLE_HS_ENOTCONN;
        if ((temporarily_busy(rc) || (request.control && rc == BLE_HS_EALREADY)) &&
            tx_retry_count < TX_RETRY_LIMIT) {
            ++tx_retry_count;
            if (ble_npl_callout_reset(&tx_retry, ble_npl_time_ms_to_ticks32(TX_RETRY_MS)) == BLE_NPL_OK) {
                tx_backing_off = true;
                return;
            }
        }
        /* One consumer owns the head. Keep it in place until sent or rejected. */
        xQueueReceive(tx_queue, &request, 0);
        tx_retry_count = 0;
        if (rc == 0) {
            continue;
        }
        if (request.control) {
            if (release_control(request.generation) && current) {
                emit(JZ_BLE_EVENT_CONTROL_TX_DONE, tx_status(rc), NULL, 0);
            }
        } else if (current) {
            emit(JZ_BLE_EVENT_AUDIO_TX_FAILED, tx_status(rc), request.data, request.len);
        }
    }

    if (uxQueueMessagesWaiting(tx_queue) != 0) {
        xTaskNotifyGive(tx_scheduler);
    }
}

static void retry_tx(struct ble_npl_event *event)
{
    tx_backing_off = false;
    drain_tx(event);
}

static void advertise(struct ble_npl_event *event)
{
    (void)event;
    if (peer_handle != BLE_HS_CONN_HANDLE_NONE || termination_reset_requested ||
        !ble_hs_synced() || ble_gap_adv_active()) {
        return;
    }

    struct ble_hs_adv_fields advertising = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128 = &service_uuid,
        .num_uuids128 = 1,
        .uuids128_is_complete = 1,
    };
    struct ble_hs_adv_fields scan_response = {
        .name = (const uint8_t *)JZ_BLE_DEVICE_NAME,
        .name_len = sizeof(JZ_BLE_DEVICE_NAME) - 1,
        .name_is_complete = 1,
    };
    struct ble_gap_adv_params params = {
        .conn_mode = BLE_GAP_CONN_MODE_UND,
        .disc_mode = BLE_GAP_DISC_MODE_GEN,
        .itvl_min = BLE_GAP_ADV_ITVL_MS(160),
        .itvl_max = BLE_GAP_ADV_ITVL_MS(240),
    };

    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &own_address_type);
    }
    if (rc == 0) {
        rc = ble_gap_adv_set_fields(&advertising);
    }
    if (rc == 0) {
        rc = ble_gap_adv_rsp_set_fields(&scan_response);
    }
    if (rc == 0) {
        rc = ble_gap_adv_start(own_address_type, NULL, BLE_HS_FOREVER, &params, gap_event_cb, NULL);
    }
    if (rc != 0) {
        ESP_LOGW(TAG, "Advertising start failed (%d)", rc);
        ble_npl_callout_reset(&adv_retry, ble_npl_time_ms_to_ticks32(ADV_RETRY_MS));
    }
}

static void disconnect_link(esp_err_t status)
{
    peer_handle = BLE_HS_CONN_HANDLE_NONE;
    termination_started = false;
    termination_backing_off = false;
    termination_retries = 0;
    termination_deadline = 0;
    pairing_started = false;
    pairing_confirmed = false;
    pairing_failed = false;
    indication_generation = 0;
    pair_retry_count = 0;
    ble_npl_callout_stop(&pair_retry);
    ble_npl_callout_stop(&pair_timeout);
    ble_npl_callout_stop(&disconnect_timer);
    ble_npl_callout_stop(&tx_retry);
    tx_backing_off = false;
    tx_retry_count = 0;
    portENTER_CRITICAL(&state_lock);
    bool was_connected = link_state.connected;
    link_state = (jz_ble_link_t){
        .generation = was_connected ? next_generation(link_state.generation) : link_state.generation,
    };
    control_generation = 0;
    disconnect_requested = false;
    pairing_generation = 0;
    pairing_number = 0;
    pairing_decision = PAIR_NO_DECISION;
    portEXIT_CRITICAL(&state_lock);
    xTaskNotifyGive(tx_scheduler);
    if (was_connected) {
        emit(JZ_BLE_EVENT_LINK_CHANGED, status, NULL, 0);
    }
}

static void finish_disconnect(esp_err_t status)
{
    bool back_off = pairing_failed;
    disconnect_link(status);
    if (!back_off ||
        ble_npl_callout_reset(&adv_retry, ble_npl_time_ms_to_ticks32(ADV_RETRY_MS)) != BLE_NPL_OK) {
        advertise(NULL);
    }
}

static void update_subscription(const struct ble_gap_event *event)
{
    if (event->subscribe.conn_handle != peer_handle ||
        (event->subscribe.attr_handle != control_handle && event->subscribe.attr_handle != audio_up_handle)) {
        return;
    }

    bool changing_control = event->subscribe.attr_handle == control_handle;
    portENTER_CRITICAL(&state_lock);
    bool was_ready = ready_locked();
    bool changed;
    if (changing_control) {
        changed = link_state.control_subscribed != event->subscribe.cur_indicate;
        link_state.control_subscribed = event->subscribe.cur_indicate;
    } else {
        changed = link_state.audio_subscribed != event->subscribe.cur_notify;
        link_state.audio_subscribed = event->subscribe.cur_notify;
    }
    if (was_ready && !ready_locked()) {
        link_state.generation = next_generation(link_state.generation);
    }
    bool pair = changing_control && changed && link_state.control_subscribed &&
                !link_state.authenticated && !link_state.pairing_pending;
    portEXIT_CRITICAL(&state_lock);
    if (changed) {
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
    }

    /* Reading public info needs no pairing. The control subscription starts SMP. */
    if (pair) {
        pair_retry_count = 0;
        request_pairing(NULL);
    } else if (changing_control && !event->subscribe.cur_indicate) {
        ble_npl_callout_stop(&pair_retry);
    }
}

static void request_pairing(struct ble_npl_event *event)
{
    (void)event;
    jz_ble_link_t link;
    jz_ble_get_link(&link);
    if (!link.connected || !link.control_subscribed || link.authenticated ||
        pairing_started || pairing_failed || termination_started || disconnect_pending()) {
        return;
    }
    int rc = ble_gap_security_initiate(peer_handle);
    if (rc == 0 || rc == BLE_HS_EALREADY) {
        pairing_started = true;
        if (ble_npl_callout_reset(&pair_timeout, ble_npl_time_ms_to_ticks32(PAIR_START_TIMEOUT_MS)) != BLE_NPL_OK) {
            fail_pairing(ESP_FAIL);
        }
        return;
    }
    if (temporarily_busy(rc) && pair_retry_count < PAIR_RETRY_LIMIT) {
        ++pair_retry_count;
        if (ble_npl_callout_reset(&pair_retry, ble_npl_time_ms_to_ticks32(PAIR_RETRY_MS)) == BLE_NPL_OK) {
            return;
        }
    }
    ESP_LOGW(TAG, "Pairing request failed (%d)", rc);
    fail_pairing(tx_status(rc));
}

static void show_comparison(const struct ble_gap_event *event)
{
    if (event->passkey.conn_handle != peer_handle || termination_started || pairing_failed) {
        return;
    }
    if (event->passkey.params.action != BLE_SM_IOACT_NUMCMP) {
        fail_pairing(ESP_ERR_NOT_SUPPORTED);
        return;
    }
    uint32_t number = event->passkey.params.numcmp;
    portENTER_CRITICAL(&state_lock);
    bool valid = number <= PAIR_NUMBER_MAX && pairing_generation == 0 && !disconnect_requested;
    if (valid) {
        pairing_generation = link_state.generation;
        pairing_number = number;
        link_state.pairing_pending = true;
        link_state.pairing_number = number;
    }
    portEXIT_CRITICAL(&state_lock);
    if (!valid) {
        fail_pairing(ESP_ERR_NOT_SUPPORTED);
        return;
    }

    pairing_started = true;
    ble_npl_callout_stop(&pair_retry);
    if (ble_npl_callout_reset(&pair_timeout, ble_npl_time_ms_to_ticks32(PAIR_CONFIRMATION_MS)) != BLE_NPL_OK) {
        fail_pairing(ESP_FAIL);
        return;
    }
    emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
}

static int gap_event_cb(struct ble_gap_event *event, void *context)
{
    (void)context;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            advertise(NULL);
            break;
        }
        if (peer_handle != BLE_HS_CONN_HANDLE_NONE) {
            if (peer_handle != event->connect.conn_handle) {
                ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            }
            break;
        }
        ble_npl_callout_stop(&adv_retry);
        peer_handle = event->connect.conn_handle;
        portENTER_CRITICAL(&state_lock);
        link_state = (jz_ble_link_t){
            .connected = true,
            .mtu = BLE_ATT_MTU_DFLT,
            .max_value_len = BLE_ATT_MTU_DFLT - 3,
            .generation = next_generation(link_state.generation),
        };
        portEXIT_CRITICAL(&state_lock);
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        if (event->disconnect.conn.conn_handle == peer_handle) {
            finish_disconnect(ESP_OK);
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise(NULL);
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        update_subscription(event);
        break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        show_comparison(event);
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        if (event->repeat_pairing.conn_handle == peer_handle) {
            fail_pairing(ESP_ERR_INVALID_STATE);
        }
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (event->enc_change.conn_handle != peer_handle) {
            break;
        }
        struct ble_gap_conn_desc description;
        bool encrypted = ble_gap_conn_find(peer_handle, &description) == 0 && description.sec_state.encrypted;
        bool authenticated = encrypted && event->enc_change.status == 0 && pairing_confirmed && !pairing_failed &&
                             description.sec_state.authenticated && description.sec_state.key_size == SECURE_KEY_SIZE;
        ble_npl_callout_stop(&pair_retry);
        portENTER_CRITICAL(&state_lock);
        bool was_ready = ready_locked();
        link_state.encrypted = encrypted;
        link_state.authenticated = authenticated;
        if (was_ready && !ready_locked()) {
            link_state.generation = next_generation(link_state.generation);
        }
        portEXIT_CRITICAL(&state_lock);
        if (authenticated) {
            ble_npl_callout_stop(&pair_timeout);
            emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
        } else {
            esp_err_t status = event->enc_change.status == 0 ? ESP_ERR_INVALID_STATE : tx_status(event->enc_change.status);
            fail_pairing(status);
        }
        break;
    }
    case BLE_GAP_EVENT_MTU: {
        if (event->mtu.conn_handle != peer_handle) {
            break;
        }
        uint16_t mtu = ble_att_mtu(peer_handle);
        if (mtu < BLE_ATT_MTU_DFLT) {
            break;
        }
        uint16_t capacity = mtu - 3;
        portENTER_CRITICAL(&state_lock);
        bool changed = link_state.mtu != mtu;
        link_state.mtu = mtu;
        link_state.max_value_len = capacity < JZ_BLE_MAX_VALUE_LEN ? capacity : JZ_BLE_MAX_VALUE_LEN;
        portEXIT_CRITICAL(&state_lock);
        if (changed) {
            emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
        }
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_TX:
        /* A zero status only means submitted. Synchronous submission failures
           arrive before indication_generation is set and are handled by drain_tx. */
        if (event->notify_tx.conn_handle == peer_handle && event->notify_tx.attr_handle == control_handle &&
            event->notify_tx.indication && event->notify_tx.status != 0 && indication_generation != 0) {
            uint32_t completed = indication_generation;
            indication_generation = 0;
            jz_ble_link_t link;
            jz_ble_get_link(&link);
            if (release_control(completed) && link.generation == completed) {
                emit(JZ_BLE_EVENT_CONTROL_TX_DONE, tx_status(event->notify_tx.status), NULL, 0);
            }
        }
        break;
    default:
        break;
    }
    return 0;
}

static void host_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE host reset (%d)", reason);
    ble_npl_callout_stop(&adv_retry);
    disconnect_link(ESP_FAIL);
}

static void host_sync(void)
{
    termination_reset_requested = false;
    advertise(NULL);
}

static void host_task(void *context)
{
    (void)context;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    nimble_port_run();
    vTaskDelete(NULL);
}

esp_err_t jz_ble_init(jz_ble_event_callback_t callback, void *context)
{
    if (!callback) {
        return ESP_ERR_INVALID_ARG;
    }
    if (initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t result = nimble_port_init();
    if (result != ESP_OK) {
        return result;
    }
    ble_hs_cfg.reset_cb = host_reset;
    ble_hs_cfg.sync_cb = host_sync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_YESNO;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_sc_only = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_our_key_dist = 0;
    ble_hs_cfg.sm_their_key_dist = 0;
    ble_store_config_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_svc_gap_device_name_set(JZ_BLE_DEVICE_NAME);
    if (rc == 0) {
        rc = ble_gatts_count_cfg(services);
    }
    if (rc == 0) {
        rc = ble_gatts_add_svcs(services);
    }
    if (rc == 0) {
        rc = ble_att_set_preferred_mtu(PREFERRED_ATT_MTU);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT initialization failed (%d)", rc);
        nimble_port_deinit();
        return ESP_FAIL;
    }

    tx_queue = xQueueCreateStatic(TX_QUEUE_DEPTH, sizeof(tx_request_t), tx_queue_storage, &tx_queue_state);
    ble_npl_event_init(&tx_event, drain_tx, NULL);
    struct ble_npl_eventq *host_queue = nimble_port_get_dflt_eventq();
    const struct {
        struct ble_npl_callout *timer;
        ble_npl_event_fn *callback;
    } timers[] = {
        {&tx_retry, retry_tx},
        {&adv_retry, advertise},
        {&disconnect_timer, disconnect_timer_expired},
        {&pair_retry, request_pairing},
        {&pair_timeout, pairing_timed_out},
    };
    size_t started_timers = 0;
    for (; started_timers < sizeof(timers) / sizeof(timers[0]); ++started_timers) {
        if (ble_npl_callout_init(timers[started_timers].timer, host_queue,
                                 timers[started_timers].callback, NULL) != 0) {
            goto out_of_memory;
        }
    }
    if (xTaskCreate(tx_scheduler_task, "jz_ble_tx", 2048, NULL, tskIDLE_PRIORITY + 2, &tx_scheduler) != pdPASS) {
        goto out_of_memory;
    }
    TaskHandle_t host_handle;
    /* The IDF convenience wrapper does not report a host-task allocation failure. */
    if (xTaskCreatePinnedToCore(host_task, "nimble_host", NIMBLE_HS_STACK_SIZE, NULL,
                                configMAX_PRIORITIES - 4, &host_handle, NIMBLE_CORE) != pdPASS) {
        vTaskDelete(tx_scheduler);
        goto out_of_memory;
    }
    event_callback = callback;
    event_context = context;
    portENTER_CRITICAL(&state_lock);
    initialized = true;
    portEXIT_CRITICAL(&state_lock);
    xTaskNotifyGive(host_handle);
    return ESP_OK;

out_of_memory:
    while (started_timers != 0) {
        ble_npl_callout_deinit(timers[--started_timers].timer);
    }
    ble_npl_event_deinit(&tx_event);
    nimble_port_deinit();
    return ESP_ERR_NO_MEM;
}
