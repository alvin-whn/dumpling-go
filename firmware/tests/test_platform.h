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
static bool host_allocation_fails;
static unsigned host_allocation_calls;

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
