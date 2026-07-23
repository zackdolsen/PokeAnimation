#include <pebble.h>
#include "clock.h"

static TextLayer *s_time_layer;
static Layer *s_parent_layer;
static ClockMinuteHandler s_minute_handler;

static void prv_update_time(struct tm *tick_time) {
  static char buffer[16];
  strftime(buffer, sizeof(buffer), clock_is_24h_style() ? "%H:%M" : "%I:%M", tick_time);
  text_layer_set_text(s_time_layer, buffer);
}

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  prv_update_time(tick_time);
  if (s_minute_handler) {
    s_minute_handler();
  }
}

void clock_init(Layer *parent_layer) {
  s_parent_layer = parent_layer;
  GRect bounds = layer_get_bounds(parent_layer);

  s_time_layer = text_layer_create(GRect(0, 8, bounds.size.w, 50));
  text_layer_set_font(s_time_layer, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD));
  text_layer_set_text_alignment(s_time_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_time_layer, GColorClear);
  text_layer_set_text_color(s_time_layer, GColorWhite);

  layer_add_child(s_parent_layer, text_layer_get_layer(s_time_layer));

  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  prv_update_time(t);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
}

void clock_set_minute_handler(ClockMinuteHandler handler) {
  s_minute_handler = handler;
}

void clock_deinit(void) {
  if (s_time_layer) {
    layer_remove_from_parent(text_layer_get_layer(s_time_layer));
    text_layer_destroy(s_time_layer);
    s_time_layer = NULL;
  }
  tick_timer_service_unsubscribe();
  s_minute_handler = NULL;
}
