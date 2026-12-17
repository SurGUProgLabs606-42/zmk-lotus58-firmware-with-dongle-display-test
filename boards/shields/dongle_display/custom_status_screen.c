/*
 * Copyright (c) 2024 The ZMK Contributors
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/display.h>
#include <zmk/endpoints.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/endpoint_changed.h>

#include "custom_status_screen.h"

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#ifndef ZMK_SPLIT_BLE_PERIPHERAL_COUNT
#define ZMK_SPLIT_BLE_PERIPHERAL_COUNT 2
#endif

#if ZMK_SPLIT_BLE_PERIPHERAL_COUNT < 1
#error "The dongle display needs at least one split peripheral"
#endif

struct battery_state {
	uint8_t source;
	uint8_t level;
	bool charging;
};

struct battery_history {
	uint8_t last_reported_level;
	uint8_t displayed_level;
	bool initialized;
	bool charging;
};

struct battery_widget {
	sys_snode_t node;
	lv_obj_t *obj;
};

static struct battery_history battery_histories[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static struct battery_widget battery_widget;
static lv_obj_t *battery_labels[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static lv_obj_t *battery_icons[ZMK_SPLIT_BLE_PERIPHERAL_COUNT];
static lv_obj_t *output_label;
static lv_color_t battery_icon_buffers[ZMK_SPLIT_BLE_PERIPHERAL_COUNT][5 * 8];
static sys_slist_t widgets = SYS_SLIST_STATIC_INIT(&widgets);

struct output_state {
	bool usb_selected;
};

static struct output_state output_status_get_state(const zmk_event_t *eh) {
	ARG_UNUSED(eh);
	return (struct output_state){
		.usb_selected = zmk_endpoints_selected().transport == ZMK_TRANSPORT_USB,
	};
}

static void output_status_update_cb(struct output_state state) {
	if (output_label != NULL) {
		lv_label_set_text(output_label, state.usb_selected ? "USB" : "BLE");
	}
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_output_status, struct output_state,
			    output_status_update_cb, output_status_get_state)
ZMK_SUBSCRIPTION(widget_output_status, zmk_endpoint_changed);

static void draw_battery_icon(lv_obj_t *canvas, uint8_t level, bool charging) {
	lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_COVER);

	if (charging) {
		/* A compact 5x8 lightning bolt, drawn in white on the black canvas. */
		static const uint8_t bolt_rows[8] = {
			0b00100, 0b01100, 0b01000, 0b11000,
			0b11100, 0b00100, 0b01100, 0b01000,
		};
		for (uint8_t y = 0; y < 8; y++) {
			for (uint8_t x = 0; x < 5; x++) {
				if (bolt_rows[y] & BIT(4 - x)) {
					lv_canvas_set_px(canvas, x, y, lv_color_white());
				}
			}
		}
		return;
	}

	/* Battery outline and a fill level, matching the original 5x8 indicator. */
	lv_canvas_set_px(canvas, 0, 0, lv_color_white());
	lv_canvas_set_px(canvas, 4, 0, lv_color_white());
	lv_draw_rect_dsc_t rect;
	lv_draw_rect_dsc_init(&rect);
	if (level <= 10) {
		rect.bg_opa = LV_OPA_COVER;
		rect.bg_color = lv_color_white();
	} else {
		rect.bg_opa = LV_OPA_TRANSP;
		rect.border_color = lv_color_white();
		rect.border_width = 1;
	}
	if (level <= 10) {
		lv_canvas_draw_rect(canvas, 1, 2, 3, 5, &rect);
	} else if (level <= 30) {
		lv_canvas_draw_rect(canvas, 1, 2, 3, 4, &rect);
	} else if (level <= 50) {
		lv_canvas_draw_rect(canvas, 1, 2, 3, 3, &rect);
	} else if (level <= 70) {
		lv_canvas_draw_rect(canvas, 1, 2, 3, 2, &rect);
	} else if (level <= 90) {
		lv_canvas_draw_rect(canvas, 1, 2, 3, 1, &rect);
	}
}

static void set_battery_row(struct battery_state state) {
	if (state.source >= ZMK_SPLIT_BLE_PERIPHERAL_COUNT ||
	    battery_labels[state.source] == NULL || battery_icons[state.source] == NULL) {
		return;
	}

	lv_label_set_text_fmt(battery_labels[state.source], "%c:%3u%%",
			      state.source == 0 ? 'L' : 'R', state.level);
	draw_battery_icon(battery_icons[state.source], state.level, state.charging);
}

static void battery_status_update_cb(struct battery_state state) {
	struct battery_widget *widget;
	SYS_SLIST_FOR_EACH_CONTAINER(&widgets, widget, node) {
		set_battery_row(state);
	}
}

static struct battery_state battery_status_get_state(const zmk_event_t *eh) {
	const struct zmk_peripheral_battery_state_changed *event =
		as_zmk_peripheral_battery_state_changed(eh);
	if (event == NULL || event->source >= ZMK_SPLIT_BLE_PERIPHERAL_COUNT) {
		return (struct battery_state){ .source = ZMK_SPLIT_BLE_PERIPHERAL_COUNT };
	}

	struct battery_history *history = &battery_histories[event->source];
	uint8_t reported = MIN(event->state_of_charge, 100);

	if (!history->initialized) {
		history->initialized = true;
		history->last_reported_level = reported;
		history->displayed_level = reported;
		/* At boot, 100% is the only signal available if USB was already plugged in. */
		history->charging = (reported == 100);
	} else if (reported == 100 && history->last_reported_level < 100) {
		/* USB power makes this board's voltage reading jump to 100%. Keep the */
		/* last battery value while that USB-powered reading is present. */
		history->charging = true;
	} else if (history->charging && reported < 100) {
		/* Unplugging returns the ADC reading to the battery voltage. */
		history->charging = false;
		history->displayed_level = reported;
	} else if (!history->charging) {
		history->displayed_level = reported;
	}

	history->last_reported_level = reported;
	return (struct battery_state){
		.source = event->source,
		.level = history->displayed_level,
		.charging = history->charging,
	};
}

ZMK_DISPLAY_WIDGET_LISTENER(widget_split_battery_status, struct battery_state,
			    battery_status_update_cb, battery_status_get_state)
ZMK_SUBSCRIPTION(widget_split_battery_status, zmk_peripheral_battery_state_changed);

static int zmk_widget_dongle_battery_status_init(struct battery_widget *widget, lv_obj_t *parent) {
	widget->obj = lv_obj_create(parent);
	lv_obj_set_size(widget->obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(widget->obj, LV_OPA_TRANSP, LV_PART_MAIN);
	lv_obj_set_style_border_width(widget->obj, 0, LV_PART_MAIN);
	lv_obj_set_style_pad_all(widget->obj, 0, LV_PART_MAIN);

	for (uint8_t i = 0; i < ZMK_SPLIT_BLE_PERIPHERAL_COUNT; i++) {
		lv_obj_t *label = lv_label_create(widget->obj);
		lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
		lv_obj_set_style_text_font(label, &lv_font_unscii_8, LV_PART_MAIN);
		lv_obj_align(label, LV_ALIGN_TOP_LEFT, 58, i * 12);
		lv_label_set_text_fmt(label, "%c: --%%", i == 0 ? 'L' : 'R');
		battery_labels[i] = label;

		lv_obj_t *icon = lv_canvas_create(widget->obj);
		lv_canvas_set_buffer(icon, battery_icon_buffers[i], 5, 8, LV_IMG_CF_TRUE_COLOR);
		lv_obj_align(icon, LV_ALIGN_TOP_LEFT, 102, i * 12);
		battery_icons[i] = icon;
		draw_battery_icon(icon, 0, false);
	}

	sys_slist_append(&widgets, &widget->node);
	widget_split_battery_status_init();
	return 0;
}

static lv_obj_t *zmk_widget_dongle_battery_status_obj(struct battery_widget *widget) {
	return widget->obj;
}

lv_obj_t *zmk_display_status_screen(void) {
	lv_obj_t *screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(screen, lv_color_black(), LV_PART_MAIN);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_border_width(screen, 0, LV_PART_MAIN);
	lv_obj_set_style_pad_all(screen, 0, LV_PART_MAIN);

	lv_obj_t *usb_label = lv_label_create(screen);
	output_label = usb_label;
	lv_obj_set_style_text_color(usb_label, lv_color_white(), LV_PART_MAIN);
	lv_obj_set_style_text_font(usb_label, &lv_font_unscii_8, LV_PART_MAIN);
	lv_obj_align(usb_label, LV_ALIGN_TOP_LEFT, 2, 1);
	output_status_update_cb(output_status_get_state(NULL));
	widget_output_status_init();

	zmk_widget_dongle_battery_status_init(&battery_widget, screen);
	lv_obj_align(zmk_widget_dongle_battery_status_obj(&battery_widget),
		     LV_ALIGN_TOP_LEFT, 0, 0);
	return screen;
}
