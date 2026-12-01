// SPDX-License-Identifier: Apache-2.0
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "jz_ui.h"

enum { EDGE = 466, ACCEPT_X = 304, REJECT_X = 162, BUTTON_Y = 360, NO_EVENT = -1 };

static uint16_t frame[EDGE * EDGE];
static lv_point_t point;
static lv_indev_state_t input_state;
static int last_event = NO_EVENT;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    (void)area;
    (void)pixels;
    lv_display_flush_ready(display);
}

static void read_pointer(lv_indev_t *input, lv_indev_data_t *data)
{
    (void)input;
    data->point = point;
    data->state = input_state;
}

static void on_event(jz_ui_event_t event, void *context)
{
    assert(context == &last_event);
    last_event = event;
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
    pointer_at(x, y, LV_INDEV_STATE_PRESSED);
    pointer_at(x, y, LV_INDEV_STATE_RELEASED);
    assert(last_event == expected);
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

static void save_pairing_preview(const char *path)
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
    assert(visible("ALVIN EDGE CLOUD"));
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_PRESSED);
    state->pairing_pending = true;
    state->pairing_token = 1;
    state->pairing_number = 7;
    jz_ui_set_state(state);
    last_event = NO_EVENT;
    pointer_at(ACCEPT_X, BUTTON_Y, LV_INDEV_STATE_RELEASED);
    assert(last_event == NO_EVENT);
    assert(visible("000007") && visible("号码相同才确认") && !visible("开始"));
    if (preview) {
        save_pairing_preview(preview);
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
    assert(last_event == NO_EVENT && !visible("100000") && visible("开始"));
    tap(ACCEPT_X, BUTTON_Y, JZ_UI_EVT_START);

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
    assert(visible("駅□です。") && visible("全文见 iPhone"));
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
    puts("Bounded UTF-8 and repeated updates, pairing changes and page recovery passed");
}

int main(int argc, char **argv)
{
    lv_init();
    lv_display_t *display = lv_display_create(EDGE, EDGE);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, frame, NULL, sizeof(frame), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush);
    lv_indev_t *input = lv_indev_create();
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, display);
    lv_indev_set_read_cb(input, read_pointer);
    jz_ui_init(on_event, &last_event);
    tick(16);

    jz_ui_state_t state = {.battery_percent = -1};
    pairing_cases(&state, input, argc > 1 ? argv[1] : NULL);
    repeat_cases(&state);

    lv_indev_delete(input);
    lv_display_delete(display);
    tick(120);
    lv_deinit();
    return 0;
}
