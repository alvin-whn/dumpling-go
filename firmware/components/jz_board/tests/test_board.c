// SPDX-License-Identifier: Apache-2.0
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "jz_board.h"
#include "jz_board_test_platform.h"

static int display, bus, battery, microphone, speaker;
static unsigned display_starts, i2s_starts, microphone_creates, speaker_creates;
static unsigned microphone_closes, speaker_closes, chip_id_reads;
static bool display_failure, pmic_add_failure, i2s_failure, microphone_nack;
static bool speaker_create_failure, speaker_open_failure, dma_write_failure, gauge_failure;
static bool require_muted_wait, amp_enabled;
static int speaker_level;
static int16_t last_stereo[8];
static TickType_t tick, waited;
static uint8_t chip_id = 0x4a, battery_status, gauge_percent = 77;

const char *esp_err_to_name(esp_err_t error)
{
    (void)error;
    return "mock error";
}

void jz_board_test_log(const char *tag, const char *format, ...)
{
    (void)tag;
    (void)format;
}

TickType_t xTaskGetTickCount(void)
{
    return tick;
}

void vTaskDelay(TickType_t ticks)
{
    if (require_muted_wait) {
        assert(!amp_enabled);
    }
    tick += ticks;
    waited += ticks;
}

void *bsp_display_start(void)
{
    ++display_starts;
    return display_failure ? NULL : &display;
}

esp_err_t bsp_display_lock(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return ESP_OK;
}

void bsp_display_unlock(void)
{
}

esp_err_t bsp_display_brightness_set(int percent)
{
    assert(percent >= 0 && percent <= 100);
    return ESP_OK;
}

i2c_master_bus_handle_t bsp_i2c_get_handle(void)
{
    return &bus;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t handle,
                                    const i2c_device_config_t *config,
                                    i2c_master_dev_handle_t *device)
{
    assert(handle == &bus && config->device_address == 0x34);
    if (pmic_add_failure) {
        return ESP_ERR_NO_MEM;
    }
    *device = &battery;
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t handle, uint16_t address, int timeout_ms)
{
    assert(handle == &bus && timeout_ms > 0);
    assert(address == 0x40 || address == 0x18);
    return address == 0x40 && microphone_nack ? ESP_ERR_NOT_FOUND : ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const uint8_t *tx,
                                     size_t tx_length, uint8_t *rx, size_t rx_length,
                                     int timeout_ms)
{
    assert(device == &battery && tx_length == 1 && rx_length == 1 && timeout_ms > 0);
    switch (*tx) {
    case 0x00:
        *rx = battery_status;
        break;
    case 0x01:
        *rx = 0x20;  // Battery current direction is charge.
        break;
    case 0x03:
        ++chip_id_reads;
        *rx = chip_id;
        break;
    case 0xa4:
        if (gauge_failure) {
            return ESP_ERR_TIMEOUT;
        }
        *rx = gauge_percent;
        break;
    default:
        assert(false);
    }
    return ESP_OK;
}

esp_err_t gpio_set_level(int gpio, uint32_t level)
{
    assert(gpio == BSP_POWER_AMP_IO && level <= 1);
    amp_enabled = level != 0;
    return ESP_OK;
}

esp_err_t bsp_audio_init(const i2s_std_config_t *config)
{
    assert(config->clk_cfg.rate == 16000);
    assert(config->slot_cfg.bits == 16 && config->slot_cfg.channels == 2);
    ++i2s_starts;
    return i2s_failure ? ESP_FAIL : ESP_OK;
}

esp_codec_dev_handle_t bsp_audio_codec_microphone_init(void)
{
    ++microphone_creates;
    return &microphone;
}

esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void)
{
    ++speaker_creates;
    return speaker_create_failure ? NULL : &speaker;
}

esp_err_t esp_codec_dev_open(esp_codec_dev_handle_t device, esp_codec_dev_sample_info_t *format)
{
    assert(format->sample_rate == 16000 && format->bits_per_sample == 16 && format->channel == 2);
    if (device == &speaker) {
        // ES8311 can enable the amp before it reports a startup failure.
        amp_enabled = true;
        return speaker_open_failure ? ESP_FAIL : ESP_OK;
    }
    assert(device == &microphone);
    return ESP_OK;
}

esp_err_t esp_codec_dev_close(esp_codec_dev_handle_t device)
{
    if (device == &speaker) {
        // The codec close wrapper can leave the amp untouched on a half-open failure.
        ++speaker_closes;
    } else {
        assert(device == &microphone);
        ++microphone_closes;
    }
    return ESP_OK;
}

esp_err_t esp_codec_dev_set_in_gain(esp_codec_dev_handle_t device, float gain)
{
    assert(device == &microphone && gain == 24.0f);
    return ESP_OK;
}

esp_err_t esp_codec_dev_set_out_vol(esp_codec_dev_handle_t device, int level)
{
    assert(device == &speaker);
    speaker_level = level;
    return ESP_OK;
}

esp_err_t esp_codec_dev_read(esp_codec_dev_handle_t device, void *destination, int bytes)
{
    assert(device == &microphone && bytes == 16);
    // The wrapper reports no byte count. Only the first stereo frame arrives.
    int16_t *samples = destination;
    samples[0] = 50;
    samples[1] = 150;
    return ESP_OK;
}

esp_err_t esp_codec_dev_write(esp_codec_dev_handle_t device, void *source, int bytes)
{
    assert(device == &speaker && bytes == (int)sizeof(last_stereo));
    memcpy(last_stereo, source, sizeof(last_stereo));
    return dma_write_failure ? ESP_ERR_TIMEOUT : ESP_OK;
}

static void test_capture(void)
{
    microphone_nack = true;
    assert(jz_board_capture_start() == ESP_ERR_NOT_FOUND);
    assert(i2s_starts == 0 && microphone_creates == 0);
    microphone_nack = false;
    assert(jz_board_capture_start() == ESP_OK);
    assert(i2s_starts == 1 && microphone_creates == 1);
    assert(jz_board_playback_start() == ESP_ERR_INVALID_STATE);

    int16_t pcm[4] = {1, 2, 3, 4};
    assert(jz_board_capture_read(pcm, 4) == ESP_OK);
    assert(pcm[0] == 100 && pcm[1] == 0 && pcm[2] == 0 && pcm[3] == 0);
    assert(jz_board_capture_stop() == ESP_OK && microphone_closes == 1);

    microphone_nack = true;
    assert(jz_board_capture_start() == ESP_ERR_NOT_FOUND);
    assert(jz_board_capture_read(pcm, 4) == ESP_ERR_INVALID_STATE);
    microphone_nack = false;
    assert(jz_board_capture_start() == ESP_OK);
    assert(i2s_starts == 1 && microphone_creates == 1);
    assert(jz_board_capture_stop() == ESP_OK && microphone_closes == 2);
}

static void test_playback(void)
{
    speaker_open_failure = true;
    assert(jz_board_playback_start() == ESP_FAIL);
    assert(!amp_enabled && speaker_closes == 1);

    speaker_open_failure = false;
    assert(jz_board_playback_set_volume(0) == ESP_OK);
    assert(jz_board_playback_start() == ESP_OK && !amp_enabled);
    assert(speaker_creates == 1);
    assert(jz_board_playback_set_volume(57) == ESP_OK && speaker_level == 57 && amp_enabled);
    const int16_t pcm[] = {100, -100, 300, -300};
    assert(jz_board_playback_write(pcm, 4) == ESP_OK);
    for (size_t i = 0; i < sizeof(pcm) / sizeof(pcm[0]); ++i) {
        assert(last_stereo[2 * i] == pcm[i] && last_stereo[2 * i + 1] == pcm[i]);
    }
    tick += 25;
    assert(jz_board_playback_drain() == ESP_OK && waited == 76 && amp_enabled);
    assert(jz_board_playback_stop() == ESP_OK && !amp_enabled && waited == 76);

    assert(jz_board_playback_start() == ESP_OK && amp_enabled);
    dma_write_failure = true;
    tick = UINT32_MAX - 20;
    assert(jz_board_playback_write(pcm, 4) == ESP_ERR_TIMEOUT);
    tick += 51;  // Simulate elapsed time across a FreeRTOS tick wrap.
    require_muted_wait = true;
    assert(jz_board_playback_stop() == ESP_OK && !amp_enabled && waited == 126);
    assert(jz_board_playback_write(pcm, 4) == ESP_ERR_INVALID_STATE);
}

static void test_battery(void)
{
    jz_board_battery_t telemetry;
    chip_id = 0x11;
    assert(jz_board_battery_read(&telemetry) == ESP_ERR_NOT_SUPPORTED);
    assert(telemetry.percent == -1 && !telemetry.present && !telemetry.charging);

    chip_id = 0x4a;
    assert(jz_board_battery_read(&telemetry) == ESP_OK);
    assert(telemetry.percent == -1 && !telemetry.present && !telemetry.charging);

    battery_status = 0x08;
    assert(jz_board_battery_read(&telemetry) == ESP_OK);
    assert(telemetry.percent == 77 && telemetry.present && telemetry.charging);

    gauge_failure = true;
    assert(jz_board_battery_read(&telemetry) == ESP_ERR_TIMEOUT);
    assert(telemetry.percent == -1 && telemetry.present && telemetry.charging);

    gauge_failure = false;
    gauge_percent = 0xff;
    assert(jz_board_battery_read(&telemetry) == ESP_OK && telemetry.percent == -1);
    gauge_percent = 0;
    assert(jz_board_battery_read(&telemetry) == ESP_OK && telemetry.percent == 0);
    assert(chip_id_reads == 2);
}

static void test_display_failure(void)
{
    display_failure = true;
    assert(jz_board_init() == ESP_FAIL);
    display_failure = false;
    assert(jz_board_init() == ESP_FAIL && display_starts == 1);
    assert(!jz_board_display_lock(0));
    assert(jz_board_capture_start() == ESP_ERR_INVALID_STATE && i2s_starts == 0);
}

static void test_codec_failure(void)
{
    speaker_create_failure = true;
    assert(jz_board_playback_start() == ESP_FAIL);
    assert(jz_board_playback_start() == ESP_FAIL && speaker_creates == 1);
    assert(jz_board_capture_start() == ESP_OK);
    assert(jz_board_capture_stop() == ESP_OK && microphone_creates == 1 && i2s_starts == 1);
}

static void test_i2s_failure(void)
{
    i2s_failure = true;
    assert(jz_board_capture_start() == ESP_FAIL);
    assert(jz_board_playback_start() == ESP_FAIL);
    assert(i2s_starts == 1 && speaker_creates == 0 && microphone_creates == 0);
}

static void test_pmic_add_failure(void)
{
    jz_board_battery_t telemetry;
    assert(jz_board_battery_read(&telemetry) == ESP_ERR_INVALID_STATE);
    assert(telemetry.percent == -1 && !telemetry.present && !telemetry.charging);
    assert(jz_board_display_lock(0));
    jz_board_display_unlock();
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Expected one board regression scenario.\n");
        return 1;
    }
    const char *scenario = argv[1];
    if (strcmp(scenario, "display-failure") == 0) {
        test_display_failure();
    } else {
        pmic_add_failure = strcmp(scenario, "pmic-add-failure") == 0;
        assert(jz_board_init() == ESP_OK);
        assert(jz_board_init() == ESP_OK && display_starts == 1);
        if (pmic_add_failure) {
            test_pmic_add_failure();
        } else if (strcmp(scenario, "audio-battery") == 0) {
            test_capture();
            test_playback();
            test_battery();
        } else if (strcmp(scenario, "codec-failure") == 0) {
            test_codec_failure();
        } else if (strcmp(scenario, "i2s-failure") == 0) {
            test_i2s_failure();
        } else {
            fprintf(stderr, "Unknown board regression scenario: %s\n", scenario);
            return 1;
        }
    }
    printf("Board regression passed (%s).\n", scenario);
    return 0;
}
