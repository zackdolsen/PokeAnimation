#pragma once

#include <pebble.h>

typedef void (*ClockMinuteHandler)(void);

void clock_init(Layer *parent_layer);
void clock_deinit(void);
void clock_set_minute_handler(ClockMinuteHandler handler);
