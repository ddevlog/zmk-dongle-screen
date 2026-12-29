#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zmk/hid.h>
#include <zmk/hid_indicators.h>
#include <lvgl.h>
#include "mod_status.h"

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

// Text labels instead of icons: dim when inactive, bright when active.
static const char *mod_names[MOD_STATUS_COUNT] = {"CAPS", "CTRL", "SHIFT", "ALT", "GUI"};

// HID LED report bit for Caps Lock (Num=0x01, Caps=0x02, Scroll=0x04)
#define INDICATOR_CAPS_LOCK 0x02

static void update_mod_status(struct zmk_widget_mod_status *widget)
{
    uint8_t mods = zmk_hid_get_keyboard_report()->body.modifiers;
    uint8_t indicators = zmk_hid_indicators_get_current_profile();

    bool active[MOD_STATUS_COUNT] = {
        (indicators & INDICATOR_CAPS_LOCK) != 0,
        (mods & (MOD_LCTL | MOD_RCTL)) != 0,
        (mods & (MOD_LSFT | MOD_RSFT)) != 0,
        (mods & (MOD_LALT | MOD_RALT)) != 0,
        (mods & (MOD_LGUI | MOD_RGUI)) != 0,
    };

    for (int i = 0; i < MOD_STATUS_COUNT; i++)
    {
        lv_obj_set_style_text_color(widget->labels[i],
                                    active[i] ? lv_color_hex(0x1A1A1A) : lv_color_hex(0x9A968C), 0);
        lv_obj_set_style_border_color(widget->labels[i],
                                      active[i] ? lv_color_hex(0x1A1A1A) : lv_color_hex(0xDDD8CC), 0);
    }
}

static void mod_status_timer_cb(struct k_timer *timer)
{
    struct zmk_widget_mod_status *widget = k_timer_user_data_get(timer);
    update_mod_status(widget);
}

static struct k_timer mod_status_timer;

int zmk_widget_mod_status_init(struct zmk_widget_mod_status *widget, lv_obj_t *parent)
{
    widget->obj = lv_obj_create(parent);
    lv_obj_set_size(widget->obj, 260, 26);
    lv_obj_set_style_bg_opa(widget->obj, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget->obj, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget->obj, 0, LV_PART_MAIN);
    lv_obj_clear_flag(widget->obj, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < MOD_STATUS_COUNT; i++)
    {
        widget->labels[i] = lv_label_create(widget->obj);
        lv_label_set_text(widget->labels[i], mod_names[i]);
        lv_obj_set_style_text_font(widget->labels[i], &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_color(widget->labels[i], lv_color_hex(0x9A968C), 0);
        lv_obj_set_style_border_width(widget->labels[i], 1, 0);
        lv_obj_set_style_border_color(widget->labels[i], lv_color_hex(0xDDD8CC), 0);
        lv_obj_set_style_radius(widget->labels[i], 4, 0);
        lv_obj_set_style_pad_hor(widget->labels[i], 6, 0);
        lv_obj_set_style_pad_ver(widget->labels[i], 3, 0);
        lv_obj_set_style_bg_opa(widget->labels[i], LV_OPA_TRANSP, 0);
        // Evenly spread the five boxed labels across the 260 px row
        lv_obj_align(widget->labels[i], LV_ALIGN_TOP_MID, -104 + i * 52, 0);
    }

    k_timer_init(&mod_status_timer, mod_status_timer_cb, NULL);
    k_timer_user_data_set(&mod_status_timer, widget);
    k_timer_start(&mod_status_timer, K_MSEC(100), K_MSEC(100));

    return 0;
}

lv_obj_t *zmk_widget_mod_status_obj(struct zmk_widget_mod_status *widget)
{
    return widget->obj;
}