// SPDX-License-Identifier: Apache-2.0
#include "jz_ui.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(jz_font_ui);
LV_FONT_DECLARE(jz_font_heading);
LV_FONT_DECLARE(jz_font_body);
LV_FONT_DECLARE(jz_font_pairing);

enum {
    DISPLAY_SIZE = 466,
    MARK_SIZE = 168,
    PRODUCER_SIZE = 88,
    PREVIEW_BYTES = 512,
    PRODUCER_DISPLAY_MS = 900,
    MARK_DISPLAY_MS = 840,
    PAIRING_NUMBER_MAX = 999999,
    SLIDER_TOUCH_PAD = 18,
    INK = 0xF4F7F5,
    MUTED = 0xADB8B8,
    SURFACE = 0x14191C,
    CONTROL = 0x20282B,
    TRACK = 0x111819,
    LINE = 0x303B3D,
    JADE = 0x39CEAD,
    JADE_TEXT = 0x9AF0DB,
    JADE_INK = 0x041F1A,
    JADE_SURFACE = 0x132C29,
    JADE_LINE = 0x2E5C52,
    GOLD = 0xFFCD85,
    CORAL = 0xFF9187,
    CORAL_INK = 0x320C0C,
};

extern const uint8_t jz_mark_data[] asm("_binary_jz_mark_rgb565_start");
extern const uint8_t jz_producer_data[] asm("_binary_jz_producer_rgb565_start");

static const lv_image_dsc_t jz_mark_image = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = MARK_SIZE,
        .h = MARK_SIZE,
        .stride = MARK_SIZE * 2,
    },
    .data_size = MARK_SIZE * MARK_SIZE * 2,
    .data = jz_mark_data,
};

static const lv_image_dsc_t jz_producer_image = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565,
        .w = PRODUCER_SIZE,
        .h = PRODUCER_SIZE,
        .stride = PRODUCER_SIZE * 2,
    },
    .data_size = PRODUCER_SIZE * PRODUCER_SIZE * 2,
    .data = jz_producer_data,
};

typedef struct {
    const char *mode;
    const char *chat_title;
    const char *speak;
    jz_ui_event_t select_event;
} language_ui_t;

static const language_ui_t languages[JZ_UI_LANG_COUNT] = {
    [JZ_UI_LANG_EN] = {"英语", "中英对话", "说英语", JZ_UI_EVT_SELECT_EN},
    [JZ_UI_LANG_JA] = {"日语", "中日对话", "说日语", JZ_UI_EVT_SELECT_JA},
    [JZ_UI_LANG_KO] = {"韩语", "中韩对话", "说韩语", JZ_UI_EVT_SELECT_KO},
};

typedef struct {
    lv_obj_t *object;
    lv_obj_t *label;
} button_t;

typedef struct {
    lv_obj_t *object;
    lv_obj_t *label;
    jz_ui_event_t event;
    const char *unit;
    uint8_t step;
    uint8_t saved;
} setting_slider_t;

static struct {
    jz_ui_event_cb_t on_event;
    void *event_context;
    lv_obj_t *app_screen;
    lv_obj_t *page_root;
    lv_obj_t *splash;
    lv_timer_t *splash_timer;
    struct {
        lv_obj_t *root;
        lv_obj_t *number;
        lv_obj_t *instruction;
        lv_obj_t *accept;
        uint32_t code;
        uint32_t token;
        char digits[7];
        bool pending;
        bool number_drawn;
    } pairing;
    lv_obj_t *armed_button;
    setting_slider_t *armed_slider;
    lv_obj_t *connection;
    lv_obj_t *title;
    lv_obj_t *status;
    lv_obj_t *original;
    lv_obj_t *translated;
    lv_obj_t *full_text_hint;
    button_t mode[JZ_UI_LANG_COUNT];
    button_t local;
    button_t other;
    button_t speak;
    button_t direction;
    button_t back;
    button_t stop;
    button_t replay;
    button_t mic_test;
    button_t tone_test;
    setting_slider_t volume;
    setting_slider_t mic_gain;
    jz_ui_page_t page;
    jz_ui_lang_t language;
    bool page_built;
    bool direction_controls;
} ui;

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

static void set_text_color(lv_obj_t *object, uint32_t value)
{
    const lv_color_t color = lv_color_hex(value);
    if (!lv_color_eq(lv_obj_get_style_text_color(object, LV_PART_MAIN), color)) {
        lv_obj_set_style_text_color(object, color, 0);
    }
}

static void set_visible(lv_obj_t *object, bool visible)
{
    if (visible) {
        lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    } else {
        if (ui.armed_button == object) {
            ui.armed_button = NULL;
        }
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_enabled(lv_obj_t *object, bool enabled)
{
    if (enabled) {
        lv_obj_remove_state(object, LV_STATE_DISABLED);
    } else {
        if (ui.armed_button == object) {
            ui.armed_button = NULL;
        }
        lv_obj_add_state(object, LV_STATE_DISABLED);
    }
}

static void place(lv_obj_t *object, int x, int y, int width, int height)
{
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, height);
}

static void style_screen(lv_obj_t *screen)
{
    lv_obj_remove_style_all(screen);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
}

static void wait_for_touch_release(void)
{
    lv_display_t *display = lv_obj_get_display(ui.app_screen);
    for (lv_indev_t *input = lv_indev_get_next(NULL); input; input = lv_indev_get_next(input)) {
        if (lv_indev_get_display(input) == display && lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED) {
            lv_indev_wait_release(input);
        }
    }
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int width, int height,
                       uint32_t fill, uint32_t border, int radius)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    place(object, x, y, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(object, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(object, 1, 0);
    lv_obj_set_style_radius(object, radius, 0);
    return object;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                       uint32_t color, lv_text_align_t align, int x, int y, int width)
{
    lv_obj_t *object = lv_label_create(parent);
    lv_obj_set_style_text_font(object, font, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(object, align, 0);
    lv_obj_set_width(object, width);
    lv_obj_set_pos(object, x, y);
    lv_label_set_text(object, text);
    return object;
}

static lv_obj_t *center_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                              uint32_t color, int y, int width)
{
    return label(parent, text, font, color, LV_TEXT_ALIGN_CENTER, (DISPLAY_SIZE - width) / 2, y, width);
}

static bool inside_button(lv_obj_t *object, lv_indev_t *input)
{
    if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) {
        return true;
    }
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(input, &point);
    lv_obj_get_coords(object, &area);
    if (point.x < area.x1 || point.x > area.x2 || point.y < area.y1 || point.y > area.y2) {
        return false;
    }

    const int32_t radius = lv_obj_get_style_radius(object, LV_PART_MAIN);
    const int32_t x_margin = LV_MIN(point.x - area.x1, area.x2 - point.x);
    const int32_t y_margin = LV_MIN(point.y - area.y1, area.y2 - point.y);
    const int32_t dx = LV_MAX(0, radius - x_margin);
    const int32_t dy = LV_MAX(0, radius - y_margin);
    return dx * dx + dy * dy <= radius * radius;
}

static void on_button_event(lv_event_t *event)
{
    lv_obj_t *object = lv_event_get_target_obj(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESS_LOST) {
        if (ui.armed_button == object) {
            ui.armed_button = NULL;
        }
        return;
    }

    const lv_obj_t *interactive_page = ui.pairing.pending ? ui.pairing.root : ui.page_root;
    const bool available = !ui.splash && lv_obj_get_parent(object) == interactive_page &&
                           (object != ui.pairing.accept || ui.pairing.number_drawn) &&
                           !lv_obj_has_state(object, LV_STATE_DISABLED) &&
                           !lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN);
    if (code == LV_EVENT_PRESSED) {
        ui.armed_button = available && inside_button(object, lv_event_get_indev(event)) ? object : NULL;
        return;
    }

    const bool armed = ui.armed_button == object;
    ui.armed_button = NULL;
    if (armed && available && ui.on_event && inside_button(object, lv_event_get_indev(event))) {
        const jz_ui_event_t action = (jz_ui_event_t)(uintptr_t)lv_event_get_user_data(event);
        ui.on_event(action, 0, ui.event_context);
    }
}

static button_t button(lv_obj_t *parent, const char *text, jz_ui_event_t action, int x, int y,
                       int width, int height, uint32_t fill, uint32_t text_color)
{
    lv_obj_t *object = lv_button_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_PRESS_LOCK);
    place(object, x, y, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(object, lv_color_hex(SURFACE), LV_STATE_DISABLED);
    lv_obj_set_style_text_color(object, lv_color_hex(text_color), 0);
    lv_obj_set_style_text_color(object, lv_color_hex(MUTED), LV_STATE_DISABLED);
    lv_obj_set_style_border_color(object, lv_color_hex(fill), 0);
    lv_obj_set_style_border_color(object, lv_color_hex(LINE), LV_STATE_DISABLED);
    lv_obj_set_style_border_width(object, 1, 0);
    lv_obj_set_style_radius(object, height / 2, 0);
    lv_obj_add_event_cb(object, on_button_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(object, on_button_event, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(object, on_button_event, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)action);

    lv_obj_t *text_label = lv_label_create(object);
    lv_obj_set_style_text_font(text_label, &jz_font_ui, 0);
    lv_label_set_text(text_label, text);
    lv_obj_center(text_label);
    return (button_t){.object = object, .label = text_label};
}

static lv_obj_t *add_mark(lv_obj_t *parent, int y, int size)
{
    lv_obj_t *object = lv_image_create(parent);
    lv_image_set_src(object, &jz_mark_image);
    lv_image_set_scale(object, size * LV_SCALE_NONE / MARK_SIZE);
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y - (MARK_SIZE - size) / 2);
    return object;
}

static void add_frame(lv_obj_t *screen)
{
    panel(screen, 6, 6, 454, 454, 0x000000, 0x172321, LV_RADIUS_CIRCLE);
}

static void build_home(void)
{
    add_mark(ui.page_root, 63, 119);
    center_label(ui.page_root, "饺子游", &jz_font_heading, INK, 185, 244);
    lv_obj_t *name = center_label(ui.page_root, "Dumpling Go", &jz_font_ui, MUTED, 224, 244);
    lv_obj_set_style_text_letter_space(name, 1, 0);
    panel(ui.page_root, 75, 258, 316, 60, TRACK, LINE, 30);
    for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
        ui.mode[i] = button(ui.page_root, languages[i].mode, languages[i].select_event,
                            79 + i * 103, 262, 102, 52, TRACK, INK);
    }
    button(ui.page_root, "开始对话", JZ_UI_EVT_START, 113, 329, 240, 58, JADE, JADE_INK);
    button(ui.page_root, "设置", JZ_UI_EVT_OPEN_SETTINGS, 171, 396, 124, 46, CONTROL, INK);
}

static lv_obj_t *caption(lv_obj_t *parent, const char *heading, int x, int y,
                         int width, int height, bool translation)
{
    panel(parent, x, y, width, height, translation ? JADE_SURFACE : SURFACE,
          translation ? JADE_LINE : LINE, 22);
    label(parent, heading, &jz_font_ui, translation ? JADE_TEXT : MUTED,
          LV_TEXT_ALIGN_LEFT, x + 16, y + 7, width - 32);
    lv_obj_t *object = label(parent, "", &jz_font_body, INK,
                             LV_TEXT_ALIGN_LEFT, x + 16, y + 33, width - 32);
    lv_obj_set_height(object, height - 39);
    return object;
}

static void build_chat(void)
{
    ui.title = center_label(ui.page_root, "", &jz_font_heading, INK, 53, 280);
    ui.status = center_label(ui.page_root, "", &jz_font_ui, MUTED, 89, 309);
    lv_obj_set_height(ui.status, 25);
    ui.original = caption(ui.page_root, "原文", 71, 119, 324, 69, false);
    ui.translated = caption(ui.page_root, "译文", 42, 195, 382, 101, true);
    ui.full_text_hint = center_label(ui.page_root, "全文见手机", &jz_font_ui, GOLD, 300, 304);
    ui.local = button(ui.page_root, "说中文", JZ_UI_EVT_SPEAK_LOCAL, 74, 329, 154, 58, JADE, JADE_INK);
    ui.other = button(ui.page_root, "说英语", JZ_UI_EVT_SPEAK_OTHER, 238, 329, 154, 58, JADE_SURFACE, JADE_TEXT);
    ui.speak = button(ui.page_root, "开始说话", JZ_UI_EVT_SPEAK_AUTO, 98, 329, 270, 58, JADE, JADE_INK);
    ui.stop = button(ui.page_root, "结束录音", JZ_UI_EVT_STOP, 98, 329, 270, 58, CORAL, CORAL_INK);
    ui.back = button(ui.page_root, "返回", JZ_UI_EVT_BACK, 128, 396, 99, 46, CONTROL, INK);
    ui.direction = button(ui.page_root, "手动", JZ_UI_EVT_TOGGLE_DIRECTION, 200, 396, 66, 46, CONTROL, INK);
    ui.replay = button(ui.page_root, "重播", JZ_UI_EVT_REPLAY, 239, 396, 99, 46, CONTROL, INK);
}

static void show_slider_value(setting_slider_t *slider)
{
    const unsigned value = (unsigned)lv_slider_get_value(slider->object) * slider->step;
    char text[12];
    snprintf(text, sizeof(text), "%u%s", value, slider->unit);
    set_text(slider->label, text);
}

static void restore_slider(setting_slider_t *slider)
{
    lv_slider_set_value(slider->object, slider->saved, LV_ANIM_OFF);
    show_slider_value(slider);
}

static bool release_on_slider_row(lv_obj_t *object, lv_indev_t *input)
{
    if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) {
        return false;
    }
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(input, &point);
    lv_obj_get_coords(object, &area);
    return point.y >= area.y1 - SLIDER_TOUCH_PAD && point.y <= area.y2 + SLIDER_TOUCH_PAD;
}

static void on_slider_event(lv_event_t *event)
{
    setting_slider_t *slider = lv_event_get_user_data(event);
    const lv_event_code_t code = lv_event_get_code(event);
    const bool available = !ui.splash && !ui.pairing.pending && ui.page == JZ_UI_PAGE_SETTINGS &&
                           !lv_obj_has_state(slider->object, LV_STATE_DISABLED);
    if (code == LV_EVENT_PRESSED) {
        ui.armed_slider = available ? slider : NULL;
    } else if (code == LV_EVENT_VALUE_CHANGED) {
        if (ui.armed_slider == slider && available) {
            show_slider_value(slider);
        } else {
            restore_slider(slider);
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        const bool armed = ui.armed_slider == slider;
        if (armed) {
            ui.armed_slider = NULL;
        }
        const int32_t value = lv_slider_get_value(slider->object);
        if (code == LV_EVENT_RELEASED && armed && available && value != slider->saved && ui.on_event &&
            release_on_slider_row(slider->object, lv_event_get_indev(event))) {
            ui.on_event(slider->event, (uint8_t)(value * slider->step), ui.event_context);
        } else {
            restore_slider(slider);
        }
    }
}

static void build_slider(setting_slider_t *slider, const char *title, jz_ui_event_t event,
                         int y, uint8_t maximum, uint8_t step, const char *unit)
{
    label(ui.page_root, title, &jz_font_body, INK, LV_TEXT_ALIGN_LEFT, 109, y, 156);
    lv_obj_t *value = label(ui.page_root, "", &jz_font_ui, JADE_TEXT, LV_TEXT_ALIGN_RIGHT, 279, y + 3, 78);
    lv_obj_t *object = lv_slider_create(ui.page_root);
    *slider = (setting_slider_t){.object = object, .label = value, .event = event, .unit = unit, .step = step};
    lv_obj_remove_style_all(object);
    lv_obj_add_flag(object, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_ext_click_area(object, SLIDER_TOUCH_PAD);
    place(object, 113, y + 34, 240, 8);
    lv_slider_set_range(object, 0, maximum / step);

    lv_obj_set_style_bg_color(object, lv_color_hex(LINE), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(object, lv_color_hex(JADE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(object, lv_color_hex(JADE_LINE), LV_PART_INDICATOR | LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(object, lv_color_hex(JADE_TEXT), LV_PART_KNOB);
    lv_obj_set_style_bg_color(object, lv_color_hex(MUTED), LV_PART_KNOB | LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(object, 8, LV_PART_KNOB);
    lv_obj_add_event_cb(object, on_slider_event, LV_EVENT_PRESSED, slider);
    lv_obj_add_event_cb(object, on_slider_event, LV_EVENT_VALUE_CHANGED, slider);
    lv_obj_add_event_cb(object, on_slider_event, LV_EVENT_RELEASED, slider);
    lv_obj_add_event_cb(object, on_slider_event, LV_EVENT_PRESS_LOST, slider);
}

static void render_slider(setting_slider_t *slider, unsigned value, bool enabled)
{
    const unsigned position = (value + slider->step / 2) / slider->step;
    slider->saved = (uint8_t)LV_MIN(position, (unsigned)lv_slider_get_max_value(slider->object));
    if (!enabled && ui.armed_slider == slider) {
        ui.armed_slider = NULL;
        wait_for_touch_release();
    }
    set_enabled(slider->object, enabled);
    if (ui.armed_slider != slider) {
        restore_slider(slider);
    }
}

static void build_settings(void)
{
    center_label(ui.page_root, "设备自检", &jz_font_heading, INK, 56, 268);
    ui.status = center_label(ui.page_root, "", &jz_font_ui, MUTED, 94, 318);
    lv_obj_set_height(ui.status, 25);
    ui.mic_test = button(ui.page_root, "麦克风录播", JZ_UI_EVT_TEST_MIC, 91, 125, 284, 50, JADE, JADE_INK);
    ui.stop = button(ui.page_root, "结束录音", JZ_UI_EVT_STOP, 91, 125, 284, 50, CORAL, CORAL_INK);
    ui.tone_test = button(ui.page_root, "播放测试音", JZ_UI_EVT_TEST_TONE, 91, 184, 284, 50, JADE_SURFACE, JADE_TEXT);
    panel(ui.page_root, 91, 243, 284, 130, TRACK, LINE, 24);
    panel(ui.page_root, 110, 306, 246, 1, LINE, LINE, 0);
    build_slider(&ui.volume, "扬声器音量", JZ_UI_EVT_VOLUME_CHANGED, 248, 100, 1, "%");
    build_slider(&ui.mic_gain, "麦克风增益", JZ_UI_EVT_MIC_GAIN_CHANGED, 312, 30, 3, " dB");
    button(ui.page_root, "返回", JZ_UI_EVT_BACK, 163, 385, 140, 50, CONTROL, INK);
}

static void build_page(jz_ui_page_t page)
{
    ui.armed_button = NULL;
    ui.armed_slider = NULL;
    lv_obj_clean(ui.page_root);
    add_frame(ui.page_root);
    ui.connection = center_label(ui.page_root, "", &jz_font_ui, MUTED, 29, 230);

    switch (page) {
    case JZ_UI_PAGE_CHAT:
        build_chat();
        break;
    case JZ_UI_PAGE_SETTINGS:
        build_settings();
        break;
    default:
        build_home();
        break;
    }
    ui.page = page;
    ui.page_built = true;
}

static void render_connection(const jz_ui_state_t *state)
{
    char status[64];
    const char *link = state->connected ? "已连接" : "未连接";
    if (state->battery_percent >= 0 && state->battery_percent <= 100) {
        snprintf(status, sizeof(status), "%s  ·  %d%%", link, state->battery_percent);
    } else {
        snprintf(status, sizeof(status), "%s  ·  电量未知", link);
    }
    set_text(ui.connection, status);
    set_text_color(ui.connection, state->connected ? JADE_TEXT : MUTED);
}

static uint32_t utf8_codepoint(const char *text, size_t *size)
{
    const unsigned char *input = (const unsigned char *)text;
    uint32_t codepoint = input[0];
    *size = 1;
    if (codepoint < 0x80) {
        return codepoint;
    }

    unsigned length;
    uint32_t minimum;
    if (codepoint >= 0xC2 && codepoint <= 0xDF) {
        length = 2;
        minimum = 0x80;
        codepoint &= 0x1F;
    } else if (codepoint >= 0xE0 && codepoint <= 0xEF) {
        length = 3;
        minimum = 0x800;
        codepoint &= 0x0F;
    } else if (codepoint >= 0xF0 && codepoint <= 0xF4) {
        length = 4;
        minimum = 0x10000;
        codepoint &= 0x07;
    } else {
        return 0xFFFD;
    }

    for (unsigned i = 1; i < length; ++i) {
        if ((input[i] & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        ++*size;
        codepoint = (codepoint << 6) | (input[i] & 0x3F);
    }
    if (codepoint < minimum || codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        return 0xFFFD;
    }

    return codepoint;
}

static bool preview_fits(lv_obj_t *label, const char *text)
{
    const int32_t width = lv_obj_get_style_width(label, LV_PART_MAIN);
    const int32_t height = lv_obj_get_style_height(label, LV_PART_MAIN);
    const int32_t letter_space = lv_obj_get_style_text_letter_space(label, LV_PART_MAIN);
    const int32_t line_space = lv_obj_get_style_text_line_space(label, LV_PART_MAIN);
    lv_point_t extent;
    const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    lv_text_get_size(&extent, text, font, letter_space, line_space, width, LV_TEXT_FLAG_NONE);
    return extent.x <= width && extent.y <= height;
}

static size_t codepoint_boundary(const char *text, size_t byte)
{
    while (byte && ((unsigned char)text[byte] & 0xC0) == 0x80) {
        --byte;
    }
    return byte;
}

static void shorten_preview(lv_obj_t *label, char *text, size_t end)
{
    const char ellipsis[] = "…";
    size_t earliest = 0;
    size_t latest = end;
    // Fit the ellipsis before LVGL measures the label so it never edits the stored UTF-8.
    while (earliest < latest) {
        const size_t byte = earliest + (latest - earliest + 1) / 2;
        const size_t boundary = codepoint_boundary(text, byte);
        char saved[sizeof(ellipsis)];
        memcpy(saved, text + boundary, sizeof(saved));
        memcpy(text + boundary, ellipsis, sizeof(ellipsis));
        const bool fits = preview_fits(label, text);
        memcpy(text + boundary, saved, sizeof(saved));

        if (fits) {
            earliest = byte;
        } else {
            latest = byte - 1;
        }
    }
    memcpy(text + codepoint_boundary(text, earliest), ellipsis, sizeof(ellipsis));
}

static bool render_preview(lv_obj_t *object, const char *text, const char *empty)
{
    if (text == NULL || *text == '\0') {
        set_text(object, empty);
        return false;
    }

    char preview[PREVIEW_BYTES + sizeof("…")] = {0};
    const lv_font_t *font = lv_obj_get_style_text_font(object, LV_PART_MAIN);
    size_t offset = 0;
    bool missing_glyph = false;
    while (*text != '\0') {
        size_t size;
        const uint32_t codepoint = utf8_codepoint(text, &size);
        lv_font_glyph_dsc_t glyph;
        const char *display = text;
        size_t display_bytes = size;
        if (codepoint == '\n' || codepoint == '\r' || codepoint == '\t') {
            display = " ";
            display_bytes = 1;
        } else if (codepoint == 0xFFFD || !lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) ||
                   glyph.is_placeholder) {
            display = "□";
            display_bytes = sizeof("□") - 1;
            missing_glyph = true;
        }
        if (display_bytes > PREVIEW_BYTES - offset) {
            break;
        }
        memcpy(preview + offset, display, display_bytes);
        offset += display_bytes;
        text += size;
    }
    const bool truncated = *text != '\0' || !preview_fits(object, preview);
    if (truncated) {
        shorten_preview(object, preview, offset);
    }
    set_text(object, preview);
    return missing_glyph || truncated;
}

static const char *chat_status(const jz_ui_state_t *state)
{
    if (state->status && *state->status) {
        return state->status;
    }
    switch (state->phase) {
    case JZ_UI_PHASE_RECORDING:
        return "正在录音";
    case JZ_UI_PHASE_PROCESSING:
        return "正在翻译";
    case JZ_UI_PHASE_PLAYING:
        return "正在播报";
    default:
        if (!state->connected) {
            return "请在手机上连接挂件";
        }
        return state->automatic_source ? "点开始说话" : "请选择发言语言";
    }
}

static uint32_t status_color(jz_ui_phase_t phase)
{
    switch (phase) {
    case JZ_UI_PHASE_RECORDING:
        return CORAL;
    case JZ_UI_PHASE_PROCESSING:
        return GOLD;
    case JZ_UI_PHASE_PLAYING:
        return JADE_TEXT;
    default:
        return MUTED;
    }
}

static void finish_boot(void);

static void pairing_number_drawn(lv_event_t *event)
{
    (void)event;
    ui.pairing.number_drawn = true;
}

static bool build_pairing_page(void)
{
    lv_obj_t *root = lv_obj_create(ui.app_screen);
    if (!root) {
        return false;
    }
    ui.pairing.root = root;
    style_screen(root);
    lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    add_frame(root);
    center_label(root, "蓝牙配对", &jz_font_heading, INK, 71, 280);
    center_label(root, "请比对手机上的号码", &jz_font_ui, MUTED, 122, 316);
    panel(root, 89, 164, 288, 100, JADE_SURFACE, JADE_LINE, 25);
    ui.pairing.number = center_label(root, "", &jz_font_pairing, INK, 193, 272);
    lv_obj_set_style_text_letter_space(ui.pairing.number, 8, 0);
    lv_obj_add_event_cb(ui.pairing.number, pairing_number_drawn, LV_EVENT_DRAW_POST_END, NULL);
    ui.pairing.instruction = center_label(root, "", &jz_font_ui, MUTED, 283, 320);
    button(root, "拒绝", JZ_UI_EVT_PAIR_REJECT, 101, 329, 122, 62, CONTROL, INK);
    ui.pairing.accept = button(root, "确认", JZ_UI_EVT_PAIR_ACCEPT, 243, 329, 122, 62, JADE, JADE_INK).object;
    return true;
}

static void sync_pairing(const jz_ui_state_t *state)
{
    if (!state->pairing_pending && !ui.pairing.pending) {
        return;
    }
    if (state->pairing_pending && ui.pairing.root && state->pairing_number == ui.pairing.code &&
        state->pairing_token == ui.pairing.token) {
        return;
    }

    ui.armed_button = NULL;
    wait_for_touch_release();
    if (!state->pairing_pending) {
        if (ui.pairing.root) {
            lv_obj_delete(ui.pairing.root);
        }
        memset(&ui.pairing, 0, sizeof(ui.pairing));
        set_visible(ui.page_root, true);
        return;
    }

    if (ui.splash) {
        finish_boot();
    }
    ui.pairing.pending = true;
    ui.pairing.number_drawn = false;
    set_visible(ui.page_root, false);
    if (!ui.pairing.root && !build_pairing_page()) {
        return;
    }

    const bool valid = state->pairing_number <= PAIRING_NUMBER_MAX;
    ui.pairing.code = state->pairing_number;
    ui.pairing.token = state->pairing_token;
    if (valid) {
        snprintf(ui.pairing.digits, sizeof(ui.pairing.digits), "%06lu", (unsigned long)state->pairing_number);
    } else {
        memcpy(ui.pairing.digits, "------", sizeof(ui.pairing.digits));
    }
    lv_label_set_text_static(ui.pairing.number, ui.pairing.digits);
    lv_obj_invalidate(ui.pairing.number);
    set_text(ui.pairing.instruction, valid ? "号码相同才确认" : "配对号码无效");
    set_text_color(ui.pairing.instruction, valid ? MUTED : CORAL);
    set_enabled(ui.pairing.accept, valid);
}

void jz_ui_set_state(const jz_ui_state_t *state)
{
    if (state == NULL || ui.page_root == NULL) {
        return;
    }
    const jz_ui_page_t page = state->page == JZ_UI_PAGE_CHAT || state->page == JZ_UI_PAGE_SETTINGS
                                  ? state->page : JZ_UI_PAGE_HOME;
    const bool page_changed = !ui.page_built || ui.page != page;
    if (page_changed) {
        wait_for_touch_release();
        build_page(page);
    }
    render_connection(state);

    const jz_ui_lang_t language = (unsigned)state->language < JZ_UI_LANG_COUNT ? state->language : JZ_UI_LANG_EN;
    const bool recording = state->phase == JZ_UI_PHASE_RECORDING;
    const bool idle = !recording && state->phase != JZ_UI_PHASE_PROCESSING && state->phase != JZ_UI_PHASE_PLAYING;
    switch (ui.page) {
    case JZ_UI_PAGE_CHAT: {
        set_text(ui.title, languages[language].chat_title);
        render_preview(ui.status, chat_status(state), "");
        set_text_color(ui.status, status_color(state->phase));
        const bool original_missing = render_preview(ui.original, state->original, "—");
        const bool translated_missing = render_preview(ui.translated, state->translated, "—");
        set_visible(ui.full_text_hint, original_missing || translated_missing);
        set_text(ui.other.label, languages[language].speak);
        const bool direction_controls = state->supports_automatic_source;
        const bool automatic = direction_controls && state->automatic_source;
        set_text(ui.direction.label, automatic ? "手动" : "自动");
        if (page_changed || ui.direction_controls != direction_controls) {
            place(ui.back.object, 128, 396, direction_controls ? 66 : 99, 46);
            place(ui.replay.object, direction_controls ? 272 : 239, 396, direction_controls ? 66 : 99, 46);
            ui.direction_controls = direction_controls;
        }
        set_visible(ui.local.object, !automatic && !recording);
        set_visible(ui.other.object, !automatic && !recording);
        set_visible(ui.speak.object, automatic && !recording);
        set_visible(ui.direction.object, direction_controls);
        set_visible(ui.stop.object, recording);
        set_enabled(ui.local.object, idle);
        set_enabled(ui.other.object, idle);
        set_enabled(ui.speak.object, idle);
        set_enabled(ui.direction.object, idle);
        set_enabled(ui.replay.object, idle && state->can_replay);
        break;
    }
    case JZ_UI_PAGE_SETTINGS: {
        render_preview(ui.status, state->status, "可离线使用");
        set_text_color(ui.status, status_color(state->phase));
        set_visible(ui.mic_test.object, !recording);
        set_visible(ui.stop.object, recording);
        set_enabled(ui.mic_test.object, idle);
        set_enabled(ui.tone_test.object, idle);
        const bool sliders_enabled = idle && !state->pairing_pending;
        render_slider(&ui.volume, state->volume_percent, sliders_enabled);
        render_slider(&ui.mic_gain, state->mic_gain_db, sliders_enabled);
        break;
    }
    default:
        if (page_changed || ui.language != language) {
            for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
                const bool selected = i == (unsigned)language;
                lv_obj_t *mode = ui.mode[i].object;
                lv_obj_set_style_bg_color(mode, lv_color_hex(selected ? JADE_SURFACE : TRACK), 0);
                lv_obj_set_style_border_color(mode, lv_color_hex(selected ? JADE : TRACK), 0);
                set_text_color(mode, selected ? JADE_TEXT : INK);
            }
        }
        break;
    }
    ui.language = language;
    sync_pairing(state);
}

static void stop_splash_timer(void)
{
    if (ui.splash_timer) {
        lv_timer_delete(ui.splash_timer);
        ui.splash_timer = NULL;
    }
}

static void finish_boot(void)
{
    stop_splash_timer();
    wait_for_touch_release();
    lv_obj_t *splash = ui.splash;
    ui.splash = NULL;
    set_visible(ui.page_root, true);
    lv_obj_delete(splash);
}

static void boot_timer_finished(lv_timer_t *timer)
{
    (void)timer;
    finish_boot();
}

static void boot_skipped(lv_event_t *event)
{
    (void)event;
    finish_boot();
}

static void app_screen_deleted(lv_event_t *event)
{
    (void)event;
    stop_splash_timer();
    memset(&ui, 0, sizeof(ui));
}

static void scale_boot_mark(void *object, int32_t scale)
{
    lv_image_set_scale(object, (uint32_t)scale);
}

static void show_boot_mark(lv_timer_t *timer)
{
    lv_obj_clean(ui.splash);
    add_frame(ui.splash);
    lv_obj_t *mark = add_mark(ui.splash, 105, MARK_SIZE);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, mark);
    lv_anim_set_exec_cb(&animation, scale_boot_mark);
    lv_anim_set_values(&animation, LV_SCALE_NONE - 29, LV_SCALE_NONE);
    lv_anim_set_duration(&animation, 230);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
    lv_anim_start(&animation);
    lv_obj_fade_in(mark, 220, 0);
    lv_obj_t *title = center_label(ui.splash, "饺子游", &jz_font_heading, INK, 289, 230);
    lv_obj_fade_in(title, 200, 45);
    lv_obj_t *subtitle = center_label(ui.splash, "Dumpling Go", &jz_font_ui, MUTED, 331, 240);
    lv_obj_set_style_text_letter_space(subtitle, 1, 0);
    lv_obj_fade_in(subtitle, 200, 95);
    lv_timer_set_cb(timer, boot_timer_finished);
    lv_timer_set_period(timer, MARK_DISPLAY_MS);
    lv_timer_reset(timer);
}

static void show_producer(void)
{
    add_frame(ui.splash);
    lv_obj_t *emblem = lv_image_create(ui.splash);
    lv_image_set_src(emblem, &jz_producer_image);
    lv_obj_align(emblem, LV_ALIGN_TOP_MID, 0, 120);
    lv_obj_fade_in(emblem, 230, 0);
    lv_obj_t *producer = center_label(ui.splash, "ALVIN EDGE CLOUD", &jz_font_heading, INK, 216, 366);
    lv_obj_set_style_text_letter_space(producer, 2, 0);
    lv_obj_fade_in(producer, 230, 0);
    lv_obj_t *credit = center_label(ui.splash, "出品", &jz_font_ui, MUTED, 266, 188);
    lv_obj_fade_in(credit, 200, 60);
    lv_obj_t *copyright = center_label(ui.splash, "Copyright © 2026 ALVIN EDGE CLOUD.",
                                       &jz_font_ui, MUTED, 311, 342);
    lv_obj_fade_in(copyright, 200, 90);
    lv_obj_t *rights = center_label(ui.splash, "All Rights Reserved.", &jz_font_ui, MUTED, 336, 264);
    lv_obj_fade_in(rights, 200, 90);
}

bool jz_ui_init(jz_ui_event_cb_t cb, void *ctx)
{
    if (lv_display_get_default() == NULL) {
        return false;
    }
    if (ui.app_screen) {
        ui.on_event = cb;
        ui.event_context = ctx;
        return true;
    }

    lv_obj_t *screen = lv_obj_create(NULL);
    if (!screen) {
        return false;
    }
    lv_obj_t *page_root = lv_obj_create(screen);
    if (!page_root || !lv_obj_add_event_cb(screen, app_screen_deleted, LV_EVENT_DELETE, NULL)) {
        lv_obj_delete(screen);
        return false;
    }

    ui.app_screen = screen;
    ui.page_root = page_root;
    ui.on_event = cb;
    ui.event_context = ctx;
    style_screen(screen);
    style_screen(page_root);
    lv_obj_set_size(page_root, LV_PCT(100), LV_PCT(100));
    const jz_ui_state_t initial = {.battery_percent = -1};
    jz_ui_set_state(&initial);

    ui.splash = lv_obj_create(ui.app_screen);
    if (ui.splash) {
        style_screen(ui.splash);
        lv_obj_set_size(ui.splash, LV_PCT(100), LV_PCT(100));
        lv_obj_add_flag(ui.splash, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ui.splash, boot_skipped, LV_EVENT_SHORT_CLICKED, NULL);
        set_visible(ui.page_root, false);
        show_producer();
        ui.splash_timer = lv_timer_create(show_boot_mark, PRODUCER_DISPLAY_MS, NULL);
        if (!ui.splash_timer) {
            finish_boot();
        }
    }
    lv_screen_load(ui.app_screen);
    return ui.app_screen != NULL;
}
