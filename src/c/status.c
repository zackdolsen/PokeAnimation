#include <pebble.h>
#include "status.h"

static TextLayer *s_battery_layer;
static TextLayer *s_bt_layer;
static TextLayer *s_message_layer;
static Layer *s_parent_layer;
static BatteryChargeState s_battery_state;
static bool s_unit_testing = false;

static void prv_update_battery(BatteryChargeState state) {
  static char battery_text[16];
  snprintf(battery_text, sizeof(battery_text), "%d%%", state.charge_percent);
  text_layer_set_text(s_battery_layer, battery_text);
}

static void prv_bluetooth_handler(bool connected) {
  text_layer_set_text(s_bt_layer, connected ? "BT" : "No BT");
}

static void prv_battery_handler(BatteryChargeState state) {
  s_battery_state = state;
  prv_update_battery(state);
}

void status_init(Layer *parent_layer, bool unit_testing) {
  s_unit_testing = unit_testing;
  s_parent_layer = parent_layer;
  GRect bounds = layer_get_bounds(parent_layer);

  s_battery_layer = text_layer_create(GRect(4, 4, bounds.size.w / 2 - 4, 20));
  text_layer_set_background_color(s_battery_layer, GColorClear);
  text_layer_set_text_color(s_battery_layer, GColorWhite);
  text_layer_set_font(s_battery_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
  layer_add_child(s_parent_layer, text_layer_get_layer(s_battery_layer));

  s_bt_layer = text_layer_create(GRect(bounds.size.w / 2, 4, bounds.size.w / 2 - 4, 20));
  text_layer_set_background_color(s_bt_layer, GColorClear);
  text_layer_set_text_color(s_bt_layer, GColorWhite);
  text_layer_set_font(s_bt_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
  text_layer_set_text_alignment(s_bt_layer, GTextAlignmentRight);
  layer_add_child(s_parent_layer, text_layer_get_layer(s_bt_layer));

  if (s_unit_testing) {
    s_message_layer = text_layer_create(GRect(4, bounds.size.h - 22, bounds.size.w - 8, 20));
    text_layer_set_background_color(s_message_layer, GColorClear);
    text_layer_set_text_color(s_message_layer, GColorWhite);
    text_layer_set_font(s_message_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14));
    text_layer_set_text_alignment(s_message_layer, GTextAlignmentCenter);
    text_layer_set_text(s_message_layer, "Ready");
    layer_add_child(s_parent_layer, text_layer_get_layer(s_message_layer));
  }

  s_battery_state = battery_state_service_peek();
  prv_update_battery(s_battery_state);
  prv_bluetooth_handler(bluetooth_connection_service_peek());

  battery_state_service_subscribe(prv_battery_handler);
  bluetooth_connection_service_subscribe(prv_bluetooth_handler);
}

void status_deinit(void) {
  battery_state_service_unsubscribe();
  bluetooth_connection_service_unsubscribe();
  if (s_battery_layer) {
    layer_remove_from_parent(text_layer_get_layer(s_battery_layer));
    text_layer_destroy(s_battery_layer);
    s_battery_layer = NULL;
  }
  if (s_bt_layer) {
    layer_remove_from_parent(text_layer_get_layer(s_bt_layer));
    text_layer_destroy(s_bt_layer);
    s_bt_layer = NULL;
  }
  if (s_message_layer) {
    layer_remove_from_parent(text_layer_get_layer(s_message_layer));
    text_layer_destroy(s_message_layer);
    s_message_layer = NULL;
  }

  s_unit_testing = false;
}

void status_set_message(const char *message) {
  if (!s_message_layer) {
    return;
  }

  if (!message || !message[0]) {
    message = "Ready";
  }
  text_layer_set_text(s_message_layer, message);
}
