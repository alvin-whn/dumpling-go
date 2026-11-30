#include "jz_ui.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

LV_FONT_DECLARE(jz_font_ui);
LV_FONT_DECLARE(jz_font_heading);
LV_FONT_DECLARE(jz_font_body);

enum {
    DISPLAY_SIZE = 466,
    MARK_SIZE = 168,
    PRODUCER_SIZE = 88,
    PREVIEW_CAPACITY = 512,
    INK = 0xFFF2DF,
    MUTED = 0xA8AFBC,
    DEEP = 0x10141B,
    LINE = 0x30353E,
    NAVY = 0x14344E,
    BLUE = 0xADD6F6,
    CINNABAR = 0xB9442C,
    AMBER = 0xFFB061,
    GREEN = 0x9FD5AF,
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

static struct {
    jz_ui_event_cb_t on_event;
    void *event_context;
    lv_obj_t *app_screen;
    lv_obj_t *boot_screen;
    lv_obj_t *connection;
    lv_obj_t *title;
    lv_obj_t *status;
    lv_obj_t *original;
    lv_obj_t *translated;
    lv_obj_t *full_text_hint;
    button_t mode[JZ_UI_LANG_COUNT];
    button_t local;
    button_t other;
    button_t stop;
    button_t replay;
    button_t mic_test;
    button_t tone_test;
    jz_ui_page_t page;
    bool page_built;
} ui;

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) {
        lv_label_set_text(label, text);
    }
}

static void set_visible(lv_obj_t *object, bool visible)
{
    if (visible) {
        lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_enabled(lv_obj_t *object, bool enabled)
{
    if (enabled) {
        lv_obj_remove_state(object, LV_STATE_DISABLED);
    } else {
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
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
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

static void on_click(lv_event_t *event)
{
    if (ui.on_event) {
        const jz_ui_event_t action = (jz_ui_event_t)(uintptr_t)lv_event_get_user_data(event);
        ui.on_event(action, ui.event_context);
    }
}

static button_t button(const char *text, jz_ui_event_t action, int x, int y,
                       int width, int height, uint32_t fill, uint32_t text_color)
{
    lv_obj_t *object = lv_button_create(ui.app_screen);
    lv_obj_remove_style_all(object);
    lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
    place(object, x, y, width, height);
    lv_obj_set_style_bg_color(object, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(object, lv_color_hex(DEEP), LV_STATE_DISABLED);
    lv_obj_set_style_text_color(object, lv_color_hex(text_color), 0);
    lv_obj_set_style_text_color(object, lv_color_hex(MUTED), LV_STATE_DISABLED);
    lv_obj_set_style_border_color(object, lv_color_hex(LINE), 0);
    lv_obj_set_style_border_width(object, 1, 0);
    lv_obj_set_style_radius(object, height / 2, 0);
    lv_obj_add_event_cb(object, on_click, LV_EVENT_CLICKED, (void *)(uintptr_t)action);

    lv_obj_t *text_label = lv_label_create(object);
    lv_obj_set_style_text_font(text_label, &jz_font_ui, 0);
    lv_label_set_text(text_label, text);
    lv_obj_center(text_label);
    return (button_t){.object = object, .label = text_label};
}

static void add_mark(lv_obj_t *parent, int y, int size)
{
    lv_obj_t *object = lv_image_create(parent);
    lv_image_set_src(object, &jz_mark_image);
    lv_image_set_scale(object, size * LV_SCALE_NONE / MARK_SIZE);
    lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y - (MARK_SIZE - size) / 2);
}

static void add_frame(lv_obj_t *screen)
{
    panel(screen, 9, 9, 448, 448, 0x000000, 0x222730, LV_RADIUS_CIRCLE);
}

static void build_home(void)
{
    add_mark(ui.app_screen, 66, 124);
    center_label(ui.app_screen, "饺子游", &jz_font_heading, INK, 195, 240);
    lv_obj_t *name = center_label(ui.app_screen, "DUMPLING GO", &jz_font_ui, AMBER, 235, 244);
    lv_obj_set_style_text_letter_space(name, 3, 0);
    for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
        ui.mode[i] = button(languages[i].mode, languages[i].select_event,
                            89 + i * 98, 273, 92, 49, DEEP, INK);
    }
    button("开始", JZ_UI_EVT_START, 129, 335, 208, 54, CINNABAR, INK);
    button("设置", JZ_UI_EVT_OPEN_SETTINGS, 174, 398, 118, 40, DEEP, INK);
}

static lv_obj_t *caption(lv_obj_t *parent, const char *heading, int x, int y,
                         int width, int height, uint32_t background, uint32_t color)
{
    panel(parent, x, y, width, height, background, LINE, 17);
    label(parent, heading, &jz_font_ui, color, LV_TEXT_ALIGN_LEFT, x + 14, y + 3, width - 28);
    lv_obj_t *object = label(parent, "", &jz_font_body, INK, LV_TEXT_ALIGN_LEFT,
                              x + 14, y + 31, width - 28);
    lv_obj_set_height(object, height - 34);
    lv_label_set_long_mode(object, LV_LABEL_LONG_MODE_DOTS);
    return object;
}

static void build_chat(void)
{
    ui.title = center_label(ui.app_screen, "", &jz_font_heading, INK, 58, 260);
    ui.status = center_label(ui.app_screen, "", &jz_font_body, MUTED, 95, 284);
    lv_label_set_long_mode(ui.status, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(ui.status, 30);
    ui.original = caption(ui.app_screen, "原文", 74, 128, 318, 64, DEEP, MUTED);
    ui.translated = caption(ui.app_screen, "译文", 64, 199, 338, 94, NAVY, BLUE);
    ui.full_text_hint = center_label(ui.app_screen, "全文见 iPhone", &jz_font_ui, AMBER, 296, 304);
    ui.local = button("说中文", JZ_UI_EVT_SPEAK_LOCAL, 76, 327, 152, 54, CINNABAR, INK);
    ui.other = button("说英语", JZ_UI_EVT_SPEAK_OTHER, 238, 327, 152, 54, NAVY, BLUE);
    ui.stop = button("结束录音", JZ_UI_EVT_STOP, 102, 327, 262, 54, CINNABAR, INK);
    button("返回", JZ_UI_EVT_BACK, 134, 395, 92, 41, DEEP, INK);
    ui.replay = button("重播", JZ_UI_EVT_REPLAY, 240, 395, 92, 41, DEEP, INK);
}

static void build_settings(void)
{
    center_label(ui.app_screen, "设置与诊断", &jz_font_heading, INK, 67, 268);
    ui.status = center_label(ui.app_screen, "", &jz_font_body, MUTED, 109, 318);
    lv_obj_set_height(ui.status, 30);
    lv_label_set_long_mode(ui.status, LV_LABEL_LONG_MODE_DOTS);
    ui.mic_test = button("麦克风录播", JZ_UI_EVT_TEST_MIC, 101, 155, 264, 57, CINNABAR, INK);
    ui.stop = button("结束录音", JZ_UI_EVT_STOP, 101, 155, 264, 57, CINNABAR, INK);
    ui.tone_test = button("播放测试音", JZ_UI_EVT_TEST_TONE, 101, 227, 264, 57, NAVY, BLUE);
    center_label(ui.app_screen, "录播和测试音可离线使用", &jz_font_ui, MUTED, 300, 318);
    button("返回", JZ_UI_EVT_BACK, 158, 365, 150, 49, DEEP, INK);
}

static void build_page(jz_ui_page_t page)
{
    lv_obj_clean(ui.app_screen);
    add_frame(ui.app_screen);
    ui.connection = center_label(ui.app_screen, "", &jz_font_ui, MUTED, 30, 230);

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
        snprintf(status, sizeof(status), "%s  ·  电量 %d%%", link, state->battery_percent);
    } else {
        snprintf(status, sizeof(status), "%s  ·  电量未知", link);
    }
    set_text(ui.connection, status);
    lv_obj_set_style_text_color(ui.connection, lv_color_hex(state->connected ? GREEN : MUTED), 0);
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
        codepoint = (codepoint << 6) | (input[i] & 0x3F);
    }
    if (codepoint < minimum || codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        return 0xFFFD;
    }

    *size = length;
    return codepoint;
}

static bool render_preview(lv_obj_t *object, const char *text, const char *empty)
{
    if (text == NULL || *text == '\0') {
        set_text(object, empty);
        return false;
    }

    char preview[PREVIEW_CAPACITY];
    size_t offset = 0;
    bool incomplete = false;
    while (*text != '\0' && offset + 5 < sizeof(preview)) {
        size_t size;
        const uint32_t codepoint = utf8_codepoint(text, &size);
        lv_font_glyph_dsc_t glyph;
        if (codepoint == '\n' || codepoint == '\r' || codepoint == '\t') {
            preview[offset++] = ' ';
        } else if (lv_font_get_glyph_dsc(&jz_font_body, &glyph, codepoint, 0) && !glyph.is_placeholder) {
            memcpy(preview + offset, text, size);
            offset += size;
        } else {
            memcpy(preview + offset, "□", sizeof("□") - 1);
            offset += sizeof("□") - 1;
            incomplete = true;
        }
        text += size;
    }
    preview[offset] = '\0';
    set_text(object, preview);
    lv_point_t extent;
    lv_text_get_size(&extent, preview, &jz_font_body, 0, 0,
                     lv_obj_get_style_width(object, LV_PART_MAIN), LV_TEXT_FLAG_NONE);
    return incomplete || *text != '\0' || extent.y > lv_obj_get_style_height(object, LV_PART_MAIN);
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
        return state->connected ? "请选择发言语言" : "请在 iPhone 连接挂件";
    }
}

void jz_ui_set_state(const jz_ui_state_t *state)
{
    if (state == NULL || ui.app_screen == NULL) {
        return;
    }
    if (!ui.page_built || ui.page != state->page) {
        build_page(state->page);
    }
    render_connection(state);

    const unsigned language = (unsigned)state->language < JZ_UI_LANG_COUNT ? state->language : JZ_UI_LANG_EN;
    const bool recording = state->phase == JZ_UI_PHASE_RECORDING;
    const bool idle = state->phase == JZ_UI_PHASE_IDLE;
    switch (ui.page) {
    case JZ_UI_PAGE_CHAT: {
        set_text(ui.title, languages[language].chat_title);
        render_preview(ui.status, chat_status(state), "");
        const bool original_missing = render_preview(ui.original, state->original, "—");
        const bool translated_missing = render_preview(ui.translated, state->translated, "—");
        set_visible(ui.full_text_hint, original_missing || translated_missing);
        set_text(ui.other.label, languages[language].speak);
        set_visible(ui.local.object, !recording);
        set_visible(ui.other.object, !recording);
        set_visible(ui.stop.object, recording);
        set_enabled(ui.local.object, idle);
        set_enabled(ui.other.object, idle);
        set_enabled(ui.replay.object, idle && state->can_replay);
        break;
    }
    case JZ_UI_PAGE_SETTINGS:
        render_preview(ui.status, state->status, "设备自检");
        set_visible(ui.mic_test.object, !recording);
        set_visible(ui.stop.object, recording);
        set_enabled(ui.mic_test.object, idle);
        set_enabled(ui.tone_test.object, idle);
        break;
    default:
        for (unsigned i = 0; i < JZ_UI_LANG_COUNT; ++i) {
            const bool selected = i == language;
            lv_obj_t *mode = ui.mode[i].object;
            lv_obj_set_style_bg_color(mode, lv_color_hex(selected ? NAVY : DEEP), 0);
            lv_obj_set_style_border_color(mode, lv_color_hex(selected ? BLUE : LINE), 0);
            lv_obj_set_style_text_color(mode, lv_color_hex(selected ? BLUE : INK), 0);
        }
        break;
    }
}

static void finish_boot(lv_timer_t *timer)
{
    (void)timer;
    lv_screen_load_anim(ui.app_screen, LV_SCREEN_LOAD_ANIM_FADE_IN, 230, 0, true);
    ui.boot_screen = NULL;
}

static void show_boot_mark(lv_timer_t *timer)
{
    (void)timer;
    lv_obj_clean(ui.boot_screen);
    add_frame(ui.boot_screen);
    add_mark(ui.boot_screen, 109, MARK_SIZE);
    lv_obj_t *title = center_label(ui.boot_screen, "饺子游", &jz_font_heading, INK, 298, 230);
    lv_obj_fade_in(title, 230, 0);
    lv_obj_t *subtitle = center_label(ui.boot_screen, "DUMPLING GO", &jz_font_ui, AMBER, 340, 240);
    lv_obj_set_style_text_letter_space(subtitle, 3, 0);
    lv_obj_fade_in(subtitle, 230, 60);
    lv_timer_t *next = lv_timer_create(finish_boot, 840, NULL);
    lv_timer_set_repeat_count(next, 1);
}

void jz_ui_init(jz_ui_event_cb_t cb, void *ctx)
{
    ui.on_event = cb;
    ui.event_context = ctx;
    ui.app_screen = lv_obj_create(NULL);
    style_screen(ui.app_screen);
    const jz_ui_state_t initial = {.battery_percent = -1};
    jz_ui_set_state(&initial);

    ui.boot_screen = lv_screen_active();
    style_screen(ui.boot_screen);
    lv_obj_t *emblem = lv_image_create(ui.boot_screen);
    lv_image_set_src(emblem, &jz_producer_image);
    lv_obj_align(emblem, LV_ALIGN_TOP_MID, 0, 120);
    lv_obj_fade_in(emblem, 230, 0);
    lv_obj_t *producer = center_label(ui.boot_screen, "ALVIN EDGE CLOUD", &jz_font_heading, INK, 216, 366);
    lv_obj_set_style_text_letter_space(producer, 2, 0);
    lv_obj_fade_in(producer, 230, 0);
    lv_obj_t *credit = center_label(ui.boot_screen, "出品", &jz_font_ui, MUTED, 266, 188);
    lv_obj_fade_in(credit, 200, 60);
    lv_obj_t *copyright = center_label(ui.boot_screen, "Copyright © 2026 ALVIN EDGE CLOUD.",
                                       &jz_font_ui, MUTED, 311, 342);
    lv_obj_fade_in(copyright, 200, 90);
    lv_obj_t *rights = center_label(ui.boot_screen, "All Rights Reserved.", &jz_font_ui, MUTED, 336, 264);
    lv_obj_fade_in(rights, 200, 90);

    lv_timer_t *next = lv_timer_create(show_boot_mark, 900, NULL);
    lv_timer_set_repeat_count(next, 1);
}
