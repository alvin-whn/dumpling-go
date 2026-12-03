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
    PREVIEW_BYTES = 512,
    BOOT_DISPLAY_MS = 2080,
    BOOT_FRAME_MS = 32,
    BOOT_CENTER_Y = 186,
    BOOT_DOCK_Y = 64,
    BOOT_SEAL_SIZE = 188,
    BOOT_DOCK_SIZE = 64,
    BOOT_TRACE_COUNT = 2,
    PAIRING_NUMBER_MAX = 999999,
    TUNER_START_ANGLE = 118,
    TUNER_SWEEP = 304,
    TUNER_RADIUS = 218,
    TUNER_STROKE = 29,
    TUNER_TOUCH_PAD = 24,
    TUNER_DRAG_PAD = 34,
    TUNER_END_SLOP = 12,
    SETTINGS_NAV = 0x100,
    HOME_PICK = 0x180,
    HOME_DISMISS,
    ABOUT_MARK,
    SETTINGS_DELAY = 0x200,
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
    IVORY = 0xF2E5C8,
    IVORY_INK = 0x2E352E,
    GRAPHITE = 0x222C28,
    HOME_EDGE = 0x4B5850,
    HUD_FILL = 0x1A2D3A,
    RETURN_FILL = 0xD4E8FF,
    RETURN_INK = 0x0D3D77,
};

extern const uint8_t jz_mark_data[] asm("_binary_jz_mark_rgb565_start");
extern const uint8_t jz_boot_mark_data[] asm("_binary_jz_boot_mark_rgb565a8_start");
extern const uint8_t jz_publisher_banner_data[] asm("_binary_jz_publisher_banner_rgb565_start");
extern const uint8_t jz_dedication_scene_data[] asm("_binary_jz_dedication_scene_rgb565_start");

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

static const lv_image_dsc_t jz_boot_mark_image = {
    .header = {
        .magic = LV_IMAGE_HEADER_MAGIC,
        .cf = LV_COLOR_FORMAT_RGB565A8,
        .w = MARK_SIZE,
        .h = MARK_SIZE,
        .stride = MARK_SIZE * 2,
    },
    .data_size = MARK_SIZE * MARK_SIZE * 3,
    .data = jz_boot_mark_data,
};

static const lv_image_dsc_t jz_publisher_banner = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
               .w = 219, .h = 38, .stride = 438},
    .data_size = 219 * 38 * 2,
    .data = jz_publisher_banner_data,
};

static const lv_image_dsc_t jz_dedication_scene = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
               .w = 326, .h = 138, .stride = 652},
    .data_size = 326 * 138 * 2,
    .data = jz_dedication_scene_data,
};

typedef struct {
    const char *name;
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

typedef enum {
    SETTINGS_LIST,
    SETTINGS_VOLUME,
    SETTINGS_MIC_GAIN,
    SETTINGS_BRIGHTNESS,
    SETTINGS_TIMEOUT,
    SETTINGS_RECORD,
    SETTINGS_TONE,
    SETTINGS_TIME,
    SETTINGS_ABOUT,
    SETTINGS_DEDICATION,
    SETTINGS_COUNT,
} settings_page_t;

typedef struct {
    const char *title;
    const char *unit;
    jz_ui_event_t event;
    uint8_t step;
    uint8_t minimum;
    uint8_t maximum;
    uint32_t accent;
} tuner_config_t;

static const tuner_config_t tuner_config[] = {
    [SETTINGS_VOLUME] = {"扬声器音量", "%", JZ_UI_EVT_VOLUME_CHANGED, 1, 0, 100, 0x78AAFF},
    [SETTINGS_MIC_GAIN] = {"麦克风增益", " dB", JZ_UI_EVT_MIC_GAIN_CHANGED, 3, 0, 30, 0x62DAC2},
    [SETTINGS_BRIGHTNESS] = {"屏幕亮度", "%", JZ_UI_EVT_BRIGHTNESS_CHANGED, 1, 10, 100, 0xF7CD65},
};

static void show_settings(settings_page_t page);
static void show_language_picker(bool selecting);
static lv_obj_t *settings_container(lv_obj_t *parent, int x, int y, int width, int height);

static const uint8_t timeout_choices[] = {15, 30, 60, 120};

static struct {
    jz_ui_event_cb_t on_event;
    void *event_context;
    lv_obj_t *app_screen;
    lv_obj_t *page_root;
    lv_obj_t *wake_shield;
    lv_obj_t *splash;
    lv_timer_t *splash_timer;
    struct {
        lv_obj_t *veil;
        lv_obj_t *halo;
        lv_obj_t *bezel;
        lv_obj_t *trace[BOOT_TRACE_COUNT];
        lv_obj_t *mark;
        lv_obj_t *title;
        lv_obj_t *subtitle;
        uint32_t started;
    } boot;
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
        button_t link;
        lv_obj_t *battery;
        lv_obj_t *battery_fill;
        lv_obj_t *battery_text;
        lv_obj_t *lightning;
        lv_obj_t *flow;
        int8_t percent;
        bool charging;
    } hud;
    struct {
        lv_obj_t *root;
        lv_obj_t *mark;
        lv_obj_t *chooser;
        lv_obj_t *chinese;
        lv_obj_t *clock;
        button_t foreign;
        button_t choices[JZ_UI_LANG_COUNT];
    } home;
    struct {
        lv_obj_t *views[SETTINGS_COUNT];
        lv_obj_t *tuner;
        lv_obj_t *tuner_title;
        lv_obj_t *tuner_value;
        lv_obj_t *tuner_unit;
        lv_obj_t *tuner_min;
        lv_obj_t *tuner_max;
        lv_obj_t *arc;
        lv_obj_t *touch;
        button_t timeout_opener;
        button_t timeout_options[sizeof(timeout_choices)];
        button_t record;
        button_t stop_record;
        button_t tone;
        button_t stop_tone;
        button_t sync;
        lv_obj_t *record_detail;
        lv_obj_t *tone_detail;
        lv_obj_t *clock_value;
        lv_obj_t *clock_date;
        lv_obj_t *clock_status;
        settings_page_t page;
        uint8_t volume;
        uint8_t mic_gain;
        uint8_t brightness;
        uint32_t about_at;
        uint8_t about_taps;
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
    button_t local;
    button_t other;
    button_t speak;
    button_t direction;
    button_t back;
    button_t stop;
    button_t replay;
    jz_ui_page_t page;
    jz_ui_lang_t language;
    bool page_built;
    bool direction_controls;
    bool screen_off;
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

    const bool available = !ui.splash && !ui.screen_off && button_on_active_page(object) &&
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
        if (action >= SETTINGS_NAV && action < SETTINGS_NAV + SETTINGS_COUNT) {
            if ((ui.settings.page == SETTINGS_RECORD || ui.settings.page == SETTINGS_TONE) &&
                action == SETTINGS_NAV + SETTINGS_LIST && ui.on_event) {
                ui.on_event(JZ_UI_EVT_CANCEL_TEST, 0, ui.event_context);
            }
            show_settings((settings_page_t)(action - SETTINGS_NAV));
            notify_activity();
        } else if (action == HOME_PICK || action == HOME_DISMISS) {
            show_language_picker(action == HOME_PICK);
            notify_activity();
        } else if (action == ABOUT_MARK) {
            ui.settings.about_taps = lv_tick_elaps(ui.settings.about_at) <= 1200
                                         ? ui.settings.about_taps + 1 : 1;
            ui.settings.about_at = lv_tick_get();
            if (ui.settings.about_taps == 3) {
                show_settings(SETTINGS_DEDICATION);
            }
            notify_activity();
        } else if (action >= SETTINGS_DELAY && action <= SETTINGS_DELAY + 120 && ui.on_event) {
            ui.on_event(JZ_UI_EVT_TIMEOUT_CHANGED, (uint8_t)(action - SETTINGS_DELAY), ui.event_context);
        } else if (ui.on_event) {
            ui.on_event((jz_ui_event_t)action, 0, ui.event_context);
            if (ui.page == JZ_UI_PAGE_HOME && action <= JZ_UI_EVT_SELECT_KO) {
                show_language_picker(false);
            }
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

typedef enum { ICON_VOLUME, ICON_MIC, ICON_RECORD, ICON_TONE, ICON_SUN, ICON_TIME } icon_t;

static void stroke(lv_obj_t *parent, const lv_point_precise_t *points, uint32_t count, uint32_t color)
{
    lv_obj_t *line = lv_line_create(parent);
    lv_line_set_points(line, points, count);
    lv_obj_set_style_line_width(line, 3, 0);
    lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_pos(line, 0, 0);
}

static void empty_shape(lv_obj_t *parent, int x, int y, int width, int height, int radius, uint32_t color)
{
    lv_obj_t *shape = panel(parent, x, y, width, height, 0, color, radius);
    lv_obj_set_style_bg_opa(shape, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(shape, 3, 0);
}

static void draw_icon(lv_obj_t *parent, icon_t type, int x, int y, uint32_t color)
{
    static const lv_point_precise_t loudspeaker[] = {{3, 12}, {9, 12}, {16, 6}, {16, 28}, {9, 22}, {3, 22}, {3, 12}};
    static const lv_point_precise_t waves[][4] = {
        {{22, 11}, {25, 14}, {25, 20}, {22, 23}},
        {{27, 7}, {32, 13}, {32, 21}, {27, 27}},
    };
    static const lv_point_precise_t microphone[] = {{7, 14},{7, 21},{11, 26},{17, 28},{23, 26},{27, 21},{27, 14}};
    static const lv_point_precise_t stand[] = {{17, 28}, {17, 33}};
    static const lv_point_precise_t hands[] = {{17, 8}, {17, 17}, {23, 20}};
    static const lv_point_precise_t rays[][2] = {
        {{17, 1}, {17, 5}}, {{28, 6}, {25, 9}}, {{33, 17}, {29, 17}}, {{28, 28}, {25, 25}},
        {{17, 33}, {17, 29}}, {{6, 28}, {9, 25}}, {{1, 17}, {5, 17}}, {{6, 6}, {9, 9}},
    };
    lv_obj_t *icon = settings_container(parent, x, y, 35, 35);
    switch (type) {
    case ICON_VOLUME:
        stroke(icon, loudspeaker, 7, color);
        for (unsigned i = 0; i < 2; ++i) stroke(icon, waves[i], 4, color);
        break;
    case ICON_MIC:
        empty_shape(icon, 12, 2, 11, 21, 6, color);
        stroke(icon, microphone, 7, color);
        stroke(icon, stand, 2, color);
        break;
    case ICON_RECORD: {
        static const int height[] = {12, 23, 33, 20, 11};
        for (unsigned i = 0; i < sizeof(height) / sizeof(height[0]); ++i) {
            panel(icon, 2 + (int)i * 7, (35 - height[i]) / 2, 3, height[i], color, color, 2);
        }
        break;
    }
    case ICON_TONE:
        empty_shape(icon, 5, 1, 25, 33, 5, color);
        empty_shape(icon, 11, 14, 13, 13, 7, color);
        panel(icon, 16, 7, 3, 3, color, color, 2);
        break;
    case ICON_SUN:
        empty_shape(icon, 10, 10, 15, 15, 8, color);
        for (unsigned i = 0; i < sizeof(rays) / sizeof(rays[0]); ++i) stroke(icon, rays[i], 2, color);
        break;
    case ICON_TIME:
        empty_shape(icon, 1, 1, 33, 33, 17, color);
        stroke(icon, hands, 3, color);
        break;
    }
}

static void symbol(lv_obj_t *parent, const char *text, int x, int y, uint32_t color)
{
    lv_obj_t *object = lv_label_create(parent);
    lv_obj_set_style_text_font(object, LV_FONT_DEFAULT, 0);
    lv_obj_set_style_text_color(object, lv_color_hex(color), 0);
    lv_label_set_text(object, text);
    lv_obj_set_pos(object, x, y);
}

static void tilt_badge(lv_obj_t *object, int degrees)
{
    lv_obj_set_style_transform_pivot_x(object, 46, 0);
    lv_obj_set_style_transform_pivot_y(object, 17, 0);
    lv_obj_set_style_transform_rotation(object, degrees * 10, 0);
}

static void charge_light_position(void *object, int32_t x)
{
    lv_obj_set_x(object, x);
}

static void build_status_bar(lv_obj_t *parent, bool home)
{
    ui.hud.percent = -2;
    ui.hud.charging = false;
    ui.hud.link = button(parent, "未连接", JZ_UI_EVT_LINK_RETRY, 69, 67, 92, 35, HUD_FILL, INK);
    lv_obj_set_style_border_color(ui.hud.link.object, lv_color_hex(0x577485), 0);
    lv_obj_align(ui.hud.link.label, LV_ALIGN_RIGHT_MID, -8, -1);
    symbol(ui.hud.link.object, LV_SYMBOL_BLUETOOTH, 8, 9, 0xA0D4ED);
    tilt_badge(ui.hud.link.object, -37);

    lv_obj_t *meter = settings_container(parent, 305, 67, 100, 35);
    ui.hud.battery = panel(meter, 0, 0, 92, 35, 0x182923, 0x698C7E, 18);
    lv_obj_set_style_clip_corner(ui.hud.battery, true, 0);
    ui.hud.battery_fill = panel(ui.hud.battery, 0, 0, 1, 33, 0x2A463C, 0x2A463C, 0);
    ui.hud.flow = panel(ui.hud.battery_fill, -12, 0, 12, 35, 0x587C66, 0x587C66, 0);
    lv_obj_set_style_bg_opa(ui.hud.flow, LV_OPA_40, 0);
    lv_obj_set_style_border_width(ui.hud.flow, 0, 0);
    ui.hud.battery_text = label(ui.hud.battery, "--", &jz_font_ui, INK, LV_TEXT_ALIGN_CENTER, 0, 5, 90);
    ui.hud.lightning = lv_label_create(ui.hud.battery);
    lv_label_set_text(ui.hud.lightning, LV_SYMBOL_CHARGE);
    set_text_color(ui.hud.lightning, 0xD9FFBA);
    lv_obj_set_pos(ui.hud.lightning, 13, 10);
    panel(meter, 91, 11, 6, 13, 0x698C7E, 0x698C7E, 3);
    tilt_badge(meter, 37);
    set_visible(ui.hud.lightning, false);
    set_visible(ui.hud.flow, false);
    if (!home) center_label(parent, "设置", &jz_font_heading, INK, 41, 118);
}

static button_t back_capsule(lv_obj_t *parent, unsigned action)
{
    button_t back = button(parent, "返回", action, 168, 403, 130, 44, RETURN_FILL, RETURN_INK);
    lv_obj_align(back.label, LV_ALIGN_CENTER, 10, 0);
    symbol(back.object, LV_SYMBOL_LEFT, 34, 14, RETURN_INK);
    return back;
}

static void show_language_picker(bool selecting)
{
    ui.armed_button = NULL;
    wait_for_touch_release();
    set_visible(ui.home.root, !selecting);
    set_visible(ui.home.chooser, selecting);
}

static void build_home(void)
{
    lv_obj_t *home = ui.home.root = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    build_status_bar(home, true);
    ui.home.mark = add_mark(home, 32, 64);
    set_visible(ui.home.mark, !ui.splash);
    lv_obj_t *card = panel(home, 28, 134, 410, 197, 0x252E29, HOME_EDGE, 59);
    lv_obj_set_style_bg_grad_color(card, lv_color_hex(0x12191A), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    ui.home.chinese = panel(home, 60, 156, 196, 48, 0x37443C, 0x829289, 15);
    label(ui.home.chinese, "中文", &jz_font_body, INK, LV_TEXT_ALIGN_LEFT, 12, 8, 124);
    ui.home.foreign = button(home, "英语", HOME_PICK, 60, 262, 196, 48, GRAPHITE, INK);
    lv_obj_set_style_radius(ui.home.foreign.object, 15, 0);
    lv_obj_set_style_text_font(ui.home.foreign.label, &jz_font_body, 0);
    lv_obj_align(ui.home.foreign.label, LV_ALIGN_LEFT_MID, 12, 0);
    symbol(ui.home.foreign.object, LV_SYMBOL_DOWN, 164, 16, 0xB0C8BA);
    button_t swap = button(home, "互换", JZ_UI_EVT_HOME_SWAP, 60, 210, 119, 44, 0x30483D, INK);
    lv_obj_set_style_border_color(swap.object, lv_color_hex(0x6E8A7A), 0);
    lv_obj_align(swap.label, LV_ALIGN_CENTER, 9, 0);
    symbol(swap.object, LV_SYMBOL_REFRESH, 24, 14, 0xB6DCC5);
    panel(home, 187, 231, 58, 1, HOME_EDGE, HOME_EDGE, 0);

    button_t translate = button(home, "实时翻译", JZ_UI_EVT_TRANSLATE, 277, 157, 136, 151, IVORY, IVORY_INK);
    lv_obj_set_style_radius(translate.object, 36, 0);
    lv_obj_set_style_bg_grad_color(translate.object, lv_color_hex(0xDECFAC), 0);
    lv_obj_set_style_bg_grad_dir(translate.object, LV_GRAD_DIR_VER, 0);
    lv_obj_align(translate.label, LV_ALIGN_BOTTOM_MID, 0, -22);
    panel(translate.object, 38, 25, 60, 60, 0x35483E, 0x697866, 30);
    draw_icon(translate.object, ICON_MIC, 51, 38, IVORY);
    ui.status = center_label(home, "", &jz_font_ui, MUTED, 341, 322);
    lv_obj_t *clock = panel(home, 89, 370, 136, 48, 0x1B2321, HOME_EDGE, 24);
    draw_icon(clock, ICON_TIME, 12, 7, 0xD7E4D8);
    ui.home.clock = label(clock, "--:--", &jz_font_ui, INK, LV_TEXT_ALIGN_CENTER, 44, 9, 83);
    button_t settings = button(home, "设置", JZ_UI_EVT_OPEN_SETTINGS, 241, 370, 136, 48, 0x26382F, INK);
    lv_obj_align(settings.label, LV_ALIGN_CENTER, 9, 0);
    symbol(settings.object, LV_SYMBOL_SETTINGS, 30, 16, 0xE8F2E9);
    lv_obj_set_style_border_color(settings.object, lv_color_hex(0x748A7C), 0);

    lv_obj_t *chooser = ui.home.chooser = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    center_label(chooser, "选择外语", &jz_font_body, INK, 43, 230);
    for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
        ui.home.choices[i] = button(chooser, languages[i].name, languages[i].select_event,
                                    84, 135 + 67 * (int)i, 298, 57, GRAPHITE, INK);
        lv_obj_align(ui.home.choices[i].label, LV_ALIGN_LEFT_MID, 23, 0);
    }
    back_capsule(chooser, HOME_DISMISS);
    set_visible(chooser, false);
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

static void build_settings_list(void)
{
    static const struct {
        const char *text;
        settings_page_t page;
        icon_t icon;
        int x, y, diameter;
        uint32_t top, bottom, ink;
    } entries[] = {
        {"音量", SETTINGS_VOLUME, ICON_VOLUME, 173, 145, 108, 0x487CE5, 0x263687, 0xFFFFFF},
        {"麦克风", SETTINGS_MIC_GAIN, ICON_MIC, 293, 145, 108, 0x298E80, 0x0A554B, 0xFFFFFF},
        {"录播测试", SETTINGS_RECORD, ICON_RECORD, 106, 242, 114, 0xCE5892, 0x821E54, 0xFFFFFF},
        {"音量测试", SETTINGS_TONE, ICON_TONE, 233, 242, 108, 0xFF996A, 0xDB673B, 0x32180F},
        {"亮度", SETTINGS_BRIGHTNESS, ICON_SUN, 360, 242, 114, 0xF8D464, 0xD8A13A, 0x34240B},
        {"时间", SETTINGS_TIME, ICON_TIME, 173, 339, 108, 0x64D4EC, 0x339ABB, 0x0A2D42},
        {"关于", SETTINGS_ABOUT, ICON_TIME, 293, 339, 108, 0x25534A, 0x15312A, 0xFFF3D6},
    };
    lv_obj_t *list = ui.settings.views[SETTINGS_LIST] = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    build_status_bar(list, false);
    for (unsigned i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
        const int diameter = entries[i].diameter;
        button_t orb = button(list, entries[i].text, SETTINGS_NAV + entries[i].page,
                              entries[i].x - diameter / 2, entries[i].y - diameter / 2,
                              diameter, diameter, entries[i].top, entries[i].ink);
        lv_obj_set_style_bg_grad_color(orb.object, lv_color_hex(entries[i].bottom), 0);
        lv_obj_set_style_bg_grad_dir(orb.object, LV_GRAD_DIR_VER, 0);
        lv_obj_align(orb.label, LV_ALIGN_CENTER, 0, diameter * 17 / 100);
        if (entries[i].page == SETTINGS_ABOUT) {
            add_mark(orb.object, 21, 35);
        } else {
            draw_icon(orb.object, entries[i].icon, (diameter - 35) / 2, diameter * 37 / 100 - 17, entries[i].ink);
        }
    }
    back_capsule(list, JZ_UI_EVT_BACK);
}

static bool tuner_is_open(void)
{
    return ui.settings.page >= SETTINGS_VOLUME && ui.settings.page <= SETTINGS_BRIGHTNESS;
}

static const tuner_config_t *current_tuner(void)
{
    return &tuner_config[ui.settings.page];
}

static uint8_t saved_tuner_position(void)
{
    const tuner_config_t *config = current_tuner();
    const unsigned value = ui.settings.page == SETTINGS_VOLUME ? ui.settings.volume :
                           ui.settings.page == SETTINGS_MIC_GAIN ? ui.settings.mic_gain : ui.settings.brightness;
    return (uint8_t)((LV_MAX(value, config->minimum) - config->minimum) / config->step);
}

static void show_tuner_position(uint8_t position)
{
    const tuner_config_t *config = current_tuner();
    lv_arc_set_value(ui.settings.arc, position);
    char value[sizeof("65025")];
    snprintf(value, sizeof(value), "%u", (unsigned)position * config->step + config->minimum);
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
    const int outside = LV_MIN(TUNER_RADIUS + radial_pad, DISPLAY_SIZE / 2 - 1);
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
    const int steps = (config->maximum - config->minimum) / config->step;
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
        const bool commit = ui.settings.editing && available && code == LV_EVENT_RELEASED;
        ui.settings.editing = false;
        // The released point can drift off the arc. Save the value already previewed while pressed.
        const uint8_t position = (uint8_t)lv_arc_get_value(ui.settings.arc);
        if (commit && position != saved_tuner_position() && ui.on_event) {
            const tuner_config_t *config = current_tuner();
            ui.on_event(config->event, (uint8_t)(position * config->step + config->minimum), ui.event_context);
        } else {
            show_tuner_position(saved_tuner_position());
        }
    }
}

static void build_settings_tuner(void)
{
    lv_obj_t *tuner = ui.settings.tuner = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    lv_obj_t *arc = ui.settings.arc = lv_arc_create(tuner);
    lv_obj_remove_style_all(arc);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    place(arc, DISPLAY_SIZE / 2 - TUNER_RADIUS, DISPLAY_SIZE / 2 - TUNER_RADIUS, 2 * TUNER_RADIUS, 2 * TUNER_RADIUS);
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

    static const icon_t icons[] = {ICON_VOLUME, ICON_MIC, ICON_SUN};
    for (unsigned i = 0; i < sizeof(icons) / sizeof(icons[0]); ++i) {
        lv_obj_t *emblem = ui.settings.views[SETTINGS_VOLUME + i] = panel(tuner, 200, 100, 66, 66, GRAPHITE, HOME_EDGE, 33);
        draw_icon(emblem, icons[i], 16, 15, tuner_config[SETTINGS_VOLUME + i].accent);
    }
    ui.settings.tuner_title = center_label(tuner, "", &jz_font_body, INK, 178, 250);
    ui.settings.tuner_value = center_label(tuner, "", &jz_font_pairing, INK, 230, 180);
    ui.settings.tuner_unit = label(tuner, "", &jz_font_body, JADE_TEXT, LV_TEXT_ALIGN_LEFT, 295, 261, 70);
    ui.settings.tuner_min = label(tuner, "", &jz_font_ui, MUTED, LV_TEXT_ALIGN_CENTER, 117, 368, 54);
    ui.settings.tuner_max = label(tuner, "", &jz_font_ui, MUTED, LV_TEXT_ALIGN_CENTER, 295, 368, 54);

    lv_obj_t *touch = ui.settings.touch = settings_container(tuner, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    lv_obj_add_flag(touch, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(touch, on_tuner_event, LV_EVENT_PRESS_LOST, NULL);
    ui.settings.timeout_opener = button(tuner, "熄屏延时", SETTINGS_NAV + SETTINGS_TIMEOUT,
                                       129, 316, 208, 48, 0x29211A, 0xFFF0CE);
    lv_obj_set_style_border_color(ui.settings.timeout_opener.object, lv_color_hex(0x796630), 0);
    back_capsule(tuner, SETTINGS_NAV + SETTINGS_LIST);
}

static lv_obj_t *settings_screen(settings_page_t page)
{
    lv_obj_t *root = settings_container(ui.page_root, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE);
    ui.settings.views[page] = root;
    return root;
}

static button_t diagnostic_action(lv_obj_t *parent, const char *title, unsigned action, icon_t icon,
                                  uint32_t fill, uint32_t accent)
{
    button_t button_view = button(parent, title, action, 142, 116, 182, 182, fill, INK);
    lv_obj_set_style_border_color(button_view.object, lv_color_hex(accent), 0);
    draw_icon(button_view.object, icon, 73, 46, accent);
    lv_obj_set_style_text_font(button_view.label, &jz_font_body, 0);
    lv_obj_align(button_view.label, LV_ALIGN_BOTTOM_MID, 0, -44);
    return button_view;
}

static void build_more_settings(void)
{
    lv_obj_t *timeout = settings_screen(SETTINGS_TIMEOUT);
    center_label(timeout, "熄屏延时", &jz_font_heading, GOLD, 116, 230);
    static const char *const duration[] = {"15 秒", "30 秒", "1 分钟", "2 分钟"};
    for (unsigned i = 0; i < sizeof(timeout_choices); ++i) {
        ui.settings.timeout_options[i] = button(timeout, duration[i], SETTINGS_DELAY + timeout_choices[i],
                                               70 + 170 * (i % 2), 182 + 79 * (i / 2), 156, 64, 0x29211A, INK);
    }
    back_capsule(timeout, SETTINGS_NAV + SETTINGS_BRIGHTNESS);

    lv_obj_t *record = settings_screen(SETTINGS_RECORD);
    center_label(record, "录播测试", &jz_font_body, INK, 43, 218);
    ui.settings.record = diagnostic_action(record, "开始录音", JZ_UI_EVT_TEST_MIC, ICON_MIC, 0x431E32, 0xEE84B9);
    ui.settings.stop_record = diagnostic_action(record, "结束录音", JZ_UI_EVT_STOP, ICON_RECORD, 0x552039, 0xEE84B9);
    ui.settings.record_detail = center_label(record, "", &jz_font_ui, 0xF7B6D4, 337, 332);
    back_capsule(record, SETTINGS_NAV + SETTINGS_LIST);

    lv_obj_t *tone = settings_screen(SETTINGS_TONE);
    center_label(tone, "音量测试", &jz_font_body, INK, 43, 218);
    ui.settings.tone = diagnostic_action(tone, "播放测试音", JZ_UI_EVT_TEST_TONE, ICON_VOLUME, 0x4B2A1C, 0xFFAD78);
    ui.settings.stop_tone = diagnostic_action(tone, "停止播放", JZ_UI_EVT_STOP, ICON_RECORD, 0x5A2C1B, 0xFFAD78);
    ui.settings.tone_detail = center_label(tone, "", &jz_font_ui, 0xFFCBAB, 337, 332);
    back_capsule(tone, SETTINGS_NAV + SETTINGS_LIST);

    lv_obj_t *time_page = settings_screen(SETTINGS_TIME);
    center_label(time_page, "时间", &jz_font_heading, INK, 42, 150);
    panel(time_page, 202, 97, 62, 62, 0x193544, 0x193544, 31);
    draw_icon(time_page, ICON_TIME, 216, 111, 0x8AE2EF);
    ui.settings.clock_value = center_label(time_page, "--:--", &jz_font_pairing, INK, 171, 292);
    ui.settings.clock_date = center_label(time_page, "", &jz_font_ui, INK, 248, 300);
    ui.settings.clock_status = center_label(time_page, "", &jz_font_ui, 0x8AE2EF, 285, 336);
    ui.settings.sync = button(time_page, "从手机校时", JZ_UI_EVT_SYNC_CLOCK, 123, 326, 220, 50, 0xA6E5EC, 0x133B49);
    back_capsule(time_page, SETTINGS_NAV + SETTINGS_LIST);
}

static void build_settings_about(void)
{
    lv_obj_t *about = settings_screen(SETTINGS_ABOUT);
    center_label(about, "关于", &jz_font_ui, MUTED, 29, 160);
    button_t seal = button(about, "", ABOUT_MARK, 201, 53, 64, 64, 0x0C1615, INK);
    add_mark(seal.object, 1, 62);
    center_label(about, "饺子游", &jz_font_heading, INK, 117, 220);
    center_label(about, "Dumpling Go  ·  Apache-2.0", &jz_font_ui, 0xA2E9D4, 151, 322);
    center_label(about, "挂件与手机协作的随身翻译器", &jz_font_ui, MUTED, 173, 326);
    panel(about, 61, 200, 344, 37, 0x152827, 0x365952, 18);
    center_label(about, "github.com/alvin-whn/dumpling-go", &jz_font_ui, 0xD1F5E9, 206, 336);

    panel(about, 53, 243, 360, 46, 0x14211C, 0x32473D, 14);
    center_label(about, "硬件致谢", &jz_font_ui, 0xABC8B6, 242, 180);
    center_label(about, "Espressif ESP32-S3  ·  微雪 Waveshare", &jz_font_ui, INK, 263, 346);

    lv_obj_t *banner = lv_image_create(about);
    lv_image_set_src(banner, &jz_publisher_banner);
    lv_obj_set_pos(banner, 105, 293);
    label(about, "出品", &jz_font_ui, INK, LV_TEXT_ALIGN_LEFT, 332, 300, 52);
    center_label(about, "https://alvin-whn.top", &jz_font_ui, 0x9BCAFF, 331, 282);
    center_label(about, "Copyright © 2026 ALVIN EDGE CLOUD.\nAll Rights Reserved.",
                 &jz_font_ui, MUTED, 354, 378);
    back_capsule(about, SETTINGS_NAV + SETTINGS_LIST);

    lv_obj_t *dedication = settings_screen(SETTINGS_DEDICATION);
    panel(dedication, 7, 7, 452, 452, 0x151313, 0x2A2320, 226);
    lv_obj_t *scene = lv_image_create(dedication);
    lv_image_set_src(scene, &jz_dedication_scene);
    lv_obj_set_pos(scene, 70, 29);
    center_label(dedication, "给孙砺远", &jz_font_heading, 0xF9EAD2, 175, 244);
    center_label(dedication, "愿你精通外语，走遍世界，\n去看书本之外的风景。", &jz_font_ui, 0xEFD9C5, 235, 335);
    center_label(dedication, "等你回来，慢慢讲给爸爸听。", &jz_font_body, 0xFFCC95, 306, 346);
    center_label(dedication, "饺子游  ·  免费开源", &jz_font_ui, 0xD9AC90, 348, 300);
    button(dedication, "返回", SETTINGS_NAV + SETTINGS_ABOUT, 168, 403, 130, 44, 0xF8D9BD, 0x513026);
}

static void show_settings(settings_page_t page)
{
    ui.armed_button = NULL;
    ui.settings.editing = false;
    ui.settings.about_taps = 0;
    wait_for_touch_release();
    ui.settings.page = page;
    for (unsigned i = 0; i < SETTINGS_COUNT; ++i) {
        set_visible(ui.settings.views[i], page == (settings_page_t)i);
    }
    set_visible(ui.settings.tuner, tuner_is_open());
    set_visible(ui.settings.timeout_opener.object, page == SETTINGS_BRIGHTNESS);
    if (tuner_is_open()) {
        const tuner_config_t *config = current_tuner();
        lv_arc_set_range(ui.settings.arc, 0, (config->maximum - config->minimum) / config->step);
        lv_obj_set_style_arc_color(ui.settings.arc, lv_color_hex(config->accent), LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(ui.settings.arc, lv_color_hex(config->accent), LV_PART_KNOB);
        set_text(ui.settings.tuner_title, config->title);
        set_text(ui.settings.tuner_unit, config->unit + (config->unit[0] == ' '));
        set_text_color(ui.settings.tuner_unit, config->accent);
        char edge[10];
        snprintf(edge, sizeof(edge), "%u%s", (unsigned)config->minimum, config->unit);
        set_text(ui.settings.tuner_min, edge);
        snprintf(edge, sizeof(edge), "%u%s", (unsigned)config->maximum, config->unit);
        set_text(ui.settings.tuner_max, edge);
        show_tuner_position(saved_tuner_position());
    }
}

static void build_settings(void)
{
    memset(&ui.settings, 0, sizeof(ui.settings));
    build_settings_list();
    build_settings_tuner();
    build_more_settings();
    build_settings_about();
    show_settings(SETTINGS_LIST);
}

static void build_page(jz_ui_page_t page)
{
    ui.armed_button = NULL;
    ui.settings.editing = false;
    lv_obj_clean(ui.page_root);
    add_frame(ui.page_root);
    ui.connection = NULL;
    memset(&ui.hud, 0, sizeof(ui.hud));

    switch (page) {
    case JZ_UI_PAGE_CHAT:
        ui.connection = center_label(ui.page_root, "", &jz_font_ui, MUTED, 29, 230);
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
    if (ui.hud.link.object) {
        set_text(ui.hud.link.label, link);
        lv_obj_set_style_bg_color(ui.hud.link.object, lv_color_hex(state->connected ? 0x214052 : HUD_FILL), 0);
        const int8_t percent = state->battery_percent >= 0 && state->battery_percent <= 100
                                   ? state->battery_percent : -1;
        if (percent != ui.hud.percent || state->charging != ui.hud.charging) {
            if (percent >= 0) snprintf(status, sizeof(status), "%d%%", percent);
            else snprintf(status, sizeof(status), "--");
            set_text(ui.hud.battery_text, status);
            lv_obj_set_x(ui.hud.battery_text, state->charging ? 8 : 0);
            set_visible(ui.hud.lightning, state->charging);
            const int width = percent < 0 ? 0 : 90 * percent / 100;
            lv_obj_set_width(ui.hud.battery_fill, LV_MAX(1, width));
            set_visible(ui.hud.battery_fill, width > 0);
            set_visible(ui.hud.flow, state->charging && width > 0);
            lv_anim_delete(ui.hud.flow, charge_light_position);
            if (state->charging && width > 0) {
                lv_anim_t flow;
                lv_anim_init(&flow);
                lv_anim_set_var(&flow, ui.hud.flow);
                lv_anim_set_exec_cb(&flow, charge_light_position);
                lv_anim_set_values(&flow, -12, width);
                lv_anim_set_duration(&flow, 2100);
                lv_anim_set_repeat_count(&flow, LV_ANIM_REPEAT_INFINITE);
                lv_anim_set_repeat_delay(&flow, 650);
                lv_anim_start(&flow);
            }
            ui.hud.percent = percent;
            ui.hud.charging = state->charging;
        }
        return;
    }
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

static void show_clock(lv_obj_t *clock, const jz_ui_state_t *state)
{
    char time[8];
    if (state->clock_valid) {
        snprintf(time, sizeof(time), "%02u:%02u", (unsigned)state->clock_hour % 24, (unsigned)state->clock_minute % 60);
        set_text(clock, time);
    } else {
        set_text(clock, "--:--");
    }
}

static void render_home(const jz_ui_state_t *state, jz_ui_lang_t language)
{
    set_text(ui.home.foreign.label, languages[language].name);
    lv_obj_set_y(ui.home.chinese, state->foreign_first ? 262 : 156);
    lv_obj_set_y(ui.home.foreign.object, state->foreign_first ? 156 : 262);
    lv_obj_set_style_bg_color(ui.home.chinese, lv_color_hex(state->foreign_first ? GRAPHITE : 0x37443C), 0);
    lv_obj_set_style_bg_color(ui.home.foreign.object, lv_color_hex(state->foreign_first ? 0x37443C : GRAPHITE), 0);
    lv_obj_set_style_border_color(ui.home.chinese, lv_color_hex(state->foreign_first ? HOME_EDGE : 0x829289), 0);
    lv_obj_set_style_border_color(ui.home.foreign.object, lv_color_hex(state->foreign_first ? 0x829289 : HOME_EDGE), 0);
    for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
        const bool selected = i == (unsigned)language;
        lv_obj_set_style_bg_color(ui.home.choices[i].object, lv_color_hex(selected ? 0x344A3E : GRAPHITE), 0);
        lv_obj_set_style_border_color(ui.home.choices[i].object, lv_color_hex(selected ? 0x889E90 : HOME_EDGE), 0);
    }
    show_clock(ui.home.clock, state);
    if (state->status) render_preview(ui.status, state->status, "");
    else set_text(ui.status, "");
}

static void render_settings(const jz_ui_state_t *state, bool idle, bool recording)
{
    const bool playback = state->phase == JZ_UI_PHASE_PLAYING;
    ui.settings.volume = LV_MIN(state->volume_percent, 100);
    ui.settings.mic_gain = (uint8_t)(LV_MIN((state->mic_gain_db + 1) / 3, 10) * 3);
    ui.settings.brightness = LV_CLAMP(10, state->brightness_percent, 100);
    ui.settings.enabled = idle && !state->pairing_pending;
    if (!ui.settings.enabled && ui.settings.editing) {
        ui.settings.editing = false;
        wait_for_touch_release();
    }
    set_enabled(ui.settings.touch, ui.settings.enabled);
    set_enabled(ui.settings.timeout_opener.object, ui.settings.enabled);
    if (tuner_is_open() && !ui.settings.editing) show_tuner_position(saved_tuner_position());

    const unsigned timeout = state->screen_timeout_seconds ? state->screen_timeout_seconds : 30;
    char text[72];
    if (timeout < 60) snprintf(text, sizeof(text), "熄屏延时  %u 秒", timeout);
    else snprintf(text, sizeof(text), "熄屏延时  %u 分钟", timeout / 60);
    set_text(ui.settings.timeout_opener.label, text);
    for (unsigned i = 0; i < sizeof(timeout_choices); ++i) {
        const bool selected = timeout_choices[i] == timeout;
        lv_obj_set_style_bg_color(ui.settings.timeout_options[i].object, lv_color_hex(selected ? 0xF4CD79 : 0x29211A), 0);
        set_text_color(ui.settings.timeout_options[i].object, selected ? 0x33240E : INK);
    }

    set_visible(ui.settings.record.object, !recording && !playback);
    set_visible(ui.settings.stop_record.object, recording || playback);
    set_text(ui.settings.stop_record.label, recording ? "结束录音" : "停止回放");
    if (recording && state->record_seconds_left) {
        snprintf(text, sizeof(text), "正在录音 · %u 秒", (unsigned)state->record_seconds_left);
        set_text(ui.settings.record_detail, text);
    } else if (recording || playback) {
        set_text(ui.settings.record_detail, recording ? "正在录音" : "正在回放");
    } else if (ui.settings.page == SETTINGS_RECORD && state->status &&
               (strstr(state->status, "录音") || strstr(state->status, "回放"))) {
        render_preview(ui.settings.record_detail, state->status, "");
    } else {
        set_text(ui.settings.record_detail, "录制 4 秒后自动回放");
    }
    set_visible(ui.settings.tone.object, !playback);
    set_visible(ui.settings.stop_tone.object, playback);
    snprintf(text, sizeof(text), "%s当前音量 %u%%", playback ? "正在播放 · " : "", (unsigned)ui.settings.volume);
    set_text(ui.settings.tone_detail, text);
    set_enabled(ui.settings.record.object, idle);
    set_enabled(ui.settings.tone.object, idle);

    show_clock(ui.settings.clock_value, state);
    static const char *const weekdays[] = {"日", "一", "二", "三", "四", "五", "六"};
    if (state->clock_valid && state->clock_weekday < sizeof(weekdays) / sizeof(weekdays[0])) {
        snprintf(text, sizeof(text), "%u 月 %u 日  星期%s", (unsigned)state->clock_month,
                 (unsigned)state->clock_day, weekdays[state->clock_weekday]);
        set_text(ui.settings.clock_date, text);
    } else {
        set_text(ui.settings.clock_date, "");
    }
    if (!state->connected) set_text(ui.settings.clock_status, "请先连接手机");
    else render_preview(ui.settings.clock_status, state->clock_status, "手机已连接");
    set_enabled(ui.settings.sync.object, state->connected && idle);
}

static void wake_released(lv_event_t *event)
{
    (void)event;
    if (ui.screen_off) notify_activity();
}

static void sync_screen_power(const jz_ui_state_t *state)
{
    ui.screen_off = state->screen_off && !state->pairing_pending && !ui.splash;
    if (ui.screen_off && !ui.wake_shield) {
        ui.wake_shield = lv_obj_create(ui.app_screen);
        if (!ui.wake_shield) return;
        style_screen(ui.wake_shield);
        lv_obj_set_size(ui.wake_shield, LV_PCT(100), LV_PCT(100));
        lv_obj_add_flag(ui.wake_shield, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(ui.wake_shield, wake_released, LV_EVENT_RELEASED, NULL);
    }
    if (ui.wake_shield) {
        set_visible(ui.wake_shield, ui.screen_off);
        if (ui.screen_off) lv_obj_move_foreground(ui.wake_shield);
    }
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
    case JZ_UI_PAGE_SETTINGS:
        render_settings(state, idle, recording);
        break;
    default:
        render_home(state, language);
        break;
    }
    ui.language = language;
    sync_pairing(state);
    sync_screen_power(state);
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
    if (!ui.splash) {
        return;
    }
    wait_for_touch_release();
    lv_obj_t *splash = ui.splash;
    ui.splash = NULL;
    memset(&ui.boot, 0, sizeof(ui.boot));
    if (ui.page == JZ_UI_PAGE_HOME && ui.home.mark) {
        set_visible(ui.home.mark, true);
    }
    lv_obj_delete(splash);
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

static int32_t boot_fraction(uint32_t elapsed, uint32_t start, uint32_t finish)
{
    if (elapsed <= start) {
        return 0;
    }
    return elapsed >= finish ? 1024 : (int32_t)((elapsed - start) * 1024 / (finish - start));
}

static int32_t boot_interpolate(int32_t from, int32_t to, int32_t fraction)
{
    return from + (to - from) * fraction / 1024;
}

static int32_t boot_ease_out(int32_t fraction)
{
    const int32_t remaining = 1024 - fraction;
    return 1024 - remaining * remaining * remaining / (1024 * 1024);
}

static void render_boot(uint32_t elapsed)
{
    const int32_t enter = boot_ease_out(boot_fraction(elapsed, 200, 790));
    const int32_t dock = boot_ease_out(boot_fraction(elapsed, 1392, 2016));
    const int32_t seal_size = boot_interpolate(boot_interpolate(144, BOOT_SEAL_SIZE, enter), BOOT_DOCK_SIZE, dock);
    const int32_t center_y = boot_interpolate(boot_interpolate(BOOT_CENTER_Y + 10, BOOT_CENTER_Y, enter), BOOT_DOCK_Y, dock);
    lv_obj_set_y(ui.boot.mark, center_y - MARK_SIZE / 2);
    lv_image_set_scale(ui.boot.mark, (uint32_t)(seal_size * LV_SCALE_NONE / MARK_SIZE));
    lv_obj_set_style_image_opa(ui.boot.mark, (lv_opa_t)boot_interpolate(0, LV_OPA_COVER,
                                                                      boot_fraction(elapsed, 225, 690)), 0);
    const int32_t veil_out = boot_fraction(elapsed, 1392, 1984);
    lv_obj_set_style_bg_opa(ui.boot.veil, (lv_opa_t)boot_interpolate(LV_OPA_COVER, 0, veil_out), 0);

    // Hold the etched rim after the two highlights have passed, then dissolve it before docking.
    const int32_t rim = boot_fraction(elapsed, 172, 664) - boot_fraction(elapsed, 1280, 1648);
    lv_obj_set_style_bg_opa(ui.boot.halo, (lv_opa_t)boot_interpolate(0, 108, rim), 0);
    lv_obj_set_style_border_opa(ui.boot.halo, (lv_opa_t)boot_interpolate(0, 48, rim), 0);
    lv_obj_set_style_border_opa(ui.boot.bezel, (lv_opa_t)boot_interpolate(0, 124, rim), 0);

    for (unsigned i = 0; i < BOOT_TRACE_COUNT; ++i) {
        const uint32_t delay = i * 72;
        const int32_t head = boot_interpolate(0, 154, boot_ease_out(boot_fraction(elapsed, 78 + delay, 805 + delay)));
        const int32_t tail = boot_interpolate(0, 154, boot_fraction(elapsed, 284 + delay, 950 + delay));
        const int32_t opacity = boot_fraction(elapsed, 78 + delay, 270 + delay) -
                                boot_fraction(elapsed, 660 + delay, 950 + delay);
        const bool visible = opacity > 0 && head > tail;
        set_visible(ui.boot.trace[i], visible);
        if (visible) {
            lv_arc_set_angles(ui.boot.trace[i], tail, head);
            lv_obj_set_style_arc_opa(ui.boot.trace[i], (lv_opa_t)boot_interpolate(0, 236, opacity), LV_PART_INDICATOR);
        }
    }

    const int32_t type_in = boot_ease_out(boot_fraction(elapsed, 488, 870));
    const int32_t type_out = boot_fraction(elapsed, 1272, 1520);
    const int32_t type_opacity = boot_interpolate(0, LV_OPA_COVER, type_in - type_out);
    lv_obj_set_y(ui.boot.title, boot_interpolate(315, 304, type_in));
    lv_obj_set_y(ui.boot.subtitle, boot_interpolate(358, 348, type_in));
    lv_obj_set_style_text_opa(ui.boot.title, (lv_opa_t)type_opacity, 0);
    lv_obj_set_style_text_opa(ui.boot.subtitle, (lv_opa_t)type_opacity, 0);
}

static void animate_boot(lv_timer_t *timer)
{
    (void)timer;
    const uint32_t elapsed = lv_tick_elaps(ui.boot.started);
    if (elapsed >= BOOT_DISPLAY_MS) {
        finish_boot();
    } else {
        render_boot(elapsed);
    }
}

static void build_boot(void)
{
    if (ui.page == JZ_UI_PAGE_HOME && ui.home.mark) {
        set_visible(ui.home.mark, false);
    }
    lv_obj_set_style_bg_opa(ui.splash, LV_OPA_TRANSP, 0);
    ui.boot.veil = panel(ui.splash, 0, 0, DISPLAY_SIZE, DISPLAY_SIZE, 0x000000, 0x000000, 0);
    lv_obj_set_style_border_width(ui.boot.veil, 0, 0);

    const int32_t halo_size = 260;
    ui.boot.halo = panel(ui.splash, (DISPLAY_SIZE - halo_size) / 2, BOOT_CENTER_Y - halo_size / 2,
                         halo_size, halo_size, 0x142C22, 0x54786B, LV_RADIUS_CIRCLE);
    const int32_t bezel_size = 222;
    ui.boot.bezel = panel(ui.splash, (DISPLAY_SIZE - bezel_size) / 2, BOOT_CENTER_Y - bezel_size / 2,
                          bezel_size, bezel_size, 0x070E0B, 0x92794C, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(ui.boot.bezel, LV_OPA_TRANSP, 0);

    static const struct {
        int32_t size;
        int32_t rotation;
        uint32_t color;
    } tracing[] = {{222, 200, 0xF2CD90}, {210, 20, 0x8EC7B2}};
    for (unsigned i = 0; i < BOOT_TRACE_COUNT; ++i) {
        lv_obj_t *arc = ui.boot.trace[i] = lv_arc_create(ui.splash);
        lv_obj_remove_style_all(arc);
        lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        const int32_t size = tracing[i].size;
        place(arc, (DISPLAY_SIZE - size) / 2, BOOT_CENTER_Y - size / 2, size, size);
        lv_arc_set_bg_angles(arc, 0, 360);
        lv_arc_set_rotation(arc, tracing[i].rotation);
        lv_obj_set_style_arc_color(arc, lv_color_hex(tracing[i].color), LV_PART_INDICATOR);
        lv_obj_set_style_arc_width(arc, 2, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    }

    ui.boot.mark = lv_image_create(ui.splash);
    lv_image_set_src(ui.boot.mark, &jz_boot_mark_image);
    lv_obj_set_x(ui.boot.mark, (DISPLAY_SIZE - MARK_SIZE) / 2);

    ui.boot.title = center_label(ui.splash, "饺子游", &jz_font_heading, 0xFFF0D0, 304, 230);
    lv_obj_set_style_text_letter_space(ui.boot.title, 5, 0);
    ui.boot.subtitle = center_label(ui.splash, "Dumpling Go", &jz_font_ui, 0xADBCAB, 348, 240);
    lv_obj_set_style_text_letter_space(ui.boot.subtitle, 3, 0);
    ui.boot.started = lv_tick_get();
    render_boot(0);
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
        build_boot();
        ui.splash_timer = lv_timer_create(animate_boot, BOOT_FRAME_MS, NULL);
        if (!ui.splash_timer) {
            finish_boot();
        }
    }
    lv_screen_load(ui.app_screen);
    return ui.app_screen != NULL;
}
