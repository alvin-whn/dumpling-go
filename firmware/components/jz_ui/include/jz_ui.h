// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    JZ_UI_EVT_SELECT_EN,
    JZ_UI_EVT_SELECT_JA,
    JZ_UI_EVT_SELECT_KO,
    JZ_UI_EVT_START,
    JZ_UI_EVT_SPEAK_LOCAL,
    JZ_UI_EVT_SPEAK_OTHER,
    JZ_UI_EVT_STOP,
    JZ_UI_EVT_BACK,
    JZ_UI_EVT_OPEN_SETTINGS,
    JZ_UI_EVT_REPLAY,
    JZ_UI_EVT_TEST_MIC,
    JZ_UI_EVT_TEST_TONE,
    JZ_UI_EVT_PAIR_ACCEPT,
    JZ_UI_EVT_PAIR_REJECT,
    JZ_UI_EVT_SPEAK_AUTO,
    JZ_UI_EVT_TOGGLE_DIRECTION,
    JZ_UI_EVT_VOLUME_CHANGED,
    JZ_UI_EVT_MIC_GAIN_CHANGED,
    JZ_UI_EVT_ACTIVITY,
    JZ_UI_EVT_HOME_SWAP,
    JZ_UI_EVT_TRANSLATE,
    JZ_UI_EVT_BRIGHTNESS_CHANGED,
    JZ_UI_EVT_TIMEOUT_CHANGED,
    JZ_UI_EVT_LINK_RETRY,
    JZ_UI_EVT_SYNC_CLOCK,
    JZ_UI_EVT_CANCEL_TEST,
} jz_ui_event_t;

typedef enum {
    JZ_UI_LANG_EN,
    JZ_UI_LANG_JA,
    JZ_UI_LANG_KO,
    JZ_UI_LANG_COUNT,
} jz_ui_lang_t;

typedef enum {
    JZ_UI_PAGE_HOME,
    JZ_UI_PAGE_CHAT,
    JZ_UI_PAGE_SETTINGS,
} jz_ui_page_t;

typedef enum {
    JZ_UI_PHASE_IDLE,
    JZ_UI_PHASE_RECORDING,
    JZ_UI_PHASE_PROCESSING,
    JZ_UI_PHASE_PLAYING,
} jz_ui_phase_t;

typedef struct {
    jz_ui_page_t page;
    jz_ui_lang_t language;
    jz_ui_phase_t phase;
    bool connected;
    bool charging;
    bool foreign_first;
    bool screen_off;
    bool supports_automatic_source;
    bool automatic_source;
    int8_t battery_percent; /**< -1 when unavailable */
    bool can_replay;
    const char *status;
    const char *original;
    const char *translated;
    bool pairing_pending;
    uint32_t pairing_number;
    uint32_t pairing_token; /**< Opaque identifier supplied by the caller for this request. */
    uint8_t volume_percent; /**< Speaker volume from 0 (muted) to 100. */
    uint8_t mic_gain_db; /**< Microphone gain from 0 to 30 dB in 3 dB steps. */
    uint8_t brightness_percent; /**< Active brightness, 10 to 100. */
    uint8_t screen_timeout_seconds; /**< 15, 30, 60 or 120. */
    uint8_t record_seconds_left; /**< Local recording countdown, zero otherwise. */
    bool clock_valid;
    uint8_t clock_hour;
    uint8_t clock_minute;
    uint8_t clock_month;
    uint8_t clock_day;
    uint8_t clock_weekday; /**< 0 is Sunday. */
    const char *clock_status;
} jz_ui_state_t;

/** Adjustments supply the selected percent, dB or seconds. Other events supply zero. */
typedef void (*jz_ui_event_cb_t)(jz_ui_event_t event, uint8_t value, void *ctx);

/** Start the UI under the default display lock. False permits a retry. Repeated success updates the callback. */
bool jz_ui_init(jz_ui_event_cb_t cb, void *ctx);

/** Render under the display lock. String fields are NUL-terminated UTF-8 and copied as previews. */
void jz_ui_set_state(const jz_ui_state_t *state);

#ifdef __cplusplus
}
#endif
