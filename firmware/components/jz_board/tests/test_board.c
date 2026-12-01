// SPDX-License-Identifier: Apache-2.0
// Keep the checks active in optimized host builds.
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "jz_board.h"
#include "jz_board_test_platform.h"

enum {
    STRESS_CYCLES = 30000,
    VOICE_FRAME_SAMPLES = JZ_BOARD_AUDIO_SAMPLE_RATE / 50,
};

static int display, bus, battery, microphone, speaker;
static unsigned display_starts, i2s_starts, microphone_creates, speaker_creates;
static unsigned microphone_closes, speaker_closes, chip_id_reads, pmic_add_attempts;
static bool display_failure, pmic_add_failure, i2s_failure, microphone_nack;
static bool speaker_create_failure, speaker_open_failure, dma_read_failure, dma_write_failure;
static bool battery_presence_failure, charge_status_failure, gauge_failure;
static bool short_capture = true;
static bool require_muted_wait, amp_enabled;
static int speaker_level;
static int16_t last_stereo[8];
static TickType_t tick, waited;
static unsigned tick_wraps;
static uint8_t chip_id = 0x4a, battery_status, charge_status = 0x20, gauge_percent = 77;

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

static void advance_tick(TickType_t duration)
{
    const TickType_t previous = tick;
    tick += duration;
    tick_wraps += tick < previous;
}

void vTaskDelay(TickType_t ticks)
{
    if (require_muted_wait) {
        assert(!amp_enabled);
    }
    advance_tick(ticks);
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
    ++pmic_add_attempts;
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
        if (battery_presence_failure) {
            return ESP_ERR_TIMEOUT;
        }
        *rx = battery_status;
        break;
    case 0x01:
        if (charge_status_failure) {
            return ESP_ERR_TIMEOUT;
        }
        *rx = charge_status;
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
    assert(device == &microphone && bytes > 0 && bytes % 4 == 0 && bytes <= VOICE_FRAME_SAMPLES * 4);
    if (dma_read_failure) {
        return ESP_FAIL;
    }
    // The wrapper reports no byte count. It can leave the tail unwritten.
    const size_t frames = short_capture ? 1u : (size_t)bytes / 4;
    int16_t *samples = destination;
    for (size_t frame = 0; frame < frames; ++frame) {
        samples[2 * frame] = 50;
        samples[2 * frame + 1] = 150;
    }
    return ESP_OK;
}

esp_err_t esp_codec_dev_write(esp_codec_dev_handle_t device, void *source, int bytes)
{
    assert(device == &speaker && bytes > 0 && bytes % 4 == 0 && bytes <= VOICE_FRAME_SAMPLES * 4);
    size_t copied = (size_t)bytes < sizeof(last_stereo) ? (size_t)bytes : sizeof(last_stereo);
    memcpy(last_stereo, source, copied);
    return dma_write_failure ? ESP_FAIL : ESP_OK;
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
    advance_tick(25);
    assert(jz_board_playback_drain() == ESP_OK && waited == 76 && amp_enabled);
    assert(jz_board_playback_stop() == ESP_OK && !amp_enabled && waited == 76);

    assert(jz_board_playback_start() == ESP_OK && amp_enabled);
    dma_write_failure = true;
    tick = UINT32_MAX - 20;
    assert(jz_board_playback_write(pcm, 4) == ESP_FAIL);
    advance_tick(51);  // Simulate elapsed time across a FreeRTOS tick wrap.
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
    assert(jz_board_battery_read(&telemetry) != ESP_OK);
    assert(telemetry.percent == -1 && !telemetry.present && !telemetry.charging);
    assert(jz_board_display_lock(0));
    jz_board_display_unlock();

    // A transient allocation failure during display bring-up cannot leave
    // the gauge unavailable forever after the heap becomes available again.
    pmic_add_failure = false;
    battery_status = 0x08;
    assert(jz_board_battery_read(&telemetry) == ESP_OK);
    assert(telemetry.percent == 77 && telemetry.present && telemetry.charging);
    const unsigned successful_attempt = pmic_add_attempts;
    assert(jz_board_battery_read(&telemetry) == ESP_OK);
    assert(pmic_add_attempts == successful_attempt);
}

static void stress_capture(unsigned cycle, int16_t *pcm)
{
    if (cycle % 31 == 0) {
        microphone_nack = true;
        assert(jz_board_capture_start() == ESP_ERR_NOT_FOUND);
        microphone_nack = false;
    }
    assert(jz_board_capture_start() == ESP_OK);
    assert(jz_board_playback_start() == ESP_ERR_INVALID_STATE);
    short_capture = cycle % 17 == 0;
    assert(jz_board_capture_read(pcm, VOICE_FRAME_SAMPLES) == ESP_OK);
    assert(pcm[0] == 100 && pcm[VOICE_FRAME_SAMPLES - 1] == (short_capture ? 0 : 100));
    if (cycle % 19 == 0) {
        dma_read_failure = true;
        assert(jz_board_capture_read(pcm, VOICE_FRAME_SAMPLES) == ESP_FAIL);
        dma_read_failure = false;
    }
    assert(jz_board_capture_stop() == ESP_OK);
    assert(jz_board_capture_stop() == ESP_OK);
    assert(jz_board_capture_read(pcm, VOICE_FRAME_SAMPLES) == ESP_ERR_INVALID_STATE);
}

static void stress_playback(unsigned cycle, const int16_t *pcm)
{
    if (cycle % 53 == 0) {
        speaker_open_failure = true;
        assert(jz_board_playback_start() == ESP_FAIL && !amp_enabled);
        speaker_open_failure = false;
    }
    const uint8_t volume = cycle % 5 == 0 ? 0 : (uint8_t)(1 + cycle % 100);
    assert(jz_board_playback_set_volume(volume) == ESP_OK);
    assert(jz_board_playback_start() == ESP_OK && amp_enabled == (volume != 0));
    assert(jz_board_capture_start() == ESP_ERR_INVALID_STATE);
    assert(jz_board_playback_write(pcm, VOICE_FRAME_SAMPLES) == ESP_OK);
    assert(last_stereo[0] == 100 && last_stereo[1] == 100);
    dma_write_failure = cycle % 13 == 0;
    const bool cancel = dma_write_failure || cycle % 3 == 0;
    assert(jz_board_playback_write(pcm, VOICE_FRAME_SAMPLES) == (dma_write_failure ? ESP_FAIL : ESP_OK));
    dma_write_failure = false;

    const TickType_t elapsed = 41 + cycle % 83;
    advance_tick(elapsed);
    const TickType_t waited_before = waited;
    if (!cancel) {
        assert(jz_board_playback_drain() == ESP_OK);
        assert(amp_enabled == (volume != 0));
    }
    require_muted_wait = cancel;
    assert(jz_board_playback_stop() == ESP_OK && !amp_enabled);
    assert(jz_board_playback_stop() == ESP_OK);
    require_muted_wait = false;
    assert(waited - waited_before == (elapsed < 101 ? 101 - elapsed : 0));
    assert(jz_board_playback_write(pcm, VOICE_FRAME_SAMPLES) == ESP_ERR_INVALID_STATE);
}

static void stress_battery(unsigned cycle)
{
    const unsigned state = cycle % 7;
    battery_status = state == 0 ? 0 : 0x08;
    charge_status = state == 1 ? 0x40 : 0x20;
    gauge_percent = state == 1 ? 0 : state == 6 ? 0xff : 100;
    battery_presence_failure = state == 3;
    charge_status_failure = state == 4;
    gauge_failure = state == 5;

    const bool timed_out = state >= 3 && state <= 5;
    jz_board_battery_t telemetry = { .percent = 50, .present = true, .charging = true };
    assert(jz_board_battery_read(&telemetry) == (timed_out ? ESP_ERR_TIMEOUT : ESP_OK));
    assert(telemetry.present == (state != 0 && state != 3));
    assert(telemetry.charging == (state == 2 || state == 5 || state == 6));
    assert(telemetry.percent == (state == 1 ? 0 : state == 2 ? 100 : -1));
}

static void test_stress(void)
{
    int16_t pcm[VOICE_FRAME_SAMPLES];
    tick = UINT32_MAX - 20;
    for (unsigned cycle = 0; cycle < STRESS_CYCLES; ++cycle) {
        assert(jz_board_init() == ESP_OK);
        stress_capture(cycle, pcm);
        stress_playback(cycle, pcm);
        stress_battery(cycle);
        advance_tick(300000);
    }
    assert(tick_wraps >= 3);
    assert(display_starts == 1 && i2s_starts == 1 && pmic_add_attempts == 1 && chip_id_reads == 1);
    assert(microphone_creates == 1 && speaker_creates == 1);
    assert(microphone_closes == STRESS_CYCLES);
    assert(speaker_closes == STRESS_CYCLES + (STRESS_CYCLES - 1) / 53 + 1);
    printf("Board stress passed (%u audio cycles, %u telemetry polls, %u tick wraps).\n",
           (unsigned)STRESS_CYCLES, (unsigned)STRESS_CYCLES, tick_wraps);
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
        } else if (strcmp(scenario, "stress") == 0) {
            test_stress();
        } else {
            fprintf(stderr, "Unknown board regression scenario: %s\n", scenario);
            return 1;
        }
    }
    printf("Board regression passed (%s).\n", scenario);
    return 0;
}
