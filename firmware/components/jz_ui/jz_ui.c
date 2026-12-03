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
    PRODUCER_DISPLAY_MS = 650,
    MARK_DISPLAY_MS = 990,
    PAIRING_NUMBER_MAX = 999999,
    TUNER_START_ANGLE = 135,
    TUNER_SWEEP = 270,
    TUNER_RADIUS = 146,
    TUNER_STROKE = 29,
    TUNER_TOUCH_PAD = 24,
    TUNER_DRAG_PAD = 34,
    TUNER_RELEASE_PAD = 43,
    TUNER_END_SLOP = 12,
    TUNER_RELEASE_ANGLE_DELTA = 22,
    SETTINGS_NAV = 0x100,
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
    const char *language_code;
    const char *chat_title;
    const char *speak;
    jz_ui_event_t select_event;
} language_ui_t;

static const language_ui_t languages[JZ_UI_LANG_COUNT] = {
    [JZ_UI_LANG_EN] = {"中英", "EN", "中英对话", "说英语", JZ_UI_EVT_SELECT_EN},
    [JZ_UI_LANG_JA] = {"中日", "JA", "中日对话", "说日语", JZ_UI_EVT_SELECT_JA},
    [JZ_UI_LANG_KO] = {"中韩", "KO", "中韩对话", "说韩语", JZ_UI_EVT_SELECT_KO},
};

typedef struct {
    lv_obj_t *object;
    lv_obj_t *label;
} button_t;

typedef enum {
    SETTINGS_LIST,
    SETTINGS_VOLUME,
    SETTINGS_MIC_GAIN,
    SETTINGS_ABOUT,
} settings_page_t;

typedef struct {
    const char *title;
    const char *unit;
    jz_ui_event_t event;
    uint8_t step;
    uint8_t maximum;
} tuner_config_t;

static const tuner_config_t tuner_config[] = {
    [SETTINGS_VOLUME] = {"扬声器音量", "%", JZ_UI_EVT_VOLUME_CHANGED, 1, 100},
    [SETTINGS_MIC_GAIN] = {"麦克风增益", " dB", JZ_UI_EVT_MIC_GAIN_CHANGED, 3, 30},
};

static void show_settings(settings_page_t page);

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
    struct {
        lv_obj_t *list;
        lv_obj_t *tuner;
        lv_obj_t *about;
        lv_obj_t *volume_value;
        lv_obj_t *mic_gain_value;
        lv_obj_t *tuner_title;
        lv_obj_t *tuner_value;
        lv_obj_t *tuner_unit;
        lv_obj_t *tuner_max;
        lv_obj_t *arc;
        lv_obj_t *touch;
        button_t volume_entry;
        button_t mic_gain_entry;
        settings_page_t page;
        uint8_t volume;
        uint8_t mic_gain;
        int last_angle;
        bool editing;
        bool enabled;
    } settings;
    lv_obj_t *connection;
    lv_obj_t *title;
    lv_obj_t *status;
    lv_obj_t *original;
    lv_obj_t *translated;
    lv_obj_t *full_text_hint;
    button_t mode[JZ_UI_LANG_COUNT];
    lv_obj_t *mode_code[JZ_UI_LANG_COUNT];
    lv_obj_t *mode_mark[JZ_UI_LANG_COUNT];
    button_t local;
    button_t other;
    button_t speak;
    button_t direction;
    button_t back;
    button_t stop;
    button_t replay;
    button_t mic_test;
    button_t tone_test;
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

static bool button_on_active_page(lv_obj_t *object)
{
    const lv_obj_t *page = ui.pairing.pending ? ui.pairing.root : ui.page_root;
    for (lv_obj_t *parent = lv_obj_get_parent(object); parent; parent = lv_obj_get_parent(parent)) {
        if (lv_obj_has_flag(parent, LV_OBJ_FLAG_HIDDEN)) {
            return false;
        }
        if (parent == page) {
            return true;
        }
    }
    return false;
}

static void notify_activity(void)
{
    if (ui.on_event) {
        ui.on_event(JZ_UI_EVT_ACTIVITY, 0, ui.event_context);
    }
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

    const bool available = !ui.splash && button_on_active_page(object) &&
                           (object != ui.pairing.accept || ui.pairing.number_drawn) &&
                           !lv_obj_has_state(object, LV_STATE_DISABLED) &&
                           !lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN);
    if (code == LV_EVENT_PRESSED) {
        ui.armed_button = available && inside_button(object, lv_event_get_indev(event)) ? object : NULL;
        return;
    }

    const bool armed = ui.armed_button == object;
    ui.armed_button = NULL;
    if (armed && available && inside_button(object, lv_event_get_indev(event))) {
        const uintptr_t action = (uintptr_t)lv_event_get_user_data(event);
        if (action >= SETTINGS_NAV && action <= SETTINGS_NAV + SETTINGS_ABOUT) {
            show_settings((settings_page_t)(action - SETTINGS_NAV));
            notify_activity();
        } else if (ui.on_event) {
            ui.on_event((jz_ui_event_t)action, 0, ui.event_context);
        }
    }
}

static button_t button(lv_obj_t *parent, const char *text, unsigned action, int x, int y,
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
    center_label(ui.page_root, "语音翻译", &jz_font_body, INK, 88, 244);
    for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
        ui.mode[i] = button(ui.page_root, languages[i].mode, languages[i].select_event,
                            68 + i * 114, 152, 102, 116, SURFACE, INK);
        lv_obj_t *tile = ui.mode[i].object;
        lv_obj_set_style_radius(tile, 24, LV_PART_MAIN);
        lv_obj_set_style_text_font(ui.mode[i].label, &jz_font_heading, LV_PART_MAIN);
        lv_obj_align(ui.mode[i].label, LV_ALIGN_TOP_MID, 0, 31);
        ui.mode_code[i] = label(tile, languages[i].language_code, &jz_font_ui, MUTED, LV_TEXT_ALIGN_CENTER, 10, 76, 82);
        lv_obj_set_style_text_letter_space(ui.mode_code[i], 2, LV_PART_MAIN);
        ui.mode_mark[i] = panel(tile, 38, 15, 26, 4, JADE, JADE, LV_RADIUS_CIRCLE);
    }
    button(ui.page_root, "开始对话", JZ_UI_EVT_START, 113, 319, 240, 63, JADE, JADE_INK);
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

static lv_obj_t *settings_container(lv_obj_t *parent, int x, int y, int width, int height)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    place(object, x, y, width, height);
    return object;
}

static button_t settings_row(lv_obj_t *parent, const char *title, unsigned action, int y)
{
    button_t row = button(parent, title, action, 4, y, 286, 56, SURFACE, INK);
    lv_obj_set_style_radius(row.object, 18, LV_PART_MAIN);
    lv_obj_set_style_text_font(row.label, &jz_font_body, LV_PART_MAIN);
    lv_obj_align(row.label, LV_ALIGN_LEFT_MID, 16, 0);
    return row;
}

static lv_obj_t *settings_accessory(button_t row, const char *text, uint32_t color)
{
    lv_obj_t *accessory = lv_label_create(row.object);
    lv_obj_set_style_text_font(accessory, &jz_font_ui, LV_PART_MAIN);
    lv_obj_set_style_text_color(accessory, lv_color_hex(color), LV_PART_MAIN);
    lv_label_set_text(accessory, text);
    lv_obj_align(accessory, LV_ALIGN_RIGHT_MID, -15, 0);
    return accessory;
}

static void on_settings_scroll_begin(lv_event_t *event)
{
    lv_indev_t *input = lv_indev_active();
    // LVGL also announces the release animation as a scroll begin.
    if (input && lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED && !ui.splash &&
        button_on_active_page(lv_event_get_current_target_obj(event))) {
        notify_activity();
    }
}

static void build_settings_list(void)
{
    lv_obj_t *list = ui.settings.list = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    center_label(list, "设备设置", &jz_font_body, INK, 62, 268);
    ui.status = center_label(list, "", &jz_font_ui, MUTED, 94, 318);
    lv_obj_set_height(ui.status, 26);

    lv_obj_t *scroll = settings_container(list, 82, 124, 302, 260);
    lv_obj_add_flag(scroll, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(scroll, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_bg_color(scroll, lv_color_hex(JADE_LINE), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(scroll, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_width(scroll, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(scroll, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(scroll, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    lv_obj_add_event_cb(scroll, on_settings_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);

    ui.settings.volume_entry = settings_row(scroll, tuner_config[SETTINGS_VOLUME].title, SETTINGS_NAV + SETTINGS_VOLUME, 0);
    ui.settings.volume_value = settings_accessory(ui.settings.volume_entry, "", JADE_TEXT);
    ui.settings.mic_gain_entry = settings_row(scroll, tuner_config[SETTINGS_MIC_GAIN].title, SETTINGS_NAV + SETTINGS_MIC_GAIN, 65);
    ui.settings.mic_gain_value = settings_accessory(ui.settings.mic_gain_entry, "", JADE_TEXT);
    ui.mic_test = settings_row(scroll, "麦克风录播", JZ_UI_EVT_TEST_MIC, 130);
    ui.stop = settings_row(scroll, "结束录音", JZ_UI_EVT_STOP, 130);
    ui.tone_test = settings_row(scroll, "播放测试音", JZ_UI_EVT_TEST_TONE, 195);
    settings_accessory(settings_row(scroll, "关于", SETTINGS_NAV + SETTINGS_ABOUT, 260), ">", MUTED);
    button(list, "返回", JZ_UI_EVT_BACK, 163, 395, 140, 48, CONTROL, INK);
}

static bool tuner_is_open(void)
{
    return ui.settings.page == SETTINGS_VOLUME || ui.settings.page == SETTINGS_MIC_GAIN;
}

static const tuner_config_t *current_tuner(void)
{
    return &tuner_config[ui.settings.page];
}

static uint8_t saved_tuner_position(void)
{
    const unsigned value = ui.settings.page == SETTINGS_VOLUME ? ui.settings.volume : ui.settings.mic_gain;
    return (uint8_t)(value / current_tuner()->step);
}

static void show_tuner_position(uint8_t position)
{
    const tuner_config_t *config = current_tuner();
    lv_arc_set_value(ui.settings.arc, position);
    char value[sizeof("65025")];
    snprintf(value, sizeof(value), "%u", (unsigned)position * config->step);
    set_text(ui.settings.tuner_value, value);
}

static bool tuner_angle(lv_event_t *event, int radial_pad, int *angle)
{
    lv_indev_t *input = lv_event_get_indev(event);
    if (!input || lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) {
        return false;
    }
    lv_point_t point;
    lv_indev_get_point(input, &point);
    lv_area_t area;
    lv_obj_get_coords(ui.settings.touch, &area);
    const int x = point.x - (area.x1 + lv_area_get_width(&area) / 2);
    const int y = point.y - (area.y1 + lv_area_get_height(&area) / 2);
    const int radius_squared = x * x + y * y;
    const int inside = TUNER_RADIUS - TUNER_STROKE - radial_pad;
    const int outside = TUNER_RADIUS + radial_pad;
    if (radius_squared < inside * inside || radius_squared > outside * outside) {
        return false;
    }

    const int relative = (lv_atan2(y, x) + 360 - TUNER_START_ANGLE) % 360;
    if (relative > TUNER_SWEEP + TUNER_END_SLOP && relative < 360 - TUNER_END_SLOP) {
        return false;
    }
    *angle = relative >= 360 - TUNER_END_SLOP ? 0 : LV_MIN(relative, TUNER_SWEEP);
    return true;
}

static bool preview_tuner_point(lv_event_t *event, bool first)
{
    int angle;
    if (!tuner_angle(event, first ? TUNER_TOUCH_PAD : TUNER_DRAG_PAD, &angle) ||
        (!first && LV_ABS(angle - ui.settings.last_angle) > 180)) {
        return false;
    }

    ui.settings.last_angle = angle;
    const tuner_config_t *config = current_tuner();
    const int steps = config->maximum / config->step;
    show_tuner_position((uint8_t)((angle * steps + TUNER_SWEEP / 2) / TUNER_SWEEP));
    return true;
}

static void on_tuner_event(lv_event_t *event)
{
    if (!tuner_is_open()) {
        return;
    }
    const lv_event_code_t code = lv_event_get_code(event);
    const bool available = ui.settings.enabled && !ui.pairing.pending && !ui.splash;
    if (code == LV_EVENT_PRESSED) {
        ui.settings.editing = available && preview_tuner_point(event, true);
        if (ui.settings.editing) {
            notify_activity();
        }
    } else if (code == LV_EVENT_PRESSING) {
        if (ui.settings.editing && available) {
            preview_tuner_point(event, false);
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        int release_angle;
        const bool changed = ui.settings.editing && available && code == LV_EVENT_RELEASED &&
                             tuner_angle(event, TUNER_RELEASE_PAD, &release_angle) &&
                             LV_ABS(release_angle - ui.settings.last_angle) <= TUNER_RELEASE_ANGLE_DELTA;
        ui.settings.editing = false;
        // The touch driver reports its last sample at lift. Keep the last valid preview.
        const uint8_t position = (uint8_t)lv_arc_get_value(ui.settings.arc);
        if (changed && position != saved_tuner_position() && ui.on_event) {
            const tuner_config_t *config = current_tuner();
            ui.on_event(config->event, (uint8_t)(position * config->step), ui.event_context);
        } else {
            show_tuner_position(saved_tuner_position());
        }
    }
}

static void build_settings_tuner(void)
{
    lv_obj_t *tuner = ui.settings.tuner = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    const int center_y = 238;
    const int padded_radius = TUNER_RADIUS + TUNER_TOUCH_PAD;
    lv_obj_t *arc = ui.settings.arc = lv_arc_create(tuner);
    lv_obj_remove_style_all(arc);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    place(arc, DISPLAY_SIZE / 2 - TUNER_RADIUS, center_y - TUNER_RADIUS, 2 * TUNER_RADIUS, 2 * TUNER_RADIUS);
    lv_arc_set_bg_angles(arc, TUNER_START_ANGLE, TUNER_START_ANGLE + TUNER_SWEEP - 360);
    lv_obj_set_style_arc_width(arc, TUNER_STROKE, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, TUNER_STROKE, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(CONTROL), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(JADE), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(JADE_LINE), LV_PART_INDICATOR | LV_STATE_DISABLED);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(arc, lv_color_hex(JADE_TEXT), LV_PART_KNOB);
    lv_obj_set_style_bg_color(arc, lv_color_hex(MUTED), LV_PART_KNOB | LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(arc, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(arc, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(arc, 3, LV_PART_KNOB);

    ui.settings.tuner_title = center_label(tuner, "", &jz_font_body, INK, 156, 200);
    ui.settings.tuner_value = center_label(tuner, "", &jz_font_pairing, INK, 206, 170);
    ui.settings.tuner_unit = center_label(tuner, "", &jz_font_ui, JADE_TEXT, 269, 120);
    label(tuner, "0", &jz_font_ui, MUTED, LV_TEXT_ALIGN_CENTER, 106, 352, 62);
    ui.settings.tuner_max = label(tuner, "", &jz_font_ui, MUTED, LV_TEXT_ALIGN_CENTER, 298, 352, 62);

    lv_obj_t *touch = ui.settings.touch = settings_container(tuner, DISPLAY_SIZE / 2 - padded_radius,
        center_y - padded_radius, 2 * padded_radius + 1, 2 * padded_radius + 1);
    lv_obj_add_flag(touch, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESS_LOST, NULL);
    button(tuner, "返回", SETTINGS_NAV + SETTINGS_LIST, 163, 395, 140, 48, CONTROL, INK);
}

static void build_settings_about(void)
{
    lv_obj_t *about = ui.settings.about = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    center_label(about, "关于", &jz_font_body, MUTED, 72, 160);
    center_label(about, "饺子游", &jz_font_heading, INK, 114, 220);
    lv_obj_t *name = center_label(about, "Dumpling Go", &jz_font_ui, JADE_TEXT, 155, 240);
    lv_obj_set_style_text_letter_space(name, 1, LV_PART_MAIN);
    panel(about, 133, 193, 200, 1, LINE, LINE, 0);
    lv_obj_t *producer = center_label(about, "ALVIN EDGE CLOUD", &jz_font_ui, INK, 211, 292);
    lv_obj_set_style_text_letter_space(producer, 2, LV_PART_MAIN);
    center_label(about, "出品", &jz_font_ui, MUTED, 240, 120);
    center_label(about, "开源协议 Apache-2.0", &jz_font_body, JADE_TEXT, 278, 290);
    center_label(about, "Copyright © 2026 ALVIN EDGE CLOUD.\nAll Rights Reserved.",
                 &jz_font_ui, MUTED, 321, 342);
    button(about, "返回", SETTINGS_NAV + SETTINGS_LIST, 163, 395, 140, 48, CONTROL, INK);
}

static void show_settings(settings_page_t page)
{
    ui.armed_button = NULL;
    ui.settings.editing = false;
    wait_for_touch_release();
    ui.settings.page = page;
    set_visible(ui.settings.list, page == SETTINGS_LIST);
    set_visible(ui.settings.tuner, tuner_is_open());
    set_visible(ui.settings.about, page == SETTINGS_ABOUT);
    if (tuner_is_open()) {
        const tuner_config_t *config = current_tuner();
        lv_arc_set_range(ui.settings.arc, 0, config->maximum / config->step);
        set_text(ui.settings.tuner_title, config->title);
        set_text(ui.settings.tuner_unit, config->unit + (config->unit[0] == ' '));
        char maximum[4];
        snprintf(maximum, sizeof(maximum), "%u", (unsigned)config->maximum);
        set_text(ui.settings.tuner_max, maximum);
        show_tuner_position(saved_tuner_position());
    }
}

static void build_settings(void)
{
    memset(&ui.settings, 0, sizeof(ui.settings));
    build_settings_list();
    build_settings_tuner();
    build_settings_about();
    show_settings(SETTINGS_LIST);
}

static void build_page(jz_ui_page_t page)
{
    ui.armed_button = NULL;
    ui.settings.editing = false;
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
        ui.settings.volume = LV_MIN(state->volume_percent, 100);
        ui.settings.mic_gain = (uint8_t)(LV_MIN((state->mic_gain_db + 1) / 3, 10) * 3);
        char value[12];
        snprintf(value, sizeof(value), "%u%%  >", (unsigned)ui.settings.volume);
        set_text(ui.settings.volume_value, value);
        snprintf(value, sizeof(value), "%u dB  >", (unsigned)ui.settings.mic_gain);
        set_text(ui.settings.mic_gain_value, value);

        ui.settings.enabled = idle && !state->pairing_pending;
        if (!ui.settings.enabled && ui.settings.editing) {
            ui.settings.editing = false;
            wait_for_touch_release();
        }
        set_enabled(ui.settings.volume_entry.object, ui.settings.enabled);
        set_enabled(ui.settings.mic_gain_entry.object, ui.settings.enabled);
        set_enabled(ui.settings.arc, ui.settings.enabled);
        set_enabled(ui.settings.touch, ui.settings.enabled);
        if (tuner_is_open() && !ui.settings.editing) {
            show_tuner_position(saved_tuner_position());
        }
        break;
    }
    default:
        if (page_changed || ui.language != language) {
            for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
                const bool selected = i == (unsigned)language;
                lv_obj_t *mode = ui.mode[i].object;
                lv_obj_set_style_bg_color(mode, lv_color_hex(selected ? JADE_SURFACE : SURFACE), 0);
                lv_obj_set_style_border_color(mode, lv_color_hex(selected ? JADE : LINE), 0);
                set_text_color(mode, selected ? JADE_TEXT : INK);
                set_text_color(ui.mode_code[i], selected ? JADE_TEXT : MUTED);
                set_visible(ui.mode_mark[i], selected);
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

static void swing_boot_mark(void *object, int32_t progress)
{
    static const int32_t angles[] = { -80, 40, -20, 0 };
    const int32_t segment = LV_MIN(progress / 100, 2);
    const int32_t elapsed = progress - segment * 100;
    const int32_t eased = elapsed * elapsed * (300 - 2 * elapsed) / 10000;
    const int32_t angle = angles[segment] + (angles[segment + 1] - angles[segment]) * eased / 100;
    lv_image_set_rotation(object, angle);
}

static void show_boot_mark(lv_timer_t *timer)
{
    lv_obj_clean(ui.splash);
    add_frame(ui.splash);
    lv_obj_t *mark = add_mark(ui.splash, 105, MARK_SIZE);
    lv_image_set_pivot(mark, MARK_SIZE / 2, 32);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, mark);
    lv_anim_set_exec_cb(&animation, scale_boot_mark);
    lv_anim_set_values(&animation, LV_SCALE_NONE - 29, LV_SCALE_NONE);
    lv_anim_set_duration(&animation, 260);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
    lv_anim_start(&animation);
    lv_anim_set_exec_cb(&animation, swing_boot_mark);
    lv_anim_set_values(&animation, 0, 300);
    lv_anim_set_duration(&animation, 660);
    lv_anim_set_path_cb(&animation, lv_anim_path_linear);
    lv_anim_start(&animation);
    lv_obj_fade_in(mark, 240, 0);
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
