#include "jz_board.h"

#include <string.h>

#ifdef JZ_BOARD_HOST_TEST
#include "jz_board_test_platform.h"
#else
#include "bsp/esp32_s3_touch_amoled_1_75c.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#if LVGL_VERSION_MAJOR != 9
#error "jz_board requires LVGL 9"
#endif

_Static_assert(BSP_LCD_H_RES == JZ_BOARD_DISPLAY_SIZE && BSP_LCD_V_RES == JZ_BOARD_DISPLAY_SIZE,
               "Unexpected Waveshare display resolution");

enum {
    AUDIO_CHANNELS = 2,
    AUDIO_BLOCK_SAMPLES = JZ_BOARD_AUDIO_SAMPLE_RATE / 50,
    AUDIO_DEFAULT_VOLUME = 60,
    AUDIO_CAPTURE_DEFAULT_GAIN_DB = 24,
    AUDIO_CAPTURE_GAIN_STEP_DB = 3,
    AUDIO_CAPTURE_MAX_GAIN_DB = 30,
    // BSP uses six 240-frame DMA buffers at 16 kHz (90 ms of queued audio).
    AUDIO_DRAIN_MS = 100,
    AUDIO_PROBE_TIMEOUT_MS = 50,
    ES7210_ADC12_CONTROL_REG = 0x15,
    ES7210_ADC12_MUTE_MASK = 0x03,
    ES7210_MIC1_GAIN_REG = 0x43,
    ES7210_MIC2_GAIN_REG = 0x44,
    ES7210_MIC_SELECTED = 0x10,
    ES7210_MIC_GAIN_MASK = 0x0f,
    ES8311_DAC_MUTE_REG = 0x31,
    ES8311_DAC_MUTE_MASK = 0x60,
    ES8311_DAC_VOLUME_REG = 0x32,
    DISPLAY_LOCK_TIMEOUT_MS = 1000,
    AXP2101_ADDRESS = 0x34,
    AXP2101_STATUS1 = 0x00,
    AXP2101_STATUS2 = 0x01,
    AXP2101_CHIP_ID_REG = 0x03,
    AXP2101_CHIP_ID = 0x4A,
    AXP2101_BATTERY_PERCENT = 0xA4,
    AXP2101_BATTERY_PRESENT = 1 << 3,
    AXP2101_CURRENT_DIRECTION_MASK = 3 << 5,
    AXP2101_CHARGING = 1 << 5,
    AXP2101_TIMEOUT_MS = 50,
};

typedef enum {
    AUDIO_IDLE,
    AUDIO_CAPTURING,
    AUDIO_PLAYING,
} audio_mode_t;

typedef struct {
    uint8_t address;
    esp_codec_dev_handle_t (*create)(void);
    esp_codec_dev_handle_t handle;
    bool attempted;
} audio_codec_t;

static const char *TAG = "jz_board";
static esp_err_t board_init_result = ESP_ERR_NOT_FINISHED;
static i2c_master_dev_handle_t battery_device;
static bool battery_id_verified;
static esp_err_t i2s_init_result = ESP_ERR_NOT_FINISHED;
static audio_codec_t microphone = {
    .address = ES7210_CODEC_DEFAULT_ADDR >> 1,
    .create = bsp_audio_codec_microphone_init,
};
static audio_codec_t speaker = {
    .address = ES8311_CODEC_DEFAULT_ADDR >> 1,
    .create = bsp_audio_codec_speaker_init,
};
static audio_mode_t audio_mode;
static uint8_t microphone_gain = AUDIO_CAPTURE_DEFAULT_GAIN_DB;
static uint8_t speaker_volume = AUDIO_DEFAULT_VOLUME;
static bool playback_pending;
static TickType_t playback_last_write;

static esp_err_t add_battery_device(void)
{
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_ADDRESS,
        .scl_speed_hz = 100000,
    };
    return i2c_master_bus_add_device(bsp_i2c_get_handle(), &config, &battery_device);
}

esp_err_t jz_board_init(void)
{
    if (board_init_result != ESP_ERR_NOT_FINISHED) {
        return board_init_result;
    }

    // The BSP can leave the display adapter initialized after a partial start.
    board_init_result = ESP_FAIL;
    // Use the C BSP's default CST9217 orientation and display adapter.
    if (bsp_display_start() == NULL) {
        ESP_LOGE(TAG, "Failed to start display and touch");
        return ESP_FAIL;
    }

    esp_err_t err = add_battery_device();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Battery telemetry unavailable: %s", esp_err_to_name(err));
    }
    board_init_result = ESP_OK;
    return ESP_OK;
}

bool jz_board_display_lock(uint32_t timeout_ms)
{
    return board_init_result == ESP_OK && bsp_display_lock(timeout_ms) == ESP_OK;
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
    if (board_init_result != ESP_OK) {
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

static esp_err_t ensure_audio_codec(audio_codec_t *codec)
{
    if (codec->attempted && codec->handle == NULL) {
        return ESP_FAIL;
    }

    // Probe before any initialization writes. A transient NACK can be retried
    // without opening a codec or leaving partially allocated BSP resources.
    ESP_RETURN_ON_ERROR(i2c_master_probe(bsp_i2c_get_handle(), codec->address,
                                        AUDIO_PROBE_TIMEOUT_MS),
                        TAG, "No response from audio codec at 0x%02x", codec->address);
    if (codec->handle != NULL) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(audio_i2s_init(), TAG, "Cannot initialize I2S");
    codec->attempted = true;
    codec->handle = codec->create();
    if (codec->handle == NULL) {
        ESP_LOGE(TAG, "Audio codec at 0x%02x could not initialize; restart required", codec->address);
        return ESP_FAIL;
    }
    return ESP_OK;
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

esp_err_t jz_board_capture_set_gain(uint8_t db)
{
    if (db > AUDIO_CAPTURE_MAX_GAIN_DB || db % AUDIO_CAPTURE_GAIN_STEP_DB != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (audio_mode != AUDIO_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    microphone_gain = db;
    return ESP_OK;
}

static esp_err_t verify_microphone_gain(void)
{
    int mic1;
    int mic2;
    int control;
    ESP_RETURN_ON_ERROR(esp_codec_dev_read_reg(microphone.handle, ES7210_MIC1_GAIN_REG, &mic1),
                        TAG, "ES7210 MIC1 gain register read failed");
    ESP_RETURN_ON_ERROR(esp_codec_dev_read_reg(microphone.handle, ES7210_MIC2_GAIN_REG, &mic2),
                        TAG, "ES7210 MIC2 gain register read failed");
    ESP_RETURN_ON_ERROR(esp_codec_dev_read_reg(microphone.handle, ES7210_ADC12_CONTROL_REG, &control),
                        TAG, "ES7210 ADC12 control register read failed");

    const int mask = ES7210_MIC_SELECTED | ES7210_MIC_GAIN_MASK;
    const int expected = ES7210_MIC_SELECTED | (microphone_gain / AUDIO_CAPTURE_GAIN_STEP_DB);
    if ((mic1 & mask) != expected || (mic2 & mask) != expected || (control & ES7210_ADC12_MUTE_MASK) != 0) {
        ESP_LOGE(TAG, "ES7210 capture settings differ: gain_db=%u, mic1=0x%02x, mic2=0x%02x, adc12=0x%02x",
                 (unsigned)microphone_gain, (unsigned)mic1, (unsigned)mic2, (unsigned)control);
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "ES7210 capture: gain_db=%u, mic1=0x%02x, mic2=0x%02x, adc12=0x%02x",
             (unsigned)microphone_gain, (unsigned)mic1, (unsigned)mic2, (unsigned)control);
    return ESP_OK;
}

esp_err_t jz_board_capture_start(void)
{
    if (audio_mode == AUDIO_CAPTURING) {
        return ESP_OK;
    }
    if (board_init_result != ESP_OK || audio_mode != AUDIO_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(ensure_audio_codec(&microphone), TAG, "Cannot start capture");
    ESP_RETURN_ON_ERROR(open_audio_codec(microphone.handle), TAG, "ES7210 open failed");
    esp_err_t err = esp_codec_dev_set_in_gain(microphone.handle, microphone_gain);
    if (err == ESP_OK) {
        // esp_codec_dev_set_in_gain discards the ES7210 gain-write result.
        err = verify_microphone_gain();
    }
    if (err != ESP_OK) {
        esp_codec_dev_close(microphone.handle);
        return err;
    }
    audio_mode = AUDIO_CAPTURING;
    return ESP_OK;
}

esp_err_t jz_board_capture_read(int16_t *samples, size_t sample_count)
{
    return jz_board_capture_read_with_stats(samples, sample_count, NULL);
}

static void measure_capture_channel(const int16_t *channel, size_t count, unsigned *peak_ac, size_t *clipped)
{
    int32_t sum = 0;
    for (size_t i = 0; i < count; ++i) {
        int16_t value = channel[AUDIO_CHANNELS * i];
        sum += value;
        *clipped += value == INT16_MIN || value == INT16_MAX;
    }
    const int32_t mean = sum / (int32_t)count;
    uint32_t deviation = 0;
    for (size_t i = 0; i < count; ++i) {
        const int32_t centered = channel[AUDIO_CHANNELS * i] - mean;
        deviation += (uint32_t)(centered >= 0 ? centered : -centered);
    }
    const unsigned block_ac = deviation / (unsigned)count;
    if (block_ac > *peak_ac) {
        *peak_ac = block_ac;
    }
}

esp_err_t jz_board_capture_read_with_stats(int16_t *samples, size_t sample_count, jz_board_capture_stats_t *stats)
{
    jz_board_capture_stats_t measured = {0};
    if (stats != NULL) {
        *stats = measured;
    }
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
        // The codec wrapper does not expose the number of bytes actually read.
        memset(stereo, 0, (size_t)bytes);
        ESP_RETURN_ON_ERROR(esp_codec_dev_read(microphone.handle, stereo, bytes),
                            TAG, "ES7210 read failed");
        if (stats != NULL) {
            measure_capture_channel(stereo, count, &measured.left_ac, &measured.left_clipped);
            measure_capture_channel(stereo + 1, count, &measured.right_ac, &measured.right_clipped);
        }
        for (size_t i = 0; i < count; i++) {
            int32_t left = stereo[AUDIO_CHANNELS * i];
            int32_t right = stereo[AUDIO_CHANNELS * i + 1];
            samples[offset + i] = (int16_t)((left + right) / AUDIO_CHANNELS);
        }
        offset += count;
    }
    if (stats != NULL) {
        *stats = measured;
    }
    return ESP_OK;
}

esp_err_t jz_board_capture_stop(void)
{
    if (audio_mode != AUDIO_CAPTURING) {
        return ESP_OK;
    }
    esp_err_t err = esp_codec_dev_close(microphone.handle);
    audio_mode = AUDIO_IDLE;
    return err;
}

static esp_err_t apply_speaker_volume(uint8_t percent)
{
    if (percent > 0) {
        ESP_RETURN_ON_ERROR(esp_codec_dev_set_out_vol(speaker.handle, percent), TAG, "ES8311 volume failed");
    }
    // Codec 1.5.11's minimum volume is attenuation, so use the active-high amp
    // enable from the 1.75C BSP for actual silence at zero.
    return gpio_set_level(BSP_POWER_AMP_IO, percent > 0);
}

static esp_err_t verify_speaker_output(uint8_t percent)
{
    if (percent == 0) {
        ESP_LOGI(TAG, "ES8311 playback: PA disabled, requested_volume=0");
        return ESP_OK;
    }

    // Codec 1.5.11's volume and mute setters discard their register-write status.
    int mute;
    int volume;
    ESP_RETURN_ON_ERROR(esp_codec_dev_read_reg(speaker.handle, ES8311_DAC_MUTE_REG, &mute),
                        TAG, "ES8311 DAC mute register read failed");
    ESP_RETURN_ON_ERROR(esp_codec_dev_read_reg(speaker.handle, ES8311_DAC_VOLUME_REG, &volume),
                        TAG, "ES8311 DAC volume register read failed");
    if ((mute & ES8311_DAC_MUTE_MASK) != 0 || volume == 0) {
        ESP_LOGE(TAG, "ES8311 output silent: DAC mute=0x%02x, volume=0x%02x",
                 (unsigned)mute, (unsigned)volume);
        return ESP_ERR_INVALID_STATE;
    }

    // REG32 encodes -95.5 to +32.0 dB in half-dB steps.
    ESP_LOGI(TAG, "ES8311 playback: PA enabled, requested_volume=%u, DAC mute=0x%02x, volume=0x%02x, gain_tenths_db=%d",
             (unsigned)percent, (unsigned)mute, (unsigned)volume, 5 * volume - 955);
    return ESP_OK;
}

esp_err_t jz_board_playback_start(void)
{
    if (audio_mode == AUDIO_PLAYING) {
        return ESP_OK;
    }
    if (board_init_result != ESP_OK || audio_mode != AUDIO_IDLE) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(ensure_audio_codec(&speaker), TAG, "Cannot start playback");
    esp_err_t err = open_audio_codec(speaker.handle);
    if (err != ESP_OK) {
        // ES8311 enable can turn on the amp before reporting a codec failure.
        gpio_set_level(BSP_POWER_AMP_IO, 0);
        ESP_LOGE(TAG, "ES8311 open failed: %s", esp_err_to_name(err));
        return err;
    }
    err = apply_speaker_volume(speaker_volume);
    if (err == ESP_OK) {
        err = verify_speaker_output(speaker_volume);
    }
    if (err != ESP_OK) {
        gpio_set_level(BSP_POWER_AMP_IO, 0);
        esp_codec_dev_close(speaker.handle);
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
        esp_err_t err = esp_codec_dev_write(speaker.handle, stereo, bytes);
        // A failed write may already have queued part of the block.
        playback_pending = true;
        playback_last_write = xTaskGetTickCount();
        ESP_RETURN_ON_ERROR(err, TAG, "ES8311 write failed");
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
        const TickType_t drain_ticks = pdMS_TO_TICKS(AUDIO_DRAIN_MS) + 1;
        const TickType_t elapsed = xTaskGetTickCount() - playback_last_write;
        if (elapsed < drain_ticks) {
            vTaskDelay(drain_ticks - elapsed);
        }
        playback_pending = false;
    }
    return ESP_OK;
}

esp_err_t jz_board_playback_stop(void)
{
    if (audio_mode != AUDIO_PLAYING) {
        return ESP_OK;
    }
    // Cut the hardware amplifier before draining cancelled DMA data. The
    // codec's mute wrapper can report success even if its register write fails.
    esp_err_t mute_err = gpio_set_level(BSP_POWER_AMP_IO, 0);
    if (playback_pending) {
        jz_board_playback_drain();
    }
    esp_err_t close_err = esp_codec_dev_close(speaker.handle);
    audio_mode = AUDIO_IDLE;
    return close_err != ESP_OK ? close_err : mute_err;
}

esp_err_t jz_board_playback_set_volume(uint8_t percent)
{
    if (percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    if (audio_mode == AUDIO_PLAYING) {
        ESP_RETURN_ON_ERROR(apply_speaker_volume(percent), TAG, "Could not set speaker volume");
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
    if (board_init_result != ESP_OK) {
        return ESP_ERR_INVALID_STATE;
    }
    if (battery_device == NULL) {
        // A transient allocation failure during startup must not disable
        // telemetry permanently. This also leaves display and audio usable.
        esp_err_t err = add_battery_device();
        if (err != ESP_OK) {
            return err;
        }
    }

    // Read the same AXP2101 registers as the Waveshare 01_AXP2101 example.
    // No charger, gauge, or power-rail configuration is written by this component.
    if (!battery_id_verified) {
        uint8_t chip_id;
        esp_err_t err = read_pmic(AXP2101_CHIP_ID_REG, &chip_id);
        if (err != ESP_OK) {
            return err;
        }
        if (chip_id != AXP2101_CHIP_ID) {
            return ESP_ERR_NOT_SUPPORTED;
        }
        battery_id_verified = true;
    }
    uint8_t status;
    esp_err_t err = read_pmic(AXP2101_STATUS1, &status);
    if (err != ESP_OK || !(status & AXP2101_BATTERY_PRESENT)) {
        return err;
    }
    battery->present = true;
    err = read_pmic(AXP2101_STATUS2, &status);
    if (err != ESP_OK) {
        return err;
    }
    battery->charging = (status & AXP2101_CURRENT_DIRECTION_MASK) == AXP2101_CHARGING;
    uint8_t percent;
    err = read_pmic(AXP2101_BATTERY_PERCENT, &percent);
    if (err != ESP_OK) {
        return err;
    }

    if (percent <= 100) {
        battery->percent = percent;
    }
    return ESP_OK;
}
