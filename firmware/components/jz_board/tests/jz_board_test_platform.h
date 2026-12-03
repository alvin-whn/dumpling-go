// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define LVGL_VERSION_MAJOR 9
#define BSP_LCD_H_RES 466
#define BSP_LCD_V_RES 466
#define BSP_POWER_AMP_IO 46
#define BSP_I2S_MCLK 16
#define BSP_I2S_SCLK 9
#define BSP_I2S_LCLK 45
#define BSP_I2S_DOUT 8
#define BSP_I2S_DSIN 10
#define ES7210_CODEC_DEFAULT_ADDR 0x80
#define ES8311_CODEC_DEFAULT_ADDR 0x30
#define I2C_ADDR_BIT_LEN_7 7
#define I2S_DATA_BIT_WIDTH_16BIT 16
#define I2S_SLOT_MODE_STEREO 2
#define I2S_STD_CLK_DEFAULT_CONFIG(rate) { rate }
#define I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(bits, channels) { bits, channels }
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))

typedef uint32_t TickType_t;
typedef void *i2c_master_bus_handle_t;
typedef void *i2c_master_dev_handle_t;
typedef void *esp_codec_dev_handle_t;

typedef struct {
    int dev_addr_length;
    uint16_t device_address;
    uint32_t scl_speed_hz;
} i2c_device_config_t;

typedef struct {
    struct { uint32_t rate; } clk_cfg;
    struct { int bits, channels; } slot_cfg;
    struct { int mclk, bclk, ws, dout, din; } gpio_cfg;
} i2s_std_config_t;

typedef struct {
    uint32_t sample_rate;
    uint8_t bits_per_sample;
    uint8_t channel;
} esp_codec_dev_sample_info_t;

void jz_board_test_log(const char *tag, const char *format, ...);
#define ESP_LOGE(...) jz_board_test_log(__VA_ARGS__)
#define ESP_LOGW(...) jz_board_test_log(__VA_ARGS__)
#define ESP_LOGI(...) jz_board_test_log(__VA_ARGS__)
#define ESP_RETURN_ON_ERROR(expr, ...) \
    do { \
        esp_err_t checked = (expr); \
        if (checked != ESP_OK) { \
            jz_board_test_log(__VA_ARGS__); \
            return checked; \
        } \
    } while (0)

TickType_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t ticks);
void *bsp_display_start(void);
esp_err_t bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);
esp_err_t bsp_display_brightness_set(int percent);
i2c_master_bus_handle_t bsp_i2c_get_handle(void);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                    const i2c_device_config_t *config,
                                    i2c_master_dev_handle_t *device);
esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int timeout_ms);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const uint8_t *tx,
                                     size_t tx_length, uint8_t *rx, size_t rx_length,
                                     int timeout_ms);
esp_err_t gpio_set_level(int gpio, uint32_t level);
esp_err_t bsp_audio_init(const i2s_std_config_t *config);
esp_codec_dev_handle_t bsp_audio_codec_microphone_init(void);
esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void);
esp_err_t esp_codec_dev_open(esp_codec_dev_handle_t device, esp_codec_dev_sample_info_t *format);
esp_err_t esp_codec_dev_close(esp_codec_dev_handle_t device);
esp_err_t esp_codec_dev_set_in_gain(esp_codec_dev_handle_t device, float gain);
esp_err_t esp_codec_dev_set_out_vol(esp_codec_dev_handle_t device, int level);
int esp_codec_dev_read_reg(esp_codec_dev_handle_t device, int reg, int *value);
esp_err_t esp_codec_dev_read(esp_codec_dev_handle_t device, void *destination, int bytes);
esp_err_t esp_codec_dev_write(esp_codec_dev_handle_t device, void *source, int bytes);
