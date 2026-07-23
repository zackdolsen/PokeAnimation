#pragma once

#include <pebble.h>

void status_init(Layer *parent_layer);
void status_deinit(void);
void status_set_message(const char *message);
