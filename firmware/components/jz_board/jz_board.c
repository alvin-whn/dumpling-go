#include "jz_board.h"

#include "bsp/esp32_s3_touch_amoled_1_75c.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if LVGL_VERSION_MAJOR != 9
#error "jz_board requires LVGL 9"
#endif

_Static_assert(BSP_LCD_H_RES == JZ_BOARD_DISPLAY_SIZE && BSP_LCD_V_RES == JZ_BOARD_DISPLAY_SIZE,
               "Unexpected Waveshare display resolution");

enum {
    AUDIO_CHANNELS = 2,
    AUDIO_BLOCK_SAMPLES = JZ_BOARD_AUDIO_SAMPLE_RATE / 50,
    AUDIO_DEFAULT_VOLUME = 60,
    AUDIO_CAPTURE_GAIN_DB = 24,
    // BSP uses six 240-frame DMA buffers at 16 kHz (90 ms of queued audio).
    AUDIO_DRAIN_MS = 100,
    DISPLAY_LOCK_TIMEOUT_MS = 1000,
    AXP2101_ADDRESS = 0x34,
    AXP2101_STATUS1 = 0x00,
    AXP2101_STATUS2 = 0x01,
    AXP2101_BATTERY_PERCENT = 0xA4,
    AXP2101_BATTERY_PRESENT = 1 << 3,
    AXP2101_CHARGE_STATE_SHIFT = 5,
    AXP2101_CHARGING = 1,
    AXP2101_TIMEOUT_MS = 50,
};

typedef enum {
    AUDIO_IDLE,
    AUDIO_CAPTURING,
    AUDIO_PLAYING,
} audio_mode_t;

static const char *TAG = "jz_board";
static bool board_ready;
static i2c_master_dev_handle_t battery_device;
static esp_err_t i2s_init_result = ESP_ERR_NOT_FINISHED;
static esp_codec_dev_handle_t microphone;
static esp_codec_dev_handle_t speaker;
static audio_mode_t audio_mode;
static uint8_t speaker_volume = AUDIO_DEFAULT_VOLUME;
static bool playback_pending;

esp_err_t jz_board_init(void)
{
    if (board_ready) {
        return ESP_OK;
    }

    // Use the C BSP's default CST9217 orientation and display adapter.
    if (bsp_display_start() == NULL) {
        ESP_LOGE(TAG, "Failed to start display and touch");
        return ESP_FAIL;
    }

    const i2c_device_config_t pmic_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_ADDRESS,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bsp_i2c_get_handle(), &pmic_config, &battery_device);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Battery telemetry unavailable: %s", esp_err_to_name(err));
    }
    board_ready = true;
    return ESP_OK;
}

bool jz_board_display_lock(uint32_t timeout_ms)
{
    return board_ready && bsp_display_lock(timeout_ms) == ESP_OK;
}

void jz_board_display_unlock(void)
{
    bsp_display_unlock();
}

esp_err_t jz_board_display_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!board_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!jz_board_display_lock(DISPLAY_LOCK_TIMEOUT_MS)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = bsp_display_brightness_set(percent);
    jz_board_display_unlock();
    return err;
}

static esp_err_t audio_i2s_init(void)
{
    if (i2s_init_result != ESP_ERR_NOT_FINISHED) {
        return i2s_init_result;
    }
    const i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(JZ_BOARD_AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = BSP_I2S_MCLK,
            .bclk = BSP_I2S_SCLK,
            .ws = BSP_I2S_LCLK,
            .dout = BSP_I2S_DOUT,
            .din = BSP_I2S_DSIN,
        },
    };
    // The BSP owns the channels and has no public cleanup after a partial init.
    i2s_init_result = bsp_audio_init(&config);
    return i2s_init_result;
}

static esp_err_t open_audio_codec(esp_codec_dev_handle_t codec)
{
    // Match the C board's factory spectrum analyzer and playback examples.
    esp_codec_dev_sample_info_t format = {
        .sample_rate = JZ_BOARD_AUDIO_SAMPLE_RATE,
        .bits_per_sample = 16,
        .channel = AUDIO_CHANNELS,
    };
    esp_err_t err = esp_codec_dev_open(codec, &format);
    if (err != ESP_OK) {
        esp_codec_dev_close(codec);
    }
    return err;
}

esp_err_t jz_board_capture_start(void)
{
    if (audio_mode == AUDIO_CAPTURING) {
        return ESP_OK;
    }
    if (!board_ready || audio_mode != AUDIO_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(audio_i2s_init(), TAG, "Cannot start capture");
    if (microphone == NULL) {
        microphone = bsp_audio_codec_microphone_init();
        if (microphone == NULL) {
            return ESP_FAIL;
        }
    }
    ESP_RETURN_ON_ERROR(open_audio_codec(microphone), TAG, "ES7210 open failed");
    esp_err_t err = esp_codec_dev_set_in_gain(microphone, AUDIO_CAPTURE_GAIN_DB);
    if (err != ESP_OK) {
        esp_codec_dev_close(microphone);
        return err;
    }
    audio_mode = AUDIO_CAPTURING;
    return ESP_OK;
}

esp_err_t jz_board_capture_read(int16_t *samples, size_t sample_count)
{
    if (samples == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (audio_mode != AUDIO_CAPTURING) {
        return ESP_ERR_INVALID_STATE;
    }
    int16_t stereo[AUDIO_CHANNELS * AUDIO_BLOCK_SAMPLES];
    for (size_t offset = 0; offset < sample_count;) {
        size_t count = sample_count - offset;
        if (count > AUDIO_BLOCK_SAMPLES) {
            count = AUDIO_BLOCK_SAMPLES;
        }
        int bytes = (int)(count * AUDIO_CHANNELS * sizeof(int16_t));
        ESP_RETURN_ON_ERROR(esp_codec_dev_read(microphone, stereo, bytes), TAG, "ES7210 read failed");
        for (size_t i = 0; i < count; i++) {
            int32_t left = stereo[AUDIO_CHANNELS * i];
            int32_t right = stereo[AUDIO_CHANNELS * i + 1];
            samples[offset + i] = (int16_t)((left + right) / AUDIO_CHANNELS);
        }
        offset += count;
    }
    return ESP_OK;
}

esp_err_t jz_board_capture_stop(void)
{
    if (audio_mode != AUDIO_CAPTURING) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(esp_codec_dev_close(microphone), TAG, "ES7210 close failed");
    audio_mode = AUDIO_IDLE;
    return ESP_OK;
}

esp_err_t jz_board_playback_start(void)
{
    if (audio_mode == AUDIO_PLAYING) {
        return ESP_OK;
    }
    if (!board_ready || audio_mode != AUDIO_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(audio_i2s_init(), TAG, "Cannot start playback");
    if (speaker == NULL) {
        speaker = bsp_audio_codec_speaker_init();
        if (speaker == NULL) {
            return ESP_FAIL;
        }
    }
    ESP_RETURN_ON_ERROR(open_audio_codec(speaker), TAG, "ES8311 open failed");
    esp_err_t err = esp_codec_dev_set_out_vol(speaker, speaker_volume);
    if (err == ESP_OK) {
        err = esp_codec_dev_set_out_mute(speaker, false);
    }
    if (err != ESP_OK) {
        esp_codec_dev_close(speaker);
        return err;
    }
    playback_pending = false;
    audio_mode = AUDIO_PLAYING;
    return ESP_OK;
}

esp_err_t jz_board_playback_write(const int16_t *samples, size_t sample_count)
{
    if (samples == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (audio_mode != AUDIO_PLAYING) {
        return ESP_ERR_INVALID_STATE;
    }
    int16_t stereo[AUDIO_CHANNELS * AUDIO_BLOCK_SAMPLES];
    for (size_t offset = 0; offset < sample_count;) {
        size_t count = sample_count - offset;
        if (count > AUDIO_BLOCK_SAMPLES) {
            count = AUDIO_BLOCK_SAMPLES;
        }
        for (size_t i = 0; i < count; i++) {
            stereo[AUDIO_CHANNELS * i] = samples[offset + i];
            stereo[AUDIO_CHANNELS * i + 1] = samples[offset + i];
        }
        int bytes = (int)(count * AUDIO_CHANNELS * sizeof(int16_t));
        playback_pending = true;
        ESP_RETURN_ON_ERROR(esp_codec_dev_write(speaker, stereo, bytes), TAG, "ES8311 write failed");
        offset += count;
    }
    return ESP_OK;
}

esp_err_t jz_board_playback_drain(void)
{
    if (audio_mode != AUDIO_PLAYING) {
        return ESP_ERR_INVALID_STATE;
    }
    if (playback_pending) {
        vTaskDelay(pdMS_TO_TICKS(AUDIO_DRAIN_MS) + 1);
        playback_pending = false;
    }
    return ESP_OK;
}

esp_err_t jz_board_playback_stop(void)
{
    if (audio_mode != AUDIO_PLAYING) {
        return ESP_OK;
    }
    esp_err_t mute_err = ESP_OK;
    if (playback_pending) {
        // The BSP clears a DMA buffer after transmission. Let it consume any
        // cancelled audio silently so the next playback starts with clean DMA.
        mute_err = esp_codec_dev_set_out_mute(speaker, true);
        jz_board_playback_drain();
    }
    ESP_RETURN_ON_ERROR(esp_codec_dev_close(speaker), TAG, "ES8311 close failed");
    audio_mode = AUDIO_IDLE;
    return mute_err;
}

esp_err_t jz_board_playback_set_volume(uint8_t percent)
{
    if (percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    if (audio_mode == AUDIO_PLAYING) {
        ESP_RETURN_ON_ERROR(esp_codec_dev_set_out_vol(speaker, percent), TAG, "ES8311 volume failed");
    }
    speaker_volume = percent;
    return ESP_OK;
}

static esp_err_t read_pmic(uint8_t reg, uint8_t *value)
{
    return i2c_master_transmit_receive(battery_device, &reg, 1, value, 1, AXP2101_TIMEOUT_MS);
}

esp_err_t jz_board_battery_read(jz_board_battery_t *battery)
{
    if (battery == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *battery = (jz_board_battery_t){ .percent = -1 };
    if (battery_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    // Read the same AXP2101 registers as the Waveshare 01_AXP2101 example.
    // No charger, gauge, or power-rail configuration is written by this component.
    uint8_t status;
    esp_err_t err = read_pmic(AXP2101_STATUS1, &status);
    if (err != ESP_OK || !(status & AXP2101_BATTERY_PRESENT)) {
        return err;
    }
    err = read_pmic(AXP2101_STATUS2, &status);
    if (err != ESP_OK) {
        return err;
    }
    uint8_t percent;
    err = read_pmic(AXP2101_BATTERY_PERCENT, &percent);
    if (err != ESP_OK) {
        return err;
    }

    battery->present = true;
    battery->charging = (status >> AXP2101_CHARGE_STATE_SHIFT) == AXP2101_CHARGING;
    if (percent <= 100) {
        battery->percent = percent;
    }
    return ESP_OK;
}
