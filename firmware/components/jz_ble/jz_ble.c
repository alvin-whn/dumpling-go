/* SPDX-License-Identifier: Apache-2.0 */
#include "jz_ble.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define PREFERRED_ATT_MTU (JZ_BLE_MAX_VALUE_LEN + 3)
#define TX_QUEUE_DEPTH 8
#define TX_BATCH_SIZE 4

#define JZ_UUID(last) \
    BLE_UUID128_INIT(last, 0x17, 0x5a, 0xec, 0x1d, 0x2d, 0x4d, 0x8d, \
                     0xf1, 0x41, 0xa7, 0x10, 0x00, 0xe4, 0xc5, 0xf1)

typedef struct {
    uint32_t generation;
    uint16_t len;
    bool control;
    uint8_t data[JZ_BLE_MAX_VALUE_LEN];
} tx_request_t;

static const char *TAG = "jz_ble";
static const ble_uuid128_t service_uuid = JZ_UUID(0x60);
static const ble_uuid128_t info_uuid = JZ_UUID(0x61);
static const ble_uuid128_t control_uuid = JZ_UUID(0x62);
static const ble_uuid128_t audio_up_uuid = JZ_UUID(0x63);
static const ble_uuid128_t audio_down_uuid = JZ_UUID(0x64);

static portMUX_TYPE state_lock = portMUX_INITIALIZER_UNLOCKED;
static jz_ble_link_t link_state;
static bool initialized;
static bool control_pending;

/* The handle and the indication call state belong to the NimBLE host task. */
static uint16_t peer_handle = BLE_HS_CONN_HANDLE_NONE;
static bool calling_indicate;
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

static int gap_event_cb(struct ble_gap_event *event, void *context);
static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *context, void *arg);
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
        .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_INDICATE,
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
        .flags = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC,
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

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *context, void *arg)
{
    (void)arg;
    if (attr_handle == info_handle && context->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        /* Signature, transport version 1.0, packet cap u16 LE, require encryption. */
        static const uint8_t info[] = {'J', 'Z', 1, 0, JZ_BLE_MAX_VALUE_LEN, 0, 1, 0};
        return os_mbuf_append(context->om, info, sizeof(info)) == 0
                   ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR ||
        (attr_handle != control_handle && attr_handle != audio_down_handle)) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    jz_ble_link_t link;
    jz_ble_get_link(&link);
    if (conn_handle != peer_handle || !link.encrypted) {
        return BLE_ATT_ERR_INSUFFICIENT_ENC;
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

static bool release_control(uint32_t generation)
{
    portENTER_CRITICAL(&state_lock);
    bool released = link_state.generation == generation && control_pending;
    if (released) {
        control_pending = false;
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
        !(control ? link_state.control_subscribed : link_state.audio_subscribed)) {
        result = ESP_ERR_INVALID_STATE;
    } else if (len > link_state.max_value_len) {
        result = ESP_ERR_INVALID_SIZE;
    } else if (control && control_pending) {
        result = ESP_ERR_TIMEOUT;
    } else if (control) {
        control_pending = true;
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
    default:
        return ESP_FAIL;
    }
}

static esp_err_t send_to_peer(const tx_request_t *request, const jz_ble_link_t *link)
{
    if (!link->encrypted || !(request->control ? link->control_subscribed : link->audio_subscribed)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (request->len > link->max_value_len) {
        return ESP_ERR_INVALID_SIZE;
    }
    struct os_mbuf *value = ble_hs_mbuf_from_flat(request->data, request->len);
    if (!value) {
        return ESP_ERR_NO_MEM;
    }

    if (!request->control) {
        return tx_status(ble_gatts_notify_custom(peer_handle, audio_up_handle, value));
    }
    calling_indicate = true;
    int rc = ble_gatts_indicate_custom(peer_handle, control_handle, value);
    calling_indicate = false;
    return tx_status(rc);
}

static void drain_tx(struct ble_npl_event *event)
{
    (void)event;
    tx_request_t request;
    for (int index = 0; index < TX_BATCH_SIZE && xQueueReceive(tx_queue, &request, 0) == pdPASS; ++index) {
        jz_ble_link_t link;
        jz_ble_get_link(&link);
        if (!link.connected || link.generation != request.generation) {
            continue;
        }

        esp_err_t result = send_to_peer(&request, &link);
        if (result == ESP_OK) {
            continue;
        }
        if (request.control) {
            if (release_control(request.generation)) {
                emit(JZ_BLE_EVENT_CONTROL_TX_DONE, result, NULL, 0);
            }
        } else {
            emit(JZ_BLE_EVENT_AUDIO_TX_FAILED, result, request.data, request.len);
        }
    }

    if (uxQueueMessagesWaiting(tx_queue) != 0) {
        xTaskNotifyGive(tx_scheduler);
    }
}

static void advertise(void)
{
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

    int rc = ble_gap_adv_set_fields(&advertising);
    if (rc == 0) {
        rc = ble_gap_adv_rsp_set_fields(&scan_response);
    }
    if (rc == 0) {
        rc = ble_gap_adv_start(own_address_type, NULL, BLE_HS_FOREVER, &params, gap_event_cb, NULL);
    }
    if (rc != 0) {
        ESP_LOGW(TAG, "Advertising start failed (%d)", rc);
    }
}

static void disconnect_link(esp_err_t status)
{
    peer_handle = BLE_HS_CONN_HANDLE_NONE;
    portENTER_CRITICAL(&state_lock);
    bool was_connected = link_state.connected;
    link_state = (jz_ble_link_t){.generation = link_state.generation};
    control_pending = false;
    portEXIT_CRITICAL(&state_lock);
    if (was_connected) {
        emit(JZ_BLE_EVENT_LINK_CHANGED, status, NULL, 0);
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
    if (changing_control) {
        link_state.control_subscribed = event->subscribe.cur_indicate;
    } else {
        link_state.audio_subscribed = event->subscribe.cur_notify;
    }
    bool pair = changing_control && link_state.control_subscribed && !link_state.encrypted;
    portEXIT_CRITICAL(&state_lock);
    emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);

    /* Reading public info needs no pairing. The control subscription starts SMP. */
    if (pair) {
        int rc = ble_gap_security_initiate(peer_handle);
        if (rc != 0 && rc != BLE_HS_EALREADY) {
            ESP_LOGW(TAG, "Pairing request failed (%d)", rc);
            emit(JZ_BLE_EVENT_LINK_CHANGED, tx_status(rc), NULL, 0);
        }
    }
}

static int gap_event_cb(struct ble_gap_event *event, void *context)
{
    (void)context;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            advertise();
            break;
        }
        peer_handle = event->connect.conn_handle;
        portENTER_CRITICAL(&state_lock);
        link_state = (jz_ble_link_t){
            .connected = true,
            .mtu = BLE_ATT_MTU_DFLT,
            .max_value_len = BLE_ATT_MTU_DFLT - 3,
            .generation = link_state.generation + 1,
        };
        portEXIT_CRITICAL(&state_lock);
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        disconnect_link(ESP_OK);
        advertise();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (peer_handle == BLE_HS_CONN_HANDLE_NONE) {
            advertise();
        }
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        update_subscription(event);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
        if (event->enc_change.conn_handle != peer_handle) {
            break;
        }
        struct ble_gap_conn_desc description;
        bool encrypted = ble_gap_conn_find(peer_handle, &description) == 0 &&
                         description.sec_state.encrypted;
        portENTER_CRITICAL(&state_lock);
        link_state.encrypted = encrypted;
        portEXIT_CRITICAL(&state_lock);
        emit(JZ_BLE_EVENT_LINK_CHANGED, tx_status(event->enc_change.status), NULL, 0);
        break;
    }
    case BLE_GAP_EVENT_MTU: {
        if (event->mtu.conn_handle != peer_handle) {
            break;
        }
        uint16_t mtu = ble_att_mtu(peer_handle);
        uint16_t capacity = mtu >= BLE_ATT_MTU_DFLT ? mtu - 3 : 0;
        portENTER_CRITICAL(&state_lock);
        link_state.mtu = mtu;
        link_state.max_value_len = capacity < JZ_BLE_MAX_VALUE_LEN ? capacity : JZ_BLE_MAX_VALUE_LEN;
        portEXIT_CRITICAL(&state_lock);
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_OK, NULL, 0);
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_TX:
        /* A zero status here only means the indication was submitted. */
        if (event->notify_tx.conn_handle == peer_handle && event->notify_tx.attr_handle == control_handle &&
            event->notify_tx.indication && event->notify_tx.status != 0 && !calling_indicate) {
            jz_ble_link_t link;
            jz_ble_get_link(&link);
            if (release_control(link.generation)) {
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
    disconnect_link(ESP_FAIL);
}

static void host_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &own_address_type);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "No Bluetooth address (%d)", rc);
        emit(JZ_BLE_EVENT_LINK_CHANGED, ESP_FAIL, NULL, 0);
        return;
    }
    advertise();
}

static void host_task(void *context)
{
    (void)context;
    nimble_port_run();
    nimble_port_freertos_deinit();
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
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = 0;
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
    if (xTaskCreate(tx_scheduler_task, "jz_ble_tx", 2048, NULL, tskIDLE_PRIORITY + 2, &tx_scheduler) != pdPASS) {
        ble_npl_event_deinit(&tx_event);
        nimble_port_deinit();
        return ESP_ERR_NO_MEM;
    }
    event_callback = callback;
    event_context = context;
    portENTER_CRITICAL(&state_lock);
    initialized = true;
    portEXIT_CRITICAL(&state_lock);
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}
