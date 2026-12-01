/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JZ_BLE_DEVICE_NAME "Dumpling Go"
#define JZ_BLE_SERVICE_UUID "f1c5e400-10a7-41f1-8d4d-2d1dec5a1760"
#define JZ_BLE_INFO_UUID    "f1c5e400-10a7-41f1-8d4d-2d1dec5a1761"
#define JZ_BLE_CONTROL_UUID "f1c5e400-10a7-41f1-8d4d-2d1dec5a1762"
#define JZ_BLE_AUDIO_UP_UUID "f1c5e400-10a7-41f1-8d4d-2d1dec5a1763"
#define JZ_BLE_AUDIO_DOWN_UUID "f1c5e400-10a7-41f1-8d4d-2d1dec5a1764"

#define JZ_BLE_MAX_VALUE_LEN 244

typedef struct {
    bool connected;
    bool encrypted;
    bool authenticated;
    bool pairing_pending;
    bool control_subscribed;
    bool audio_subscribed;
    uint16_t mtu;
    uint16_t max_value_len;
    uint32_t generation; /* Changes on connect, disconnect, or loss of full readiness. */
    uint32_t pairing_number; /* Display as six digits, valid when pairing_pending. */
} jz_ble_link_t;

typedef enum {
    JZ_BLE_EVENT_LINK_CHANGED,
    JZ_BLE_EVENT_CONTROL_RX,
    JZ_BLE_EVENT_AUDIO_RX,
    JZ_BLE_EVENT_CONTROL_TX_DONE,
    JZ_BLE_EVENT_AUDIO_TX_FAILED,
} jz_ble_event_type_t;

typedef struct {
    jz_ble_event_type_t type;
    jz_ble_link_t link;
    esp_err_t status;
    const uint8_t *data;
    size_t len;
} jz_ble_event_t;

/* Runs on the NimBLE host task. Copy data into a bounded queue before returning.
 * Return true if a receive event was accepted. The result is ignored for other events.
 * The event and data pointers are valid only until this callback returns.
 */
typedef bool (*jz_ble_event_callback_t)(const jz_ble_event_t *event, void *context);

/* Initialize once from app_main, after nvs_flash_init(). */
esp_err_t jz_ble_init(jz_ble_event_callback_t callback, void *context);

/* Read a coherent link snapshot from any task. */
esp_err_t jz_ble_get_link(jz_ble_link_t *link);

/* Queue a copy for the given generation. ESP_OK means accepted by the local queue.
 * ESP_ERR_TIMEOUT indicates backpressure. Preserve the original generation in retries.
 * A control send completes once with CONTROL_TX_DONE, unless its generation ends.
 * After a generation change, discard old send and completion state.
 */
esp_err_t jz_ble_send_control(uint32_t generation, const void *data, size_t len);
esp_err_t jz_ble_send_audio(uint32_t generation, const void *data, size_t len);

/* Request a physical disconnect on the host task without blocking. ESP_OK means
 * accepted for this peer, even if its generation changes because of a subscription.
 * Wait for the peer to disconnect or retry using the current generation.
 */
esp_err_t jz_ble_disconnect(uint32_t generation);

/* Submit a user's choice for the Numeric Comparison challenge shown on the device.
 * Pass the generation and number from the displayed snapshot. ESP_OK means the
 * decision is queued, or the same decision was already submitted for that challenge.
 * Wait for LINK_CHANGED and authenticated before exchanging protected data.
 */
esp_err_t jz_ble_confirm_pairing(uint32_t generation, uint32_t number, bool accepted);

#ifdef __cplusplus
}
#endif
