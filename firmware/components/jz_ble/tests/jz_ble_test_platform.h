/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define CONFIG_BT_NIMBLE_SECURITY_ENABLE 1
#define CONFIG_BT_NIMBLE_SM_SC 1
#define NIMBLE_CORE 0
#define NIMBLE_HS_STACK_SIZE 4096
#define tskIDLE_PRIORITY 0
#define configMAX_PRIORITIES 25
#define pdPASS 1
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
void portENTER_CRITICAL(portMUX_TYPE *lock);
void portEXIT_CRITICAL(portMUX_TYPE *lock);

typedef struct {
    size_t capacity, item_size, first, count;
    uint8_t *data;
} StaticQueue_t;
typedef StaticQueue_t *QueueHandle_t;
QueueHandle_t xQueueCreateStatic(size_t capacity, size_t item_size, uint8_t *data, StaticQueue_t *queue);
int xQueueSend(QueueHandle_t queue, const void *data, uint32_t wait);
int xQueuePeek(QueueHandle_t queue, void *data, uint32_t wait);
int xQueueReceive(QueueHandle_t queue, void *data, uint32_t wait);
size_t uxQueueMessagesWaiting(QueueHandle_t queue);

typedef struct mock_task *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);
int xTaskCreate(TaskFunction_t run, const char *name, unsigned stack, void *arg,
                unsigned priority, TaskHandle_t *handle);
int xTaskCreatePinnedToCore(TaskFunction_t run, const char *name, unsigned stack, void *arg,
                            unsigned priority, TaskHandle_t *handle, int core);
void vTaskDelete(TaskHandle_t handle);
void xTaskNotifyGive(TaskHandle_t handle);
unsigned ulTaskNotifyTake(int clear, uint32_t wait);

void mock_log(const char *tag, const char *format, ...);
#define ESP_LOGW(...) mock_log(__VA_ARGS__)
#define ESP_LOGE(...) mock_log(__VA_ARGS__)

struct os_mbuf { size_t length; uint8_t data[512]; };
#define OS_MBUF_PKTLEN(om) ((om)->length)
int os_mbuf_append(struct os_mbuf *buffer, const void *data, size_t length);
int ble_hs_mbuf_to_flat(const struct os_mbuf *buffer, void *data, uint16_t size, uint16_t *copied);
struct os_mbuf *ble_hs_mbuf_from_flat(const void *data, uint16_t size);

struct ble_npl_event;
typedef uint32_t ble_npl_time_t;
typedef void ble_npl_event_fn(struct ble_npl_event *event);
struct ble_npl_event { ble_npl_event_fn *run; };
struct ble_npl_eventq { int placeholder; };
struct ble_npl_callout { struct ble_npl_event event; uint64_t due; bool active; };
void ble_npl_event_init(struct ble_npl_event *event, ble_npl_event_fn *run, void *arg);
void ble_npl_event_deinit(struct ble_npl_event *event);
void ble_npl_eventq_put(struct ble_npl_eventq *queue, struct ble_npl_event *event);
int ble_npl_callout_init(struct ble_npl_callout *timer, struct ble_npl_eventq *queue,
                         ble_npl_event_fn *run, void *arg);
void ble_npl_callout_stop(struct ble_npl_callout *timer);
void ble_npl_callout_deinit(struct ble_npl_callout *timer);
int ble_npl_callout_reset(struct ble_npl_callout *timer, uint32_t ticks);
ble_npl_time_t ble_npl_time_get(void);
#define ble_npl_time_ms_to_ticks32(ms) (ms)
#define BLE_NPL_OK 0

esp_err_t nimble_port_init(void);
esp_err_t nimble_port_deinit(void);
struct ble_npl_eventq *nimble_port_get_dflt_eventq(void);
void nimble_port_run(void);

typedef struct { uint8_t type; } ble_uuid_t;
typedef struct { ble_uuid_t u; uint8_t value[16]; } ble_uuid128_t;
#define BLE_UUID128_INIT(...) { {128}, {__VA_ARGS__} }

struct ble_gatt_access_ctxt { int op; struct os_mbuf *om; };
struct ble_gatt_chr_def {
    const ble_uuid_t *uuid;
    int (*access_cb)(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *, void *arg);
    uint16_t *val_handle;
    unsigned flags;
    uint8_t min_key_size;
};
struct ble_gatt_svc_def { int type; const ble_uuid_t *uuid; const struct ble_gatt_chr_def *characteristics; };
enum {
    BLE_GATT_SVC_TYPE_PRIMARY = 1, BLE_GATT_ACCESS_OP_READ_CHR = 0, BLE_GATT_ACCESS_OP_WRITE_CHR = 1,
    BLE_GATT_CHR_F_READ = 0x02, BLE_GATT_CHR_F_WRITE_NO_RSP = 0x04,
    BLE_GATT_CHR_F_WRITE = 0x08, BLE_GATT_CHR_F_NOTIFY = 0x10, BLE_GATT_CHR_F_INDICATE = 0x20,
    BLE_GATT_CHR_F_WRITE_ENC = 0x1000, BLE_GATT_CHR_F_WRITE_AUTHEN = 0x2000,
    BLE_ATT_ERR_INSUFFICIENT_AUTHEN = 0x05, BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN = 0x0d,
    BLE_ATT_ERR_UNLIKELY = 0x0e, BLE_ATT_ERR_INSUFFICIENT_ENC = 0x0f, BLE_ATT_ERR_INSUFFICIENT_RES = 0x11,
    BLE_ATT_MTU_DFLT = 23,
};
int ble_gatts_count_cfg(const struct ble_gatt_svc_def *services);
int ble_gatts_add_svcs(const struct ble_gatt_svc_def *services);
int ble_gatts_indicate_custom(uint16_t conn, uint16_t attr, struct os_mbuf *buffer);
int ble_gatts_notify_custom(uint16_t conn, uint16_t attr, struct os_mbuf *buffer);
int ble_att_set_preferred_mtu(uint16_t mtu);
uint16_t ble_att_mtu(uint16_t conn);
void ble_svc_gap_init(void);
void ble_svc_gatt_init(void);
int ble_svc_gap_device_name_set(const char *name);

enum {
    BLE_HS_EAGAIN = 1, BLE_HS_EALREADY = 2, BLE_HS_EMSGSIZE = 4, BLE_HS_ENOENT = 5,
    BLE_HS_ENOMEM = 6, BLE_HS_ENOTCONN = 7, BLE_HS_ETIMEOUT = 13, BLE_HS_EDONE = 14, BLE_HS_EBUSY = 15,
    BLE_HS_IO_DISPLAY_YESNO = 1, BLE_HS_CONN_HANDLE_NONE = 0xffff,
    BLE_ERR_REM_USER_CONN_TERM = 0x13, BLE_ERR_UNK_CONN_ID = 0x02,
    BLE_ERR_MEM_CAPACITY = 0x07, BLE_ERR_CTLR_BUSY = 0x3a,
    BLE_SM_IOACT_INPUT = 2, BLE_SM_IOACT_NUMCMP = 4,
    BLE_GAP_REPEAT_PAIRING_IGNORE = 2,
    BLE_GAP_EVENT_CONNECT = 1, BLE_GAP_EVENT_DISCONNECT, BLE_GAP_EVENT_ADV_COMPLETE,
    BLE_GAP_EVENT_SUBSCRIBE, BLE_GAP_EVENT_PASSKEY_ACTION, BLE_GAP_EVENT_REPEAT_PAIRING,
    BLE_GAP_EVENT_ENC_CHANGE, BLE_GAP_EVENT_MTU, BLE_GAP_EVENT_NOTIFY_TX,
    BLE_HS_ADV_F_DISC_GEN = 2, BLE_HS_ADV_F_BREDR_UNSUP = 4,
    BLE_GAP_CONN_MODE_UND = 2, BLE_GAP_DISC_MODE_GEN = 2,
};
#define BLE_HS_FOREVER INT32_MAX
#define BLE_HS_HCI_ERR(code) (0x200 + (code))
#define BLE_GAP_ADV_ITVL_MS(ms) ((ms) * 8 / 5)

struct ble_gap_conn_desc {
    uint16_t conn_handle;
    struct { bool encrypted, authenticated; unsigned key_size; } sec_state;
};
struct ble_gap_event {
    unsigned type;
    union {
        struct { int status; uint16_t conn_handle; } connect, enc_change;
        struct { struct ble_gap_conn_desc conn; } disconnect;
        struct { uint16_t conn_handle, attr_handle; bool cur_indicate, cur_notify; } subscribe;
        struct { uint16_t conn_handle; struct { uint8_t action; uint32_t numcmp; } params; } passkey;
        struct { uint16_t conn_handle; } repeat_pairing, mtu;
        struct { uint16_t conn_handle, attr_handle; int status; bool indication; } notify_tx;
    };
};
typedef int ble_gap_event_fn(struct ble_gap_event *, void *);

struct ble_hs_adv_fields {
    uint8_t flags, num_uuids128, name_len;
    bool uuids128_is_complete, name_is_complete;
    const ble_uuid128_t *uuids128;
    const uint8_t *name;
};
struct ble_gap_adv_params { unsigned conn_mode, disc_mode, itvl_min, itvl_max; };
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields);
int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *fields);
int ble_gap_adv_start(uint8_t own_type, const void *peer, int32_t duration, const struct ble_gap_adv_params *params,
                      ble_gap_event_fn *callback, void *arg);
bool ble_gap_adv_active(void);
int ble_gap_terminate(uint16_t conn, uint8_t reason);
int ble_gap_conn_find(uint16_t conn, struct ble_gap_conn_desc *description);
int ble_gap_security_initiate(uint16_t conn);
bool ble_hs_synced(void);
void ble_hs_sched_reset(int reason);
int ble_hs_util_ensure_addr(int preferred);
int ble_hs_id_infer_auto(int private_address, uint8_t *own_type);

struct ble_sm_io { uint8_t action; bool numcmp_accept; };
int ble_sm_inject_io(uint16_t conn, struct ble_sm_io *result);

struct ble_hs_cfg {
    void (*reset_cb)(int error);
    void (*sync_cb)(void);
    unsigned sm_io_cap, sm_sc, sm_sc_only, sm_mitm, sm_bonding, sm_our_key_dist, sm_their_key_dist;
};
extern struct ble_hs_cfg ble_hs_cfg;
