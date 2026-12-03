// SPDX-License-Identifier: Apache-2.0
#pragma once

/* Compile the production main task on a host with deterministic time and queues. */
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_err.h"

enum { pdFALSE = 0, pdTRUE = 1, MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2, MALLOC_CAP_INTERNAL = 4 };
#define pdMS_TO_TICKS(ms) (ms)

typedef void *TaskHandle_t;
typedef struct {
    uint8_t *bytes;
    size_t depth;
    size_t item_size;
    size_t next;
    size_t count;
} StaticQueue_t;
typedef StaticQueue_t *QueueHandle_t;

static inline QueueHandle_t xQueueCreateStatic(size_t depth, size_t item_size,
                                              uint8_t *bytes, StaticQueue_t *queue)
{
    *queue = (StaticQueue_t){ .bytes = bytes, .depth = depth, .item_size = item_size };
    return queue;
}

static inline int xQueueSend(QueueHandle_t queue, const void *data, unsigned timeout)
{
    assert(timeout == 0);
    if (queue->count == queue->depth) {
        return pdFALSE;
    }
    size_t offset = (queue->next + queue->count) % queue->depth;
    memcpy(queue->bytes + offset * queue->item_size, data, queue->item_size);
    ++queue->count;
    return pdTRUE;
}

static inline int xQueueOverwrite(QueueHandle_t queue, const void *data)
{
    assert(queue->depth == 1);
    queue->count = 0;
    return xQueueSend(queue, data, 0);
}

static inline int xQueueReceive(QueueHandle_t queue, void *data, unsigned timeout)
{
    assert(timeout == 0);
    if (queue->count == 0) {
        return pdFALSE;
    }
    memcpy(data, queue->bytes + queue->next * queue->item_size, queue->item_size);
    queue->next = (queue->next + 1) % queue->depth;
    --queue->count;
    return pdTRUE;
}

static inline size_t uxQueueMessagesWaiting(QueueHandle_t queue)
{
    return queue->count;
}

static inline TaskHandle_t xTaskGetCurrentTaskHandle(void)
{
    return NULL;
}

static inline void xTaskNotifyGive(TaskHandle_t task)
{
    (void)task;
}

static inline unsigned ulTaskNotifyTake(int clear, unsigned wait)
{
    (void)clear;
    (void)wait;
    return 0;
}

static int64_t host_now_ms;
static char host_health_log[512];
static esp_err_t host_nvs_result;
static unsigned host_nvs_calls;
static bool host_volume_saved;
static uint8_t host_saved_volume;
static uint8_t host_pending_volume;
static unsigned host_volume_commits;
static bool host_mic_gain_saved;
static uint8_t host_saved_mic_gain;
static uint8_t host_pending_mic_gain;
static unsigned host_mic_gain_commits;
static uint8_t host_saved_brightness;
static uint8_t host_pending_brightness;
static uint8_t host_saved_timeout;
static uint8_t host_pending_timeout;
static bool host_allocation_fails;
static unsigned host_allocation_calls;

typedef unsigned nvs_handle_t;
enum { NVS_READWRITE = 1, ESP_ERR_NVS_NOT_FOUND = 0x1102 };

static inline int64_t esp_timer_get_time(void)
{
    return host_now_ms * 1000;
}

static inline void test_log(const char *tag, const char *format, ...)
{
    if (strcmp(tag, "jz_health") == 0) {
        va_list args;
        va_start(args, format);
        vsnprintf(host_health_log, sizeof(host_health_log), format, args);
        va_end(args);
    }
}

#define ESP_LOGI(...) test_log(__VA_ARGS__)
#define ESP_LOGW(...) test_log(__VA_ARGS__)
#define ESP_LOGE(...) test_log(__VA_ARGS__)

static inline const char *esp_err_to_name(esp_err_t result)
{
    return result == ESP_OK ? "ESP_OK" : "host test error";
}

static inline esp_err_t nvs_flash_init(void)
{
    ++host_nvs_calls;
    return host_nvs_result;
}

static inline esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle)
{
    assert(strcmp(name, "jz_settings") == 0 && mode == NVS_READWRITE);
    *handle = 1;
    return ESP_OK;
}

static inline esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    assert(handle == 1);
    if (strcmp(key, "brightness_pct") == 0 || strcmp(key, "screen_off_s") == 0) {
        uint8_t saved = strcmp(key, "brightness_pct") == 0 ? host_saved_brightness : host_saved_timeout;
        if (saved == UINT8_MAX) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        *value = saved;
        return ESP_OK;
    }
    bool speaker = strcmp(key, "speaker_volume") == 0;
    assert(speaker || strcmp(key, "mic_gain_db") == 0);
    if (!(speaker ? host_volume_saved : host_mic_gain_saved)) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *value = speaker ? host_saved_volume : host_saved_mic_gain;
    return ESP_OK;
}

static inline esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == 1);
    if (strcmp(key, "speaker_volume") == 0) {
        host_pending_volume = value;
    } else if (strcmp(key, "brightness_pct") == 0) {
        host_pending_brightness = value;
    } else if (strcmp(key, "screen_off_s") == 0) {
        host_pending_timeout = value;
    } else {
        assert(strcmp(key, "mic_gain_db") == 0);
        host_pending_mic_gain = value;
    }
    return ESP_OK;
}

static inline esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1);
    if (host_pending_volume != UINT8_MAX) {
        host_saved_volume = host_pending_volume;
        host_volume_saved = true;
        host_pending_volume = UINT8_MAX;
        ++host_volume_commits;
    }
    if (host_pending_mic_gain != UINT8_MAX) {
        host_saved_mic_gain = host_pending_mic_gain;
        host_mic_gain_saved = true;
        host_pending_mic_gain = UINT8_MAX;
        ++host_mic_gain_commits;
    }
    if (host_pending_brightness != UINT8_MAX) {
        host_saved_brightness = host_pending_brightness;
        host_pending_brightness = UINT8_MAX;
    }
    if (host_pending_timeout != UINT8_MAX) {
        host_saved_timeout = host_pending_timeout;
        host_pending_timeout = UINT8_MAX;
    }
    return ESP_OK;
}

static inline int esp_reset_reason(void) { return 1; }
static inline size_t uxTaskGetStackHighWaterMark(TaskHandle_t task) { (void)task; return 4096; }
static inline size_t heap_caps_get_free_size(unsigned caps) { (void)caps; return 1024; }
static inline size_t heap_caps_get_minimum_free_size(unsigned caps) { (void)caps; return 512; }

typedef struct { const char *version; } host_app_desc_t;
static inline const host_app_desc_t *esp_app_get_description(void)
{
    static const host_app_desc_t mock = { .version = "test" };
    return &mock;
}

static inline void *heap_caps_malloc(size_t size, unsigned caps)
{
    (void)caps;
    ++host_allocation_calls;
    return host_allocation_fails ? NULL : malloc(size);
}
