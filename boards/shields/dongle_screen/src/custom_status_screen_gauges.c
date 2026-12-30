/*
 * Copyright (c) 2024 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include "custom_status_screen.h"

// Dark "gauges" theme: graphite background, amber accent, ring battery
// indicators. Selected via CONFIG_DONGLE_SCREEN_THEME_GAUGES; otherwise the
// light paper screen (custom_status_screen.c) is used.
// All LVGL updates go through ZMK_DISPLAY_WIDGET_LISTENER so they run on the
// display workqueue (LVGL is not thread-safe).
#if CONFIG_DONGLE_SCREEN_THEME_GAUGES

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

#define G_BG      lv_color_hex(0x101418)
#define G_CARD    lv_color_hex(0x1E242B)
#define G_INK     lv_color_hex(0xFFFFFF)
#define G_GRAY    lv_color_hex(0x8A949E)
#define G_AMBER   lv_color_hex(0xF5A623)
#define G_RED     lv_color_hex(0xE05050)

#define G_MOD_COUNT 5
static const char *g_mod_names[G_MOD_COUNT] = {"CAPS", "CTRL", "SHIFT", "ALT", "GUI"};

static lv_obj_t *g_index_label;
static lv_obj_t *g_name_label;
static lv_obj_t *g_out_label;
static lv_obj_t *g_mod_dot[G_MOD_COUNT];
static lv_obj_t *g_mod_label[G_MOD_COUNT];
static lv_obj_t *g_arc[2];
static lv_obj_t *g_pct[2];

#if IS_ENABLED(CONFIG_ZMK_DONGLE_DISPLAY_DONGLE_BATTERY)
#define G_SRC_OFFSET 1
#else
#define G_SRC_OFFSET 0
#endif

static void g_style_card(lv_obj_t *o, lv_coord_t r)
{
    lv_obj_set_style_bg_color(o, G_CARD, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(o, r, LV_PART_MAIN);
    lv_obj_set_style_border_width(o, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o, 0, LV_PART_MAIN);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

/* ---- layer ---- */
struct g_layer_state { uint8_t index; const char *label; };
static struct g_layer_state g_layer_get_state(const zmk_event_t *eh)
{
    uint8_t idx = zmk_keymap_highest_layer_active();
    return (struct g_layer_state){ .index = idx, .label = zmk_keymap_layer_name(idx) };
}
static void g_layer_update(struct g_layer_state s)
{
    lv_label_set_text_fmt(g_index_label, "LAYER %d", s.index);
    if (s.label) lv_label_set_text(g_name_label, s.label);
    else lv_label_set_text_fmt(g_name_label, "%d", s.index);
}
ZMK_DISPLAY_WIDGET_LISTENER(g_layer, struct g_layer_state, g_layer_update, g_layer_get_state);
ZMK_SUBSCRIPTION(g_layer, zmk_layer_state_changed);

/* ---- battery rings ---- */
struct g_batt_state { uint8_t source; uint8_t level; };
static struct g_batt_state g_batt_get_state(const zmk_event_t *eh)
{
    const struct zmk_peripheral_battery_state_changed *ev =
        as_zmk_peripheral_battery_state_changed(eh);
    if (ev) return (struct g_batt_state){ .source = ev->source, .level = ev->state_of_charge };
    return (struct g_batt_state){ .source = 0, .level = 0 };
}
static void g_batt_update(struct g_batt_state s)
{
    int i = s.source - G_SRC_OFFSET;
    if (i < 0 || i > 1) return;
    if (s.level < 1) {
        lv_label_set_text(g_pct[i], "X");
        lv_obj_set_style_text_color(g_pct[i], G_RED, 0);
        lv_obj_set_style_arc_color(g_arc[i], G_RED, LV_PART_INDICATOR);
        lv_arc_set_value(g_arc[i], 0);
        lv_arc_set_angles(g_arc[i], 135, 135);
    } else {
        lv_label_set_text_fmt(g_pct[i], "%u%%", s.level);
        lv_obj_set_style_text_color(g_pct[i], (s.level <= 10) ? G_AMBER : G_INK, 0);
        lv_obj_set_style_arc_color(g_arc[i], G_AMBER, LV_PART_INDICATOR);
        lv_arc_set_value(g_arc[i], s.level);
        lv_arc_set_angles(g_arc[i], 135, 135 + (s.level * 270) / 100);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(g_batt, struct g_batt_state, g_batt_update, g_batt_get_state);
ZMK_SUBSCRIPTION(g_batt, zmk_peripheral_battery_state_changed);

/* ---- output ---- */
struct g_out_state { bool usb; bool ready; bool connected; int profile; };
static struct g_out_state g_out_get_state(const zmk_event_t *eh)
{
    struct zmk_endpoint_instance ep = zmk_endpoints_selected();
    return (struct g_out_state){
        .usb = ep.transport == ZMK_TRANSPORT_USB,
        .ready = zmk_usb_is_hid_ready(),
        .connected = zmk_ble_active_profile_is_connected(),
        .profile = zmk_ble_active_profile_index(),
    };
}
static void g_out_update(struct g_out_state s)
{
    if (s.usb) {
        lv_label_set_text(g_out_label, s.ready ? "USB" : "USB!");
        lv_obj_set_style_text_color(g_out_label, s.ready ? G_AMBER : G_RED, 0);
    } else {
        lv_label_set_text_fmt(g_out_label, "BT %d", s.profile + 1);
        lv_obj_set_style_text_color(g_out_label, s.connected ? G_AMBER : G_GRAY, 0);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(g_out, struct g_out_state, g_out_update, g_out_get_state);
ZMK_SUBSCRIPTION(g_out, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(g_out, zmk_ble_active_profile_changed);
ZMK_SUBSCRIPTION(g_out, zmk_usb_conn_state_changed);

/* ---- modifiers ---- */
struct g_mod_state { uint8_t mods; uint8_t ind; };
static struct g_mod_state g_mod_get_state(const zmk_event_t *eh)
{
    return (struct g_mod_state){
        .mods = zmk_hid_get_keyboard_report()->body.modifiers,
        .ind = zmk_hid_indicators_get_current_profile(),
    };
}
static void g_mod_update(struct g_mod_state s)
{
    bool active[G_MOD_COUNT] = {
        (s.ind & 0x02) != 0,
        (s.mods & (MOD_LCTL | MOD_RCTL)) != 0,
        (s.mods & (MOD_LSFT | MOD_RSFT)) != 0,
        (s.mods & (MOD_LALT | MOD_RALT)) != 0,
        (s.mods & (MOD_LGUI | MOD_RGUI)) != 0,
    };
    for (int i = 0; i < G_MOD_COUNT; i++) {
        lv_obj_set_style_bg_color(g_mod_dot[i], active[i] ? G_AMBER : G_BG, LV_PART_MAIN);
        lv_obj_set_style_border_color(g_mod_dot[i], active[i] ? G_AMBER : G_GRAY, LV_PART_MAIN);
        lv_obj_set_style_text_color(g_mod_label[i], active[i] ? G_INK : G_GRAY, 0);
    }
}
ZMK_DISPLAY_WIDGET_LISTENER(g_mod, struct g_mod_state, g_mod_update, g_mod_get_state);
ZMK_SUBSCRIPTION(g_mod, zmk_modifiers_state_changed);
ZMK_SUBSCRIPTION(g_mod, zmk_hid_indicators_changed);

lv_obj_t *zmk_display_status_screen()
{
    lv_obj_t *screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(screen, G_BG, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_coord_t cx = lv_obj_get_width(screen) / 2;

    /* top pills */
    lv_obj_t *name_pill = lv_obj_create(screen);
    g_style_card(name_pill, 6);
    lv_obj_set_size(name_pill, 90, 24);
    lv_obj_set_pos(name_pill, cx - 110, 8);
    lv_obj_t *nl = lv_label_create(name_pill);
    lv_label_set_text(nl, CONFIG_DONGLE_SCREEN_NAME_LABEL);
    lv_obj_set_style_text_font(nl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(nl, G_INK, 0);
    lv_obj_center(nl);

    lv_obj_t *out_pill = lv_obj_create(screen);
    g_style_card(out_pill, 6);
    lv_obj_set_size(out_pill, 70, 24);
    lv_obj_set_pos(out_pill, cx + 40, 8);
    g_out_label = lv_label_create(out_pill);
    lv_label_set_text(g_out_label, "");
    lv_obj_set_style_text_font(g_out_label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(g_out_label, G_AMBER, 0);
    lv_obj_center(g_out_label);

    /* layer card */
    lv_obj_t *card = lv_obj_create(screen);
    g_style_card(card, 12);
    lv_obj_set_size(card, 220, 100);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 40);
    g_index_label = lv_label_create(card);
    lv_label_set_text(g_index_label, "LAYER 0");
    lv_obj_set_style_text_font(g_index_label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(g_index_label, G_GRAY, 0);
    lv_obj_align(g_index_label, LV_ALIGN_TOP_MID, 0, 10);
    g_name_label = lv_label_create(card);
    lv_label_set_text(g_name_label, "");
    lv_obj_set_style_text_font(g_name_label, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(g_name_label, G_INK, 0);
    lv_obj_align(g_name_label, LV_ALIGN_CENTER, 0, -4);
    lv_obj_t *lay = lv_label_create(card);
    lv_label_set_text(lay, "QWERTY");
    lv_obj_set_style_text_font(lay, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(lay, G_AMBER, 0);
    lv_obj_align(lay, LV_ALIGN_BOTTOM_MID, 0, -10);

    /* modifier dots */
    for (int i = 0; i < G_MOD_COUNT; i++) {
        lv_coord_t x = cx - 88 + i * 44;
        g_mod_dot[i] = lv_obj_create(screen);
        lv_obj_set_size(g_mod_dot[i], 10, 10);
        lv_obj_set_pos(g_mod_dot[i], x - 5, 150);
        lv_obj_set_style_radius(g_mod_dot[i], LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_bg_color(g_mod_dot[i], G_BG, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(g_mod_dot[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(g_mod_dot[i], 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(g_mod_dot[i], G_GRAY, LV_PART_MAIN);
        lv_obj_clear_flag(g_mod_dot[i], LV_OBJ_FLAG_SCROLLABLE);
        g_mod_label[i] = lv_label_create(screen);
        lv_label_set_text(g_mod_label[i], g_mod_names[i]);
        lv_obj_set_style_text_font(g_mod_label[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(g_mod_label[i], G_GRAY, 0);
        lv_obj_align_to(g_mod_label[i], g_mod_dot[i], LV_ALIGN_OUT_BOTTOM_MID, 0, 4);
    }

    /* battery rings */
    for (int i = 0; i < 2; i++) {
        lv_coord_t x = cx - 55 + i * 110;
        g_arc[i] = lv_arc_create(screen);
        lv_obj_set_size(g_arc[i], 56, 56);
        lv_obj_set_pos(g_arc[i], x - 28, 172);
        lv_arc_set_range(g_arc[i], 0, 100);
        lv_arc_set_value(g_arc[i], 0);
        lv_arc_set_bg_angles(g_arc[i], 135, 45);
        lv_obj_set_style_arc_color(g_arc[i], G_CARD, LV_PART_MAIN);
        lv_obj_set_style_arc_width(g_arc[i], 6, LV_PART_MAIN);
        lv_obj_set_style_arc_color(g_arc[i], G_AMBER, LV_PART_INDICATOR);
        lv_obj_set_style_arc_width(g_arc[i], 6, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(g_arc[i], true, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(g_arc[i], LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_pad_all(g_arc[i], 0, LV_PART_KNOB);
        lv_obj_clear_flag(g_arc[i], LV_OBJ_FLAG_CLICKABLE);
        g_pct[i] = lv_label_create(g_arc[i]);
        lv_label_set_text(g_pct[i], "--");
        lv_obj_set_style_text_font(g_pct[i], &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(g_pct[i], G_INK, 0);
        lv_obj_align(g_pct[i], LV_ALIGN_CENTER, 0, -4);
        lv_obj_t *bl = lv_label_create(g_arc[i]);
        lv_label_set_text(bl, i == 0 ? "LEFT" : "RIGHT");
        lv_obj_set_style_text_font(bl, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(bl, G_GRAY, 0);
        lv_obj_align(bl, LV_ALIGN_BOTTOM_MID, 0, -8);
    }

    g_layer_init();
    g_batt_init();
    g_out_init();
    g_mod_init();

    return screen;
}

#endif /* CONFIG_DONGLE_SCREEN_THEME_GAUGES */