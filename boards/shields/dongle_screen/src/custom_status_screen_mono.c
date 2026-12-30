/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include "custom_status_screen.h"

// "Minimal mono / terminal" theme: pure black, phosphor green + white,
// outlined battery bars. Selected via CONFIG_DONGLE_SCREEN_THEME_MONO.
// All LVGL updates run on the display workqueue via ZMK_DISPLAY_WIDGET_LISTENER.
#if CONFIG_DONGLE_SCREEN_THEME_MONO

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>

#include <zmk/display.h>
#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/modifiers_state_changed.h>
#include <zmk/events/hid_indicators_changed.h>
#include <zmk/keymap.h>
#include <zmk/endpoints.h>
#include <zmk/ble.h>
#include <zmk/usb.h>
#include <zmk/hid.h>
#include <zmk/hid_indicators.h>
#include <zmk/split/central.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define M_BG    lv_color_hex(0x000000)
#define M_GREEN lv_color_hex(0x39FF5A)
#define M_WHITE lv_color_hex(0xFFFFFF)
#define M_GRAY  lv_color_hex(0x666666)
#define M_DIM   lv_color_hex(0x2A2A2A)
#define M_RED   lv_color_hex(0xFF4040)

#define M_MOD_COUNT 5
static const char *m_mod_names[M_MOD_COUNT] = {"CAPS", "CTRL", "SHIFT", "ALT", "GUI"};

static lv_obj_t *m_index_label;
static lv_obj_t *m_name_label;
static lv_obj_t *m_out_label;
static lv_obj_t *m_mod_label[M_MOD_COUNT];
static lv_obj_t *m_batt_label[2];
static lv_obj_t *m_bar[2];

#if IS_ENABLED(CONFIG_ZMK_DONGLE_DISPLAY_DONGLE_BATTERY)
#define M_SRC_OFFSET 1
#else
#define M_SRC_OFFSET 0
#endif

/* ---- layer ---- */
struct m_layer_state { uint8_t index; const char *label; };
static struct m_layer_state m_layer_get_state(const zmk_event_t *eh)
{
    uint8_t idx = zmk_keymap_highest_layer_active();
    return (struct m_layer_state){ .index = idx, .label = zmk_keymap_layer_name(idx) };
}
static void m_layer_update(struct m_layer_state s)
{
    lv_label_set_text_fmt(m_index_label, "LAYER %d", s.index);
    if (s.label) lv_label_set_text(m_name_label, s.label);
    else lv_label_set_text_fmt(m_name_label, "%d", s.index);
}
ZMK_DISPLAY_WIDGET_LISTENER(m_layer, struct m_layer_state, m_layer_update, m_layer_get_state);
ZMK_SUBSCRIPTION(m_layer, zmk_layer_state_changed);

/* ---- battery bars ---- */
struct m_batt_state { uint8_t source; uint8_t level; };
static struct m_batt_state m_batt_get_state(const zmk_event_t *eh)
{
    const struct zmk_peripheral_battery_state_changed *ev =
        as_zmk_peripheral_battery_state_changed(eh);
    if (ev) return (struct m_batt_state){ .source = ev->source, .level = ev->state_of_charge };
    return (struct m_batt_state){ .source = 0, .level = 0 };
}
static void m_batt_update(struct m_batt_state s)
{
    int i = s.source - M_SRC_OFFSET;
    if (i < 0 || i > 1) return;
    const char *name = i == 0 ? "LEFT" : "RIGHT";
    if (s.level < 1) {
        lv_label_set_text_fmt(m_batt_label[i], "%s  X", name);
        lv_obj_set_style_text_color(m_batt_label[i], M_RED, 0);
        lv_obj_set_style_bg_color(m_bar[i], M_RED, LV_PART_INDICATOR);
        lv_bar_set_value(m_bar[i], 0, LV_ANIM_OFF);
    } else {
        lv_label_set_text_fmt(m_batt_label[i], "%s  %u%%", name, s.level);
        lv_obj_set_style_text_color(m_batt_label[i], M_GREEN, 0);
        lv_obj_set_style_bg_color(m_bar[i], M_GREEN, LV_PART_INDICATOR);
        lv_bar_set_value(m_bar[i], s.level, LV_ANIM_OFF);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(m_batt, struct m_batt_state, m_batt_update, m_batt_get_state);
ZMK_SUBSCRIPTION(m_batt, zmk_peripheral_battery_state_changed);

/* ---- output ---- */
struct m_out_state { bool usb; bool ready; bool connected; int profile; };
static struct m_out_state m_out_get_state(const zmk_event_t *eh)
{
    struct zmk_endpoint_instance ep = zmk_endpoints_selected();
    return (struct m_out_state){
        .usb = ep.transport == ZMK_TRANSPORT_USB,
        .ready = zmk_usb_is_hid_ready(),
        .connected = zmk_ble_active_profile_is_connected(),
        .profile = zmk_ble_active_profile_index(),
    };
}
static void m_out_update(struct m_out_state s)
{
    if (s.usb) {
        lv_label_set_text(m_out_label, s.ready ? "USB" : "USB!");
        lv_obj_set_style_text_color(m_out_label, s.ready ? M_GREEN : M_RED, 0);
    } else {
        lv_label_set_text_fmt(m_out_label, "BT %d", s.profile + 1);
        lv_obj_set_style_text_color(m_out_label, s.connected ? M_GREEN : M_GRAY, 0);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(m_out, struct m_out_state, m_out_update, m_out_get_state);
ZMK_SUBSCRIPTION(m_out, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(m_out, zmk_ble_active_profile_changed);
ZMK_SUBSCRIPTION(m_out, zmk_usb_conn_state_changed);

/* ---- modifiers ---- */
struct m_mod_state { uint8_t mods; uint8_t ind; };
static struct m_mod_state m_mod_get_state(const zmk_event_t *eh)
{
    return (struct m_mod_state){
        .mods = zmk_hid_get_keyboard_report()->body.modifiers,
        .ind = zmk_hid_indicators_get_current_profile(),
    };
}
static void m_mod_update(struct m_mod_state s)
{
    bool active[M_MOD_COUNT] = {
        (s.ind & 0x02) != 0,
        (s.mods & (MOD_LCTL | MOD_RCTL)) != 0,
        (s.mods & (MOD_LSFT | MOD_RSFT)) != 0,
        (s.mods & (MOD_LALT | MOD_RALT)) != 0,
        (s.mods & (MOD_LGUI | MOD_RGUI)) != 0,
    };
    for (int i = 0; i < M_MOD_COUNT; i++) {
        lv_obj_set_style_text_color(m_mod_label[i], active[i] ? M_GREEN : M_GRAY, 0);
        lv_obj_set_style_border_color(m_mod_label[i], active[i] ? M_GREEN : M_DIM, 0);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(m_mod, struct m_mod_state, m_mod_update, m_mod_get_state);
ZMK_SUBSCRIPTION(m_mod, zmk_modifiers_state_changed);
ZMK_SUBSCRIPTION(m_mod, zmk_hid_indicators_changed);

static struct k_work_delayable m_mod_poll_work;
static void m_mod_poll_cb(struct k_work *work)
{
    m_mod_update(m_mod_get_state(NULL));
    k_work_schedule_for_queue(zmk_display_work_q(), &m_mod_poll_work, K_MSEC(100));
}

lv_obj_t *zmk_display_status_screen()
{
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen, M_BG, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_coord_t cx = lv_obj_get_width(screen) / 2;

    /* top row */
    lv_obj_t *nl = lv_label_create(screen);
    lv_label_set_text(nl, CONFIG_DONGLE_SCREEN_NAME_LABEL);
    lv_obj_set_style_text_font(nl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(nl, M_GREEN, 0);
    lv_obj_set_pos(nl, cx - 110, 10);
    m_out_label = lv_label_create(screen);
    lv_label_set_text(m_out_label, "");
    lv_obj_set_style_text_font(m_out_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(m_out_label, M_GREEN, 0);
    lv_obj_align(m_out_label, LV_ALIGN_TOP_RIGHT, -(cx - 110), 10);

    lv_obj_t *div = lv_obj_create(screen);
    lv_obj_set_size(div, 220, 1);
    lv_obj_set_style_bg_color(div, M_DIM, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(div, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(div, 0, LV_PART_MAIN);
    lv_obj_align(div, LV_ALIGN_TOP_MID, 0, 36);

    /* layer */
    m_index_label = lv_label_create(screen);
    lv_label_set_text(m_index_label, "LAYER 0");
    lv_obj_set_style_text_font(m_index_label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(m_index_label, M_GREEN, 0);
    lv_obj_align(m_index_label, LV_ALIGN_TOP_MID, 0, 56);
    m_name_label = lv_label_create(screen);
    lv_label_set_text(m_name_label, "");
    lv_obj_set_style_text_font(m_name_label, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(m_name_label, M_WHITE, 0);
    lv_obj_align(m_name_label, LV_ALIGN_TOP_MID, 0, 78);

    /* modifiers boxed */
    for (int i = 0; i < M_MOD_COUNT; i++) {
        m_mod_label[i] = lv_label_create(screen);
        lv_label_set_text(m_mod_label[i], m_mod_names[i]);
        lv_obj_set_style_text_font(m_mod_label[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(m_mod_label[i], M_GRAY, 0);
        lv_obj_set_style_border_width(m_mod_label[i], 1, 0);
        lv_obj_set_style_border_color(m_mod_label[i], M_DIM, 0);
        lv_obj_set_style_radius(m_mod_label[i], 3, 0);
        lv_obj_set_style_pad_hor(m_mod_label[i], 5, 0);
        lv_obj_set_style_pad_ver(m_mod_label[i], 3, 0);
        lv_obj_set_style_bg_opa(m_mod_label[i], LV_OPA_TRANSP, 0);
        lv_obj_align(m_mod_label[i], LV_ALIGN_TOP_MID, -92 + i * 46, 140);
    }

    /* battery outlined bars */
    for (int i = 0; i < 2; i++) {
        lv_coord_t x = cx - 110 + i * 120;
        m_batt_label[i] = lv_label_create(screen);
        lv_label_set_text(m_batt_label[i], i == 0 ? "LEFT  --" : "RIGHT  --");
        lv_obj_set_style_text_font(m_batt_label[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(m_batt_label[i], M_GREEN, 0);
        lv_obj_set_pos(m_batt_label[i], x, 196);
        m_bar[i] = lv_bar_create(screen);
        lv_obj_set_size(m_bar[i], 100, 10);
        lv_obj_set_pos(m_bar[i], x, 214);
        lv_bar_set_range(m_bar[i], 0, 100);
        lv_bar_set_value(m_bar[i], 0, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(m_bar[i], M_BG, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(m_bar[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(m_bar[i], 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(m_bar[i], M_GREEN, LV_PART_MAIN);
        lv_obj_set_style_radius(m_bar[i], 2, LV_PART_MAIN);
        lv_obj_set_style_pad_all(m_bar[i], 2, LV_PART_MAIN);
        lv_obj_set_style_bg_color(m_bar[i], M_GREEN, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(m_bar[i], LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(m_bar[i], 1, LV_PART_INDICATOR);
    }

    m_layer_init();
    m_batt_init();
    m_out_init();
    m_mod_init();
    k_work_init_delayable(&m_mod_poll_work, m_mod_poll_cb);
    k_work_schedule_for_queue(zmk_display_work_q(), &m_mod_poll_work, K_MSEC(100));

    return screen;
}

#endif /* CONFIG_DONGLE_SCREEN_THEME_MONO */