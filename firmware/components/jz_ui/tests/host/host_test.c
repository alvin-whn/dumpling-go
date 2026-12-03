// SPDX-License-Identifier: Apache-2.0
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "jz_ui.h"

enum {
    EDGE = 466, ACCEPT_X = 304, REJECT_X = 162, BUTTON_Y = 360, NO_EVENT = -1,
    HOME_TRANSLATE_X = 345, HOME_TRANSLATE_Y = 230, BOOT_TITLE_FRAMES = 48, BOOT_COMPLETE_FRAMES = 160,
    ENDURANCE_HOURS = 168, ROUNDS_PER_HOUR = 24, UPDATES_PER_ROUND = 5, TOUCH_ROUND_INTERVAL = 12,
    DISPLAY_RESTARTS = 128, HOUR_MS = 3600000, TRANSCRIPT_BYTES = 512,
};

typedef struct {
    lv_display_t *display;
    lv_indev_t *input;
} fixture_t;

static uint16_t frame[EDGE * EDGE];
static lv_point_t point;
static lv_indev_state_t input_state;
static int last_event = NO_EVENT;
static uint8_t last_value;
static unsigned event_count;
static unsigned activity_count;
static unsigned rendered_frames;
static void *active_context = &last_event;
static unsigned fail_object_create;

lv_obj_t *__real_lv_obj_create(lv_obj_t *parent);

lv_obj_t *__wrap_lv_obj_create(lv_obj_t *parent)
{
    if (fail_object_create && --fail_object_create == 0) {
        return NULL;
    }
    return __real_lv_obj_create(parent);
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    (void)area;
    (void)pixels;
    if (lv_display_flush_is_last(display)) {
        ++rendered_frames;
    }
    lv_display_flush_ready(display);
}

static void read_pointer(lv_indev_t *input, lv_indev_data_t *data)
{
    (void)input;
    data->point = point;
    data->state = input_state;
}

static void on_event(jz_ui_event_t event, uint8_t value, void *context)
{
    assert(context && context == active_context);
    assert(event == JZ_UI_EVT_VOLUME_CHANGED || event == JZ_UI_EVT_MIC_GAIN_CHANGED ||
           event == JZ_UI_EVT_BRIGHTNESS_CHANGED || event == JZ_UI_EVT_TIMEOUT_CHANGED || value == 0);
    if (event == JZ_UI_EVT_ACTIVITY) {
        ++activity_count;
        return;
    }
    last_event = event;
    last_value = value;
    ++event_count;
}

static void tick(unsigned frames)
{
    while (frames--) {
        lv_tick_inc(16);
        lv_timer_handler();
    }
}

static void pointer_at(int x, int y, lv_indev_state_t state)
{
    point = (lv_point_t){x, y};
    input_state = state;
    tick(4);
}

static void tap(int x, int y, int expected)
{
    last_event = NO_EVENT;
    const unsigned previous_count = event_count;
    pointer_at(x, y, LV_INDEV_STATE_PRESSED);
    pointer_at(x, y, LV_INDEV_STATE_RELEASED);
    assert(last_event == expected);
    assert(event_count == previous_count + (expected != NO_EVENT));
}

static lv_obj_t *find_label(lv_obj_t *root, const char *text, bool prefix)
{
    if (lv_obj_has_flag(root, LV_OBJ_FLAG_HIDDEN)) {
        return NULL;
    }
    if (lv_obj_check_type(root, &lv_label_class)) {
        const char *label = lv_label_get_text(root);
        if (prefix ? strncmp(label, text, strlen(text)) == 0 : strcmp(label, text) == 0) {
            return root;
        }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        lv_obj_t *found = find_label(lv_obj_get_child(root, (int32_t)i), text, prefix);
        if (found) {
            return found;
        }
    }
    return NULL;
}

static bool visible(const char *text)
{
    return find_label(lv_screen_active(), text, false) != NULL;
}

static void save_frame(const char *path)
{
    FILE *output = fopen(path, "wb");
    assert(output);
    fprintf(output, "P6\n%d %d\n255\n", EDGE, EDGE);
    for (size_t i = 0; i < EDGE * EDGE; ++i) {
        const uint16_t pixel = frame[i];
        const uint8_t rgb[] = {(pixel >> 11) * 255 / 31, ((pixel >> 5) & 63) * 255 / 63, (pixel & 31) * 255 / 31};
        assert(fwrite(rgb, 1, sizeof(rgb), output) == sizeof(rgb));
    }
    assert(fclose(output) == 0);
}

static void pairing_cases(jz_ui_state_t *state, lv_indev_t *input, const char *preview)
{
    lv_obj_t *boot_title = find_label(lv_screen_active(), "饺子游", false);
    assert(boot_title && lv_obj_get_style_text_opa(boot_title, LV_PART_MAIN) > LV_OPA_TRANSP);
    assert(visible("Dumpling Go") && !visible("ALVIN EDGE CLOUD"));
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    state->pairing_pending = true;
    state->pairing_token = 1;
    state->pairing_number = 7;
    jz_ui_set_state(state);
    last_event = NO_EVENT;
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT);
    assert(visible("000007") && visible("号码相同才确认") && !visible("实时翻译"));
    assert(!visible("Dumpling Go"));
    if (preview) {
        save_frame(preview);
    }
    tap(233, 416, NO_EVENT);
    tap(ACCEPT_X, BUTTON_Y, JZ_UI_EVT_PAIR_ACCEPT);

    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    state->pairing_number = 345678;
    jz_ui_set_state(state);
    last_event = NO_EVENT;
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT && visible("345678") && !visible("000007"));

    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    ++state->pairing_token;
    jz_ui_set_state(state);
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT);
    tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);

    state->pairing_number = 456789;
    jz_ui_set_state(state);
    lv_obj_update_layout(lv_screen_active());
    point = (lv_point_t){ACCEPT_X, BUTTON_Y};
    input_state = LV_INDEV_STATE_PRESSED;
    last_event = NO_EVENT;
    lv_indev_read(input);
    tick(4);
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT && visible("456789"));
    tap(ACCEPT_X, BUTTON_Y, JZ_UI_EVT_PAIR_ACCEPT);

    state->pairing_number = UINT32_MAX;
    jz_ui_set_state(state);
    tick(4);
    assert(visible("配对号码无效"));
    tap(ACCEPT_X, BUTTON_Y, NO_EVENT);
    tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);

    state->pairing_number = 100000;
    jz_ui_set_state(state);
    tick(4);
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    state->pairing_pending = false;
    jz_ui_set_state(state);
    last_event = NO_EVENT;
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT && !visible("100000") && visible("实时翻译"));
    tap(HOME_TRANSLATE_X, HOME_TRANSLATE_Y, JZ_UI_EVT_TRANSLATE);

    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    state->pairing_pending = true;
    state->pairing_number = 246800;
    ++state->pairing_token;
    jz_ui_set_state(state);
    last_event = NO_EVENT;
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT && visible("246800"));
    tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);
    state->pairing_pending = false;
    jz_ui_set_state(state);
    tick(4);
    puts("Pairing digits, both actions, gesture fencing and recovery passed");
}

static void repeat_cases(jz_ui_state_t *state)
{
    char original[511];
    for (size_t at = 0; at < sizeof(original) - 1; at += 3) {
        memcpy(original + at, "旅", 3);
    }
    original[sizeof(original) - 1] = '\0';
    state->page = JZ_UI_PAGE_CHAT;
    state->language = JZ_UI_LANG_JA;
    state->original = original;
    state->translated = "駅\xe6\x97" "です。";
    jz_ui_set_state(state);
    tick(4);
    assert(visible("駅□です。") && visible("全文见手机"));
    lv_obj_t *transcript = find_label(lv_screen_active(), "旅", true);
    assert(transcript);
    const char *rendered = lv_label_get_text(transcript);
    const char *ellipsis = strstr(rendered, "…");
    assert(ellipsis && (ellipsis - rendered) % 3 == 0);
    for (unsigned repeat = 0; repeat < 400; ++repeat) {
        jz_ui_set_state(state);
        assert(lv_label_get_text(transcript) == rendered);
    }

    for (unsigned repeat = 0; repeat < 120; ++repeat) {
        state->pairing_pending = true;
        state->pairing_number = repeat;
        ++state->pairing_token;
        jz_ui_set_state(state);
        state->pairing_pending = false;
        jz_ui_set_state(state);
    }
    tick(4);
    assert(visible("中日对话") && !visible("蓝牙配对"));
    tap(308, 350, JZ_UI_EVT_SPEAK_OTHER);
    state->supports_automatic_source = true;
    state->automatic_source = true;
    jz_ui_set_state(state);
    tick(4);
    assert(visible("开始说话") && visible("手动") && !visible("说中文"));
    tap(233, 350, JZ_UI_EVT_SPEAK_AUTO);
    tap(233, 414, JZ_UI_EVT_TOGGLE_DIRECTION);
    state->automatic_source = false;
    jz_ui_set_state(state);
    tick(4);
    assert(visible("自动") && visible("说中文") && !visible("开始说话"));
    tap(308, 350, JZ_UI_EVT_SPEAK_OTHER);
    state->supports_automatic_source = false;
    jz_ui_set_state(state);
    tick(4);
    assert(!visible("自动") && visible("说中文"));
    puts("Bounded UTF-8 and repeated updates, pairing changes and page recovery passed");
}

static void settings_cases(lv_indev_t *input)
{
    enum {
        CENTER_X = 233, CENTER_Y = 233, TOP_Y = 29, LEFT_X = 29, RIGHT_X = 437,
        MIN_X = 137, MAX_X = 329, END_Y = 413, BACK_Y = 425,
        PICKER_X = 150, PICKER_Y = 288, VOLUME_X = 173, GAIN_X = 293, TOP_ROW_Y = 145,
        RECORD_X = 106, TEST_ROW_Y = 242, DIAGNOSTIC_ACTION_Y = 208,
    };
    jz_ui_state_t state = {
        .page = JZ_UI_PAGE_HOME,
        .battery_percent = -1,
        .volume_percent = 90,
        .mic_gain_db = 24,
        .brightness_percent = 70,
        .screen_timeout_seconds = 30,
    };
    jz_ui_set_state(&state);
    tick(4);
    assert(visible("中文") && visible("英语") && visible("互换") && visible("实时翻译") && visible("设置"));
    tap(115, 84, JZ_UI_EVT_LINK_RETRY);
    tap(PICKER_X, PICKER_Y, NO_EVENT);
    assert(visible("选择外语") && visible("英语") && visible("日语") && visible("韩语"));
    tap(180, 160, JZ_UI_EVT_SELECT_EN);
    tap(PICKER_X, PICKER_Y, NO_EVENT);
    tap(180, 230, JZ_UI_EVT_SELECT_JA);
    state.language = JZ_UI_LANG_JA;
    jz_ui_set_state(&state);
    assert(visible("日语") && !visible("选择外语"));
    tap(PICKER_X, PICKER_Y, NO_EVENT);
    tap(180, 296, JZ_UI_EVT_SELECT_KO);
    state.language = JZ_UI_LANG_KO;
    jz_ui_set_state(&state);
    tap(120, 232, JZ_UI_EVT_HOME_SWAP);
    state.foreign_first = true;
    jz_ui_set_state(&state);
    tick(4);
    lv_obj_t *chinese = find_label(lv_screen_active(), "中文", false);
    lv_obj_t *foreign = find_label(lv_screen_active(), "韩语", false);
    assert(chinese && foreign);
    lv_area_t chinese_rect, foreign_rect;
    lv_obj_get_coords(chinese, &chinese_rect);
    lv_obj_get_coords(foreign, &foreign_rect);
    assert(foreign_rect.y2 < chinese_rect.y1);
    tap(HOME_TRANSLATE_X, HOME_TRANSLATE_Y, JZ_UI_EVT_TRANSLATE);
    tap(308, 392, JZ_UI_EVT_OPEN_SETTINGS);

    state.page = JZ_UI_PAGE_SETTINGS;
    jz_ui_set_state(&state);
    tick(4);
    assert(visible("设置") && visible("音量") && visible("麦克风") && visible("录播测试") && visible("音量测试"));
    assert(visible("亮度") && visible("时间") && visible("关于"));
    tap(RECORD_X, TEST_ROW_Y, NO_EVENT);
    assert(visible("开始录音") && !visible("音量测试"));
    tap(CENTER_X, DIAGNOSTIC_ACTION_Y, JZ_UI_EVT_TEST_MIC);
    state.phase = JZ_UI_PHASE_RECORDING;
    state.record_seconds_left = 3;
    jz_ui_set_state(&state);
    assert(visible("结束录音") && !visible("开始录音"));
    tap(CENTER_X, DIAGNOSTIC_ACTION_Y, JZ_UI_EVT_STOP);
    state.phase = JZ_UI_PHASE_IDLE;
    jz_ui_set_state(&state);
    tap(CENTER_X, BACK_Y, JZ_UI_EVT_CANCEL_TEST);
    assert(visible("音量测试"));
    tap(CENTER_X, TEST_ROW_Y, NO_EVENT);
    assert(visible("播放测试音") && !visible("录播测试"));
    tap(CENTER_X, DIAGNOSTIC_ACTION_Y, JZ_UI_EVT_TEST_TONE);
    tap(CENTER_X, BACK_Y, JZ_UI_EVT_CANCEL_TEST);

    unsigned before_activity = activity_count;
    tap(VOLUME_X, TOP_ROW_Y, NO_EVENT);
    assert(activity_count == before_activity + 1);
    assert(visible("扬声器音量") && visible("90") && visible("%") && !visible("录播测试"));
    assert(!visible("未连接"));
    lv_obj_t *readout = find_label(lv_screen_active(), "90", false);
    assert(readout);

    unsigned before = event_count;
    before_activity = activity_count;
    pointer_at(RIGHT_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_PRESSED);
    assert(event_count == before && activity_count == before_activity + 1 && visible("50"));
    jz_ui_set_state(&state);
    assert(visible("50"));
    pointer_at(LEFT_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MIN_X, END_Y, LV_INDEV_STATE_PRESSED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "0") == 0);
    pointer_at(MIN_X, END_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before + 1 && activity_count == before_activity + 1 &&
           last_event == JZ_UI_EVT_VOLUME_CHANGED && last_value == 0);
    state.volume_percent = 0;
    jz_ui_set_state(&state);
    tap(MIN_X, END_Y, NO_EVENT);
    before = event_count;
    pointer_at(MIN_X, END_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "0") == 0);

    state.volume_percent = 90;
    jz_ui_set_state(&state);
    pointer_at(RIGHT_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_PRESSED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "100") == 0);
    // Lift after one stray sample at the center instead of at the last valid point.
    pointer_at(CENTER_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(CENTER_X, CENTER_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before + 1 && last_event == JZ_UI_EVT_VOLUME_CHANGED && last_value == 100);
    state.volume_percent = 100;
    jz_ui_set_state(&state);

    before_activity = activity_count;
    tap(CENTER_X, CENTER_Y, NO_EVENT);
    tap(CENTER_X, 452, NO_EVENT);
    assert(activity_count == before_activity);
    before = event_count;
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MIN_X, END_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MIN_X, END_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "100") == 0);

    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_PRESSED);
    state.phase = JZ_UI_PHASE_RECORDING;
    jz_ui_set_state(&state);
    state.phase = JZ_UI_PHASE_IDLE;
    jz_ui_set_state(&state);
    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "100") == 0);

    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_PRESSED);
    assert(strcmp(lv_label_get_text(readout), "50") == 0);
    lv_indev_wait_release(input);
    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "100") == 0);

    before_activity = activity_count;
    pointer_at(CENTER_X, 64, LV_INDEV_STATE_PRESSED);
    assert(activity_count == before_activity + 1 && strcmp(lv_label_get_text(readout), "50") == 0);
    pointer_at(CENTER_X + 10, TOP_Y, LV_INDEV_STATE_PRESSED);
    assert(strcmp(lv_label_get_text(readout), "51") == 0);
    pointer_at(CENTER_X, TOP_Y, LV_INDEV_STATE_PRESSED);
    // A sample outside the visible screen cannot change the previewed value.
    pointer_at(12, 12, LV_INDEV_STATE_PRESSED);
    assert(event_count == before && strcmp(lv_label_get_text(readout), "50") == 0);
    pointer_at(12, 12, LV_INDEV_STATE_RELEASED);
    assert(event_count == before + 1 && last_event == JZ_UI_EVT_VOLUME_CHANGED && last_value == 50);
    state.volume_percent = 50;
    jz_ui_set_state(&state);

    tap(CENTER_X, BACK_Y, NO_EVENT);
    assert(visible("音量") && visible("麦克风") && visible("设置") && visible("未连接"));
    tap(GAIN_X, TOP_ROW_Y, NO_EVENT);
    assert(visible("麦克风增益") && visible("24") && visible("dB"));
    lv_obj_t *gain_title = find_label(lv_screen_active(), "麦克风增益", false);
    assert(gain_title);
    const lv_font_t *font = lv_obj_get_style_text_font(gain_title, LV_PART_MAIN);
    lv_font_glyph_dsc_t glyph;
    assert(lv_font_get_glyph_dsc(font, &glyph, 0x589e, 0) && !glyph.is_placeholder);
    assert(lv_font_get_glyph_dsc(font, &glyph, 0x76ca, 0) && !glyph.is_placeholder);
    tap(CENTER_X, TOP_Y, JZ_UI_EVT_MIC_GAIN_CHANGED);
    assert(last_value == 15);
    state.mic_gain_db = 15;
    jz_ui_set_state(&state);
    before = event_count;
    pointer_at(RIGHT_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(CENTER_X, CENTER_Y, LV_INDEV_STATE_PRESSED);
    pointer_at(CENTER_X, CENTER_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before + 1 && last_event == JZ_UI_EVT_MIC_GAIN_CHANGED && last_value == 30);
    state.mic_gain_db = 30;
    jz_ui_set_state(&state);
    tap(MIN_X, END_Y, JZ_UI_EVT_MIC_GAIN_CHANGED);
    assert(last_value == 0);

    state.mic_gain_db = 24;
    jz_ui_set_state(&state);
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_PRESSED);
    state.pairing_pending = true;
    state.pairing_number = 7;
    state.pairing_token = 1;
    jz_ui_set_state(&state);
    before = event_count;
    pointer_at(MAX_X, END_Y, LV_INDEV_STATE_RELEASED);
    assert(event_count == before);
    tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);
    state.pairing_pending = false;
    jz_ui_set_state(&state);
    assert(visible("麦克风增益") && visible("24"));
    tap(CENTER_X, BACK_Y, NO_EVENT);

    tap(360, TEST_ROW_Y, NO_EVENT);
    assert(visible("屏幕亮度") && visible("70") && visible("熄屏延时  30 秒"));
    tap(CENTER_X, TOP_Y, JZ_UI_EVT_BRIGHTNESS_CHANGED);
    assert(last_value == 55);
    state.brightness_percent = 55;
    jz_ui_set_state(&state);
    tap(CENTER_X, 340, NO_EVENT);
    assert(visible("15 秒") && visible("30 秒") && visible("1 分钟") && visible("2 分钟"));
    tap(318, 294, JZ_UI_EVT_TIMEOUT_CHANGED);
    assert(last_value == 120);
    state.screen_timeout_seconds = 120;
    jz_ui_set_state(&state);
    tap(CENTER_X, BACK_Y, NO_EVENT);
    assert(visible("屏幕亮度") && visible("55"));
    tap(CENTER_X, BACK_Y, NO_EVENT);

    tap(173, 339, NO_EVENT);
    assert(visible("时间") && visible("--:--") && visible("从手机校时"));
    tap(CENTER_X, 350, NO_EVENT);
    state.connected = true;
    state.clock_valid = true;
    state.clock_hour = 15;
    state.clock_minute = 4;
    state.clock_month = 12;
    state.clock_day = 3;
    state.clock_weekday = 4;
    jz_ui_set_state(&state);
    assert(visible("15:04"));
    tap(CENTER_X, 350, JZ_UI_EVT_SYNC_CLOCK);
    tap(CENTER_X, BACK_Y, NO_EVENT);

    tap(293, 339, NO_EVENT);
    assert(visible("饺子游") && visible("Dumpling Go  ·  Apache-2.0") && visible("出品"));
    assert(visible("github.com/alvin-whn/dumpling-go") && visible("https://alvin-whn.top"));
    assert(visible("硬件致谢") && visible("Espressif ESP32-S3  ·  微雪 Waveshare"));
    assert(visible("Copyright © 2026 ALVIN EDGE CLOUD.\nAll Rights Reserved."));
    tap(CENTER_X, 102, NO_EVENT);
    tap(CENTER_X, 102, NO_EVENT);
    assert(!visible("给孙砺远"));
    tap(CENTER_X, 102, NO_EVENT);
    assert(visible("给孙砺远") && visible("等你回来，慢慢讲给爸爸听。"));
    tap(CENTER_X, BACK_Y, NO_EVENT);
    assert(visible("关于") && visible("github.com/alvin-whn/dumpling-go"));
    tap(CENTER_X, BACK_Y, NO_EVENT);
    assert(visible("设置") && visible("音量"));
    tap(CENTER_X, BACK_Y, JZ_UI_EVT_BACK);

    state.page = JZ_UI_PAGE_HOME;
    jz_ui_set_state(&state);
    assert(visible("韩语") && visible("实时翻译") && !visible("Copyright © 2026 ALVIN EDGE CLOUD.\nAll Rights Reserved."));
    puts("Home language and direction, settings, dial gestures, diagnostics, clock and dedication passed");
}

static fixture_t create_display(void)
{
    input_state = LV_INDEV_STATE_RELEASED;
    lv_display_t *display = lv_display_create(EDGE, EDGE);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, frame, NULL, sizeof(frame), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush);
    lv_indev_t *input = lv_indev_create();
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, display);
    lv_indev_set_read_cb(input, read_pointer);
    return (fixture_t){display, input};
}

static fixture_t open_display(void *context)
{
    fixture_t fixture = create_display();
    active_context = context;
    assert(jz_ui_init(on_event, context));
    return fixture;
}

static void close_display(fixture_t fixture)
{
    const unsigned previous_count = event_count;
    active_context = NULL;
    lv_indev_delete(fixture.input);
    lv_display_delete(fixture.display);
    tick(120);
    assert(event_count == previous_count);
    assert(lv_display_get_default() == NULL);
}

static unsigned timer_count(void)
{
    unsigned count = 0;
    for (lv_timer_t *timer = lv_timer_get_next(NULL); timer; timer = lv_timer_get_next(timer)) {
        ++count;
    }
    return count;
}

static size_t free_heap(void)
{
    lv_mem_monitor_t memory;
    lv_mem_monitor(&memory);
    assert(lv_mem_test() == LV_RESULT_OK);
    assert(memory.free_size > 8192);
    return memory.free_size;
}

static fixture_t initialization_cases(void)
{
    assert(lv_display_get_default() == NULL);
    assert(!jz_ui_init(on_event, NULL));

    fixture_t fixture = create_display();
    lv_obj_t *initial_screen = lv_screen_active();
    // Exercise LVGL's screen-list allocation before measuring the rollback baseline.
    lv_obj_t *scratch_screen = lv_obj_create(NULL);
    assert(scratch_screen);
    lv_obj_delete(scratch_screen);
    const unsigned initial_timers = timer_count();
    const size_t initial_heap = free_heap();
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        fail_object_create = 1 + attempt % 2;
        assert(!jz_ui_init(on_event, NULL));
        assert(fail_object_create == 0 && lv_screen_active() == initial_screen);
        assert(timer_count() == initial_timers && free_heap() == initial_heap);
    }

    active_context = &last_event;
    assert(jz_ui_init(on_event, NULL));
    lv_obj_t *new_screen = lv_screen_active();
    assert(new_screen != initial_screen);
    assert(jz_ui_init(on_event, active_context) && lv_screen_active() == new_screen);
    puts("UI init missing-display failure, allocation rollback and retry passed");
    return fixture;
}

static void make_transcript(char result[TRANSCRIPT_BYTES + 1], unsigned sequence, const char *text)
{
    size_t next = (size_t)snprintf(result, TRANSCRIPT_BYTES + 1, "%05u ", sequence);
    const size_t length = strlen(text);
    while (next + length <= TRANSCRIPT_BYTES - 2) {
        memcpy(result + next, text, length);
        next += length;
    }
    memset(result + next, ' ', TRANSCRIPT_BYTES - next);
    if (sequence % 7 == 0) {
        memcpy(result + TRANSCRIPT_BYTES - 2, "\xe6\x97", 2);
    }
    result[TRANSCRIPT_BYTES] = '\0';
}

static void check_excerpt(const char *original)
{
    char prefix[7];
    memcpy(prefix, original, sizeof(prefix) - 1);
    prefix[sizeof(prefix) - 1] = '\0';
    lv_obj_t *label = find_label(lv_screen_active(), prefix, true);
    assert(label && visible("全文见手机"));
    const char *value = lv_label_get_text(label);
    const char *ellipsis = strstr(value, "…");
    assert(ellipsis && strcmp(ellipsis, "…") == 0);
    const size_t prefix_length = (size_t)(ellipsis - value);
    assert(memcmp(value, original, prefix_length) == 0);
    assert(((uint8_t)original[prefix_length] & 0xc0) != 0x80);
}

static void exercise_uptime(void)
{
    static const char *const translations[] = {
        "Excuse me, how do I get to the train station? ",
        "駅へはどうやって行きますか？",
        "기차역까지 어떻게 가나요? ",
    };
    static const jz_ui_phase_t phases[UPDATES_PER_ROUND] = {
        JZ_UI_PHASE_IDLE, JZ_UI_PHASE_RECORDING, JZ_UI_PHASE_PROCESSING, JZ_UI_PHASE_PLAYING, JZ_UI_PHASE_IDLE,
    };
    unsigned cookie = 0;
    lv_tick_inc(UINT32_MAX - 500);
    const uint32_t startup_tick = lv_tick_get();
    fixture_t fixture = open_display(&cookie);
    tick(BOOT_COMPLETE_FRAMES);
    assert(lv_tick_get() < startup_tick);
    assert(visible("实时翻译") && !visible("Dumpling Go") && lv_anim_count_running() == 0);
    const unsigned awake_timers = timer_count();
    const unsigned initial_frames = rendered_frames;
    const unsigned initial_events = event_count;

    jz_ui_state_t state = {.battery_percent = -1};
    char original[TRANSCRIPT_BYTES + 1], translated[TRANSCRIPT_BYTES + 1];
    size_t stable_heap = 0;
    for (unsigned hour = 0; hour < ENDURANCE_HOURS; ++hour) {
        for (unsigned loop = 0; loop < ROUNDS_PER_HOUR; ++loop) {
            const unsigned round = hour * ROUNDS_PER_HOUR + loop;
            state.page = JZ_UI_PAGE_CHAT;
            state.language = (jz_ui_lang_t)(round % JZ_UI_LANG_COUNT);
            state.connected = (round % 5 != 0);
            state.battery_percent = (int8_t)(round % 101);
            for (unsigned update = 0; update < UPDATES_PER_ROUND; ++update) {
                const unsigned sequence = round * UPDATES_PER_ROUND + update;
                make_transcript(original, sequence, "请问去车站怎么走？");
                make_transcript(translated, sequence + ENDURANCE_HOURS * ROUNDS_PER_HOUR * UPDATES_PER_ROUND,
                                translations[state.language]);
                state.original = original;
                state.translated = translated;
                state.status = translated;
                state.phase = phases[update];
                jz_ui_set_state(&state);
            }
            check_excerpt(original);
            if (round % 4 == 0) {
                const unsigned previous_frames = rendered_frames;
                tick(3);
                assert(rendered_frames > previous_frames);
            }

            const bool touch_round = round % TOUCH_ROUND_INTERVAL == 0;
            if (touch_round) {
                pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
                last_event = NO_EVENT;
            }
            state.pairing_pending = true;
            state.pairing_number = round;
            ++state.pairing_token;
            jz_ui_set_state(&state);
            if (touch_round) {
                pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
                assert(last_event == NO_EVENT);
                pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
                ++state.pairing_token;
                state.pairing_number += 1;
                jz_ui_set_state(&state);
                pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
                assert(last_event == NO_EVENT);
                (void)free_heap();
                if (round % (2 * TOUCH_ROUND_INTERVAL) == 0) {
                    tap(ACCEPT_X, BUTTON_Y, JZ_UI_EVT_PAIR_ACCEPT);
                } else {
                    tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);
                }
            }
            state.pairing_pending = false;
            state.status = NULL;
            state.page = JZ_UI_PAGE_SETTINGS;
            jz_ui_set_state(&state);
            state.page = JZ_UI_PAGE_HOME;
            state.language = JZ_UI_LANG_EN;
            state.connected = false;
            state.battery_percent = -1;
            jz_ui_set_state(&state);
        }

        lv_tick_inc(HOUR_MS);
        tick(4);
        assert(visible("实时翻译") && timer_count() == awake_timers && lv_anim_count_running() == 0);
        const size_t current_heap = free_heap();
        if (hour == 3) {
            stable_heap = current_heap;
        } else if (hour > 3) {
            // TLSF block layout can vary slightly with the most recent refresh.
            assert(current_heap + 128 >= stable_heap);
        }
    }
    close_display(fixture);
    const unsigned rounds = ENDURANCE_HOURS * ROUNDS_PER_HOUR;
    assert(event_count - initial_events == (rounds + TOUCH_ROUND_INTERVAL - 1) / TOUCH_ROUND_INTERVAL);
    printf("Uptime: %d simulated hours, tick wrap, %u page changes, %u pairing rounds, %u UTF-8 updates, "
           "%u rendered frames, %u touch callbacks\n",
           ENDURANCE_HOURS, rounds * 3, rounds, rounds * UPDATES_PER_ROUND,
           rendered_frames - initial_frames, event_count - initial_events);
}

static void exercise_display_restarts(void)
{
    unsigned cookies[DISPLAY_RESTARTS];
    const unsigned idle_timers = timer_count();
    const size_t idle_heap = free_heap();
    const unsigned initial_events = event_count;
    for (unsigned boot = 0; boot < DISPLAY_RESTARTS; ++boot) {
        fixture_t fixture = open_display(&cookies[boot]);
        tick(8);
        assert(visible("Dumpling Go") && !visible("ALVIN EDGE CLOUD"));
        switch (boot % 4) {
        case 0:
            tick(BOOT_COMPLETE_FRAMES);
            assert(visible("实时翻译") && !visible("Dumpling Go"));
            tap(HOME_TRANSLATE_X, HOME_TRANSLATE_Y, JZ_UI_EVT_TRANSLATE);
            break;
        case 1:
            tap(HOME_TRANSLATE_X, HOME_TRANSLATE_Y, NO_EVENT);
            assert(!visible("Dumpling Go"));
            tap(HOME_TRANSLATE_X, HOME_TRANSLATE_Y, JZ_UI_EVT_TRANSLATE);
            break;
        case 2: {
            const jz_ui_state_t state = {
                .battery_percent = -1, .pairing_pending = true, .pairing_number = 7, .pairing_token = boot,
            };
            pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
            jz_ui_set_state(&state);
            last_event = NO_EVENT;
            pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
            assert(visible("000007") && last_event == NO_EVENT);
            tap(REJECT_X, BUTTON_Y, JZ_UI_EVT_PAIR_REJECT);
            break;
        }
        default:
            // Tear down while the seal animation is running and a touch is held.
            pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
            break;
        }
        close_display(fixture);
        assert(timer_count() == idle_timers && lv_anim_count_running() == 0);
        assert(free_heap() == idle_heap);
    }
    assert(event_count - initial_events == 3 * DISPLAY_RESTARTS / 4);
    printf("Lifecycle: %d display restarts, teardown heap %zu bytes, %u timers, %u touch callbacks\n",
           DISPLAY_RESTARTS, idle_heap, idle_timers, event_count - initial_events);
}

static void save_boot_preview(const char *directory)
{
    enum { FRAME_COUNT = 46, TICKS_PER_FRAME = 3 };
    fixture_t fixture = open_display(active_context);
    for (unsigned i = 0; i < FRAME_COUNT; ++i) {
        char path[1024];
        int length = snprintf(path, sizeof(path), "%s/boot-%03u.ppm", directory, i);
        assert(length > 0 && (size_t)length < sizeof(path));
        lv_refr_now(fixture.display);
        save_frame(path);
        tick(TICKS_PER_FRAME);
    }
    assert(visible("实时翻译") && !visible("Dumpling Go"));
    close_display(fixture);
}

int main(int argc, char **argv)
{
    lv_init();
    if (argc == 3 && strcmp(argv[1], "--boot-preview") == 0) {
        save_boot_preview(argv[2]);
        lv_deinit();
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--endurance") == 0) {
        exercise_uptime();
        exercise_display_restarts();
        lv_deinit();
        return 0;
    }

    fixture_t fixture = initialization_cases();
    tick(BOOT_TITLE_FRAMES);

    jz_ui_state_t state = {.battery_percent = -1};
    pairing_cases(&state, fixture.input, argc > 1 ? argv[1] : NULL);
    repeat_cases(&state);
    settings_cases(fixture.input);

    close_display(fixture);
    lv_deinit();
    return 0;
}
