#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JZ_BOARD_DISPLAY_SIZE 466
#define JZ_BOARD_AUDIO_SAMPLE_RATE 16000

typedef struct {
    int percent;        /* -1 if absent, unavailable, or invalid. */
    bool charging;
    bool present;
} jz_board_battery_t;

typedef struct {
    unsigned left_ac;   /* Maximum block mean absolute deviation from that channel's mean. */
    unsigned right_ac;
    size_t left_clipped; /* Samples at either 16-bit rail, counted over the whole read. */
    size_t right_clipped;
} jz_board_capture_stats_t;

/* Initialize before creating the application tasks. A failed display start requires a reboot. */
esp_err_t jz_board_init(void);

/* Lock before using LVGL outside its task. UINT32_MAX waits indefinitely. */
bool jz_board_display_lock(uint32_t timeout_ms);
void jz_board_display_unlock(void);
esp_err_t jz_board_display_set_brightness(uint8_t percent);

/* Use one audio task to call this half-duplex interface. PCM is signed 16-bit mono.
 * The codec library may block up to one second for each I2S DMA wait.
 */
esp_err_t jz_board_capture_start(void);
/* While audio is idle, set the next recording's gain to 0–30 dB in 3 dB steps. Default 24 dB. */
esp_err_t jz_board_capture_set_gain(uint8_t db);
esp_err_t jz_board_capture_read(int16_t *samples, size_t sample_count);
/* The PCM is the same mono mix as capture_read. Optional raw stereo statistics are zero on error. */
esp_err_t jz_board_capture_read_with_stats(int16_t *samples, size_t sample_count, jz_board_capture_stats_t *stats);
esp_err_t jz_board_capture_stop(void);

esp_err_t jz_board_playback_start(void);
esp_err_t jz_board_playback_write(const int16_t *samples, size_t sample_count);
/* Wait for queued samples to play before a normal stop. A direct stop cancels playback. */
esp_err_t jz_board_playback_drain(void);
esp_err_t jz_board_playback_stop(void);
esp_err_t jz_board_playback_set_volume(uint8_t percent);

/* A read error leaves percent at -1. An absent battery is a successful read.
 * Present and charging are retained if their reads succeeded but the gauge read failed.
 */
esp_err_t jz_board_battery_read(jz_board_battery_t *battery);

#ifdef __cplusplus
}
#endif
