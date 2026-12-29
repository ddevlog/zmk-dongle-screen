/*
 * Copyright (c) 2020 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <zmk/display.h>
#include "layer_status.h"
#include <zmk/events/layer_state_changed.h>
#include <zmk/event_manager.h>
#include <zmk/endpoints.h>
#include <zmk/keymap.h>

static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

struct layer_status_state
{
    uint8_t index;
    const char *label;
};

static void set_layer_symbol(struct zmk_widget_layer_status *widget, struct layer_status_state state)
{
    lv_label_set_text_fmt(widget->index_label, "LAYER %d", state.index);

    if (state.label == NULL)
    {
        lv_label_set_text_fmt(widget->name_label, "%d", state.index);
    }
    else
    {
        lv_label_set_text(widget->name_label, state.label);
    }
}

static void layer_status_update_cb(struct layer_status_state state)
{
    struct zmk_widget_layer_status *widget;
    SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) { set_layer_symbol(widget, state); }
}

static struct layer_status_state layer_status_get_state(const zmk_event_t *eh)
{
    uint8_t index = zmk_keymap_highest_layer_active();
    return (struct layer_status_state){
        .index = index,
        .label = zmk_keymap_layer_name(index)};
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_layer_status, struct layer_status_state, layer_status_update_cb,
                            layer_status_get_state)

ZMK_SUBSCRIPTION(widget_layer_status, zmk_layer_state_changed);

// Layer card: rounded navy card with "LAYER n", the big layer name
// and a small accent underline.
int zmk_widget_layer_status_init(struct zmk_widget_layer_status *widget, lv_obj_t *parent)
{
    widget->obj = lv_obj_create(parent);
    lv_obj_set_size(widget->obj, 220, 110);
    lv_obj_set_style_bg_color(widget->obj, lv_color_hex(0x1D254E), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(widget->obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(widget->obj, 14, LV_PART_MAIN);
    lv_obj_set_style_border_width(widget->obj, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(widget->obj, 0, LV_PART_MAIN);
    lv_obj_clear_flag(widget->obj, LV_OBJ_FLAG_SCROLLABLE);

    widget->index_label = lv_label_create(widget->obj);
    lv_label_set_text(widget->index_label, "LAYER 0");
    lv_obj_set_style_text_font(widget->index_label, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(widget->index_label, lv_color_hex(0x7C89C0), 0);
    lv_obj_align(widget->index_label, LV_ALIGN_TOP_MID, 0, 12);

    widget->name_label = lv_label_create(widget->obj);
    lv_label_set_text(widget->name_label, "");
    lv_obj_set_style_text_font(widget->name_label, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(widget->name_label, lv_color_hex(0xE0E7FF), 0);
    lv_obj_align(widget->name_label, LV_ALIGN_CENTER, 0, -4);

    lv_obj_t *underline = lv_obj_create(widget->obj);
    lv_obj_set_size(underline, 40, 3);
    lv_obj_set_style_bg_color(underline, lv_color_hex(0x5B8CFF), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(underline, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(underline, 2, LV_PART_MAIN);
    lv_obj_set_style_border_width(underline, 0, LV_PART_MAIN);
    lv_obj_clear_flag(underline, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(underline, LV_ALIGN_BOTTOM_MID, 0, -12);

    sys_slist_append(&widgets, &widget->node);

    widget_layer_status_init();
    return 0;
}

lv_obj_t *zmk_widget_layer_status_obj(struct zmk_widget_layer_status *widget)
{
    return widget->obj;
}